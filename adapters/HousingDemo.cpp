#include "HousingDemo.h"
#include "Parameters.h"

namespace zx {
Assembly housingDemo() {
    Assembly a;
    a.title="Sensor housing";
    a.parameters={{"wall",2,{}},{"bore_d",48,{}},{"floor_mm",9,{}}};
    auto body=preset(Kind::Lathe);
    body.name="Flanged sensor housing";
    body.rgb=0x35778a;
    body.density=2.70;
    auto& f=body.shape;
    // Radius and Z in mm. A closed floor supports the sensor. The external
    // recess between the flange and upper collar leaves a thin cylindrical wall.
    f.points={{0,0},{40,0},{42,2},{42,8},{40,10},{34,10},{32,12},{32,19},
              {30,21},{29,21},{29,26},{26,29},{26,49},{29,52},{29,59},
              {31,59},{32,60},{32,64},{31,65},{29,65},{29,71},{28,72},
              {25,72},{24,71},{24,11},{22,9},{0,9}};
    // The recess radius follows the bore. Both transitions retain their 45°
    // slope when wall or bore_d changes. Keep the inlet and seat chamfers.
    f.constraints={{Rule::DeltaX,23,11,2},{Rule::FixX,23,23,24},{Rule::FixY,25,25,9},
                   {Rule::DeltaY,10,11,3},{Rule::DeltaY,12,13,3},
                   {Rule::Vertical,11,12},{Rule::Vertical,23,24},
                   {Rule::DeltaX,23,22,1},{Rule::DeltaX,25,24,2},
                   {Rule::DeltaY,25,24,2},{Rule::Horizontal,25,26},
                   {Rule::FixY,10,10,26},{Rule::FixY,13,13,52}};
    body.bindings={{"constraint.1","wall"},{"constraint.2","bore_d / 2"},
                   {"constraint.3","floor_mm"},{"constraint.4","29 - bore_d / 2 - wall"},
                   {"constraint.5","29 - bore_d / 2 - wall"}};
    a.parts.push_back(body);
    updateParameters(a);
    return a;
}
}
