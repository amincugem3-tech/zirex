#include "SheetDialog.h"
#include "Viewport.h"
#include "adapters/Calibration.h"

#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const QString& role={}) {
    auto item=new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    item->setObjectName(role);
    return item;
}

QString mm(double value){return QString::number(value,'f',2);}
QString tag(int i){return QString("B%1").arg(i+1,2,10,QChar('0'));}
QColor direction(double angle){return QColor(angle>0?"#087666":"#395fba");}

class DimensionBox final : public QDoubleSpinBox {
    QString textFromValue(double value) const override {
        auto text=QDoubleSpinBox::textFromValue(value);
        int point=text.indexOf(locale().decimalPoint());
        if(point>=0)while(text.size()>point+3&&text.endsWith('0'))text.chop(1);
        return text;
    }
    void wheelEvent(QWheelEvent* event) override {
        if(hasFocus())QDoubleSpinBox::wheelEvent(event);else event->ignore();
    }
};

// The kernel supplies the developed stations and exact model extents. Draw
// in the local end plane with positive Z up, independent of the part pose.
class BendView final : public QWidget {
    const bool flat;
    const Feature& draft;
    const std::optional<SheetPlan>& plan;
    int selected=0;
    QRectF foldedBounds;
    std::vector<std::pair<QRectF,int>> zones;

