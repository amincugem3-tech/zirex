#include "Kernel.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Trsf.hxx>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
template<class Fn>
auto checked(Fn fn) {
    try {
        return fn();
    } catch (const Standard_Failure& e) {
        const auto text=e.GetMessageString();
        throw std::runtime_error(std::string("Assembly geometry failed. ")+
                                 (text ? text : "Check the selected parts."));
    }
}

const TopoDS_Shape& shapeOf(const Geometry& g) {
    if (!g.valid || !g.solid || g.solid->shape.IsNull() || g.solids<1 ||
        g.faces<1 || g.triangles.empty())
        throw std::runtime_error("Select a valid solid part.");
    return g.solid->shape;
}

gp_Trsf transform(const Pose& pose) {
    const auto& m=pose.rotation;
    const auto [x,y,z]=pose.origin;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
        throw std::runtime_error("Position must have three finite coordinates.");
    // gp_Trsf::SetValues orthogonalizes its input. Refuse scales, shear and
    // reflections before conversion so the mesh and solid retain their volumes.
    for (int i=0;i<3;++i) {
        for (int j=0;j<=i;++j) {
            double dot=0.;
            for (int k=0;k<3;++k) dot+=m[3*i+k]*m[3*j+k];
            if (!std::isfinite(dot) || std::abs(dot-(i==j ? 1. : 0.))>1.e-9)
                throw std::runtime_error("Placement requires orthonormal rotation axes.");
        }
    }
    const double det=m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])
                    +m[2]*(m[3]*m[7]-m[4]*m[6]);
    if (det<=0.) throw std::runtime_error("A placement cannot mirror a part.");
    gp_Trsf tr;
    tr.SetValues(m[0],m[1],m[2],x,m[3],m[4],m[5],y,m[6],m[7],m[8],z);
    tr.SetScaleFactor(1.);
    return tr;
}

void bounds(const Bnd_Box& box, Geometry& g) {
    if (box.IsVoid() || box.IsOpen()) throw std::runtime_error("Unbounded assembly.");
    box.Get(g.low.x,g.low.y,g.low.z,g.high.x,g.high.y,g.high.z);
}

template<class Op>
TopoDS_Shape evaluate(const TopoDS_Shape& a,const TopoDS_Shape& b) {
    Op op;
    TopTools_ListOfShape objects, tools;
    objects.Append(a);
    tools.Append(b);
    op.SetArguments(objects);
    op.SetTools(tools);
    op.SetNonDestructive(true);
    op.Build();
    if (!op.IsDone() || op.HasErrors() || op.Shape().IsNull())
        throw std::runtime_error("Solid operation failed. Check the two parts and their placement.");
    return op.Shape();
}
} // namespace

Geometry placed(const Geometry& g, const Pose& pose) {
    return checked([&]{
        const auto& shape=shapeOf(g);
        const auto tr=transform(pose);
        auto moved=shape.Moved(TopLoc_Location(tr));
        Bnd_Box box;
        BRepBndLib::AddOptimal(moved,box,false,false);
        Geometry result=g;
        bounds(box,result);
        result.solid=std::make_shared<Solid>(Solid{moved,g.solid->passage});
        // Only rigid transforms are legal here. Reuse connectivity, face ids,
        // edge tessellation and physical properties without another mesh pass.
        auto point=[&](Vec& v){tr.Transforms(v.x,v.y,v.z);};
        const auto& rotation=tr.HVectorialPart();
        for (auto& t:result.triangles) {
            point(t.a); point(t.b); point(t.c);
            const gp_XYZ n=rotation*gp_XYZ(t.normal.x,t.normal.y,t.normal.z);
            t.normal={n.X(),n.Y(),n.Z()};
        }
        for (auto& edge:result.edges) for (auto& v:edge) point(v);
        return result;
    });
}

