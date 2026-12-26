#pragma once
#include "core/SketchSolver.h"
#include <QMap>
#include <QString>
class QWidget;

namespace zx {
// Points are local XY in millimetres. Closure is implicit.
// Formula links use zero-based constraint indices and remain fixed during editing.
// The caller's model is updated only when the dialog is accepted.
bool editSketch(QWidget* parent, std::vector<Vec>& points, std::vector<Constraint>& rules, bool lathe=false,
                const QMap<int,QString>& links={});
void testSketchPad();
void screenshotSketchPad(const QString& path);
}
