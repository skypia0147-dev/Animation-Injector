cmake_minimum_required(VERSION 3.20)
set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "" FORCE)
project(AnimationInjector VERSION 1.2.4)
enable_language(RC)
add_executable(AnimationInjectorFileLifetimeTests EXCLUDE_FROM_ALL tests/AnimationFileLifetime.cpp)
target_include_directories(AnimationInjectorFileLifetimeTests PRIVATE tests/file_lifetime_stubs tests/hook_watch_stub src)
target_compile_features(AnimationInjectorFileLifetimeTests PRIVATE cxx_std_20)
# Sparse per-actor runners (runtime/RunnerSet.h): ascending walks and lock-free reads while creating.
add_executable(AnimationInjectorRunnerSetTests EXCLUDE_FROM_ALL tests/RunnerSet.cpp)
target_include_directories(AnimationInjectorRunnerSetTests PRIVATE src)
target_compile_features(AnimationInjectorRunnerSetTests PRIVATE cxx_std_20)
# The followed root CarryPoseLock hands to the animation thread (core/SeqLock.h): no torn reads.
add_executable(AnimationInjectorSeqLockTests EXCLUDE_FROM_ALL tests/SeqLock.cpp)
target_include_directories(AnimationInjectorSeqLockTests PRIVATE src)
target_compile_features(AnimationInjectorSeqLockTests PRIVATE cxx_std_20)
# One ledger for weapon hides shared by pair effects and carries (runtime/WeaponCull.h).
add_executable(AnimationInjectorWeaponCullTests EXCLUDE_FROM_ALL tests/WeaponCull.cpp)
target_include_directories(AnimationInjectorWeaponCullTests PRIVATE src)
target_compile_features(AnimationInjectorWeaponCullTests PRIVATE cxx_std_20)
# Our entries in another plugin's opt-out list (runtime/ExternalHolds.h, used by PrecisionLink).
add_executable(AnimationInjectorExternalHoldsTests EXCLUDE_FROM_ALL tests/ExternalHolds.cpp)
target_include_directories(AnimationInjectorExternalHoldsTests PRIVATE src)
target_compile_features(AnimationInjectorExternalHoldsTests PRIVATE cxx_std_20)
# Who decides an actor's attack data: the action, an event function or the engine (runtime/AttackDataSlots.h).
add_executable(AnimationInjectorAttackDataSlotsTests EXCLUDE_FROM_ALL tests/AttackDataSlots.cpp)
target_include_directories(AnimationInjectorAttackDataSlotsTests PRIVATE src)
target_compile_features(AnimationInjectorAttackDataSlotsTests PRIVATE cxx_std_20)
# AI.SheathSyncOn / Off: the annotations, the window and the transforms (runtime/SheathSpec.h).
add_executable(AnimationInjectorSheathSpecTests EXCLUDE_FROM_ALL tests/SheathSpec.cpp)
target_include_directories(AnimationInjectorSheathSpecTests PRIVATE src)
target_compile_features(AnimationInjectorSheathSpecTests PRIVATE cxx_std_20)
target_compile_options(AnimationInjectorSheathSpecTests PRIVATE /utf-8)
add_executable(AnimationInjectorPairedClipIndexTests EXCLUDE_FROM_ALL tests/PairedClipIndex.cpp)
target_include_directories(AnimationInjectorPairedClipIndexTests PRIVATE src)
target_compile_features(AnimationInjectorPairedClipIndexTests PRIVATE cxx_std_20)
configure_file(cmake/Version.h.in generated/Version.h @ONLY)
configure_file(cmake/version.rc.in generated/version.rc @ONLY)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_executable(AnimationInjectorContinuityTests EXCLUDE_FROM_ALL tests/CarryContinuity.cpp)
add_executable(AnimationInjectorPartialRagdollTests EXCLUDE_FROM_ALL tests/PartialRagdoll.cpp)
target_include_directories(AnimationInjectorPartialRagdollTests PRIVATE src)
target_include_directories(AnimationInjectorContinuityTests PRIVATE src)
add_executable(AnimationInjectorAlignmentTests EXCLUDE_FROM_ALL tests/PairAlignment.cpp)
add_executable(AnimationInjectorNativeMarkTests EXCLUDE_FROM_ALL tests/NativePairMarkCapture.cpp)
target_include_directories(AnimationInjectorNativeMarkTests PRIVATE src)
target_include_directories(AnimationInjectorAlignmentTests PRIVATE src)
add_executable(AnimationInjectorStartControlTests EXCLUDE_FROM_ALL tests/PairStartControl.cpp src/runtime/PairStartControl.cpp)
target_include_directories(AnimationInjectorStartControlTests PRIVATE tests/start_control_stubs src)
add_executable(AnimationInjectorStartCameraTests EXCLUDE_FROM_ALL tests/PairStartCamera.cpp src/runtime/PairStartCamera.cpp)
target_include_directories(AnimationInjectorStartCameraTests PRIVATE tests/start_camera_stubs tests/hook_watch_stub src)

# Standalone checks use no game runtime or additional test dependency.
add_executable(AnimationInjectorCarryTests EXCLUDE_FROM_ALL tests/CarryOwnership.cpp tests/CarryPlacement.cpp tests/CarrySyncResolver.cpp src/core/CarrySyncResolver.cpp)
target_include_directories(AnimationInjectorCarryTests PRIVATE src)

add_executable(AnimationInjectorMathTests EXCLUDE_FROM_ALL tests/PairMotionMath.cpp tests/PairedCleanup.cpp)
target_include_directories(AnimationInjectorMathTests PRIVATE src)

add_executable(AnimationInjectorPairRoleTests EXCLUDE_FROM_ALL tests/PairEventRoles.cpp)
target_include_directories(AnimationInjectorPairRoleTests PRIVATE src)
target_compile_features(AnimationInjectorPairRoleTests PRIVATE cxx_std_20)
add_executable(AnimationInjectorCameraTests EXCLUDE_FROM_ALL tests/CameraRecovery.cpp)
target_include_directories(AnimationInjectorCameraTests PRIVATE src)

