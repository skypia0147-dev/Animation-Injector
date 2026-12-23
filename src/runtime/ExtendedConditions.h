#pragma once
#include "PCH.h"
#include "declarations/ConditionFlowXml.h"
#include "runtime/ConditionValues.h"

namespace AnimationInjector::ExtendedConditions {
ConditionFlow::Value Evaluate(const ConditionFlowXml::Predicate& predicate, RE::Actor* subject, RE::Actor* counterpart,
    int flow, int index, ConditionValues::Request& request);

// While one lives on this thread, actorStatus="staggered" is answered as if nobody were staggered: whether a start is
// kept out by a stagger alone (Actions::SelectStartButForStagger).
class StaggerOverlooked {
public:
    StaggerOverlooked();
    ~StaggerOverlooked();
    StaggerOverlooked(const StaggerOverlooked&) = delete;
    StaggerOverlooked& operator=(const StaggerOverlooked&) = delete;

private:
    bool _before;
};
}
