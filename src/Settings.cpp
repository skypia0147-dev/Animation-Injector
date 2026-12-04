#include "PCH.h"
#include "Settings.h"
#include <filesystem>
#include <pugixml.hpp>
#include "declarations/XmlV2.h"

namespace AnimationInjector {

namespace {
struct Ini {
    std::wstring path;
    float Float(const wchar_t* sec, const wchar_t* key, float def) const {
        wchar_t buf[64] = {};
        ::GetPrivateProfileStringW(sec, key, L"", buf, 64, path.c_str());
        if (!buf[0]) return def;
        wchar_t* end = nullptr;
        const float v = std::wcstof(buf, &end);
        return end != buf ? v : def;
    }
    std::int32_t Int(const wchar_t* sec, const wchar_t* key, std::int32_t def) const {
        wchar_t buf[64] = {};
        ::GetPrivateProfileStringW(sec, key, L"", buf, 64, path.c_str());
        if (!buf[0]) return def;
        wchar_t* end = nullptr;
        const long v = std::wcstol(buf, &end, 0);
        return end != buf ? static_cast<std::int32_t>(v) : def;
    }
    bool Bool(const wchar_t* sec, const wchar_t* key, bool def) const {
        wchar_t buf[16] = {};
        ::GetPrivateProfileStringW(sec, key, L"", buf, 16, path.c_str());
        if (!buf[0]) return def;
        return _wcsicmp(buf, L"true") == 0 || buf[0] == L'1';
    }
};
}

FrameworkSettings& FrameworkSettings::Get() {
    static FrameworkSettings s;
    return s;
}

void FrameworkSettings::Load() {
    Ini ini{(std::filesystem::current_path() / "Data/SKSE/Plugins/AnimationInjector.ini").wstring()};
    injectState = ini.Bool(L"Inject", L"bInjectState", true);
    stateIdBase = ini.Int(L"Inject", L"iStateIdBase", 7700);
    wildcardPriority = ini.Int(L"Inject", L"iWildcardPriority", 5000);
    convertAnnotations = ini.Bool(L"Inject", L"bConvertAnnotations", true);
    loadingProgress = ini.Bool(L"Display", L"bLoadingProgress", true);
    preloadOrdinary = ini.Bool(L"Preload", L"bOrdinary", true);
    preloadOrdinaryBudgetMB = std::clamp(ini.Int(L"Preload", L"iOrdinaryBudgetMB", 0), 0, 1 << 20);
    // The locomotion's own settings sit beside the locomotion file (Locomotion\Locomotion.xml), in the mod that ships
    // it (user, 12-04: a Locomotion Rework user looks for them there). No file: the defaults.
    const Ini locomotion{
        (std::filesystem::current_path() / "Data/SKSE/Plugins/AnimationInjector/Locomotion/Locomotion.ini").wstring()};
    maxRateSpeedMult =
        std::clamp(locomotion.Float(L"Locomotion", L"fMaxRateSpeedMult", 100.0f), 100.0f, 100000.0f);
    switchZoom = std::clamp(ini.Float(L"Camera", L"fSwitchZoom", 0.5f), -1.0f, 2.0f);
    pressHoldTime = std::clamp(ini.Float(L"Input", L"fPressHoldTime", 0.2f), 0.05f, 2.0f);
    pressDoubleWindow = std::clamp(ini.Float(L"Input", L"fPressDoubleWindow", 0.25f), 0.05f, 2.0f);
    nativePairAlignment = std::clamp(ini.Int(L"Compatibility", L"iNativePairAlignment", 2), 0, 2);
    pairEndPosition = std::clamp(ini.Int(L"Compatibility", L"iPairEndPosition", 2), 0, 2);
    followTdm = ini.Bool(L"Compatibility", L"bFollowTDM", true);
    debug = ini.Bool(L"Debug", L"bDebug", false);
    spaceProbe = ini.Bool(L"Debug", L"bSpaceProbe", false);
    ragdollTrace = ini.Bool(L"Debug", L"bRagdollTrace", false);
    headingWatch = ini.Bool(L"Debug", L"bHeadingWatch", true);
    nodeIdRenumber = ini.Bool(L"Compatibility", L"bNodeIdRenumber", true);
    ladderToggleKey = std::clamp(ini.Int(L"Debug", L"iLadderToggleKey", 0), 0, 255);
    nodeIdStressNodes = std::clamp(ini.Int(L"Debug", L"iNodeIdStressNodes", 0), 0, 200000);
    nodeIdStressMachineEvery = std::clamp(ini.Int(L"Debug", L"iNodeIdStressMachineEvery", 8), 1, 64);
    logger::info("[RagdollTrace] enabled={}", ragdollTrace);
    if (debug) {
        spdlog::set_level(spdlog::level::debug);
        spdlog::flush_on(spdlog::level::debug);
    }
    logger::info("[Settings] framework: inject={} stateIdBase={} priority={} convertAnnotations={} debug={} "
                 "nativePairAlignment={} pairEndPosition={} maxRateSpeedMult={}",
        injectState, stateIdBase, wildcardPriority, convertAnnotations, debug, nativePairAlignment, pairEndPosition,
        maxRateSpeedMult);
}

namespace Declarations {

// 폴더 INI 하나 → ActionSpec 하나. 섹션은 DirectDodge 시절 그대로 ([Input] [Animation] [Motion] [Condition] [Cancel]).
// Current XML is validated and normalized before constructing runtime declarations.
namespace {
std::uint32_t ParseKey(const char* a_text, std::uint32_t a_def) {
    if (!a_text || !*a_text) return a_def;
    // DirectX 스캔코드 = 키의 물리적 위치. 한/영 입력 상태와 무관하다 (게임은 문자가 아니라 스캔코드를 본다)
    static const std::pair<const char*, std::uint32_t> names[] = {
        {"Esc", 1},
        {"1", 2},
        {"2", 3},
        {"3", 4},
        {"4", 5},
        {"5", 6},
        {"6", 7},
        {"7", 8},
        {"8", 9},
        {"9", 10},
        {"0", 11},
        {"Minus", 12},
        {"Equals", 13},
        {"Backspace", 14},
        {"Tab", 15},
        {"Q", 16},
        {"W", 17},
        {"E", 18},
        {"R", 19},
        {"T", 20},
        {"Y", 21},
        {"U", 22},
        {"I", 23},
        {"O", 24},
        {"P", 25},
        {"LBracket", 26},
        {"RBracket", 27},
        {"Enter", 28},
        {"LCtrl", 29},
        {"A", 30},
        {"S", 31},
        {"D", 32},
        {"F", 33},
        {"G", 34},
        {"H", 35},
        {"J", 36},
        {"K", 37},
        {"L", 38},
        {"Semicolon", 39},
        {"Apostrophe", 40},
        {"Grave", 41},
        {"LShift", 42},
        {"Backslash", 43},
        {"Z", 44},
        {"X", 45},
        {"C", 46},
        {"V", 47},
        {"B", 48},
        {"N", 49},
        {"M", 50},
        {"Comma", 51},
        {"Period", 52},
        {"Slash", 53},
        {"RShift", 54},
        {"NumMul", 55},
        {"LAlt", 56},
        {"Space", 57},
        {"CapsLock", 58},
        {"F1", 59},
        {"F2", 60},
        {"F3", 61},
        {"F4", 62},
        {"F5", 63},
        {"F6", 64},
        {"F7", 65},
        {"F8", 66},
        {"F9", 67},
        {"F10", 68},
        {"NumLock", 69},
        {"ScrollLock", 70},
        {"Num7", 71},
        {"Num8", 72},
        {"Num9", 73},
        {"NumMinus", 74},
        {"Num4", 75},
        {"Num5", 76},
        {"Num6", 77},
        {"NumPlus", 78},
        {"Num1", 79},
        {"Num2", 80},
        {"Num3", 81},
        {"Num0", 82},
        {"NumDot", 83},
        {"F11", 87},
        {"F12", 88},
        {"NumEnter", 156},
        {"RCtrl", 157},
        {"NumDiv", 181},
        {"RAlt", 184},
        {"Home", 199},
        {"Up", 200},
        {"PageUp", 201},
        {"Left", 203},
        {"Right", 205},
        {"End", 207},
        {"Down", 208},
        {"PageDown", 209},
        {"Insert", 210},
        {"Delete", 211},
        {"Mouse1", 256},
        {"Mouse2", 257},
        {"Mouse3", 258},
        {"Mouse4", 259},
        {"Mouse5", 260},
        {"Mouse6", 261},
        {"Mouse7", 262},
        {"MouseWheelUp", 264},
        {"MouseWheelDown", 265},
    };
    for (const auto& [n, v] : names)
        if (_stricmp(a_text, n) == 0) return v;
    char* end = nullptr;
    const long v = std::strtol(a_text, &end, 0);
    return end != a_text ? static_cast<std::uint32_t>(v) : a_def;
}
// What the files loaded before this one took (LoadAllFrom): AnimationSet ids (lower case, with the file that has
// it) and the runtime action ids their actions became (lower case).
struct LoadedNames {
    std::unordered_map<std::string, std::string> sets;
    std::unordered_set<std::string> actions;
};
std::string Lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
bool FromXml(const std::filesystem::path& a_file, std::vector<ActionSpec>& a_out, std::vector<EventRuleSpec>* a_events,
    LoadedNames* a_names, LocomotionSpec* a_locomotion = nullptr, bool a_locomotionFile = true,
    std::vector<GraphVariables::Registered>* a_variables = nullptr) {
    const auto file = PathText(a_file);
    pugi::xml_document doc;
    const auto res = doc.load_file(a_file.c_str());
    if (!res) {
        logger::warn("[Decl] {}: XML parsing failed — {} (offset {})", file, res.description(), res.offset);
        return false;
    }
    if (!doc.child("AnimationSet")) {
        logger::error("[Decl] {}: unsupported XML format; the root must be <AnimationSet version=\"6\">", file);
        return false;
    }
    // A file loads completely or not at all: Link and Flow refer to sibling actions, so a
    // partially loaded file would leave dangling references.
    std::vector<ActionSpec> parsed;
    std::vector<EventRuleSpec> events;
    LocomotionSpec locomotion;
    std::vector<GraphVariables::Registered> variables;
    std::string mod, error;
    // The set's id names its actions in the runtime (XmlV2::Compile): two mods' actions never meet. A second file
    // with the same id (two mods that kept the editor's default, or one mod installed twice) gets <id>_2, <id>_3, ...:
    // both load.
    std::string qualifier = doc.child("AnimationSet").attribute("id").as_string();
    if (a_names && !qualifier.empty()) {
        const auto base = qualifier;
        for (int i = 2; a_names->sets.contains(Lower(qualifier)); ++i) qualifier = base + "_" + std::to_string(i);
        if (qualifier != base)
            logger::warn(
                "[Decl] {}: AnimationSet id '{}' is used by the file {} too — this file's action is '{}' and kept "
                "apart",
                file, base, a_names->sets.at(Lower(base)), qualifier);
    }
    if (!XmlV2::Compile(doc, file, parsed, events, locomotion, variables, mod, error, ResolveKeyName, qualifier)) {
        logger::error("[Decl:v2] {}: {} — entire file skipped", file, error);
        return false;
    }
    // The locomotion file (runtime/LadderSpec.h kLocomotionFile) holds the locomotion and nothing else; no other
    // file's <Locomotion> is used.
    const bool declaresLocomotion = !locomotion.Empty();
    if (a_locomotion && a_locomotionFile && declaresLocomotion &&
        (!parsed.empty() || !events.empty() || !variables.empty())) {
        logger::error(
            "[Decl] {}: the locomotion file (Locomotion\\Locomotion.xml) holds <Locomotion> alone — entire file "
            "skipped",
            file);
        return false;
    }
    if (a_locomotion && !a_locomotionFile && declaresLocomotion) {
        logger::warn(
            "[Decl] {}: the locomotion is read from Locomotion\\Locomotion.xml alone — this file's <Locomotion> is "
            "not used",
            file);
        locomotion = {};
    }
    if (a_names) {
        // Qualified ids still meet only through underscores (set A_B's C and set A's B_C): the later file is not
        // loaded, so no file's action is replaced by another's.
        for (const auto& spec : parsed)
            if (a_names->actions.contains(Lower(spec.id))) {
                logger::error(
                    "[Decl] {}: action '{}' has the same name as an action of a file loaded before — entire file skipped",
                    file, spec.id);
                return false;
            }
        a_names->sets.emplace(Lower(qualifier), file);
        for (const auto& spec : parsed) a_names->actions.insert(Lower(spec.id));
    }
    logger::info("[Decl:v2] {}: validated", file);
    logger::info("[Decl] {} (mod '{}'): actions {}, event registrations {}, variable registrations {}, locomotion {}",
        file, mod, parsed.size(), events.size(), variables.size(), locomotion.declared ? "yes" : "none");
    if (a_variables)
        a_variables->insert(
            a_variables->end(), std::make_move_iterator(variables.begin()), std::make_move_iterator(variables.end()));
    a_out.insert(a_out.end(), std::make_move_iterator(parsed.begin()), std::make_move_iterator(parsed.end()));
    if (a_events)
        a_events->insert(
            a_events->end(), std::make_move_iterator(events.begin()), std::make_move_iterator(events.end()));
    if (a_locomotion && a_locomotionFile && declaresLocomotion) {
        logger::info("[Decl] locomotion: {} (mod '{}')", file, mod);
        *a_locomotion = std::move(locomotion);
    }
    return true;
}
}

std::uint32_t ResolveKeyName(const char* name) { return ParseKey(name, UINT32_MAX); }

std::string PathText(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

bool LoadXmlFile(const std::filesystem::path& file, std::vector<ActionSpec>& output) {
    return FromXml(file, output, nullptr, nullptr);
}
bool LoadXmlFile(
    const std::filesystem::path& file, std::vector<ActionSpec>& output, std::vector<EventRuleSpec>& events) {
    return FromXml(file, output, &events, nullptr);
}
bool LoadXmlFile(const std::filesystem::path& file, std::vector<ActionSpec>& output, std::vector<EventRuleSpec>& events,
    LocomotionSpec& locomotion) {
    return FromXml(file, output, &events, nullptr, &locomotion);
}
bool LoadXmlFile(const std::filesystem::path& file, std::vector<ActionSpec>& output, std::vector<EventRuleSpec>& events,
    LocomotionSpec& locomotion, std::vector<GraphVariables::Registered>& variables) {
    return FromXml(file, output, &events, nullptr, &locomotion, true, &variables);
}

std::vector<ActionSpec> LoadAll(std::vector<EventRuleSpec>* events, LocomotionSpec* locomotion,
    std::vector<GraphVariables::Registered>* variables) {
    return LoadAllFrom(
        std::filesystem::current_path() / "Data/SKSE/Plugins/AnimationInjector", events, locomotion, variables);
}

std::vector<ActionSpec> LoadAllFrom(const std::filesystem::path& root, std::vector<EventRuleSpec>* events,
    LocomotionSpec* locomotion, std::vector<GraphVariables::Registered>* variables) {
    std::vector<ActionSpec> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) {
        logger::warn("[Decl] no action folder: {}", PathText(root));
        return out;
    }
    std::vector<std::filesystem::path> xmls;
    for (const auto& dir : std::filesystem::directory_iterator(root, ec)) {
        if (!dir.is_directory(ec)) continue;
        for (const auto& f : std::filesystem::directory_iterator(dir.path(), ec)) {
            if (!f.is_regular_file(ec)) continue;
            if (_wcsicmp(f.path().extension().c_str(), L".xml") == 0) xmls.push_back(f.path());
        }
    }
    std::sort(xmls.begin(), xmls.end());
    // Each file's actions under its set's id, unique across the files: no file replaces another's action.
    LoadedNames names;
    // The locomotion file: <root>\Locomotion\Locomotion.xml, names ignoring case.
    const auto locomotionFile = [](const std::filesystem::path& f) {
        return _wcsicmp(f.filename().c_str(), std::wstring(kLocomotionFile).c_str()) == 0 &&
               _wcsicmp(f.parent_path().filename().c_str(), std::wstring(kLocomotionFolder).c_str()) == 0;
    };
    for (const auto& f : xmls) FromXml(f, out, events, &names, locomotion, locomotionFile(f), variables);
    // The per-action summary is only logged at debug; its strings are not built otherwise.
    for (const auto& s : out) {
        if (!FrameworkSettings::Get().debug) break;
        logger::debug(
            "[Decl] action '{}' ← {} : clips {}, key {}, exit='{}' blend enter {:.2f} exit {:.2f}, recovery {}", s.id,
            s.source, s.clips.size(), s.trigger.key, s.events.exit, s.enterBlend, s.exitBlend,
            s.recovery.enabled
                ? fmt::format("'{}'{} input {}{}{}", s.recovery.event,
                      s.recovery.at >= 0 ? fmt::format("@{:.2f}", s.recovery.at) : "", s.recovery.move ? "move " : "",
                      s.recovery.sprint ? "sprint " : "", s.recovery.jump ? "jump" : "")
                : std::string("none"));
        auto slotTxt = [](const SlotWindow& w) {
            return !w.enabled
                       ? std::string("-")
                       : fmt::format("{}~{}", w.onAt >= 0 ? fmt::format("@{:.2f}", w.onAt) : w.onEvent,
                             w.offAt >= 0
                                 ? (w.offRel ? fmt::format("@end-{:.2f}", w.offAt) : fmt::format("@{:.2f}", w.offAt))
                                 : w.offEvent);
        };
        logger::debug("[Decl]   slots: rotate {} | iframe {} | hyperArmor {} | timeScale {} | cost {}",
            slotTxt(s.rotate), slotTxt(s.iframe), slotTxt(s.hyperArmor), slotTxt(s.timeScale),
            s.cost.enabled ? fmt::format("stamina {:.0f} magicka {:.0f} @{}", s.cost.stamina, s.cost.magicka,
                                 s.cost.at >= 0 ? fmt::format("{:.2f}", s.cost.at) : s.cost.event)
                           : std::string("-"));
    }
    return out;
}

}  // namespace Declarations
}  // namespace AnimationInjector
