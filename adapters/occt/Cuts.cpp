#include "Kernel.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>

namespace zx {
namespace {
constexpr double pi=std::numbers::pi_v<double>;

void check(bool valid,const std::string& reason){
    if(!valid)throw std::runtime_error(reason);
}

bool validKey(const std::string& key){
    auto initial=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    return !key.empty()&&key.size()<=32&&initial(key.front())&&
        std::all_of(key.begin()+1,key.end(),[&](char c){return initial(c)||(c>='0'&&c<='9');});
}

TopoDS_Shape cutter(const CutFeature& cut,const Geometry& blank){
    // Depth is relative to the original stock. Earlier pockets may already
    // have lowered the surface at this location. Overshoot all through caps.
    const double top=blank.high.z;
    check(cut.depth==0||cut.depth<top-blank.low.z,"Blind depth must be less than the stock thickness.");
    const double z=cut.depth==0?blank.low.z-1:top-cut.depth;
    const double height=top+1-z;
    const double angle=cut.angle*pi/180.;
    gp_Ax2 frame(gp_Pnt(cut.x,cut.y,z),gp::DZ(),gp_Dir(std::cos(angle),std::sin(angle),0));
    const double radius=cut.width/2;
    if(cut.kind==CutKind::Hole)return BRepPrimAPI_MakeCylinder(frame,radius,height).Shape();
    auto point=[&](double x,double y){
        return frame.Location().Translated(gp_Vec(frame.XDirection())*x+gp_Vec(frame.YDirection())*y);
    };
    if(cut.kind==CutKind::Pocket){
        frame.SetLocation(point(-cut.length/2,-radius));
        return BRepPrimAPI_MakeBox(frame,cut.length,cut.width,height).Shape();
    }

    // One closed profile with exact semicircular ends preserves the two
    // tangent sides and avoids fusing three intersecting tool solids.
    const double h=(cut.length-cut.width)/2;
    BRepBuilderAPI_MakeWire wire;
    auto arc=[&](double x,const gp_Dir& start){
        const gp_Circ circle(gp_Ax2(point(x,0),gp::DZ(),start),radius);
        return BRepBuilderAPI_MakeEdge(circle,0.,pi).Edge();
    };
    wire.Add(BRepBuilderAPI_MakeEdge(point(-h,-radius),point(h,-radius)).Edge());
    wire.Add(arc(h,frame.YDirection().Reversed()));
    wire.Add(BRepBuilderAPI_MakeEdge(point(h,radius),point(-h,radius)).Edge());
    wire.Add(arc(-h,frame.YDirection()));
    check(wire.IsDone(),"Could not construct the slot outline.");
    BRepBuilderAPI_MakeFace face(gp_Pln(frame),wire.Wire(),true);
    check(face.IsDone(),"Could not construct the slot face.");
    return BRepPrimAPI_MakePrism(face.Face(),gp_Vec(0,0,height)).Shape();
}

TopoDS_Shape subtract(const TopoDS_Shape& stock,const TopoDS_Shape& tool){
    TopTools_ListOfShape objects,tools;
    objects.Append(stock);tools.Append(tool);
    BRepAlgoAPI_Cut op;
    op.SetArguments(objects);op.SetTools(tools);
    op.SetNonDestructive(true);
    op.Build();
    check(op.IsDone()&&!op.HasErrors()&&!op.Shape().IsNull(),"Failed to subtract the tool.");
    return op.Shape();
}

// Inspect every history step. Only the final body needs a preview mesh.
double checkedVolume(const TopoDS_Shape& shape){
    TopExp_Explorer solid(shape,TopAbs_SOLID);
    check(solid.More(),"Cut would remove the entire body.");
    solid.Next();
    check(!solid.More(),"Cut would split the body into separate solids.");
    check(!TopExp_Explorer(shape,TopAbs_FACE,TopAbs_SOLID).More(),"Loose faces after cutting.");
    for(TopExp_Explorer shell(shape,TopAbs_SHELL);shell.More();shell.Next())
        check(BRep_Tool::IsClosed(shell.Current()),"Cut created an open shell.");
    check(BRepCheck_Analyzer(shape).IsValid(),"Cut created an invalid body.");
    GProp_GProps props;
    BRepGProp::VolumeProperties(shape,props,1.e-8,true);
    check(std::isfinite(props.Mass())&&props.Mass()>0,"Invalid remaining volume.");
    return props.Mass();
}
} // namespace

void validateCuts(const std::vector<CutFeature>& cuts){
    check(cuts.size()<=32,"Use at most 32 machining features per part.");
    std::set<std::string> keys;
    auto size=[](double n){return n>=.1&&n<=10000.;};
    for(size_t i=0;i<cuts.size();++i){
        const auto& c=cuts[i];
        check(validKey(c.key),"Cut "+std::to_string(i+1)+" needs a key of 1–32 ASCII letters, digits or underscores, starting with a letter or underscore.");
        const auto label="Cut '"+c.key+"' — ";
        check(keys.insert(c.key).second,label+"Duplicate key.");
        check(c.kind==CutKind::Hole||c.kind==CutKind::Pocket||c.kind==CutKind::Slot,label+"Unknown tool.");
        check(std::abs(c.x)<=10000&&std::abs(c.y)<=10000,label+"Center must be within ±10000 mm.");
        check(size(c.width)&&size(c.length),label+"Width and length must be 0.1 to 10000 mm.");
        check(c.depth==0||size(c.depth),label+"Use 0 for through or a depth of 0.1 to 10000 mm.");
        check(std::abs(c.angle)<=360,label+"Rotation must be within ±360 degrees.");
        check(c.kind!=CutKind::Hole||c.angle==0,label+"A circular hole has no rotation.");
        check(c.kind!=CutKind::Slot||c.length>c.width,label+"Overall slot length must exceed its width.");
    }
}

Geometry mill(const Geometry& blank,const std::vector<CutFeature>& cuts){
    validateCuts(cuts);
    check(blank.valid&&blank.solids==1&&blank.solid&&!blank.solid->shape.IsNull(),
          "Machining needs a single solid blank.");
    if(std::none_of(cuts.begin(),cuts.end(),[](const auto& c){return !c.suppressed;}))return blank;
    std::string key;
    try{
        // Boolean operations can reuse unchanged faces. Copy topology before
        // meshing so an existing shared blank keeps its original triangulation.
        auto body=BRepBuilderAPI_Copy(blank.solid->shape).Shape();
        double volume=blank.volume;
        for(const auto& c:cuts){
            if(c.suppressed)continue;
            key=c.key;
            body=subtract(body,cutter(c,blank));
            const double remaining=checkedVolume(body);
            const double tolerance=std::max(1.e-9,16*std::numeric_limits<double>::epsilon()*volume);
            check(volume-remaining>tolerance,"No measurable material removed. Check position, depth and order.");
            volume=remaining;
        }
        return measureShape(body);
    }catch(const Standard_Failure& e){
        throw std::runtime_error("Machining '"+key+"' failed. "+
                                 (e.GetMessageString()?e.GetMessageString():"Adjust the cut dimensions."));
    }catch(const std::runtime_error& e){
        throw std::runtime_error("Machining '"+key+"' failed. "+e.what());
    }
}
}
