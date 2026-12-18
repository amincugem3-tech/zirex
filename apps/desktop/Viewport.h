#pragma once

#include "ports/Geometry.h"
#include <QColor>
#include <QWidget>
#include <functional>
#include <memory>

namespace zx {

// The camera, display mesh, face selection and measurements are transient.
// All design and STEP data remain owned by the document.
class Viewport final : public QWidget {
public:
    explicit Viewport(QWidget* parent = nullptr);
    ~Viewport() override;
    void setGeometryData(std::shared_ptr<const Geometry> g, bool fit = true);
    void fitAll();
    void orient(QString name);
    void setGrid(bool);
    void setWireframe(bool);
    void setPartVisible(bool);
    void setPreview(bool);
    void setMeasure(bool);
    void setColor(QColor);
    void setSelected(bool);
    void setDimensions(bool);
    void setPerspective(bool);

    std::function<void(QString)> onStatus;
    std::function<void(int)> onPick; // One-based, zero means background.

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    struct State;
    std::unique_ptr<State> d;
    void refresh();
    void pick(QPointF);
    void zoomAt(QPointF, double);
};
} // namespace zx