    void dimensions(QPainter& p,const QRectF& r,QSizeF size) {
        auto measure=[&](QPointF end,double length,double value,bool vertical){
            p.save();p.translate(end);
            if(vertical)p.rotate(-90);
            p.setPen(QPen(QColor("#8198ab"),1));
            p.drawLine(QPointF(0,20),QPointF(length,20));
            for(double x:{0.,length}){
                p.drawLine(QPointF(x,5),QPointF(x,25));
                p.drawLine(QPointF(x-3,23),QPointF(x+3,17));
            }
            auto text=mm(value);
            auto w=p.fontMetrics().horizontalAdvance(text)+12;
            QRectF box((length-w)*.5,11,w,18);
            p.fillRect(box,Qt::white);p.setPen(QColor("#21445f"));
            p.drawText(box,Qt::AlignCenter,text);p.restore();
        };
        measure(r.bottomLeft(),r.width(),size.width(),false);
        measure(r.bottomRight(),r.height(),size.height(),true);
    }
    void marker(QPainter& p,int i,QPointF anchor,QPointF center) {
        const auto color=direction(draft.bends[i].angle);
        QRectF box(center-QPointF(17,10),QSizeF(34,20));
        zones.emplace_back(QRectF(anchor-QPointF(9,9),QSizeF(18,18)),i);
        // Keep the active marker visible even when stations are very close.
        if(i!=selected){
            for(const auto& [area,row]:zones)
                if(row!=i&&area.width()>=34&&area.intersects(box.adjusted(-2,-2,2,2)))return;
        }
        zones.emplace_back(box,i);
        p.setPen(QPen(color,1));p.drawLine(anchor,center);
        if(i==selected){
            p.setPen(QPen(QColor("#eb822d"),2));p.setBrush(Qt::white);
            p.drawRoundedRect(box.adjusted(-3,-3,3,3),6,6);
        }
        p.setBrush(color);p.setPen(Qt::NoPen);p.drawRoundedRect(box,4,4);
        p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,tag(i));
    }

    void pattern(QPainter& p,const QRectF& r,double scale) {
        p.fillRect(r,QColor("#ebf3f8"));
        for(int i=0;i<int(plan->stations.size());++i){
            const auto& s=plan->stations[i];
            const QColor tone=direction(draft.bends[i].angle);
            auto tint=tone;tint.setAlpha(i==selected?92:40);
            const double x=r.left()+scale*s.center;
            p.fillRect(QRectF(r.left()+scale*s.start,r.top(),s.allowance*scale,r.height()),tint);
            p.setPen(QPen(tone,i==selected?2.:1.3,Qt::DashLine));
            p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
            zones.emplace_back(QRectF(x-6,r.top(),12,r.height()),i);
        }
        p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#234760"),1.6));p.drawRect(r);
        // Distances between adjacent center marks, including the two end spans.
        if(r.height()>35){
            double previous=0;
            for(size_t j=0;j<=plan->stations.size();++j){
                const double next=j==plan->stations.size()?plan->flatLength:plan->stations[j].center;
                const double left=r.left()+scale*previous,right=r.left()+scale*next,y=r.center().y();
                const auto text=mm(next-previous);
                const auto w=p.fontMetrics().horizontalAdvance(text)+12;
                if(right-left>w+20){
                    p.setPen(QPen(QColor("#8198ab"),1));
                    p.drawLine(QPointF(left+3,y),QPointF(right-3,y));
                    QRectF box((left+right-w)*.5,y-10,w,20);
                    p.fillRect(box,QColor("#ebf3f8"));p.setPen(QColor("#3a607d"));
                    p.drawText(box,Qt::AlignCenter,text);
                }
                previous=next;
            }
        }
        for(int j=0;j<int(plan->stations.size());++j){
            int i=(j+selected)%int(plan->stations.size());
            const QPointF top(r.left()+scale*plan->stations[i].center,r.top());
            marker(p,i,top,top-QPointF(0,20));
        }
    }

    void folded(QPainter& p,const QRectF& r,double scale) {
        auto polar=[](double degrees){
            double a=degrees*std::numbers::pi/180.;
            return QPointF(std::cos(a),-std::sin(a));
        };
        QPainterPath mid(r.topLeft()-scale*foldedBounds.topLeft());
        mid.lineTo(mid.currentPosition()+QPointF(draft.length*scale,0));
        std::vector<QPainterPath> turns;
        std::vector<QPointF> normals;
        double angle=0;
        for(const auto& bend:draft.bends){
            const double start=angle-std::copysign(90.,bend.angle);
            const double radius=(bend.radius+draft.height*.5)*scale;
            const auto center=mid.currentPosition()-radius*polar(start);
            QPainterPath arc(mid.currentPosition());
            arc.arcTo(QRectF(center-QPointF(radius,radius),QSizeF(2*radius,2*radius)),start,bend.angle);
            turns.push_back(arc);normals.push_back(polar(start+bend.angle*.5));
            angle+=bend.angle;
            mid.connectPath(arc);
            mid.lineTo(mid.currentPosition()+scale*bend.length*polar(angle));
        }
        const double gauge=draft.height*scale;
        p.setPen(QPen(QColor("#193e56"),gauge+1.6,Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin));
        p.drawPath(mid);
        p.setPen(QPen(QColor("#75a6bf"),std::max(.7,gauge-.9),Qt::SolidLine,Qt::FlatCap,Qt::RoundJoin));
        p.drawPath(mid);
        for(int i=0;i<int(turns.size());++i){
            p.setPen(QPen(direction(draft.bends[i].angle),std::max(2.,gauge),Qt::SolidLine,Qt::FlatCap));
            p.drawPath(turns[i]);
        }
        for(int j=0;j<int(turns.size());++j){
            const int i=(j+selected)%int(turns.size());
            const auto anchor=turns[i].pointAtPercent(.5);
            // Put leaders above the overall dimension line.
            QPointF offset=normals[i];
            if(anchor.y()+offset.y()*(gauge*.5+25)>r.bottom()-2)offset=-offset;
            marker(p,i,anchor,anchor+offset*(gauge*.5+25));
        }
    }

    void paintEvent(QPaintEvent*) override {
        zones.clear();
        QPainter p(this);p.fillRect(rect(),Qt::white);
        p.setPen(QColor("#c5d6e1"));p.drawRect(rect().adjusted(0,0,-1,-1));
        auto font=this->font();font.setPixelSize(12);font.setWeight(QFont::DemiBold);p.setFont(font);
        p.setPen(QColor("#244560"));
        p.drawText(15,23,flat?"FLAT PATTERN   /   X–Y":"FOLDED PROFILE   /   X–Z");
        p.drawText(rect().adjusted(15,0,-15,0).intersected(QRect(0,0,width(),37)),
                   Qt::AlignVCenter|Qt::AlignRight,"mm");
        if(!plan){
            p.drawText(rect(),Qt::AlignCenter,"Awaiting valid dimensions");
            return;
        }
        p.setRenderHint(QPainter::Antialiasing);
        const auto plot=QRectF(rect()).adjusted(52,flat?68:76,-64,-41);
        const auto size=flat?QSizeF(plan->flatLength,draft.width):foldedBounds.size();
        const auto scale=std::min(plot.width()/size.width(),plot.height()/size.height());
        if(!(scale>0))return;
        QRectF r(QPointF(),size*scale);r.moveCenter(plot.center());
        for(int x=18;x<width()-12;x+=18)
            for(int y=44;y<height()-12;y+=18)p.fillRect(x,y,1,1,QColor("#dce7ee"));
        if(flat)pattern(p,r,scale);else folded(p,r,scale);
        dimensions(p,r,size);
    }

    int hit(QPointF point) const {
        if(plan)for(const auto& [area,i]:zones)if(area.contains(point))return i;
        return -1;
    }
    void mousePressEvent(QMouseEvent* e) override {
        const int row=hit(e->position());
        if(e->button()==Qt::LeftButton&&row>=0)pick(row);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        setCursor(hit(e->position())>=0?Qt::PointingHandCursor:Qt::ArrowCursor);
    }
