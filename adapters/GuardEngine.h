#pragma once
#include "Sequence.h"
#include <functional>

namespace zx::detail {
// All pairs share the evaluated first frame and its library of local B-reps.
class GuardEngine {
    const Assembly& model;
    const Sequence& seq;
    Build initial;
public:
    GuardEngine(const Assembly&, const Sequence&);
    // Inputs are one-based. The broad phase uses the full excursions of all
    // relevant tracks, including internal keys and reversals.
    double boxFloor(int a,int b) const;
    QJsonObject run(int a,int b,double clearance,double toleranceMs,int budget,
                    const std::function<void()>& beforeProbe={}) const;
};
}
