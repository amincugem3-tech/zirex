#pragma once

#include "adapters/Assembly.h"
#include "adapters/Exchange.h"
#include "adapters/sqlite/Project.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>
#include <stdexcept>

namespace zx::ai {
struct ScenePart {
    Body body;
    QString name;
    unsigned rgb;
    int id;
};

// View and studio share the same world transforms, part colours and visibility.
// All paths here have already passed the agent's workspace checks.
inline std::vector<ScenePart> sceneParts(const QString& path,const QJsonObject& options) {
    const auto ext=QFileInfo(path).suffix().toLower();
    const auto isolate=options.value("isolate").toInt();
    const auto highlight=options.value("highlight").toInt();
    const auto mm=options.value("explodeMm").toDouble();
    if(mm<0 || mm>1000 || !std::isfinite(mm))throw std::runtime_error("Choose an explosion distance from 0 to 1000 mm.");
    const auto color=options.value("color").toString();
    if(options.contains("color") && !QRegularExpression("^[A-Fa-f0-9]{6}$").match(color).hasMatch())
        throw std::runtime_error("Color must have six hexadecimal digits, e.g. 357D9A.");
    auto finish=[&](unsigned rgb){return color.isEmpty()?rgb:color.toUInt(nullptr,16);};
    if(ext!="zasm") {
        if(isolate || highlight || mm!=0)
            throw std::runtime_error("Use component selection and explosion with an assembly.");
        Geometry g;
        if(ext=="zirex")g=build(loadProject(nativePath(path)).part());
        else if(ext=="step" || ext=="stp")g=readStep(nativePath(path));
        else throw std::runtime_error("Choose a .zasm, .zirex, .step or .stp model.");
        return {{std::make_shared<Geometry>(std::move(g)),"Zerix part",finish(0x4274aa),1}};
    }
    const auto a=loadAssembly(path);
    const int count=int(a.parts.size());
    if(isolate<0 || isolate>count || highlight<0 || highlight>count || (isolate && highlight && isolate!=highlight))
        throw std::runtime_error("Select an existing, visible component by its one-based ID.");
    auto b=rebuild(a);
    auto separated=mm?exploded(b,mm):std::vector<Geometry>{};
    std::vector<ScenePart> result;
    for(int i=0;i<count;++i) {
        if(isolate && i+1!=isolate)continue;
        Body g=mm?std::make_shared<Geometry>(std::move(separated[i])):b.world[i];
        result.push_back({std::move(g),a.parts[i].name,finish(a.parts[i].rgb),i+1});
    }
    return result;
}
}
