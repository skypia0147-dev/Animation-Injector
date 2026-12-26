#include "runtime/EventEffects.h"
#include "runtime/ActionLinks.h"
#include "runtime/EventRegistry.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ResourceCost.h"
#include "runtime/ActionRunner.h"
#include "runtime/ActorImmunity.h"
#include "runtime/AttackDataLayer.h"
#include "runtime/ClipWindows.h"
#include "runtime/FireArrow.h"
#include "runtime/GraphVariables.h"
#include "runtime/GripHold.h"
#include "runtime/PairEventRoles.h"
#include "runtime/PairFeatures.h"
#include "runtime/PairedSession.h"
#include "runtime/Strike.h"
#include "runtime/WeaponCull.h"
#include <charconv>

namespace AnimationInjector::EventEffects {
namespace {
// A chained action may start a moment after the one before it ended (a link's transition, a pair's
// handoff): a scope stays open this long without a running action (the weapon hold this replaced
// measured the same gap as its start grace).
constexpr float kChainGrace = 1.0f;
constexpr std::uint32_t kSaveType = 'AIES';        // event effect state spells
constexpr std::uint32_t kGlobalSaveType = 'AIEG';  // globals set with restore="end", held when saved (0.12.296)

enum class Kind : std::uint8_t { kHide, kState, kTime, kIFrame, kArmor, kRotate, kGlobal, kAttack, kGuard };
struct Hold {
    RE::ActorHandle actor;
    Kind kind;
    Scope scope = 0;
    RE::FormID spell = 0;        // kState
    WeaponCull::Owner cull = 0;  // kHide
    RE::FormID immunity = 0;     // kIFrame: the ActorImmunity lease
    RE::FormID global = 0;       // kGlobal: the global, its value before the first hold and the one set
    float prior = 0.0f, applied = 0.0f;
    bool untilOff = false;   // a window waiting for its off event: the scope's end leaves it on
    std::uint64_t clip = 0;  // a window the clip that turned it on turns off: it ends with that clip
    bool timed = false;      // a window turned on for a span: `span` is the seconds left (a time scale's real ones)
    float span = 0.0f;
    bool raised = false;  // kGuard: the graph's guard is up because we put it back
};
struct OpenScope {
    RE::ActorHandle actor;
    Scope id;
    float idle = 0.0f;
};
// A state spell an event function added: removed when its last hold ends. A spell the actor had before
// is never removed.
struct AddedSpell {
    RE::ActorHandle actor;
    RE::FormID spell;
};
struct Rotation {
    RE::ActorHandle actor;
    bool initial = false;
};

std::vector<Hold> holds;
std::vector<OpenScope> scopes;
std::vector<AddedSpell> addedSpells;
std::vector<Rotation> rotations;
std::vector<std::pair<RE::FormID, RE::FormID>> savedSpells;  // (actor, spell) read from the save
struct SavedGlobal {
    RE::FormID global = 0;
    float prior = 0.0f, applied = 0.0f;
};
std::vector<SavedGlobal> savedGlobals;  // globals held when saved: given back after the load if still as set
Scope nextScope = 1;
// The global time multiplier while we hold it (11-01: eased). `prior` is what it was before our first change and
// comes back when the last time hold ends; `applied` is what we set last, so a change another mod makes in between
// is seen and left alone. An ease moves `applied` toward `goal` at `rate` per real second.
struct {
    bool owned = false;
    bool restoring = false;  // easing back to `prior`, then let go
    float prior = 1.0f, applied = 1.0f, goal = 1.0f;
    float rate = 0.0f;  // multiplier per real second; 0 = no ease running
    float ease = 0.0f;  // the last timeOn's real seconds, used again to give the time back
} timeScale;
std::array<std::atomic<std::uint32_t>, 16> armorSlots{}, guardSlots{};
std::unordered_map<std::string, RE::FormID> formCache;  // "plugin|form" -> form id (0 = missing)

const RE::BSFixedString& RotationVariable() {
    static RE::BSFixedString name("bAllowRotation");
    return name;
}
// The graph's own "a block is playing": the engine reads it to judge a hit as blocked.
void SetGuard(RE::Actor* actor, bool up) {
    static const RE::BSFixedString name("IsBlocking");
    actor->SetGraphVariableBool(name, up);
}
// One frame of a guard: up while the actor wants to block (the player's key, an NPC's own choice), down once it does
// not. The block graph writes the same variable while it plays, so only what differs is written.
void HoldGuard(Hold& h, RE::Actor* actor) {
    const bool wants = actor->AsActorState()->actorState2.wantBlocking != 0;
    if (wants == actor->IsBlocking() || (!wants && !h.raised)) return;
    SetGuard(actor, wants);
    h.raised = wants;
    logger::debug("[EventEffects] guard {:08X} {}", actor->GetFormID(), wants ? "kept up" : "let down");
}
bool Usable(RE::Actor* actor) { return actor && actor->Is3DLoaded() && !actor->IsDead() && !actor->IsInRagdollState(); }
bool Running(RE::Actor* actor) {
    if (!actor) return false;
    const auto handle = actor->GetHandle();
    if (Actions::FindRunner(actor, [](int, ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle; }))
        return true;
    const auto status = PairedSession::ReadStatus();
    if (status.phase != PairedSession::Phase::kIdle &&
        (status.initiator.actor == handle || status.target.actor == handle))
        return true;
    return ActionLinks::HasPendingTransition(handle);
}
// A function's plugin and local form as the form of type T: looked up once, then by id (a spell, a sound
// descriptor, a global).
template<class T>
T* FormOf(const EventFunctionSpec& f) {
    if (f.plugin.empty() || f.form.empty()) return nullptr;
    const auto key = f.plugin + "|" + f.form;
    auto found = formCache.find(key);
    if (found == formCache.end()) {
        RE::FormID local = 0, id = 0;
        const auto [end, ec] = std::from_chars(f.form.data(), f.form.data() + f.form.size(), local, 16);
        auto* handler = RE::TESDataHandler::GetSingleton();
        if (ec == std::errc{} && end == f.form.data() + f.form.size() && handler)
            if (auto* form = handler->LookupForm(local, f.plugin)) id = form->GetFormID();
        if (!id) logger::warn("[EventEffects] missing form {}:{}", f.plugin, f.form);
        found = formCache.emplace(key, id).first;
    }
    return found->second ? RE::TESForm::LookupByID<T>(found->second) : nullptr;
}
RE::SpellItem* SpellOf(const EventFunctionSpec& f) { return FormOf<RE::SpellItem>(f); }
// A sound's bone (0.12.296): the skeleton node it follows; root (or a missing node) is the actor's 3D.
RE::NiAVObject* BoneOf(RE::Actor* actor, const std::string& bone) {
    static const RE::BSFixedString spine("NPC Spine2 [Spn2]"), head("NPC Head [Head]"), right("NPC R Hand [RHnd]"),
        left("NPC L Hand [LHnd]");
    const RE::BSFixedString* name = bone == "head"        ? &head
                                    : bone == "rightHand" ? &right
                                    : bone == "leftHand"  ? &left
                                    : bone == "root"      ? nullptr
                                                          : &spine;
    auto* node = name ? actor->GetNodeByName(*name) : nullptr;
    return node ? node : actor->Get3D();
}
// A sound file under Data (BSResource::ID from its path) or a registered sound descriptor, at a bone.
// graphSet (1.2.0): a registered variable by name, as its type, its engine string made once (global rule 4-4 #3).
// Main thread only. A name no file registers is not in the graphs: logged once and skipped.
void SetGraphVariable(const EventFunctionSpec& f, RE::Actor* actor) {
    struct Known {
        bool registered = false;
        GraphVariables::Type type = GraphVariables::Type::kInt;
        RE::BSFixedString name;
    };
    static std::unordered_map<std::string, Known> known;
    auto it = known.find(f.name);
    if (it == known.end()) {
        Known k;
        for (const auto& v : GraphVariables::All())
            if (_stricmp(v.name.c_str(), f.name.c_str()) == 0) {
                k.registered = true;
                k.type = v.type;
                k.name = RE::BSFixedString(v.name.c_str());
            }
        if (!k.registered)
            logger::warn(
                "[EventEffects] graphSet '{}': no <VariableRegistry> registers it; nothing is written", f.name);
        it = known.emplace(f.name, std::move(k)).first;
    }
    const auto& k = it->second;
    if (!k.registered) return;
    bool ok = false;
    switch (k.type) {
    case GraphVariables::Type::kBool: ok = actor->SetGraphVariableBool(k.name, f.value != 0.0f); break;
    case GraphVariables::Type::kInt: ok = actor->SetGraphVariableInt(k.name, static_cast<std::int32_t>(f.value)); break;
    case GraphVariables::Type::kFloat: ok = actor->SetGraphVariableFloat(k.name, f.value); break;
    }
    if (!ok)
        logger::debug(
            "[EventEffects] graphSet '{}' = {} refused by {:08X}'s active graph", f.name, f.value, actor->GetFormID());
}
void PlaySound(const EventFunctionSpec& f, RE::Actor* actor) {
    auto* audio = RE::BSAudioManager::GetSingleton();
    auto* node = BoneOf(actor, f.bone);
    if (!audio || !node) return;
    RE::BSSoundHandle handle;
    if (f.file.empty()) {
        auto* descriptor = FormOf<RE::BGSSoundDescriptorForm>(f);
        if (!descriptor || !audio->GetSoundHandle(handle, descriptor)) return;
    } else {
        RE::BSResource::ID id;
        id.GenerateFromPath(f.file.c_str());
        audio->GetSoundHandleByFile(handle, id, 0x1A, 0);
    }
    if (!handle.IsValid()) {
        logger::warn("[EventEffects] sound '{}' {}:{} could not be played", f.file, f.plugin, f.form);
        return;
    }
    handle.SetVolume(std::clamp(f.volume, 0.0f, 1.0f));
    logger::debug("[EventEffects] sound '{}' {}:{} volume {:.2f} at {}", f.file, f.plugin, f.form, f.volume, f.bone);
    handle.SetPosition(node->world.translate);
    handle.SetObjectToFollow(node);
    handle.Play();
}
// The actors with a hold of this kind, for the event hook on any thread.
void PublishSlots(std::array<std::atomic<std::uint32_t>, 16>& slots, Kind kind) {
    std::size_t slot = 0;
    for (const auto& h : holds)
        if (h.kind == kind && slot < slots.size()) {
            const auto id = h.actor.native_handle();
            bool seen = false;
            for (std::size_t i = 0; i < slot; ++i) seen |= slots[i].load() == id;
            if (!seen) slots[slot++].store(id);
        }
    for (; slot < slots.size(); ++slot) slots[slot].store(0);
}
void PublishHolds() {
    PublishSlots(armorSlots, Kind::kArmor);
    PublishSlots(guardSlots, Kind::kGuard);
}
bool Holds(RE::ActorHandle actor, Kind kind) {
    return std::any_of(holds.begin(), holds.end(), [&](const Hold& h) { return h.actor == actor && h.kind == kind; });
}
// Another mod set the multiplier since we last did: it is theirs now.
bool TimeTaken() { return std::fabs(RE::BSTimer::QGlobalTimeMultiplierTarget() - timeScale.applied) >= 0.0001f; }
void SetTime(float value) {
    timeScale.applied = value;
    if (auto* timer = RE::BSTimer::GetSingleton()) timer->SetGlobalTimeMultiplier(value, false);
}
void LetGoOfTime() {
    timeScale.owned = timeScale.restoring = false;
    timeScale.rate = 0.0f;
}
// Moves toward `goal` over `ease` real seconds (0 = at once).
void HeadFor(float goal, float ease) {
    timeScale.goal = goal;
    timeScale.rate = 0.0f;
    if (ease > 0.0f && std::fabs(goal - timeScale.applied) >= 0.0001f)
        timeScale.rate = std::fabs(goal - timeScale.applied) / ease;
    else
        SetTime(goal);
}
// The last time hold ended: back to the value before our first change, eased as the last timeOn was (`instant`:
// a load, where the old game's frames are gone).
void RestoreTime(bool instant = false) {
    if (!timeScale.owned) return;
    if (TimeTaken()) {
        LetGoOfTime();
        return;
    }
    timeScale.restoring = true;
    HeadFor(timeScale.prior, instant ? 0.0f : timeScale.ease);
    if (timeScale.rate == 0.0f) LetGoOfTime();
}
// Every frame: one step of a running ease. `delta` is game time, so real time is it over the multiplier now.
void EaseTime(float delta) {
    if (!timeScale.owned || timeScale.rate == 0.0f) return;
    if (TimeTaken()) {
        LetGoOfTime();
        return;
    }
    const float now = RE::BSTimer::QGlobalTimeMultiplier();
    const float real = delta / std::max(now, 0.01f);
    const float step = timeScale.rate * real, left = timeScale.goal - timeScale.applied;
    if (std::fabs(left) <= step) {
        SetTime(timeScale.goal);
        timeScale.rate = 0.0f;
        if (timeScale.restoring) LetGoOfTime();
    } else
        SetTime(timeScale.applied + (left > 0 ? step : -step));
}
// Ends one hold, already taken out of `holds`: the state it changed returns when no hold of its kind
// is left there.
void End(const Hold& h) {
    auto actor = h.actor.get();
    switch (h.kind) {
    case Kind::kHide: WeaponCull::Show(h.cull); break;
    case Kind::kIFrame: {
        auto lease = h.immunity;
        ActorImmunity::Release(lease);
        break;
    }
    case Kind::kState:
        if (std::none_of(holds.begin(), holds.end(),
                [&](const Hold& o) { return o.actor == h.actor && o.kind == Kind::kState && o.spell == h.spell; })) {
            const auto added = std::find_if(addedSpells.begin(), addedSpells.end(),
                [&](const AddedSpell& a) { return a.actor == h.actor && a.spell == h.spell; });
            if (added != addedSpells.end()) {
                if (auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(h.spell); spell && actor)
                    actor->RemoveSpell(spell);
                addedSpells.erase(added);
            }
        }
        break;
    case Kind::kGlobal:
        if (std::none_of(holds.begin(), holds.end(),
                [&](const Hold& o) { return o.kind == Kind::kGlobal && o.global == h.global; }))
            if (auto* global = RE::TESForm::LookupByID<RE::TESGlobal>(h.global);
                global && std::fabs(global->value - h.applied) < 0.0001f)
                global->value = h.prior;
        break;
    case Kind::kRotate:
        if (std::none_of(holds.begin(), holds.end(),
                [&](const Hold& o) { return o.actor == h.actor && o.kind == Kind::kRotate; })) {
            const auto found =
                std::find_if(rotations.begin(), rotations.end(), [&](const Rotation& r) { return r.actor == h.actor; });
            if (found != rotations.end()) {
                // The true seen at the start belonged to an action's Rotate window: given back only while that
                // window is still open, else false (11-04: a true outliving its owner keeps the engine turning in
                // place and the actor cannot walk).
                if (actor && actor->Is3DLoaded())
                    actor->SetGraphVariableBool(
                        RotationVariable(), found->initial && Actions::RotationWindowOpen(actor.get()));
                rotations.erase(found);
            }
        }
        break;
    case Kind::kGuard:
        // One we put back up does not outlive its last hold: a block graph that plays by then writes its own again.
        if (h.raised && actor && actor->Is3DLoaded() && !Holds(h.actor, Kind::kGuard)) SetGuard(actor.get(), false);
        break;
    case Kind::kAttack:
        // The event's attack data goes with its last hold: the action's own, or the value from before, comes back.
        if (actor && std::none_of(holds.begin(), holds.end(),
                         [&](const Hold& o) { return o.actor == h.actor && o.kind == Kind::kAttack; }))
            AttackDataLayer::ClearEvent(actor.get());
        break;
    default: break;
    }
}
template<class Pred>
void Release(Pred&& pred, const char* reason) {
    std::vector<Hold> ended;
    for (const auto& h : holds)
        if (pred(h)) ended.push_back(h);
    if (ended.empty()) return;
    std::erase_if(holds, pred);
    for (const auto& h : ended) {
        End(h);
        logger::debug("[EventEffects] hold ended actor={:08X} kind={} scope={} reason={}", h.actor.native_handle(),
            static_cast<int>(h.kind), h.scope, reason);
    }
    if (!std::any_of(holds.begin(), holds.end(), [](const Hold& h) { return h.kind == Kind::kTime; })) RestoreTime();
    PublishHolds();
}
Hold* Find(RE::ActorHandle actor, Kind kind, Scope scope, RE::FormID spell = 0) {
    const auto it = std::find_if(holds.begin(), holds.end(),
        [&](const Hold& h) { return h.actor == actor && h.kind == kind && h.scope == scope && h.spell == spell; });
    return it == holds.end() ? nullptr : &*it;
}
// A window turned on for a span lasts that long whatever plays (11-02). Else one a registered event or an AI.
// command turns on lasts as long as the clip that sent it when that clip turns it off later (11-02), or while its
// off can come (an event registered to send it, an AI. command's always) until that off (11-01). The latest on
// decides.
void Bind(Hold& hold, const EventFunctionSpec& f, const Context& context, EventOp off) {
    hold.timed = f.span > 0.0f;
    hold.span = f.span;
    hold.clip = f.span > 0.0f ? 0 : context.clip;
    hold.untilOff =
        f.span > 0.0f || (!context.clip && context.registered && (context.command || EventRegistry::Registers(off)));
}
// A window delayed past the end of the clip that owned it: that clip's window is over.
bool Over(const EventFunctionSpec& f, const Context& context) {
    if (f.span > 0.0f || !context.clip || ClipWindows::Known(context.clip)) return false;
    logger::debug("[EventEffects] '{}' window skipped: its clip already ended", context.origin);
    return true;
}
void RunOn(const EventFunctionSpec& f, const Context& context, RE::Actor* actor, Scope scope) {
    const auto handle = actor->GetHandle();
    switch (f.op) {
    case EventOp::kHide:
        if (auto* h = Find(handle, Kind::kHide, scope))
            WeaponCull::Hide(h->cull, actor);
        else {
            Hold hold{handle, Kind::kHide, scope};
            hold.cull = WeaponCull::NewOwner();
            WeaponCull::Hide(hold.cull, actor);
            holds.push_back(hold);
        }
        break;
    case EventOp::kShow:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kHide; }, "show");
        break;
    case EventOp::kMagicCast:
        if (auto* spell = SpellOf(f))
            if (auto* caster = actor->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant)) {
                caster->CastSpellImmediate(spell, false, actor, 1.0f, false, 0.0f, actor);
            }
        break;
    case EventOp::kMagicAdd:
        // Only an ability or a disease stays on an actor; any other spell added would be learned (the magic menu),
        // so it is cast instead (user decision 11-01).
        if (auto* spell = SpellOf(f); spell && spell->GetSpellType() != RE::MagicSystem::SpellType::kAbility &&
                                      spell->GetSpellType() != RE::MagicSystem::SpellType::kDisease) {
            if (auto* caster = actor->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant))
                caster->CastSpellImmediate(spell, false, actor, 1.0f, false, 0.0f, actor);
        } else if (spell && !Find(handle, Kind::kState, scope, spell->GetFormID())) {
            const bool had = actor->HasSpell(spell);
            const bool ours = std::any_of(addedSpells.begin(), addedSpells.end(),
                [&](const AddedSpell& a) { return a.actor == handle && a.spell == spell->GetFormID(); });
            if (!had && actor->AddSpell(spell)) addedSpells.push_back({handle, spell->GetFormID()});
            if (!had || ours) holds.push_back({handle, Kind::kState, scope, spell->GetFormID()});
        }
        break;
    case EventOp::kMagicRemove:
        if (auto* spell = SpellOf(f)) {
            const auto id = spell->GetFormID();
            Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kState && h.spell == id; },
                "magic remove");
            // One the actor had before is removed too, as Payload Interpreter's @UNAPPLYSPELL does (11-01).
            if (actor->HasSpell(spell)) actor->RemoveSpell(spell);
        }
        break;
    case EventOp::kCost: ResourceCost::Spend(actor, f.stamina, f.magicka, f.health, f.costPercent); break;
    case EventOp::kShake:
        if (actor->IsPlayerRef())
            RE::ShakeCamera(
                std::clamp(f.strength, 0.0f, 10.0f), actor->GetPosition(), std::clamp(f.duration, 0.0f, 30.0f));
        break;
    case EventOp::kStopVelocity:
        if (auto* controller = actor->GetCharController()) controller->SetLinearVelocityImpl(RE::hkVector4(0, 0, 0, 0));
        break;
    case EventOp::kTimeOn:
        if (actor->IsPlayerRef() && !Over(f, context))
            if (RE::BSTimer::GetSingleton()) {
                if (!timeScale.owned || TimeTaken()) {
                    timeScale.prior = timeScale.applied = RE::BSTimer::QGlobalTimeMultiplierTarget();
                    timeScale.owned = true;
                }
                timeScale.restoring = false;
                timeScale.ease = f.ease;
                HeadFor(f.factor, f.ease);
                if (auto* h = Find(handle, Kind::kTime, scope))
                    Bind(*h, f, context, EventOp::kTimeOff);
                else {
                    Hold hold{handle, Kind::kTime, scope};
                    Bind(hold, f, context, EventOp::kTimeOff);
                    holds.push_back(hold);
                }
            }
        break;
    case EventOp::kTimeOff:
        if (actor->IsPlayerRef()) Release([](const Hold& h) { return h.kind == Kind::kTime; }, "timeOff");
        break;
    case EventOp::kIFrameOn:
        if (Over(f, context)) break;
        if (auto* h = Find(handle, Kind::kIFrame, scope))
            Bind(*h, f, context, EventOp::kIFrameOff);
        else {
            Hold hold{handle, Kind::kIFrame, scope};
            Bind(hold, f, context, EventOp::kIFrameOff);
            hold.immunity = ActorImmunity::Acquire(actor);
            if (hold.immunity) holds.push_back(hold);
        }
        break;
    case EventOp::kIFrameOff:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kIFrame; }, "iframeOff");
        break;
    case EventOp::kArmorOn:
        if (Over(f, context)) break;
        if (auto* h = Find(handle, Kind::kArmor, scope))
            Bind(*h, f, context, EventOp::kArmorOff);
        else {
            Hold hold{handle, Kind::kArmor, scope};
            Bind(hold, f, context, EventOp::kArmorOff);
            holds.push_back(hold);
        }
        PublishHolds();
        break;
    case EventOp::kArmorOff:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kArmor; }, "armorOff");
        break;
    case EventOp::kRotateOn:
        if (Over(f, context)) break;
        if (std::none_of(rotations.begin(), rotations.end(), [&](const Rotation& r) { return r.actor == handle; })) {
            bool initial = false;
            if (!actor->GetGraphVariableBool(RotationVariable(), initial)) break;
            rotations.push_back({handle, initial});
        }
        actor->SetGraphVariableBool(RotationVariable(), true);
        if (auto* h = Find(handle, Kind::kRotate, scope))
            Bind(*h, f, context, EventOp::kRotateOff);
        else {
            Hold hold{handle, Kind::kRotate, scope};
            Bind(hold, f, context, EventOp::kRotateOff);
            holds.push_back(hold);
        }
        break;
    case EventOp::kRotateOff:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kRotate; }, "rotateOff");
        break;
    case EventOp::kAttackDataOn:
        // The sender's attack data (1.1.0): its race's by name, over the one its action named. It ends at its off, with
        // the clip that sent it (ClipWindowsJudge::kEndsWithClip: no off needed), after its span, at the end of the run
        // it was turned on in, or once the engine replaced it (Update); it never waits for an off as the other windows
        // do, since the next attack names its own.
        if (Over(f, context) || !AttackDataLayer::SetEvent(actor, f.name, context.origin)) break;
        if (auto* h = Find(handle, Kind::kAttack, scope)) {
            Bind(*h, f, context, EventOp::kAttackDataOff);
            h->untilOff = h->timed;
        } else {
            Hold hold{handle, Kind::kAttack, scope};
            Bind(hold, f, context, EventOp::kAttackDataOff);
            hold.untilOff = hold.timed;
            holds.push_back(hold);
        }
        logger::debug("[EventEffects] attack data '{}' on {:08X}: clip {} span {:.2f}", f.name, actor->GetFormID(),
            context.clip, f.span);
        break;
    case EventOp::kAttackDataOff:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kAttack; }, "attackDataOff");
        break;
    case EventOp::kGuardOn: {
        if (Over(f, context)) break;
        auto* h = Find(handle, Kind::kGuard, scope);
        if (!h) h = &holds.emplace_back(Hold{handle, Kind::kGuard, scope});
        Bind(*h, f, context, EventOp::kGuardOff);
        HoldGuard(*h, actor);
        PublishHolds();
        break;
    }
    case EventOp::kGuardOff:
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kGuard; }, "guardOff");
        break;
    case EventOp::kCancel: PairFeatures::RequestCancel(handle); break;
    case EventOp::kFireArrow:
        if (actor->IsPlayerRef()) FireArrow::Direct(actor, f.arrowDamage, context.origin, 0.0f);
        break;
    case EventOp::kRagdoll:
        if (actor->IsDead() || actor->IsOnMount() || !actor->Is3DLoaded()) break;
        if (auto* process = actor->GetActorRuntimeData().currentProcess) {
            // A pair holds its actors out of physics: this role leaves it first, and the pair's end then
            // reconciles its flags and watches its get-up (no-op outside a pair). A target the pair pushes is let
            // go, not lost: the initiator plays on (no-op outside a pair and for the initiator).
            PairedSession::NoteReleasedByPair(handle);
            PairFeatures::ReleasePhysics(handle);
            const auto at = actor->GetPosition();
            const auto point = RagdollPush::PushPoint(f.direction, at.x, at.y, at.z, actor->GetAngleZ());
            process->KnockExplosion(
                actor, RE::NiPoint3(point.x, point.y, point.z), RagdollPush::ForceOf(f.direction, f.force));
        }
        break;
    case EventOp::kSound: PlaySound(f, actor); break;
    case EventOp::kGlobalSet:
        if (auto* global = FormOf<RE::TESGlobal>(f)) {
            // restore="end": the value before the first such hold comes back when the run ends (or at a load, see
            // PostLoad); a global set without it stays as set.
            if (f.restore) {
                const auto held = std::find_if(holds.begin(), holds.end(),
                    [&](const Hold& h) { return h.kind == Kind::kGlobal && h.global == global->GetFormID(); });
                Hold hold{handle, Kind::kGlobal, scope};
                hold.global = global->GetFormID();
                hold.prior = held != holds.end() ? held->prior : global->value;
                hold.applied = f.value;
                for (auto& h : holds)
                    if (h.kind == Kind::kGlobal && h.global == hold.global) h.applied = f.value;
                holds.push_back(hold);
            }
            global->value = f.value;
        }
        break;
    case EventOp::kGraphSet: SetGraphVariable(f, actor); break;
    case EventOp::kModEvent:
        if (auto* source = SKSE::GetModCallbackEventSource()) {
            SKSE::ModCallbackEvent event{RE::BSFixedString(f.name), RE::BSFixedString(f.text), f.number, actor};
            source->SendEvent(std::addressof(event));
        }
        break;
    case EventOp::kStrike: {
        // The changed actor attacks; in a pair, its partner is the other role.
        const auto partner = handle == context.sender    ? context.partner
                             : handle == context.partner ? context.sender
                                                         : RE::ActorHandle{};
        Strike::Run(actor, partner, f.strike);
        break;
    }
    // A hold outlives the clip that sent it (1.0.9): its own release or an automatic one ends it, not the run.
    case EventOp::kGripHold: GripHold::Hold(actor, f.gripHand, f.gripView); break;
    case EventOp::kGripRelease: GripHold::Release(actor, f.gripHand, f.gripView); break;
    case EventOp::kAnimEvent: {
        // As the graph would have sent it (1.1.0): to the actor's own animation event sink, with its active graph as
        // the source, the delivery GetUpHandoff verified. The engine's handlers for the name run on the actor.
        RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
        if (f.name.empty() || !actor->GetAnimationGraphManager(manager) || !manager) break;
        RE::BSTSmartPointer<RE::BShkbAnimationGraph> graph;
        {
            RE::BSSpinLockGuard lock(manager->GetRuntimeData().updateLock);
            const auto active = manager->GetRuntimeData().activeGraph;
            if (active < manager->graphs.size()) graph = manager->graphs[active];
        }
        if (!graph) break;
        const RE::BSAnimationGraphEvent event{RE::BSFixedString(f.name), actor, RE::BSFixedString{}};
        static_cast<RE::BSTEventSink<RE::BSAnimationGraphEvent>*>(actor)->ProcessEvent(
            &event, graph->GetEventSource<RE::BSAnimationGraphEvent>());
        logger::debug("[AnimEvent] '{}' -> {:08X} '{}'", context.origin, actor->GetFormID(), f.name);
        break;
    }
    }
    logger::debug("[EventEffects] '{}' op={} actor={:08X} scope={}", context.origin, static_cast<int>(f.op),
        actor->GetFormID(), scope);
}
std::vector<RE::ActorHandle> TargetsOf(const EventFunctionSpec& f, const Context& c) {
    std::vector<RE::ActorHandle> out;
    auto add = [&](RE::ActorHandle h) {
        if (h && std::find(out.begin(), out.end(), h) == out.end()) out.push_back(h);
    };
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto playerHandle = player ? player->GetHandle() : RE::ActorHandle{};
    if (c.senderRole == 0 || c.senderRole == 1) {
        const std::array<RE::ActorHandle, 2> roles =
            c.senderRole == 0 ? std::array{c.sender, c.partner} : std::array{c.partner, c.sender};
        const int playerRole = roles[0] == playerHandle ? 0 : roles[1] == playerHandle ? 1 : -1;
        const auto mask = PairEventRoles::Targets(f.target, c.senderRole, playerRole);
        for (int i = 0; i < 2; ++i)
            if (mask & (1u << i)) add(roles[i]);
        if (f.target == EventTarget::kPlayer && playerRole < 0) add(playerHandle);
    } else if (f.target == EventTarget::kSender || f.target == EventTarget::kBoth)
        add(c.sender);
    else if (f.target == EventTarget::kPlayer)
        add(playerHandle);
    return out;
}
}

