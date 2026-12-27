#include "Kernel.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
constexpr double radians=std::numbers::pi_v<double>/180;
void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}
bool validLength(double length) {return length>=.1 && length<=10000;}

// Only consecutive edges may touch. Check the actual arcs and straight edges
// rather than a tessellation, so a flange grazing a bend is also rejected.
void checkOutline(const std::vector<TopoDS_Edge>& edges) {
    constexpr double clearance=1e-6;
    std::vector<Bnd_Box> boxes(edges.size());
    for (size_t i=0;i<edges.size();++i) {
        BRepBndLib::AddOptimal(edges[i],boxes[i],false,false);
        boxes[i].Enlarge(clearance);
        for (size_t j=0;j+1<i;++j) {
            if ((j==0 && i+1==edges.size()) || boxes[i].IsOut(boxes[j])) continue;
            BRepExtrema_DistShapeShape distance(edges[i],edges[j]);
            check(distance.IsDone() && distance.Value()>clearance,
                  "Sheet folds touch or intersect. Adjust the angles, lengths or radii.");
        }
    }
}
} // namespace

SheetPlan sheetPlan(const Feature& f) {
    check(f.kind==Kind::Sheet && f.cuts.empty(),"Choose a sheet metal part without cuts.");
    check(validLength(f.length) && validLength(f.width),
          "Starting length and sheet width must each be 0.1 to 10000 mm.");
    check(f.height>=.1 && f.height<=100,"Sheet thickness must be 0.1 to 100 mm.");
    check(f.kFactor>=0 && f.kFactor<=.5,"K-factor must be between 0 and 0.5.");
    check(!f.bends.empty() && f.bends.size()<=12,"Provide 1 to 12 sheet bends.");

    SheetPlan plan;
    plan.midLength=plan.flatLength=f.length;
    for (const auto& b:f.bends) {
        const double degrees=std::abs(b.angle);
        check(degrees>=1 && degrees<=175,"Each bend must turn 1 to 175 degrees in either direction.");
        check(b.radius>=.1 && b.radius<=1000,"Inside bend radius must be 0.1 to 1000 mm.");
        check(validLength(b.length),"Straight length after each bend must be 0.1 to 10000 mm.");
        const double allowance=degrees*radians*(b.radius+f.kFactor*f.height);
        const double start=plan.flatLength;
        plan.stations.push_back({start,start+allowance/2,start+allowance,allowance});
        plan.flatLength=start+allowance+b.length;
        plan.midLength+=degrees*radians*(b.radius+f.height/2)+b.length;
    }
    check(plan.flatLength<=100000,"Flat sheet length may not exceed 100000 mm.");
    return plan;
}

TopoDS_Shape sheetShape(const Feature& f) {
    sheetPlan(f);
    // Walk the mid-thickness tangent in XZ. The two sides of each turn
    // are concentric circular arcs. A change to K only affects development.
    const double half=f.height/2;
    const gp_Pnt origin(0,-f.width/2,0);
    gp_Pnt point=origin;
    gp_Vec normal(0,0,1);
    double heading=0;
    std::vector<TopoDS_Edge> lower,upper;
    auto straight=[&](double length) {
        const gp_Pnt end=point.Translated(gp_Vec(std::cos(heading),0,std::sin(heading))*length);
        lower.push_back(BRepBuilderAPI_MakeEdge(point.Translated(-normal*half),end.Translated(-normal*half)));
        upper.push_back(BRepBuilderAPI_MakeEdge(point.Translated(normal*half),end.Translated(normal*half)));
        point=end;
    };

    straight(f.length);
    for (const auto& b:f.bends) {
        const double sign=b.angle>0 ? 1 : -1;
        const double mid=b.radius+half;
        const gp_Pnt center=point.Translated(normal*(sign*mid));
        const gp_Ax2 axes(center,gp_Dir(0,-sign,0),gp_Dir(normal*(-sign)));
        const double turn=b.angle*radians;
        lower.push_back(BRepBuilderAPI_MakeEdge(gp_Circ(axes,mid+sign*half),0.,std::abs(turn)));
        upper.push_back(BRepBuilderAPI_MakeEdge(gp_Circ(axes,mid-sign*half),0.,std::abs(turn)));
        heading+=turn;
        normal=gp_Vec(-std::sin(heading),0,std::cos(heading));
        point=center.Translated(normal*(-sign*mid));
        straight(b.length);
    }
    // Complete a single counterclockwise wire in XZ, including both end caps.
    lower.push_back(BRepBuilderAPI_MakeEdge(point.Translated(-normal*half),point.Translated(normal*half)));
    for (auto it=upper.rbegin();it!=upper.rend();++it) {
        it->Reverse();
        lower.push_back(*it);
    }
    lower.push_back(BRepBuilderAPI_MakeEdge(origin.Translated({0,0,half}),origin.Translated({0,0,-half})));
    checkOutline(lower);
    BRepBuilderAPI_MakeWire wire;
    for (const auto& edge:lower) {
        wire.Add(edge);
        check(wire.IsDone(),"Could not connect the sheet profile.");
    }
    BRepBuilderAPI_MakeFace face(gp_Pln(origin,gp_Dir(0,-1,0)),wire.Wire(),true);
    check(face.IsDone(),"Could not close the sheet profile.");
    return BRepPrimAPI_MakePrism(face.Face(),gp_Vec(0,f.width,0)).Shape();
}
}
