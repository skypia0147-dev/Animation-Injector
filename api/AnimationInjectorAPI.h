#pragma once
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Smooth
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// (This file only. Animation Injector itself is GPL-3.0.)
//
// Animation Injector 1.2.4+: what became of an attack event sent to an NPC.
// Copy this file into your SKSE plugin. It needs no library, and nothing here changes how an NPC attacks.
//
//   kPostLoad or later:
//     if (auto* api = AnimationInjectorAPI::Request()) api->AddListener(&OnResult, nullptr);
//   Main thread:
//     const auto id = api->Send(npc, "attackStart");   // the same id comes back in OnResult
#include <cstdint>

namespace RE {
class Actor;
}
// As <Windows.h> declares them, without it: it must not come before CommonLib's headers.
struct HINSTANCE__;
extern "C" __declspec(dllimport) HINSTANCE__* __stdcall GetModuleHandleW(const wchar_t*);
extern "C" __declspec(dllimport) long long(__stdcall* __stdcall GetProcAddress(HINSTANCE__*, const char*))();

namespace AnimationInjectorAPI {

enum class Version : std::uint32_t { kV1 = 1 };

enum class Outcome : std::uint32_t {
    kStarted = 1,   // final: `action` started
    kBuffered = 2,  // kept, not decided yet: the running action's window is not open, or that action is still leaving.
                    // A window has no fixed time limit. A kStarted or a kDropped follows
    kDropped = 3,   // final: no action started, see `reason`
};

enum class Reason : std::uint32_t {
    kNone = 0,
    kTooEarly = 1,      // the window is not open yet and does not keep an event this early
    kWindowClosed = 2,  // the window had closed, or closed while the event waited
    kConditions = 3,    // the conditions do not hold, or the NPC cannot start an action now
    kCooldown = 4,      // the start or the transition is on cooldown
    kReplaced = 5,      // a later event, or an attack the NPC chose itself, went first
    kInterrupted = 6,   // the action it waited in ended or was interrupted, or the NPC died or unloaded
    kRefused = 7,       // the conditions held but the behavior graph did not take the action
    kReset = 8,         // a save was loaded
};

enum class Source : std::uint32_t {
    kSend = 1,   // your event, or another plugin's, sent with Send
    kEvent = 2,  // an event from the game's AI or from a plugin that does not use Send
    kSelf = 3,   // no event: the XML let the NPC choose (on="npc", combat="npc"). Only kStarted
                 // An action's own continuation (on="end", on="release") is not reported
};

// One event gets at most one kBuffered, then exactly one kStarted or kDropped.
// The strings are valid during the call only and are never null.
struct Result {
    std::uint32_t size;    // sizeof(Result) of the runtime. Later versions only add fields at the end
    std::uint32_t npc;     // FormID
    std::uint64_t id;      // never 0, not reused while the game runs
    const char* event;     // the event as it was sent, "" for kSelf
    const char* action;    // kStarted: the id of the <Action> that started, else ""
    const char* from;      // the action whose <Transition> started it, "" for a <Start>
    Outcome outcome;
    Reason reason;         // kDropped only
    Source source;
    float waited;          // seconds of game time since the event was sent
    std::uint32_t vanilla; // 1: the game's own graph took the event too, so a vanilla attack may play
    std::uint32_t reserved;
};

// Always on the main thread, once a frame, in the order things happened. NPCs only, never the player.
using Listener = void (*)(const Result& result, void* user);

class IVAnimationInjector1 {
public:
    // Every event that a start or a transition of an NPC listens to, whoever sent it, and the attacks NPCs chose
    // themselves. False: null, or already added with this `user`.
    virtual bool AddListener(Listener listener, void* user) noexcept = 0;
    virtual bool RemoveListener(Listener listener, void* user) noexcept = 0;

    // NotifyAnimationGraph with an id. Main thread only (use SKSE's task interface elsewhere).
    // 0: no start or transition of this NPC listens to this name now. The event was still sent, so the vanilla
    // graph may have taken it. The name must match the XML exactly. Null or the player: nothing is sent.
    virtual std::uint64_t Send(RE::Actor* npc, const char* event) noexcept = 0;

protected:
    ~IVAnimationInjector1() = default;
};

// Null when Animation Injector is missing or older than 1.2.4. Call it at kPostLoad or later.
[[nodiscard]] inline IVAnimationInjector1* Request() noexcept {
    const auto module = GetModuleHandleW(L"AnimationInjector.dll");
    if (!module) return nullptr;
    using Function = void* (*)(Version);
    const auto function = reinterpret_cast<Function>(GetProcAddress(module, "RequestPluginAPI"));
    return function ? static_cast<IVAnimationInjector1*>(function(Version::kV1)) : nullptr;
}

}  // namespace AnimationInjectorAPI
