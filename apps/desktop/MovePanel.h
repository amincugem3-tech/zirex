#pragma once

#include "adapters/Translation.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace zx {

// A transaction owns its displacement, never the document or its undo stack.
// The coordinates are relative to the unmodified selection at tool entry.
class MovePanel final : public QWidget {
public:
    MovePanel();
    void start(const Assembly&,const Build&,int index);
    bool world() const;
    Vec delta() const;
    bool modified() const;
    bool dragging() const {return axis>=0;}
    int activeAxis() const {return axis;}
    void result(Vec worldOrigin,const QString& error={});
    void begin(int);
    void drag(double displacement);
    void release(bool keep);
    void readFields();
    void resetValues();
    std::function<void()> onPreview,onApply,onCancel;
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
