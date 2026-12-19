// <Locomotion> (runtime/LadderSpec.h): what the parser reads, what it rejects, and which file's is used (the
// locomotion file's alone).
#include "Settings.h"
#include "declarations/XmlV2.h"
#include "runtime/EventRegistrySpec.h"
#include "runtime/LadderSpec.h"
#include "runtime/MoveHold.h"
#include "runtime/GaitShare.h"
#include "runtime/StartShare.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace AnimationInjector;
namespace {
unsigned checks = 0;
void Check(bool b, const char* text) {
    ++checks;
    if (!b) throw std::runtime_error(text);
}
struct Parsed {
    bool ok = false;
    std::vector<ActionSpec> actions;
    std::vector<EventRuleSpec> events;
    LocomotionSpec locomotion;
    TreeUse Use(TreeWeapon w) const { return locomotion.Use(w); }
    bool Applies(LadderSet s) const { return locomotion.Applies(s); }
    std::string error;
};
Parsed Parse(const std::string& body) {
    const std::string xml = "<AnimationSet version='6' id='Test'>" + body + "</AnimationSet>";
    pugi::xml_document doc;
    doc.load_string(xml.c_str());
    Parsed p;
    std::string mod;
    p.ok =
        XmlV2::Compile(doc, "test.xml", p.actions, p.events, p.locomotion, mod, p.error, Declarations::ResolveKeyName);
    return p;
}
bool Rejected(const std::string& body) { return !Parse(body).ok; }
bool Near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) < within; }
void WriteFile(const std::filesystem::path& file, const std::string& id, const std::string& body) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<AnimationSet version=\"6\" id=\"" << id << "\">" << body
        << "</AnimationSet>\n";
}
}  // namespace