Scope ScopeOf(RE::Actor* actor) {
    if (!actor) return 0;
    const auto handle = actor->GetHandle();
    for (const auto& s : scopes)
        if (s.actor == handle) return s.id;
    if (!Running(actor)) return 0;
    scopes.push_back({handle, nextScope});
    logger::debug("[EventEffects] scope {} opened actor={:08X}", nextScope, actor->GetFormID());
    return nextScope++;
}
Context ContextFor(RE::Actor* sender, const char* origin) {
    Context c;
    if (!sender) return c;
    c.sender = sender->GetHandle();
    c.senderIsPlayer = sender->IsPlayerRef();
    c.origin = origin ? origin : "";
    const auto status = PairedSession::ReadStatus();
    if (status.phase != PairedSession::Phase::kIdle) {
        if (status.initiator.actor == c.sender) {
            c.senderRole = 0;
            c.partner = status.target.actor;
        } else if (status.target.actor == c.sender) {
            c.senderRole = 1;
            c.partner = status.initiator.actor;
        }
    }
    return c;
}
void RunFor(const EventFunctionSpec& function, const Context& context, const std::vector<RE::ActorHandle>& targets) {
    auto sender = context.sender.get();
    const Scope senderScope = ScopeOf(sender.get());
    for (const auto& handle : targets) {
        auto actor = handle.get();
        if (!Usable(actor.get())) continue;
        const Scope own = ScopeOf(actor.get());
        RunOn(function, context, actor.get(), own ? own : senderScope);
    }
}
void Run(const EventFunctionSpec& function, const Context& context) {
    RunFor(function, context, TargetsOf(function, context));
}

