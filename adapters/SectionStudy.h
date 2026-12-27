#pragma once
#include "Section.h"

namespace zx {
// STEP and single-part files are treated as one component in their original coordinates.
Assembly sectionSource(const QString& path);
QJsonObject sectionResult(const Section& s,bool contours);
QJsonObject sectionStudy(const Assembly& a,const Build& b,const QString& axis,int id,int samples);
void exportSection(const Section& s,const QString& path);
void exportSectionStudy(const QJsonObject& report,const QString& path);
}
