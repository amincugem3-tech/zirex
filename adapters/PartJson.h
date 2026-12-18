#pragma once
#include "core/Part.h"
#include <QJsonObject>

namespace zx {
inline QJsonObject partJson(const Part& p) {
    return {{"profile", p.profile == Part::Profile::Plate ? "plate" : "cylinder"},
            {"length", p.length}, {"width", p.width}, {"thickness", p.thickness},
            {"fillet", p.fillet}, {"holes", p.holes},
            {"diameter", p.diameter}, {"pitch", p.pitch}};
}
}
