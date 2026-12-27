#pragma once
#include "Assembly.h"

namespace zx {
// World-aligned right-handed frame. The section normal is the named axis.
// X -> (Y,Z), Y -> (Z,X), Z -> (X,Y). All lengths are in millimetres.
struct SectionEdge {
    enum Type { Line, Arc, Circle, Polyline } type=Line;
    std::vector<Vec> points; // ordered UV samples incl. both endpoints, z=0
    Vec center; // UV for arcs and circles
    double radius=0, start=0, sweep=0; // angles in degrees, signed sweep
};
struct SectionLoop {
    bool hole=false;
    std::vector<SectionEdge> edges;
};
struct SectionPart {
    int id=0; // one based
    QString name;
    unsigned rgb=0;
    int regions=0;
    double area=0,perimeter=0;
    Vec center; // UV centroid
    double iuu=0,ivv=0,iuv=0; // centroidal integral v^2, u^2, u*v, mm^4
    std::vector<SectionLoop> loops;
};
struct Section {
    QString axis,uAxis,vAxis;
    double offset=0;
    std::vector<SectionPart> parts; // only nonempty parts
    double area=0,perimeter=0;
    Vec center; // UV centroid, zero when empty
    double iuu=0,ivv=0,iuv=0;
    double iMin=0,iMax=0; // principal area moments
    int selected=0; // zero means all components
};
Section sectionAt(const Assembly& a,const Build& b,const QString& axis,double offset,int id=0);
std::pair<double,double> sectionRange(const Build& b,const QString& axis,int id=0);
QJsonObject sectionJson(const Section& s);
void writeSectionDxf(const Section& s,const QString& path);
void writeSectionSvg(const Section& s,const QString& path);
void writeSectionCsv(const Section& s,const QString& path);
}
