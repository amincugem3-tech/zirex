#include "DraftDemo.h"
#include "Parameters.h"

namespace zx {
Assembly draftDemo() {
    Assembly a;
    a.title="Panel grommet";
    a.parameters={{"bore_d",16,{}},{"panel_gap",5,{}},{"nose_relief",1,{}}};
    auto body=preset(Kind::Lathe);
    body.name="Snap-in cable grommet";
    body.rgb=0x247e8f;
    body.density=1.15;
    auto& f=body.shape;
    // Radius and Z in mm. Opposed lips capture a panel with a 30 mm hole.
    // The annular groove between them is deliberately hidden from both pulls.
    f.points={{10,0},{16,0},{20,1.5},{22,8.5},{22,10},{21,11},{15,11},
              {15,16},{20,16},{21,17},{21,19},{20,20},{15,21},{14,22},
              {13,27},{12,28},{10,28},{8,24},{8,4}};
    f.constraints={{Rule::FixX,17,17,8},{Rule::DeltaY,6,7,5},{Rule::DeltaX,14,13,1},
                   {Rule::Vertical,17,18},{Rule::DeltaX,17,16,2},{Rule::Vertical,16,0},
                   {Rule::FixY,6,6,11},{Rule::FixX,13,13,14}};
    // Vary the gap by translating the complete upper lip and inlet together.
    for(int i=8;i<=17;++i)
        f.constraints.push_back({Rule::DeltaY,7,i,f.points[i].y-f.points[7].y});
    body.bindings={{"constraint.1","bore_d / 2"},{"constraint.2","panel_gap"},
                   {"constraint.3","nose_relief"}};
    a.parts.push_back(body);
    updateParameters(a);
    return a;
}
}
