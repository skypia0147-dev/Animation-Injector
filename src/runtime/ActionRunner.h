#pragma once
#include "PCH.h"
#include "runtime/ActionSpec.h"
#include "runtime/DirectLinkRetirement.h"
#include <atomic>
#include <mutex>

// 액션 실행기 — 액션 하나의 생명주기 (3층).
//   입력 → Request(변형) → 조건 → 진입 이벤트 송신 → 그래프가 우리 상태로 전이 → 클립 재생
//   → 슬롯 이벤트(WinOpen/WinClose/Exit)는 HKX 주석 또는 우리 트리거가 발화 → 끝나면 시작 상태 복귀
//   → 어떤 경로로 나가든 클립 비활성 훅에서 Finish 로 닫는다.
// 외부 상태 정리 (전역 규칙 6-2): bAnimationDriven, 보낸 진입 이벤트(Exit 로 닫음), 쿨다운.
//   캔슬 아웃(공격 등)으로 나가면 bAnimationDriven 은 다음 상태가 쓰므로 즉시 끄지 않고, 그 행동이 끝났을 때(attackState 0) 아직 켜져 있으면 끈다.
namespace AnimationInjector {

class ActionRunner {
public:
    enum class State : std::uint8_t { kIdle, kActive, kExiting, kBlendingOut };

    ActionRunner(int a_actionIdx, RE::ActorHandle a_owner, bool a_isPlayer)
        : _idx(a_actionIdx), _owner(a_owner), _isPlayer(a_isPlayer) {}

    RE::Actor* Owner() const {
        auto p = _owner.get();
        return p ? p.get() : nullptr;
    }  // 규칙 4-3 원칙 2: 핸들로 보관, 쓸 때마다 검증
    bool Busy() const noexcept {
        return _state != State::kIdle || _cooldown > 0.0f || _postCancelTimer > 0.0f;
    }  // NPC 실행기 보관 여부
    // 외부 진입: 다른 모드가 진입 이벤트(AI_<id>_Enter<tag>)를 직접 보내 우리 클립이 활성됐을 때 실행기가 그 실행을 떠맡는다 (NPC 발화 경로)
    void Adopt(int a_variant);

    bool Request(int origin = -1);  // 입력 싱크가 부른다
    bool RequestPaired(
        RE::ActorHandle boundTarget = {});  // An explicit event target is never replaced by a nearby actor.
    // The nearest target in `action`'s pair range and cone of `actor`, without a runner (a target
    // search must not create one per candidate action).
    static RE::ActorHandle PairedTargetFor(RE::Actor* actor, int action);
    // The nearest living, loaded actor of any rig within `range` and the `angle` cone ahead of `actor` (0.12.299: the
    // target of a start choosing among non-pair actions).
    static RE::ActorHandle FrontTargetFor(RE::Actor* actor, float range, float angle);
    bool ValidPairedTarget(RE::ActorHandle target) const;
    bool CanRequestPairLink(RE::ActorHandle target) const;
    bool ExitForLink();
    // Direct ordinary handoff; source slots transfer only on destination activation.
    bool RequestLinked(ActionRunner& source, const RE::BSFixedString& groundEvent, const RE::BSFixedString& airEvent);
    // A transition into this same action (10-31): the run starts over (its timed features, cost and windows) without
    // leaving the action. The graph plays the clip again in the action's other state (12-10, core/GraphInjector.cpp
    // twin states), so the clip activates anew and Open Animation Replacer picks its file again. Main thread.
    bool RestartLinked(const RE::BSFixedString& groundEvent, const RE::BSFixedString& airEvent);

