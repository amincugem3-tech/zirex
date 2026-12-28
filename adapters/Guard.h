#pragma once
#include "Sequence.h"

namespace zx {
Assembly dashDemo();
// Find the first breach of a clearance threshold. Part IDs are one-based.
QJsonObject motionGuard(const Assembly&, const Sequence&, int a, int b, double clearanceMm,
                        double toleranceMs, int budget);
void saveGuard(const QJsonObject&,const QString& path);
QJsonObject guardCli(const QStringList& args);
}
