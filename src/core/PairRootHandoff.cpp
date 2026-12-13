#include "PCH.h"
#include "core/PairRootHandoff.h"
#include "core/PairRootExitPolicy.h"
#include <cmath>
#include <cstring>
#include <array>

namespace AnimationInjector::PairRootHandoff {
namespace {
float Length(const RE::NiPoint3& p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }
bool Finite(const RE::NiPoint3& p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
float Wrap(float angle) { return std::remainder(angle, 6.283185307f); }
// A turn below these is no turn: the root's rest is exact, the COM sways in idles.
constexpr float kRootTurn = 0.0087f;  // 0.5 degrees
constexpr float kComTurn = 0.1745f;   // 10 degrees
constexpr float kComOffset = 5.0f;    // the COM's horizontal offset that is the clip's motion
// The bone's turn about the vertical against its rest (radians, counterclockwise from above); 0 when the axis
// stands near the vertical, where its heading is not readable.
float Turn(const RE::NiAVObject& bone, const RestTurn& rest) {
    const auto now = bone.local.rotate * rest.axis;
    const auto& was = rest.direction;
    if (std::hypot(now.x, now.y) < 0.2f || std::hypot(was.x, was.y) < 0.2f) return 0;
    const float turn = std::atan2(was.x * now.y - was.y * now.x, was.x * now.x + was.y * now.y);
    return std::isfinite(turn) ? turn : 0;
}
RE::NiPoint3 TurnedFlat(const RE::NiPoint3& p, float turn) {
    const float c = std::cos(turn), s = std::sin(turn);
    return {c * p.x - s * p.y, s * p.x + c * p.y, 0};
}
// The AI session's two roles.
struct Session {
    PairedSession::Ticket ticket;
    State state;
};
std::array<Session, 2> sessions{};
}
RestTurn RestTurnFrom(float x, float y, float z, float w) {
    const float n = std::sqrt(x * x + y * y + z * z + w * w);
    if (!std::isfinite(n) || n < 1e-6f) return {};
    x /= n, y /= n, z /= n, w /= n;
    // v' = v + 2w(q x v) + 2 q x (q x v)
    const auto rotate = [&](const RE::NiPoint3& v) {
        const RE::NiPoint3 t{2 * (y * v.z - z * v.y), 2 * (z * v.x - x * v.z), 2 * (x * v.y - y * v.x)};
        return RE::NiPoint3{v.x + w * t.x + (y * t.z - z * t.y), v.y + w * t.y + (z * t.x - x * t.z),
            v.z + w * t.z + (x * t.y - y * t.x)};
    };
    RestTurn best;
    float flat = -1;
    for (const RE::NiPoint3 axis : {RE::NiPoint3{1, 0, 0}, RE::NiPoint3{0, 1, 0}, RE::NiPoint3{0, 0, 1}}) {
        const auto direction = rotate(axis);
        if (const float h = std::hypot(direction.x, direction.y); h > flat) {
            flat = h;
            best = {axis, direction};
        }
    }
    return best;
}
void Stop(State& state, const char* reason) {
    state.stopped = true;
    // left / leftTurn: what the bone still held at the last step, which the actor gives back to the pose as it ends.
    logger::info(
        "[PairRootRebase] #{} role={} stop={} started={} moved={:.5f} turned={:.1f} left={:.2f} leftTurn={:.1f}",
        state.owner, state.role, reason, state.started, state.distance, state.turned * 57.29578f,
        std::hypot(state.previous.x, state.previous.y), Wrap(state.previousYaw) * 57.29578f);
}
bool Running(const State& state) { return !state.stopped && (state.sampled || state.armed); }
void Update(State& state, std::uint64_t owner, int role, const Frame& frame) {
    if (state.owner != owner) {
        state = {};
        state.owner = owner;
        state.role = role;
    }
    state.stepTurn = 0;
    if (state.stopped) return;
    if (frame.abruptExit && !state.abruptExitSeen) {
        state.abruptExitSeen = true;
        state.abruptExitPending = true;
    }
    auto* actor = frame.actor;
    if (!actor || !actor->Is3DLoaded()) {
        Stop(state, "actor-unavailable");
        return;
    }
    {
        const bool dead = actor->IsDead(), ragdoll = actor->IsInRagdollState(), midair = actor->IsInMidair();
        const int knock = static_cast<int>(actor->AsActorState()->GetKnockState());
        // In air only counts before the handoff began on the ground: a pair that ends in the air is not rebased, but
        // the controller the pair releases reports "in air" for a moment as its end runs (11-29: the AI pair whose
        // partner ragdolled, 0.21 s into the end as the partner's clip ended, with 70 degrees left; the engine's own
        // pairs had the same at their end, NativePairEnd 10-03). Only the horizontal place and the heading are
        // handed over, so a real fall during the blend falls on.
        const bool airborne = midair && !frame.inheritedAir && !state.started;
        if (!frame.allowedExit || dead || ragdoll || airborne || knock != 0) {
            logger::info("[PairRootRebase] #{} role={} interrupted: allowed={} dead={} ragdoll={} midair={} "
                         "inheritedAir={} knock={} elapsed={:.3f}",
                owner, role, frame.allowedExit, dead, ragdoll, midair, frame.inheritedAir, knock, state.elapsed);
            Stop(state, "interrupted-or-airborne");
            return;
        }
    }
    auto* controller = actor->GetCharController();
    const auto* root = frame.root;
    if (!root || !root->parent || !controller) {
        Stop(state, "invalid-context");
        return;
    }
    // A hitch or a paused frame says nothing of the pair: that frame is skipped, the handoff goes on (11-29, a user's
    // replaced kill moves: their files loading as the scene began made one frame longer than 0.1 s, which stopped
    // both participants' handoffs for the whole pair, and every such kill move snapped back).
    if (!std::isfinite(frame.delta) || frame.delta <= 0 || frame.delta > 0.1f) {
        logger::debug("[PairRootRebase] #{} role={} frame skipped: delta={:.3f}", owner, role, frame.delta);
        return;
    }
    // Measure authored displacement and turn from the participant's skeleton rest pose.
    const auto local = root->local.translate - frame.reference;
    const float rootYaw = Turn(*root, frame.rootTurn);
    const auto* com = frame.com && frame.com->parent ? frame.com : nullptr;
    const auto comLocal = com ? com->local.translate - frame.comReference : RE::NiPoint3{};
    const float comYaw = com ? Turn(*com, frame.comTurn) : 0;
    const auto position = actor->GetPosition();
    if (!Finite(local) || !Finite(position) || !Finite(comLocal)) {
        Stop(state, "nonfinite");
        return;
    }
    const auto keep = [&] {
        state.previous = local;
        state.previousYaw = rootYaw;
        state.previousCom = comLocal;
        state.previousComYaw = comYaw;
        state.expectedActor = position;
        state.yaw = actor->GetAngleZ();
        state.actor = actor->GetHandle();
        state.copySequence = frame.sample;
    };
    if (!state.armed && !frame.exitRequested) {
        keep();
        state.sampled = true;
        return;
    }
    if (!state.armed) {
        if (frame.sample == 0) return;
        if (state.sampled) {
            // The last playing sample precedes the exit signal; do not lose the first blend step.
            state.armed = true;
        } else {
            keep();
            state.armed = true;
        }
    }
    // 12-14, a user's first-person kill moves: each ended with the view swung 14 to 63 degrees off the victim.
    if (frame.firstPerson) {
        Stop(state, "first-person-view");
        return;
    }
    if (!state.chosen) {
        // The bone that carries the clip's motion, as the pose stood when the end began.
        state.chosen = true;
        const float rootOffset = std::hypot(state.previous.x, state.previous.y);
        const float comOffset = std::hypot(state.previousCom.x, state.previousCom.y);
        if (rootOffset >= 0.01f || std::fabs(state.previousYaw) >= kRootTurn) {
            if (rootOffset > 500 || std::fabs(state.previous.z) > 2) {
                Stop(state, "unsupported-root-offset");
                return;
            }
            state.source = Source::kRoot;
        } else if (com && comOffset <= 500 &&
                   (comOffset >= kComOffset || std::fabs(state.previousComYaw) >= kComTurn)) {
            state.source = Source::kCom;
            state.previous = state.previousCom;
            state.previousYaw = state.previousComYaw;
        } else {
            Stop(state, "no-root-displacement");
            return;
        }
        logger::info("[PairRootRebase] #{} role={} armed source={} local={:.5f},{:.5f},{:.5f} turn={:.1f}", owner, role,
            state.source == Source::kCom ? "com" : "root", state.previous.x, state.previous.y, state.previous.z,
            state.previousYaw * 57.29578f);
        if (!state.sampled) return;  // this frame is the first pose; the next one begins the handoff
    }
    state.elapsed += frame.delta;
    // Accepted locomotion legitimately changes position and heading during the fade.
    // Rebase only the disappearing root delta onto the CURRENT position below.
    if (!PairRootExitMayContinue(state.actor == actor->GetHandle(), frame.locomotion,
            Length(position - state.expectedActor), actor->GetAngleZ() - state.yaw, state.elapsed, frame.exitBudget)) {
        Stop(state, "external-change-or-timeout");
        return;
    }
    if (frame.sample == state.copySequence) return;
    state.copySequence = frame.sample;
    const bool body = state.source == Source::kCom;
    if (body && !com) {
        Stop(state, "invalid-context");
        return;
    }
    const auto& bone = body ? *com : *root;
    const auto current = body ? comLocal : local;
    const float currentYaw = body ? comYaw : rootYaw;
    const float horizontal = std::hypot(current.x, current.y);
    const float previousLength = std::hypot(state.previous.x, state.previous.y);
    if (previousLength > 500 || (!body && std::fabs(state.previous.z) > 2)) {
        Stop(state, "unsupported-root-offset");
        return;
    }
    if (!body && std::fabs(current.z - state.previous.z) > 0.1f) {
        Stop(state, "not-returning-to-idle");
        return;
    }
    // The root: a bone moving or turning away is the clip's own motion still playing through the blend (an early
    // exit). Let it show: hand over nothing of that part, keep tracking, and hand over each part as it returns.
    // Position and turn are told apart, so a bone that walks back while still turning hands its walk over.
    // The COM: the body keeps where it stood and faced in the world as the end began, the whole blend through; every
    // change of it goes to the actor. Its blend is no motion to show: as the clip still turned the body, the blend
    // home flipped to the long way round, 32 degrees in a frame (11-29, the Black Prior counter cut at 2.5 of
    // 2.6 s: 134 -> 166 -> 179 -> -170 ... -> 0), and passing that through snapped the body 45 degrees.
    const float previousTurn = std::fabs(Wrap(state.previousYaw)), currentTurn = std::fabs(Wrap(currentYaw));
    const bool movingAway = !body && horizontal > previousLength + 0.05f;
    const bool turningAway = !body && currentTurn > previousTurn + 0.002f;
    if (movingAway || turningAway)
        logger::debug(
            "[PairRootRebase] #{} role={} passing authored motion: offset {:.3f}->{:.3f}{} turn {:.2f}->{:.2f}{}",
            owner, role, previousLength, horizontal, movingAway ? " (away)" : "", Wrap(state.previousYaw) * 57.29578f,
            Wrap(currentYaw) * 57.29578f, turningAway ? " (away)" : "");
    // Transfer only the disappearing offset and turn; leave the animation pose intact. The actor turns by what the
    // bone gives up, and moves so the bone keeps its place in the world:
    //   P' = P + R (base + previous) - R Rz(turn) (base + current), base = the bone's rest (and, for the COM, the
    //   root's own offset under it), R and scale = the bone's parent in the world.
    // A part moving away counts as unchanged: its turn is 0, its offset the previous one (turning about the bone).
    const float turn = turningAway ? 0.0f : Wrap(state.previousYaw - currentYaw);
    auto base = body ? frame.comReference + root->local.translate : frame.reference;
    base.z = 0;
    auto before = base + state.previous, after = base + (movingAway ? state.previous : current);
    before.z = after.z = 0;
    const auto difference = before - TurnedFlat(after, turn);
    auto displacement = (bone.parent->world.rotate * difference) * bone.parent->world.scale;
    // A step's turn: the COM's blend can flip 32 degrees in a frame (above), which the body keeps through.
    const float stepTurn = body ? 1.2f : 0.6f;
    if (!Finite(displacement) || std::fabs(displacement.z) > 0.5f || !std::isfinite(turn) ||
        (!state.abruptExitPending && (Length(displacement) > 40 || std::fabs(turn) > stepTurn)) ||
        state.distance + Length(displacement) > 550) {
        Stop(state, "unsupported-step");
        return;
    }
    displacement.z = 0;
    if (Length(displacement) > 0.0001f || std::fabs(turn) > 0.00001f) {
        if (state.abruptExitPending && (Length(displacement) > 40 || std::fabs(turn) > 0.6f || horizontal < 0.01f)) {
            logger::info("[PairRootRebase] #{} role={} movement-cancel handoff remaining={:.5f} turn={:.1f}", owner,
                role, Length(displacement), turn * 57.29578f);
            state.abruptExitPending = false;
        }
        const auto target = position + displacement;
        if (Length(displacement) > 0.0001f) {
            const float scale = RE::bhkWorld::GetWorldScale();
            // Same center/warp arguments as the observed native ragdoll position handoff.
            // This is position rebasing, not swept collision movement.
            controller->SetPositionImpl(
                RE::hkVector4(target.x * scale, target.y * scale, target.z * scale, 0), true, false);
            actor->TESObjectREFR::SetPosition(target);
        }
        if (std::fabs(turn) > 0.00001f) {
            // A counterclockwise turn of the body is a smaller heading (Skyrim's heading turns clockwise).
            actor->SetHeading(actor->GetAngleZ() - turn);
            state.turned -= turn;
            state.stepTurn -= turn;
        }
        // Into the 3D this frame: the pose this frame already gave its offset back, and drawn with the actor's old
        // place it jumps by a step and comes back the next frame, every frame of the blend (11-29: the body shook
        // through the COM's end, a step being up to 11 degrees about a body 40 units out; the pair start's
        // placement does the same, NativePairAlignment::Place).
        actor->Update3DPosition(true);
        RE::hkVector4 physical;
        controller->GetPositionImpl(physical, true);
        const float inv = RE::bhkWorld::GetWorldScaleInverse();
        const RE::NiPoint3 cc{
            physical.quad.m128_f32[0] * inv, physical.quad.m128_f32[1] * inv, physical.quad.m128_f32[2] * inv};
        state.expectedActor = actor->GetPosition();
        state.yaw = actor->GetAngleZ();
        state.started = true;
        state.distance += Length(displacement);
        logger::debug(
            "[PairRootRebase] #{} role={} step local={:.5f},{:.5f} delta={:.5f},{:.5f} turn={:.2f} yaw={:.2f} "
            "heading={:.2f} actor={:.5f},{:.5f} cc={:.5f},{:.5f}",
            owner, role, current.x, current.y, displacement.x, displacement.y, turn * 57.29578f,
            Wrap(currentYaw) * 57.29578f, state.yaw * 57.29578f, state.expectedActor.x, state.expectedActor.y, cc.x,
            cc.y);
        if (Length(state.expectedActor - target) > 0.25f || std::hypot(cc.x - target.x, cc.y - target.y) > 0.25f) {
            Stop(state, "placement-mismatch");
            return;
        }
    }
    state.previous = current;
    state.previousYaw = currentYaw;
    // The COM is home when the end's blend is over (the pair clip left the graph): what it holds then is the idle's
    // own stance (a combat idle turns the body some 30 degrees), and the idle's and the walk's sway after it are no
    // pair's (11-29: tracked 2 s past a kill move, 72 units and 34 degrees of walking handed over). The root's rest
    // is exact.
    if (body ? frame.clipGone || (horizontal < 2.0f && std::fabs(Wrap(currentYaw)) < 0.035f)
             : horizontal < 0.01f && std::fabs(Wrap(currentYaw)) < 0.002f)
        Stop(state, "complete");
}

void Reset() { sessions = {}; }
bool Busy(PairedSession::Ticket ticket) {
    for (const auto& session : sessions)
        if (session.ticket == ticket && Running(session.state)) return true;
    return false;
}
void Cancel(int role) {
    if (role >= 0 && role < 2 && !sessions[role].state.stopped) {
        sessions[role].state.role = role;
        Stop(sessions[role].state, "actor-or-scene-unavailable");
    }
}
void Update(PairedSession::Ticket ticket, int role, RE::Actor* actor, RE::NiAVObject* root, const char* file,
    float clipTime, float duration, float delta, bool allowedExit, std::uint64_t copySequence, bool exitRequested,
    float exitBudget, const RE::NiPoint3& referenceTranslation, bool abruptExit, bool locomotion, bool inheritedAir,
    const RestTurn& rootTurn, RE::NiAVObject* com, const RE::NiPoint3& comReference, const RestTurn& comTurn,
    bool clipGone, bool firstPerson) {
    if (role < 0 || role >= 2) return;
    auto& session = sessions[role];
    if (!(session.ticket == ticket)) session = {ticket, {}};
    // The caller owns session lifetime; the file and clip time are kept for its logs only.
    (void)file;
    (void)clipTime;
    (void)duration;
    // A request number of 0 is never issued; the state's owner 0 means "none yet".
    Update(session.state, ticket.request ? ticket.request : ~std::uint64_t{0}, role,
        Frame{actor, root, referenceTranslation, delta, allowedExit, copySequence, exitRequested, exitBudget,
            abruptExit, locomotion, inheritedAir, rootTurn, com, comReference, comTurn, clipGone, firstPerson});
}
float StepTurn(int role) { return role >= 0 && role < 2 ? sessions[role].state.stepTurn : 0.0f; }
}