    // Validate destination conditions before interrupting the source action.
    bool CanRequestLink() const { return Conditions(Owner(), true); }
    // Recheck both actors after pair cleanup, before either new action starts.
    bool CanRequest() const { return Conditions(Owner()); }
    bool CanStart() const;
    // Main thread (ViewGuard): ends a running action at once through its exit blend; a requested link
    // destination that has not played yet is dropped. true when it was running.
    bool Cancel(const char* why);
    // Main thread: ends this action for another mod's dodge (core/ActionYield.h), whose event goes to the graph next.
    bool YieldTo(const RE::BSFixedString& event);
    int RequestOrigin() const { return _requestOrigin; }
    void Update(float a_delta);  // 매 프레임 (플레이어)
    void ResetOnLoad();
    void OnAnimEvent(const RE::BSFixedString& a_tag);
    // a_moves: the clip's HKX carries AMR motion ("animmotion" annotations).
    // a_duration < 0: an optional clip with nothing to play for this actor (core/ClipHooks), which ends at once.
    void OnClipActivated(int a_variant, float a_duration, bool a_moves);
    void EndEmpty();
    void OnClipDeactivated(int a_variant);
    // 창 입력 (액션 실행 중 창 키가 눌림): step:next 창이면 Next 이벤트를 보낸다 (그래프가 창 밖이면 보관/폐기)
    // 이동 입력 변화 (InputSink): kind 0 = 이동키/스틱, 1 = 스프린트, 2 = 점프. Recovery 가 열려 있으면 이동으로 나간다
    void OnMoveInput(int a_kind);
    void TraceMotionOutput(float time, const RE::NiPoint3& translation);
    // The player's clip root motion turned to move along the heading (runtime/TdmTurn.h), and the clip's way it was
    // given noted for the measurement. Called on animation threads (core/MotionHook).
    void SteerMotion(float a_time, RE::NiPoint3& a_translation);
    // Outside our actions, walking brings the engine's motion heading to the body's (runtime/ActionRegistry).
    static void ResetPlayerSteer();

    bool IFrameActive() const noexcept { return _iframeOn; }
    // The actor was sprinting when this run started (runtime/SprintHit.h).
    bool StartedSprinting() const noexcept { return _startedSprinting; }
    // The next Request comes from an event the engine sent while the actor sprinted: its sprint state may be off by
    // the time the request runs (a held sprint attack's power attack comes 0.3 s in, as the engine stops the sprint).
    void SprintedAtRequest(bool sprinted) noexcept { _sprintedAtRequest = sprinted; }
    bool HyperArmorActive() const noexcept { return _hyperOn; }
    // A block reaction's guard (guard="true") is up in this run.
    bool GuardHeld() const noexcept { return _guard; }
    State GetState() const noexcept { return _state; }
    bool IsActive() const noexcept { return _state == State::kActive; }
    // Its exit or recovery was sent and its clip still blends out: nothing can leave it by a transition.
    bool CoolingDown() const { return _cooldown > 0.0f; }
    bool Leaving() const noexcept { return _state == State::kExiting; }
    // Its Rotate window has bAllowRotation true right now.
    bool RotationWindowOn() const noexcept { return _state != State::kIdle && _rotateOn; }
    // A rotation true an ended pair hands on to the action its link plays (PairFeatures::End): this runner clears it at
    // its end as if it had written it, unless it writes the mode itself first.
    void AdoptRotation();
    float Elapsed() const noexcept { return _elapsed; }
    // True once this run reached its CarryRelease time or event (reset when a run starts). The carry
    // polls it; the runner never touches the carried target.
    bool CarryReleaseDue() const noexcept { return _carryReleaseDue; }
    std::uint64_t PlaybackSerial() const { return _playbackSerial.load(std::memory_order_relaxed); }
    bool BeginNormalExitMovement(std::uint64_t serial);
    const ActionSpec& Spec() const;
    // True when this action's rig is the actor's skeleton (runtime/ActionSpec.h rig).
    bool MatchesRig(RE::Actor* actor) const;

private:
    bool RequestImpl(
        const RE::BSFixedString* ground = nullptr, const RE::BSFixedString* air = nullptr, int origin = -1);
    int _requestOrigin = -1;
    bool _startedSprinting = false;   // the actor sprinted as this run started (SprintHit)
    bool _sprintedAtRequest = false;  // SprintedAtRequest, read once by the next request
    void SetupPlayback();
    std::atomic_uint64_t _playbackSerial{0};
    bool _normalExitMovementAccepted = false;
    void AbortLinkedRequest();
    int _linkSource = -1, _linkTarget = -1;
    DirectLinkRetirement _linkRetirement;
    float _linkAge = 0.0f;
    bool Conditions(RE::Actor* a_actor, bool a_linkPreflight = false) const;
    void Finish();
    bool InterruptIfUnavailable();
    void ReleaseRotation();
    bool FurnitureOwns();
    void PrepareExit(float blend);
    void MaintainRecoveryMovement();
    bool _interrupted = false;
    float _exitTimeout = 6.0f;
    RE::FormID _immunity = 0;
    void SetAnimationDriven(bool a_on, bool a_finalRelease = false);

public:
    // An NPC's move cancel (runtime/NpcMoveCancel.h): a graph event the NPC got, on any thread; true when it is the
    // AI's request that ends the action.
    bool NpcHandoffEvent(const RE::BSFixedString& a_event);

private:
    float SafetyTime() const noexcept;
    // speed= (1.1.7, ActionSpec.h): the clip's playback rate, the graph variable's value (1 without one). The
    // runner's clock runs at it, so the action's declared times stay clip time.
    float ClipRate(RE::Actor* actor) const;
    // speedStart: the variable set as the action is requested, before its clip's annotations.
    void ApplySpeedStart(RE::Actor* actor) const;
    void PostCancelWatch(float a_delta);
    enum class AirPhase : std::uint8_t { kBeforeEntry, kAfterEntry, kAfterSetup, kFrame, kFinish, kAdopt };
    void BeginAirPhysics(bool a_inAir);
    void LogAirPhysics(AirPhase a_phase) const;