public:
    std::function<void(int)> pick;
    BendView(bool flat,const Feature& draft,const std::optional<SheetPlan>& plan)
        :flat(flat),draft(draft),plan(plan) {
        setMinimumSize(250,160);
        setMouseTracking(true);
        setToolTip("Click a bend marker to edit that bend.");
    }
    void select(int row){selected=row;update();}
    void bounds(const Geometry& g){foldedBounds={g.low.x,-g.high.z,g.high.x-g.low.x,g.high.z-g.low.z};}
};

class RebuildSheet final : public QThread {
    const Build& initial;
    const int part;
    void run() override {
        body.reset();error.clear();
        try{
            plan=sheetPlan(trial.parts.at(part).shape);
            body=rebuild(trial,&initial).local.at(part);
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="Cannot build this bend sequence.";}
    }
public:
    RebuildSheet(const Build& model,int index):initial(model),part(index){}
    Assembly trial;
    SheetPlan plan;
    Body body;
    QString error;
    quint64 generation=0;
};

class SheetDialog final : public QDialog {
    const Assembly& source;
    const int part;
    const Component& original;
    Feature draft;
    RebuildSheet worker;
    QTimer delay;
    quint64 generation=0;
    bool running=false,loading=false;
    std::optional<SheetPlan> plan;
    BendView *profile=new BendView(false,draft,plan),*flat=new BendView(true,draft,plan);
    Viewport* view=new Viewport;
    QTreeWidget* bends=new QTreeWidget;
    QPushButton *add=new QPushButton("+ Insert"),*earlier=new QPushButton("Earlier"),
                *later=new QPushButton("Later"),*remove=new QPushButton("Remove"),
                *flip=new QPushButton("Flip direction"),*reset=new QPushButton("Reset"),
                *apply=new QPushButton("Apply changes"),*solid=new QPushButton("3D view"),
                *calibrate=new QPushButton("Calibrate K…");
    QDoubleSpinBox *length=new DimensionBox,*width=new DimensionBox,*thickness=new DimensionBox,
                   *k=new DimensionBox,*angle=new DimensionBox,*radius=new DimensionBox,
                   *after=new DimensionBox;
    QLabel *active=label("","caption"),*status=label("","note"),
           *developed=label("","reading"),*allowance=label("","reading"),*center=label("","reading");
    QList<QPushButton*> saveButtons;

