#include "AlignmentPanel.h"
#include "Viewport.h"
#include "branding.h"
#include <QtWidgets>
#include <cmath>

namespace zx {
namespace {
QLabel* caption(const QString& value,const QString& style={}){
    auto label=new QLabel(value);label->setTextFormat(Qt::PlainText);label->setObjectName(style);
    return label;
}
QString number(double v){
    return QLocale::c().toString(std::abs(v)<.0000005?0.:v,'f',3);
}
QString signedValue(double v){
    return (v>=.0005?"+":QString{})+number(v);
}
double coord(Vec value,int axis){return std::array{value.x,value.y,value.z}[axis];}
QString partName(const Assembly& doc,int index){
    return QString("%1    /    %2").arg(index+1,2,10,QChar('0')).arg(doc.parts[index].name);
}
QColor accent(bool target){
    return art::isDark()?(target?QColor("#55d7c2"):QColor("#ffb15c")):
                         (target?QColor("#087866"):QColor("#a85805"));
}
}

// Cross-section of two projected extents. The same scale is used for both
// rows. The dotted ticks indicate the actual planes being matched.
class AlignmentDiagram final : public QWidget {
    int axis=-1;
    double srcLo=0,srcHi=0,refLo=0,refHi=0;
    AlignmentAxis match;
    bool engaged=false;
    double initial=0,startX=0,perPixel=0;
    bool snapped=false;
    void track(double x){
        const double delta=(x-startX)*perPixel;
        onChange(axis,initial+(snapped?std::round(delta):std::round(delta*1000)/1000));
    }
    void finish(bool accept){
        if(!engaged)return;
        if(!accept)onChange(axis,initial);
        engaged=false;setCursor(Qt::SizeHorCursor);onEnd();
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::RightButton){finish(false);return;}
        if(axis<0||engaged||e->button()!=Qt::LeftButton)return;
        // Freeze the millimetres per pixel at press time so moving a limit
        // cannot change the sensitivity midway through the same drag.
        const auto span=std::max(srcHi,refHi)-std::min(srcLo,refLo);
        perPixel=std::max(.001,span/std::max(1,width()-69));
        if(e->modifiers().testFlag(Qt::ShiftModifier))perPixel*=.1;
        snapped=e->modifiers().testFlag(Qt::ControlModifier);
        initial=match.gap;startX=e->position().x();engaged=true;
        setFocus();setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(engaged)track(e->position().x());
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(engaged&&e->button()==Qt::LeftButton){track(e->position().x());finish(true);}
    }
    bool event(QEvent* e) override {
        if(engaged){
            if(e->type()==QEvent::UngrabMouse||e->type()==QEvent::WindowDeactivate)finish(false);
            if(e->type()==QEvent::ShortcutOverride){e->accept();return true;}
            if(e->type()==QEvent::KeyPress){
                if(static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape)finish(false);
                return true;
            }
        }
        return QWidget::event(e);
    }
public:
    std::function<void(int,double)> onChange;
    std::function<void()> onEnd;
    bool dragging()const{return engaged;}
    int shownAxis()const{return axis;}
    AlignmentDiagram(){
        setFixedHeight(87);setAccessibleName("Drag to change the signed gap");setObjectName("alignDiagram");
        setToolTip("Drag left or right. Start with Ctrl for 1 mm steps or Shift for fine control.");
        setFocusPolicy(Qt::ClickFocus);setCursor(Qt::SizeHorCursor);
    }
    void display(int axisIndex,Vec lo,Vec hi,Vec refLow,Vec refHigh,Vec delta,AlignmentAxis rule){
        axis=axisIndex;match=rule;
        if(axis>=0){
            srcLo=coord(lo,axis)+coord(delta,axis);srcHi=coord(hi,axis)+coord(delta,axis);
            refLo=coord(refLow,axis);refHi=coord(refHigh,axis);
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=art::isDark();
        p.setBrush(dark?QColor("#1b2027"):QColor("#edf3f8"));
        p.setPen(dark?QColor("#3a434e"):QColor("#ccd6e1"));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),5,5);
        const QColor muted=dark?QColor("#a5b5c8"):QColor("#495c71");
        p.setPen(muted);
        if(axis<0){p.drawText(rect(),Qt::AlignCenter,"Choose two bounding planes");return;}
        auto font=p.font();font.setPixelSize(11);font.setBold(true);p.setFont(font);
        p.drawText(11,18,QString("%1    /    WORLD").arg("XYZ"[axis]));
        p.drawText(QRectF(4,2,width()-15,24),Qt::AlignRight|Qt::AlignVCenter,
                   signedValue(match.gap)+" mm");
        const double a=std::min(srcLo,refLo),b=std::max(srcHi,refHi);
        const auto x=[&](double mm){return 55+(width()-69)*(mm-a)/std::max(1.e-12,b-a);};
        auto extent=[&](bool isRef,double low,double high,double y,int plane){
            QColor color=accent(isRef);p.setPen(color);
            p.drawText(QPointF(11,y+4),isRef?"REF":"PART");
            auto tint=color;tint.setAlpha(48);p.setBrush(tint);
            p.drawRoundedRect(QRectF(x(low),y-5,std::max(1.,x(high)-x(low)),10),2,2);
            const double tick=x(low+(high-low)*plane*.5);
            p.setPen(QPen(color,2));p.drawLine(QPointF(tick,y-9),QPointF(tick,y+9));
            p.setBrush(color);p.drawEllipse(QPointF(tick,y),2.5,2.5);
            return tick;
        };
        const auto from=extent(false,srcLo,srcHi,37,match.source);
        const auto to=extent(true,refLo,refHi,67,match.target);
        p.setPen(QPen(muted,1.,Qt::DashLine));
        p.drawPolyline(QPolygonF{{from,46},{from,52},{to,52},{to,58}});
    }
};

