#pragma once
#include "ports/Geometry.h"
class QWidget;

namespace zx {
// Points are local XY in millimetres. Closure is implicit.
// The caller's model is updated only when the dialog is accepted.
bool editSketch(QWidget* parent, std::vector<Vec>& points);
void testSketchPad();
}