    int row() const {return bends->indexOfTopLevelItem(bends->currentItem());}
    bool changed() const {
        const auto& f=original.shape;
        return f.height!=draft.height||f.width!=draft.width||f.length!=draft.length
            ||f.kFactor!=draft.kFactor||f.bends!=draft.bends;
    }
    void message(const QString& value,bool error=false) {
        status->setText(value);status->setToolTip(value);
        status->setObjectName(error?"error":"note");
        status->style()->unpolish(status);status->style()->polish(status);
    }
    void metrics() {
        for(auto item:{developed,allowance,center})item->setText("—");
        if(!plan||row()<0)return;
        double total=0;
        for(int i=0;i<int(plan->stations.size());++i){
            const auto& station=plan->stations[i];
            total+=station.allowance;
            auto item=bends->topLevelItem(i);
            item->setText(4,mm(station.allowance));
            item->setText(5,mm(station.center));
        }
        developed->setText(mm(plan->flatLength)+" mm");
        allowance->setText(mm(total)+" mm");
        center->setText(mm(plan->stations[row()].center)+" mm");
    }
    void schedule() {
        ++generation;plan.reset();apply->setEnabled(false);reset->setEnabled(changed());
        calibrate->setEnabled(false);
        for(auto b:saveButtons)b->setEnabled(false);
        for(int i=0;i<bends->topLevelItemCount();++i){
            bends->topLevelItem(i)->setText(4,"—");bends->topLevelItem(i)->setText(5,"—");
        }
        metrics();message("Checking bend geometry and rebuilding the assembly…");
        profile->update();flat->update();view->setGeometryData({});
        delay.start();
    }
    void launch() {
        if(running)return;
        worker.generation=generation;
        worker.trial=source;
        worker.trial.parts.at(part).shape=draft;
        running=true;worker.start();
    }
    void finish() {
        worker.wait();running=false;
        if(worker.generation!=generation){
            if(!delay.isActive())launch();
            return;
        }
        if(!worker.body){message(worker.error,true);return;}
        plan=worker.plan;
        profile->bounds(*worker.body);profile->update();flat->update();
        view->setGeometryData(worker.body);
        metrics();
        apply->setEnabled(changed());
        calibrate->setEnabled(!k->isReadOnly());
        for(auto b:saveButtons)b->setEnabled(true);
        message(changed()?"Valid draft. Export uses these dimensions. Apply to update the assembly.":
            "Select a bend in either drawing or the table. Verify bend allowances before cutting.");
    }
    void calibrateFrom(double blankLength) {
        if(!plan||k->isReadOnly())return;
        try{
            const double fitted=calibratedK(draft,blankLength);
            if(std::abs(fitted-draft.kFactor)<1.e-10)message("Measured length matches the current K-factor.");
            else k->setValue(fitted);
        }catch(const std::exception& e){message(QString::fromUtf8(e.what()),true);}
    }
    void save(const QString& ext) {
        if(!plan)return;
        const auto request=generation;
        QFileDialog dialog(this,"Export sheet metal","flat-pattern."+ext,ext.toUpper()+" (*."+ext+")");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix(ext);
        if(dialog.exec()!=QDialog::Accepted||request!=generation||!plan)return;
        const auto path=dialog.selectedFiles().first();
        if(!path.endsWith("."+ext,Qt::CaseInsensitive)){
            message("Choose a ."+ext+" filename.",true);return;
        }
        try{
            exportSheet(worker.trial.parts.at(part),path);
            message("Saved "+QFileInfo(path).fileName());
        }catch(const std::exception& e){message(QString::fromUtf8(e.what()),true);}
    }

