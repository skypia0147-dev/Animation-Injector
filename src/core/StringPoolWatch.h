#pragma once
// Diagnostic for the engine's string pool (BSFixedString), 1.1.5.
//
// 2026-12 report "Injector related crashes" (HexRim, AI 1.0.9, three logs): the engine crashed inside its string pool
// lookup (1.6.1170 69201) walking the bucket of one of our event names while a character graph registered them. A
// link in that bucket's chain was a pool entry's address lowered by 1 or 2 bytes, a reference count dropped on
// memory the entry had taken over. Who drops it is not in the crash log.
//
// Before the engine registers our names (the symbol hook, on every character graph load), this walks the chains of
// the buckets our names fall in and logs a damaged link once per bucket: the entry holding it (its text), the value,
// the entry it most likely pointed to, and our names in that bucket. Reading only, under the pool's own locks.
// Off on a runtime where the bucket of a name cannot be confirmed (SE/VR, or a hash that does not match).
//
// Remove when: the source of the damage is found, or two releases go by with no report.
#include <array>
#include <cstdint>
#include <string_view>

namespace AnimationInjector::StringPoolWatch {
// The engine's bucket of a name (1.6.1170 69161): CRC-16/ARC over the bytes, a-z upper-cased.
inline std::uint16_t Hash(std::string_view a_text) {
    static const auto table = [] {
        std::array<std::uint16_t, 256> t{};
        for (unsigned i = 0; i < 256; ++i) {
            unsigned c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xA001u : c >> 1;
            t[i] = static_cast<std::uint16_t>(c);
        }
        return t;
    }();
    std::uint32_t r = 0;
    for (const char ch : a_text) {
        const auto c = static_cast<unsigned char>(ch);
        const unsigned upper = c >= 'a' && c <= 'z' ? c - 0x20 : c;
        r = (r >> 8) ^ table[(upper ^ r) & 0xFF];
    }
    return static_cast<std::uint16_t>(r);
}

// Walks the buckets of our event names (the first call collects them and checks the hash against the pool).
// `a_where` names the project being loaded, for the log. Several loader threads: one walk at a time, a call that
// finds one running returns.
void Check(const char* a_where);
}
