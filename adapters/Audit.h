#pragma once
#include "Sequence.h"
#include <functional>

namespace zx {
struct AuditOptions {
    QString scope="moving"; // moving, all, cross
    std::vector<int> groupA, groupB; // disjoint one-based part IDs, only for cross
    double clearanceMm=0, toleranceMs=.1;
    int pairBudget=512, budget=8192;
};
using AuditProgress=std::function<bool(int done,int total)>; // false requests cancellation
QJsonObject motionAudit(const Assembly&,const Sequence&,const AuditOptions&,AuditProgress progress={});
void saveAudit(const QJsonObject&,const QString& path);
QJsonObject auditCli(const QStringList&);
Assembly shuttleDemo();
Sequence shuttleMotion();
}
