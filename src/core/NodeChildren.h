#pragma once
#include "PCH.h"
#include "core/NodeFactory.h"

namespace AnimationInjector::NodeChildren {
struct Child {
    RE::hkbNode* node;
    void* info;
};
// The node's children as the engine lists them (hkbNode virtuals 8 = their number, 9 = the list, no flags):
// generators, modifiers and transition effects. A node listing more than a_cap gives none.
inline int List(RE::hkbNode* node, std::vector<Child>& buffer, int a_cap = 4096) {
    struct RawArr {
        void* data;
        std::int32_t size;
        std::int32_t capFlags;
    };
    using GetMaxFn = int (*)(RE::hkbNode*, int);
    using GetChildrenFn = void (*)(RE::hkbNode*, int, RawArr*);
    auto** vt = *reinterpret_cast<void***>(node);
    const int max = reinterpret_cast<GetMaxFn>(vt[8])(node, 0);
    if (max <= 0 || max > a_cap) return 0;
    buffer.assign(static_cast<std::size_t>(max), Child{});
    RawArr arr{
        buffer.data(), 0, static_cast<std::int32_t>(static_cast<std::uint32_t>(max) | NodeFactory::kDontDealloc)};
    struct ChildrenOut {
        RawArr* arr;
        std::int32_t n;
        std::int32_t pad;
    } out{&arr, 0, 0};
    reinterpret_cast<GetChildrenFn>(vt[9])(node, 0, reinterpret_cast<RawArr*>(&out));
    return std::clamp(arr.size, 0, max);
}
// hkbVariableBindingSet::Binding starts with the member path (hkStringPtr).
inline const char* BindingPath(const RE::hkbVariableBindingSet::Binding& binding) {
    return reinterpret_cast<const RE::hkStringPtr*>(&binding.bindingPath)->c_str();
}
}  // namespace AnimationInjector::NodeChildren
