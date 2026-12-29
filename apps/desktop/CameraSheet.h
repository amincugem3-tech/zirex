#pragma once
#include "Viewport.h"
#include <QImage>

namespace zx {
struct CameraEntry {
    int slot;
    QString label;
    Viewport::CameraPose pose;
};
QImage makeCameraSheet(const Viewport& view,const QString& title,const QString& scope,
                       const std::vector<CameraEntry>& entries);
}
