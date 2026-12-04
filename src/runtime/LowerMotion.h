#pragma once
#include "PCH.h"
#include "runtime/MoveHold.h"

#include <string_view>

// The movement of a body="lower" action (1.1.1, runtime/BodyPart.h).
//
// The engine moves a character by the root motion of the clips it plays (animationdatasinglefile, AMR annotations):
// for each clip, twice a frame, the translation and rotation at the frame's start and end, and the difference moves
// the actor. A part layer's clip is not among them (11-30 probe: neither a registered clip name, bAnimationDriven nor
// the layer's world-from-model weight made the engine read it), so while a lower action comes in and plays (from its
// blend-out the keys move the actor, runtime/PartRunner) at weight w, every translation the engine computes for the
// actor is replaced by (1 - w)·carry·t + w·clip(t), t the lower clip's time: carry is the actor's velocity as the
// action began (in its own frame), so the actor goes on as it went and slows into the clip's own motion as w rises.
// The engine's clips' weights add up to one, so the actor moves by exactly that. The locomotion's clips are not read:
// their playback follows the actor's speed, which their motion makes while bAnimationDriven is on, and through a
// walk/run boundary that loop swung (12-01 user report "the character shakes in the turn": Speed 85, 27, 73, 49, 66,
// the walk and run clips jumping half a cycle for a frame and back, a foot moving 38 in a frame against 3 running).
// The rotation is moved toward the clip's along the shortest arc by w. The clip's motion is its HKX's AMR annotations
// ("animmotion x y z", "animrotation degrees"); a clip with none holds the actor still once w is 1.
//
// Footsteps: the graph below (the locomotion) keeps sending its foot events under the lower clip's legs. While a lower
// action comes in and plays at weight 0.5 or more, foot events (names starting with "Foot") that are not among its clip's own annotations
// do not reach the actor's own handling (the footstep sounds); the runtime's observers still hear them.
namespace AnimationInjector::LowerMotion {

// Any thread (core/ClipHooks: a lower clip activated): the clip's motion and event annotations, read once per action.
void NoteClip(int action, const RE::hkaAnimation* animation);
// Main thread, each frame a lower action weighs anything (runtime/PartRunner): its clip time at the frame's end and
// start, and its weight. Clear: the actor's lower action is gone (every exit path).
// `carry`: the actor's velocity (units/s, x right and y forward of its heading) as the action began.
void Set(RE::FormID actor, int action, float now, float before, float w, const RE::NiPoint3& carry);
void Clear(RE::FormID actor);
// Any thread (core/MotionHook): the engine's translation / rotation for one of the actor's clips at the frame's start
// (`end` false) or end, moved toward the lower clip's own by its weight. Nothing for an actor without one.
void Translation(RE::FormID actor, bool end, RE::NiPoint3& translation);
void Rotation(RE::FormID actor, bool end, RE::NiQuaternion& rotation);
// Any thread (the actor's animation event sink): whether `event` is kept from the actor's own handling.
bool DropsFootEvent(RE::FormID actor, std::string_view event);
// The locomotion below (runtime/MoveHold.h). HoldMove: main thread, the action's first frame, with the actor's Speed.
// LetGoMove: the player let go of the movement keys (MoveHold::LetGo). ReleaseMove: it starts to leave, or the let-go
// wait is over. A moveStop still kept then waits for the moveStart or for TakeMoveStop, true when the caller is to send
// it (the actor stands: no movement key, or its legs have blended out).
void HoldMove(RE::FormID actor, float speed);
void LetGoMove(RE::FormID actor);
void ReleaseMove(RE::FormID actor);
bool TakeMoveStop(RE::FormID actor);
// Any thread (the notify hook): whether `event` is kept from the actor's graph. One atomic load without a hold.
bool KeepsMoveEvent(RE::FormID actor, const RE::BSFixedString& event);
// The actor's update (core/LocomotionDrive): the Speed its locomotion keeps, or false. One atomic load without a hold.
bool HeldSpeed(RE::FormID actor, float& speed);
// Load: every actor's lower motion is gone, its hold too.
void Reset();

}  // namespace AnimationInjector::LowerMotion