Geometry compound(const std::vector<const Geometry*>& parts) {
    return checked([&]{
        if (parts.empty()) throw std::runtime_error("Add a part to the assembly first.");
        std::size_t triangles=0, edges=0;
        for (const auto* part:parts) {
            if (!part) throw std::runtime_error("Missing assembly component.");
            shapeOf(*part);
            triangles+=part->triangles.size();
            edges+=part->edges.size();
            if (triangles>1'000'000)
                throw std::runtime_error("Assembly exceeds the one million triangle display limit.");
        }
        Geometry result;
        result.triangles.reserve(triangles);
        result.edges.reserve(edges);
        TopoDS_Compound group;
        BRep_Builder builder;
        builder.MakeCompound(group);
        Bnd_Box box;
        for (const auto* part:parts) {
            builder.Add(group,part->solid->shape);
            box.Add(gp_Pnt(part->low.x,part->low.y,part->low.z));
            box.Add(gp_Pnt(part->high.x,part->high.y,part->high.z));
            for (auto triangle:part->triangles) {
                triangle.face+=result.faces;
                result.triangles.push_back(triangle);
            }
            result.edges.insert(result.edges.end(),part->edges.begin(),part->edges.end());
            result.faces+=part->faces;
            result.solids+=part->solids;
            // Keep component totals. A compound is a collection, not a union.
            result.volume+=part->volume;
            result.area+=part->area;
        }
        bounds(box,result);
        result.solid=std::make_shared<Solid>(Solid{group});
        result.valid=true;
        return result;
    });
}

Contact inspectPair(const Geometry& a,const Geometry& b) {
    return checked([&]{
        const auto& first=shapeOf(a);
        const auto& second=shapeOf(b);
        // Bounding boxes can rule out overlap, never confirm it. In particular
        // a shaft can be entirely inside the bounds of a sleeve with a gap.
        if (a.low.x<b.high.x && b.low.x<a.high.x && a.low.y<b.high.y &&
            b.low.y<a.high.y && a.low.z<b.high.z && b.low.z<a.high.z &&
            !insidePassage(*a.solid,b) && !insidePassage(*b.solid,a)) {
            const auto occupied=evaluate<BRepAlgoAPI_Common>(first,second);
            if (TopExp_Explorer(occupied,TopAbs_SOLID).More()) {
                if (!BRepCheck_Analyzer(occupied).IsValid())
                    throw std::runtime_error("The interference volume could not be verified.");
                GProp_GProps props;
                BRepGProp::VolumeProperties(occupied,props,1.e-8,true);
                const double overlap=props.Mass();
                if (!std::isfinite(overlap) || overlap<=0.)
                    throw std::runtime_error("Interference returned an invalid volume.");
                return Contact{overlap,0.};
            }
        }
        // Any possible volumetric containment has been checked above.
        // On non-overlapping solids the true minimum is attained on their
        // boundaries, including cavity shells. Avoid a second point-in-solid
        // classification on the same pair in the distance solver.
        auto boundary=[](const TopoDS_Shape& s){
            TopoDS_Compound result;BRep_Builder builder;
            builder.MakeCompound(result);
            for(TopExp_Explorer it(s,TopAbs_SHELL);it.More();it.Next())builder.Add(result,it.Current());
            return result;
        };
        BRepExtrema_DistShapeShape gap(boundary(first),boundary(second));
        if (!gap.IsDone() || gap.NbSolution()==0 || !std::isfinite(gap.Value()) || gap.Value()<0.)
            throw std::runtime_error("Minimum distance could not be determined.");
        return Contact{0.,gap.Value()};
    });
}

Geometry booleanResult(const Geometry& a,const Geometry& b,const std::string& operation) {
    return checked([&]{
        const auto& first=shapeOf(a);
        const auto& second=shapeOf(b);
        if (insidePassage(*a.solid,b) || insidePassage(*b.solid,a)) {
            if (operation=="cut") return a;
            if (operation=="fuse") return compound({&a,&b});
            if (operation=="common")
                throw std::runtime_error("The operation leaves no solid. Check the selected parts.");
        }
        TopoDS_Shape out;
        if (operation=="cut") out=evaluate<BRepAlgoAPI_Cut>(first,second);
        else if (operation=="fuse") out=evaluate<BRepAlgoAPI_Fuse>(first,second);
        else if (operation=="common") out=evaluate<BRepAlgoAPI_Common>(first,second);
        else throw std::runtime_error("Choose cut, fuse or common.");
        if (!TopExp_Explorer(out,TopAbs_SOLID).More())
            throw std::runtime_error("The operation leaves no solid. Check the selected parts.");
        return measureShape(out);
    });
}
} // namespace zx
