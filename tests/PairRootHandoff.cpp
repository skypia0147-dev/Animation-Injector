#include "PCH.h"
#include "core/PairRootHandoff.h"
#include "runtime/PairStartAir.h"
#include <iostream>
#include <cstdlib>
#include <vector>
using namespace AnimationInjector;
namespace S = PairRootHandoff;
void check(bool v, const char* message) {
    if (!v) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }
const char* file = "Animations\\ComboTest1\\Grapple_Test.hkx";
int main() {
    RE::Actor a, b;
    b.id = 2;
    RE::NiAVObject parent, ra, rb;
    ra.parent = rb.parent = &parent;
    auto call = [&](int role, RE::Actor& actor, RE::NiAVObject& root, float y, unsigned seq, bool allowed = true,
                    unsigned request = 1) {
        root.local.translate.y = y;
        S::Update({1, request}, role, &actor, &root, file, 1.95f, 2, .01f, allowed, seq, true, 2.0f);
    };
    S::Reset();
    call(0, a, ra, -100, 1);
    call(1, b, rb, 80, 1);
    call(0, a, ra, -70, 2);
    call(1, b, rb, 50, 2);
    check(near(a.position.y, -30) && near(b.position.y, 30), "roles contaminated");
    const int writes = a.writes;
    call(0, a, ra, -70, 2);
    check(a.writes == writes, "duplicate sequence moved twice");
    call(0, a, ra, -35, 3);
    call(1, b, rb, 25, 3);
    call(0, a, ra, 0, 4);
    call(1, b, rb, 0, 4);
    check(near(a.position.y, -100) && near(b.position.y, 80), "two role endpoints");
    call(0, a, ra, -10, 5);
    check(near(a.position.y, -100), "completed role kept moving");
    // Reset never restores an old position or controller value.
    auto old = a.position;
    int wc = a.controller.writes;
    S::Reset();
    check(near(a.position.y, old.y) && a.controller.writes == wc, "reset wrote engine state");
    call(0, a, ra, -80, 1, true, 2);
    call(1, b, rb, 80, 1, true, 2);
    a.dead = true;
    call(0, a, ra, -50, 2, true, 2);
    call(1, b, rb, 50, 2, true, 2);
    check(near(a.position.y, old.y) && near(b.position.y, 110), "death stopped wrong role");
    a.dead = false;
    call(0, a, ra, -20, 3, true, 2);
    check(near(a.position.y, old.y), "dead session resumed");
    S::Reset();
    call(0, a, ra, -80, 1);
    a.ragdoll = true;
    call(0, a, ra, -40, 2);
    check(near(a.position.y, old.y), "ragdoll wrote position");
    a.ragdoll = false;
    S::Reset();
    call(0, a, ra, -80, 1);
    call(0, a, ra, -40, 2, false);
    check(near(a.position.y, old.y), "cancel wrote position");
    S::Reset();
    call(0, a, ra, -80, 1);
    S::Cancel(0);
    call(0, a, ra, -40, 2);
    check(near(a.position.y, old.y), "3D loss resumed");
    S::Reset();
    call(0, a, ra, 0, 1);
    call(0, a, ra, 0, 2);
    check(near(a.position.y, old.y), "stationary root moved");
    S::Reset();
    call(0, a, ra, -80, 1);
    a.position.x += 10;
    call(0, a, ra, -40, 2);
    check(near(a.position.y, old.y), "external movement overwritten");
    S::Reset();
    a.position = {};
    ra.local.translate = {0, -100, 0};
    S::Update({2, 1}, 0, &a, &ra, file, 0.1f, 10, .01f, true, 1, false, 4);
    ra.local.translate.y = -140;
    S::Update({2, 1}, 0, &a, &ra, file, 0.2f, 10, .01f, true, 2, false, 4);
    check(near(a.position.y, 0), "playing pose was treated as exit");
    ra.local.translate.y = -120;
    S::Update({2, 1}, 0, &a, &ra, file, 0.21f, 10, .01f, true, 3, true, 4);
    check(near(a.position.y, -20), "first early-exit blend step was lost");
    for (unsigned i = 1; i <= 300; ++i) {
        ra.local.translate.y = -120.0f * (1.0f - i / 300.0f);
        S::Update({2, 1}, 0, &a, &ra, file, .21f, 10, .01f, true, i + 3, true, 4);
    }
    check(near(a.position.y, -140), "three-second early exit did not complete");
    // Different nonzero rest poses must finish independently, including crossing zero.
    S::Reset();
    a.position = {};
    b.position = {};
    const RE::NiPoint3 refs[2] = {{0, 0.136101f, 0}, {0, -2.545135f, 0}};
    for (unsigned step = 0; step <= 20; ++step) {
        for (int role = 0; role < 2; ++role) {
            auto& actor = role == 0 ? a : b;
            auto& root = role == 0 ? ra : rb;
            root.local.translate = refs[role];
            root.local.translate.y += (role == 0 ? -10.0f : 10.0f) * (1.0f - step / 20.0f);
            S::Update({3, 1}, role, &actor, &root, file, 1, 2, .01f, true, step + 1, true, 2, refs[role]);
        }
    }
    check(near(a.position.y, -10) && near(b.position.y, 10), "creature rest offsets lost displacement");
    check(!S::Busy({3, 1}), "nonzero rest pose did not complete");
    S::Reset();
    int before = a.writes;
    ra.local.translate = refs[0];
    S::Update({3, 2}, 0, &a, &ra, file, 1, 2, .01f, true, 1, true, 2, refs[0]);
    check(a.writes == before && !S::Busy({3, 2}), "rest pose was treated as authored motion");

    // An explicitly cancelled exit may collapse the remaining offset in one copy.
    S::Reset();
    a.position = {};
    b.position = {};
    auto abrupt = [&](int role, RE::Actor& actor, RE::NiAVObject& root, float y, unsigned seq, bool exiting,
                      bool cancel, unsigned request = 1) {
        root.local.translate = {0, y, 0};
        S::Update({4, request}, role, &actor, &root, file, 1, 2, .01f, true, seq, exiting, 4, {}, cancel);
    };
    abrupt(0, a, ra, -440, 1, false, false);
    abrupt(1, b, rb, 440, 1, false, false);
    abrupt(0, a, ra, -430, 2, true, false);
    abrupt(0, a, ra, -430, 2, true, true);  // Intent can arrive before the next pose copy.
    abrupt(0, a, ra, -425, 3, true, true);  // A final normal copy must not consume the large-step allowance.
    abrupt(0, a, ra, 0, 4, true, true);
    check(near(a.position.y, -440), "movement cancellation lost remaining root displacement");
    int once = a.writes;
    abrupt(0, a, ra, 0, 5, true, true);
    check(a.writes == once, "cancel applied twice");
    abrupt(1, b, rb, 0, 2, true, false);
    check(near(b.position.y, 0), "cancel permission leaked to other role");
    // Either paired role can be the player; regular exits retain their step guard.
    S::Reset();
    a.position = {};
    b.position = {};
    abrupt(1, b, rb, 440, 1, false, false);
    abrupt(1, b, rb, 0, 2, true, true);
    check(near(b.position.y, 440), "target-role movement cancellation failed");
    abrupt(0, a, ra, -440, 1, false, false, 2);
    abrupt(0, a, ra, 0, 2, true, false, 2);
    check(near(a.position.y, 0), "new session inherited cancellation allowance");
    S::Reset();
    a.position = {};
    abrupt(0, a, ra, -600, 1, false, false);
    abrupt(0, a, ra, 0, 2, true, true);
    check(near(a.position.y, 0), "cancel bypassed maximum root offset guard");
    S::Reset();
    a.position = {};
    abrupt(0, a, ra, -440, 1, false, false);
    a.position.x = 20;
    abrupt(0, a, ra, 0, 2, true, true);
    check(near(a.position.y, 0), "cancel bypassed external movement guard");

    // A pair linked straight after another starts with the controller the old exit left in
    // air; that state stays frozen while the new pair holds the actor.
    using PairStartAir::Exit;
    check(PairStartAir::Inherited(true, true, Exit{true, 0.2f}), "linked pair air not inherited");
    check(!PairStartAir::Inherited(false, true, Exit{true, 0.2f}), "grounded start marked inherited");
    check(!PairStartAir::Inherited(true, false, Exit{true, 0.2f}), "another actor's exit inherited");
    check(!PairStartAir::Inherited(true, true, Exit{false, 0.2f}), "airborne pair's exit treated as ground");
    check(!PairStartAir::Inherited(true, true, Exit{true, 1.5f}), "stale exit inherited");
    check(!PairStartAir::Inherited(true, true, Exit{}), "air without a previous pair inherited");
    auto held = [&](float y, unsigned seq, bool inherited) {
        ra.local.translate = {0, y, 0};
        S::Update({5, 1}, 0, &a, &ra, file, 1.95f, 2, .01f, true, seq, true, 2.0f, {}, false, false, inherited);
    };
    S::Reset();
    a.position = {};
    a.air = true;
    held(-80, 1, true);
    held(-40, 2, true);
    check(near(a.position.y, -40), "inherited air stopped the handoff");
    S::Reset();
    a.position = {};
    held(-80, 1, false);
    held(-40, 2, false);
    check(near(a.position.y, 0), "real air wrote position");
    a.air = false;
    // In air once the handoff runs on the ground: the released controller's moment in the air (11-29, the AI pair
    // whose partner ragdolled: stopped 0.21 s into the end with 70 degrees left). The handoff goes on.
    {
        S::Reset();
        a.position = {};
        held(-80, 1, false);
        held(-60, 2, false);
        a.air = true;
        held(-40, 3, false);
        held(-20, 4, false);
        a.air = false;
        held(0, 5, false);
        check(near(a.position.y, -80), "a moment in the air after the handoff began stopped it");
    }

    // A kill move the engine started (NativePairEnd, traced in game 2026-10-03): the clip walks the root to -110,
    // the frozen controller reports "in air" for one frame before the end, the end begins in the clip's last
    // 0.1 s, the root holds, then blends back about 8 a frame. The actor ends where the root ended.
    auto native = [&](bool ignoreAir) {
        S::State state;
        a.position = {};
        a.air = false;
        std::uint64_t sample = 0;
        auto frame = [&](float y, bool ending) {
            ra.local.translate = {0, y, 0};
            S::Update(state, 7, 0, S::Frame{&a, &ra, {}, .01f, true, ++sample, ending, 2.0f, false, true, ignoreAir});
        };
        for (float y = 0; y > -110; y -= 2.75f) frame(y, false);
        a.air = true;  // one frame, 0.3 s before the end
        frame(-109.91f, false);
        a.air = false;
        for (int i = 0; i < 30; ++i) frame(-109.91f, false);
        for (int i = 0; i < 10; ++i) frame(-109.91f, true);  // the last 0.1 s and the held end pose
        for (float y = -109.91f; y < 0; y += 8.0f) frame(y, true);
        frame(0, true);
        return state;
    };
    const auto kept = native(true);
    check(kept.stopped && near(a.position.y, -109.91f), "native kill move lost its end position");
    const auto strict = native(false);
    check(strict.stopped && near(a.position.y, 0), "the frozen air frame did not stop the strict handoff");
    // The air exemption must not weaken the other interruption guards (native and
    // AI policy).
    for (const bool inherited : {false, true}) {
        for (int reason = 0; reason < 4; ++reason) {
            S::State state;
            RE::Actor actor;
            ra.local.translate = {0, -80, 0};
            S::Update(state, 10, 0, S::Frame{&actor, &ra, {}, .01f, true, 1, false, 2, false, true, inherited});
            actor.dead = reason == 0;
            actor.ragdoll = reason == 1;
            actor.state.knock = reason == 2 ? 1 : 0;
            ra.local.translate.y = -40;
            S::Update(state, 10, 0, S::Frame{&actor, &ra, {}, .01f, reason != 3, 2, true, 2, false, true, inherited});
            check(state.stopped && actor.writes == 0 && actor.controller.writes == 0,
                "air exemption bypassed death/ragdoll/knock/cancellation");
        }
    }
    // Once complete, later frames cannot reapply the displacement; a new owner
    // can start normally.
    for (const bool inherited : {false, true}) {
        S::State state;
        RE::Actor actor;
        auto frame = [&](float y, unsigned owner, unsigned sample) {
            ra.local.translate = {0, y, 0};
            S::Update(state, owner, 0, S::Frame{&actor, &ra, {}, .01f, true, sample, true, 2, false, true, inherited});
        };
        frame(-80, 11, 1);
        frame(-40, 11, 2);
        frame(0, 11, 3);
        const int completedWrites = actor.writes;
        for (unsigned i = 4; i < 355; ++i) frame(i % 2 ? -80.0f : 0.0f, 11, i);
        check(near(actor.position.y, -80) && actor.writes == completedWrites,
            "completed handoff reapplied during 3.5 seconds of later frames");
        frame(-40, 12, 1);
        frame(0, 12, 2);
        check(state.stopped && near(actor.position.y, -120), "new owner inherited stopped state");
    }
    // World-space direction and scale must follow each participant's parent transform.
    for (const float yaw : {0.0f, 1.570796327f, 3.141592654f, -1.570796327f}) {
        for (const float scale : {1.0f, 1.25f}) {
            for (const float offset : {-80.0f, 80.0f}) {
                S::State state;
                RE::Actor actor;
                parent.world.rotate.yaw = yaw;
                parent.world.scale = scale;
                for (unsigned step = 0; step <= 4; ++step) {
                    ra.local.translate = {0, offset * (1.0f - step / 4.0f), 0};
                    S::Update(
                        state, 13, 0, S::Frame{&actor, &ra, {}, .01f, true, step + 1, true, 2, false, true, true});
                }
                check(state.stopped && near(actor.position.x, -std::sin(yaw) * offset * scale) &&
                          near(actor.position.y, std::cos(yaw) * offset * scale),
                    "rotated or scaled participant lost its signed end displacement");
            }
        }
    }
    parent.world = {};
    // Engine-authored movement with no residual local root is already in actor position.
    // A root handoff must neither add that movement again nor restore the pair's start.
    for (const bool inherited : {false, true}) {
        S::State state;
        RE::Actor actor;
        ra.local.translate = {};
        for (unsigned step = 1; step <= 8; ++step) {
            actor.position = {step * 10.0f, step * -15.0f, 0};
            S::Update(state, 14, 0, S::Frame{&actor, &ra, {}, .01f, true, step, step >= 5, 2, false, true, inherited});
        }
        check(actor.writes == 0 && actor.controller.writes == 0 && near(actor.position.y, -120),
            "root-neutral engine movement was applied twice or restored");
    }
    // Locomotion during/after a fade is additive; no historical actor anchor is restored.
    for (const bool inherited : {false, true}) {
        S::State state;
        RE::Actor actor;
        ra.local.translate = {0, -80, 0};
        S::Update(state, 15, 0, S::Frame{&actor, &ra, {}, .01f, true, 1, false, 2, false, true, inherited});
        for (unsigned step = 1; step <= 4; ++step) {
            actor.position.x += 5;
            actor.position.y += 3;
            actor.yaw += .2f;
            ra.local.translate.y = -80.0f + step * 20.0f;
            S::Update(state, 15, 0, S::Frame{&actor, &ra, {}, .01f, true, step + 1, true, 2, false, true, inherited});
        }
        check(state.stopped && near(actor.position.x, 20) && near(actor.position.y, -68),
            "locomotion during fade lost input or root displacement");
        const int completedWrites = actor.writes;
        actor.position.x += 7;
        actor.position.y += 9;
        S::Update(state, 15, 0, S::Frame{&actor, &ra, {}, .01f, true, 6, true, 2, false, true, inherited});
        check(actor.writes == completedWrites && near(actor.position.x, 27) && near(actor.position.y, -59),
            "ordinary movement after completion was overwritten");
    }
    // The rest axis the turn is read against: the bone axis most horizontal at rest (11-29).
    {
        const auto identity = S::RestTurnFrom(0, 0, 0, 1);
        check(near(identity.axis.x, 1) && near(identity.direction.x, 1), "identity rest picked a vertical axis");
        const float h = std::sqrt(.5f);  // 90 degrees about Y: X points down, Y and Z lie level
        const auto aboutY = S::RestTurnFrom(0, h, 0, h);
        check(near(aboutY.axis.x, 0) && near(std::hypot(aboutY.direction.x, aboutY.direction.y), 1),
            "a vertical rest axis was chosen");
    }
    // The engine sets the bones' parent from the actor's heading each frame: a counterclockwise world turn of
    // -heading (Skyrim's heading turns clockwise). The tests below do the same after each step.
    auto follow = [](RE::NiAVObject& node, const RE::Actor& actor) { node.world.rotate.yaw = -actor.yaw; };
    // A root that turned hands its turn over: the actor ends facing where the root faced (11-29).
    {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root;
        root.parent = &npc;
        for (unsigned step = 0; step <= 10; ++step) {
            root.local.rotate.yaw = 0.6f * (1.0f - step / 10.0f);
            follow(npc, actor);
            S::Update(state, 20, 0, S::Frame{&actor, &root, {}, .01f, true, step + 1, true, 2, false, false, false});
        }
        check(state.stopped && near(actor.yaw, -0.6f) && near(actor.position.x, 0) && near(actor.position.y, 0),
            "the root's turn was not handed to the heading, or its own turn read as an outside change");
    }
    // A clip whose motion is on the body (the root stays; the COM turned 162 degrees and walked back 39, as Black
    // Prior's counter): the actor ends where the COM stood, facing where it faced.
    {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root, com;
        root.parent = &npc;
        com.parent = &root;
        const RE::NiPoint3 rest{0, 0, 68};
        const float turn = 162.0f / 57.29578f;
        RE::NiPoint3 world0{};
        for (unsigned step = 0; step <= 12; ++step) {
            const float left = 1.0f - (step < 2 ? 0.0f : (step - 2) / 10.0f);  // two held frames, then the blend
            com.local.translate = {0, -39.0f * left, 68};
            com.local.rotate.yaw = turn * left;
            follow(npc, actor);
            root.world.rotate.yaw = npc.world.rotate.yaw;
            S::Update(state, 21, 0,
                S::Frame{
                    &actor, &root, {}, .01f, true, step + 1, step >= 1, 2, false, false, false, {}, &com, rest, {}});
            // Where the body stands in the world with the actor as the step left it (the engine's next pose).
            RE::Matrix heading;
            heading.yaw = -actor.yaw;
            const auto bodyWorld =
                actor.position + heading * RE::NiPoint3{com.local.translate.x, com.local.translate.y, 0};
            if (step == 0) world0 = bodyWorld;
            check(near(bodyWorld.x, world0.x) && near(bodyWorld.y, world0.y), "the body moved in the world mid-blend");
        }
        check(state.stopped && state.source == S::Source::kCom, "the COM was not taken when the root stays");
        check(near(actor.yaw, -turn) && near(actor.position.x, world0.x) && near(actor.position.y, world0.y),
            "the actor did not end where and as the body ended");
    }
    // A pair cut before its clip ends (the Black Prior counter at 2.5 of 2.6 s, the partner ragdolled): the body
    // keeps where it stood and faced in the world as the end began, the whole blend through, and the actor ends so.
    // turns: the COM's turn per step in degrees, the first as the end begins; its offset goes home with the steps.
    const auto bodyHeld = [&](const std::vector<float>& turns, const char* what) {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root, com;
        root.parent = &npc;
        com.parent = &root;
        const float deg = 1.0f / 57.29578f;
        float body0 = 0;
        RE::NiPoint3 place0{};
        for (std::size_t step = 0; step < turns.size(); ++step) {
            const float left = 1.0f - static_cast<float>(step) / static_cast<float>(turns.size() - 1);
            com.local.rotate.yaw = turns[step] * deg;
            com.local.translate = {3.5f * left, -43.8f * left, 68};
            follow(npc, actor);
            root.world.rotate.yaw = npc.world.rotate.yaw;
            S::Update(state, 23, 0,
                S::Frame{&actor, &root, {}, .01f, true, step + 1, step >= 1, 2, false, false, false, {}, &com,
                    {0, 0, 68}, {}});
            // The body in the world as the engine draws the next pose: facing (counterclockwise) and place.
            RE::Matrix heading;
            heading.yaw = -actor.yaw;
            const float body = -actor.yaw + com.local.rotate.yaw;
            const auto place = actor.position + heading * RE::NiPoint3{com.local.translate.x, com.local.translate.y, 0};
            if (step == 0) body0 = body, place0 = place;
            // Until it completes: what is left then (under 2 degrees, 2 units) is the idle's own sway.
            if (!state.stopped)
                check(std::fabs(std::remainder(body - body0, 6.2831853f)) < 1e-3f && near(place.x, place0.x) &&
                          near(place.y, place0.y),
                    what);
        }
        check(state.stopped && state.started && state.source == S::Source::kCom, what);
        check(std::fabs(std::remainder(-actor.yaw - body0, 6.2831853f)) < 2.5f * deg, what);
    };
    {
        // The clip still turning the body 108 degrees a second while the blend takes it home the short way.
        std::vector<float> turns;
        for (int i = 0; i <= 31; ++i) {
            const float t = i * .01f, x = std::fmin(t / .3f, 1.0f), w = 1.0f - x * x * (3 - 2 * x);
            turns.push_back(std::fmin(140.5f + 108.0f * t, 161.0f) * w);
        }
        bodyHeld(turns, "a COM still turning through the blend moved the body or stopped the handoff");
    }
    // The blend flipped to the long way round as the clip turned on (11-29 in game, the COM's turn step by step).
    bodyHeld(
        {139.5f, 140.56f, 141.27f, 141.25f, 140.51f, 139.05f, 136.83f, 133.82f, 166.30f, 173.16f, -179.10f, -170.49f,
            -161.05f, -150.89f, -140.17f, -129.11f, -117.98f, -107.05f, -96.57f, -86.73f, -77.68f, -69.52f, -61.0f,
            -53.0f, -45.0f, -38.0f, -31.0f, -25.0f, -19.0f, -14.0f, -9.0f, -5.0f, -2.0f, -0.5f, 0.0f},
        "the blend's flip to the long way round moved the body or stopped the handoff");
    // The COM is home when the pair clip leaves the graph (the end's blend is over): the combat idle's own turn of the
    // body stays the pose's, and the idle's and the walk's sway after it are not handed over (11-29: 2 s past a kill
    // move). Each update reports the heading it turned, which the caller gives the camera.
    {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root, com;
        root.parent = &npc;
        com.parent = &root;
        const float deg = 1.0f / 57.29578f;
        const float turns[] = {100, 70, 40, 30};  // the blend lands on a combat idle turned 30 degrees
        for (unsigned step = 0; step < 4; ++step) {
            com.local.rotate.yaw = turns[step] * deg;
            follow(npc, actor);
            root.world.rotate.yaw = npc.world.rotate.yaw;
            S::Update(state, 24, 0,
                S::Frame{&actor, &root, {}, .01f, true, step + 1, step >= 1, 2, false, false, false, {}, &com,
                    {0, 0, 68}, {}, step == 3});
            // Skyrim's heading turns clockwise: the body's 30 degrees back counterclockwise are -30 of heading.
            if (step == 2) check(near(state.stepTurn, -30 * deg), "the step's heading turn was not reported");
        }
        check(state.stopped && near(-actor.yaw, 70 * deg), "the COM was not home when the pair clip left");
        // Every step goes into the 3D in its own frame (else the body shakes a step each frame).
        check(actor.updates == actor.turns && actor.turns > 0, "a step was not put into the 3D at once");
        const int turnsBefore = actor.turns;
        com.local.rotate.yaw = 10 * deg;  // the idle sways on
        S::Update(state, 24, 0,
            S::Frame{&actor, &root, {}, .01f, true, 5, true, 2, false, false, false, {}, &com, {0, 0, 68}, {}, true});
        check(actor.turns == turnsBefore && state.stepTurn == 0, "the idle's sway after the end was handed over");
    }
    // A hitch (a frame over 0.1 s, the clips loading as the scene began) or a paused frame is skipped: the handoff goes
    // on and the actor still ends where the root ended (11-29: a user's kill moves stopped for the whole pair).
    {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root;
        root.parent = &npc;
        const float deltas[] = {.25f, 0.0f, .01f, .01f, .5f, .01f, .01f};
        const float ys[] = {-80, -80, -80, -60, -40, -20, 0};
        for (unsigned step = 0; step < 7; ++step) {
            root.local.translate = {0, ys[step], 0};
            S::Update(state, 25, 0,
                S::Frame{&actor, &root, {}, deltas[step], true, step + 1, step >= 3, 2, false, false, false});
        }
        check(state.stopped && state.started && near(actor.position.y, -80),
            "a hitch or a paused frame stopped the handoff");
    }
    // In first person the body's motion stays off the view: no move and no turn, from the end's first frame or from
    // the moment the player looks through their eyes. While the pair still plays, first person stops nothing.
    for (const unsigned from : {0u, 3u}) {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root, com;
        root.parent = &npc;
        com.parent = &root;
        const float turns[] = {1.1f, 1.1f, .8f, .5f, .2f, 0};
        float turned = 0;
        for (unsigned step = 0; step < 6; ++step) {
            com.local.translate = {0, turns[step] * 20, 68};
            com.local.rotate.yaw = turns[step];
            const bool first = from == 0 || step >= from;
            S::Update(state, 26, 0,
                S::Frame{&actor, &root, {}, .01f, true, step + 1, step >= 1, 2, false, false, false, {}, &com,
                    {0, 0, 68}, {}, false, first});
            if (step == 0) check(!state.stopped, "first person stopped the handoff before the pair's end");
            if (step + 1 == from) turned = actor.yaw;
            if (first && step >= 1) check(state.stopped && state.stepTurn == 0, "a first-person end went on");
        }
        check(near(actor.yaw, turned) && (from == 0 ? actor.turns == 0 && actor.writes == 0 : turned != 0),
            "a first-person end moved or turned the player");
    }
    // An idle's sway of the COM is no motion: nothing moves.
    {
        S::State state;
        RE::Actor actor;
        RE::NiAVObject npc, root, com;
        root.parent = &npc;
        com.parent = &root;
        for (unsigned step = 0; step <= 4; ++step) {
            com.local.translate = {1.5f, -2.0f, 68};
            com.local.rotate.yaw = .05f;
            S::Update(state, 22, 0,
                S::Frame{
                    &actor, &root, {}, .01f, true, step + 1, true, 2, false, false, false, {}, &com, {0, 0, 68}, {}});
        }
        check(state.stopped && actor.writes == 0 && actor.turns == 0 && actor.controller.writes == 0,
            "an idle's COM sway was handed over");
    }
    std::cout
        << "PairRootHandoff: role isolation, duplicate samples, completion, reset, death, ragdoll, cancellation, 3D loss, zero displacement, external movement, playing samples, early exit, long blend, inherited air, a native kill move end, root turn, COM motion, a COM turning through the blend, the blend's flip, a moment in the air and idle sway passed\n";
}