add_executable(AnimationInjectorDrivenTests EXCLUDE_FROM_ALL tests/DrivenCleanup.cpp)
add_executable(AnimationInjectorExitBlendTests EXCLUDE_FROM_ALL tests/ExitBlendMovement.cpp)
add_executable(AnimationInjectorNpcMoveCancelTests EXCLUDE_FROM_ALL tests/NpcMoveCancel.cpp)
add_executable(AnimationInjectorTdmMovementTests EXCLUDE_FROM_ALL tests/TdmMovement.cpp)
add_executable(AnimationInjectorTdmTurnTests EXCLUDE_FROM_ALL tests/TdmTurn.cpp)
add_executable(AnimationInjectorYieldRuleTests EXCLUDE_FROM_ALL tests/YieldRule.cpp)
target_include_directories(AnimationInjectorYieldRuleTests PRIVATE src)
add_executable(AnimationInjectorAnimationLimitTests EXCLUDE_FROM_ALL tests/AnimationLimit.cpp)
target_include_directories(AnimationInjectorAnimationLimitTests PRIVATE src)
add_executable(AnimationInjectorNodeIdLayoutTests EXCLUDE_FROM_ALL tests/NodeIdLayout.cpp)
target_include_directories(AnimationInjectorNodeIdLayoutTests PRIVATE src)
target_include_directories(AnimationInjectorTdmTurnTests PRIVATE src)
add_executable(AnimationInjectorIniTextTests EXCLUDE_FROM_ALL tests/IniText.cpp)
target_include_directories(AnimationInjectorIniTextTests PRIVATE src)
target_compile_options(AnimationInjectorIniTextTests PRIVATE /utf-8)
add_executable(AnimationInjectorPressKindsTests EXCLUDE_FROM_ALL tests/PressKinds.cpp src/runtime/PressKinds.cpp)
add_executable(AnimationInjectorHeldKeysTests EXCLUDE_FROM_ALL tests/HeldKeys.cpp src/runtime/HeldKeys.cpp)
target_include_directories(AnimationInjectorHeldKeysTests PRIVATE src)
target_include_directories(AnimationInjectorPressKindsTests PRIVATE src)
target_include_directories(AnimationInjectorTdmMovementTests PRIVATE src)
target_include_directories(AnimationInjectorNpcMoveCancelTests PRIVATE src)
target_include_directories(AnimationInjectorExitBlendTests PRIVATE src)
target_include_directories(AnimationInjectorDrivenTests PRIVATE src)

add_executable(AnimationInjectorPreloadTests EXCLUDE_FROM_ALL tests/AnimationPreloader.cpp src/core/LoadingProgress.cpp)
target_include_directories(AnimationInjectorPreloadTests PRIVATE tests/preload_stubs tests/hook_watch_stub src)
add_executable(AnimationInjectorLoadingTests EXCLUDE_FROM_ALL tests/LoadingProgress.cpp)
target_include_directories(AnimationInjectorLoadingTests PRIVATE src)
add_executable(AnimationInjectorLoadObserverTests EXCLUDE_FROM_ALL tests/AnimationLoadObserver.cpp src/core/LoadingProgress.cpp)
target_include_directories(AnimationInjectorLoadObserverTests PRIVATE tests/load_observer_stubs tests/hook_watch_stub src)

add_executable(AnimationInjectorTemplateCloneTests EXCLUDE_FROM_ALL tests/TemplateNodeClone.cpp)
target_include_directories(AnimationInjectorTemplateCloneTests PRIVATE src)
add_executable(AnimationInjectorPairedRigTests EXCLUDE_FROM_ALL tests/PairedRigCatalog.cpp)
target_include_directories(AnimationInjectorPairedRigTests PRIVATE src)

# Compile the real link state machine against deterministic actor/engine doubles.
add_executable(AnimationInjectorLinkTests EXCLUDE_FROM_ALL tests/ActionLinks.cpp src/runtime/ActionLinks.cpp src/runtime/HeldKeys.cpp src/runtime/PressKinds.cpp)
target_include_directories(AnimationInjectorLinkTests PRIVATE tests/link_stubs src)
# The header other plugins copy (api/), included before and after <Windows.h>.
add_executable(AnimationInjectorApiHeaderTests EXCLUDE_FROM_ALL tests/PluginApiHeader.cpp)
add_executable(AnimationInjectorApiHeaderWindowsTests EXCLUDE_FROM_ALL tests/PluginApiHeader.cpp)
target_compile_definitions(AnimationInjectorApiHeaderWindowsTests PRIVATE AI_WINDOWS_FIRST)

option(CommonLibSSE_POSH_GENERATION "Generate .posh.d.ts type definition file" OFF)
option(CommonLibSSE_TESTING "Build tests" OFF)
set(CommonLibSSE_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING         OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS           OFF CACHE BOOL "" FORCE)
set(SKSE_SUPPORT_XBYAK    ON  CACHE BOOL "" FORCE)

