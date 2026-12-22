#pragma once
#include "Assembly.h"

namespace zx {
// Counts include the source. Grid columns advance by (dx,0,dz), rows
// by (0,dy,0). Circular instances turn about the world Z axis at (cx,cy).
struct Pattern {
    bool circular=false,children=true;
    int columns=2,rows=1;
    double dx=40,dy=40,dz=0,cx=0,cy=0,angle=90;
};

// Copies are independent editable components. The caller rebuilds the result
// before committing it. The optional cached model must belong to input.
Assembly patterned(const Assembly& input,int index,const Pattern& p);
Assembly patterned(const Assembly& input,int index,const Pattern& p,const Build& model);
}
