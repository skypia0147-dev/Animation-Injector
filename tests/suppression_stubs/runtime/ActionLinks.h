#pragma once
namespace AnimationInjector::ActionLinks {
// Whether a transition of the actor's running action is on the event.
inline bool claimed = false;
template<class Handle, class Event>
bool ClaimsEvent(const Handle&, const Event&) {
    return claimed;
}
}
