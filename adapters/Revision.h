#pragma once
#include "Delta.h"

namespace zx {
// One ID per source. Local coordinates strip component/parent placement,
// but preserve the intrinsic coordinate system of an imported STEP solid.
Delta compareFiles(const QString& input,int beforeId,const QString& candidate,int afterId,
                   double toleranceMm,bool local=false);
Delta compareParts(const Assembly&,const Build&,int beforeId,int afterId,
                   double toleranceMm,bool local=false);
// A report (.json, .csv), a colored scene (.glb), or one named region (.step, .stp, .glb).
QString exportRevision(const Delta&,const QString& path,const QString& region={});
}
