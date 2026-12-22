#include "Agent.h"
#include "adapters/Pattern.h"
#include <stdexcept>

namespace zx::ai {
namespace {
Json bounded(Json field,double lo,double hi) {
    field["minimum"]=lo;
    field["maximum"]=hi;
    return field;
}

Json pattern(Context& ctx,const Json& args) {
    for(auto key:{"input","output"})
        if(!args[key].toString().endsWith(".zasm",Qt::CaseInsensitive))
            throw std::runtime_error("Use .zasm for both pattern files.");

    Pattern p;
    p.circular=args["mode"]=="circular";
    p.children=args["children"].toBool(true);
    p.columns=args["columns"].toInt();
    p.rows=args["rows"].toInt(p.rows);
    if(p.circular){
        if(args.contains("dx")||args.contains("dy")||args.contains("dz"))
            throw std::runtime_error("Omit grid spacing for circular patterns.");
        p.cx=args["cx"].toDouble();
        p.cy=args["cy"].toDouble();
        p.angle=args["angle"].toDouble(360./p.columns);
    }else{
        if(args.contains("cx")||args.contains("cy")||args.contains("angle"))
            throw std::runtime_error("Omit rotation parameters for grid patterns.");
        p.dx=args["dx"].toDouble(p.dx);
        p.dy=args["dy"].toDouble(p.dy);
        p.dz=args["dz"].toDouble(p.dz);
    }

    auto a=loadAssembly(ctx.input(args["input"].toString()));
    auto model=rebuild(a);
    auto result=patterned(a,args["id"].toInt()-1,p,model);
    auto after=rebuild(result,&model);
    saveAssembly(result,ctx.output(args["output"].toString()));
    const int copies=p.columns*p.rows-1;
    const int added=int(result.parts.size()-a.parts.size());
    const int first=int(a.parts.size())+1;
    QJsonArray roots;
    for(int i=0;i<copies;++i)roots.append(first+i*(added/copies));
    return {{"mode",args["mode"]},{"sourceId",args["id"]},{"newRootIds",roots},
            {"instances",copies+1},{"added",added},{"parts",int(result.parts.size())},
            {"massG",after.mass}};
}
} // namespace

void addPattern(Registry& r) {
    auto length=[](QString text){return bounded(num(text),-1.e6,1.e6);};
    r.add("zerix_pattern","Append editable copies of a component and optionally its descendants. Original retained. "
          "World-space grid or rotation around a vertical axis. Counts include the original. Maximum 96 parts. "
          "Use zerix_scan afterwards to check interference.",
          object({{"input",str("Source workspace .zasm.")},{"output",str("New workspace .zasm.")},
                  {"id",bounded(integer("Source component ID, starting at 1."),1,96)},
                  {"mode",str("Use grid for rows or lines.",{"grid","circular"})},
                  {"children",boolean("Copy the whole descendant branch. Default true.")},
                  {"columns",bounded(integer("Column count, or total number of circular instances."),1,96)},
                  {"rows",bounded(integer("Grid rows, default 1. Must be 1 for circular."),1,96)},
                  {"dx",length("Grid X increment per column, mm. Default 40.")},
                  {"dy",length("Grid Y increment per row, mm. Default 40.")},
                  {"dz",length("Grid Z increment per column, mm. Default 0.")},
                  {"cx",length("Circular axis X coordinate, mm. Default 0.")},
                  {"cy",length("Circular axis Y coordinate, mm. Default 0.")},
                  {"angle",bounded(num("Rotation step, degrees. Default 360 divided by columns."),-360,360)}},
                 {"input","output","id","mode","columns"}),true,pattern);
}
} // namespace zx::ai
