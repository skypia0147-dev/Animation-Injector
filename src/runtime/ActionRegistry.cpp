#include "core/PairRootRuntime.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/NativePairAlignment.h"
#include "core/NativePairEnd.h"
#include "core/PairRootScale.h"
#include "PCH.h"
#include "core/ExitBlendHooks.h"
#include "core/InputDispatchHook.h"
#include "runtime/InputSink.h"
#include "runtime/EventHistory.h"
#include "runtime/ActionRegistry.h"
#include "api/PluginAPI.h"
#include "runtime/DefaultExits.h"
#include "runtime/ClipPresence.h"
#include "runtime/LowerMotion.h"
#include "runtime/PartRunner.h"
#include "runtime/Signals.h"
#include "runtime/InputVariables.h"
#include "runtime/PayloadCommands.h"
#include "runtime/NpcDecision.h"
#include "runtime/ActionRunner.h"
#include "runtime/ClipIndex.h"
#include "core/EventMaps.h"
#include "core/AirControl.h"
#include "core/SpaceProbe.h"
#include "Settings.h"
#include <unordered_set>
#include <mutex>
#include "runtime/PairedSession.h"
#include "runtime/Carry.h"
#include "runtime/PairFeatures.h"
#include "runtime/ActionLinks.h"
#include "runtime/Qte.h"
#include "runtime/GetUpHandoff.h"
#include "runtime/FlowLinkRoutes.h"
#include "runtime/DeclarationCatalog.h"
#include "runtime/EventRegistry.h"
#include "runtime/GripHold.h"
#include "runtime/EquipmentCondition.h"
#include "runtime/EventSuppression.h"
#include "runtime/ExtendedConditions.h"
#include "runtime/BoundedMailbox.h"
#include "runtime/MainThread.h"
#include "runtime/RunnerSet.h"
#include "runtime/ViewGuard.h"
#include "runtime/AnnotationCommands.h"
#include "runtime/ActionHistory.h"
#include "runtime/HitHistory.h"
#include "runtime/TdmMovement.h"
#include "runtime/HeldKeys.h"
#include "runtime/PrecisionRecoil.h"
#include "runtime/AttackDataLayer.h"
#include "ui/QteMenu.h"
#include "core/StartupRecord.h"
#include <atomic>
#include <future>
#include <shared_mutex>

std::uint32_t AnimationInjector::MainThread::CurrentId() { return ::GetCurrentThreadId(); }

namespace AnimationInjector::Actions {
bool HasChance(int action) {
    if (action < 0 || action >= Count()) return false;
    const auto& predicates = Spec(action).flow.predicates;
    return std::any_of(
        predicates.begin(), predicates.end(), [](const auto& p) { return p.test == ConditionFlowXml::Test::kChance; });
}
RE::ActorHandle CaptureTarget(RE::Actor* actor, int action, RE::ActorHandle partner) {
    if (partner.native_handle() != 0 || action < 0 || action >= Count() || !actor || !actor->Is3DLoaded())
        return partner;
    const auto& spec = Spec(action);
    if (spec.flow.nodes.empty())
        return spec.paired.enabled ? ActionRunner::PairedTargetFor(actor, action) : RE::ActorHandle{};
    // Search actual Play destinations before race/health evaluation. Retain
    // the nearest candidate across rigs; failed branches never retarget.
    RE::ActorHandle best;
    float distance = std::numeric_limits<float>::max();
    bool paired = false;
    std::vector<int> visited;
    for (const auto& node : spec.flow.nodes) {
        if (node.kind != ConditionFlow::Kind::kAction || node.action < 0 ||
            node.action >= static_cast<int>(spec.flowActions.size()))
            continue;
        const int i = IndexOf(spec.flowActions[node.action]);
        if (i < 0 || std::find(visited.begin(), visited.end(), i) != visited.end()) continue;
        visited.push_back(i);
        if (!Spec(i).paired.enabled) continue;
        paired = true;
        auto handle = ActionRunner::PairedTargetFor(actor, i);
        auto candidate = handle.get();
        if (!candidate) continue;
        const float d = actor->GetPosition().GetDistance(candidate->GetPosition());
        if (d < distance) {
            best = handle;
            distance = d;
        }
    }
    if (paired) return best;
    // A start choosing among non-pair actions (0.12.299): the actor ahead unless it names the combat target. A
    // transition going through a card keeps the combat target.
    if (spec.trigger.frontTarget)
        return ActionRunner::FrontTargetFor(actor, spec.trigger.targetRange, spec.trigger.targetAngle);
    return actor->GetActorRuntimeData().currentCombatTarget;
}

namespace {
// Whether the player's weapon was drawn outside our actions (runtime/TdmMovement.h picks TDM's setting by it):
// refreshed every frame none of ours plays, kept while one does (the game reports the weapon sheathed in our states).
std::atomic_bool g_freeWeaponDrawn{false};
// The direction a movement condition reads: the keys', forward in TDM's directional setting; -1 unloaded.
int ReadDirection(bool refresh = false) {
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->Is3DLoaded()) return -1;
    const int keys = static_cast<int>(InputSink::Get()->CurrentMoveDir(MoveDir::kNone));
    const bool ours =
        FindRunner(player, [](int, ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle; });
    if (!ours) {
        g_freeWeaponDrawn = player->AsActorState()->IsWeaponDrawn();
        // Walking outside our actions brings the engine's motion heading to the body's (runtime/TdmTurn.h).
        if (auto* cc = player->GetCharController()) {
            RE::hkVector4 v;
            cc->GetLinearVelocityImpl(v);
            if (std::hypot(v.quad.m128_f32[0], v.quad.m128_f32[1]) > 0.5f) ActionRunner::ResetPlayerSteer();
        }
    }
    return TdmMovement::ForCharacter(keys, TdmMovement::Current(g_freeWeaponDrawn.load(), refresh));
}
}

int MoveDirection() { return ReadDirection(); }

TdmMovement::Mode TdmMode() { return TdmMovement::Current(g_freeWeaponDrawn.load()); }

void CaptureMovement(ConditionValues::Request& request) {
    if (request.movementCaptured) return;
    request.CaptureMovement(ReadDirection(true));
}

void CaptureHeld(ConditionValues::Request& request) {
    if (request.heldCaptured) return;
    request.CaptureHeld(HeldKeys::Get().ChainHeldTime(InputSink::Get()->Now()));
}

