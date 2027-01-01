#include "MovePanel.h"
#include "branding.h"
#include "Viewport.h"
#include <QtWidgets>
#include <cmath>

namespace zx {
namespace {
QLabel* label(QString title,QString style={}){
    auto item=new QLabel(title);
    item->setObjectName(style);item->setTextFormat(Qt::PlainText);
    return item;
}
QLabel* axisLabel(int index){
    static constexpr const char* dark[]={"#ff7982","#62d8a0","#69afff"};
    static constexpr const char* light[]={"#ae2830","#15714c","#195bb4"};
    auto item=label(QString("XYZ").mid(index,1));
    item->setFixedWidth(20);item->setAlignment(Qt::AlignCenter);
    item->setStyleSheet(QString("font-weight:700;color:%1;").arg((art::isDark()?dark:light)[index]));
    return item;
}
}

MovePanel::MovePanel(){
    setObjectName("panel");setMinimumWidth(265);
    auto outer=new QVBoxLayout(this);outer->setContentsMargins(12,9,12,12);outer->setSpacing(7);
    auto head=new QHBoxLayout;
    auto icon=label("");icon->setPixmap(art::icon("axes").pixmap(19,19));head->addWidget(icon);
    head->addWidget(label("Move component","heading"));head->addStretch();
    auto close=new QToolButton;close->setText("×");close->setToolTip("Cancel move   Esc");
    close->setAccessibleName("Cancel move");head->addWidget(close);outer->addLayout(head);
    part=label("","accent");part->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    outer->addWidget(part);
    auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    auto body=new QWidget;body->setObjectName("sidebody");scroll->setWidget(body);outer->addWidget(scroll,1);
    auto rows=new QVBoxLayout(body);rows->setContentsMargins(0,0,6,0);rows->setSpacing(7);
    auto selectors=new QGridLayout;
    selectors->addWidget(label("AXES","section"),0,0);
    selectors->addWidget(label("DRAG SNAP","section"),0,1);
    space=new QComboBox;space->setObjectName("moveFrame");space->addItems({"World","Parent"});
    space->setToolTip("Parent follows the orientation of the supporting component.");
    snap=new QComboBox;snap->setObjectName("moveSnap");
    snap->addItem("Off",0.);
    for(double n:{.01,.1,.5,1.,2.,5.,10.})snap->addItem(QString::number(n)+" mm",n);
    snap->setToolTip("Round each drag to this increment. Numeric entries stay exact.");
    selectors->addWidget(space,1,0);selectors->addWidget(snap,1,1);
    selectors->setColumnStretch(0,1);selectors->setColumnStretch(1,1);rows->addLayout(selectors);
    rows->addSpacing(4);
    auto sub=new QHBoxLayout;sub->addWidget(label("DISPLACEMENT    /    mm","section"));sub->addStretch();
    auto zero=new QToolButton;zero->setText("Reset");zero->setToolTip("Restore the original position");sub->addWidget(zero);rows->addLayout(sub);
    for(int i=0;i<3;++i){
        auto row=new QHBoxLayout;row->addWidget(axisLabel(i));
        auto value=coordinates[i]=new QDoubleSpinBox;
        value->setObjectName(QString("delta%1").arg("XYZ"[i]));value->setAccessibleName(QString("Move along %1 in mm").arg("XYZ"[i]));
        value->setRange(-4e6,4e6);value->setDecimals(6);value->setSingleStep(1.);
        value->setLocale(QLocale::c());value->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        value->setMinimumHeight(30);row->addWidget(value,1);rows->addLayout(row);
        connect(value,&QDoubleSpinBox::valueChanged,this,[this]{if(onPreview)onPreview();});
    }
    auto total=new QHBoxLayout;total->addWidget(label("Distance","muted"));total->addStretch();
    distance=label("","stat");total->addWidget(distance);rows->addLayout(total);
    rows->addSpacing(7);rows->addWidget(label("WORLD ORIGIN    /    mm","section"));
    for(int i=0;i<3;++i){
        auto row=new QHBoxLayout;row->addWidget(axisLabel(i));row->addStretch();
        position[i]=label("","muted");row->addWidget(position[i]);rows->addLayout(row);
    }
    rows->addSpacing(4);scope=label("","muted");scope->setWordWrap(true);rows->addWidget(scope);
    rows->addStretch();
    feedback=label("","note");feedback->setWordWrap(true);outer->addWidget(feedback);
    auto foot=new QHBoxLayout;auto cancel=new QPushButton("Cancel");apply=new QPushButton("Apply move");
    apply->setObjectName("primary");apply->setToolTip("Commit as one edit   Enter");
    foot->addWidget(cancel);foot->addWidget(apply,1);outer->addLayout(foot);
    connect(close,&QToolButton::clicked,this,[this]{onCancel();});
    connect(cancel,&QPushButton::clicked,this,[this]{onCancel();});
    connect(apply,&QPushButton::clicked,this,[this]{onApply();});
    connect(zero,&QToolButton::clicked,this,&MovePanel::resetValues);
    connect(space,&QComboBox::currentIndexChanged,this,[this]{reframe();});
}

void MovePanel::start(const Assembly& data,const Build& model,int index){
    parentAxes=translationAxes(data,model,index,false);
    axis=-1;
    const auto& chosen=data.parts.at(index);
    part->setText(QString("%1    /    %2").arg(index+1,2,10,QChar('0')).arg(chosen.name));
    part->setToolTip(chosen.name);
    std::vector<bool> group(data.parts.size());group[index]=true;
    int n=0;
    for(int i=index+1;i<int(group.size());++i){
        int parent=data.parts[i].parent;
        if(parent>=0&&group[parent]){group[i]=true;++n;}
    }
    scope->setText(n?QString("Moves with %1 attached component%2.").arg(n).arg(n==1?"":"s"):
                    "Only the selected component moves.");
    QSignalBlocker block(space);space->setCurrentIndex(0);
    space->setEnabled(chosen.parent>=0);
    values({});
}
void MovePanel::values(Vec d){
    const std::array<double,3> v={d.x,d.y,d.z};
    for(int i=0;i<3;++i){QSignalBlocker block(coordinates[i]);coordinates[i]->setValue(v[i]);}
}
bool MovePanel::world()const{return space->currentIndex()==0;}
Vec MovePanel::delta()const{return {coordinates[0]->value(),coordinates[1]->value(),coordinates[2]->value()};}
bool MovePanel::modified()const{auto d=delta();return d.x!=0||d.y!=0||d.z!=0;}
void MovePanel::resetValues(){values({});onPreview();}
void MovePanel::readFields(){for(auto field:coordinates)field->interpretText();}
void MovePanel::reframe(){
    auto d=delta();
    const auto [a,b,c]=parentAxes;
    // A frame switch expresses the same preview vector in the new basis.
    if(world())values({a.x*d.x+b.x*d.y+c.x*d.z,a.y*d.x+b.y*d.y+c.y*d.z,a.z*d.x+b.z*d.y+c.z*d.z});
    else values({a.x*d.x+a.y*d.y+a.z*d.z,b.x*d.x+b.y*d.y+b.z*d.z,c.x*d.x+c.y*d.y+c.z*d.z});
    onPreview();
}
void MovePanel::result(Vec origin,const QString& error){
    auto d=delta();
    distance->setText(QString::number(std::hypot(d.x,d.y,d.z),'f',4)+" mm");
    const std::array<double,3> v={origin.x,origin.y,origin.z};
    for(int i=0;i<3;++i)position[i]->setText(error.isEmpty()?QString::number(v[i],'f',6):"—");
    apply->setEnabled(modified()&&error.isEmpty()&&!dragging());
    const QString style=error.isEmpty()?"note":"error";
    if(feedback->objectName()!=style){
        feedback->setObjectName(style);feedback->style()->unpolish(feedback);feedback->style()->polish(feedback);
    }
    feedback->setText(!error.isEmpty()?error:dragging()?"Release to preview. Right-click to undo this drag.":
        "Drag an arrow or type a distance. Enter applies the move. Esc cancels.");
}
void MovePanel::begin(int which){axis=which;initial=coordinates.at(axis)->value();}
void MovePanel::drag(double delta){
    if(axis<0||!std::isfinite(delta))return;
    const double step=snap->currentData().toDouble();
    if(step>0)delta=std::round(delta/step)*step;
    coordinates.at(axis)->setValue(initial+delta);
}
void MovePanel::release(bool keep){
    if(axis<0)return;
    auto field=coordinates.at(axis);axis=-1;
    if(!keep){QSignalBlocker block(field);field->setValue(initial);}
}

Component MovePanel::candidate(const Assembly& doc,const Build& built,int index)const{
    return translatedComponent(doc,built,index,delta(),world());
}
void MovePanel::handles(Viewport& view,const Assembly& doc,const Build& original,const Build& preview,int index)const{
    const auto& body=*preview.world.at(index);
    const Vec center{(body.low.x+body.high.x)/2,(body.low.y+body.high.y)/2,(body.low.z+body.high.z)/2};
    view.setMoveGizmo(center,translationAxes(doc,original,index,world()),activeAxis());
}
QString MovePanel::status()const{
    const auto d=delta();
    return QString("Move    /    %1    •    X  %2     Y  %3     Z  %4    mm")
        .arg(world()?"World":"Parent").arg(d.x,0,'f',4).arg(d.y,0,'f',4).arg(d.z,0,'f',4);
}
}
