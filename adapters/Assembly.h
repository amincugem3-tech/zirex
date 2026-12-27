#pragma once
#include "ports/Mechanics.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>
#include <memory>

namespace zx {
using Body = std::shared_ptr<const Geometry>;
struct Parameter {
    QString name;
    double value=0; // mm, literal or evaluated expression
    QString expression;
    bool operator==(const Parameter&) const = default;
};
struct Binding {
    QString field,expression;
    bool operator==(const Binding&) const = default;
};
struct Component {
    QString name;
    Feature shape;
    Vec offset, angles; // XYZ translation in the parent frame; Rz Ry Rx, degrees
    int parent=-1; // earlier component, -1=world
    int mate=0; // 0 origin, 1 stacked on parent's top, 2 bolt circle, 3 fixed anchors, 4 hinge, 5 slider
    int hole=0;
    QString target="Top",source="Bottom",axis="Z";
    int sourceHole=0;
    double travel=0,lower=0,upper=90;
    unsigned rgb=0x638db0;
    double density=2.70;
    QByteArray step;
    std::vector<Binding> bindings;
};
struct Assembly {
    QString title="Untitled assembly";
    std::vector<Component> parts;
    std::vector<Parameter> parameters;
};
struct Build {
    std::vector<Body> local, world;
    std::vector<QByteArray> keys;
    std::vector<Pose> poses;
    double mass=0;
};
QStringList kinds();
Component preset(Kind kind);
Assembly driveDemo();
Assembly flangeDemo();
Assembly bearingDemo();
Assembly bracketDemo();
Assembly stageDemo();
Assembly ductDemo();
Assembly sheetDemo();
QJsonArray bendRows(const Feature& f);
void readBends(Feature& f,const QJsonValue& rows);
QJsonObject sheetReport(const Component& part);
void exportSheet(const Component& part,const QString& path);
inline bool isProfile(Kind kind){return kind==Kind::Sketch||kind==Kind::Lathe;}
QString ruleName(Rule rule);
void driveDimension(Feature& shape, int index, double value);
Component embedStep(const QString& path);
Component fromProject(const QString& path);
Assembly loadAssembly(const QString& path);
void saveAssembly(const Assembly& a,const QString& path);
Build rebuild(const Assembly& a,const Build* previous=nullptr);
Vec worldAnchor(const Assembly& a,const Build& b,int index,const QString& point,int hole,Vec offset);
Geometry merged(const Build& b);
std::vector<Geometry> exploded(const Build& b,double mm);
QJsonObject assemblyStats(const Assembly& a,const Build& b);
void outputAssembly(const Assembly& a,const Build& b,const QString& path);
QString pairState(Contact c);
QJsonObject assemblyCli(const QStringList& args);
}
