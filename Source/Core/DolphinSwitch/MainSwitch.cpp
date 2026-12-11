// Copyright 2026 Dolphin Emulator Project
// Copyright 2026 PalindromicBreadLoaf (palindromicbreadloaf@tuta.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// struct in_addr for __nxlink_host.
#include <netinet/in.h>

#include <switch.h>

#include <fmt/format.h>

#include "Common/CommonPaths.h"
#include "Common/CommonTypes.h"
#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/HorizonBuildId.h"
#include "Common/HorizonClocks.h"
#include "Common/HorizonFastmem.h"
#include "Common/HorizonJitStack.h"
#include "Common/HostCodeMemory.h"
#include "Common/Logging/Log.h"
#include "Common/ScopeGuard.h"
#include "Common/Thread.h"
#include "Common/Version.h"
#include "Core/AchievementManager.h"
#include "Core/Boot/Boot.h"
#include "Core/BootManager.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Core.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"
#include "DolphinSwitch/ControllerProfilesSwitch.h"
#ifdef HAS_LIBMGBA
#include "DolphinSwitch/GBAOverlaySwitch.h"
#endif
#include "DolphinSwitch/PerformanceOverlaySwitch.h"
#include "DolphinSwitch/PlatformSwitch.h"
#include "DolphinSwitch/RiivolutionSwitch.h"
#include "DolphinSwitch/SettingsSwitch.h"
#include "DolphinSwitch/ShellSwitch.h"
#include "DolphinSwitch/UpdaterSwitch.h"
#include "DolphinSwitch/UsbStorageSwitch.h"
#include "InputCommon/ControllerInterface/Horizon/Horizon.h"
#include "UICommon/UICommon.h"
#include "VideoCommon/OnScreenUI.h"
#include "VideoCommon/VideoBackendBase.h"
#include "VideoCommon/VideoConfig.h"

std::unique_ptr<PlatformSwitch> g_platform;