find_package(fmt    CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(xbyak  CONFIG REQUIRED)
find_package(pugixml CONFIG REQUIRED)   # XML declaration parser

include(FetchContent)
# --- CommonLibSSE-NG ---
# The developer's machine names a shared prebuilt install in cmake/Local.cmake (not published); everywhere else
# cmake/CommonLibSSE.cmake fetches the same pinned commit and builds it from source.
include("${CMAKE_SOURCE_DIR}/cmake/Local.cmake" OPTIONAL)
if(AI_COMMONLIB_ENTRY AND EXISTS "${AI_COMMONLIB_ENTRY}")
    include("${AI_COMMONLIB_ENTRY}")
else()
    include("${CMAKE_SOURCE_DIR}/cmake/CommonLibSSE.cmake")
endif()

# Exercise placement with the same NiTransform operations used by the DLL.
target_link_libraries(AnimationInjectorCarryTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorLimbFrameTests EXCLUDE_FROM_ALL tests/CarryLimbFrame.cpp)
target_include_directories(AnimationInjectorLimbFrameTests PRIVATE src)
target_link_libraries(AnimationInjectorLimbFrameTests PRIVATE CommonLibSSE::CommonLibSSE)
# Joint angles against Havok limits: golden values from HKX_Edit's calculator.
add_executable(AnimationInjectorJointAnglesTests EXCLUDE_FROM_ALL tests/CarryJointAngles.cpp)
target_include_directories(AnimationInjectorJointAnglesTests PRIVATE src)
target_link_libraries(AnimationInjectorJointAnglesTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorCarryHoldTests EXCLUDE_FROM_ALL tests/CarryHold.cpp)
target_include_directories(AnimationInjectorCarryHoldTests PRIVATE src)
target_link_libraries(AnimationInjectorCarryHoldTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorStartBlendTests EXCLUDE_FROM_ALL tests/PairStartBlend.cpp)
target_include_directories(AnimationInjectorStartBlendTests PRIVATE src)
target_link_libraries(AnimationInjectorStartBlendTests PRIVATE CommonLibSSE::CommonLibSSE)

# One precompiled header for every test and tool that includes src/PCH.h (the CommonLibSSE headers). Each of the
# fifteen built its own 724 MB copy (most of the build folder, 2026-11-12). They share this one, so they must keep
# these same definitions and options; the DLL has other definitions and keeps its own.
add_library(AnimationInjectorTestPch STATIC EXCLUDE_FROM_ALL tests/TestPch.cpp)
target_include_directories(AnimationInjectorTestPch PRIVATE src)
target_compile_definitions(AnimationInjectorTestPch PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorTestPch PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorTestPch PRIVATE src/PCH.h)
target_link_libraries(AnimationInjectorTestPch PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)

# Ragdoll calibration trace (P5): bounded recording and the file HKX_Edit reads back.
add_executable(AnimationInjectorRagdollTraceTests EXCLUDE_FROM_ALL tests/RagdollTrace.cpp src/core/RagdollTrace.cpp)
target_include_directories(AnimationInjectorRagdollTraceTests PRIVATE src)
target_compile_definitions(AnimationInjectorRagdollTraceTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorRagdollTraceTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorRagdollTraceTests PRIVATE CommonLibSSE::CommonLibSSE)
if(MSVC)
    target_compile_options(AnimationInjectorRagdollTraceTests PRIVATE /utf-8)
endif()

# Offline CLI and semantic comparisons compile the same parser used by the DLL.
add_executable(AnimationInjectorXmlCheck EXCLUDE_FROM_ALL tests/XmlDeclarations.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp src/runtime/RagdollProfile.cpp)
add_executable(AnimationInjectorQteTests EXCLUDE_FROM_ALL tests/Qte.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorQteTests PRIVATE src)
target_compile_definitions(AnimationInjectorQteTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorQteTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorQteTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorQteTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
add_executable(AnimationInjectorQteLifecycleTests EXCLUDE_FROM_ALL tests/QteLifecycle.cpp src/runtime/Qte.cpp)
# How a QTE shows its key (0.12.245): the circle's middle, a one-press QTE's key alone and its press.
add_executable(AnimationInjectorQteFaceTests EXCLUDE_FROM_ALL tests/QteFace.cpp)
target_include_directories(AnimationInjectorQteFaceTests PRIVATE src)
target_compile_features(AnimationInjectorQteFaceTests PRIVATE cxx_std_20)
# The converging-lines look (0.12.246): timing, result looks, screen effects, particles.
add_executable(AnimationInjectorQteConvergeTests EXCLUDE_FROM_ALL tests/QteConverge.cpp)
target_include_directories(AnimationInjectorQteConvergeTests PRIVATE src)
target_compile_features(AnimationInjectorQteConvergeTests PRIVATE cxx_std_20)
add_executable(AnimationInjectorQteLayoutTests EXCLUDE_FROM_ALL tests/QteLayout.cpp)
target_include_directories(AnimationInjectorQteLayoutTests PRIVATE src)
target_compile_features(AnimationInjectorQteLayoutTests PRIVATE cxx_std_20)
target_include_directories(AnimationInjectorQteLifecycleTests PRIVATE tests/qte_stubs src)
target_compile_features(AnimationInjectorQteLifecycleTests PRIVATE cxx_std_20)
target_compile_options(AnimationInjectorQteLifecycleTests PRIVATE /utf-8)
add_executable(AnimationInjectorRuntimeExtensionTests EXCLUDE_FROM_ALL tests/RuntimeExtensions.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorRuntimeExtensionTests PRIVATE src)
target_compile_definitions(AnimationInjectorRuntimeExtensionTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorRuntimeExtensionTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorRuntimeExtensionTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
if(MSVC)
    target_compile_options(AnimationInjectorRuntimeExtensionTests PRIVATE /utf-8)
endif()
# The global event registry (XML format 3 on): grammar, rejected old forms and the merge of every file.
add_executable(AnimationInjectorEventRegistryTests EXCLUDE_FROM_ALL tests/EventRegistry.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorEventRegistryTests PRIVATE src)
target_compile_definitions(AnimationInjectorEventRegistryTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorEventRegistryTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorEventRegistryTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorEventRegistryTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# <Locomotion>: parsing, rejections and the one-file rule (docs/설계-이동사다리-완충칸.md).
add_executable(AnimationInjectorLadderTests EXCLUDE_FROM_ALL tests/Ladders.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorLadderTests PRIVATE src)
target_compile_definitions(AnimationInjectorLadderTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorLadderTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorLadderTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorLadderTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# The generated vanilla ladder table (core/VanillaLadders.inl) that <Locomotion> rebuilds changed blenders from.
add_executable(AnimationInjectorVanillaLadderTests EXCLUDE_FROM_ALL tests/VanillaLadders.cpp src/core/VanillaLadders.cpp)
target_include_directories(AnimationInjectorVanillaLadderTests PRIVATE src)
target_compile_options(AnimationInjectorVanillaLadderTests PRIVATE /utf-8)
# Part actions (body=, runtime/BodyPart.h): what the parser reads and refuses.
add_executable(AnimationInjectorBodyPartsTests EXCLUDE_FROM_ALL tests/BodyParts.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorBodyPartsTests PRIVATE src)
target_compile_definitions(AnimationInjectorBodyPartsTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorBodyPartsTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorBodyPartsTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorBodyPartsTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# The upper layer's stabilizer (core/UpperStabilize.h, docs/설계-상체레이어.md).
add_executable(AnimationInjectorUpperStabilizeTests EXCLUDE_FROM_ALL tests/UpperStabilize.cpp src/core/UpperStabilize.cpp)
target_include_directories(AnimationInjectorUpperStabilizeTests PRIVATE src)
target_compile_options(AnimationInjectorUpperStabilizeTests PRIVATE /utf-8)
# XML format 6: condition cards, starts onto actions (T1-T7), the attributes and renamed elements, older forms named.
# The default Exit point (12-16): the blend ends with the clip (runtime/DefaultExits.h).
add_executable(AnimationInjectorDefaultExitTests EXCLUDE_FROM_ALL tests/DefaultExits.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorDefaultExitTests PRIVATE src)
target_compile_definitions(AnimationInjectorDefaultExitTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorDefaultExitTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorDefaultExitTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorDefaultExitTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
add_executable(AnimationInjectorFormat6Tests EXCLUDE_FROM_ALL tests/Format6.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorFormat6Tests PRIVATE src)
target_compile_definitions(AnimationInjectorFormat6Tests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorFormat6Tests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorFormat6Tests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorFormat6Tests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
add_executable(AnimationInjectorCreatureActionsTests EXCLUDE_FROM_ALL tests/CreatureActions.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorCreatureActionsTests PRIVATE src)
target_compile_definitions(AnimationInjectorCreatureActionsTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorCreatureActionsTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorCreatureActionsTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorCreatureActionsTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# Declaration folders named outside the ANSI code page load without throwing (code review 2026-09-30 R-14).
add_executable(AnimationInjectorDeclarationPathsTests EXCLUDE_FROM_ALL tests/DeclarationPaths.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp src/runtime/RagdollProfile.cpp)
target_include_directories(AnimationInjectorDeclarationPathsTests PRIVATE src)
target_compile_definitions(AnimationInjectorDeclarationPathsTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorDeclarationPathsTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorDeclarationPathsTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorDeclarationPathsTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# Every action under its AnimationSet: two mods' same ids never meet (Settings.cpp, XmlV2::Compile qualifier).
add_executable(AnimationInjectorActionNamesTests EXCLUDE_FROM_ALL tests/ActionNames.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp src/runtime/RagdollProfile.cpp)
target_include_directories(AnimationInjectorActionNamesTests PRIVATE src)
target_compile_definitions(AnimationInjectorActionNamesTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorActionNamesTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorActionNamesTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorActionNamesTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
# Camera views (runtime/ViewSpec.h): the rules ViewGuard applies and the view / otherView grammar.
add_executable(AnimationInjectorViewTests EXCLUDE_FROM_ALL tests/View.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorViewTests PRIVATE src)
target_compile_definitions(AnimationInjectorViewTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorViewTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorViewTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorViewTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
target_include_directories(AnimationInjectorXmlCheck PRIVATE src)
target_compile_definitions(AnimationInjectorXmlCheck PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorXmlCheck REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorXmlCheck PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
if(MSVC)
    target_compile_options(AnimationInjectorXmlCheck PRIVATE /utf-8)
endif()

# Scale bench (not a ctest): the declaration pipeline at load over a stress folder
# (tools/scale/generate_stress.py). Built on demand: --target AnimationInjectorScaleBench.
add_executable(AnimationInjectorScaleBench EXCLUDE_FROM_ALL tests/ScaleBench.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp src/runtime/RagdollProfile.cpp)
target_include_directories(AnimationInjectorScaleBench PRIVATE src)
target_compile_definitions(AnimationInjectorScaleBench PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorScaleBench REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorScaleBench PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
if(MSVC)
    target_compile_options(AnimationInjectorScaleBench PRIVATE /utf-8)
endif()

# Stage 3 (R-6): clip index equivalence with the former linear lookup, plus its cost.
add_executable(AnimationInjectorClipIndexTests EXCLUDE_FROM_ALL tests/ClipIndex.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorClipIndexTests PRIVATE src)
target_compile_definitions(AnimationInjectorClipIndexTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorClipIndexTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorClipIndexTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
if(MSVC)
    target_compile_options(AnimationInjectorClipIndexTests PRIVATE /utf-8)
endif()

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")
add_executable(AnimationInjectorConditionFlowTests EXCLUDE_FROM_ALL tests/ConditionFlow.cpp)
add_executable(AnimationInjectorExtendedConditionTests EXCLUDE_FROM_ALL tests/ExtendedConditions.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorExtendedConditionTests PRIVATE src)
target_link_libraries(AnimationInjectorExtendedConditionTests PRIVATE pugixml::pugixml)
target_compile_features(AnimationInjectorExtendedConditionTests PRIVATE cxx_std_20)
add_executable(AnimationInjectorConditionFlowXmlTests EXCLUDE_FROM_ALL tests/ConditionFlowXml.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorConditionFlowXmlTests PRIVATE src)
add_executable(AnimationInjectorGrappleFlowTests EXCLUDE_FROM_ALL tests/GrappleFlow.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorGrappleFlowTests PRIVATE src)
target_link_libraries(AnimationInjectorGrappleFlowTests PRIVATE pugixml::pugixml)
target_compile_features(AnimationInjectorGrappleFlowTests PRIVATE cxx_std_20)
target_compile_options(AnimationInjectorGrappleFlowTests PRIVATE /utf-8)
target_link_libraries(AnimationInjectorConditionFlowXmlTests PRIVATE pugixml::pugixml)
target_compile_features(AnimationInjectorConditionFlowXmlTests PRIVATE cxx_std_20)
target_include_directories(AnimationInjectorConditionFlowTests PRIVATE src)
target_compile_features(AnimationInjectorConditionFlowTests PRIVATE cxx_std_20)
add_library(${PROJECT_NAME} MODULE ${SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/generated/version.rc")
target_include_directories(${PROJECT_NAME} PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Reuse the decoder already compiled into our pinned CommonLib dependency (hde64, which CommonLib vendors).
# A shared install does not populate it, so its entry point names the shared copy; a source build uses the one
# FetchContent downloaded.
if(COMMONLIB_HDE64_SOURCE_DIR)
    set(AI_HDE64_SOURCE_DIR "${COMMONLIB_HDE64_SOURCE_DIR}")
else()
    FetchContent_GetProperties(hde64 SOURCE_DIR AI_HDE64_SOURCE_DIR)
endif()
target_include_directories(${PROJECT_NAME} PRIVATE "${AI_HDE64_SOURCE_DIR}/src/hde")
target_include_directories(AnimationInjectorCarryTests PRIVATE "${AI_HDE64_SOURCE_DIR}/src/hde")
add_executable(AnimationInjectorSpaceDecoderTests EXCLUDE_FROM_ALL tests/SpaceDecoder.cpp)
target_include_directories(AnimationInjectorSpaceDecoderTests PRIVATE src "${AI_HDE64_SOURCE_DIR}/src/hde")
target_link_libraries(AnimationInjectorSpaceDecoderTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorPairInputTests EXCLUDE_FROM_ALL tests/PairInputGate.cpp src/core/PairInputGateResolver.cpp)
target_include_directories(AnimationInjectorPairInputTests PRIVATE src "${AI_HDE64_SOURCE_DIR}/src/hde")
target_link_libraries(AnimationInjectorPairInputTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorPairMotionTests EXCLUDE_FROM_ALL tests/PairMotionGate.cpp src/core/PairInputGateResolver.cpp)
target_include_directories(AnimationInjectorPairMotionTests PRIVATE src "${AI_HDE64_SOURCE_DIR}/src/hde")
target_link_libraries(AnimationInjectorPairMotionTests PRIVATE CommonLibSSE::CommonLibSSE)
add_executable(AnimationInjectorRecoveryLocomotionTests EXCLUDE_FROM_ALL tests/RecoveryLocomotion.cpp)
target_include_directories(AnimationInjectorRecoveryLocomotionTests PRIVATE src)
target_compile_features(AnimationInjectorRecoveryLocomotionTests PRIVATE cxx_std_20)
target_compile_definitions(${PROJECT_NAME} PRIVATE SKSE_SUPPORT_XBYAK UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE xbyak::xbyak pugixml::pugixml)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "AnimationInjector" PREFIX "" SUFFIX ".dll")

# Keep optimized builds symbolized so runtime crash reports can resolve our frames.
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/Zi>")
    target_link_options(${PROJECT_NAME} PRIVATE
        "$<$<CONFIG:Release>:/DEBUG:FULL>"
        "$<$<CONFIG:Release>:/OPT:REF>"
        "$<$<CONFIG:Release>:/OPT:ICF>"
        "$<$<CONFIG:Release>:/INCREMENTAL:NO>")
endif()

# Deployment is opt-in for source consumers. The INI keeps every user value (cmake/deploy_ini.ps1).
set(AI_DEPLOY_DIR "" CACHE PATH "Optional SKSE/Plugins deployment directory")
if(AI_DEPLOY_DIR)
set(DEPLOY_DIR "${AI_DEPLOY_DIR}")
get_filename_component(AI_DATA_DIR "${DEPLOY_DIR}/../.." ABSOLUTE)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${DEPLOY_DIR}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${AI_DATA_DIR}/Interface"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/assets/Interface/AnimationInjectorLoading.swf" "${AI_DATA_DIR}/Interface/AnimationInjectorLoading.swf"
    COMMAND ${CMAKE_COMMAND} -D "SRC=${CMAKE_SOURCE_DIR}/misc/AnimationInjector.ini" -D "DST=${DEPLOY_DIR}/AnimationInjector.ini" -P "${CMAKE_SOURCE_DIR}/cmake/deploy_ini.cmake"
    COMMENT "Deploying AnimationInjector.dll (+INI merged with user values) to ${AI_DEPLOY_DIR}")

if(MSVC)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${DEPLOY_DIR}/AnimationInjector.pdb"
        COMMENT "Deploying matching AnimationInjector.pdb")
endif()
endif()


add_executable(AnimationInjectorSpaceQueryTests EXCLUDE_FROM_ALL tests/SpaceQueryMath.cpp)
target_include_directories(AnimationInjectorSpaceQueryTests PRIVATE src)


add_executable(AnimationInjectorLifecycleTests EXCLUDE_FROM_ALL tests/Lifecycle.cpp)
target_include_directories(AnimationInjectorLifecycleTests PRIVATE tests/lifecycle_stubs src)

add_executable(AnimationInjectorGetUpTests EXCLUDE_FROM_ALL tests/GetUpRecovery.cpp)
target_include_directories(AnimationInjectorGetUpTests PRIVATE src)
# A body's side for the flow condition lying (0.12.253).
add_executable(AnimationInjectorLyingSideTests EXCLUDE_FROM_ALL tests/LyingSide.cpp)
target_include_directories(AnimationInjectorLyingSideTests PRIVATE src)
target_compile_features(AnimationInjectorLyingSideTests PRIVATE cxx_std_20)
# An event QTE result starting its action on a body the engine is getting up (0.12.249).
add_executable(AnimationInjectorGetUpHandoffTests EXCLUDE_FROM_ALL tests/GetUpHandoffPlan.cpp)
target_include_directories(AnimationInjectorGetUpHandoffTests PRIVATE src)
target_compile_features(AnimationInjectorGetUpHandoffTests PRIVATE cxx_std_20)

add_executable(AnimationInjectorPoseTrackTests EXCLUDE_FROM_ALL tests/PoseTrackReader.cpp)
target_include_directories(AnimationInjectorPoseTrackTests PRIVATE src)

add_executable(AnimationInjectorRootHandoffTests EXCLUDE_FROM_ALL tests/PairRootHandoff.cpp src/core/PairRootHandoff.cpp)
target_include_directories(AnimationInjectorRootHandoffTests PRIVATE tests/root_handoff_stubs src)
# End position of pairs Animation Injector did not start (0.12.255): when the end begins, exclusions, the slots.
add_executable(AnimationInjectorNativePairEndTests EXCLUDE_FROM_ALL tests/NativePairEndPlan.cpp)
target_include_directories(AnimationInjectorNativePairEndTests PRIVATE src)
target_compile_features(AnimationInjectorNativePairEndTests PRIVATE cxx_std_20)

add_executable(AnimationInjectorMailboxTests EXCLUDE_FROM_ALL tests/BoundedMailbox.cpp)
target_include_directories(AnimationInjectorMailboxTests PRIVATE src)
target_compile_features(AnimationInjectorMailboxTests PRIVATE cxx_std_20)

add_executable(AnimationInjectorFlowLinkRoutesTests EXCLUDE_FROM_ALL tests/FlowLinkRoutes.cpp)
target_include_directories(AnimationInjectorFlowLinkRoutesTests PRIVATE src)

# Exercise the actual input dispatcher with menu and device event doubles.
add_executable(AnimationInjectorInputTests EXCLUDE_FROM_ALL tests/InputSink.cpp src/runtime/InputSink.cpp src/runtime/PressKinds.cpp src/runtime/HeldKeys.cpp)
add_executable(AnimationInjectorSuppressionTests EXCLUDE_FROM_ALL tests/EventSuppression.cpp src/runtime/EventSuppression.cpp)
target_include_directories(AnimationInjectorSuppressionTests PRIVATE tests/suppression_stubs src)
target_include_directories(AnimationInjectorInputTests PRIVATE tests/input_stubs src)
if(MSVC)
    target_compile_options(AnimationInjectorInputTests PRIVATE /utf-8)
endif()

# Production registration helpers plus the real parser, compared to frozen 0.12.95 behavior.
add_executable(AnimationInjectorInjectionTests EXCLUDE_FROM_ALL tests/InjectionOptimization.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
add_executable(AnimationInjectorClipRecoveryTests EXCLUDE_FROM_ALL tests/ClipRecovery.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorClipRecoveryTests PRIVATE src)
target_compile_definitions(AnimationInjectorClipRecoveryTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorClipRecoveryTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorClipRecoveryTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
target_compile_options(AnimationInjectorClipRecoveryTests PRIVATE /utf-8)
target_include_directories(AnimationInjectorInjectionTests PRIVATE src)
target_compile_definitions(AnimationInjectorInjectionTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(AnimationInjectorInjectionTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorInjectionTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)
if(MSVC)
    target_compile_options(AnimationInjectorInjectionTests PRIVATE /utf-8)
endif()

add_executable(AnimationInjectorFireArrowTests EXCLUDE_FROM_ALL tests/FireArrow.cpp src/Settings.cpp src/declarations/XmlV2.cpp src/declarations/Cards.cpp src/declarations/ConditionFlowXml.cpp)
target_include_directories(AnimationInjectorFireArrowTests PRIVATE src)
target_compile_definitions(AnimationInjectorFireArrowTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorFireArrowTests PRIVATE /utf-8)
target_precompile_headers(AnimationInjectorFireArrowTests REUSE_FROM AnimationInjectorTestPch)
target_link_libraries(AnimationInjectorFireArrowTests PRIVATE CommonLibSSE::CommonLibSSE pugixml::pugixml)

# Startup record (core/StartupRecord.h): stages, exceptions and Windows' error record of a launch that died.
# `AnimationInjectorStartupRecordTests --e2e` (by hand) really crashes two child processes.
add_executable(AnimationInjectorStartupRecordTests EXCLUDE_FROM_ALL tests/StartupRecord.cpp src/core/StartupRecord.cpp)
target_include_directories(AnimationInjectorStartupRecordTests PRIVATE src)
target_compile_definitions(AnimationInjectorStartupRecordTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(AnimationInjectorStartupRecordTests PRIVATE /utf-8)

# R-13: every unit test from one command.
#   cmake --build build --config Release --target AnimationInjectorAllTests
#   ctest --test-dir build -C Release --output-on-failure
# A new AnimationInjector<Name>Tests target is registered automatically as test <Name>
# without arguments. Tests that need inputs are listed below; their fixtures live in tests/data.
enable_testing()
set(AI_TEST_DATA "${CMAKE_SOURCE_DIR}/tests/data")
# The Dynamic Dodge Shot port (the event shot is a registry function).
set(AI_DDS_PORT "${AI_TEST_DATA}/dynamic-dodge-shot.xml")
file(GLOB AI_PORT_DECLARATIONS "${CMAKE_SOURCE_DIR}/ports/*/SKSE/Plugins/AnimationInjector/*/*.xml")
set(AI_TESTS_WITH_INPUTS Carry PairInput PairMotion FireArrow RuntimeExtension ClipRecovery ClipIndex GrappleFlow)

get_property(AI_ALL_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
set(AI_TEST_TARGETS AnimationInjectorXmlCheck)
foreach(target IN LISTS AI_ALL_TARGETS)
    if(target MATCHES "^AnimationInjector(.+)Tests$")
        list(APPEND AI_TEST_TARGETS ${target})
        if(NOT CMAKE_MATCH_1 IN_LIST AI_TESTS_WITH_INPUTS)
            add_test(NAME ${CMAKE_MATCH_1} COMMAND ${target})
        endif()
    endif()
endforeach()
add_custom_target(AnimationInjectorAllTests DEPENDS ${AI_TEST_TARGETS})

# tests/data/*.bin are captured game code and stay out of the public source. Without them Carry skips its native
# checks, and PairInput/PairMotion (native checks only) are not registered.
set(AI_NATIVE_CARRY "${AI_TEST_DATA}/carry-sync-functions.bin")
set(AI_NATIVE_PAIR_INPUT "${AI_TEST_DATA}/pair-input-function.bin")
set(AI_NATIVE_PAIR_MOTION "${AI_TEST_DATA}/pair-motion-function.bin")
if(EXISTS "${AI_NATIVE_CARRY}")
    add_test(NAME Carry COMMAND AnimationInjectorCarryTests "${AI_NATIVE_CARRY}")
else()
    add_test(NAME Carry COMMAND AnimationInjectorCarryTests)
endif()
if(EXISTS "${AI_NATIVE_PAIR_INPUT}")
    add_test(NAME PairInput COMMAND AnimationInjectorPairInputTests "${AI_NATIVE_PAIR_INPUT}")
endif()
if(EXISTS "${AI_NATIVE_PAIR_MOTION}")
    add_test(NAME PairMotion COMMAND AnimationInjectorPairMotionTests "${AI_NATIVE_PAIR_MOTION}")
endif()
add_test(NAME FireArrow COMMAND AnimationInjectorFireArrowTests "${AI_DDS_PORT}")
if(NOT EXISTS "${AI_NATIVE_CARRY}")
    message(STATUS "Native game-code fixtures absent: their checks are skipped")
endif()
add_test(NAME RuntimeExtension COMMAND AnimationInjectorRuntimeExtensionTests "${AI_DDS_PORT}")
add_test(NAME ClipRecovery COMMAND AnimationInjectorClipRecoveryTests "${AI_TEST_DATA}/clip-recovery-roundtrip.xml")
# The ports (other authors' mods, not in the public source) give the most clips; the test fixtures stand in.
if(NOT AI_PORT_DECLARATIONS)
    set(AI_PORT_DECLARATIONS "${AI_DDS_PORT}" "${AI_TEST_DATA}/grapple.xml")
endif()
add_test(NAME ClipIndex COMMAND AnimationInjectorClipIndexTests "${AI_TEST_DATA}/vanilla-clip-names.txt" ${AI_PORT_DECLARATIONS})
add_test(NAME XmlCheck COMMAND AnimationInjectorXmlCheck --json "${AI_DDS_PORT}")
# The XML guides' examples are files the runtime reads: a grammar change that breaks one fails here.
foreach(guide XML_GUIDE XML_GUIDE_EN)
    add_test(NAME Doc_${guide} COMMAND ${CMAKE_COMMAND} -D "DOC=${CMAKE_SOURCE_DIR}/${guide}.md"
        -D "CHECKER=$<TARGET_FILE:AnimationInjectorXmlCheck>" -D "OUT=${CMAKE_BINARY_DIR}/doc-examples" -D EXPECT=20
        -P "${CMAKE_SOURCE_DIR}/tests/DocExamples.cmake")
endforeach()
add_test(NAME HookWrites COMMAND ${CMAKE_COMMAND} -D "ROOT=${CMAKE_SOURCE_DIR}"
    -P "${CMAKE_SOURCE_DIR}/tests/HookWrites.cmake")
# --compare on cards: an empty False (format 5's Stop) equals none, and to="X" with common conditions equals the
# same conditions with <True to="X"/>; the order of a group's members counts.
add_test(NAME XmlCompareFlowStop COMMAND AnimationInjectorXmlCheck --compare
    "${AI_TEST_DATA}/flow-stop/stop.xml" "${AI_TEST_DATA}/flow-stop/folded.xml")
add_test(NAME XmlCompareFlowOrder COMMAND AnimationInjectorXmlCheck --compare
    "${AI_TEST_DATA}/flow-order/written.xml" "${AI_TEST_DATA}/flow-order/editor.xml")
add_test(NAME XmlCompareFlowMembers COMMAND AnimationInjectorXmlCheck --compare
    "${AI_TEST_DATA}/flow-order/written.xml" "${AI_TEST_DATA}/flow-order/members-swapped.xml")
set_tests_properties(XmlCompareFlowMembers PROPERTIES PASS_REGULAR_EXPRESSION "Semantic mismatch: FlowOrder_Back")
add_test(NAME RagdollProfile COMMAND AnimationInjectorXmlCheck --ragdoll "${AI_TEST_DATA}/ragdoll/chicken.xml")
add_test(NAME RagdollProfileReject COMMAND AnimationInjectorXmlCheck --ragdoll-reject "${AI_TEST_DATA}/ragdoll/invalid.xml")
# Which profile a carry reads: the lift action's file next to its declaration file
# (<folder>/Ragdoll/<lift id>.xml), else vanilla.
set(AI_RAGDOLL_ACTION "${AI_TEST_DATA}/ragdoll-action")
function(ai_ragdoll_load name folder id rig expected)
    add_test(NAME RagdollLoad-${name}
        COMMAND AnimationInjectorXmlCheck --ragdoll-load "${AI_RAGDOLL_ACTION}/${folder}/Carry.xml" "${id}" ${rig})
    set_tests_properties(RagdollLoad-${name} PROPERTIES PASS_REGULAR_EXPRESSION "${expected}")
endfunction()
ai_ragdoll_load(action Valid Lift chicken "Resolved: action Ragdoll/Lift.xml bodies=")
ai_ragdoll_load(rejected Broken Lift chicken "Resolved: built-in bodies=0")
ai_ragdoll_load(other-rig WrongRig Lift chicken "Resolved: built-in bodies=0")
ai_ragdoll_load(no-file NoFile Lift chicken "Resolved: built-in bodies=0")
ai_ragdoll_load(other-action Valid PutDown chicken "Resolved: built-in bodies=0")
ai_ragdoll_load(unsafe-id Valid "../Valid/Ragdoll/Lift" chicken "Resolved: built-in bodies=0")
ai_ragdoll_load(character NoFile Lift character "Resolved: built-in bodies=0")
ai_ragdoll_load(other-rig-defaults NoFile Lift wolf "Resolved: built-in bodies=0")
# The action check reads the lift's ragdoll file too: a rejected one fails the file.
add_test(NAME RagdollActionCheck COMMAND AnimationInjectorXmlCheck "${AI_RAGDOLL_ACTION}/Valid/Carry.xml")
set_tests_properties(RagdollActionCheck PROPERTIES PASS_REGULAR_EXPRESSION "Ragdoll Lift: action file")
add_test(NAME RagdollActionCheckBuiltIn COMMAND AnimationInjectorXmlCheck "${AI_RAGDOLL_ACTION}/NoFile/Carry.xml")
set_tests_properties(RagdollActionCheckBuiltIn PROPERTIES PASS_REGULAR_EXPRESSION "Ragdoll Lift: built-in")
add_test(NAME RagdollActionCheckRejected COMMAND AnimationInjectorXmlCheck "${AI_RAGDOLL_ACTION}/Broken/Carry.xml")
set_tests_properties(RagdollActionCheckRejected PROPERTIES WILL_FAIL TRUE)
add_test(NAME RagdollActionCheckOtherRig COMMAND AnimationInjectorXmlCheck "${AI_RAGDOLL_ACTION}/WrongRig/Carry.xml")
set_tests_properties(RagdollActionCheckOtherRig PROPERTIES WILL_FAIL TRUE)
# Carry putdown: a carrier-only Action with a CarryRelease moment (docs/설계-운반-래그돌-내려놓기.md).
add_test(NAME CarryPutdownXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/carry/putdown.xml")
add_test(NAME CarryPutdownEventXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/carry/putdown-event.xml")
foreach(case release no-release-moment putdown-start release-outside-putdown putdown-pair)
    add_test(NAME CarryPutdownReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/carry/reject-${case}.xml")
endforeach()
# P-2: the installed INI is the template's layout with every user value kept.
add_test(NAME IniMerge COMMAND ${CMAKE_COMMAND} -D "TEMPLATE=${CMAKE_SOURCE_DIR}/misc/AnimationInjector.ini"
    -D "OLD=${AI_TEST_DATA}/ini/user-old.ini" -D "EXPECTED=${AI_TEST_DATA}/ini/merged.ini"
    -D "WORK=${CMAKE_BINARY_DIR}/ini-merge-test" -P "${CMAKE_SOURCE_DIR}/tests/IniMerge.cmake")
# A key transition told apart by how its key is pressed (1.0.8): <Transition press="tap|double|hold">.
add_test(NAME TransitionPressXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/press/transition-press.xml")
foreach(case down-with-double same-kind-twice press-on-end press-event press-unknown)
    add_test(NAME TransitionPressReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/press/reject-${case}.xml")
endforeach()
# Carry fix moment: <Fix at="seconds"/> inside Carry (docs/설계-운반-개편.md).
add_test(NAME CarryFixXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/carry/fix.xml")
foreach(case fix-event fix-negative fix-duplicate fix-missing)
    add_test(NAME CarryFixReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/carry/reject-${case}.xml")
endforeach()
# Carry weapon is "sheathed" or "sheathe"; any other value is refused.
add_test(NAME CarryWeaponReject-weapon-mode
    COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/carry/reject-weapon-mode.xml")
# <Hold pose> is "lift-end" only (carry stage 2b, an HKX hold pose, was dropped).
foreach(case hold-pose hold-time)
    add_test(NAME CarryHoldReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/carry/reject-${case}.xml")
endforeach()
# weapon="sheathe": put away with no animation as the lift starts. The printed Carry line (valid
# files only) proves the value reaches the runtime spec.
add_test(NAME CarryWeaponSheatheXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/carry/weapon-sheathe.xml")
set_tests_properties(CarryWeaponSheatheXml PROPERTIES PASS_REGULAR_EXPRESSION "weapon=sheathe")
# HKX paths are printable ASCII without the characters Windows forbids: the engine opens animation files
# through code-page paths (a Korean name is never found). The reason test proves which check rejected it.
add_test(NAME HkxPathSymbolsXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/hkx-path/symbols.xml")
foreach(case hangul star)
    add_test(NAME HkxPathReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/hkx-path/reject-${case}.xml")
    add_test(NAME HkxPathReason-${case}
        COMMAND AnimationInjectorXmlCheck --json "${AI_TEST_DATA}/hkx-path/reject-${case}.xml")
    set_tests_properties(HkxPathReason-${case} PROPERTIES PASS_REGULAR_EXPRESSION "\"valid\":false.*ASCII")
endforeach()
# Selecting (0.12.244) is a start with a condition card in format 6: an action needs its clip, a card names actions
# that exist (a start's id is not one), and a start holds no playback setting. The reason tests prove which check
# rejected each file.
add_test(NAME SelectingNoClipXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/selecting/selecting.xml")
foreach(item "no-flow|clip" "self|SelfPick" "extra|Start/Enter")
    string(REPLACE "|" ";" parts "${item}")
    list(GET parts 0 case)
    list(GET parts 1 reason)
    add_test(NAME SelectingNoClipReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/selecting/reject-${case}.xml")
    add_test(NAME SelectingNoClipReason-${case}
        COMMAND AnimationInjectorXmlCheck --json "${AI_TEST_DATA}/selecting/reject-${case}.xml")
    set_tests_properties(SelectingNoClipReason-${case} PROPERTIES PASS_REGULAR_EXPRESSION "\"valid\":false.*${reason}")
endforeach()
# A QTE started by its event (0.12.248, <EventRegistry><Event><QTE>): the ragdoll recovery declaration reads; an
# event's QTE has no start time and no recipient, starting while down is gone, and a result's actions (0.12.249, the
# partner's 0.12.264) are ordinary actions of the same file. The reason tests prove which check rejected each file.
add_test(NAME EventQteXml COMMAND AnimationInjectorXmlCheck "${AI_TEST_DATA}/eventqte/ragdoll.xml")
foreach(item "at|'at'" "pairto|: Hug" "missing|: Nowhere" "partnerto|: Hug" "partner|'recipient'" "recover|'ragdoll'" "lying|invalid option")
    string(REPLACE "|" ";" parts "${item}")
    list(GET parts 0 case)
    list(GET parts 1 reason)
    add_test(NAME EventQteReject-${case}
        COMMAND AnimationInjectorXmlCheck --reject "${AI_TEST_DATA}/eventqte/reject-${case}.xml")
    add_test(NAME EventQteReason-${case}
        COMMAND AnimationInjectorXmlCheck --json "${AI_TEST_DATA}/eventqte/reject-${case}.xml")
    set_tests_properties(EventQteReason-${case} PROPERTIES PASS_REGULAR_EXPRESSION "\"valid\":false.*${reason}")
endforeach()
# Every combination of Grapple's routing inputs against the expected destinations (air and
# equipped-type branches included) on a fixed copy of the Grapple declaration.
add_test(NAME GrappleFlow COMMAND AnimationInjectorGrappleFlowTests "${AI_TEST_DATA}/grapple.xml")

# E-8: runtime C++ layout (.clang-format). Visual Studio ships clang-format next to MSVC.
get_filename_component(AI_MSVC_TOOLS "${CMAKE_CXX_COMPILER}/../../../../../.." ABSOLUTE)
find_program(AI_CLANG_FORMAT clang-format HINTS "${AI_MSVC_TOOLS}/Llvm/x64/bin")
file(GLOB_RECURSE AI_FORMATTED_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h tests/*.cpp tests/*.h)
if(AI_CLANG_FORMAT)
    add_test(NAME Format COMMAND "${AI_CLANG_FORMAT}" --dry-run --Werror ${AI_FORMATTED_SOURCES})
    add_custom_target(AnimationInjectorFormat COMMAND "${AI_CLANG_FORMAT}" -i ${AI_FORMATTED_SOURCES}
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" COMMENT "Formatting runtime sources")
else()
    message(WARNING "clang-format not found: the Format test and AnimationInjectorFormat target are unavailable")
endif()
