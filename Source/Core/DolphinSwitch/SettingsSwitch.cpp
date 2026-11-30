// Copyright 2026 Dolphin Emulator Project
// Copyright 2026 PalindromicBreadLoaf (palindromicbreadloaf@tuta.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "DolphinSwitch/SettingsSwitch.h"

#include <fmt/format.h>

#include "Common/CommonPaths.h"
#include "Common/Config/Layer.h"
#include "Common/FileUtil.h"
#include "Common/HorizonClocks.h"
#include "Core/Config/GraphicsSettings.h"
#include "VideoCommon/VideoConfig.h"

namespace Config
{
const Info<PerformanceProfile> SWITCH_PERFORMANCE_PROFILE{
    {System::Main, "Switch", "PerformanceProfile"}, PerformanceProfile::FasterMemory};
const Info<int> SWITCH_PERFORMANCE_OVERLAY{{System::Main, "Switch", "PerformanceOverlay"}, 1};
#ifdef __SWITCH2__
const std::array<Info<u32>, 3> SWITCH_CLOCK_OVERRIDES{
    Info<u32>{{System::Main, "Switch", "CpuClockOverride"}, 0},
    Info<u32>{{System::Main, "Switch", "GpuClockOverride"}, 0},
    Info<u32>{{System::Main, "Switch", "MemoryClockOverride"}, 0},
};
const Info<bool> SWITCH_MENU_MOUSE{{System::Main, "Switch", "MenuMouse"}, true};
const Info<bool> SWITCH_POINTER_MOUSE{{System::Main, "Switch", "PointerMouse"}, true};
const Info<PointerJoyCon> SWITCH_POINTER_MOUSE_JOYCON{
    {System::Main, "Switch", "PointerMouseJoyCon"}, PointerJoyCon::Right};
#endif
const Info<std::string> SWITCH_GAME_DIRECTORY{{System::Main, "Switch", "GameDirectory"}, ""};
const Info<bool> SWITCH_SEPARATE_GAME_DIRECTORIES{
    {System::Main, "Switch", "SeparateGameDirectories"}, false};
const Info<std::string> SWITCH_GAMECUBE_GAME_DIRECTORY{
    {System::Main, "Switch", "GameCubeGameDirectory"}, ""};
const Info<std::string> SWITCH_WII_GAME_DIRECTORY{{System::Main, "Switch", "WiiGameDirectory"}, ""};
const Info<std::string> SWITCH_USB_GAME_DIRECTORY{{System::Main, "Switch", "UsbGameDirectory"}, ""};
const Info<GameListSort> SWITCH_GAME_LIST_SORT{{System::Main, "Switch", "GameListSort"},
                                               GameListSort::Title};
const Info<GameListFilter> SWITCH_GAME_LIST_FILTER{{System::Main, "Switch", "GameListFilter"},
                                                   GameListFilter::All};
const std::array<Info<WiimoteLayout>, 4> SWITCH_WIIMOTE_LAYOUTS{
    Info<WiimoteLayout>{{System::Main, "Switch", "WiimoteLayout1"}, WiimoteLayout::Vertical},
    Info<WiimoteLayout>{{System::Main, "Switch", "WiimoteLayout2"}, WiimoteLayout::Vertical},
    Info<WiimoteLayout>{{System::Main, "Switch", "WiimoteLayout3"}, WiimoteLayout::Vertical},
    Info<WiimoteLayout>{{System::Main, "Switch", "WiimoteLayout4"}, WiimoteLayout::Vertical},
};
const std::array<Info<std::string>, 4> SWITCH_PAD_PROFILES{
    Info<std::string>{{System::Main, "Switch", "PadProfile1"}, ""},
    Info<std::string>{{System::Main, "Switch", "PadProfile2"}, ""},
    Info<std::string>{{System::Main, "Switch", "PadProfile3"}, ""},
    Info<std::string>{{System::Main, "Switch", "PadProfile4"}, ""},
};
const std::array<Info<std::string>, 4> SWITCH_WIIMOTE_PROFILES{
    Info<std::string>{{System::Main, "Switch", "WiimoteProfile1"}, ""},
    Info<std::string>{{System::Main, "Switch", "WiimoteProfile2"}, ""},
    Info<std::string>{{System::Main, "Switch", "WiimoteProfile3"}, ""},
    Info<std::string>{{System::Main, "Switch", "WiimoteProfile4"}, ""},
};
const Info<bool> SWITCH_CHECK_FOR_UPDATES{{System::Main, "Switch", "CheckForUpdates"}, true};
const Info<UpdateChannel> SWITCH_UPDATE_CHANNEL{{System::Main, "Switch", "UpdateChannel"},
                                                UpdateChannel::Stable};
#ifdef HAS_VULKAN
const Info<UpdateBuild> SWITCH_UPDATE_BUILD{{System::Main, "Switch", "UpdateBuild"},
                                            UpdateBuild::Vulkan};
#else
const Info<UpdateBuild> SWITCH_UPDATE_BUILD{{System::Main, "Switch", "UpdateBuild"},
                                            UpdateBuild::Standard};
#endif
const Info<std::string> SWITCH_SKIPPED_UPDATE{{System::Main, "Switch", "SkippedUpdate"}, ""};
const Info<std::string> SWITCH_LAST_RUN_VERSION{{System::Main, "Switch", "LastRunVersion"}, ""};
const Info<GBAScreens> SWITCH_GBA_SCREENS{{System::Main, "Switch", "GBAScreens"},
                                          GBAScreens::Small};
const Info<GBAScreenCorner> SWITCH_GBA_SCREEN_CORNER{{System::Main, "Switch", "GBAScreenCorner"},
                                                     GBAScreenCorner::TopRight};
}  // namespace Config

