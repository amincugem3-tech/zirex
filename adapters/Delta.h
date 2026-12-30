#pragma once
#include "Assembly.h"

namespace zx {
// Directed material change in world coordinates, before -> after.
// A null region means no solid volume (including face/edge contact).
struct Delta {
    Body added,removed,common;
    QJsonObject report;
};
Delta compareBodies(Body before,Body after,double toleranceMm);
// Only reclassify matched dimensions. Never use a drawing tolerance as
// the kernel's Boolean tolerance or erase material from the comparison.
void setDeltaTolerance(QJsonObject& report,double toleranceMm);
void exportDelta(const QJsonObject& report,const QString& path);
}
