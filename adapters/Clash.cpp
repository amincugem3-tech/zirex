#include "Clash.h"

#include <QJsonArray>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
bool ordered(double low, double high) {
    return std::isfinite(low) && std::isfinite(high) && low <= high;
}

} // namespace

// placed() computes world-space bounds directly from each transformed B-rep
// with AddOptimal(..., false, false). The distance between these enclosing
// boxes is a lower bound, even for rotated parts and hollow or concave solids.
double solidBoxGap(const Geometry& a, const Geometry& b) {
    auto gap = [](double loA, double hiA, double loB, double hiB) {
        return std::max({0., loA - hiB, loB - hiA});
    };
    return std::hypot(gap(a.low.x, a.high.x, b.low.x, b.high.x),
                      gap(a.low.y, a.high.y, b.low.y, b.high.y),
                      gap(a.low.z, a.high.z, b.low.z, b.high.z));
}

QJsonObject scanAssembly(const Assembly& a, const Build& b, double clearanceMm) {
    if (!std::isfinite(clearanceMm) || clearanceMm < 0 || clearanceMm > 1000)
        throw std::runtime_error("Choose a clearance from 0 to 1000 mm.");
    if (a.parts.empty() || a.parts.size() != b.world.size())
        throw std::runtime_error("Rebuild the complete assembly before scanning.");
    for (const auto& g : b.world) {
        if (!g || !g->valid || !g->solid || !ordered(g->low.x, g->high.x) ||
            !ordered(g->low.y, g->high.y) || !ordered(g->low.z, g->high.z))
            throw std::runtime_error("Cannot scan a component without valid solid bounds.");
    }

    const int n = int(b.world.size());
    const int pairs = n * (n - 1) / 2;
    // Keep every possible contact even with a zero clearance setting. A small
    // extra margin protects the broad phase against rounding of both bounds.
    const double limit = std::max(clearanceMm, 1.e-6) + 2.e-6;
    int checked = 0;
    enum Group { Interference, Error, Contacting, Near };
    std::array<QJsonArray, 4> groups;
    for (int i = 0; i < n; ++i) {
        const auto& first = *b.world[i];
        for (int j = i + 1; j < n; ++j) {
            const auto& second = *b.world[j];
            if (solidBoxGap(first, second) > limit) continue;

            ++checked;
            QJsonObject row{{"a", i + 1}, {"b", j + 1}};
            Contact measure;
            try {
                measure = inspectPair(first, second);
            } catch (const std::runtime_error& ex) {
                // An unavailable measurement cannot count as zero or as a safe gap.
                row["state"] = "Error";
                row["error"] = QString::fromUtf8(ex.what());
                row["gapMm"] = QJsonValue::Null;
                row["overlapMm3"] = QJsonValue::Null;
                groups[Error].append(row);
                continue;
            }

            const auto state = pairState(measure);
            const auto group = state == "Interference" ? Interference :
                               state == "Contact" ? Contacting : Near;
            // Keep nominal equality for decimal dimensions such as 10.2 - 10.
            if (group == Near && measure.distance > clearanceMm + 1.e-9) continue;
            row["state"] = group == Near ? QStringLiteral("Near") : state;
            row["gapMm"] = measure.distance;
            row["overlapMm3"] = measure.volume;
            groups[group].append(row);
        }
    }

    QJsonArray findings;
    for (const auto& group : groups)
        for (const auto& row : group) findings.append(row);
    return {{"clearanceMm", clearanceMm}, {"complete", groups[Error].isEmpty()},
            {"pairs", pairs}, {"checked", checked}, {"skipped", pairs - checked},
            {"interferences", int(groups[Interference].size())},
            {"contacts", int(groups[Contacting].size())},
            {"near", int(groups[Near].size())}, {"errors", int(groups[Error].size())},
            {"findings", findings}};
}
} // namespace zx
