#include "core/TreeCopy.h"
#include "core/NodeFactory.h"

#include <algorithm>
#include <cctype>

namespace AnimationInjector::TreeCopy {
namespace {
// BSCyclicBlendTransitionGenerator (CommonLib: state @A8, so 0xB0). The vanilla files serialize pBlenderGenerator
// (0x50), EventToFreezeBlendValue and EventToCrossBlend (id + payload, 0x58..0x77), fBlendParameter, fTransitionDuration
// and eBlendCurve (to 0x84); from 0x88 on it is per-instance state (transition blender, transition effect, mode).
constexpr std::size_t kCyclicSize = 0xB0;
constexpr std::size_t kCyclicSerializedEnd = 0x88;

bool EndsWith(const char* text, const char* suffix) {
    const std::size_t n = text ? std::strlen(text) : 0, m = std::strlen(suffix);
    return n >= m && _stricmp(text + n - m, suffix) == 0;
}
bool StartsWith(const char* text, const std::string& part) {
    return text && _strnicmp(text, part.c_str(), part.size()) == 0;
}
bool Contains(const char* text, const std::string& part) {
    if (!text) return false;
    std::string lower(text), find(part);
    for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : find) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.find(find) != std::string::npos;
}

bool Templated(const BlenderGeneratorLayout* b) {
    return b->children._size >= 1 && b->children._size <= 32 && b->children._data && !b->childrenInternalStates._size &&
           !b->sortedChildren._size;
}
}  // namespace

bool FileExists(const std::string& animation) {
    RE::BSResourceNiBinaryStream stream("meshes\\actors\\character\\" + animation);
    return stream.good();
}

void CopyNodeBase(RE::hkbNode* node, const char* name) {
    std::memset(&node->name, 0, sizeof(node->name));
    NodeFactory::MakeString(node->name, name);
    NodeFactory::EmptyArray(node->cachedBindables);
    node->areBindablesCached = false;
    if (auto* set = node->variableBindingSet.get()) NodeFactory::AddRef(set);  // shared with the source node
}

BlenderGeneratorChildLayout* CopyChild(const BlenderGeneratorChildLayout* like, RE::hkbGenerator* generator) {
    auto* c = static_cast<BlenderGeneratorChildLayout*>(NodeFactory::AllocZero(sizeof(BlenderGeneratorChildLayout)));
    std::memcpy(c, like, sizeof(BlenderGeneratorChildLayout));
    NodeFactory::InitRefObj(c, RE::VTABLE_hkbBlenderGeneratorChild);
    auto* bindable = reinterpret_cast<RE::hkbBindable*>(c);
    NodeFactory::EmptyArray(bindable->cachedBindables);
    bindable->areBindablesCached = false;
    if (auto* set = bindable->variableBindingSet.get()) NodeFactory::AddRef(set);
    if (c->boneWeights) NodeFactory::AddRef(c->boneWeights);
    c->generator = generator;
    NodeFactory::AddRef(generator);
    return c;
}

BlenderGeneratorLayout* CopyBlender(
    const BlenderGeneratorLayout* src, const std::string& name, const std::vector<BlenderGeneratorChildLayout*>& kids) {
    auto* b = static_cast<BlenderGeneratorLayout*>(NodeFactory::AllocZero(sizeof(BlenderGeneratorLayout)));
    std::memcpy(b, src, sizeof(BlenderGeneratorLayout));
    NodeFactory::InitRefObj(b, RE::VTABLE_hkbBlenderGenerator);
    CopyNodeBase(reinterpret_cast<RE::hkbNode*>(b), name.c_str());
    auto* data = static_cast<BlenderGeneratorChildLayout**>(
        NodeFactory::AllocZero(kids.size() * sizeof(BlenderGeneratorChildLayout*)));
    std::copy(kids.begin(), kids.end(), data);
    NodeFactory::OwnArray(b->children, data, static_cast<std::int32_t>(kids.size()));
    NodeFactory::NoteCreatedNode();
    return b;
}

