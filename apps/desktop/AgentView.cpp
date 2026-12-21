#include "AgentView.h"
#include "Viewport.h"
#include "apps/agent/Scene.h"
#include <QFile>
#include <QImage>
#include <QJsonDocument>

namespace zx {
// One-shot software viewport, using the same mesh and clipping as the desktop.
// Paint directly into a fixed pixel buffer, with no window or modal dialogs.
void agentView(const QStringList& args) {
    if(args.size()!=4)throw std::runtime_error("Missing view parameters.");
    const auto options=QJsonDocument::fromJson(args[3].toUtf8());
    if(!options.isObject())throw std::runtime_error("Invalid view parameters.");
    const auto p=options.object();
    const int w=p.value("width").toInt(1200),h=p.value("height").toInt(900);
    if(w<320 || h<240 || w>2048 || h>2048)throw std::runtime_error("Invalid viewport size.");
    auto parts=ai::sceneParts(args[1],p);
    std::vector<const Geometry*> list;
    std::vector<QColor> colors;
    int first=0,last=0;
    for(auto& part:parts) {
        list.push_back(part.body.get());
        const int offset=int(colors.size());
        colors.insert(colors.end(),part.body->faces,QColor::fromRgb(part.rgb));
        if(part.id==p.value("highlight").toInt()){
            first=offset+1;last=int(colors.size());
        }
    }
    Viewport view;
    view.resize(w,h);
    view.setGeometryData(std::make_shared<Geometry>(compound(list)));
    view.setFaceColors(colors);
    view.setHighlight(first,last);
    view.setGrid(p.value("grid").toBool(true));
    view.setWireframe(p.value("wire").toBool());
    view.setDimensions(p.value("dimensions").toBool());
    view.setPerspective(p.value("perspective").toBool());
    if(p.contains("section")) {
        const auto axis=QStringList{"x","y","z"}.indexOf(p.value("section").toString());
        view.setSection(int(axis),p.value("fraction").toDouble(.5),p.value("flip").toBool());
    }
    auto camera=p.value("camera").toString("iso");
    if(camera.isEmpty())throw std::runtime_error("Invalid camera.");
    camera[0]=camera.at(0).toUpper();
    view.orient(camera);
    QImage image(w,h,QImage::Format_RGB32);
    if(image.isNull())throw std::runtime_error("Cannot allocate the requested view.");
    view.render(&image);
    QFile file(args[2]);
    if(QFileInfo(args[2]).suffix().toLower()!="png" || !file.open(QFile::WriteOnly|QFile::NewOnly))
        throw std::runtime_error("Choose a new viewport PNG file.");
    if(!image.save(&file,"PNG") || !file.flush()) {
        file.remove();
        throw std::runtime_error("Could not write viewport image.");
    }
}
}
