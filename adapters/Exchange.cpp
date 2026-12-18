#include "Exchange.h"
#include "Drawing.h"
#include "OpenScad.h"
#include "ThreeMF.h"
#include "Gltf.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <stdexcept>

namespace zx {
void configureResources() {
#ifdef _WIN32
    const auto root=QCoreApplication::applicationDirPath()+"/resources/";
    auto setDir=[&](const char* key,const QString& path) {
        if (QDir(root+path).exists()) qputenv(key,QDir::toNativeSeparators(root+path).toLocal8Bit());
    };
    setDir("CSF_STEPDefaults","XSTEPResource");
    setDir("CSF_IGESDefaults","XSTEPResource");
    setDir("CSF_XSMessage","XSMessage");
    setDir("CSF_SHMessage","SHMessage");
#endif
}
std::filesystem::path nativePath(const QString& path) {
#ifdef _WIN32
    return path.toStdWString();
#else
    return path.toStdString();
#endif
}
void exportFile(const QString& path,const Geometry& g,const Part* part,unsigned rgb,bool dimensioned) {
    auto ext=QFileInfo(path).suffix().toLower();
    const auto out=nativePath(path);
    if (!g.valid) throw std::runtime_error("No valid solid to export.");
    if (dimensioned && ext!="svg") throw std::runtime_error("A drawing sheet requires an SVG file.");
    if (ext=="step" || ext=="stp") writeStep(g,out);
    else if (ext=="stl") writeStl(g,out);
    else if (ext=="3mf") write3mf(g,out);
    else if (ext=="glb") writeGlb(g,out,rgb);
    else if (ext=="svg" || ext=="dxf" || ext=="scad") {
        if (!part) throw std::runtime_error("This export requires a native sketch.");
        if (ext=="scad") writeScad(*part,out);
        else writeDrawing(*part,out,dimensioned);
    } else throw std::runtime_error("Unsupported output format.");
}
}
