#pragma once
#include "Assembly.h"

namespace zx {
// Only editable input parameters may be varied. Each row starts from source.
QJsonObject wallVariants(const Assembly& source,int id,double lower,double upper,
                         const QString& parameter,const std::vector<double>& values,bool surface=false);
// Returns a validated copy. The caller chooses whether to commit it.
Assembly wallCandidate(const Assembly& source,const QString& parameter,double value);
}