    int _idx;
    RE::ActorHandle _owner;
    bool _isPlayer = true;
    float _motionTraceNext = 0;
    unsigned _motionTraceCount = 0;
    State _state = State::kIdle;
    int _variant = 0;
    float _elapsed = 0.0f;
    // An NPC's move cancel (runtime/NpcMoveCancel.h): movement handed back to the AI at the move-cancel point, and a
    // request it sent since (set on any thread, acted on in Update).
    bool _npcHandoff = false;
    std::atomic_bool _npcHandoffExit{false};
    float _cooldown = 0.0f;
    bool _idleSettled = false;  // an idle update ran since the runner last left idle (Update skips then)
    bool _exitSent = false;
    float _clipDuration = 0.0f;
    bool _endReached = false, _releaseForced = false;  // charge (10-30): ReachedEnd / ForceRelease asked this run
    // An empty optional clip's exit (EndEmpty), sent each frame until the graph takes it: at the clip's activation the
    // graph is still entering the state and refuses it (11-27 in-game: it went only at the 3 s safety exit).
    bool _emptyExit = false;
    // Deactivations of this action's clip that only mean a restart (RestartLinked): the state left blends out while the
    // other state plays the clip again. Both copies are one clip name, so they are counted, not told apart.
    int _restartedClipExits = 0;
    // In its Rotate window the player turns as TDM's setting would (runtime/TdmTurn.h); true when it turned.
    bool TurnLikeTdm(float a_delta);
    void MeasureSteer();
    // The clip translation the hook last saw (animation thread), and the way and speed it gave (read in Update).
    float _clipTime = -1.0f, _clipX = 0.0f, _clipY = 0.0f;
    std::atomic<float> _clipYaw{0.0f}, _clipSpeed{0.0f};
    // speed='s variable name, made once (no string work in the per-frame ClipRate).
    mutable const RE::BSFixedString* _speedName = nullptr;
    const RE::BSFixedString& SpeedName() const;
    std::atomic<unsigned> _clipSamples{0};
    unsigned _clipSamplesMeasured = 0;
    float _exitingTime = 0.0f;    // kExiting 경과 (클립 비활성이 안 오면 강제 Finish)
    bool _animDrivenSet = false;  // Retain ownership through the exit blend for the final release.
    bool _startedInAir = false;
    bool _preserveAirPhysics = false;
    float _airPhysicsAge = 0.0f;
    float _airPhysicsNextSample = 0.0f;
    int _airPhysicsSamples = 0;
    float _postCancelTimer = 0.0f;
    float _postCancelTick = 0.0f;  // seconds since the cancel-out (runtime/PostCancelTime.h)
    bool _postCancelKept = false;  // the watch was kept past its time once (logged once)
    // 대체값 추적 (재생마다 초기화): 주석 이벤트를 받았는지. 못 받았는데 대체 시각이 지나면 플러그인이 보낸다
    bool _exitSeen = false;
    bool _recoveryOpen = false;  // Recovery 이벤트(또는 대체 시각) 이후
    bool _recoveryMovement = false;
    bool _recoveryAttackCleared = false;
    // 슬롯 상태 (재생마다 초기화, 종료 경로 전부에서 복원)
    bool _rotationLockOwned = false, _rotationBeforeLock = false;
    bool _rotateOn = false, _costDone = false;
    bool _rotationAdopted = false;  // a true another owner wrote and handed to this runner to clear
    std::vector<bool> _timedFired;  // per clip-time effect (Spec().pairFeatures.timed), 0.12.274
    bool _carryReleaseDue = false;  // per run, kept after Finish for the carry to read
    void ReachCarryRelease(const char* why);
    // Read by the notify hook on other threads (HyperArmorFor).
    std::atomic_bool _iframeOn{false}, _hyperOn{false};
    // guard="true" (ActionSpec.h). Taken once, at the run's start, from a guard that is up; it goes for good with
    // the block (key or AI), another action, or any way out of the action but its own end back to the block.
    // Counted over all runs, so an actor's update asks for its runs only while some guard is up (AnyGuardHeld).
    class GuardFlag {
    public:
        ~GuardFlag() { exchange(false); }
        bool exchange(bool on) noexcept {
            const bool before = _on.exchange(on);
            if (before != on) held.fetch_add(on ? 1 : -1, std::memory_order_relaxed);
            return before;
        }
        GuardFlag& operator=(bool on) noexcept {
            exchange(on);
            return *this;
        }
        operator bool() const noexcept { return _on; }
        static inline std::atomic_int held{0};

