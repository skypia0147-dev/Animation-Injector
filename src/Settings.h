#pragma once
#include "PCH.h"
#include "runtime/ActionSpec.h"
#include "runtime/LadderSpec.h"
#include "runtime/GraphVariables.h"
#include <atomic>
#include <span>
#include <variant>

namespace AnimationInjector {

struct SettingItem;
// 프레임워크 설정: Data\SKSE\Plugins\AnimationInjector.ini
// The atomics are what a player sets, in the INI or on the settings page (Items, ui/SettingsMenu.h); graph threads
// read them while the page changes them.
struct FrameworkSettings {
    // [Input]
    std::atomic<bool> aimPitch = true;      // aimPitch= actions turn the player's upper body (core/AimPitch.h)
    std::atomic<bool> blockCancel = false;  // a block of the player's ends an attack at any time (core/ActionYield.h)
    // Press kinds of starts (runtime/PressKinds.h), in seconds.
    std::atomic<float> pressHoldTime = 0.2f;
    std::atomic<float> pressDoubleWindow = 0.25f;
    // [Compatibility]
    // Movement conditions and the Rotate-window turn follow TDM's settings (runtime/TdmMovement.h); false: the keys,
    // no turn.
    std::atomic<bool> followTdm = true;
    std::atomic<int> nativePairAlignment = 2;  // 0 off, 1 Animation Injector pairs only, 2 every native paired scene
    std::atomic<int> pairEndPosition = 2;      // end position (core/NativePairEnd.h): 0 off, 1 our pairs, 2 every pair
    std::atomic<bool> nodeIdRenumber = true;   // graphs past the node id limit are renumbered (core/NodeIdRenumber)
    // [Preload] ordinary action animations too, not only paired ones (core/AnimationPreloader.h)
    std::atomic<bool> preloadOrdinary = true;
    // [Display]
    std::atomic<bool> loadingProgress = true;
    // [Debug]
    std::atomic<bool> debug = false;
    // Development only: read from the INI, but not in the packaged one (tools/package_release.py) nor on the page.
    bool ragdollTrace = false;  // Carry physics trace for HKX_Edit calibration (core/RagdollTrace).
    bool injectState = true;    // false = 자가검증 로그만, 삽입 없음

    static FrameworkSettings& Get();
    void Load();

    // Every setting above but the development ones, in the page's order.
    static std::span<const SettingItem> Items();
    float Value(const SettingItem& item) const;       // a flag: 0 or 1
    void Set(const SettingItem& item, float value);   // clamped to the item's range
    void Save(const SettingItem& item) const;         // this one value into the INI, the rest of the file kept
    std::string Text(const SettingItem& item) const;  // as the INI has it
};
// One setting, for the INI and the settings page alike.
struct SettingItem {
    std::variant<std::atomic<bool> FrameworkSettings::*, std::atomic<int> FrameworkSettings::*,
        std::atomic<float> FrameworkSettings::*>
        value;
    const char* section;
    const char* key;
    const char* group;  // the page's heading above this row, or nullptr
    const char* label;  // ends in " *" when a change applies after a restart
    const char* help;
    float min = 0.0f, max = 1.0f;
    const char* choices = nullptr;  // a number picked from a list: its texts from 0, each ended by a zero

    bool IsFlag() const { return value.index() == 0; }
};

// 액션 선언 로더: Data\SKSE\Plugins\AnimationInjector\<모드>\*.xml
namespace Declarations {
// `events`: also collects every file's event registry entries (runtime/EventRegistrySpec.h), in file
// name order.
// `locomotion`: the <Locomotion> of the locomotion file, Locomotion\Locomotion.xml (runtime/LadderSpec.h): that one
// file's and no other's; a <Locomotion> anywhere else is reported and not used.
// `variables`: also collects every file's <VariableRegistry> entries (runtime/GraphVariables.h), in file name order.
std::vector<ActionSpec> LoadAll(std::vector<EventRuleSpec>* events = nullptr, LocomotionSpec* locomotion = nullptr,
    std::vector<GraphVariables::Registered>* variables = nullptr);
// LoadAll over any folder laid out like Data/SKSE/Plugins/AnimationInjector (offline scale bench).
std::vector<ActionSpec> LoadAllFrom(const std::filesystem::path& root, std::vector<EventRuleSpec>* events = nullptr,
    LocomotionSpec* locomotion = nullptr, std::vector<GraphVariables::Registered>* variables = nullptr);
// Shared entry point for the plugin and offline declaration verification.
bool LoadXmlFile(const std::filesystem::path& file, std::vector<ActionSpec>& output,
    std::vector<EventRuleSpec>* events = nullptr, LocomotionSpec* locomotion = nullptr,
    std::vector<GraphVariables::Registered>* variables = nullptr);
// Key name resolver used by the plugin. Unknown names return UINT32_MAX; tests must use
// this instead of a stand-in so validation sees the same values as the game.
std::uint32_t ResolveKeyName(const char* name);
}

}  // namespace AnimationInjector
