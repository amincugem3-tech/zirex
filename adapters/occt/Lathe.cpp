#include "Kernel.h"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
TopoDS_Shape turnedBody(const std::vector<Vec>& profile,double angle) {
    // A solid cylindrical blank built as a primitive avoids degenerate
    // edges on the axis during later Boolean and clearance operations.
    if (profile.size()==4) {
        const auto [low,high]=std::minmax_element(profile.begin(),profile.end(),
            [](Vec a,Vec b){return a.y<b.y;});
        const auto radius=std::max_element(profile.begin(),profile.end(),
            [](Vec a,Vec b){return a.x<b.x;})->x;
        if (std::all_of(profile.begin(),profile.end(),[&](Vec p){
                return (p.x==0 || p.x==radius) && (p.y==low->y || p.y==high->y);
            })) {
            gp_Ax2 axis(gp_Pnt(0,0,low->y),gp::DZ(),gp::DX());
            return BRepPrimAPI_MakeCylinder(axis,radius,high->y-low->y,angle).Shape();
        }
    }

    BRepBuilderAPI_MakePolygon outline;
    for (Vec p:profile) outline.Add(gp_Pnt(p.x,0,p.y));
    outline.Close();
    if (!outline.IsDone()) throw std::runtime_error("Could not close the lathe profile.");
    // The local plane uses X for radius and Z for axial position.
    BRepBuilderAPI_MakeFace face(gp_Pln(gp::Origin(),gp_Dir(0,-1,0)),outline.Wire(),true);
    if (!face.IsDone()) throw std::runtime_error("Could not create the lathe section.");
    return BRepPrimAPI_MakeRevol(face.Face(),gp::OZ(),angle).Shape();
}
}

Geometry revolveProfile(const std::vector<Vec>& points,double degrees) {
    if (!(degrees>=1 && degrees<=360))
        throw std::runtime_error("Lathe sweep must be between 1 and 360 degrees.");
    const auto profile=validatedProfile(points);
    const auto n=profile.size();
    const double angle=degrees*(std::numbers::pi/180.);
    long double moment=0;
    for (std::size_t i=0;i<n;++i) {
        const Vec a=profile[i],b=profile[(i+1)%n];
        if (a.x<0 || (a.x>0 && a.x<.0001))
            throw std::runtime_error("Draw the lathe profile to the right of the axis. Use X = 0 or X >= 0.0001 mm.");
        if (a.x==0 && b.x!=0 && profile[(i+n-1)%n].x!=0)
            throw std::runtime_error("An isolated point on the axis creates a pinch. Use an edge along X = 0 or leave a bore.");
        // First moment of a CCW polygon about the axis, via integral
        // r² dz / 2. A separate volume check catches lost internal voids.
        const long double r=a.x,s=b.x;
        moment+=(r*r+r*s+s*s)*(b.y-a.y)/6;
    }
    try {
        auto body=measureShape(turnedBody(profile,angle));
        const double expected=double(moment*angle);
        if (body.solids!=1 || expected<=0 ||
            std::abs(body.volume-expected)>1e-8+1e-6*expected)
            throw std::runtime_error("Could not verify the volume of the revolved solid.");
        return body;
    } catch (const Standard_Failure& e) {
        throw std::runtime_error(std::string("Lathe construction failed. ")+
            (e.GetMessageString()?e.GetMessageString():"Adjust the sketch or sweep."));
    }
}
}