    private:
        std::atomic_bool _on{false};
    };
    GuardFlag _guard;
    std::uint64_t _startOrder = 0;  // of all runs: which of an actor's actions came last (main thread)
    void TakeGuard();
    void HoldGuard();
    void DropGuard(const char* why);
    // Its own end goes back to the block: from the exit on the graph says again whether a block plays.
    std::atomic_bool _guardReturns{false};
    bool GuardReturns(bool on);

public:
    // Any thread. This run leaves by its own end and its guard was not given back yet: true once (Actions::ReturnGuard).
    bool TakeGuardReturn() { return Leaving() && GuardReturns(false); }
    static bool AnyGuardReturns();
    // Any thread: this run plays with its guard, not leaving (Actions::KeepGuard).
    bool CarriesGuard() const noexcept { return _guard && _state == State::kActive; }
    static bool AnyGuardHeld() noexcept { return GuardFlag::held.load(std::memory_order_relaxed) > 0; }

private:
    struct SlotState {
        bool onSeen = false, offSeen = false;
    };
    SlotState _slot[4];    // rotate, iframe, hyperArmor, timeScale
    bool _timeOn = false;  // this run holds the time scale (EventEffects)
    void ResetPlaybackFlags();
    void RecoveryClock();
    void SlotUpdate();  // 시각 기반 슬롯 적용
    void SlotEvent(const RE::BSFixedString& a_tag);
    void ApplyRotate(bool a_on);
    void ApplyIFrame(bool a_on);     // 액터 베이스 kIsGhost|kInvulnerable (공격이 통과·피해 없음) + 피해 훅
    void ApplyTimeScale(bool a_on);  // the player's time multiplier through EventEffects' time hold
    void ApplyCost();
    void RunTimedEffect(const EventFunctionSpec& function);
    // The clip-time effects not yet run whose time `upTo` reached. The action's end passes infinity (11-01): one at
    // the clip's end lies past the exit point (0.05 s before it).
    void RunTimedEffects(float upTo);
    void ApplyAttackData();    // 공격 의미: 이 액션의 종족 공격 데이터를 attackData 에 넣는다
    void RestoreAttackData();  // 우리가 넣은 것이 아직 있으면 이전 값으로
    bool _attackSet = false;   // this run named the actor's attack data (runtime/AttackDataLayer.h)
    void RestoreSlots();       // 종료: 전부 원상복구
    void OpenRecovery(const char* a_why);
    void Recover(const char* a_why);
    std::unordered_set<std::string> _seenTags;  // 디버그: 이번 실행 중 받은 이벤트 이름
    // The event names every animation event is compared with, interned once per runner (main thread): the
    // comparison used to hash each name again for every event (code review 2026-09-30 R-19).
    struct EventTags {
        std::array<RE::BSFixedString, 4> slotOn, slotOff;  // rotate, iframe, hyperArmor, timeScale
        RE::BSFixedString cost, carryRelease, exit;
        std::vector<RE::BSFixedString> recovery;  // by variant
    };
    std::unique_ptr<EventTags> _tags;
    const EventTags& Tags();
};

}  // namespace AnimationInjector
