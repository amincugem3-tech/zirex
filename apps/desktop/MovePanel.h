#pragma once

#include "adapters/Translation.h"
#include "TransformPanel.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace zx {

// A transaction owns its displacement, never the document or its undo stack.
// The coordinates are relative to the unmodified selection at tool entry.
class MovePanel final : public TransformPanel {
public:
    MovePanel();
    void start(const Assembly&,const Build&,int index) override;
    bool world() const;
    Vec delta() const;
    bool modified() const override;
    bool dragging() const override {return axis>=0;}
    int activeAxis() const {return axis;}
    void result(Vec worldOrigin,const QString& error={}) override;
    void begin(int) override;
    void drag(double displacement) override;
    void release(bool keep) override;
    void readFields() override;
    void resetValues();
    Component candidate(const Assembly&,const Build&,int) const override;
    void handles(Viewport&,const Assembly&,const Build&,const Build&,int) const override;
    QString status() const override;
private:
    void reframe();
    void values(Vec);
    std::array<Vec,3> parentAxes{};
    std::array<QDoubleSpinBox*,3> coordinates{};
    QComboBox *space,*snap;
    QPushButton *apply;
    QLabel *part,*distance,*scope,*feedback;
    std::array<QLabel*,3> position{};
    int axis=-1;
    double initial=0;
};
}
