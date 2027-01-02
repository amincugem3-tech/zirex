#pragma once

#include "ports/Geometry.h"
#include <QColor>
#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <functional>
#include <memory>

namespace zx {

// The camera, display mesh, face selection and measurements are transient.
// All design and STEP data remain owned by the document.
class Viewport final : public QWidget {
public:
    explicit Viewport(QWidget* parent = nullptr);
    ~Viewport() override;
    // Fit a hidden, newly laid out viewport. Only draw() is worker-safe.
    // Call install() on the GUI thread after joining, before showing it.
    struct InitialFrame { std::function<void()> draw, install; };
    InitialFrame prepareInitialFrame();
    void setGeometryData(std::shared_ptr<const Geometry> g, bool fit = true);
    void fitAll();
    void orient(QString name);
    // Pan is measured in logical pixels at the saved viewport's scale.
    // Keep a reference span so a resize preserves the focal point.
    struct CameraPose {
        double azimuth, elevation, zoom;
        QPointF pan;
        double span;
        bool perspective;
        QString orientation;
    };
    CameraPose cameraPose() const;
    // Render with the current materials and clipping, without moving the editor.
    struct Shot { CameraPose pose; QSize size; };
    std::vector<QImage> renderShots(const std::vector<Shot>& shots) const;
    void restoreCamera(const CameraPose&, bool animated);
    bool cameraMoving() const;
    // Studio styling is per-viewport. Inspection windows stay on the
    // neutral diagnostic renderer and continue to use their own colour maps.
    void setStudio(bool);
    void setStudioLighting(bool);
    void setOverlays(bool);
    void setAnimating(bool);
    void setGrid(bool);
    void setWireframe(bool);
    void setPartVisible(bool);
    void setPreview(bool);
    void setMeasure(bool);
    void setColor(QColor);
    // Analysis witness is drawn through the solid and never affects picking.
    void setWitness(Vec from,Vec to);
    void clearWitness();
    // Call after setGeometryData. Faces are one-based, colours use face - 1.
    void setFaceColors(const std::vector<QColor>&);
    // Per-triangle analysis colours preserve the original pickable B-rep face IDs.
    void setFacetColors(std::vector<QColor>);
    void setHighlight(int firstFace,int lastFace);
    // Keep coordinates <= the plane unless reversed. Pass -1 to restore all.
    void setSection(int axis,double fraction,bool reverse=false);
    void setSelected(bool);
    void setDimensions(bool);
    void setPerspective(bool);

    // Transform handles are screen overlays. Replacing geometry without fitting
    // keeps the same camera frame while the handles are active.
    void setMoveGizmo(Vec worldCenter,std::array<Vec,3> worldUnitAxes,int activeAxis=-1);
    void setRotationGizmo(Vec worldPivot,std::array<Vec,3> worldUnitAxes,int activeAxis,double degrees);
    QPointF rotationHandle(int axis) const; // Logical pixels on the ring, null when unavailable.
    // World bounds before displacement. Per-axis planes: off, min, middle, max = -1, 0, 1, 2.
    void setAlignmentGuide(Vec sourceLow,Vec sourceHigh,Vec targetLow,Vec targetHigh,
                           std::array<int,3> sourcePlanes,std::array<int,3> targetPlanes,Vec delta);
    QPointF alignmentTargetPoint() const; // Projected bounds center, not a face pick.
    void clearAlignmentGuide();
    void clearMoveGizmo(); // Clears the active transform overlay.
    QPointF moveHandle(int axis) const; // Logical pixels, null for a hidden or end-on axis.
    std::function<bool(int)> onMoveBegin; // X, Y, Z are 0, 1, 2.
    std::function<void(double)> onMoveDrag; // Signed mm or degrees from the original press.
    std::function<void(bool)> onMoveEnd; // Left release accepts, Escape/right press cancels.

    std::function<void(QString)> onStatus;
    std::function<void(int)> onPick; // One-based, zero means background.

protected:
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    struct State;
    std::unique_ptr<State> d;
    QVariantAnimation flight;
    void cancelCameraMove();
    void endMove(bool accept);
    void moveTo(QPointF pixel);
    void refresh();
    void pick(QPointF);
    void zoomAt(QPointF, double);
};
} // namespace zx