AlignmentPanel::AlignmentPanel(){
    setObjectName("panel");setMinimumWidth(265);
    auto outer=new QVBoxLayout(this);outer->setContentsMargins(12,9,12,12);outer->setSpacing(6);
    auto head=new QHBoxLayout;
    auto icon=caption("");icon->setPixmap(art::icon("align").pixmap(19,19));
    auto close=new QToolButton;close->setText("×");close->setToolTip("Cancel alignment   Esc");
    close->setAccessibleName("Cancel alignment");
    head->addWidget(icon);head->addWidget(caption("Align component","heading"));
    head->addStretch();head->addWidget(close);outer->addLayout(head);
    source=caption("");source->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    source->setStyleSheet("font-weight:600;color:"+accent(false).name());
    outer->addWidget(source);
    auto title=caption("REFERENCE    /    PICK IN VIEW","section");
    title->setStyleSheet("color:"+accent(true).name());outer->addWidget(title);
    target=new QComboBox;target->setObjectName("alignTarget");target->setAccessibleName("Reference component");
    target->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    target->setToolTip("Pick a visible reference in the view or choose it here.");
    outer->addWidget(target);
    auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    controls=new QWidget;controls->setObjectName("sidebody");scroll->setWidget(controls);outer->addWidget(scroll,1);
    auto fields=new QVBoxLayout(controls);fields->setContentsMargins(0,2,4,0);fields->setSpacing(6);
    auto presets=new QHBoxLayout;presets->setSpacing(4);
    const QStringList names={"Facing","Centers","Stack Z"};
    const QStringList tips={"Match the nearest opposing outside planes","Match all three centers",
                            "Set the bottom of the part on the top of the reference"};
    for(int i=0;i<3;++i){
        auto item=new QPushButton(names[i]);item->setToolTip(tips[i]);item->setObjectName("alignPreset"+QString::number(i));
        item->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);presets->addWidget(item,1);
        connect(item,&QPushButton::clicked,this,[this,i]{preset(i);});
    }
    fields->addLayout(presets);
    auto grid=new QGridLayout;grid->setHorizontalSpacing(4);grid->setVerticalSpacing(6);
    grid->setColumnStretch(1,1);grid->setColumnStretch(2,1);
    grid->addWidget(caption("PART","section"),0,1);grid->addWidget(caption("REFERENCE","section"),0,2);
    for(int i=0;i<3;++i){
        auto& row=rows[i];const QString axis=QString("XYZ").mid(i,1);
        row.axis=new QToolButton;row.axis->setCheckable(true);row.axis->setFixedSize(27,28);
        row.axis->setObjectName("align"+axis);row.axis->setText(axis);
        row.axis->setAccessibleName("Enable "+axis+" alignment");
        row.axis->setToolTip("Toggle "+axis+" alignment");
        const QString tone=(art::isDark()?QStringList{"#ff7982","#62d8a0","#69afff"}:
            QStringList{"#ae2830","#15714c","#195bb4"})[i];
        row.axis->setStyleSheet("QToolButton{font-weight:700;color:"+tone+";}");
        grid->addWidget(row.axis,2*i+1,0);
        auto planes=[&,this](bool ref){
            auto group=new QButtonGroup(this);
            auto strip=new QHBoxLayout;strip->setSpacing(1);
            const QStringList positions={"Min","Mid","Max"};
            for(int j=0;j<3;++j){
                auto key=new QToolButton;key->setText(positions[j]);key->setCheckable(true);
                key->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);key->setFixedHeight(28);
                const QString name=(ref?"Reference ":"Part ")+axis+" "+positions[j];
                key->setAccessibleName(name);key->setToolTip(name+" bounding plane");
                key->setObjectName("align"+axis+(ref?"Target":"Source")+QString::number(j));
                auto c=accent(ref);
                key->setStyleSheet("QToolButton{padding:0;font-size:11px;}"
                    "QToolButton:disabled{background:transparent;border:0;}"
                    "QToolButton:checked:enabled{background:rgba("+QString::number(c.red())+","+
                    QString::number(c.green())+","+QString::number(c.blue())+",34);border:1px solid "+
                    c.name()+";color:"+c.name()+";}");
                group->addButton(key,j);strip->addWidget(key,1);
            }
            grid->addLayout(strip,2*i+1,ref?2:1);
            connect(group,&QButtonGroup::idClicked,this,[this,i]{
                automatic=false;rows[i].axis->setChecked(true);updateRows();
            });
            return group;
        };
        row.from=planes(false);row.to=planes(true);
        row.details=new QWidget;auto line=new QHBoxLayout(row.details);line->setContentsMargins(0,0,0,2);line->setSpacing(4);
        row.gap=new QDoubleSpinBox;row.gap->setObjectName("alignGap"+axis);
        row.gap->setAccessibleName(axis+" signed gap in millimetres");
        row.gap->setToolTip("Signed gap in mm = part plane minus reference plane");
        row.gap->setRange(-1.e6,1.e6);row.gap->setDecimals(5);row.gap->setLocale(QLocale::c());
        row.gap->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto flip=new QToolButton;flip->setText("±");flip->setToolTip("Reverse the gap");
        row.shift=caption("","muted");row.shift->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        row.shift->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        line->addWidget(caption("Gap","muted"));line->addWidget(row.gap,3);line->addWidget(flip);line->addWidget(row.shift,2);
        grid->addWidget(row.details,2*i+2,0,1,3);
        connect(flip,&QToolButton::clicked,this,[this,i]{auto gap=rows[i].gap;gap->setValue(-gap->value());});
        connect(row.axis,&QToolButton::clicked,this,[this]{automatic=false;updateRows();});
        connect(row.gap,&QDoubleSpinBox::valueChanged,this,[this]{if(!updating){automatic=false;updateRows();}});
    }
    fields->addLayout(grid);
    diagram=new AlignmentDiagram;fields->addWidget(diagram);
    diagram->onChange=[this](int i,double value){rows[i].gap->setValue(value);};
    diagram->onEnd=[this]{onPreview();};
    auto total=new QHBoxLayout;total->addWidget(caption("Displacement","muted"));total->addStretch();
    distance=caption("","stat");total->addWidget(distance);fields->addLayout(total);fields->addStretch();
    feedback=caption("","note");feedback->setWordWrap(true);outer->addWidget(feedback);
    auto buttons=new QHBoxLayout;auto cancel=new QPushButton("Cancel");apply=new QPushButton("Apply alignment");
    apply->setObjectName("primary");buttons->addWidget(cancel);buttons->addWidget(apply,1);outer->addLayout(buttons);
    connect(close,&QToolButton::clicked,this,[this]{onCancel();});
    connect(cancel,&QPushButton::clicked,this,[this]{onCancel();});
    connect(apply,&QPushButton::clicked,this,[this]{onApply();});
    connect(target,&QComboBox::currentIndexChanged,this,[this]{
        if(updating)return;
        if(reference()>=0&&automatic)preset(0);
        else updateRows();
    });
}