int ResolveFlow(
    RE::Actor* actor, int action, RE::ActorHandle partner, bool requireAvailable, ConditionValues::Request* request) {
    if (action < 0 || action >= Count() || !actor || !actor->Is3DLoaded()) return -1;
    const auto& spec = Spec(action);
    if (spec.flow.nodes.empty()) return action;
    auto other = partner.get();
    ConditionValues::Request localRequest;
    auto& random = request ? *request : localRequest;
    CaptureMovement(random);
    CaptureHeld(random);
    const auto result = ConditionFlow::Select(
        spec.flow.nodes, spec.flow.entry, spec.flow.predicates.size(), spec.flowActions.size(),
        [&](int index) {
            using Value = ConditionFlow::Value;
            using Test = ConditionFlowXml::Test;
            const auto& p = spec.flow.predicates[index];
            auto* subject = p.subject == ConditionFlowXml::Subject::kSelf ? actor : other.get();
            if (!subject || !subject->Is3DLoaded()) return Value::kUnavailable;
            if (p.test >= Test::kRig)
                return ExtendedConditions::Evaluate(p, subject,
                    p.subject == ConditionFlowXml::Subject::kSelf ? other.get() : actor, action, index, random);
            bool answer = false;
            switch (p.test) {
            case Test::kEquippedType: {
                if (!subject->GetActorRuntimeData().currentProcess) return Value::kUnavailable;
                auto* equipped = subject->GetEquippedObject(p.leftHand);
                answer = MatchesEquippedType(equipped, p.equippedType);
                logger::debug("[FlowTest] actor={:08X} test=equippedType left={} form={:08X} type={} result={}",
                    subject->GetFormID(), p.leftHand, equipped ? equipped->GetFormID() : 0u,
                    static_cast<int>(p.equippedType), answer);
                break;
            }
            case Test::kAttackState: {
                auto* state = subject->AsActorState();
                if (!state) return Value::kUnavailable;
                answer = state->GetAttackState() == NativeAttackState(p.attackState);
                logger::debug("[FlowTest] actor={:08X} test=attackState actual={} expected={} result={}",
                    subject->GetFormID(), static_cast<int>(state->GetAttackState()),
                    static_cast<int>(NativeAttackState(p.attackState)), answer);
                break;
            }
            case Test::kSneaking: answer = subject->IsSneaking(); break;
            case Test::kFemale: {
                auto* base = subject->GetActorBase();
                if (!base) return Value::kUnavailable;
                const auto sex = base->GetSex();
                if (sex != RE::SEX::kFemale && sex != RE::SEX::kMale) return Value::kUnavailable;
                answer = sex == RE::SEX::kFemale;
                break;
            }
            case Test::kMagicEffect:
            case Test::kGlobal: {
                auto* data = RE::TESDataHandler::GetSingleton();
                if (!data) return Value::kUnavailable;
                auto* form = data->LookupForm(p.form, p.plugin);
                if (!form) {
                    // No loaded plugin has it: nobody is under such an effect and no global holds the value, so the
                    // check is false, as a keyword's is since 1.1.0. Unavailable until 1.2.1: one check on an add-on
                    // that is not installed stopped a start that blocks its event (12-23 report: no For Honor in
                    // Skyrim stagger without Highlander.esp).
                    logger::debug(
                        "[FormCondition] actor={:08X} flow={} plugin={} form={:X} result=false reason=missing-form",
                        subject->GetFormID(), spec.id, p.plugin, p.form);
                    return Value::kFalse;
                }
                if (p.test == Test::kMagicEffect) {
                    auto* effect = form->As<RE::EffectSetting>();
                    auto* magic = subject->AsMagicTarget();
                    if (!effect || !magic) {
                        logger::debug(
                            "[FormCondition] actor={:08X} flow={} plugin={} form={:X} result=unavailable reason=effect-type",
                            subject->GetFormID(), spec.id, p.plugin, p.form);
                        return Value::kUnavailable;
                    }
                    answer = magic->HasMagicEffect(effect);
                } else {
                    auto* global = form->As<RE::TESGlobal>();
                    if (!global || !std::isfinite(global->value)) {
                        logger::debug(
                            "[FormCondition] actor={:08X} flow={} plugin={} form={:X} result=unavailable reason=global-type-or-value",
                            subject->GetFormID(), spec.id, p.plugin, p.form);
                        return Value::kUnavailable;
                    }
                    answer = global->value == p.equals;
                }
                logger::debug("[FormCondition] actor={:08X} flow={} plugin={} form={:X} kind={} result={}",
                    subject->GetFormID(), spec.id, p.plugin, p.form,
                    p.test == Test::kMagicEffect ? "magicEffect" : "global", answer);
                break;
            }
            case Test::kSpace:
            case Test::kGround: {
                // From where the actor stands now (0.12.299); the start's target, if any, is no obstacle.
                const auto value =
                    p.test == Test::kGround
                        ? SpaceProbe::EvaluateGround(actor->GetHandle(), partner, p.distance, p.direction, p.ground)
                        : SpaceProbe::Evaluate(actor->GetHandle(), partner, p.distance, p.direction);
                logger::debug("[SpaceCondition] actor={:08X} flow={} target={:08X} distance={} verdict={}",
                    actor->GetFormID(), spec.id, partner.native_handle(), p.distance,
                    value == Value::kTrue    ? "clear"
                    : value == Value::kFalse ? "blocked"
                                             : "unavailable");
                return value;
            }
            case Test::kAlive: answer = !subject->IsDead(); break;
            case Test::kCombat: answer = subject->IsInCombat(); break;
            case Test::kWeaponDrawn: {
                auto* state = subject->AsActorState();
                if (!state) return Value::kUnavailable;
                answer = state->IsWeaponDrawn();
                break;
            }
            case Test::kAir: {
                auto* controller = subject->GetCharController();
                if (!controller) return Value::kUnavailable;
                answer = controller->context.currentState == RE::hkpCharacterStateType::kInAir;
                break;
            }
            }
            return answer ? Value::kTrue : Value::kFalse;
        },
        [&](int destination) {
            // An optional action left out (runtime/ClipPresence.h): its row is passed over.
            const int index = IndexOf(spec.flowActions[destination]);
            return index >= 0 && ClipPresence::Absent(index);
        });
    if (result.action < 0 || result.error != ConditionFlow::Error::kNone || (requireAvailable && result.unavailable))
        return -1;
    const auto& name = spec.flowActions[result.action];
    const int i = IndexOf(name);
    if (i < 0 || (i != action && !Spec(i).flow.nodes.empty())) return -1;
    logger::debug(
        "[Flow] actor={:08X} from={} to={} unavailable={}", actor->GetFormID(), spec.id, name, result.unavailable);
    return i;
}

int SelectStart(RE::Actor* actor, int source, RE::ActorHandle partner, ConditionValues::Request* request) {
    auto* origin = RunnerFor(actor, source, true);
    if (!origin || !origin->CanRequest()) return -1;
    const auto target = CaptureTarget(actor, source, partner);
    const int selected = ResolveFlow(actor, source, target, !origin->Spec().suppress.events.empty(), request);
    auto* destination = RunnerFor(actor, selected, true);
    if (!destination) return -1;
    if (destination->Spec().paired.enabled) {
        if (destination->CanRequest() && destination->CanRequestPairLink(target)) return selected;
        // A pair with no partner did not start without a word in a log without debug (11-23: grapples that touched
        // their target failed for the target 60 degrees aside of a 100-degree cone). The debug log names whom the
        // search left out.
        if (!target.get())
            logger::info(
                "[PairStart] actor={:08X} '{}' -> '{}' not started: no partner within {:.0f} units and {:.0f} degrees "
                "either side ahead (<FindPartner range angle>)",
                actor->GetFormID(), Spec(source).id, destination->Spec().id, destination->Spec().paired.range,
                destination->Spec().paired.angle * 0.5f);
        return -1;
    }
    return destination->CanStart() ? selected : -1;
}

int SelectStartButForStagger(RE::Actor* actor, int source) {
    // The graph's own state, not the engine's flag: only the graph can play the vanilla attack.
    static const RE::BSFixedString isStaggering("IsStaggering");
    bool staggering = false;
    if (!actor || !actor->GetGraphVariableBool(isStaggering, staggering) || !staggering) return -1;
    const ExtendedConditions::StaggerOverlooked overlooked;
    return SelectStart(actor, source);
}

int SelectTaken(RE::Actor* actor, int source, bool claimed) {
    auto* origin = RunnerFor(actor, source, true);
    if (!origin) return -1;
    // A start without conditions is the action it plays.
    if (origin->IsActive() && Spec(source).flow.nodes.empty()) return source;
    if (!origin->CanRequest()) return -1;
    const auto target = CaptureTarget(actor, source, {});
    int picked = -1;
    using Roll = ConditionValues::Request::Roll;
    for (const auto roll : {Roll::kFail, Roll::kPass}) {
        ConditionValues::Request request;
        request.roll = roll;
        picked = ResolveFlow(actor, source, target, true, &request);
        const auto* runner = RunnerFor(actor, picked, true);
        if (!runner || runner->Spec().paired.enabled) return -1;
        if (!runner->IsActive() && !(claimed && runner->CanStart())) return -1;
        if (!HasChance(source)) break;
    }
    return picked;
}

int SelectPairedStart(RE::Actor* actor, int source, RE::ActorHandle partner, ConditionValues::Request* request) {
    if (source < 0 || source >= Count()) return -1;
    if (!Spec(source).flow.nodes.empty()) {
        auto* origin = RunnerFor(actor, source, true);
        if (!origin || !origin->CanRequest()) return -1;
    }
    return ResolveFlow(actor, source, partner, false, request);
}

