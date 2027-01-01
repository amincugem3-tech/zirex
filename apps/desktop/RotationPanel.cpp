#include "RotationPanel.h"
#include "Viewport.h"
#include "branding.h"
#include "adapters/Rotation.h"
#include <QtWidgets>
#include <numbers>

namespace zx {
namespace {
QColor tint(int axis){
    static constexpr const char* onDark[]={"#ff7981","#5cdd9e","#60b1ff"};
    static constexpr const char* onLight[]={"#b62f42","#067049","#1865b4"};
    return QColor((art::isDark()?onDark:onLight)[axis]);
}
QLabel* caption(QString value,QString style={}){
    auto label=new QLabel(value);label->setTextFormat(Qt::PlainText);
    label->setObjectName(style);return label;
}
}

// Independent of the camera, the dial can also rotate a part whose pivot
// happens to be outside the current view. Positive angles go counterclockwise.
class AngleDial final : public QWidget {
    static constexpr double rad=std::numbers::pi/180.;
    int axis=2;
    double angle=0,last=0,accumulated=0;
    bool engaged=false;
    QPointF center()const{return QRectF(rect()).center();}
    void moveTo(QPointF p){
        auto v=p-center();
        if(QPointF::dotProduct(v,v)<36.)return;
        const auto next=std::atan2(-v.y(),v.x())/rad;
        accumulated+=std::remainder(next-last,360.);last=next;
        onDrag(accumulated);
    }
    void finish(bool accept){if(engaged){engaged=false;onEnd(accept);}}
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::RightButton){finish(false);return;}
        if(e->button()!=Qt::LeftButton||engaged)return;
        const auto v=e->position()-center();
        if(std::hypot(v.x(),v.y())<6)return;
        setFocus();engaged=true;accumulated=0;last=std::atan2(-v.y(),v.x())/rad;
        onBegin(axis);
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(engaged)moveTo(e->position());}
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(engaged&&e->button()==Qt::LeftButton){moveTo(e->position());finish(true);}
    }
    bool event(QEvent* e)override{
        if(engaged){
            if(e->type()==QEvent::WindowDeactivate||e->type()==QEvent::UngrabMouse)finish(false);
            if(e->type()==QEvent::ShortcutOverride){e->accept();return true;}
            if(e->type()==QEvent::KeyPress){
                if(static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape)finish(false);
                return true;
            }
        }
        return QWidget::event(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=art::isDark();
        const auto color=tint(axis);
        p.translate(center());
        p.setPen(QPen(dark?QColor("#414958"):QColor("#c5d7df"),1));
        p.setBrush(dark?QColor("#1b1f26"):QColor("#ffffff"));p.drawEllipse(QPointF(),49,49);
        p.setBrush(Qt::NoBrush);
        for(int i=0;i<72;++i){
            p.setPen(i%9==0?color:(dark?QColor("#647181"):QColor("#9aabba")));
            p.drawLine(QPointF(0,-46),QPointF(0,i%9==0?-38:i%3==0?-41:-44));p.rotate(5.);
        }
        const auto reduced=std::fmod(angle,360.);
        p.setPen(QPen(color,3,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(QRectF(-34,-34,68,68),0,qRound(reduced*16));
        p.setBrush(color);p.drawEllipse(QPointF(34*std::cos(rad*reduced),-34*std::sin(rad*reduced)),3.8,3.8);
        auto font=p.font();font.setPixelSize(12);font.setBold(true);p.setFont(font);
        p.drawText(QRectF(-23,-12,46,24),Qt::AlignCenter,QString("XYZ").mid(axis,1));
    }
public:
    std::function<void(int)> onBegin;
    std::function<void(double)> onDrag;
    std::function<void(bool)> onEnd;
    AngleDial(){
        setFixedSize(102,102);setFocusPolicy(Qt::ClickFocus);setCursor(Qt::OpenHandCursor);
        setToolTip("Drag around the dial to rotate. Esc cancels the current drag.");
        setAccessibleName("Rotation dial");
    }
    void display(int i,double value){axis=i;angle=value;update();}
};

RotationPanel::RotationPanel(){
    setObjectName("panel");setMinimumWidth(265);
    auto outer=new QVBoxLayout(this);outer->setContentsMargins(12,9,12,12);outer->setSpacing(7);
    auto head=new QHBoxLayout;
    auto glyph=caption("");glyph->setPixmap(art::icon("rotate").pixmap(19,19));
    head->addWidget(glyph);head->addWidget(caption("Rotate component","heading"));head->addStretch();
    auto close=new QToolButton;close->setText("×");close->setToolTip("Cancel rotation   Esc");
    head->addWidget(close);outer->addLayout(head);
    part=caption("","accent");part->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    outer->addWidget(part);
    auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    auto body=new QWidget;body->setObjectName("sidebody");scroll->setWidget(body);outer->addWidget(scroll,1);
    auto fields=new QVBoxLayout(body);fields->setSpacing(8);fields->setContentsMargins(0,2,5,0);
    auto grid=new QGridLayout;fields->addLayout(grid);
    space=new QComboBox;space->setObjectName("rotationFrame");
    space->addItems({"World","Parent","Local"});
    space->setToolTip("Axes are measured in the original pose before rotation.");
    pivot=new QComboBox;pivot->setObjectName("rotationPivot");pivot->addItems({"Attachment","Center","Origin"});
    pivot->setToolTip("Rotate about the connection, the center of the world bounds, or the part origin.");
    grid->addWidget(caption("AXES","section"),0,0);grid->addWidget(caption("PIVOT","section"),0,1);
    grid->addWidget(space,1,0);grid->addWidget(pivot,1,1);
    grid->setColumnStretch(0,4);grid->setColumnStretch(1,5);
    axes=new QButtonGroup(this);
    auto axisRow=new QHBoxLayout;axisRow->setSpacing(4);fields->addLayout(axisRow);
    for(int i=0;i<3;++i){
        const auto color=tint(i).name();
        auto axis=new QPushButton(QString("XYZ").mid(i,1));axis->setCheckable(true);
        axis->setStyleSheet(QString("QPushButton{color:%1;font-weight:700;min-height:22px;} QPushButton:checked{border:1px solid %1;background:rgba(%2,%3,%4,42);}").arg(color).arg(tint(i).red()).arg(tint(i).green()).arg(tint(i).blue()));
        axes->addButton(axis,i);axisRow->addWidget(axis);
    }
    axes->button(2)->setChecked(true);
    auto scale=new QHBoxLayout;scale->setSpacing(8);fields->addLayout(scale);
    dial=new AngleDial;scale->addWidget(dial);
    auto values=new QVBoxLayout;values->setSpacing(3);scale->addLayout(values,1);
    angle=new QDoubleSpinBox;angle->setObjectName("rotationDegrees");angle->setAccessibleName("Angle in degrees");
    angle->setRange(-1.e6,1.e6);angle->setDecimals(5);angle->setLocale(QLocale::c());
    angle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);angle->setMinimumWidth(88);
    snap=new QComboBox;snap->setObjectName("rotationSnap");snap->addItem("Off",0.);
    for(double step:{1.,5.,10.,15.,30.,45.,90.})snap->addItem(QString::number(step)+"°",step);
    snap->setToolTip("Apply this angle increment when dragging a ring or the dial.");
    values->addWidget(caption("ANGLE    /    °","section"));values->addWidget(angle);
    values->addWidget(caption("DRAG SNAP","section"));values->addWidget(snap);
    auto presets=new QHBoxLayout;presets->setSpacing(4);
    for(int n:{-90,-45,45,90}){
        auto item=new QPushButton((n<0?QString("−"):QString("+"))+QString::number(std::abs(n))+"°");
        item->setToolTip("Add this angle to the preview");presets->addWidget(item);
        connect(item,&QPushButton::clicked,this,[this,n]{angle->setValue(angle->value()+n);});
    }
    fields->addLayout(presets);
    auto controls=new QHBoxLayout;fields->addLayout(controls);
    auto flip=new QPushButton("Flip direction"),reset=new QPushButton("Reset");
    controls->addWidget(flip);controls->addWidget(reset);
    connect(flip,&QPushButton::clicked,this,[this]{angle->setValue(-angle->value());});
    connect(reset,&QPushButton::clicked,this,[this]{angle->setValue(0);});
    fields->addSpacing(4);fields->addWidget(caption("WORLD ORIGIN    /    mm","section"));
    coordinates=caption("","muted");coordinates->setWordWrap(true);fields->addWidget(coordinates);
    fields->addStretch();
    feedback=caption("","note");feedback->setWordWrap(true);outer->addWidget(feedback);
    auto row=new QHBoxLayout;auto cancel=new QPushButton("Cancel");apply=new QPushButton("Apply rotation");
    apply->setObjectName("primary");apply->setToolTip("Commit as one edit   Enter");
    row->addWidget(cancel);row->addWidget(apply,1);outer->addLayout(row);
    connect(close,&QToolButton::clicked,this,[this]{onCancel();});
    connect(cancel,&QPushButton::clicked,this,[this]{onCancel();});
    connect(apply,&QPushButton::clicked,this,[this]{onApply();});
    auto update=[this]{updateDial();onPreview();};
    connect(axes,&QButtonGroup::idClicked,this,update);
    connect(angle,&QDoubleSpinBox::valueChanged,this,update);
    connect(space,&QComboBox::currentIndexChanged,this,update);
    connect(pivot,&QComboBox::currentIndexChanged,this,update);
    dial->onBegin=[this](int i){begin(i);};
    dial->onDrag=[this](double n){drag(n);};
    dial->onEnd=[this](bool keep){release(keep);onPreview();};
}
void RotationPanel::start(const Assembly& data,const Build&,int index){
    pressed=-1;
    part->setText(QString("%1    /    %2").arg(index+1,2,10,QChar('0')).arg(data.parts.at(index).name));
    part->setToolTip(part->text());
    const QSignalBlocker a(angle),s(space),p(pivot);
    space->setCurrentIndex(0);pivot->setCurrentIndex(0);
    angle->setValue(0);axes->button(2)->setChecked(true);updateDial();
}
void RotationPanel::updateDial(){dial->display(axes->checkedId(),angle->value());}
void RotationPanel::selectAxis(int index){if(!dragging())axes->button(index)->click();}
void RotationPanel::readFields(){angle->interpretText();}
bool RotationPanel::modified()const{return std::remainder(angle->value(),360.)!=0.;}
void RotationPanel::begin(int index){
    previousAxis=axes->checkedId();previousAngle=angle->value();pressed=index;
    axes->button(index)->setChecked(true);
    if(index!=previousAxis)angle->setValue(0);
    updateDial();onPreview();
}
void RotationPanel::drag(double change){
    if(pressed<0||!std::isfinite(change))return;
    const double step=snap->currentData().toDouble();
    if(step>0)change=std::round(change/step)*step;
    angle->setValue((previousAxis==pressed?previousAngle:0.)+change);
}
void RotationPanel::release(bool keep){
    if(pressed<0)return;
    pressed=-1;
    if(!keep){
        QSignalBlocker b(angle);angle->setValue(previousAngle);axes->button(previousAxis)->setChecked(true);
    }
    updateDial();
}
Component RotationPanel::candidate(const Assembly& doc,const Build& built,int index)const{
    return rotatedComponent(doc,built,index,space->currentText().toLower(),pivot->currentText().toLower(),
                            axes->checkedId(),angle->value());
}
void RotationPanel::handles(Viewport& view,const Assembly& doc,const Build& initial,const Build&,int index)const{
    const auto center=rotationPivot(doc,initial,index,pivot->currentText().toLower());
    const auto basis=rotationAxes(doc,initial,index,space->currentText().toLower());
    view.setRotationGizmo(center,basis,axes->checkedId(),angle->value());
}
void RotationPanel::result(Vec v,const QString& error){
    coordinates->setText(error.isEmpty()?QString("X   %1       Y   %2       Z   %3")
        .arg(v.x,0,'f',3).arg(v.y,0,'f',3).arg(v.z,0,'f',3):"—");
    apply->setEnabled(!dragging()&&modified()&&error.isEmpty());
    const QString style=error.isEmpty()?"note":"error";
    if(feedback->objectName()!=style){
        feedback->setObjectName(style);feedback->style()->unpolish(feedback);feedback->style()->polish(feedback);
    }
    feedback->setText(!error.isEmpty()?error:dragging()?"Release to preview. Right-click to cancel this drag.":
        "Drag a ring or use the dial. Enter applies one axis. Esc cancels.");
}
QString RotationPanel::status()const{
    return QString("Rotate    /    %1 %2    •    %3°    •    %4 pivot")
        .arg(space->currentText(),QString("XYZ").mid(axes->checkedId(),1))
        .arg(angle->value(),0,'f',3).arg(pivot->currentText());
}
}