int main() {
    const auto root =
        std::filesystem::temp_directory_path() / (L"ai-ladders-" + std::to_wstring(::GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    try {
        // Names: XML values, blender names, case-sensitive values.
        Check(LadderBlenderName(LadderSet::k1HM, LadderDirection::kForward) == "1HM_ForwardBlend", "1HM forward");
        Check(LadderBlenderName(LadderSet::kSheathed, LadderDirection::kBackwardLeft) == "MT_BackwardLeftBlend",
            "Sheathed is the MT_ prefix");
        Check(LadderBlenderName(LadderSet::kMagicCast, LadderDirection::kForwardRight) == "MagicCast_ForwardRightBlend",
            "MagicCast forward right");
        Check(
            ParseLadderSet("CrossBow") == LadderSet::kCrossBow && !ParseLadderSet("crossbow") && !ParseLadderSet("MT"),
            "set values are the XML names, case-sensitive");
        Check(LadderNames::kSets.size() == kLadderSetCount, "the set count");
        for (std::size_t i = 0; i < LadderNames::kSets.size(); ++i)
            Check(ParseLadderSet(LadderSetName(static_cast<LadderSet>(i))) == static_cast<LadderSet>(i),
                "every set name round-trips");
        Check(LadderBlenderName(LadderSet::kBlock2HM, LadderDirection::kLeft) == "2HM_LeftBlend" &&
                  LadderBlenderName(LadderSet::kBlockSneak, LadderDirection::kBackward) == "Sneak_BackwardBlend" &&
                  LadderBlenderName(LadderSet::kBlock2HW, LadderDirection::kRight) == "2HW_RightBlend" &&
                  LadderBlenderName(LadderSet::kH2H, LadderDirection::kForward) == "H2H_ForwardBlend",
            "Block sets name the ordinary blenders; the own trees' sets their own");
        Check(LadderInBlock(LadderSet::kBlock1HM) && LadderInBlock(LadderSet::kBlockH2H) &&
                  !LadderInBlock(LadderSet::kSneak) && !LadderInBlock(LadderSet::k2HM),
            "only the Block sets are the block graph's");
        Check(TreeKindOf(TreeWeapon::kH2H).from == "1HM" && TreeKindOf(TreeWeapon::kH2H).handType == 0 &&
                  TreeKindOf(TreeWeapon::k2HW).from == "2HM" && TreeKindOf(TreeWeapon::k2HW).handType == 6 &&
                  TreeKindOf(TreeWeapon::kH2H).set == LadderSet::kH2H &&
                  TreeKindOf(TreeWeapon::k2HW).blockSet == LadderSet::kBlock2HW,
            "what each weapon's tree copies");

        // An empty <Locomotion/> is every set of the vanilla trees; no file declares nothing.
        {
            const auto none = Parse(R"(<Action id="A" clip="a.hkx"/>)");
            Check(none.ok && none.locomotion.Empty() && !none.Applies(LadderSet::k1HM), "no <Locomotion>: vanilla");
            const auto all = Parse("<Locomotion/>");
            Check(all.ok && all.actions.empty() && all.events.empty() && !all.locomotion.Empty(),
                "a locomotion-only file parses");
            Check(all.locomotion.sourceName == "test.xml", "it names its file");
            for (const auto set : {LadderSet::k1HM, LadderSet::k2HM, LadderSet::kBow, LadderSet::kCrossBow,
                     LadderSet::kMagic, LadderSet::kMagicCast, LadderSet::kSheathed, LadderSet::kSneak,
                     LadderSet::kBlock1HM, LadderSet::kBlock2HM, LadderSet::kBlockBow, LadderSet::kBlockSneak})
                Check(all.Applies(set), "every vanilla set applies");
            Check(!all.Applies(LadderSet::k2HW) && !all.Applies(LadderSet::kBlock2HW) &&
                      !all.Applies(LadderSet::kH2H) && !all.Applies(LadderSet::kBlockH2H),
                "an own tree's sets need the tree");
            Check(all.Use(TreeWeapon::k2HW) == TreeUse::kVanilla && all.Use(TreeWeapon::kH2H) == TreeUse::kVanilla,
                "trees default to vanilla");
            const auto with = Parse(R"(<Action id="A" clip="a.hkx"/><Locomotion/>)");
            Check(with.ok && with.actions.size() == 1 && with.Applies(LadderSet::kBow), "next to an action");
        }
        // <Stance> was removed with the walk / run split (1.1.6, 12-04).
        Check(Rejected(R"(<Locomotion><Stance side="right" walk="Animations\bowdrawn_walk"/></Locomotion>)"),
            "Stance is gone");
        // <Except set>.
        {
            const auto p = Parse(R"(<Locomotion><Except set="Sneak"/><Except set="BlockSneak"/></Locomotion>)");
            Check(p.ok && !p.Applies(LadderSet::kSneak) && !p.Applies(LadderSet::kBlockSneak) &&
                      p.Applies(LadderSet::k1HM) && p.Applies(LadderSet::kBlock1HM),
                "excepted sets stay vanilla, the others hold their direction");
            Check(Rejected(R"(<Locomotion><Except set="sneak"/></Locomotion>)"), "set is case-sensitive");
            Check(Rejected(R"(<Locomotion><Except set="MT"/></Locomotion>)"), "a blender prefix is no set");
            Check(Rejected(R"(<Locomotion><Except/></Locomotion>)"), "set is required");
            Check(Rejected(R"(<Locomotion><Except set="Bow" direction="left"/></Locomotion>)"), "unknown attribute");
            Check(Rejected(R"(<Locomotion><Except set="Bow"/><Except set="Bow"/></Locomotion>)"), "one per set");
        }
        // <Tree weapon use>.
        {
            const auto shared = Parse(R"(<Locomotion><Tree weapon="2HW" use="2HM"/></Locomotion>)");
            Check(shared.ok && shared.Use(TreeWeapon::k2HW) == TreeUse::kShared &&
                      shared.Use(TreeWeapon::kH2H) == TreeUse::kVanilla && !shared.Applies(LadderSet::k2HW) &&
                      shared.Applies(LadderSet::k2HM),
                "use=2HM: the 2HM blenders are the axes' too");
            const auto own = Parse(R"(<Locomotion><Tree weapon="2HW" use="own"/><Tree weapon="H2H" use="own"/>
                <Except set="BlockH2H"/></Locomotion>)");
            Check(own.ok && own.Use(TreeWeapon::k2HW) == TreeUse::kOwn && own.Use(TreeWeapon::kH2H) == TreeUse::kOwn &&
                      own.Applies(LadderSet::k2HW) && own.Applies(LadderSet::kBlock2HW) &&
                      own.Applies(LadderSet::kH2H) && !own.Applies(LadderSet::kBlockH2H),
                "own trees bring their sets");
            Check(Rejected(R"(<Locomotion><Tree weapon="2hw" use="own"/></Locomotion>)"), "weapon is case-sensitive");
            Check(Rejected(R"(<Locomotion><Tree weapon="1HM" use="own"/></Locomotion>)"), "weapon is 2HW or H2H");
            Check(Rejected(R"(<Locomotion><Tree weapon="2HW" use="true"/></Locomotion>)"), "use is own or 2HM");
            Check(Rejected(R"(<Locomotion><Tree weapon="H2H" use="2HM"/></Locomotion>)"), "use 2HM is for 2HW only");
            Check(Rejected(R"(<Locomotion><Tree weapon="2HW"/></Locomotion>)"), "use is required");
            Check(Rejected(R"(<Locomotion><Tree weapon="2HW" use="own"/><Tree weapon="2HW" use="2HM"/></Locomotion>)"),
                "one tree per weapon in a file");
        }
        // The earlier formats are not read.
        Check(Rejected(
                  R"(<Locomotion><Ladder set="1HM" direction="forward" walkUntil="111" runFrom="325"/></Locomotion>)"),
            "ladder rows are gone");
        // The walk's and the run's own share of a ladder (runtime/GaitShare.h).
        {
            constexpr float dt = 1.0f / 60.0f;
            GaitShare::Frame running{.run = 1.0f, .moving = true, .walkMade = true, .runMade = true, .seconds = dt};
            GaitShare::Frame walking = running;
            walking.run = 0.0f;
            walking.walkActive = true;
            const auto steps = [](GaitShare& share, const GaitShare::Frame& f, int n) {
                for (int i = 0; i < n; ++i) share.Step(f);
            };
            GaitShare share;
            steps(share, walking, 20);
            Check(share.walk == 1.0f && share.run == 0.0f, "the walk alone after 0.3 s");
            Check(Near(share.Axis(250.0f, 58.5f, 351.0f), 58.5f), "on its slot whatever the axis is");
            bool straight = true;
            for (int i = 1; i <= 17; ++i) {
                share.Step(running);
                // From slot to slot in a straight line, the ladder axis has no part.
                straight = straight && std::fabs(share.Axis(i % 2 ? 0.0f : 900.0f, 58.5f, 351.0f) -
                                                 (58.5f + 292.5f * static_cast<float>(i) / 18.0f)) < 0.1f;
            }
            Check(straight, "walk to run: a straight blend between the slots");
            steps(share, running, 3);
            Check(share.walk == 0.0f && share.run == 1.0f, "the run alone after 0.3 s");
            Check(!share.Step(running), "steady: nothing to write");
            Check(Near(share.Axis(289.0f, 58.5f, 351.0f), 351.0f), "a run slower than its slot is still the run alone");
            Check(Near(share.Axis(289.0f, 0.0f, 0.0f), 289.0f), "a ladder without the slots keeps the axis");
            Check(Near(share.Axis(289.0f, 58.5f, 0.0f), 289.0f), "a ladder without a run slot keeps the axis");
            auto quick = walking;
            quick.walkBlend = 0.0f;
            GaitShare sudden = share;
            sudden.Step(quick);
            Check(sudden.walk == 1.0f && sudden.run == 0.0f, "blend 0 switches at once");

            auto stop = running;  // a stop: back to the ladder axis within its way down
            stop.moving = false;
            GaitShare stopped = share;
            steps(stopped, stop, 13);
            Check(stopped.run == 0.0f, "a stop gives the run back in 0.2 s");

            auto turn = running;  // a lower action: Speed 0, the run kept
            turn.moving = false;
            turn.kept = true;
            GaitShare turned = share;
            steps(turned, turn, 60);
            Check(turned.run == 1.0f, "the run stays under a lower action");
            steps(turned, running, 1);
            Check(turned.run == 1.0f, "and after it");
            auto stand = stop;
            stand.standing = true;
            steps(turned, stand, 30);
            Check(turned.run == 1.0f, "standing after it the pose stays");
            steps(turned, walking, 1);
            Check(turned.run == 0.0f, "a key again takes the axis at once");

            // Speeds between the two (an NPC, a stick part of the way): each gait its part, at rest there.
            Check(GaitShare::RunPart(120.0f, 120.0f, 300.0f) == 0.0f &&
                      GaitShare::RunPart(300.0f, 120.0f, 300.0f) == 1.0f,
                "walking and running speeds are the gaits whole");
            Check(GaitShare::RunPart(80.0f, 120.0f, 120.0f) == 0.0f, "one speed (blocking) walks");
            auto part = running;
            part.run = GaitShare::RunPart(205.5f, 120.0f, 300.0f);
            GaitShare half = share;
            steps(half, part, 60);
            Check(Near(part.run, 0.5f) && Near(half.run, 0.5f) && Near(half.walk, 0.5f), "half way: half of each");
            Check(Near(half.Axis(0.0f, 58.5f, 351.0f), 204.75f), "half way between the slots");

            auto plain = running;  // another mod's run beside our walk
            plain.runMade = false;
            GaitShare mixed;
            steps(mixed, walking, 20);
            steps(mixed, plain, 20);
            Check(mixed.walk == 0.0f && mixed.run == 0.0f, "a run file without the annotation keeps vanilla's mix");
        }
        // <Walk speed blend> (core/GaitSplit.h).
        {
            const auto none = Parse(R"(<Locomotion/>)");
            Check(none.ok && none.locomotion.walkSpeed == 0.0f, "no <Walk>: movement types as they are");
            const auto walk = Parse(R"(<Locomotion><Walk speed="120"/></Locomotion>)");
            Check(walk.ok && Near(walk.locomotion.walkSpeed, 120.0f) && Near(walk.locomotion.walkBlend, 0.3f),
                "<Walk speed>, blend 0.3 by default");
            const auto blend = Parse(R"(<Locomotion><Walk speed="110" blend="0.5"/></Locomotion>)");
            Check(blend.ok && Near(blend.locomotion.walkSpeed, 110.0f) && Near(blend.locomotion.walkBlend, 0.5f),
                "<Walk blend>");
            Check(Parse(R"(<Locomotion><Walk speed="120" blend="0"/></Locomotion>)").ok, "blend 0 switches at once");
            Check(Rejected(R"(<Locomotion><Walk/></Locomotion>)"), "speed is required");
            Check(Rejected(R"(<Locomotion><Walk speed="0"/></Locomotion>)"), "speed is at least 1");
            Check(Rejected(R"(<Locomotion><Walk speed="120" blend="3"/></Locomotion>)"), "blend is at most 2");
            Check(Rejected(R"(<Locomotion><Walk speed="120" run="342"/></Locomotion>)"), "unknown attribute");
            Check(Rejected(R"(<Locomotion><Walk speed="120"/><Walk speed="110"/></Locomotion>)"), "one <Walk>");
        }
        // <Run speed blend>: the same for running.
        {
            const auto run = Parse(R"(<Locomotion><Walk speed="120"/><Run speed="320" blend="0.4"/></Locomotion>)");
            Check(run.ok && Near(run.locomotion.walkSpeed, 120.0f) && Near(run.locomotion.walkBlend, 0.3f) &&
                      Near(run.locomotion.runSpeed, 320.0f) && Near(run.locomotion.runBlend, 0.4f),
                "<Walk> and <Run>");
            const auto only = Parse(R"(<Locomotion><Run speed="320"/></Locomotion>)");
            Check(only.ok && only.locomotion.walkSpeed == 0.0f && Near(only.locomotion.runBlend, 0.3f), "<Run> alone");
            Check(Rejected(R"(<Locomotion><Run blend="0.3"/></Locomotion>)"), "<Run> needs its speed");
            Check(Rejected(R"(<Locomotion><Run speed="320"/><Run speed="300"/></Locomotion>)"), "one <Run>");
        }
        // <Start set blend> (core/LocomotionStart.h).
        {
            const std::string gaits = R"(<Walk speed="120"/><Run speed="320"/>)";
            const auto with = [&](const std::string& rest) { return "<Locomotion>" + gaits + rest + "</Locomotion>"; };
            const auto two = Parse(with(R"(<Start set="2HM"/><Start set="Bow" blend="0.2"/>)"));
            const auto& starts = two.locomotion.starts;
            Check(two.ok && two.locomotion.AnyStart() && starts[1].declared && Near(starts[1].blend, 0.1f) &&
                      starts[4].declared && Near(starts[4].blend, 0.2f) && !starts[0].declared,
                "<Start> by set, blend 0.1 by default");
            Check(!Parse(with("")).locomotion.AnyStart(), "no <Start>");
            Check(Parse(with(R"(<Tree weapon="2HW" use="own"/><Start set="2HW"/>)")).ok, "2HW with its own tree");
            Check(Rejected(with(R"(<Start set="2HW"/>)")), "2HW without its own tree");
            Check(Rejected(with(R"(<Start set="Sheathed"/>)")), "a set without a start");
            Check(Rejected(with(R"(<Start blend="0.1"/>)")), "set is required");
            Check(Rejected(with(R"(<Start set="2HM"/><Start set="2HM"/>)")), "one <Start> per set");
            Check(Rejected(with(R"(<Except set="2HM"/><Start set="2HM"/>)")), "a set left out");
            Check(Rejected(R"(<Locomotion><Walk speed="120"/><Start set="2HM"/></Locomotion>)"), "<Run> is missing");
        }
        // The start's share (runtime/StartShare.h).
        {
            using Phase = StartShare::Phase;
            using Read = StartShare::Read;
            const float dt = 0.01f;
            const StartShare::Frame stand{.still = true, .seconds = dt};
            StartShare s;
            s.Step(stand);
            Check(s.phase == Phase::kReady && Near(s.share, StartShare::kBoth) && s.reading == Read::kWalk,
                "standing: ready, the walk slot to read");
            StartShare::Frame go{.active = true, .starts = true, .left = 0.7f, .seconds = dt};
            s.Step(go);
            Check(s.reading == Read::kWalk, "the walk slot until its file was read");
            go.walkRead = go.walkPaired = true;
            s.Step(go);
            Check(s.reading == Read::kRun && Near(s.share, StartShare::kBoth), "then the run slot");
            go.runRead = true;
            s.Step(go);
            Check(s.Playing() && s.share == 1.0f && s.reading == Read::kNone && s.Direct(), "the start alone");
            auto playing = s;
            for (int i = 0; i < 12; ++i) playing.Step(go);
            Check(playing.Playing() && !playing.Direct(), "a later change of direction is followed");
            auto ended = playing;
            go.left = 0.02f;
            ended.Step(go);
            Check(ended.Playing(), "two frames left");
            go.left = 0.01f;
            ended.Step(go);
            Check(ended.phase == Phase::kOff && ended.share == 0.0f, "the cycle takes over a frame before the end");
            go.left = 0.5f;
            ended.Step(go);
            Check(ended.phase == Phase::kOff, "no start again while it moves");
            auto changed = playing;
            go.run = 1.0f;
            changed.Step(go);
            Check(changed.phase == Phase::kLeave && changed.share < 1.0f && changed.share > 0.9f,
                "a gait without a start: the start gives way");
            go.runPaired = true;
            changed = playing;
            changed.Step(go);
            Check(changed.Playing() && Near(changed.run, dt / 0.3f), "the other gait's start blends in");
            go.gaitBlend = 0.0f;
            changed.Step(go);
            Check(changed.run == 1.0f, "blend 0 at once");
            // A moveset without starts.
            StartShare plain;
            plain.Step(stand);
            StartShare::Frame bare{
                .active = true, .starts = true, .walkRead = true, .runRead = true, .left = 0.7f, .seconds = dt};
            plain.Step(bare);
            plain.Step(bare);
            Check(plain.phase == Phase::kOff && plain.share == 0.0f, "no annotation: the cycle from the third frame");
            // Another parent plays the cycle's clips.
            StartShare sneak;
            sneak.Step(stand);
            sneak.Step({.active = true, .seconds = dt});
            Check(sneak.phase == Phase::kOff, "no start clip: off");
            // The locomotion comes back under a moving actor.
            StartShare back;
            back.Step(stand);
            for (int i = 0; i < 12; ++i) back.Step({.seconds = dt});
            Check(back.phase == Phase::kOff && back.share == 0.0f, "moving without its locomotion: no start");
            back.Step(stand);
            Check(back.phase == Phase::kReady, "standing again: ready");
            // A file that is never read does not keep the cycle on.
            StartShare slow;
            slow.Step(stand);
            for (int i = 0; i < 2 * StartShare::kReadLimit; ++i)
                slow.Step({.active = true, .starts = true, .left = 0.7f, .seconds = dt});
            Check(slow.phase == Phase::kOff, "an unread file is waited for, not forever");
            // Out of sight its graph goes on 4 times a second: the frames between do not count.
            StartShare away;
            away.Step(stand);
            for (int i = 0; i < 4 * StartShare::kReadLimit; ++i)
                away.Step({.active = true, .starts = true, .updated = false, .left = 0.7f, .seconds = dt});
            Check(away.phase == Phase::kRead, "frames its graph did not go on are not counted");
            // The cycle's own share while a start shows (runtime/GaitShare.h).
            GaitShare under;
            under.Step({.run = 1.0f, .walkMade = true, .runMade = true, .seconds = dt, .startRun = 1.0f});
            Check(under.run == 1.0f && under.walk == 0.0f, "under a run's start: the run alone at once");
            under.Step({.walkMade = false, .runMade = true, .seconds = dt, .startRun = 0.0f});
            Check(under.run == 0.0f && under.walk == 0.0f, "a walk not made for the split keeps vanilla's mix");
        }
        Check(Rejected(R"(<Locomotion smoothing="0.1"/>)"), "smoothing is gone");
        Check(Rejected(R"(<Locomotion runUpperBody="true"/>)"), "runUpperBody is gone");
        Check(Rejected(R"(<Locomotion axes="own"/>)"), "axes is gone");
        Check(Rejected("<Locomotion/><Locomotion/>"), "one Locomotion per file");
        Check(Rejected(R"(<Locomotion><Rung set="1HM"/></Locomotion>)"), "unknown child");
        Check(Rejected(R"(<Locomotion>text</Locomotion>)"), "text in Locomotion");
        Check(Rejected(""), "a file with nothing is still rejected");

        // The locomotion under a lower action (runtime/MoveHold.h).
        MoveHold hold;
        Check(!hold.Stop() && !hold.Start() && hold.Done(), "without a hold both events pass");
        hold.Begin(342.0f);
        Check(!hold.Start(), "a moveStart without a kept moveStop passes");
        Check(hold.Stop() && hold.kept, "a moveStop is kept");
        hold.Begin(0.0f);
        Check(Near(hold.speed, 342.0f), "another action over a kept moveStop keeps the speed");
        hold.holding = false;
        Check(!hold.Done() && hold.Start() && hold.Done(), "the moveStart after it cancels it");
        hold.Begin(100.0f);
        Check(Near(hold.speed, 100.0f) && hold.Stop() && hold.Start() && !hold.Done(),
            "both in the action cancel, and the hold stays");
        Check(hold.Stop(), "and the next moveStop is kept");
        {
            // The player lets go of the keys (12-05): the hold ends, a moveStop is still kept until Release.
            MoveHold letGo;
            letGo.Begin(360.0f);
            letGo.LetGo();
            Check(!letGo.holding && !letGo.Done(), "let go: the locomotion is no longer held, the wait is");
            Check(letGo.Stop() && letGo.kept, "the engine's moveStop while letting go is kept");
            letGo.Release();
            Check(!letGo.Done() && letGo.Start() && letGo.Done(), "after the wait it is the kept one's to send");
            MoveHold none;
            none.LetGo();
            Check(none.Done() && !none.Stop(), "letting go without a hold keeps nothing");
            letGo.Begin(360.0f);
            letGo.LetGo();
            letGo.Begin(200.0f);
            Check(letGo.holding && !letGo.lettingGo, "a new action over the wait holds again");
        }

        // The ladders' axis around a lower action (runtime/MoveHold.h LadderHold), the 12-04 side turn's numbers.
        {
            constexpr float dt = 0.01f;
            float timer = 0.0f;
            Check(Near(LadderHold::Step(250.0f, 260.0f, false, true, false, false, 0.0f, 0.0f, dt, timer), 260.0f) &&
                      timer == 0.0f,
                "no action: SpeedSampled");
            Check(Near(LadderHold::Step(339.0f, 120.0f, true, true, false, false, 0.0f, 0.0f, dt, timer), 339.0f) &&
                      timer > 0.0f,
                "under the action the axis stays while SpeedSampled falls");
            Check(Near(LadderHold::Step(339.0f, 0.0f, true, false, true, true, 0.0f, 0.0f, dt, timer), 339.0f),
                "even at Speed 0");
            float axis = 339.0f;
            for (float s = 36.7f; s < 339.0f; s += 13.6f)
                axis = LadderHold::Step(axis, s, false, true, false, false, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 339.0f) && timer > 0.0f, "the climb back keeps the run");
            axis = LadderHold::Step(axis, 339.1f, false, true, false, false, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 339.1f) && timer == 0.0f, "caught up: SpeedSampled again, nothing pending");
            // Turned into a slower run (back, SpeedSampled 236): held kAfter, then down, never under SpeedSampled.
            LadderHold::Step(339.0f, 100.0f, true, true, false, false, 0.0f, 0.0f, dt, timer);
            axis = 339.0f;
            int frames = 0;
            while (timer != 0.0f && frames < 1000) {
                axis = LadderHold::Step(axis, 236.0f, false, true, false, false, 0.0f, 0.0f, dt, timer);
                ++frames;
            }
            Check(Near(axis, 236.0f) && frames > 60 && frames < 120,
                "a slower run: held 0.6 s, then down in about 0.4 s");
            // Let go walking (not running): comes down at once, eased.
            LadderHold::Step(339.0f, 100.0f, true, true, false, false, 0.0f, 0.0f, dt, timer);
            axis = LadderHold::Step(339.0f, 90.0f, false, false, false, false, 0.0f, 0.0f, dt, timer);
            Check(axis < 339.0f && axis > 300.0f && timer < 0.0f, "walking after it: eases down from the first frame");
            // A run that speeds up meanwhile is taken at once.
            axis = LadderHold::Step(axis, 400.0f, false, true, false, false, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 400.0f) && timer == 0.0f, "a higher SpeedSampled is taken at once");
            // Stopped after the action (12-04, the keys let go in the forward-to-back turn): the axis stays through
            // the stop's cross-fade while SpeedSampled falls, and is SpeedSampled again at the first move.
            LadderHold::Step(325.5f, 0.0f, true, false, true, true, 0.0f, 0.0f, dt, timer);
            axis = 325.5f;
            for (int i = 0; i < 200; ++i)
                axis = LadderHold::Step(
                    axis, 325.5f * (1.0f - i / 200.0f), false, false, true, true, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 325.5f) && timer < 0.0f, "standing after it: the axis stays for 2 s");
            axis = LadderHold::Step(axis, 12.0f, false, false, false, false, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 12.0f) && timer == 0.0f, "moving again: SpeedSampled at once");
            // Running on after it, then a stop: held from the stand on.
            LadderHold::Step(339.0f, 100.0f, true, true, false, false, 0.0f, 0.0f, dt, timer);
            axis = LadderHold::Step(339.0f, 150.0f, false, true, false, false, 0.0f, 0.0f, dt, timer);
            axis = LadderHold::Step(axis, 0.0f, false, false, true, true, 0.0f, 0.0f, dt, timer);
            Check(Near(axis, 339.0f) && timer < 0.0f, "running on, then standing: held");
            // Any stop (12-07, user: the stop's blend was never meant to go with the walk/run split): the keys let go
            // and SpeedSampled falling, the axis stays through the slow-down and the stand, as after an action.
            timer = 0.0f;
            Check(
                Near(LadderHold::Step(112.0f, 112.0f, false, false, false, true, 112.0f, 339.0f, dt, timer), 112.0f) &&
                    timer == 0.0f,
                "keys let go, SpeedSampled not yet falling: SpeedSampled");
            Check(Near(LadderHold::Step(112.0f, 40.0f, false, false, false, true, 112.0f, 339.0f, dt, timer), 112.0f) &&
                      timer <= LadderHold::kStopping,
                "SpeedSampled falling with no key: a stop, held");
            axis = 112.0f;
            for (int i = 0; i < 20; ++i)
                axis = LadderHold::Step(axis, 0.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 112.0f) && timer <= LadderHold::kStopping, "slowing to the stand: held");
            axis = LadderHold::Step(axis, 0.0f, false, false, true, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 112.0f) && timer == LadderHold::kStanding, "standing: held through the cross-fade");
            axis = LadderHold::Step(axis, 5.0f, false, false, false, false, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 5.0f) && timer == 0.0f, "moving again: SpeedSampled at once");
            // A key again before the stand: comes down to SpeedSampled, eased, or up to it at once.
            timer = 0.0f;
            LadderHold::Step(112.0f, 40.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            axis = LadderHold::Step(112.0f, 30.0f, false, false, false, false, 112.0f, 339.0f, dt, timer);
            Check(axis < 112.0f && axis > 30.0f && timer == LadderHold::kComing, "a key before the stand: eases down");
            // No stand within kStopLimit (moved with no key: autorun is not let go, but an AI-driven player is):
            // let go, and not taken again while it eases.
            timer = 0.0f;
            axis = LadderHold::Step(112.0f, 80.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            int held = 0;
            while (timer <= LadderHold::kStopping && held < 1000) {
                axis = LadderHold::Step(axis, 80.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
                ++held;
            }
            Check(held >= 95 && held <= 101 && axis > 100.0f && axis < 112.0f, "no stand: held kStopLimit, then eases");
            for (int i = 0; i < 100; ++i)
                axis = LadderHold::Step(axis, 80.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 80.0f) && timer == 0.0f, "then down to SpeedSampled and left there");
            // A higher SpeedSampled with no key (speeding up, not a stop) is taken at once.
            timer = 0.0f;
            LadderHold::Step(112.0f, 40.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            axis = LadderHold::Step(112.0f, 150.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 150.0f) && timer == 0.0f, "speeding up with no key: SpeedSampled");
            // Standing with nothing to hold (the axis already at SpeedSampled): vanilla.
            timer = 0.0f;
            Check(Near(LadderHold::Step(0.0f, 0.0f, false, false, true, true, 112.0f, 339.0f, dt, timer), 0.0f) &&
                      timer == 0.0f,
                "standing still: SpeedSampled");
            // Let go after an action while still running: a stop from there on.
            LadderHold::Step(339.0f, 100.0f, true, true, false, false, 112.0f, 339.0f, dt, timer);
            axis = LadderHold::Step(339.0f, 150.0f, false, true, false, true, 112.0f, 339.0f, dt, timer);
            Check(axis < 339.0f && axis > 290.0f && timer <= LadderHold::kStopping,
                "keys let go after the action: a stop");
            // A run's stop comes down to a quarter of the run in 0.2 s (11-16 "C", 12-07 user), and stays there.
            timer = 0.0f;
            axis = 339.0f;
            for (int i = 0; i < 20; ++i)
                axis = LadderHold::Step(axis, 339.0f - i * 17.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 168.75f) && timer <= LadderHold::kStopping,
                "a run's stop: down to a quarter of the run (C)");
            for (int i = 0; i < 10; ++i)
                axis = LadderHold::Step(axis, 0.0f, false, false, false, true, 112.0f, 339.0f, dt, timer);
            axis = LadderHold::Step(axis, 0.0f, false, false, true, true, 112.0f, 339.0f, dt, timer);
            Check(Near(axis, 168.75f) && timer == LadderHold::kStanding, "standing: a quarter of the run held");
        }

        // <VariableRegistry> (runtime/GraphVariables.h): what the parser reads and rejects.
        {
            const auto parse = [](const std::string& body, std::vector<GraphVariables::Registered>& variables) {
                const std::string xml = "<AnimationSet version='6' id='Test'>" + body + "</AnimationSet>";
                pugi::xml_document doc;
                doc.load_string(xml.c_str());
                std::vector<ActionSpec> actions;
                std::vector<EventRuleSpec> events;
                LocomotionSpec locomotion;
                std::string mod, error;
                return XmlV2::Compile(
                    doc, "test.xml", actions, events, locomotion, variables, mod, error, Declarations::ResolveKeyName);
            };
            const auto rejected = [&](const std::string& body) {
                std::vector<GraphVariables::Registered> v;
                return !parse("<VariableRegistry>" + body + "</VariableRegistry>", v) && v.empty();
            };
            std::vector<GraphVariables::Registered> v;
            Check(parse(R"(<VariableRegistry><Variable name="iMy_Move" type="int" source="moveInput"/>)"
                        R"(<Variable name="bMy_Flag" type="bool"/><Variable name="fMy_Speed" type="float"/>)"
                        "</VariableRegistry>",
                      v) &&
                      v.size() == 3,
                "a file may hold only a variable registry");
            Check(v[0].name == "iMy_Move" && v[0].type == GraphVariables::Type::kInt &&
                      v[0].source == GraphVariables::Source::kMoveInput && v[0].file == "test.xml",
                "a moveInput variable");
            Check(v[1].type == GraphVariables::Type::kBool && v[1].source == GraphVariables::Source::kNone &&
                      v[2].type == GraphVariables::Type::kFloat,
                "names alone, by type");
            Check(rejected(""), "an empty registry is rejected");
            Check(rejected(R"(<Variable name="a" />)"), "type is required");
            Check(rejected(R"(<Variable name="a" type="string"/>)"), "type is bool, int or float");
            Check(rejected(R"(<Variable name="a.b" type="int"/>)"), "names are letters, digits and underscores");
            Check(rejected(R"(<Variable name="a" type="int"/><Variable name="A" type="bool"/>)"),
                "one name once, ignoring case");
            Check(rejected(R"(<Variable name="a" type="int" source="keys"/>)"),
                "a source is moveInput, strafeInput or foot");
            {
                std::vector<GraphVariables::Registered> s;
                Check(parse(R"(<VariableRegistry><Variable name="iMy_Foot" type="int" source="foot"/>)"
                            "</VariableRegistry>",
                          s) &&
                          s.size() == 1 && s[0].source == GraphVariables::Source::kFoot,
                    "a foot variable");
                Check(rejected(R"(<Variable name="a" type="float" source="foot"/>)"), "foot is an int");
            }
            {
                std::vector<GraphVariables::Registered> s;
                Check(parse(R"(<VariableRegistry><Variable name="iMy_Strafe" type="int" source="strafeInput"/>)"
                            "</VariableRegistry>",
                          s) &&
                          s.size() == 1 && s[0].source == GraphVariables::Source::kStrafeInput,
                    "a strafeInput variable");
                Check(rejected(R"(<Variable name="a" type="bool" source="strafeInput"/>)"), "strafeInput is an int");
            }
            Check(rejected(R"(<Variable name="a" type="float" source="moveInput"/>)"), "moveInput is an int");
            // MoveDir: 0 forward, 1 back, 2 left, 3 right, 4 none -> 1 forward, 2 right, 3 back, 4 left, 0 none.
            Check(GraphVariables::MoveInputValue(0) == 1 && GraphVariables::MoveInputValue(3) == 2 &&
                      GraphVariables::MoveInputValue(1) == 3 && GraphVariables::MoveInputValue(2) == 4 &&
                      GraphVariables::MoveInputValue(4) == 0 && GraphVariables::MoveInputValue(-1) == 0,
                "the movement input's values go clockwise from forward");
        }

        // Through the loader: the locomotion file's <Locomotion> alone is used, whole; no other file adds to it.
        {
            const std::string mine = R"(<Locomotion><Tree weapon="H2H" use="own"/><Except set="Sneak"/></Locomotion>)";
            WriteFile(root / L"A Mod" / L"a.xml", "A",
                R"(<Locomotion><Tree weapon="2HW" use="2HM"/><Except set="Bow"/></Locomotion>)");
            WriteFile(root / L"Z Mod" / L"z.xml", "Z", "<Locomotion/>");
            // The name alone, in another folder, is not the locomotion file.
            WriteFile(root / L"Other" / L"Locomotion.xml", "Other", "<Locomotion/>");
            std::vector<EventRuleSpec> events;
            {
                LocomotionSpec none;
                const auto actions = Declarations::LoadAllFrom(root, &events, &none);
                Check(actions.empty() && events.empty() && none.Empty(),
                    "without the locomotion file no file's <Locomotion> is used");
            }
            WriteFile(root / L"locomotion" / L"LOCOMOTION.XML", "Mine", mine);  // names ignoring case
            LocomotionSpec locomotion;
            const auto actions = Declarations::LoadAllFrom(root, &events, &locomotion);
            Check(actions.empty() && events.empty(), "locomotion files add no actions");
            Check(!locomotion.Empty() && !locomotion.Applies(LadderSet::kSneak) && locomotion.Applies(LadderSet::kBow),
                "the locomotion file's exceptions, and only they");
            Check(locomotion.sourceName.find("LOCOMOTION.XML") != std::string::npos, "it names that file");
            Check(locomotion.Use(TreeWeapon::kH2H) == TreeUse::kOwn &&
                      locomotion.Use(TreeWeapon::k2HW) == TreeUse::kVanilla,
                "its trees, not another file's");
            // A locomotion file with an action in it is skipped whole.
            WriteFile(root / L"locomotion" / L"LOCOMOTION.XML", "Mine", R"(<Action id="A" clip="a.hkx"/>)" + mine);
            LocomotionSpec mixed;
            Check(Declarations::LoadAllFrom(root, &events, &mixed).empty() && mixed.Empty(),
                "the locomotion file holds the locomotion and nothing else");
            // A rejected locomotion file declares nothing; the others still do not step in.
            WriteFile(root / L"locomotion" / L"LOCOMOTION.XML", "Mine",
                R"(<Locomotion><Ladder set="Bow" direction="left" walkUntil="100" runFrom="300"/></Locomotion>)");
            LocomotionSpec rejected;
            Declarations::LoadAllFrom(root, &events, &rejected);
            Check(rejected.Empty(), "a rejected locomotion file leaves the game vanilla");
            // One file on its own (the checker): its <Locomotion> whatever its name.
            std::vector<ActionSpec> one;
            LocomotionSpec fileOwn;
            Check(Declarations::LoadXmlFile(root / L"A Mod" / L"a.xml", one, &events, &fileOwn) &&
                      !fileOwn.Applies(LadderSet::kBow) && fileOwn.Use(TreeWeapon::k2HW) == TreeUse::kShared,
                "LoadXmlFile returns the file's own <Locomotion>");
        }
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << '\n';
        std::filesystem::remove_all(root, ignored);
        return 1;
    }
    std::filesystem::remove_all(root, ignored);
    std::cout << "ladder checks passed: " << checks << '\n';
    return 0;
}