namespace {
std::vector<ActionSpec> g_specs;
// Built with g_specs and read-only afterwards (hooks on any thread).
ClipIndex g_clipIndex;
DeclarationCatalog g_catalog;
LocomotionSpec g_locomotion;
std::vector<GraphVariables::Registered> g_variables;
std::unordered_map<std::string, int> g_idIndex;  // exact id -> action
std::unordered_map<std::uint32_t, std::vector<int>> g_keyActions, g_padActions;
// Actions started by a game control (0.12.292), and whether any start or transition names one.
std::array<std::vector<int>, kGameControlCount> g_controlActions;
bool g_usesControls = false;
std::vector<std::vector<std::pair<int, int>>> g_incomingLinks;  // action -> (source, link) naming it
const std::vector<int> kNoActions;

// Declarations load off the main thread (0.12.208): SKSEPluginLoad starts the load and the first
// reader of any of the tables above waits for it, so a partly loaded set is never seen. Reading
// thousands of declarations no longer holds up game start; the first graph load, which is the
// first reader, comes after the game's own data load.
struct Declared {
    std::vector<ActionSpec> specs;
    std::vector<EventRuleSpec> events;                  // every file's EventRegistry, merged by EventRegistry::Build
    LocomotionSpec locomotion;                          // the locomotion file's <Locomotion> (runtime/LadderSpec.h)
    std::vector<GraphVariables::Registered> variables;  // every file's <VariableRegistry>
    ClipIndex clips;
    DeclarationCatalog catalog;
    std::unordered_map<std::string, int> ids;
    std::unordered_map<std::uint32_t, std::vector<int>> keyActions, padActions;
    std::array<std::vector<int>, kGameControlCount> controlActions;
    bool usesControls = false;
    bool usesHistory = false;  // a previousAction check is loaded (runtime/ActionHistory.h)
    bool usesHits = false;     // a hitReceived check is loaded (runtime/HitHistory.h)
    std::vector<std::vector<std::pair<int, int>>> incomingLinks;
    double loadMs = 0, catalogMs = 0;
};
Declared BuildDeclarations() {
    using Clock = std::chrono::steady_clock;
    Declared d;
    const auto loadStart = Clock::now();
    d.specs = Declarations::LoadAll(&d.events, &d.locomotion, &d.variables);
    ExpandFlowLinkRoutes(d.specs);
    d.clips.Build(d.specs);
    // Lookups that used to walk every action: by id, by start key, button or game control, and the links
    // that name each action.
    for (int i = 0; i < static_cast<int>(d.specs.size()); ++i) {
        const auto& spec = d.specs[i];
        d.ids.try_emplace(spec.id, i);
        // Key 0 is "no key": a keyless action registered under it would start on any keyboard event whose id
        // is 0 (Skyrim Souls' favorites menu sends those for movement keys), every such action at once.
        if (spec.trigger.key) d.keyActions[spec.trigger.key].push_back(i);
        if (spec.trigger.gamepad) d.padActions[spec.trigger.gamepad].push_back(i);
        if (spec.trigger.control != GameControl::kNone) {
            d.controlActions[static_cast<int>(spec.trigger.control)].push_back(i);
            d.usesControls = true;
        }
        for (const auto& link : spec.links) d.usesControls |= link.control != GameControl::kNone;
    }
    // A previousAction check names actions by id, in any declaration file: their indices, now that all are in.
    // A recentEvent check names events (a foot check its two): every name any check asks about, then each check's ids.
    const auto namesEvents = [](const ConditionFlowXml::Predicate& p) {
        return p.test == ConditionFlowXml::Test::kRecentEvent || p.test == ConditionFlowXml::Test::kFoot;
    };
    std::vector<std::string> askedEvents;
    for (const auto& spec : d.specs)
        for (const auto& p : spec.flow.predicates)
            if (namesEvents(p)) askedEvents.insert(askedEvents.end(), p.eventNames.begin(), p.eventNames.end());
    // Precision's recoil and its release, always (runtime/PrecisionRecoil.h): after the checks' names, so their ids
    // above keep their order.
    const auto& recoilEvents = PrecisionRecoil::EventNames();
    askedEvents.insert(askedEvents.end(), recoilEvents.begin(), recoilEvents.end());
    const auto eventIds = EventHistory::SetNames(askedEvents);
    PrecisionRecoil::SetIds(eventIds[eventIds.size() - 2], eventIds.back());
    std::size_t nextEventId = 0;
    for (auto& spec : d.specs)
        for (auto& p : spec.flow.predicates) {
            if (namesEvents(p)) {
                p.events.assign(eventIds.begin() + static_cast<std::ptrdiff_t>(nextEventId),
                    eventIds.begin() + static_cast<std::ptrdiff_t>(nextEventId + p.eventNames.size()));
                nextEventId += p.eventNames.size();
            }
            d.usesHits |= p.test == ConditionFlowXml::Test::kHitReceived;
            if (p.test != ConditionFlowXml::Test::kPreviousAction) continue;
            d.usesHistory = true;
            p.actions.clear();
            for (const auto& name : p.actionNames)
                if (const auto found = d.ids.find(name); found != d.ids.end())
                    p.actions.push_back(found->second);
                else
                    logger::warn("[Flow] '{}': previousAction names no action '{}'", spec.id, name);
        }
    d.incomingLinks.assign(d.specs.size(), {});
    for (int from = 0; from < static_cast<int>(d.specs.size()); ++from)
        for (int j = 0; j < static_cast<int>(d.specs[from].links.size()); ++j)
            if (const auto to = d.ids.find(d.specs[from].links[j].action); to != d.ids.end())
                d.incomingLinks[to->second].push_back({from, j});
    logger::info("[Actions] default Exit points: {} actions end their blend with their clip",
        ResolveDefaultExits(d.specs, d.ids));
    // A pair is the engine's to hold, a part action plays over the graph that takes these events itself, and a creature's
    // action is in its own root machine. A stagger holds the actor as the vanilla one does (2026-12-13 user decision).
    for (auto& spec : d.specs)
        spec.yields = !spec.paired.enabled && !spec.Part() && !spec.CreatureAction() && !spec.clips.empty() &&
                      !Signals::IsStagger(spec.signal);
    for (int a = 0; a < static_cast<int>(d.specs.size()); ++a) {
        auto& spec = d.specs[a];
        if (!spec.yields) continue;
        // Between attacks: one leads here, and one of its own transitions leads to one.
        const auto& in = d.incomingLinks[a];
        const bool between = std::any_of(in.begin(), in.end(), [&](const auto& link) {
            return d.specs[link.first].attack.enabled;
        }) && std::any_of(spec.links.begin(), spec.links.end(), [&](const ActionLinkSpec& link) {
            const auto to = d.ids.find(link.action);
            return to != d.ids.end() && d.specs[to->second].attack.enabled;
        });
        spec.blockCancels = spec.attack.enabled || between;
    }
    logger::info("[ActionYield] actions a dodge of another mod or a stagger ends: {} of {}",
        std::count_if(d.specs.begin(), d.specs.end(), [](const ActionSpec& s) { return s.yields; }), d.specs.size());
    d.loadMs = std::chrono::duration<double, std::milli>(Clock::now() - loadStart).count();
    const auto catalogStart = Clock::now();
    std::vector<std::string> registered;
    registered.reserve(d.events.size() + 1);
    // The annotation command event (runtime/AnnotationCommands.h) is in every graph, declared or not.
    registered.emplace_back(AnnotationCommands::kEvent);
    // Payload Interpreter's event, so its annotations reach the runtime without a behavior patch
    // (runtime/PayloadCommands.h).
    registered.emplace_back(PayloadCommands::kEvent);
    for (const auto& rule : d.events) registered.push_back(rule.name);
    d.catalog.Build(d.specs, registered);
    d.catalogMs = std::chrono::duration<double, std::milli>(Clock::now() - catalogStart).count();
    return d;
}
std::future<Declared> g_loading;
std::atomic_bool g_loaded{false};
std::once_flag g_publishOnce;
// Keyword checks named by editor ID find their keywords once both the declarations and the game data are in,
// whichever comes last; nothing evaluates a check before then. Editor IDs match without case, as the game's do; of
// two plugins giving the same name, the later one's keyword is used.
std::mutex g_keywordMutex;
bool g_dataLoaded = false, g_specsPublished = false;
void ResolveKeywordNames() {
    const auto lower = [](std::string_view s) {
        std::string out(s);
        for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    std::unordered_map<std::string, RE::FormID> named;
    for (const auto& spec : g_specs)
        for (const auto& p : spec.flow.predicates)
            if (!p.keyword.empty()) named.try_emplace(lower(p.keyword), 0);
    if (named.empty()) return;
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    for (auto* keyword : data->GetFormArray<RE::BGSKeyword>()) {
        if (!keyword || keyword->formEditorID.empty()) continue;
        const auto found = named.find(lower(keyword->formEditorID.c_str()));
        if (found == named.end()) continue;
        if (found->second)
            logger::warn("[Flow] keyword '{}' is in two plugins ({:08X}, {:08X}); the later one is used",
                keyword->formEditorID.c_str(), found->second, keyword->GetFormID());
        found->second = keyword->GetFormID();
    }
    for (auto& spec : g_specs)
        for (auto& p : spec.flow.predicates) {
            if (p.keyword.empty()) continue;
            p.keywordForm = named[lower(p.keyword)];
            p.keywordMissing = !p.keywordForm;
            // A keyword of a mod the player does not use (a claw weapon's, say) is an ordinary false check: until
            // 1.1.0 it was unavailable, and a start that blocks a vanilla event refuses a flow that read any
            // unavailable check, so one optional row stopped the whole start (11-27 report: Dynamic Block Hit's
            // WeapTypeClaw row left every block hit vanilla on a load order without that keyword).
            if (p.keywordForm)
                logger::info("[Flow] '{}': keyword '{}' = {:08X}", spec.id, p.keyword, p.keywordForm);
            else
                logger::info(
                    "[Flow] '{}': no loaded plugin has the keyword '{}'; nothing carries it, so the check is false",
                    spec.id, p.keyword);
        }
}
void Publish() {
    const auto waitStart = std::chrono::steady_clock::now();
    auto d = g_loading.get();
    const double waited =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - waitStart).count();
    g_specs = std::move(d.specs);
    {
        std::lock_guard lock(g_keywordMutex);
        g_specsPublished = true;
        if (g_dataLoaded) ResolveKeywordNames();
    }
    g_clipIndex = std::move(d.clips);
    g_locomotion = std::move(d.locomotion);
    g_variables = std::move(d.variables);
    g_catalog = std::move(d.catalog);
    g_idIndex = std::move(d.ids);
    g_keyActions = std::move(d.keyActions);
    g_padActions = std::move(d.padActions);
    g_controlActions = std::move(d.controlActions);
    g_usesControls = d.usesControls;
    ActionHistory::SetNeeded(d.usesHistory);
    HitHistory::SetNeeded(d.usesHits);
    g_incomingLinks = std::move(d.incomingLinks);
    EventSuppression::Load(g_specs);
    EventRegistry::Build(d.events, g_specs);
    logger::info("[InjectProfile] declaration catalog actions={} files={} events={} distinct={} buildMs={:.3f}",
        g_specs.size(), g_catalog.files.size(), g_catalog.events.size(), g_catalog.uniqueEvents.size(), d.catalogMs);
    logger::info("[Actions] {} actions loaded (background loadMs={:.1f}, first reader waited {:.1f} ms on thread {})",
        g_specs.size(), d.loadMs, waited, MainThread::CurrentId());
    g_loaded.store(true, std::memory_order_release);
}
// Every reader of the declaration tables comes through here first.
void EnsureLoaded() {
    if (!g_loaded.load(std::memory_order_acquire)) std::call_once(g_publishOnce, Publish);
}
using Runners = RunnerSet<ActionRunner>;
auto MakeRunner(RE::ActorHandle owner, bool player) {
    return [owner, player](int action) { return std::make_unique<ActionRunner>(action, owner, player); };
}
// The player's runners: a runner exists once its action is used and is never removed during play,
// so readers on any thread may use the set after the bound flag is published.
std::shared_ptr<Runners> g_player;
RE::ActorHandle g_playerHandle;
std::atomic_bool g_playerBound{false};
std::mutex g_bindMutex;
using TriggerRequest = CapturedTrigger;
std::mutex triggerMutex;
std::vector<TriggerRequest> triggerQueue;
// Starts waiting for an action of their actor to finish leaving (1.1.0). Main thread.
std::vector<TriggerRequest> leavingWait;
void DrainTriggers(float delta) {
    std::vector<TriggerRequest> queued;
    {
        std::lock_guard lock(triggerMutex);
        queued.swap(triggerQueue);
    }
    for (auto& w : leavingWait) {
        w.age += delta;
        const auto again = std::find_if(queued.begin(), queued.end(),
            [&](const TriggerRequest& r) { return r.actor == w.actor && r.action == w.action; });
        if (again == queued.end())
            queued.insert(queued.begin(), w);
        else if (again->receipt)
            Receipts::Note(w.receipt, Receipts::Reason::kReplaced);
        else
            again->receipt = w.receipt;
    }
    leavingWait.clear();
    std::vector<RE::ActorHandle> started;  // actors an action started for in this drain
    for (auto& request : queued)
        // Moved out: its receipt ends with it, so what became of it is told in the order it happened.
        if (auto item = std::move(request); auto actor = item.actor.get()) {
            if (!actor->Is3DLoaded() || actor->IsDead()) continue;
            const auto missed = [&](const ActionRunner* origin) {
                Receipts::Note(item.receipt, std::find(started.begin(), started.end(), item.actor) != started.end()
                                                 ? Receipts::Reason::kReplaced
                                             : origin && origin->CoolingDown() ? Receipts::Reason::kCooldown
                                                                               : Receipts::Reason::kConditions);
            };
            // The action the start plays is still leaving (its exit sent, its clip blending out; 1.1.0): the start
            // plays once it is gone (an NPC asks for its next attack as the clip ends), for up to a second. Another
            // action leaving does not hold it: the graph goes from that one's exit as before.
            const auto wait = [&](int action) {
                auto* runner = RunnerFor(actor.get(), action, false);
                if (!runner || !runner->Leaving()) return false;
                if (item.age < 1.0f) {
                    Receipts::Buffered(item.receipt);
                    leavingWait.push_back(item);
                } else {
                    Receipts::Note(item.receipt, Receipts::Reason::kConditions);
                    logger::debug(
                        "[EventTrigger] action='{}' actor={:08X} dropped: it was still leaving after a second",
                        g_specs[action].id, actor->GetFormID());
                }
                return true;
            };
            if (wait(item.action)) continue;
            const int origin = item.action;
            item.target = CaptureTarget(actor.get(), item.action, item.target);
            ConditionValues::Request request;
            request.CaptureSprinting(item.sprinting);
            item.action = g_specs[origin].paired.enabled ? SelectPairedStart(actor.get(), origin, item.target, &request)
                                                         : SelectStart(actor.get(), origin, item.target, &request);
            if (item.action < 0) {
                // The action its conditions pick is the one still leaving (1.2.3): it waits as a start that names its
                // action does. It was dropped, and a target hit as it got up took no stagger (12-25).
                item.action = origin;
                const bool waits =
                    !g_specs[origin].paired.enabled && wait(ResolveFlow(actor.get(), origin, item.target,
                                                           !g_specs[origin].suppress.events.empty(), &request));
                if (!waits) missed(RunnerFor(actor.get(), origin, false));
                continue;
            }
            const auto& spec = g_specs[item.action];
            if (auto* runner = RunnerFor(actor.get(), item.action, true)) {
                if (spec.paired.enabled && !runner->ValidPairedTarget(item.target)) {
                    missed(runner);
                    continue;
                }
                if (!spec.paired.enabled) runner->SprintedAtRequest(item.sprinting);  // read by Request below
                const bool accepted =
                    spec.paired.enabled ? runner->RequestPaired(item.target) : runner->Request(origin);
                logger::debug("[EventTrigger] action='{}' event='{}' actor={:08X} paired={} accepted={}", spec.id,
                    spec.trigger.onEvent, actor->GetFormID(), spec.paired.enabled, accepted);
                if (accepted) {
                    started.push_back(item.actor);
                    Receipts::Started(item.receipt, item.action);
                } else
                    Receipts::Note(item.receipt, Receipts::Reason::kRefused);
            }
        }
}

// NPC runners: an entry per actor (FormID), made on a trigger or an external entry, holding a runner
// for each action it uses; Update drops the entry once it is idle. The lock guards only the map and
// is never held across a runner call (runners call the engine, which can re-enter through clip
// hooks). Entries are shared so a reader on another thread keeps its runner alive while the main
// thread removes an idle entry.
struct NpcEntry {
    NpcEntry(RE::ActorHandle owner, int count) : handle(owner), runners(count) {}
    RE::ActorHandle handle;
    Runners runners;
    float idle = 0.0f;
};
std::unordered_map<RE::FormID, std::shared_ptr<NpcEntry>> g_npc;
std::shared_mutex g_npcLock;
std::shared_ptr<NpcEntry> FindNpc(RE::FormID id) {
    std::shared_lock lock(g_npcLock);
    const auto it = g_npc.find(id);
    return it != g_npc.end() ? it->second : nullptr;
}
std::vector<std::pair<RE::FormID, std::shared_ptr<NpcEntry>>> NpcSnapshot() {
    std::shared_lock lock(g_npcLock);
    return {g_npc.begin(), g_npc.end()};
}

// Clip and animation-event callbacks from worker threads, applied by the main thread.
struct RunnerCallback {
    enum class Kind : std::uint8_t { kActivated, kDeactivated, kAnimEvent, kResend };
    Kind kind;
    RE::ActorHandle actor;
    int action = -1, variant = -1;
    float duration = 0.0f;
    RE::BSFixedString event;
    bool moves = false;  // kActivated: the clip's HKX carries AMR motion
};
BoundedMailbox<RunnerCallback> g_callbacks{4096};

struct EventTrigger {
    int action;
    RE::BSFixedString tag;
};
// onEvent triggers, built on first use (the tags are interned then). Every animation event of every
// actor looks itself up here: BSFixedString equality is identity of the interned string, so the
// interned text pointer is an exact key for a non-empty tag.
struct EventTriggerTable {
    std::vector<EventTrigger> triggers;
    std::unordered_map<const char*, std::vector<std::size_t>> byTag;  // in table (action) order
};
const EventTriggerTable& EventTriggers() {
    static const EventTriggerTable table = [] {
        EventTriggerTable t;
        for (int a = 0; a < static_cast<int>(g_specs.size()); ++a) {
            const auto& tr = g_specs[a].trigger;
            if (tr.onEvent.empty()) continue;
            t.triggers.push_back({a, RE::BSFixedString{tr.onEvent.c_str()}});
            t.byTag[t.triggers.back().tag.c_str()].push_back(t.triggers.size() - 1);
        }
        return t;
    }();
    return table;
}

// Every event a start or a transition names, interned like the triggers' (ListensTo).
struct ListenedEvents {
    std::vector<RE::BSFixedString> names;
    std::unordered_set<const char*> texts;
};
const ListenedEvents& Listened() {
    static const ListenedEvents events = [] {
        ListenedEvents e;
        const auto add = [&](const std::string& name) {
            if (name.empty()) return;
            RE::BSFixedString text{name.c_str()};
            if (e.texts.insert(text.c_str()).second) e.names.push_back(std::move(text));
        };
        for (const auto& spec : g_specs) {
            add(spec.trigger.onEvent);
            for (const auto& link : spec.links) add(link.event);
        }
        return e;
    }();
    return events;
}

void BindPlayer() {
    if (g_playerBound.load(std::memory_order_acquire)) return;
    auto* p = RE::PlayerCharacter::GetSingleton();
    if (!p) return;
    std::lock_guard lock(g_bindMutex);
    if (g_playerBound.load(std::memory_order_relaxed)) return;
    g_playerHandle = p->GetHandle();
    g_player = std::make_shared<Runners>(Count());
    g_playerBound.store(true, std::memory_order_release);
}
ActionRunner* PlayerRunner(int action, bool create) {
    BindPlayer();
    if (!g_playerBound.load(std::memory_order_acquire)) return nullptr;
    return create ? g_player->Get(action, MakeRunner(g_playerHandle, true)) : g_player->Find(action);
}

// Main thread only. Same order as the former direct calls from the clip hooks.
void ApplyClipActivated(RE::Actor* actor, int action, int variant, float duration, bool moves) {
    auto* runner = Actions::RunnerFor(actor, action, true);  // NPC 는 여기서 실행기가 생긴다 (외부 진입 이벤트 경로)
    if (!runner) return;
    if (runner->GetState() == ActionRunner::State::kIdle)
        runner->Adopt(variant);  // 우리가 요청하지 않은 진입 → 떠맡는다
    runner->OnClipActivated(variant, duration, moves);
}
void ApplyClipDeactivated(RE::Actor* actor, int action, int variant) {
    if (auto* runner = Actions::RunnerFor(actor, action, false)) runner->OnClipDeactivated(variant);
}
void ApplyAnimEvent(RE::Actor* actor, const RE::BSFixedString& tag) {
    if (actor->IsPlayerRef()) {
        BindPlayer();
        if (g_playerBound.load(std::memory_order_acquire))
            g_player->ForEach([&](int, ActionRunner& r) { r.OnAnimEvent(tag); });
        return;
    }
    if (const auto entry = FindNpc(actor->GetFormID()))
        entry->runners.ForEach([&](int, ActionRunner& r) { r.OnAnimEvent(tag); });
}
// A full queue counts the drop; DrainCallbacks reports it.
void PostCallback(RunnerCallback callback) { g_callbacks.Post(std::move(callback)); }
void DrainCallbacks() {
    if (const auto dropped = g_callbacks.TakeDropped())
        logger::warn("[ThreadAffinity] {} runner callbacks dropped: queue full", dropped);
    for (auto& item : g_callbacks.TakeAll()) {
        auto actor = item.actor.get();
        if (!actor || !actor->Is3DLoaded()) continue;
        switch (item.kind) {
        case RunnerCallback::Kind::kActivated:
            ApplyClipActivated(actor.get(), item.action, item.variant, item.duration, item.moves);
            break;
        case RunnerCallback::Kind::kDeactivated: ApplyClipDeactivated(actor.get(), item.action, item.variant); break;
        case RunnerCallback::Kind::kAnimEvent: ApplyAnimEvent(actor.get(), item.event); break;
        case RunnerCallback::Kind::kResend: actor->NotifyAnimationGraph(item.event); break;
        }
    }
}
// First callback of each kind that arrives off the main thread is logged once per session,
// so the actual threading of clip and event hooks shows up in ordinary logs.
void NoteOffMain(RunnerCallback::Kind kind) {
    static std::array<std::atomic_bool, 4> seen{};
    if (!seen[static_cast<std::size_t>(kind)].exchange(true))
        logger::info("[ThreadAffinity] {} callback arrived off the main thread; applied on the next update",
            kind == RunnerCallback::Kind::kActivated     ? "clip-activate"
            : kind == RunnerCallback::Kind::kDeactivated ? "clip-deactivate"
            : kind == RunnerCallback::Kind::kResend      ? "attack-yield"
                                                         : "anim-event");
}

// NPC runners are updated without the map lock: a runner may notify its graph, and the
// resulting synchronous clip hook looks the runner up again.
void UpdateNpcRunners(float delta) {
    std::vector<RE::FormID> stale;
    for (auto& [id, entry] : NpcSnapshot()) {
        auto actorPtr = entry->handle.get();
        RE::Actor* actor = actorPtr ? actorPtr.get() : nullptr;
        bool busy = false;
        if (actor && actor->Is3DLoaded()) {
            entry->runners.ForEach([&](int, ActionRunner& r) {
                r.Update(delta);
                busy = busy || r.Busy();
            });
        } else {
            entry->runners.ForEach([](int, ActionRunner& r) { r.ResetOnLoad(); });
        }
        entry->idle = busy ? 0.0f : entry->idle + delta;
        if (entry->idle > 2.0f) stale.push_back(id);
    }
    if (stale.empty()) return;
    std::unique_lock lock(g_npcLock);
    for (const auto id : stale) {
        const auto it = g_npc.find(id);
        if (it == g_npc.end() || it->second->idle <= 2.0f) continue;
        logger::debug("[Actions] NPC {:08X} runner removed", id);
        g_npc.erase(it);
    }
}

// 애니 이벤트 전역 수신: Character/PlayerCharacter 의 BSTEventSink<BSAnimationGraphEvent>(vtable[2]) vfunc 1.
//   per-actor AddAnimationGraphEventSink 는 셀 전환 때 매니저가 재생성돼 싱크가 사라진다 → 전역 훅 (메모리 reference_anim_event_system)
template<class T>
struct AnimEventHook {
    static RE::BSEventNotifyControl thunk(RE::BSTEventSink<RE::BSAnimationGraphEvent>* a_sink,
        RE::BSAnimationGraphEvent* a_ev, RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_src) {
        if (a_ev && a_ev->holder) {
            auto* actor = const_cast<RE::Actor*>(a_ev->holder->As<RE::Actor>());
            if (actor) {
                PairedSession::Ticket ticket;
                if (PairedSession::TryGetTicket(actor->GetHandle(), ticket))
                    PairedSession::ObserveEvent(ticket, actor->GetHandle(), a_ev->tag);
                OnAnimEventFrom(actor, a_ev->tag);
                static const RE::BSFixedString command(AnnotationCommands::kEvent.data());
                if (a_ev->tag == command) AnnotationCommands::Observe(actor, a_ev->payload);
                // Payload Interpreter's native commands, when it is not installed (runtime/PayloadCommands.h).
                static const RE::BSFixedString payloadEvent(PayloadCommands::kEvent.data());
                if (a_ev->tag == payloadEvent) PayloadCommands::Observe(actor, a_ev->payload);
                // The locomotion's footsteps under a lower action's legs (runtime/LowerMotion.h).
                if (a_ev->tag.c_str() && LowerMotion::DropsFootEvent(actor->GetFormID(), a_ev->tag.c_str()))
                    return RE::BSEventNotifyControl::kContinue;
                InputVariables::ObserveFoot(actor, a_ev->tag);  // <Variable source="foot">
            }
        }
        return func(a_sink, a_ev, a_src);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

struct
    PlayerUpdateHook {  // PlayerCharacter::Update (vtable 0xAD) — 플레이어·NPC 실행기 전부 여기서 갱신 (델타는 같은 프레임)
    static void thunk(RE::PlayerCharacter* a_player, float a_delta) {
        if (const auto previous = MainThread::Confirm())
            logger::info(
                "[ThreadAffinity] runner updates run on thread {} (captured {})", MainThread::CurrentId(), previous);
        Carry::BeforeUpdate();
        auto* inputUI = RE::UI::GetSingleton();
        ExitBlendHooks::SetMoveInput(a_player && a_player->Is3DLoaded() && !a_player->IsDead() &&
                                     !a_player->IsInRagdollState() && inputUI && !inputUI->GameIsPaused() &&
                                     !inputUI->IsMenuOpen(RE::Console::MENU_NAME) && InputSink::Get()->AnyMoveInput());
        if (a_player && a_player->Is3DLoaded() && inputUI && !inputUI->GameIsPaused()) {
            ExitBlendHooks::Tick(a_delta);
            ExitBlendHooks::Drain();
            PairFeatures::MaintainMovementRecovery();
            Carry::Sample();
        }
        func(a_player, a_delta);
        auto* ui = RE::UI::GetSingleton();
        if (!a_player || !a_player->Is3DLoaded() || !ui || ui->GameIsPaused()) return;
        Carry::Sample();
        PairRootRuntime::Sample(a_delta, false);
        Receipts::Tick(a_delta);
        // Apply worker-thread clip results first so a finished runner can accept new triggers.
        DrainCallbacks();
        AttackDataLayer::DrainKept();  // before a queued start sets its own
        DrainTriggers(a_delta);
        NpcDecision::Update(a_delta);  // combat starts (1.1.0): queued for the next drain
        ExitBlendHooks::Drain();
        // Drain final annotations and cumulative samples before session cleanup discards them.
        PairFeatures::Update(a_delta);
        EventRegistry::Update(a_delta);
        AnnotationCommands::Update();
        PayloadCommands::Update();
        GripHold::Update(a_delta);
        PairedSession::Update(a_delta);
        PairRootScale::Update();
        if (g_playerBound.load(std::memory_order_acquire))
            g_player->ForEach([&](int, ActionRunner& r) { r.Update(a_delta); });
        UpdateNpcRunners(a_delta);
        PartRunner::Update(a_delta);      // part actions (body=): the layer weights, clocks and interruptions
        Signals::Update();                // OAR signals of the actions now playing (after every runner moved on)
        InputVariables::Update();         // registered variables the runtime keeps (<Variable source>)
        static float ensureTimer = 0.0f;  // NPC 프로젝트 DB 에 이벤트 이름 등록 (외부 진입 이벤트가 오기 전에)
        Qte::Update(a_delta);
        QteMenu::Sync();  // the QTE menu is open only while a QTE is on screen
        GetUpHandoff::Update(a_delta);
        InputSink::Get()->Tick(a_delta);                    // press kinds: a wait ends, a late game press goes out
        HeldKeys::Get().SetMoveDirection(MoveDirection());  // on="move" transitions
        ActionLinks::Update(a_delta);
        PluginAPI::Deliver();  // every start and transition of this frame is decided
        Carry::Update(a_delta);
        PairRootRuntime::Sample(a_delta, true);
        NativePairEnd::Update(a_delta);
        NativePairAlignment::Update(a_delta);
        ViewGuard::Update(a_delta);
        ensureTimer -= a_delta;
        if (ensureTimer <= 0.0f) {
            ensureTimer = 2.0f;
            EventMaps::EnsureAllLoaded(AllEventNames());
        }
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}

void Load() {
    g_player.reset();
    g_playerBound = false;
    g_callbacks.Clear();
    g_loading = std::async(std::launch::async, [] {
        // An exception here would be rethrown in whichever thread reads the declarations first (a graph
        // loader, a message handler) and end the game. Nothing is declared then, and the reason is logged.
        Declared d;
        try {
            d = BuildDeclarations();
            // Logged here, not only by the first reader: a launch that dies during startup shows whether this
            // thread was done.
            logger::info("[Actions] declarations ready in the background: {} actions, loadMs={:.1f}", d.specs.size(),
                d.loadMs + d.catalogMs);
        } catch (const std::exception& e) {
            logger::error("[Actions] declarations could not be loaded: {}; no action is declared", e.what());
            d = {};
        } catch (...) {
            logger::error("[Actions] declarations could not be loaded (unknown error); no action is declared");
            d = {};
        }
        StartupRecord::Mark("declarations-ready");
        return d;
    });
    logger::info("[Actions] declarations loading in the background");
}
void OnDataLoaded() {
    std::lock_guard lock(g_keywordMutex);
    g_dataLoaded = true;
    if (g_specsPublished) ResolveKeywordNames();
}

ActionRunner* RunnerFor(RE::Actor* a_actor, int a_idx, bool a_create) {
    if (!a_actor || a_idx < 0 || a_idx >= Count()) return nullptr;
    if (a_actor->IsPlayerRef()) return PlayerRunner(a_idx, a_create);
    if (auto entry = FindNpc(a_actor->GetFormID()))
        return a_create ? entry->runners.Get(a_idx, MakeRunner(entry->handle, false)) : entry->runners.Find(a_idx);
    if (!a_create) return nullptr;
    auto entry = std::make_shared<NpcEntry>(a_actor->GetHandle(), Count());
    std::unique_lock lock(g_npcLock);
    const auto [it, inserted] = g_npc.try_emplace(a_actor->GetFormID(), std::move(entry));
    if (inserted)
        logger::debug("[Actions] NPC {:08X} '{}' runner created", a_actor->GetFormID(), a_actor->GetDisplayFullName());
    auto& found = *it->second;
    return found.runners.Get(a_idx, MakeRunner(found.handle, false));
}

std::shared_ptr<ActionRunner> RunnerRef(RE::Actor* a_actor, int a_idx) {
    if (!a_actor || a_idx < 0 || a_idx >= Count()) return nullptr;
    if (a_actor->IsPlayerRef()) {
        if (!g_playerBound.load(std::memory_order_acquire)) return nullptr;
        auto* runner = g_player->Find(a_idx);
        return runner ? std::shared_ptr<ActionRunner>(g_player, runner) : nullptr;
    }
    const auto entry = FindNpc(a_actor->GetFormID());
    auto* runner = entry ? entry->runners.Find(a_idx) : nullptr;
    return runner ? std::shared_ptr<ActionRunner>(entry, runner) : nullptr;
}

int NextRunner(RE::Actor* a_actor, int a_after, ActionRunner** a_runner) {
    *a_runner = nullptr;
    if (!a_actor) return -1;
    if (a_actor->IsPlayerRef()) {
        if (!g_playerBound.load(std::memory_order_acquire)) return -1;
        const int next = g_player->Next(a_after);
        *a_runner = next >= 0 ? g_player->Find(next) : nullptr;
        return next;
    }
    const auto entry = FindNpc(a_actor->GetFormID());
    const int next = entry ? entry->runners.Next(a_after) : -1;
    *a_runner = next >= 0 ? entry->runners.Find(next) : nullptr;
    return next;
}

void ClipActivated(RE::Actor* a_actor, int a_action, int a_variant, float a_duration, bool a_moves) {
    if (!a_actor || a_action < 0 || a_action >= Count()) return;
    if (MainThread::IsCurrent()) {
        ApplyClipActivated(a_actor, a_action, a_variant, a_duration, a_moves);
        return;
    }
    NoteOffMain(RunnerCallback::Kind::kActivated);
    PostCallback(
        {RunnerCallback::Kind::kActivated, a_actor->GetHandle(), a_action, a_variant, a_duration, {}, a_moves});
}

void ClipDeactivated(RE::Actor* a_actor, int a_action, int a_variant) {
    if (!a_actor || a_action < 0 || a_action >= Count()) return;
    if (MainThread::IsCurrent()) {
        ApplyClipDeactivated(a_actor, a_action, a_variant);
        return;
    }
    NoteOffMain(RunnerCallback::Kind::kDeactivated);
    PostCallback({RunnerCallback::Kind::kDeactivated, a_actor->GetHandle(), a_action, a_variant, 0.0f, {}});
}

void OnAnimEventFrom(RE::Actor* a_actor, const RE::BSFixedString& a_tag) {
    if (!a_actor || !a_tag.c_str()) return;
    EventHistory::Record(a_actor, a_tag.c_str());
    PairFeatures::ObserveEvent(a_actor->GetHandle(), a_tag);
    EventRegistry::Observe(a_actor, a_tag);
    ActionLinks::ObserveEvent(a_actor->GetHandle(), a_tag);
    Qte::ObserveEvent(a_actor->GetHandle(), a_tag);
    GetUpHandoff::ObserveEvent(a_actor, a_tag);
    if (MainThread::IsCurrent())
        ApplyAnimEvent(a_actor, a_tag);
    else {
        NoteOffMain(RunnerCallback::Kind::kAnimEvent);
        PostCallback({RunnerCallback::Kind::kAnimEvent, a_actor->GetHandle(), -1, -1, 0.0f, a_tag});
    }
    if (QueueEventTrigger(a_actor, a_tag)) {
        const auto* state = a_actor->AsActorState();
        logger::debug("[TriggerSource] emitted actor={:08X} event='{}' sprinting={} (graph annotation / notify)",
            a_actor->GetFormID(), a_tag.c_str(), state && state->IsSprinting());
    }
}

bool ListensTo(const RE::BSFixedString& event) {
    if (event.empty()) return false;
    EnsureLoaded();
    return Listened().texts.contains(event.c_str());
}

std::vector<CapturedTrigger> CaptureEventTrigger(
    RE::Actor* actor, const RE::BSFixedString& event, const Receipts::Slip& receipt) {
    EnsureLoaded();
    std::vector<CapturedTrigger> captured;
    if (!actor || !event.c_str()) return captured;
    // Almost no event is a trigger; the table is immutable, so look the event up first.
    const auto& table = EventTriggers();
    const auto found = event.empty() ? table.byTag.end() : table.byTag.find(event.c_str());
    if (found == table.byTag.end()) return captured;
    // A running action's transition on this event takes it, as a key's (10-29: a blockHitStart start restarted a
    // block hit at once, so its own transition on blockHitStart, with its window, never ran).
    if (ActionLinks::ClaimsEvent(actor->GetHandle(), event)) {
        logger::debug("[EventTrigger] actor={:08X} event='{}' left to the running action's transition",
            actor->GetFormID(), event.c_str());
        return captured;
    }
    const auto handle = actor->GetHandle();
    const auto* state = actor->AsActorState();
    const bool sprinting = state && state->IsSprinting();
    Receipts::Offer(receipt);
    for (const std::size_t i : found->second) {
        const auto& t = table.triggers[i];
        RE::ActorHandle target;
        if (g_specs[t.action].trigger.combatTarget) {
            target = actor->GetActorRuntimeData().currentCombatTarget;
            if (!target) {
                logger::warn("[EventTrigger] action='{}' has no combat target; request rejected", g_specs[t.action].id);
                Receipts::Note(receipt, Receipts::Reason::kConditions);
                continue;
            }
            logger::debug("[EventTrigger] captured target action='{}' actor={:08X} targetHandle={:08X}",
                g_specs[t.action].id, actor->GetFormID(), target.native_handle());
        }
        captured.push_back({handle, t.action, target, sprinting, 0.0f, receipt});
    }
    return captured;
}

bool CommitEventTrigger(const std::vector<CapturedTrigger>& captured) {
    if (captured.empty()) return false;
    bool matched = false;
    std::lock_guard lock(triggerMutex);
    for (const auto& c : captured) {
        if (const auto same = std::find_if(triggerQueue.begin(), triggerQueue.end(),
                [&](const TriggerRequest& r) { return r.actor == c.actor && r.action == c.action; });
            same != triggerQueue.end()) {
            Receipts::Replace(same->receipt, c.receipt);
            matched = true;
            continue;
        }
        if (triggerQueue.size() < 64) {
            triggerQueue.push_back(c);
            matched = true;
        } else
            Receipts::Note(c.receipt, Receipts::Reason::kRefused);
    }
    return matched;
}

bool QueueEventTrigger(RE::Actor* actor, const RE::BSFixedString& event) {
    return CommitEventTrigger(CaptureEventTrigger(actor, event));
}
void QueueStart(RE::Actor* actor, int action, RE::ActorHandle target) {
    if (!actor || action < 0 || action >= Count()) return;
    CommitEventTrigger({{actor->GetHandle(), action, target, false, 0.0f,
        Receipts::Open(actor->GetFormID(), {}, Receipts::Source::kSelf)}});
}
void ResetEventTriggers() {
    std::lock_guard lock(triggerMutex);
    triggerQueue.clear();
    leavingWait.clear();
}
// Runs on whatever thread notifies the graph; the runner is held by reference for the call.
void NoteNpcRequest(RE::Actor* actor, const RE::BSFixedString& event) {
    if (!actor || !actor->Is3DLoaded() || actor->IsPlayerRef()) return;
    // Every graph event of every NPC comes here: one lookup, then only the runners it has used.
    const auto entry = FindNpc(actor->GetFormID());
    if (!entry) return;
    // An NPC's move cancel (runtime/NpcMoveCancel.h): a request its AI sends after getting movement back ends the
    // action that gave it back.
    entry->runners.FindIf([&](int, ActionRunner& r) {
        if (r.NpcHandoffEvent(event))
            logger::debug("[NpcMoveCancel] actor={:08X} '{}' ends the action", actor->GetFormID(), event.c_str());
        return false;
    });
}

int Count() {
    EnsureLoaded();
    return static_cast<int>(g_specs.size());
}
ActionSpec& Spec(int a_idx) {
    EnsureLoaded();
    return g_specs[a_idx];
}
ActionRunner& Runner(int a_idx) { return *PlayerRunner(a_idx, true); }
int IndexOf(std::string_view id) {
    EnsureLoaded();
    const auto it = g_idIndex.find(std::string(id));
    return it != g_idIndex.end() ? it->second : -1;
}
const std::vector<int>& ActionsForKey(std::uint32_t code) {
    EnsureLoaded();
    const auto it = g_keyActions.find(code);
    return it != g_keyActions.end() ? it->second : kNoActions;
}
const std::vector<int>& ActionsForGamepad(std::uint32_t button) {
    EnsureLoaded();
    const auto it = g_padActions.find(button);
    return it != g_padActions.end() ? it->second : kNoActions;
}
const std::vector<int>& ActionsForControl(GameControl control) {
    EnsureLoaded();
    return control == GameControl::kNone ? kNoActions : g_controlActions[static_cast<int>(control)];
}
bool UsesGameControls() {
    EnsureLoaded();
    return g_usesControls;
}
const std::vector<std::pair<int, int>>& IncomingLinks(int action) {
    static const std::vector<std::pair<int, int>> none;
    EnsureLoaded();
    return action >= 0 && action < static_cast<int>(g_incomingLinks.size()) ? g_incomingLinks[action] : none;
}

bool FindClip(const char* a_clipName, int& a_actionIdx, int& a_variant) {
    EnsureLoaded();
    return g_clipIndex.Find(a_clipName, a_actionIdx, a_variant);
}

const std::vector<std::string>& AllClipFiles() {
    EnsureLoaded();
    return g_catalog.files;
}
const std::vector<std::string>& AllClipFiles(PairedRig::Kind rig) {
    EnsureLoaded();
    return g_catalog.ForRig(rig);
}
const std::vector<std::string>& FirstPersonClipFiles() {
    EnsureLoaded();
    return g_catalog.firstPersonFiles;
}
void CancelPlayerRun(const char* reason) {
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !g_playerBound.load(std::memory_order_acquire)) return;
    // Pairs end through PairedSession::Cancel; their runners follow the pair.
    g_player->ForEach([&](int index, ActionRunner& runner) {
        if (!Spec(index).paired.enabled) runner.Cancel(reason);
    });
    ActionLinks::Cancel(player->GetHandle());
}
const std::vector<std::string>& AllEventNames() {
    EnsureLoaded();
    return g_catalog.uniqueEvents;
}
const std::vector<std::string>& RegistryEventNames() {
    EnsureLoaded();
    return g_catalog.registryEvents;
}
const LocomotionSpec& Locomotion() {
    EnsureLoaded();
    return g_locomotion;
}
const std::vector<GraphVariables::Registered>& RegisteredVariables() {
    EnsureLoaded();
    return g_variables;
}

bool AnyActive() {
    return g_playerBound.load(std::memory_order_acquire) &&
           g_player->FindIf([](int, ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle; });
}
bool Busy(RE::Actor* actor) {
    return actor && FindRunner(actor, [](int, ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle; });
}
bool BusyActive(RE::Actor* actor, int except) {
    return actor && FindRunner(actor, [&](int a, ActionRunner& r) {
        return a != except && r.GetState() == ActionRunner::State::kActive;
    });
}
bool RotationWindowOpen(RE::Actor* actor) {
    return actor && FindRunner(actor, [](int, ActionRunner& r) { return r.RotationWindowOn(); }) != nullptr;
}

namespace {
// Read-only predicates, callable from any thread (damage and notify hooks).
template<class F>
bool AnyRunnerOf(RE::Actor* a_actor, F&& a_pred) {
    if (!a_actor) return false;
    const auto test = [&](int, ActionRunner& r) { return a_pred(r); };
    if (a_actor->IsPlayerRef()) return g_playerBound.load(std::memory_order_acquire) && g_player->FindIf(test);
    const auto entry = FindNpc(a_actor->GetFormID());
    return entry && entry->runners.FindIf(test);
}
}
bool GuardFor(RE::Actor* a_actor) {
    return AnyRunnerOf(a_actor, [](const ActionRunner& r) { return r.GuardHeld(); });
}
void ReturnGuard(RE::Actor* a_actor) {
    if (!ActionRunner::AnyGuardReturns() || !AnyRunnerOf(a_actor, [](ActionRunner& r) { return r.TakeGuardReturn(); }))
        return;
    static const RE::BSFixedString name("IsBlocking");
    if (a_actor->Is3DLoaded()) a_actor->SetGraphVariableBool(name, false);
    logger::debug("[Guard] actor={:08X} given back to the block", a_actor->GetFormID());
}
void KeepGuard(RE::Actor* a_actor) {
    if (!ActionRunner::AnyGuardHeld() || !a_actor || a_actor->IsBlocking() || !a_actor->Is3DLoaded()) return;
    if (!a_actor->AsActorState()->actorState2.wantBlocking) return;  // let go: HoldGuard ends it
    if (!AnyRunnerOf(a_actor, [](const ActionRunner& r) { return r.CarriesGuard(); })) return;
    static const RE::BSFixedString name("IsBlocking");
    const bool written = a_actor->SetGraphVariableBool(name, true);
    logger::debug("[Guard] actor={:08X} kept over the block's fade, written={}", a_actor->GetFormID(), written);
}
bool HyperArmorFor(RE::Actor* a_actor) {
    return AnyRunnerOf(a_actor, [](const ActionRunner& r) { return r.IFrameActive() || r.HyperArmorActive(); });
}
bool StaggerPlaying(RE::Actor* a_actor) {
    return AnyRunnerOf(
        a_actor, [](const ActionRunner& r) { return r.IsActive() && Signals::IsStagger(r.Spec().signal); });
}
bool AttackPlaying(RE::Actor* a_actor) {
    return AnyRunnerOf(a_actor,
        [](const ActionRunner& r) { return r.IsActive() && (r.Spec().attack.enabled || r.Spec().blockCancels); });
}
bool StartedSprintingFor(RE::Actor* a_actor) {
    return AnyRunnerOf(a_actor,
        [](const ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle && r.StartedSprinting(); });
}

int YieldingAction(RE::Actor* a_actor) {
    int playing = -1;
    const auto find = [&](int action, const ActionRunner& r) {
        if (!r.IsActive() || !Spec(action).yields) return false;
        playing = action;
        return true;
    };
    if (!a_actor) return -1;
    if (a_actor->IsPlayerRef()) {
        if (g_playerBound.load(std::memory_order_acquire)) g_player->FindIf(find);
    } else if (const auto entry = FindNpc(a_actor->GetFormID()))
        entry->runners.FindIf(find);
    return playing;
}
void ResendOnMain(RE::Actor* a_actor, const RE::BSFixedString& a_event) {
    NoteOffMain(RunnerCallback::Kind::kResend);
    PostCallback({RunnerCallback::Kind::kResend, a_actor->GetHandle(), -1, -1, 0.0f, a_event});
}

void InstallHooks() {
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_PlayerCharacter[0]};
    HookWrite::Slot(vtbl, 0xAD, PlayerUpdateHook::thunk, PlayerUpdateHook::func);
    HookWatch::NoteSlot("ActionRegistry PlayerUpdateHook", vtbl, 0xAD);
    REL::Relocation<std::uintptr_t> pcSink{RE::VTABLE_PlayerCharacter[2]};
    REL::Relocation<std::uintptr_t> npcSink{RE::VTABLE_Character[2]};
    HookWrite::Slot(pcSink, 0x1, AnimEventHook<RE::PlayerCharacter>::thunk, AnimEventHook<RE::PlayerCharacter>::func);
    HookWatch::NoteSlot("ActionRegistry AnimEventHook<PlayerCharacter>", pcSink, 0x1);
    HookWrite::Slot(npcSink, 0x1, AnimEventHook<RE::Character>::thunk, AnimEventHook<RE::Character>::func);
    HookWatch::NoteSlot("ActionRegistry AnimEventHook<Character>", npcSink, 0x1);
    logger::info("[Actions] hooks installed (PlayerCharacter::Update, anim event sink PC/NPC)");
}

void BeforeGameLoad() {
    ExitBlendHooks::Reset();
    Qte::ResetOnLoad();
    GetUpHandoff::ResetOnLoad();
    NativePairAlignment::Reset();
    Carry::BeforeGameLoad();
    PairRootRuntime::Reset();
    NativePairEnd::Reset();
    ResetEventTriggers();
    PartRunner::Reset();
    Signals::Reset();
    InputVariables::Reset();
    NpcDecision::Reset();
    g_callbacks.Clear();
    for (auto& [id, entry] : NpcSnapshot()) entry->runners.ForEach([](int, ActionRunner& r) { r.ResetOnLoad(); });
    if (g_playerBound.load(std::memory_order_acquire)) g_player->ForEach([](int, ActionRunner& r) { r.ResetOnLoad(); });
}

void OnGameLoad() {
    const Receipts::ResetScope reset;
    ViewGuard::OnGameLoad();
    NativePairAlignment::Reset();
    Carry::OnGameLoad();
    ExitBlendHooks::Reset();
    InputSink::Get()->Reset();
    InputDispatchHook::Reset();
    PairRootRuntime::Reset();
    NativePairEnd::Reset();
    ResetEventTriggers();
    PairFeatures::ResetOnLoad();
    Qte::ResetOnLoad();
    GetUpHandoff::ResetOnLoad();
    ActionLinks::ResetOnLoad();
    AirControl::ResetOnLoad();
    PairedSession::ResetOnLoad();
    PartRunner::Reset();
    Signals::Reset();
    InputVariables::Reset();
    NpcDecision::Reset();
    static int n = 0;
    BindPlayer();
    g_callbacks.Clear();
    const auto npcs = NpcSnapshot();
    for (auto& [id, e] : npcs) e->runners.ForEach([](int, ActionRunner& r) { r.ResetOnLoad(); });
    const std::size_t npcCount = npcs.size();
    {
        std::unique_lock lock(g_npcLock);
        g_npc.clear();
    }
    const bool bound = g_playerBound.load(std::memory_order_acquire);
    logger::info("[Actions] game load #{}: player runners reset {}, NPC runners dropped {}", ++n,
        bound ? g_player->Live() : 0, npcCount);  // V6 세이브/로드 반복 추적
    if (bound) g_player->ForEach([](int, ActionRunner& r) { r.ResetOnLoad(); });
    if (auto* p = RE::PlayerCharacter::GetSingleton()) EventMaps::Ensure(p, AllEventNames());
}

}  // namespace AnimationInjector::Actions
