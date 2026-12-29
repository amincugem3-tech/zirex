#pragma once
#include "ports/Geometry.h"
#include <QJsonObject>
#include <QString>
#include <array>

namespace zx {
// For a two-sided tool opening along +/- direction. Categories are disjoint.
enum class DraftClass { Positive, Negative, Shallow, Blocked };
struct DraftStats {
    double area=0, minAngle=90, maxAngle=-90;
    int count=0;
    int sampleBlocker=0; // hit on the first blocked triangle in mesh order
    std::array<double,4> areas{}; // ordered by DraftClass, in mm²
};
struct DraftFacet {
    double angle=0;
    DraftClass kind=DraftClass::Shallow;
    int blocker=0; // one-based face on this same component, 0 if none
};
struct DraftAnalysis {
    Vec direction; // normalized
    double threshold=0;
    DraftStats total;
    std::vector<DraftStats> faces; // indexed by face-1
    std::vector<DraftFacet> facets; // indexed by input triangle
    int facetNormalCount=0; // fallback samples without a usable B-rep normal
};
DraftAnalysis analyzeDraft(const Geometry& g, Vec direction, double threshold);
QJsonObject draftFace(const DraftAnalysis& analysis, int face);
QJsonObject draftReport(const DraftAnalysis& analysis, int id, const QString& name, bool includeFaces=true);
void exportDraft(const DraftAnalysis& analysis, int id, const QString& name, const QString& path);
}