std::string Check(const std::string& from, RE::hkbNode* cyclic, Source& s) {
    s.cyclic = cyclic;
    const char* cyclicName = NodeNamed(s.cyclic, nullptr) ? NodeFactory::NodeName(s.cyclic) : nullptr;
    if (!cyclicName || !NodeFactory::SameVTable(s.cyclic, RE::VTABLE_BSCyclicBlendTransitionGenerator) ||
        (!EndsWith(cyclicName, kCyclicSuffix) && _stricmp(cyclicName, kMagicCyclic) != 0) ||
        !Contains(cyclicName, from))
        return fmt::format(
            "the {}locomotion is not a {}…{} ('{}')", from, from, kCyclicSuffix, cyclicName ? cyclicName : "?");
    auto* direction = reinterpret_cast<RE::BSCyclicBlendTransitionGenerator*>(s.cyclic)->generator;
    const char* directionName = NodeNamed(direction, nullptr) ? NodeFactory::NodeName(direction) : nullptr;
    if (!directionName || !NodeFactory::SameVTable(direction, RE::VTABLE_hkbBlenderGenerator) ||
        !Contains(directionName, from) || !EndsWith(directionName, "Direction_Blend"))
        return fmt::format("{} does not lead to the {}Direction_Blend blender ('{}')", cyclicName, from,
            directionName ? directionName : "?");
    s.direction = reinterpret_cast<BlenderGeneratorLayout*>(direction);
    if (!Templated(s.direction) || s.direction->children._size != 8)
        return fmt::format("{} has {} children or per-instance data", directionName, s.direction->children._size);
    for (int i = 0; i < 8; ++i) {
        const auto* child = s.direction->children._data[i];
        if (!child || !NodeFactory::SameVTable(child, RE::VTABLE_hkbBlenderGeneratorChild) ||
            !NodeFactory::SameVTable(child->generator, RE::VTABLE_hkbBlenderGenerator))
            return fmt::format("{} child {} is not a blender", directionName, i);
        auto* b = reinterpret_cast<BlenderGeneratorLayout*>(child->generator);
        const char* name = NodeFactory::NodeName(b);
        if (!StartsWith(name, from) || !Templated(b))
            return fmt::format("{} child {} ('{}') is not a {}direction ladder template", directionName, i, name, from);
        for (int k = 0; k < b->children._size; ++k) {
            const auto* c = b->children._data[k];
            if (!c || !NodeFactory::SameVTable(c, RE::VTABLE_hkbBlenderGeneratorChild) ||
                !NodeFactory::SameVTable(c->generator, RE::VTABLE_hkbClipGenerator) ||
                !StartsWith(NodeFactory::NodeName(c->generator), from))
                return fmt::format("{} slot {} is not a {}clip", name, k, from);
        }
        s.blenders.push_back(b);
        s.clips += static_cast<std::size_t>(b->children._size);
    }
    return {};
}

std::vector<RE::hkbGenerator**> SlotsHolding(RE::hkbNode* parent, const RE::hkbNode* child) {
    std::vector<RE::hkbGenerator**> out;
    const auto add = [&](RE::hkbGenerator*& slot) {
        if (reinterpret_cast<const RE::hkbNode*>(slot) == child) out.push_back(&slot);
    };
    if (NodeFactory::SameVTable(parent, RE::VTABLE_hkbManualSelectorGenerator)) {
        auto& list = reinterpret_cast<Havok::ManualSelectorLayout*>(parent)->generators;
        for (int i = 0; i < list._size; ++i) add(list._data[i]);
    } else if (NodeFactory::SameVTable(parent, RE::VTABLE_hkbBlenderGenerator)) {
        auto& list = reinterpret_cast<BlenderGeneratorLayout*>(parent)->children;
        for (int i = 0; i < list._size; ++i)
            if (list._data[i]) add(list._data[i]->generator);
    } else if (NodeFactory::SameVTable(parent, RE::VTABLE_BSBoneSwitchGenerator) ||
               NodeFactory::SameVTable(parent, RE::VTABLE_BSOffsetAnimationGenerator) ||
               NodeFactory::SameVTable(parent, RE::VTABLE_BSiStateTaggingGenerator))
        // pDefaultGenerator of each: hkbGenerator 0x48 | 8 bytes | 0x50 (Havok::StateTaggingLayout).
        add(reinterpret_cast<Havok::StateTaggingLayout*>(parent)->pDefaultGenerator);
    return out;
}

RE::hkbNode* CopyCyclic(const RE::hkbNode* source, const std::string& name, BlenderGeneratorLayout* direction) {
    auto* cyclic = static_cast<RE::hkbNode*>(NodeFactory::AllocZero(kCyclicSize));
    std::memcpy(cyclic, source, kCyclicSerializedEnd);
    NodeFactory::InitRefObj(cyclic, RE::VTABLE_BSCyclicBlendTransitionGenerator);
    CopyNodeBase(cyclic, name.c_str());
    reinterpret_cast<RE::BSCyclicBlendTransitionGenerator*>(cyclic)->generator =
        reinterpret_cast<RE::hkbGenerator*>(direction);
    NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(direction));
    NodeFactory::NoteCreatedNode();
    return cyclic;
}

}  // namespace AnimationInjector::TreeCopy
