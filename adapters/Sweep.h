#pragma once
#include "Sequence.h"

namespace zx {
Assembly fixtureDemo();
// All unordered pairs at uniformly spaced poses, including the two endpoints.
// IDs are one-based and event times are in seconds.
QJsonObject motionSweep(const Assembly&,const Sequence&,int samples,double clearanceMm);
void writeSweepReport(const QJsonObject&,const QString& path);
QJsonObject sweepCli(const QStringList& args);
}
