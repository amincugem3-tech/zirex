#pragma once
#include "core/SketchSolver.h"
class QWidget;
class QString;

namespace zx {
// Points are local XY in millimetres. Closure is implicit.
// The caller's model is updated only when the dialog is accepted.
bool editSketch(QWidget* parent, std::vector<Vec>& points, std::vector<Constraint>& rules, bool lathe=false);
void testSketchPad();
void screenshotSketchPad(const QString& path);
}