namespace
{
bool s_exit_requested = false;
AppletHookCookie s_exit_hook;

void OnAppletHook(AppletHookType hook, void*)
{
  if (hook == AppletHookType_OnExitRequest)
    s_exit_requested = true;
}

// Applet mode is granted neither JIT capability nor enough memory to hold guest RAM.
bool RunningAsApplication()
{
  switch (appletGetAppletType())
  {
  case AppletType_None:
  case AppletType_SystemApplet:
  case AppletType_LibraryApplet:
  case AppletType_OverlayApplet:
    return false;
  default:
    break;
  }

  u64 total_memory = 0;
  if (R_FAILED(svcGetInfo(&total_memory, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)))
    return false;

  return total_memory >= 1024ull * 1024 * 1024;
}

void RedirectStdioToNxlink()
{
  if (__nxlink_host.s_addr != 0)
    nxlinkStdio();
}

void LogHostEnvironment()
{
  const u32 core_mask = Common::GetAvailableCoreMask();

  u64 total_memory = 0;
  u64 used_memory = 0;
  svcGetInfo(&total_memory, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
  svcGetInfo(&used_memory, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

  NOTICE_LOG_FMT(COMMON, "nezumiiruka {}, build id {}", Common::GetScmDescStr(),
                 Common::HorizonBuildId::GetHex().data());
  NOTICE_LOG_FMT(COMMON, "Applet type {}, core mask {:#06b}, heap {} MiB used of {} MiB",
                 static_cast<int>(appletGetAppletType()), core_mask, used_memory / 0x100000,
                 total_memory / 0x100000);
  NOTICE_LOG_FMT(COMMON, "User directory {}", File::GetUserPath(D_USER_IDX));
  NOTICE_LOG_FMT(COMMON, "Sys directory {}", File::GetSysDirectory());

  // Properly log the current backend name.
  const std::string gfx_backend = Config::Get(Config::MAIN_GFX_BACKEND);
  std::string backend_name = VideoBackendBase::GetDefaultBackendDisplayName();
  for (const auto& backend : VideoBackendBase::GetAvailableBackends())
  {
    if (backend->GetConfigName() == gfx_backend)
    {
      backend_name = backend->GetDisplayName();
      break;
    }
  }
  NOTICE_LOG_FMT(COMMON, "Video backend {}", backend_name);
}

// BootManager::RestoreConfig() clears the CurrentRun layer when emulation ends, so these have to
// be reapplied for every boot.
void ApplyPlatformConfigOverrides()
{
  // Everything that emits host code shares one arena, so one failure covers all of them.
  // CachedInterpreter's code block is declared non-executable, so it allocates through
  // AllocateMemoryPages and runs without any of this.
  if (!Common::HostCodeMemory::IsAvailable())
  {
    WARN_LOG_FMT(COMMON, "No host code memory available. Falling back to the cached interpreter.");
    Config::SetCurrent(Config::MAIN_CPU_CORE, PowerPC::CPUCore::CachedInterpreter);
    Config::SetCurrent(Config::GFX_VERTEX_LOADER_TYPE, VertexLoaderType::Software);
  }

  // The block cache's large entry point map wants 64 GiB of address space, which is twenty times
  // the application heap. There's no point even trying.
  Config::SetCurrent(Config::MAIN_LARGE_ENTRY_POINTS_MAP, false);

  const bool fastmem_arena = Common::HorizonFastmem::IsArenaSupported();
  Config::SetCurrent(Config::MAIN_FASTMEM_ARENA, fastmem_arena);

  // Page table fastmem additionally needs mappings where reads succeed and writes fault.
  Config::SetCurrent(Config::MAIN_PAGE_TABLE_FASTMEM,
                     fastmem_arena && Common::HorizonFastmem::AreReadOnlyMappingsSupported());

  Common::HorizonJitStack::GetGuardSource();

  // The overlay toggles live in the CurrentRun layer too, so the user's chosen level has to be
  // put back after every teardown.
  PerfOverlay::ApplyCurrentLevel();
}

void ConfigureInput(PadState& pad)
{
  padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadGc);
  padInitializeDefault(&pad);

  hidSetNpadJoyHoldType(HidNpadJoyHoldType_Vertical);
}

std::unique_ptr<BootParameters> CreateBootParameters(const Shell::BootRequest& request)
{
  if (request.nand_title_id != 0)
    return std::make_unique<BootParameters>(BootParameters::NANDTitle{request.nand_title_id});

  std::vector<std::string> paths = {request.path};
  if (!request.other_disc.empty())
    paths.push_back(request.other_disc);

  auto boot = BootParameters::GenerateFromFile(std::move(paths), BootSessionData{});
  if (boot && request.riivolution)
    RiivolutionSwitch::AddPatches(*boot);
  return boot;
}

std::string RunGame(PadState& pad, const Shell::BootRequest& request)
{
  ApplyPlatformConfigOverrides();
  SwitchSettings::ApplyPerformanceProfile();
#ifdef __SWITCH2__
  SwitchSettings::ApplyClockOverrides();
  ciface::Horizon::SetMousePointer(Config::Get(Config::SWITCH_POINTER_MOUSE),
                                   Config::Get(Config::SWITCH_POINTER_MOUSE_JOYCON) ==
                                       Config::PointerJoyCon::Left);
  Common::ScopeGuard clock_override_guard([] { Common::HorizonClocks::ClearClockOverrides(); });
#endif

  const std::string path = request.nand_title_id != 0 ?
                               fmt::format("NAND title {:016x}", request.nand_title_id) :
                               request.path;

  auto boot = CreateBootParameters(request);
  if (!boot)
  {
    ERROR_LOG_FMT(BOOT, "Could not read {}", path);
    return "Not a readable disc image.";
  }

  ConfigureInput(pad);
  ControllerProfiles::ApplyProfiles();

  g_platform =
      std::make_unique<PlatformSwitch>(pad, request.nand_title_id != 0 ? "" : request.path);
  Common::ScopeGuard platform_guard([] { g_platform.reset(); });

  if (!g_platform->Init())
  {
    ERROR_LOG_FMT(BOOT, "Could not acquire the window.");
    return "Could not acquire the window.";
  }

  const WindowSystemInfo wsi = g_platform->GetWindowSystemInfo();
  UICommon::InitControllers(wsi);
  Common::ScopeGuard controller_guard([] { UICommon::ShutdownControllers(); });

  // The core tearing itself down (a guest reset, or some sort of error) has to
  // break the run loop too.
  auto state_hook = Core::AddOnStateChangedCallback([](const Core::State state) {
    if (state == Core::State::Uninitialized && g_platform)
      g_platform->Stop();
  });

  auto& system = Core::System::GetInstance();
  if (!BootManager::BootCore(system, std::move(boot), wsi))
  {
    ERROR_LOG_FMT(BOOT, "Could not boot {}", path);
    return "Could not boot. Check the log.";
  }

  NOTICE_LOG_FMT(BOOT, "Booted {}", path);
  g_platform->MainLoop();

  Core::Stop(system);
  Core::Shutdown(system);
  NOTICE_LOG_FMT(BOOT, "Core shut down.");
  return {};
}

void MigrateLegacyUserDirectory()
{
  constexpr const char* LEGACY_USER_DIR = "/switch/porpoise";
  if (File::Exists(NORMAL_USER_DIR) || !File::IsDirectory(LEGACY_USER_DIR))
    return;

  File::CreateFullPath(NORMAL_USER_DIR DIR_SEP);
  for (const File::FSTEntry& entry : File::ScanDirectoryTree(LEGACY_USER_DIR, false).children)
  {
    if (!entry.isDirectory && entry.virtualName.find(".nro") != std::string::npos)
      continue;
    if (!File::Rename(entry.physicalName, NORMAL_USER_DIR DIR_SEP + entry.virtualName))
      std::printf("Could not move %s to " NORMAL_USER_DIR "\n", entry.physicalName.c_str());
  }
}
}  // namespace


static void startupTrace(const char* message)
{
    FILE* file = fopen(
        "sdmc:/nezumiiruka-startup-v3.txt", "a");

    if (!file)
        return;

    fprintf(file, "%s\n", message);
    fflush(file);
    fclose(file);
}

int main(int argc, char* argv[])
{
  startupTrace("01: Entered main");

  startupTrace("BEFORE: Reserve address space");
  Common::HorizonFastmem::ReserveArenaAddressSpace();
  startupTrace("AFTER: Reserve address space");

  startupTrace("BEFORE: Applet initialization");
  appletLockExit();
  startupTrace("AFTER: Applet initialization");
  appletHook(&s_exit_hook, OnAppletHook, nullptr);
  Common::ScopeGuard exit_lock_guard([] {
    appletUnhook(&s_exit_hook);
    appletUnlockExit();
  });

  startupTrace("BEFORE: Socket initialization");
  const bool have_socket = R_SUCCEEDED(socketInitializeDefault());
  startupTrace("AFTER: Socket initialization");
  if (have_socket)
    RedirectStdioToNxlink();
  Common::ScopeGuard socket_guard([have_socket] {
    if (have_socket)
      socketExit();
  });

  UpdaterSwitch::SetExecutablePath(argc > 0 && argv[0] != nullptr ? argv[0] : "");
#ifndef __SWITCH2__
  if (UpdaterSwitch::ApplyPendingUpdate() && UpdaterSwitch::CanRelaunch())
  {
    UpdaterSwitch::QueueRelaunch();
    return 0;
  }
#endif

  startupTrace("BEFORE: RomFS initialization");
  const bool have_romfs = R_SUCCEEDED(romfsInit());
  startupTrace("AFTER: RomFS initialization");
  Common::ScopeGuard romfs_guard([have_romfs] {
    if (have_romfs)
      romfsExit();
#ifndef __SWITCH2__
    UpdaterSwitch::ApplyPendingUpdate();
#endif
  });

  PadState pad;

  std::printf("nezumiiruka %s\n", Common::GetScmDescStr().c_str());

  startupTrace("BEFORE: Directory migration");
  MigrateLegacyUserDirectory();
  startupTrace("AFTER: Directory migration");
  UICommon::SetUserDirectory("");
  startupTrace("BEFORE: Create directories");
  UICommon::CreateDirectories();
  startupTrace("AFTER: Create directories");
  startupTrace("BEFORE: UI initialization");
  UICommon::Init();
  startupTrace("AFTER: UI initialization");
  Common::ScopeGuard ui_common_guard([] { UICommon::Shutdown(); });

  startupTrace("BEFORE: Apply settings");
  SwitchSettings::ApplyDefaults();
  startupTrace("AFTER: Apply settings");
  startupTrace("BEFORE: Controller presets");
  ControllerProfiles::WritePresets();
  startupTrace("AFTER: Controller presets");
#ifdef HAS_LIBMGBA
  startupTrace("BEFORE: GBA overlay callback");
  VideoCommon::OnScreenUI::SetHostUIReleaseCallback(GBAOverlay::ReleaseTextures);
  startupTrace("AFTER: GBA overlay callback");
#endif
  startupTrace("BEFORE: Game directories");
  for (const std::string& directory : SwitchSettings::GetGameDirectories())
    File::CreateFullPath(directory);
  startupTrace("AFTER: Game directories");
  startupTrace("BEFORE: Riivolution directory");
  File::CreateFullPath(RiivolutionSwitch::GetPatchDirectory());
  startupTrace("AFTER: Riivolution directory");

  startupTrace("BEFORE: Host environment");
  startupTrace("SKIP: Host environment diagnostics");
  startupTrace("AFTER: Host environment");

  startupTrace("BEFORE: USB initialization");
  UsbStorage::Init();
  startupTrace("AFTER: USB initialization");
  Common::ScopeGuard usb_storage_guard([] { UsbStorage::Shutdown(); });

#ifdef USE_RETRO_ACHIEVEMENTS
  AchievementManager::GetInstance().Init(nullptr);
  Common::ScopeGuard achievements_guard([] { AchievementManager::GetInstance().Shutdown(); });
#endif

  Common::ScopeGuard clocks_guard([] {
    Common::HorizonClocks::RestorePerformanceConfiguration();
#ifdef __SWITCH2__
    Common::HorizonClocks::ShutdownClocks();
#endif
  });

  Common::SetCurrentThreadName("Host thread");

  // The frontend/applet loop shares a core with audio and the background workers.
  Common::PinCurrentThreadToRole(Common::ThreadCoreRole::Host);

  // Reserved once for the whole session. Both JitArm64 and VertexLoaderARM64 carve out of this.
  startupTrace("BEFORE: Host memory initialization");
  Common::HostCodeMemory::Init();
  startupTrace("AFTER: Host memory initialization");
  Common::ScopeGuard host_code_guard([] { Common::HostCodeMemory::Shutdown(); });

  Shell::BootRequest pending;
  if (argc > 1 && argv[1] != nullptr)
    pending.path = argv[1];
  std::string notice;

  if (!RunningAsApplication())
  {
    ERROR_LOG_FMT(COMMON, "Not running as an application.");
    notice = "WARNING: applet mode. Relaunch by holding R while starting a game.";
  }

  while (!s_exit_requested && appletMainLoop())
  {
    Shell::BootRequest request = std::exchange(pending, {});

    if (request.IsEmpty())
      request = Shell::Run(notice);
    if (request.IsEmpty() || s_exit_requested)
      break;

    notice = RunGame(pad, request);
  }

  return 0;
}
