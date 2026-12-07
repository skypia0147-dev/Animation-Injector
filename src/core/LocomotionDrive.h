#pragma once
#include "PCH.h"

// The per-actor values the <Locomotion> graphs read (core/LocomotionGraph.h).
//
//   kDirectionVariable  Direction while moving, held while the speed is 0 (a diagonal stop ends with the engine
//                  turning Direction to the straight side in one frame, 11-15). An opposite turn (TurnStep) holds it
//                  one frame more and cross-blends from the old side (CyclicFreeze / CyclicCrossBlend).
//   kOffVariable   the own trees' switches: 0 on, 1 off (LocomotionGraph::Toggle).
//
// Once a frame for every actor, before the engine updates it (Character::Update for NPCs, PlayerCharacter's
// UpdateAnimation for the player; see Install), in each of its graphs that has kDirectionVariable or kOffVariable, the
// inactive ones too: the player's third-person graph keeps stepping in first person (11-20). Nothing is read until a
// graph was bound; after that an actor whose graphs have neither costs two failed lookups per graph.
// The walk / run split (the AI_Gait axis, until 1.1.5) was removed in 1.1.6 (12-04, user decision): the direction
// blenders are vanilla's.
namespace AnimationInjector::LocomotionDrive {

inline constexpr const char* kDirectionVariable = "AI_LadderDirection";
// The direction before a slow reversal (LocomotionDrive's opposite turns), one per graph with kDirectionVariable.
inline constexpr const char* kTurnAnchorVariable = "AI_LadderTurnAnchor";
// Seconds the direction has been held at the start of a slow sweep (LocomotionDrive's opposite turns).
inline constexpr const char* kTurnHoldVariable = "AI_LadderTurnHold";
// Turn events (11-21 left and right, 11-22 forward and back; user decisions: running only, one clip each): the moment
// the player presses the opposite way while running one way without facing it (sideways, or backward and forward as
// the keys move the body: not TDM's directional setting, which turns the body around), the runtime sends one of these
// to the player's graph; a declaration starts its pivot action on it (<Start event="AI_Turn_RightToLeft" to="...">).
// Sent at the key press, before the engine slows down (about 0.25 s), so the clip plays the braking too. With no
// declaration they reach nothing.
inline constexpr const char* kTurnRightToLeftEvent = "AI_Turn_RightToLeft";
inline constexpr const char* kTurnLeftToRightEvent = "AI_Turn_LeftToRight";
inline constexpr const char* kTurnForwardToBackEvent = "AI_Turn_ForwardToBack";
inline constexpr const char* kTurnBackToForwardEvent = "AI_Turn_BackToForward";

// The notify hook, for CyclicFreeze and CyclicCrossBlend sent to `actor`: one the engine sent itself starts its own
// cross blend, which the opposite turns then leave alone (they ignore their own sends).
void NoteCyclicEvent(RE::Actor* actor);
// Load and new game: the opposite turns' pending cross blends, the engine's recent ones and the turn events' state go
// with the graphs they were for.
void ResetOnLoad();
// Graph pass. Points a BSCyclicBlendTransitionGenerator's fBlendParameter binding (a Direction binding; the direction
// blend under it has no binding of its own and takes the value from it) at kDirectionVariable. False, quietly, when it
// is not bound to Direction.
bool RebindDirection(RE::hkbBehaviorGraph* graph, RE::hkbNode* cyclic);

// The switches at the places where an own tree replaced vanilla's node (core/OwnLocomotion.h Switch): an int
// variable, 0 while <Locomotion> is on and 1 while LocomotionGraph::Toggle turned it off, written per actor each frame.
inline constexpr const char* kOffVariable = "AI_LocomotionOff";
// Graph pass. A vanilla hkbManualSelectorGenerator of `graph` whose selectedGeneratorIndex is bound to an int
// variable: the first one noted is the sample the switches are copied from (the node, and its binding).
void NoteSwitchSample(RE::hkbBehaviorGraph* graph, RE::hkbNode* selector);
const RE::hkbNode* SwitchSample();
// Graph pass. Binds a switch's selectedGeneratorIndex to kOffVariable, adding the variable to `graph` once: a new
// set with the sample's one binding pointed at it. False: no sample, or the graph data is not as expected.
bool BindSwitch(RE::hkbBehaviorGraph* graph, RE::hkbNode* selector);

// The walk/run speed ladders' axis (runtime/MoveHold.h LadderHold): SpeedSampled, except that around a lower action
// (the turns) it keeps the run the actor had, so the upper body, which the locomotion below shows, keeps running
// (12-04 user decision: the turns only), and the player's stop holds it through the stand (12-07: any stop).
// kLadderHoldVariable is its timer, per graph.
inline constexpr const char* kLadderSpeedVariable = "AI_LadderSpeed";
inline constexpr const char* kLadderHoldVariable = "AI_LadderSpeedHold";
// Graph pass. Points a speed ladder's blendParameter binding (SpeedSampled) at kLadderSpeedVariable, adding the
// variables to `graph` once. False (one warning) when the binding is not the expected one: the ladder keeps
// SpeedSampled.
bool RebindLadderSpeed(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder);
// Graph pass: a speed ladder's clips, by name. The player stopping (no movement key, LadderHold at work) steps them
// by the falling Speed, 0 standing (12-04 user report after a lower action: the arms swung on as the legs stopped;
// 12-07 any stop), the way 1.1.5 played them at Speed / their file's speed.
void NoteLadderClips(RE::hkbNode* ladder);
// Any thread (ClipHooks' hkbClipGenerator update): what the clip's timestep is multiplied by.
float LadderClipStep(const RE::hkbClipGenerator* clip, const RE::hkbContext& context);
// The per-actor update hook. Plugin load.
void Install();
// LocomotionGraph::Toggle: off = the switches pick vanilla's nodes and the direction blends follow Direction (vanilla).
void SetEnabled(bool on);

}  // namespace AnimationInjector::LocomotionDrive
