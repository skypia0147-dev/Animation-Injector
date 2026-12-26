#include "runtime/SheathSpec.h"
#include <cstdlib>
#include <iostream>

using namespace AnimationInjector::SheathSpec;
int main() {
    unsigned checks = 0;
    auto check = [&](bool condition) {
        ++checks;
        if (!condition) {
            std::cerr << "Failed check " << checks << '\n';
            std::exit(1);
        }
    };
    const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    // The annotations.
    const auto on = Parse("SheathSyncOn|WeaponBack|WeaponBackDefault|0.15");
    check(on && on->on && std::string_view(kBones[on->bone]) == "WeaponBack" && on->node == "WeaponBackDefault" &&
          near(on->blend, 0.15f));
    const auto any = Parse("SheathSyncOn|weaponsword||0.1");
    check(any && std::string_view(kBones[any->bone]) == "WeaponSword" && any->node.empty());
    const auto off = Parse("sheathsyncoff|0.25");
    check(off && !off->on && near(off->blend, 0.25f));
    for (const char* bad :
        {"SheathSyncOn", "SheathSyncOn|WeaponBack", "SheathSyncOn|WeaponBack|0.1", "SheathSyncOn|back|0.1",
            "SheathSyncOn|WeaponHip||0.1", "SheathSyncOn|WeaponBack||", "SheathSyncOn|WeaponBack||-1",
            "SheathSyncOn|WeaponBack||0.1|2", "SheathSyncOff", "SheathSyncOff|WeaponBack|0.1", "SheathSyncOff|x",
            "SheathSync|WeaponBack||0.1", "SheathSyncOn|WeaponBack||9"})
        check(!Parse(bad));
    // Where the scabbard hangs.
    check(HangsAt("MOV WeaponBackSWP", "WeaponBack", "") && HangsAt("", "WeaponBack", ""));
    check(HangsAt("MOV WeaponBackDefault", "WeaponBack", "WeaponBackDefault"));
    check(HangsAt("MOV WeaponBackSWP", "WeaponBack", "MOV WeaponBackSWP"));
    check(!HangsAt("MOV WeaponBackSWP", "WeaponBack", "WeaponBackDefault"));
    check(!HangsAt("MOV WeaponBackDefault", "WeaponBack", "WeaponBackSWP"));
    check(HangsAt("", "WeaponBack", "weaponbackdefault"));  // a skeleton without the style nodes: at its default
    check(!HangsAt("", "WeaponBack", "WeaponBackSWP") && !HangsAt("", "WeaponBack", "WeaponSwordDefault"));
    check(
        IsCommand("SheathSyncOn|hip") && IsCommand("SheathSyncOff") && !IsCommand("SheathSync") && !IsCommand("Hide"));
    // The window.
    Window w;
    check(!Open(w, 1.0f));
    Add(w, *off, 0.1f);  // an off with no on before it is not this window's
    check(w.off < 0.0f);
    Add(w, *on, 0.2f);
    check(!Open(w, 0.1f) && Open(w, 0.2f) && Open(w, 5.0f));
    Add(w, *off, 1.0f);
    check(Open(w, 0.9f) && !Open(w, 1.0f));
    // The way there and back: each over its own seconds, turning round from wherever it is.
    float way = 0.0f;
    for (int i = 0; i < 5; ++i) way = Step(way, true, w, 0.015f);
    check(near(way, 0.5f) && near(Smooth(way), 0.5f));
    check(Step(way, true, w, 1.0f) == 1.0f && Step(way, false, w, 1.0f) == 0.0f);
    check(near(Step(way, false, w, 0.025f), 0.4f) && Step(way, true, w, 0.0f) == way);
    Window sudden;
    sudden.out = 0.0f;
    check(Step(0.0f, true, sudden, 0.0f) == 1.0f && Step(1.0f, false, sudden, 0.0f) == 0.0f);
    // The transforms.
    const Rigid a{{3, -2, 5}, Unit({0.2f, -0.4f, 0.1f, 0.8f}), 1.1f},
        b{{-1, 4, 2}, Unit({-0.5f, 0.1f, 0.3f, 0.6f}), 0.9f};
    const auto back = Compose(Inverse(a), Compose(a, b));
    check(Distance(back.t, b.t) < 1e-3f && Degrees(back.q, b.q) < 0.1f && near(back.s, b.s));
    const auto half = Blend(a, b, 0.5f);
    check(Distance(Blend(a, b, 0.0f).t, a.t) < 1e-4f && Distance(Blend(a, b, 1.0f).t, b.t) < 1e-4f);
    check(near(Degrees(half.q, a.q), Degrees(half.q, b.q)) ||
          std::fabs(Degrees(half.q, a.q) - Degrees(half.q, b.q)) < 0.1f);
    check(near(half.s, a.s));
    // A scabbard placed from the weapon: whatever sits above its node, the relation to the weapon is the clip's.
    const Rigid relation{{0, 60, 0}, Unit({0.1f, 0, 0, 1}), 1.0f};
    for (const Rigid& parent : {a, b, Rigid{}}) {
        const auto local = Compose(Inverse(parent), Compose(a, relation));
        const auto shown = Compose(Inverse(a), Compose(parent, local));
        check(Distance(shown.t, relation.t) < 1e-3f && Degrees(shown.q, relation.q) < 0.1f);
    }
    std::cout << checks << " checks\n";
}