void EndClips(const std::vector<std::uint64_t>& clips) {
    if (clips.empty()) return;
    Release([&](const Hold& h) { return h.clip && std::find(clips.begin(), clips.end(), h.clip) != clips.end(); },
        "clip-ended");
}
void Update(float delta) {
    if (!std::isfinite(delta) || delta < 0 || delta > 1.0f) delta = 0.0f;
    Strike::Update(delta);
    // A span counts game time; a time scale's real time, as its ease (the game runs at the multiplier).
    const float real = delta / std::max(RE::BSTimer::QGlobalTimeMultiplier(), 0.01f);
    bool spent = false;
    for (auto& h : holds)
        if (h.timed) {
            h.span -= h.kind == Kind::kTime ? real : delta;
            spent = spent || h.span <= 0.0f;
        }
    if (spent) Release([](const Hold& h) { return h.timed && h.span <= 0.0f; }, "span");
    EaseTime(delta);
    for (auto it = scopes.begin(); it != scopes.end();) {
        auto actor = it->actor.get();
        if (actor && actor->Is3DLoaded() && !actor->IsDead() && Running(actor.get()))
            it->idle = 0.0f;
        else
            it->idle += delta;
        if (actor && actor->Is3DLoaded() && !actor->IsDead() && it->idle <= kChainGrace) {
            ++it;
            continue;
        }
        const auto id = it->id;
        it = scopes.erase(it);
        Release([&](const Hold& h) { return h.scope == id && !h.untilOff; }, "scope-ended");
        logger::debug("[EventEffects] scope {} closed", id);
    }
    std::vector<RE::ActorHandle> gone, replaced, unguarded;
    for (auto& h : holds) {
        auto actor = h.actor.get();
        if (!Usable(actor.get())) {
            if (std::find(gone.begin(), gone.end(), h.actor) == gone.end()) gone.push_back(h.actor);
        } else if (h.kind == Kind::kHide)
            WeaponCull::Hide(h.cull, actor.get());
        else if (h.kind == Kind::kAttack && !AttackDataLayer::EventInEffect(actor.get()))
            replaced.push_back(h.actor);
        else if (h.kind == Kind::kGuard) {
            if (h.scope && !h.untilOff && !Running(actor.get()))
                unguarded.push_back(h.actor);
            else
                HoldGuard(h, actor.get());
        }
    }
    for (const auto& handle : gone) Release([&](const Hold& h) { return h.actor == handle; }, "actor-unavailable");
    // Attack data the engine replaced since (a vanilla attack started): that hold is over, nothing is written back.
    for (const auto& handle : replaced)
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kAttack; }, "attack-data-replaced");
    for (const auto& handle : unguarded)
        Release([&](const Hold& h) { return h.actor == handle && h.kind == Kind::kGuard && h.scope && !h.untilOff; },
            "run-ended");
}
namespace {
bool InSlots(const std::array<std::atomic<std::uint32_t>, 16>& slots, RE::ActorHandle actor) {
    const auto id = actor.native_handle();
    return id && std::any_of(slots.begin(), slots.end(), [&](const auto& slot) { return slot.load() == id; });
}
}
bool HyperArmorFor(RE::ActorHandle actor) { return InSlots(armorSlots, actor); }
bool GuardFor(RE::ActorHandle actor) { return InSlots(guardSlots, actor); }
void ResetOnLoad() {
    // Weapon nodes and graph variables belong to the old 3D: forget them. The ghost state is saved with
    // the actor, and time is global: give it back.
    for (const auto& h : holds)
        if (h.kind == Kind::kIFrame) {
            auto lease = h.immunity;
            ActorImmunity::Release(lease);
        }
    holds.clear();
    scopes.clear();
    AttackDataLayer::Reset();
    addedSpells.clear();
    Strike::ResetOnLoad();
    rotations.clear();
    RestoreTime(true);
    PublishHolds();
}
void SaveGlobals(SKSE::SerializationInterface* s) {
    std::vector<SavedGlobal> globals;
    for (const auto& h : holds)
        if (h.kind == Kind::kGlobal &&
            std::none_of(globals.begin(), globals.end(), [&](const SavedGlobal& g) { return g.global == h.global; }))
            globals.push_back({h.global, h.prior, h.applied});
    if (globals.empty()) return;
    if (!s->OpenRecord(kGlobalSaveType, 1)) {
        logger::error("[EventEffects] failed to open the global record");
        return;
    }
    const auto count = static_cast<std::uint32_t>(globals.size());
    s->WriteRecordData(count);
    for (const auto& g : globals) {
        s->WriteRecordData(g.global);
        s->WriteRecordData(g.prior);
        s->WriteRecordData(g.applied);
    }
}
void Save(SKSE::SerializationInterface* s) {
    SaveGlobals(s);
    std::vector<std::pair<RE::FormID, RE::FormID>> spells;
    for (const auto& added : addedSpells)
        if (auto actor = added.actor.get()) spells.emplace_back(actor->GetFormID(), added.spell);
    if (spells.empty()) return;
    if (!s->OpenRecord(kSaveType, 1)) {
        logger::error("[EventEffects] failed to open the state spell record");
        return;
    }
    const auto count = static_cast<std::uint32_t>(spells.size());
    s->WriteRecordData(count);
    for (const auto& [actor, spell] : spells) {
        s->WriteRecordData(actor);
        s->WriteRecordData(spell);
    }
}
bool LoadRecord(SKSE::SerializationInterface* s, std::uint32_t type, std::uint32_t version, std::uint32_t) {
    if (type == kGlobalSaveType) {
        savedGlobals.clear();
        std::uint32_t count = 0;
        if (version != 1 || s->ReadRecordData(count) != sizeof(count)) return true;
        for (std::uint32_t i = 0; i < count && i < 4096; ++i) {
            SavedGlobal g;
            RE::FormID resolved = 0;
            if (s->ReadRecordData(g.global) != sizeof(g.global) || s->ReadRecordData(g.prior) != sizeof(g.prior) ||
                s->ReadRecordData(g.applied) != sizeof(g.applied))
                break;
            if (s->ResolveFormID(g.global, resolved)) savedGlobals.push_back({resolved, g.prior, g.applied});
        }
        return true;
    }
    if (type != kSaveType) return false;
    savedSpells.clear();
    std::uint32_t count = 0;
    if (version != 1 || s->ReadRecordData(count) != sizeof(count)) return true;
    for (std::uint32_t i = 0; i < count && i < 4096; ++i) {
        RE::FormID actor = 0, spell = 0, resolvedActor = 0, resolvedSpell = 0;
        if (s->ReadRecordData(actor) != sizeof(actor) || s->ReadRecordData(spell) != sizeof(spell)) break;
        if (s->ResolveFormID(actor, resolvedActor) && s->ResolveFormID(spell, resolvedSpell))
            savedSpells.emplace_back(resolvedActor, resolvedSpell);
    }
    return true;
}
void PostLoad() {
    // A global set with restore="end" that was still held when saved: its value before, if no one set it since.
    for (const auto& g : savedGlobals)
        if (auto* global = RE::TESForm::LookupByID<RE::TESGlobal>(g.global);
            global && std::fabs(global->value - g.applied) < 0.0001f) {
            global->value = g.prior;
            logger::info("[EventEffects] restored global {:08X} held when saved", g.global);
        }
    savedGlobals.clear();
    for (const auto& [actorId, spellId] : savedSpells) {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorId);
        auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(spellId);
        if (actor && spell && actor->HasSpell(spell)) {
            actor->RemoveSpell(spell);
            logger::info("[EventEffects] removed state spell {:08X} held when saved from {:08X}", spellId, actorId);
        }
    }
    savedSpells.clear();
}
}
