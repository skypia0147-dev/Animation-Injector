#pragma once
#include "PCH.h"
#include "runtime/ActionSpec.h"
#include "runtime/LadderSpec.h"
#include "runtime/GraphVariables.h"

namespace AnimationInjector {

// 프레임워크 설정: Data\SKSE\Plugins\AnimationInjector.ini
struct FrameworkSettings {
    // [Inject]
    bool injectState = true;          // false = 자가검증 로그만, 삽입 없음
    std::int32_t stateIdBase = 7700;  // First injected stateId; each machine hands out free ids from here
    int wildcardPriority = 5000;      // 진입 와일드카드·상속 전이 우선순위 (MCO 5000). 공격 중첩 상태 캔슬에 필요
    bool convertAnnotations = true;   // HKX 주석 → 트리거/이벤트 (슬롯 모델 전제)
    // [Display]
    bool loadingProgress = true;
    // [Preload] (core/AnimationPreloader.h)
    bool preloadOrdinary = true;      // ordinary action animations too, not only paired ones
    int preloadOrdinaryBudgetMB = 0;  // their file size per project; 0 = no limit
    // [Input] Press kinds of starts (runtime/PressKinds.h), in seconds.
    float pressHoldTime = 0.2f;
    float pressDoubleWindow = 0.25f;
    bool blockCancel = false;  // a block of the player's ends an attack at any time (core/ActionYield.h)
    // [Camera]
    float switchZoom = 0.5f;  // third-person zoom of a first-person start before any zoom of the player's was seen
    // [Compatibility]
    int nativePairAlignment = 2;  // 0 off, 1 Animation Injector pairs only, 2 every native paired scene
    int pairEndPosition = 2;     // end position (core/NativePairEnd.h): 0 off, 1 Animation Injector pairs, 2 every pair
    bool nodeIdRenumber = true;  // graphs past the node id limit are renumbered (core/NodeIdRenumber)
    bool followTdm =
        true;  // movement conditions and the Rotate-window turn follow TDM's settings (runtime/TdmMovement.h, TdmTurn.h); false: the keys, no turn
    // [Debug]
    bool debug = false;
    bool ragdollTrace = false;  // Carry physics trace for HKX_Edit calibration (core/RagdollTrace).

    static FrameworkSettings& Get();
    void Load();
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