namespace SwitchSettings
{
namespace
{
template <typename T>
void SetBaseIfUnset(const Config::Info<T>& info, const T& value)
{
  if (!Config::GetLayer(Config::LayerType::Base)->Exists(info.GetLocation()))
    Config::SetBase(info, value);
}
}  // namespace

void ApplyDefaults()
{
  SetBaseIfUnset(Config::GFX_SHADER_COMPILATION_MODE,
                 ShaderCompilationMode::AsynchronousSkipRendering);
  SetBaseIfUnset(Config::GFX_SHADER_COMPILER_THREADS, -1);
  SetBaseIfUnset(Config::GFX_SHADER_PRECOMPILER_THREADS, -1);
  SetBaseIfUnset(Config::GFX_ENHANCE_MAX_ANISOTROPY, AnisotropicFilteringMode::Force1x);
  SetBaseIfUnset(Config::GFX_ENABLE_GPU_TEXTURE_DECODING, true);
}

std::string GetDefaultGameDirectory(const Config::Info<std::string>& info)
{
  const std::string roms = File::GetUserPath(D_USER_IDX) + "roms" DIR_SEP;
  if (&info == &Config::SWITCH_GAMECUBE_GAME_DIRECTORY)
    return roms + "GameCube" DIR_SEP;
  if (&info == &Config::SWITCH_WII_GAME_DIRECTORY)
    return roms + "Wii" DIR_SEP;
  return roms;
}

std::string GetGameDirectory(const Config::Info<std::string>& info)
{
  std::string directory = Config::Get(info);
  if (directory.empty())
    return GetDefaultGameDirectory(info);

  if (directory.back() != DIR_SEP_CHR)
    directory += DIR_SEP_CHR;
  return directory;
}

std::string GetGameDirectory()
{
  return GetGameDirectory(Config::SWITCH_GAME_DIRECTORY);
}

std::vector<std::string> GetGameDirectories()
{
  if (!Config::Get(Config::SWITCH_SEPARATE_GAME_DIRECTORIES))
    return {GetGameDirectory()};

  return {GetGameDirectory(Config::SWITCH_GAMECUBE_GAME_DIRECTORY),
          GetGameDirectory(Config::SWITCH_WII_GAME_DIRECTORY)};
}

std::optional<u32> GetPerformanceConfiguration()
{
  switch (Config::Get(Config::SWITCH_PERFORMANCE_PROFILE))
  {
  case Config::PerformanceProfile::Unchanged:
    return std::nullopt;
  case Config::PerformanceProfile::Stock:
    // CPU 1020, GPU 307.2, RAM 1331.2.
    return 0x00020003;
  case Config::PerformanceProfile::FasterMemoryAndGpu:
    // CPU 1020, GPU 460.8, RAM 1600.
    return 0x92220007;
  case Config::PerformanceProfile::FasterMemory:
  default:
    // CPU 1020, GPU 307.2, RAM 1600.
    return 0x00020001;
  }
}

void ApplyPerformanceProfile()
{
  if (const std::optional<u32> configuration = GetPerformanceConfiguration())
    Common::HorizonClocks::ApplyPerformanceConfiguration(*configuration);
  else
    Common::HorizonClocks::RestorePerformanceConfiguration();
}

#ifdef __SWITCH2__
void ApplyClockOverrides()
{
  for (size_t i = 0; i < Config::SWITCH_CLOCK_OVERRIDES.size(); ++i)
  {
    Common::HorizonClocks::SetClockOverride(static_cast<Common::HorizonClocks::ClockDomain>(i),
                                            Config::Get(Config::SWITCH_CLOCK_OVERRIDES[i]));
  }
}

std::vector<std::pair<std::string, u32>> GetClockOverrideChoices(size_t domain)
{
  const std::vector<u32> rates =
      Common::HorizonClocks::GetClockRates(static_cast<Common::HorizonClocks::ClockDomain>(domain));
  if (rates.empty())
    return {};

  std::vector<std::pair<std::string, u32>> choices{{"System", 0}};
  for (const u32 hz : rates)
  {
    if (domain == static_cast<size_t>(Common::HorizonClocks::ClockDomain::Cpu) &&
        hz < Common::HorizonClocks::MIN_CPU_OVERRIDE_HZ)
    {
      continue;
    }
    const u32 tenths = (hz + 50'000) / 100'000;
    choices.emplace_back(tenths % 10 == 0 ? fmt::format("{} MHz", tenths / 10) :
                                            fmt::format("{}.{} MHz", tenths / 10, tenths % 10),
                         hz);
  }
  return choices;
}
#endif
}  // namespace SwitchSettings
