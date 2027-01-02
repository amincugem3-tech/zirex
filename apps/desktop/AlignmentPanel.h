#pragma once

#include "TransformPanel.h"
#include "adapters/Alignment.h"
#include <QSet>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QToolButton;
class QButtonGroup;

namespace zx {
class AlignmentDiagram;
class AlignmentPanel final : public TransformPanel {
public:
    AlignmentPanel();
    void start(const Assembly&,const Build&,int) override;
    void setHiddenParts(QSet<int> values){hidden=std::move(values);}
    bool pick(int index);
    int reference() const;
    bool hasAxes() const;
    void toggleAxis(int);
    void readFields() override;
    Component candidate(const Assembly&,const Build&,int) const override;
    void handles(Viewport&,const Assembly&,const Build&,const Build&,int) const override;
    void result(Vec,const QString& error={}) override;
    bool modified() const override;
    bool dragging() const override;
    QString status() const override;
private:
    struct Row {
        QToolButton* axis;
        QButtonGroup *from,*to;
        QWidget* details;
        QDoubleSpinBox* gap;
        QLabel* shift;
    };
    struct Bounds { Vec lo,hi; };
    std::array<Row,3> rows{};
    std::vector<Bounds> bounds;
    QSet<int> hidden;
    QComboBox* target;
    QLabel *source,*feedback,*distance;
    AlignmentDiagram* diagram;
    QWidget* controls;
    QPushButton* apply;
    int selected=-1;
    bool updating=false,automatic=true,valid=false;
    Vec origin{},displacement{};
    void preset(int mode);
    void updateRows();
    Alignment rules() const;
};
}