bool AlignmentPanel::dragging()const{return diagram->dragging();}
int AlignmentPanel::reference()const{return target->currentData().toInt();}
bool AlignmentPanel::pick(int index){
    const int row=target->findData(index);
    if(row<=0)return false;
    if(row==target->currentIndex())onPreview();else target->setCurrentIndex(row);
    return true;
}
void AlignmentPanel::start(const Assembly& doc,const Build& build,int index){
    updating=true;selected=index;valid=false;automatic=true;origin=build.poses.at(index).origin;
    bounds.clear();target->clear();target->addItem("Choose a reference…",-1);
    for(int i=0;i<int(doc.parts.size());++i){
        bounds.push_back({build.world[i]->low,build.world[i]->high});
        if(!hidden.contains(i)&&alignmentTarget(doc,index,i))target->addItem(partName(doc,i),i);
    }
    source->setText(partName(doc,index));source->setToolTip(source->text());
    for(auto& row:rows){
        row.axis->setChecked(false);row.from->button(1)->setChecked(true);
        row.to->button(1)->setChecked(true);row.gap->setValue(0);
    }
    updateRows();updating=false;
}
void AlignmentPanel::preset(int mode){
    if(reference()<0)return;
    updating=true;automatic=mode==0;
    const auto a=bounds.at(selected),b=bounds.at(reference());
    // Among separated axes use the smallest positive clearance. If the
    // boxes already overlap, use the shortest way out along a world axis.
    int best=0,from=0;double nearest=std::numeric_limits<double>::infinity();
    bool separated=false;
    for(int i=0;i<3;i++){
        const double before=coord(b.lo,i)-coord(a.hi,i),after=coord(a.lo,i)-coord(b.hi,i);
        const double space=std::max(before,after);
        const bool outside=space>=0;
        if((outside&&!separated)||(outside==separated&&std::abs(space)<nearest)){
            best=i;from=before>=after?2:0;nearest=std::abs(space);separated=outside;
        }
    }
    for(int i=0;i<3;i++){
        auto& row=rows[i];const bool active=mode==1||i==(mode==0?best:2);
        row.axis->setChecked(active);
        const int plane=(!active||mode==1)?1:mode==2?0:from;
        row.from->button(plane)->setChecked(true);row.to->button(2-plane)->setChecked(true);
        row.gap->setValue(0);
    }
    updating=false;updateRows();
}
void AlignmentPanel::toggleAxis(int axis){
    if(reference()>=0&&axis>=0&&axis<3)rows[axis].axis->click();
}
void AlignmentPanel::updateRows(){
    controls->setEnabled(reference()>=0);
    target->setToolTip(reference()<0?"Pick in the viewport or select a reference.":target->currentText());
    for(auto& row:rows){
        const bool active=row.axis->isChecked();
        row.details->setVisible(active);
        for(auto group:{row.from,row.to})
            for(auto button:group->buttons())button->setEnabled(active);
    }
    if(!updating)onPreview();
}
bool AlignmentPanel::hasAxes()const{
    return std::any_of(rows.begin(),rows.end(),[](const Row& r){return r.axis->isChecked();});
}
Alignment AlignmentPanel::rules()const{
    Alignment values{};
    for(int i=0;i<3;++i){
        const auto& row=rows[i];
        if(row.axis->isChecked())values[i]={row.from->checkedId(),row.to->checkedId(),row.gap->value()};
    }
    return values;
}
void AlignmentPanel::readFields(){
    for(auto& row:rows)if(row.axis->isChecked())row.gap->interpretText();
}
Component AlignmentPanel::candidate(const Assembly& doc,const Build& built,int index)const{
    if(reference()<0||!hasAxes())return doc.parts.at(index);
    return alignedComponent(doc,built,index,reference(),rules());
}
void AlignmentPanel::handles(Viewport& view,const Assembly&,const Build& initial,const Build& preview,int index)const{
    if(reference()<0){view.clearAlignmentGuide();return;}
    const auto& sourceBox=*initial.world.at(index);
    const auto& ref=*initial.world.at(reference());
    const auto start=initial.poses.at(index).origin,end=preview.poses.at(index).origin;
    const auto planes=rules();
    std::array<int,3> a,b;
    for(int i=0;i<3;++i){a[i]=planes[i].source;b[i]=planes[i].target;}
    view.setAlignmentGuide(sourceBox.low,sourceBox.high,ref.low,ref.high,a,b,
                           {end.x-start.x,end.y-start.y,end.z-start.z});
}
bool AlignmentPanel::modified()const{
    return valid&&std::hypot(displacement.x,displacement.y,displacement.z)>1.e-9;
}
void AlignmentPanel::result(Vec current,const QString& error){
    displacement={};valid=error.isEmpty()&&reference()>=0&&hasAxes();
    const auto values=rules();
    int display=-1;
    if(valid){
        // Read back the actual world displacement from the rebuilt model.
        displacement={current.x-origin.x,current.y-origin.y,current.z-origin.z};
        if(diagram->hasFocus()&&diagram->shownAxis()>=0&&values[diagram->shownAxis()].source>=0)
            display=diagram->shownAxis();
        for(int i=0;i<3;i++)if(values[i].source>=0){
            if(display<0||rows[i].gap->hasFocus()||rows[i].axis->hasFocus()||
                rows[i].from->checkedButton()->hasFocus()||rows[i].to->checkedButton()->hasFocus())display=i;
        }
    }
    for(int i=0;i<3;i++){
        rows[i].shift->setText(valid?signedValue(coord(displacement,i)):"—");
        rows[i].shift->setToolTip("Shift along "+QString("XYZ").mid(i,1)+" in mm");
    }
    if(display>=0){
        const auto& a=bounds.at(selected);const auto& b=bounds.at(reference());
        diagram->display(display,a.lo,a.hi,b.lo,b.hi,displacement,values[display]);
    }
    diagram->setVisible(valid||dragging());
    distance->setText(valid?number(std::hypot(displacement.x,displacement.y,displacement.z))+" mm":"—");
    apply->setEnabled(modified()&&!dragging());
    const QString style=error.isEmpty()?"note":"error";
    if(feedback->objectName()!=style){
        feedback->setObjectName(style);feedback->style()->unpolish(feedback);feedback->style()->polish(feedback);
    }
    feedback->setText(!error.isEmpty()?error:reference()<0?
        "Pick another component in the view or choose a reference above.":!hasAxes()?
        "Enable X, Y or Z to align a pair of planes.":!modified()?
        "Already aligned. Change the planes or enter a signed gap.":
        dragging()?"Release to preview. Right-click or Esc cancels this drag.":
        "Drag the diagram to set the gap. Ctrl steps by 1 mm. Enter to apply.");
}
QString AlignmentPanel::status()const{
    if(reference()<0)return "Align    •    Pick a stationary reference    •    Esc to cancel";
    if(!hasAxes())return "Align    •    Enable an axis to preview";
    return QString("Align    /    World    •    X  %1    Y  %2    Z  %3    mm")
        .arg(signedValue(displacement.x),signedValue(displacement.y),signedValue(displacement.z));
}
}
