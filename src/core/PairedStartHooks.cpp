#include "PCH.h"
#include "core/PairedStartHooks.h"
#include "core/HookWatch.h"
#include "core/PairedClipBinding.h"
#include "core/AnimationPreloader.h"
#include "core/NativePairAlignment.h"
#include "core/CallSite.h"

namespace AnimationInjector::PairedStartHooks {
namespace {
thread_local std::uint64_t requestId = 0;  // the paired request being started; 0 for the game's own pairs
thread_local bool chainedStart = false;    // Attempt::chained
// Signatures follow preserved native callers. GetMark also matches the local
// OAR Offsets.h declaration BSSynchronizedClipGenerator_UnkActivate.
using StartFn = bool (*)(RE::BGSSynchronizedAnimationInstance*);
using MarkFn = bool (*)(RE::BSSynchronizedClipGenerator*, const RE::hkbContext&, RE::hkQsTransform&);
using MoveFn = bool (*)(RE::bhkCharacterController*, const RE::hkVector4&, void*, bool);
StartFn origStart = nullptr;
// One original per call site: another plugin can have hooked one of the two calls first.
std::array<MarkFn, 2> origMark{};
MoveFn origMove = nullptr;
// What happened inside one native Start, for its result line.
struct StartTrace {
    int marks = 0, marksOK = 0, moves = 0, movesRejected = 0;
};
// Borrowed only within StartHook's stack frame, including nested starts.
thread_local StartTrace* currentStart = nullptr;
thread_local NativePairAlignment::Start* currentAlignment = nullptr;
struct StartScope {
    StartTrace* previous;
    NativePairAlignment::Start* previousAlignment;
    StartScope(StartTrace& trace, NativePairAlignment::Start& alignment)
        : previous(currentStart), previousAlignment(currentAlignment) {
        currentStart = &trace;
        currentAlignment = &alignment;
    }
    ~StartScope() {
        currentStart = previous;
        currentAlignment = previousAlignment;
    }
};
bool MoveHook(RE::bhkCharacterController* controller, const RE::hkVector4& position, void* args, bool ignoreDepth) {
    if (!currentStart || !currentAlignment) return origMove(controller, position, args, ignoreDepth);
    // Every scene (vanilla kill moves included): the victim keeps its position and the attacker's placement goes to
    // its pivot goal, still checked by the engine there.
    using Move = NativePairAlignment::Start::Move;
    RE::hkVector4 placed = position;
    const auto move = currentAlignment->NativeMove(requestId, controller, placed, chainedStart);
    ++currentStart->moves;
    if (move == Move::kSkipped) {
        logger::debug("[PairStart] #{} native placement skipped: victim keeps its position", requestId);
        return true;
    }
    if (move == Move::kBlocked) {
        ++currentStart->movesRejected;
        logger::debug("[PairStart] #{} native placement rejected, attacker path blocked", requestId);
        return false;
    }
    const bool result = origMove(controller, placed, args, ignoreDepth);
    if (!result) ++currentStart->movesRejected;
    const auto& asked = position.quad.m128_f32;
    const auto& sent = placed.quad.m128_f32;
    logger::debug(
        "[PairStart] #{} native placement TryMoveTo result={} redirected={} asked=({:.2f},{:.2f},{:.2f}) sent=({:.2f},{:.2f},{:.2f})",
        requestId, result, move == Move::kRedirected, asked[0], asked[1], asked[2], sent[0], sent[1], sent[2]);
    return result;
}
bool StartHook(RE::BGSSynchronizedAnimationInstance* scene) {
    StartTrace trace;
    NativePairAlignment::Start alignment(scene);
    StartScope scope(trace, alignment);
    const bool result = origStart(scene);
    alignment.Complete(result);
    logger::debug("[PairStart] #{} Start result={} marks(ok/calls)={}/{} placement(calls/rejected)={}/{}", requestId,
        result, trace.marksOK, trace.marks, trace.moves, trace.movesRejected);
    return result;
}
template<std::size_t I>
bool MarkHook(RE::BSSynchronizedClipGenerator* gen, const RE::hkbContext& ctx, RE::hkQsTransform& output) {
    PairedClipBinding::MarkScope binding(gen, ctx);
    const bool result = origMark[I](gen, ctx, output);
    if (!result) AnimationPreloader::RecoverFailedMark(ctx, gen ? gen->clipGenerator : nullptr);
    if (currentAlignment) currentAlignment->RecordNativeMark(gen, ctx.character, result, output);
    if (currentStart) {
        ++currentStart->marks;
        if (result) ++currentStart->marksOK;
        const auto& xyz = output.translation.quad.m128_f32;
        // Native GetMark reads the track "NPC" only for a null prefix.
        const char* prefix = gen ? gen->syncAnimPrefix.c_str() : nullptr;
        logger::debug("[PairStart] #{} GetMark node='{}' prefix='{}' result={} translationRaw=({:.4f},{:.4f},{:.4f})",
            requestId, gen ? gen->name.c_str() : "", prefix ? prefix : "NPC", result, result ? xyz[0] : 0.0f,
            result ? xyz[1] : 0.0f, result ? xyz[2] : 0.0f);
    }
    return result;
}
// The calls to target inside parent: at their known places, so a call another plugin hooked first stays ours to
// chain (CallSite::Locate), otherwise found by what they call.
std::vector<CallSite::Site> Calls(
    REL::RelocationID parent, REL::RelocationID target, std::span<const CallSite::Place> known, const char* label) {
    const auto function = parent.address();
    const auto callee = target.address();
    return CallSite::Locate(known, callee, [&] { return CallSite::CallsIn(function, callee); }, label);
}
}
Attempt::Attempt(std::uint64_t request, bool chained) : previous(requestId), previousChained(chainedStart) {
    requestId = request;
    chainedStart = chained;
}
Attempt::~Attempt() {
    requestId = previous;
    chainedStart = previousChained;
}
// Offsets of the calls in their functions: SE 1.5.97 (Steamless image) and AE 1.6.1170 (the running game).
constexpr CallSite::Place kStart{32049, 32803, 0x122, 0x118};
constexpr CallSite::Place kMark[2]{{32039, 32792, 0x1F0, 0x1E6}, {32039, 32792, 0x3FC, 0x3FE}};
constexpr CallSite::Place kMove{32039, 32792, 0x5C7, 0x5B6};
void Install() {
    if (REL::Module::IsVR()) {
        logger::warn(
            "[NativePairAlign] native call-site alignment is not installed on VR; original placement retained");
        return;
    }
    const REL::RelocationID scene{32049, 32803}, start{32039, 32792};
    const auto starts = Calls(scene, start, {&kStart, 1}, "PairStart Start");
    if (starts.size() != 1) {
        logger::error("[NativePairAlign] common native Start hook unavailable: validated sites={}", starts.size());
        return;
    }
    auto& tr = SKSE::GetTrampoline();
    origStart = reinterpret_cast<StartFn>(tr.write_call<5>(starts[0].address, StartHook));
    HookWatch::Note("PairedStartHooks StartHook", starts[0].address, 5);
    NativePairAlignment::InstallActivationHook();
    logger::info("[NativePairAlign] common native Start hook installed (automatic paired/killmove alignment)");
    const auto mark = Calls(start, REL::RelocationID(62122, 63058), kMark, "PairStart GetMark");
    if (mark.size() == 2) {
        origMark[0] = reinterpret_cast<MarkFn>(tr.write_call<5>(mark[0].address, MarkHook<0>));
        HookWatch::Note("PairedStartHooks MarkHook<0>", mark[0].address, 5);
        origMark[1] = reinterpret_cast<MarkFn>(tr.write_call<5>(mark[1].address, MarkHook<1>));
        HookWatch::Note("PairedStartHooks MarkHook<1>", mark[1].address, 5);
        logger::info("[NativePairAlign] native mark capture installed (no extra Queue/Load)");
    } else
        logger::warn("[NativePairAlign] native mark capture unavailable: sites={}; resident-only alignment retained",
            mark.size());
    // The attacker's placement. Without this hook Prepare places after native Start.
    const auto move = Calls(start, REL::RelocationID(76421, 78260), {&kMove, 1}, "PairStart TryMoveTo");
    if (move.size() == 1 && mark.size() == 2) {
        origMove = reinterpret_cast<MoveFn>(tr.write_call<5>(move[0].address, MoveHook));
        HookWatch::Note("PairedStartHooks MoveHook", move[0].address, 5);
        logger::info("[NativePairAlign] native placement redirect installed (victim keeps its position)");
    } else
        logger::warn("[NativePairAlign] native placement redirect unavailable: TryMoveTo sites={} marks={}",
            move.size(), mark.size());
}
}