    void updateRow(int i) {
        auto item=bends->topLevelItem(i);
        const auto& b=draft.bends.at(i);
        item->setText(0,tag(i));
        item->setText(1,(b.angle>0?"+":QString{})+QString::number(b.angle,'g',6)+"°");
        item->setText(2,mm(b.radius));item->setText(3,mm(b.length));
        for(int col=0;col<6;++col){
            item->setForeground(col,col<=1?direction(b.angle):QColor("#294457"));
            item->setTextAlignment(col,Qt::AlignCenter);
        }
    }
    void select() {
        const int i=row();if(i<0)return;
        loading=true;
        const auto& b=draft.bends.at(i);
        active->setText(tag(i)+(b.angle>0?"   /   BEND UP":"   /   BEND DOWN"));
        active->setStyleSheet("color:"+direction(b.angle).name()+";");
        angle->setValue(std::abs(b.angle));radius->setValue(b.radius);after->setValue(b.length);
        earlier->setEnabled(i>0);later->setEnabled(i+1<int(draft.bends.size()));
        add->setEnabled(draft.bends.size()<12);remove->setEnabled(draft.bends.size()>1);
        profile->select(i);flat->select(i);metrics();
        loading=false;
    }
    void refresh(int i) {
        QSignalBlocker blocker(bends);plan.reset();
        bends->clear();
        for(int j=0;j<int(draft.bends.size());++j){new QTreeWidgetItem(bends);updateRow(j);}
        bends->setCurrentItem(bends->topLevelItem(i));
        select();schedule();
    }
    void restore() {
        loading=true;draft=original.shape;
        length->setValue(draft.length);width->setValue(draft.width);
        thickness->setValue(draft.height);k->setValue(draft.kFactor);
        loading=false;refresh(0);
    }
    void stock(QVBoxLayout* controls) {
        controls->addWidget(label("STOCK   /   mm","caption"));
        auto grid=new QGridLayout;grid->setHorizontalSpacing(10);grid->setVerticalSpacing(4);
        auto field=[&](int row,int column,const QString& name,QDoubleSpinBox* box,QString key,
                       double Feature::*member,double high){
            grid->addWidget(label(name),row,column);
            grid->addWidget(box,row,column+1);grid->setColumnStretch(column+1,1);
            box->setAccessibleName(name);
            box->setRange(box==k?0:.1,high);
            box->setSingleStep(box==k?.01:box==thickness?.1:1);
            for(const auto& binding:original.bindings){
                if(binding.field!=key)continue;
                box->setReadOnly(true);box->setButtonSymbols(QAbstractSpinBox::NoButtons);
                box->setPrefix("ƒ   ");box->setStyleSheet("color:#08665d;background:#e6f4f2;");
                box->setToolTip(key+" = "+binding.expression+"   /   Ctrl+Shift+D");
                return;
            }
            connect(box,&QDoubleSpinBox::valueChanged,this,[this,member](double value){
                if(loading)return;
                draft.*member=value;schedule();
            });
        };
        length->setToolTip("Straight run from the left edge to the first bend tangent.");
        width->setToolTip("Extrusion along the local Y axis.");
        k->setToolTip("Neutral axis distance from the inside surface, divided by thickness.");
        field(0,0,"First straight",length,"length",&Feature::length,10000);
        field(0,2,"Width",width,"width",&Feature::width,10000);
        field(1,0,"Thickness",thickness,"height",&Feature::height,100);
        field(1,2,"K-factor",k,"kFactor",&Feature::kFactor,.5);
        controls->addLayout(grid);
    }
    void sequence(QVBoxLayout* controls) {
        auto head=new QHBoxLayout;
        head->addWidget(label("BEND SEQUENCE","caption"));head->addStretch();
        for(const auto& sign:{1,-1}){
            auto legend=label(sign>0?"+ Up":"− Down","caption");
            legend->setStyleSheet("color:"+direction(sign).name()+";");
            head->addWidget(legend);
        }
        controls->addLayout(head);
        bends->setRootIsDecorated(false);
        bends->setAlternatingRowColors(true);bends->setMinimumHeight(116);
        bends->setHeaderLabels({"Bend","Angle","Radius","After","BA","Mark X"});
        bends->headerItem()->setToolTip(1,"Signed turn in degrees, positive from +X toward +Z");
        bends->headerItem()->setToolTip(2,"Inside radius in mm");
        bends->headerItem()->setToolTip(3,"Straight length after this bend, tangent to tangent");
        bends->headerItem()->setToolTip(4,"Bend allowance in mm");
        bends->headerItem()->setToolTip(5,"Bend center measured from the left edge of the blank");
        bends->header()->setStretchLastSection(false);
        bends->header()->setSectionResizeMode(QHeaderView::Stretch);
        bends->header()->setSectionResizeMode(0,QHeaderView::Fixed);bends->setColumnWidth(0,53);
        bends->header()->setDefaultAlignment(Qt::AlignCenter);
        bends->setStyleSheet("QTreeWidget {background:white;alternate-background-color:#eff5f9;"
            "border:1px solid #c8d7e1;} QTreeWidget::item {height:29px;padding:0 2px;}"
            "QHeaderView::section {color:white;background:#203d54;padding:7px 2px;border:none;font-size:12px;}");
        controls->addWidget(bends,1);
        connect(bends,&QTreeWidget::currentItemChanged,this,[this]{select();});
        auto actions=new QHBoxLayout;
        for(auto button:{add,earlier,later,remove})actions->addWidget(button,1);
        controls->addLayout(actions);
        add->setToolTip("Insert a new bend after the selected row.");
        connect(add,&QPushButton::clicked,this,[this]{
            int i=row()+1;
            Bend b=draft.bends.at(i-1);b.angle=-b.angle;
            draft.bends.insert(draft.bends.begin()+i,b);refresh(i);
        });
        connect(remove,&QPushButton::clicked,this,[this]{
            int i=row();draft.bends.erase(draft.bends.begin()+i);
            refresh(std::min(i,int(draft.bends.size())-1));
        });
        auto move=[this](int step){
            const int i=row();std::swap(draft.bends.at(i),draft.bends.at(i+step));refresh(i+step);
        };
        connect(earlier,&QPushButton::clicked,this,[move]{move(-1);});
        connect(later,&QPushButton::clicked,this,[move]{move(1);});
        auto current=new QHBoxLayout;current->addWidget(active,1);current->addWidget(flip);
        controls->addLayout(current);
        connect(flip,&QPushButton::clicked,this,[this]{
            auto& b=draft.bends.at(row());b.angle=-b.angle;
            updateRow(row());select();schedule();
        });
        auto edit=new QGridLayout;edit->setVerticalSpacing(4);
        auto field=[&](int column,QString name,QDoubleSpinBox* box,double Bend::*member,double high){
            box->setAccessibleName(name);box->setRange(box==angle?1:.1,high);
            box->setSingleStep(box==radius?.5:1);
            edit->addWidget(label(name),0,column);edit->addWidget(box,1,column);
            edit->setColumnStretch(column,1);
            connect(box,&QDoubleSpinBox::valueChanged,this,[this,box,member](double value){
                if(loading||row()<0)return;
                auto& b=draft.bends.at(row());
                b.*member=box==angle?std::copysign(value,b.angle):value;
                updateRow(row());schedule();
            });
        };
        field(0,"Turn angle (°)",angle,&Bend::angle,175);
        field(1,"Inside radius",radius,&Bend::radius,1000);
        field(2,"Straight after",after,&Bend::length,10000);
        controls->addLayout(edit);
        auto hint=label("Use straight lengths between tangent points. Mark X is measured from the left edge of the blank.","muted");
        hint->setWordWrap(true);controls->addWidget(hint);
    }
    void panels(QVBoxLayout* root) {
        auto header=new QHBoxLayout;
        header->addWidget(label("Sheet metal","heading"));
        auto title=label(QString("%1   /   ").arg(part+1,2,10,QChar('0'))+original.name,"muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(title,1);header->addWidget(solid);header->addWidget(calibrate);header->addSpacing(10);
        connect(calibrate,&QPushButton::clicked,this,[this]{
            if(!plan)return;
            bool ok=false;
            const auto request=generation;
            double blank=QInputDialog::getDouble(this,"Calibrate K-factor",
                "Measured blank length (mm)\nUse the same thickness, radii, angles and straight lengths.",
                plan->flatLength,0.,100000.,9,&ok);
            if(ok&&request==generation)calibrateFrom(blank);
        });
        for(QString ext:{"dxf","svg","csv"}){
            auto b=new QPushButton("Save "+ext.toUpper()+"…");header->addWidget(b);saveButtons.append(b);
            connect(b,&QPushButton::clicked,this,[this,ext]{save(ext);});
        }
        root->addLayout(header);
        auto body=new QHBoxLayout;body->setSpacing(15);
        auto sidebar=new QScrollArea;sidebar->setFrameShape(QFrame::NoFrame);sidebar->setWidgetResizable(true);
        sidebar->setFixedWidth(448);sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto panel=new QWidget;sidebar->setWidget(panel);
        auto controls=new QVBoxLayout(panel);controls->setContentsMargins(0,4,0,2);controls->setSpacing(10);
        for(auto box:{length,width,thickness,k,angle,radius,after}){
            box->setDecimals(box==k?9:5);
            box->setFocusPolicy(Qt::StrongFocus);
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        }
        stock(controls);controls->addSpacing(4);sequence(controls);body->addWidget(sidebar);
        auto previews=new QVBoxLayout;previews->setSpacing(9);
        auto stack=new QStackedWidget;stack->addWidget(profile);stack->addWidget(view);
        solid->setCheckable(true);solid->setToolTip("Switch between the end profile and the orbitable solid.");
        connect(solid,&QPushButton::toggled,this,[this,stack](bool on){
            stack->setCurrentIndex(on?1:0);solid->setText(on?"Profile view":"3D view");
        });
        view->setDimensions(false);view->setColor(QColor::fromRgb(original.rgb));
        profile->pick=flat->pick=[this](int i){bends->setCurrentItem(bends->topLevelItem(i));};
        previews->addWidget(stack,1);previews->addWidget(flat,1);
        auto metrics=new QHBoxLayout;
        auto cell=[&](const QString& name,QLabel* result){
            auto column=new QVBoxLayout;column->setSpacing(3);
            column->addWidget(label(name,"caption"));column->addWidget(result);metrics->addLayout(column,1);
        };
        cell("BLANK LENGTH",developed);cell("TOTAL ALLOWANCE",allowance);cell("SELECTED MARK X",center);
        previews->addLayout(metrics);body->addLayout(previews,1);root->addLayout(body,1);
        auto footer=new QHBoxLayout;
        status->setWordWrap(true);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto cancel=new QPushButton("Cancel");
        footer->addWidget(status,1);footer->addWidget(reset);footer->addWidget(cancel);
        apply->setObjectName("primary");footer->addWidget(apply);root->addLayout(footer);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(reset,&QPushButton::clicked,this,[this]{restore();});
        connect(apply,&QPushButton::clicked,this,[this]{if(plan&&changed())accept();});
    }
public:
    SheetDialog(QWidget* parent,const Assembly& a,const Build& model,int i)
        :QDialog(parent),source(a),part(i),original(a.parts.at(i)),draft(original.shape),worker(model,i) {
        setWindowTitle("Sheet metal   /   Zerix");
        resize(1200,728);
        setStyleSheet("#caption {font-size:11px;font-weight:600;letter-spacing:1px;color:#405f75;}"
                      "#reading {font-size:18px;font-weight:600;color:#153b56;}");
        auto root=new QVBoxLayout(this);root->setContentsMargins(18,14,18,14);root->setSpacing(13);
        panels(root);
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
        delay.setSingleShot(true);delay.setInterval(150);
        connect(&delay,&QTimer::timeout,this,[this]{launch();});
        restore();delay.start(0);
    }
    ~SheetDialog() override {worker.wait();}
    std::optional<Assembly> run() {
        // Preserve the review and commit controls on short laptop displays.
        if(auto display=screen())resize(size().boundedTo(display->availableSize()-QSize(24,60)));
        if(exec()!=QDialog::Accepted||!plan)return {};
        return std::move(worker.trial);
    }
    void check(const QString& path) {
        auto verify=[](bool pass){if(!pass)throw std::runtime_error("Sheet metal dialog check failed.");};
        auto settle=[&]{
            for(int i=0;i<8&&(running||delay.isActive());++i){
                if(!running){delay.stop();launch();}
                worker.wait();qApp->processEvents();
            }
            verify(!running&&!delay.isActive());
        };
        show();qApp->processEvents();settle();
        verify(plan&&row()==0&&!apply->isEnabled()&&saveButtons.first()->isEnabled());
        const auto length0=plan->flatLength;
        flat->pick(1);verify(row()==1);earlier->click();verify(row()==0);later->click();verify(row()==1);
        add->click();verify(row()==2&&draft.bends.size()==original.shape.bends.size()+1);
        flip->click();verify(draft.bends[2].angle==draft.bends[1].angle);
        remove->click();verify(draft.bends==original.shape.bends);
        angle->setValue(40);radius->setValue(5);after->setValue(14);
        verify(!plan&&!apply->isEnabled()&&!saveButtons.last()->isEnabled());
        reset->click();settle();verify(plan&&!changed()&&plan->flatLength==length0);
        solid->click();verify(view->isVisible());solid->click();
        profile->pick(1);bends->setFocus();qApp->processEvents();
        if(!path.isEmpty()&&!grab().save(path))throw std::runtime_error("Cannot save the sheet metal preview.");
        draft.bends.assign(4,Bend{90,4,draft.length});refresh(0);settle();
        verify(!plan&&!calibrate->isEnabled()&&!saveButtons.first()->isEnabled()&&status->objectName()=="error");
        reset->click();settle();verify(plan&&calibrate->isEnabled());
        calibrateFrom(.1);verify(status->objectName()=="error"&&draft.kFactor==original.shape.kFactor);
        auto target=draft;target.kFactor=.31;
        k->setValue(.27);delay.stop();launch();k->setValue(.24);settle();
        verify(plan&&worker.trial.parts.at(part).shape.kFactor==.24);
        calibrateFrom(sheetPlan(target).flatLength);settle();
        verify(plan&&plan->flatLength<length0&&apply->isEnabled());
        apply->click();
        verify(result()==QDialog::Accepted&&worker.trial.parts.at(part).shape.kFactor==.31&&original.shape.kFactor==.42);
    }
};
}

std::optional<Assembly> sheetDialog(QWidget* parent,const Assembly& current,const Build& model,int index) {
    if(index<0||index>=int(current.parts.size())||current.parts[index].shape.kind!=Kind::Sheet){
        QMessageBox::information(parent,"Sheet metal","Select a Sheet component to edit its bends.");
        return {};
    }
    return SheetDialog(parent,current,model,index).run();
}

void testSheetDialog(const QString& picture) {
    const auto source=sheetDemo();
    const auto model=rebuild(source);
    SheetDialog(nullptr,source,model,0).check(picture);
}
}
