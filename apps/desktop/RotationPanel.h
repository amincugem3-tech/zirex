#pragma once
#include "TransformPanel.h"
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QButtonGroup;
class QPushButton;

namespace zx {
class AngleDial;
class RotationPanel final : public TransformPanel {
public:
    RotationPanel();
    void start(const Assembly&,const Build&,int) override;
    void result(Vec,const QString& error={}) override;
    void begin(int axis) override;
    void drag(double degrees) override;
    void release(bool keep) override;
    void readFields() override;
    bool modified()const override;
    bool dragging()const override{return pressed>=0;}
    Component candidate(const Assembly&,const Build&,int)const override;
    void handles(Viewport&,const Assembly&,const Build&,const Build&,int)const override;
    QString status()const override;
    void selectAxis(int index);
private:
    void updateDial();
    QComboBox *space,*pivot,*snap;
    QButtonGroup* axes;
    QDoubleSpinBox* angle;
    QPushButton* apply;
    QLabel *part,*feedback,*coordinates;
    AngleDial* dial;
    int pressed=-1,previousAxis=2;
    double previousAngle=0;
};
}
