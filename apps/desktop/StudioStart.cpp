#include "StudioStart.h"
#include "branding.h"
#include <QtWidgets>
#include <array>
#include <cmath>

namespace zx {
namespace {
// The four paths are from assets/zerix.svg, extruded in an oblique projection.
// This small illustration is part of the welcome panel, never part of a project.
class Mark final : public QWidget {
public:
    using QWidget::QWidget;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        QRadialGradient sky(width()*.35,height()*.36,width()*.9);
        sky.setColorAt(0,QColor("#214963"));sky.setColorAt(1,QColor("#0e1c29"));
        p.fillRect(rect(),sky);
        p.scale(width()/280.,height()/320.);
        p.setPen(QPen(QColor(149,212,246,22),.7));
        for(int i=-360;i<600;i+=18){
            p.drawLine(QPointF(0,i),QPointF(280,i-97));
            p.drawLine(QPointF(i,0),QPointF(i+52,320));
        }
        p.save();
        p.translate(143,129);p.scale(.96,.88);p.shear(.16,-.34);p.translate(-117,-129);
        for(int radius:{110,116,139}){
            p.setPen(QPen(QColor(133,212,241,radius==116?85:48),.8,radius==139?Qt::DashLine:Qt::SolidLine));
            p.drawEllipse(QPointF(119,128),radius,radius);
        }
        p.setPen(QPen(QColor(145,215,253,105),.65,Qt::DashLine));
        for(int i:{26,119,214})p.drawLine(i,-60,i,309);
        for(int i:{53,128,203})p.drawLine(-80,i,342,i);
        auto facet=[&](QPolygonF top,QColor a,QColor b,int depth){
            const QPointF d(-depth*.43,depth*.95);
            for(int i=0;i<top.size();i++){
                const auto v=top.at(i),w=top.at((i+1)%top.size());
                auto side=b.darker(v.y()==w.y()?162:225);
                QLinearGradient edge(v,w+d);edge.setColorAt(0,side);edge.setColorAt(.67,a.darker(152));edge.setColorAt(1,side.darker());
                p.setPen(QPen(side,1));p.setBrush(edge);p.drawPolygon(QPolygonF{v,w,w+d,v+d});
            }
            QLinearGradient surface(top.first(),top.at(2));
            surface.setColorAt(0,a);surface.setColorAt(.26,a.lighter(114));surface.setColorAt(.88,b);surface.setColorAt(1,a);
            p.setBrush(surface);p.setPen(QPen(a.lighter(135),1.2));p.drawPolygon(top);
        };
        facet({{49,165},{190,165},{215,203},{25,203}},"#ff8d36","#f46416",14);
        facet({{191,91},{100,165},{49,165},{140,91}},"#ffac45","#ff7924",14);
        facet({{37,53},{215,53},{191,91},{62,91}},"#ffc56d","#fc9d32",14);
        facet({{211,102},{211,153},{176,129}},"#bef8fb","#64cbd5",13);
        p.restore();
        auto f=font();f.setPixelSize(22);f.setWeight(QFont::Bold);f.setLetterSpacing(QFont::AbsoluteSpacing,4.2);
        p.setFont(f);p.setPen(Qt::white);p.drawText(23,288,"ZERIX");
        f.setPixelSize(11);f.setLetterSpacing(QFont::AbsoluteSpacing,1.45);p.setFont(f);p.setPen(QColor("#93c6df"));
        p.drawText(QRect(130,270,128,24),Qt::AlignRight|Qt::AlignVCenter,"0.26   ALPHA");
    }
};
}
StudioStart::StudioStart(QWidget* viewport,QAction* open,QAction* sketch,QAction* importPart,QMenu* examples)
    :QWidget(viewport),artwork(new Mark(this)){
    setObjectName("studioStart");
    setAttribute(Qt::WA_StyledBackground);
    auto bg=art::isDark()?"#22262d":"#f6f8fb";
    auto line=art::isDark()?"#464c55":"#b4c5d2";
    setStyleSheet(QString("QWidget#studioStart{background:%1;border:1px solid %2;}").arg(bg,line));
    auto shadow=new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(34);shadow->setOffset(0,8);shadow->setColor(QColor(0,0,0,95));setGraphicsEffect(shadow);
    auto body=new QHBoxLayout(this);body->setContentsMargins(1,1,1,1);body->setSpacing(0);
    body->addWidget(artwork,1);
    auto actions=new QVBoxLayout;actions->setContentsMargins(20,15,20,14);actions->setSpacing(5);
    body->addLayout(actions);
    auto heading=new QHBoxLayout;
    auto h=new QLabel("Start designing");h->setStyleSheet("font-size:18px;font-weight:600;background:transparent;");
    heading->addWidget(h,1);
    auto close=new QToolButton;close->setText(QString::fromUtf8("×"));close->setToolTip("Dismiss   Esc");
    close->setAccessibleName("Dismiss");connect(close,&QToolButton::clicked,this,&QWidget::hide);
    heading->addWidget(close);actions->addLayout(heading);actions->addSpacing(6);
    auto entry=[&](QString label,QString icon,QAction* cmd=nullptr){
        auto b=new QPushButton(art::icon(icon),label);
        b->setIconSize({18,18});b->setMinimumHeight(32);
        b->setStyleSheet("QPushButton{text-align:left;padding:4px 9px;}");
        if(cmd)connect(b,&QPushButton::clicked,cmd,&QAction::trigger);
        actions->addWidget(b);return b;
    };
    auto blank=entry("  Empty workspace","cube");blank->setObjectName("primary");
    connect(blank,&QPushButton::clicked,this,[this]{hide();parentWidget()->setFocus();});
    entry("  Start a sketch","sketch",sketch);
    entry("  Open design","open",open);
    entry("  Import STEP","out",importPart);
    auto samples=entry("  Browse examples","layers");samples->setMenu(examples);
    actions->addStretch(1);
    auto show=new QCheckBox("Show on startup");show->setChecked(QSettings().value("studio/quickStart",true).toBool());
    connect(show,&QCheckBox::toggled,this,[](bool checked){QSettings().setValue("studio/quickStart",checked);});
    actions->addWidget(show);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape),this),&QShortcut::activated,this,&QWidget::hide);
    viewport->installEventFilter(this);
    positionPanel();
}
void StudioStart::positionPanel(){
    const auto area=parentWidget()->size();
    const int w=std::clamp(area.width()-36,235,576);
    artwork->setVisible(w>=474);
    static_cast<QHBoxLayout*>(layout())->setStretch(0,1);
    static_cast<QHBoxLayout*>(layout())->setStretch(1,w>=474?1:2);
    resize(w>=474?w:std::min(w,292),std::min(322,area.height()-20));
    move((area.width()-width())/2,(area.height()-height())/2);
}
bool StudioStart::eventFilter(QObject* obj,QEvent* e){
    if(obj==parentWidget()&&e->type()==QEvent::Resize)positionPanel();
    return QWidget::eventFilter(obj,e);
}
}
