#pragma once
#include "Caliper.h"

namespace zx {
// Shared reporting for the desktop session and file-based clients.
QJsonObject facePage(const Assembly&,const Build&,int id,int first=1,int count=32);
QJsonObject inspectPair(const Assembly&,const Build&,const QJsonObject& args);
}
