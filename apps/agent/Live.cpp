#include "Agent.h"
#include "adapters/Assembly.h"
#include "adapters/LiveChannel.h"
#include <QFile>
#include <stdexcept>

namespace zx::ai {
namespace {
constexpr int maxAssembly=24*1024*1024;

Json assemblyName(QString description){
    Json s=str(description);
    s["maxLength"]=160;
    s["pattern"]="^.+[.][zZ][aA][sS][mM]$";
    return s;
}
Json bounded(QString description,int low,int high){
    Json s=integer(description);
    s["minimum"]=low;
    s["maximum"]=high;
    return s;
}

QString proposalBytes(Context& c,const QString& input){
    const auto path=c.input(input);
    QFile file(path);
    if(!file.open(QFile::ReadOnly)||file.size()<=0||file.size()>maxAssembly)
        throw std::runtime_error("Live proposals require a .zasm file of at most 24 MiB.");
    // Reject invalid geometry in the isolated worker before sending the
    // proposal to the interactive process. Keep the original file bytes.
    rebuild(loadAssembly(path));
    const auto data=file.read(maxAssembly+1);
    if(data.isEmpty()||data.size()!=file.size()||data.size()>maxAssembly)
        throw std::runtime_error("Cannot read the complete proposal.");
    return QString::fromLatin1(data.toBase64());
}

void stageSnapshot(const QString& target,const QString& encoded){
    if(encoded.isEmpty()||encoded.size()>maxAssembly/3*4)
        throw std::runtime_error("Expected a live assembly snapshot up to 24 MiB.");
    const auto data=QByteArray::fromBase64(encoded.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    QFile file(target);
    if(data.isEmpty()||data.size()>maxAssembly||!file.open(QFile::WriteOnly|QFile::NewOnly)||
       file.write(data)!=data.size()||!file.flush())
        throw std::runtime_error("Could not stage the live assembly snapshot.");
    file.close();
    loadAssembly(target);
}

Handler bridge(const QString& tool,Effect effect){
    return [tool,effect](Context& c,Json args){
        if(c.live.isEmpty()||(c.readOnly&&effect!=Effect::Read))
            throw std::runtime_error("Live operation unavailable in this session.");
        // File paths belong to the agent. The desktop receives only the
        // workspace binding and, for proposals, a copy of the input bytes.
        const auto input=args.take("input").toString();
        const auto output=args.take("output").toString();
        args.remove("expectedSha256");
        Json request{{"tool",tool},{"workspace",c.workspace},{"args",args}};
        QString target;
        if(tool=="zerix_live_propose")request["assembly"]=proposalBytes(c,input);
        if(tool=="zerix_live_snapshot")target=c.output(output);
        Json reply;
        try{
            reply=zx::liveCall(c.live,request);
        }catch(const std::exception& error){
            if(effect==Effect::View||effect==Effect::Edit)
                throw std::runtime_error("No desktop acknowledgement. The change may have completed. "
                                         "Check the live session and zerix_live_state before retrying.");
            throw std::runtime_error(std::string("Live request failed. ")+error.what());
        }
        if(!reply["ok"].toBool())
            throw std::runtime_error(reply["error"].toString("The desktop rejected this operation.").left(2048).toStdString());
        auto assembly=reply.take("assembly");
        if(!target.isEmpty())stageSnapshot(target,assembly.toString());
        return reply;
    };
}
}

void addLive(Registry& r){
    auto add=[&](QString name,QString description,Json schema,Effect effect){
        r.add(name,description,schema,effect,bridge(name,effect));
    };
    Json revision=str("Exact revision returned by zerix_live_state. Refresh and re-evaluate after a conflict.");
    revision["minLength"]=1;
    revision["maxLength"]=256;
    revision["pattern"]="\\S";
    add("zerix_live_state","Read the shared desktop assembly, named dimensions, selected component, revision and session permissions.",
        object(),Effect::Read);
    add("zerix_live_image","Capture the shared CAD viewport as a PNG. Returns an MCP image or base64 in local JSON.",
        object(),Effect::Read);
    add("zerix_live_snapshot","Save the shared assembly at a specific revision to a new .zasm file, up to 24 MiB. Edit that file to prepare a proposal.",
        object({{"revision",revision},{"output",assemblyName("New workspace .zasm filename.")}},
               {"revision","output"}),Effect::Publish);
    add("zerix_live_view","Change the shared desktop view or selection without editing assembly geometry. Use zerix_live_image to see the result.",
        object({{"revision",revision},{"id",bounded("Select this one-based component ID.",1,96)},
                {"camera",str("Standard view.",{"Iso","Front","Right","Top","Back","Bottom","Left"})},
                {"isolate",boolean("Show only the selected component.")},{"fit",boolean("Fit visible geometry.")},
                {"dimensions",boolean("Display dimensions.")},{"wire",boolean("Display wireframe.")},
                {"explode",bounded("Explode spacing in mm. Zero restores the assembly.",0,60)}},
               {"revision"}),Effect::View);
    add("zerix_live_propose","Send a workspace assembly for desktop review. Default is review only. Use apply:true only with direct-edit permission and a user request. Check state after interruptions.",
        object({{"revision",revision},{"input",assemblyName("Workspace .zasm filename, up to 24 MiB.")},
                {"apply",boolean("Apply directly to the shared assembly instead of requesting review. Default false.")}},
               {"revision","input"}),Effect::Edit);
    add("zerix_live_history","Undo or redo one shared desktop assembly change. Requires direct-edit permission. Check state before retrying.",
        object({{"revision",revision},{"action",str("History operation.",{"undo","redo"})}},
               {"revision","action"}),Effect::Edit);
}
}
