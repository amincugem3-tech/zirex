#include "SectionDialog.h"
#include "adapters/SectionStudy.h"
#include "SectionStudyDialog.h"

#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <optional>
#include <stdexcept>

namespace zx {
namespace {
QLabel* text(QString value,const QString& role={}) {
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);
    return l;
}
QString number(double n,int decimals=2) {
    if(std::abs(n)<1.e-10)n=0;
    if(std::abs(n)>=1.e8||(n!=0&&std::abs(n)<std::pow(.1,decimals)))
        return QString::number(n,'e',4);
    return QLocale(QLocale::English).toString(n,'f',decimals);
}
QString component(int id,const QString& name){
    return QString("%1   ").arg(id,2,10,QChar('0'))+name;
}
QIcon chip(unsigned rgb){
    QPixmap icon(16,16);icon.fill(Qt::transparent);
    QPainter p(&icon);p.setPen(QColor(0,0,0,65));p.setBrush(QColor::fromRgb(rgb));
    p.drawRoundedRect(1,1,13,13,3,3);p.end();return QIcon(icon);
}

class SliceWorker final : public QThread {
    const Assembly& source;
    const Build& model;
    void run() override {
        error.clear();result.reset();
        try {result=sectionAt(source,model,axis,offset,id);}
        catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="Cannot intersect this model. Try another plane.";}
    }
public:
    SliceWorker(const Assembly& a,const Build& b):source(a),model(b){}
    QString axis,error;
    double offset=0;
    int id=0;
    quint64 generation=0;
    std::optional<Section> result;
};

// Work in plane coordinates with a single inverted screen Y transform.
// Each component has its own even/odd path so overlapping parts stay visible.
class Drawing final : public QWidget {
    std::vector<QPainterPath> shapes;
    const Section* section=nullptr;
    QRectF bounds;
    QPointF pan,press,initial;
    bool dragging=false;
    double zoom=1;
    int selected=-1;
    QString prompt;
    QRectF plot() const {return QRectF(rect()).adjusted(59,38,-22,-35);}
    double scale() const {
        const auto box=plot();
        return zoom*.89*std::min(box.width()/std::max(1.e-9,bounds.width()),
                                 box.height()/std::max(1.e-9,bounds.height()));
    }
    QTransform mapping() const {
        auto focus=plot().center()+pan;
        QTransform t;t.translate(focus.x(),focus.y());t.scale(scale(),-scale());
        return t.translate(-bounds.center().x(),-bounds.center().y());
    }
    void grid(QPainter& p,const QTransform& t) {
        const auto box=plot(),world=t.inverted().mapRect(box);
        const auto ideal=70/scale();
        const double mag=std::pow(10.,std::floor(std::log10(ideal)));
        const double major=mag*(ideal<=mag?1:ideal<=2*mag?2:ideal<=5*mag?5:10);
        const int precision=std::clamp(int(-std::floor(std::log10(major))),0,8);
        p.setRenderHint(QPainter::Antialiasing,false);
        for(bool vertical:{false,true}){
            const auto low=vertical?world.left():world.top();
            const auto high=vertical?world.right():world.bottom();
            const auto first=std::floor(low/major);
            const int count=std::min(500,int(std::ceil((high-low)/major))+2);
            for(int i=0;i<5*count;++i){
                const auto n=(first+i/5.)*major;
                if(n<low||n>high)continue;
                const auto q=t.map(QPointF(n,n));
                p.setPen(QColor(n==0?"#96b3c5":i%5?"#edf3f7":"#dae6ee"));
                if(vertical)p.drawLine(QPointF(q.x(),box.top()),QPointF(q.x(),box.bottom()));
                else p.drawLine(QPointF(box.left(),q.y()),QPointF(box.right(),q.y()));
                if(i%5)continue;
                p.setPen(QColor("#547085"));
                auto area=vertical?QRectF(q.x()-40,box.bottom()+3,80,22):QRectF(1,q.y()-10,50,20);
                const auto label=QString::number(n,'f',precision);
                if(p.fontMetrics().horizontalAdvance(label)<=area.width())
                    p.drawText(area,vertical?Qt::AlignCenter:Qt::AlignRight|Qt::AlignVCenter,label);
            }
        }
        p.setPen(QColor("#c6d6e0"));p.drawRect(box);
        p.setRenderHint(QPainter::Antialiasing);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.fillRect(rect(),QColor("#f9fbfd"));
        p.setPen(QColor("#c5d6e1"));p.drawRect(rect().adjusted(0,0,-1,-1));
        if(!section){
            p.setPen(QColor("#536e83"));p.drawText(rect().adjusted(24,16,-24,-16),Qt::AlignCenter|Qt::TextWordWrap,prompt);
            return;
        }
        auto t=mapping();auto box=plot();
        QFont small=font();small.setPixelSize(11);p.setFont(small);
        p.fillRect(box,Qt::white);grid(p,t);
        p.save();p.setClipRect(box);
        for(size_t j=0;j<shapes.size();++j){
            const auto& part=section->parts[j];
            const bool focus=int(j)==selected;
            const auto outline=t.map(shapes[j]);
            auto color=QColor::fromRgb(part.rgb);
            auto ink=color.darker(150);
            if(ink.lightness()<45)ink=color.lighter(130);
            if(ink.lightness()>165)ink=ink.darker(150);
            QColor tint=color;tint.setAlpha(focus?145:83);
            p.fillPath(outline,tint);
            QColor hatch=ink;hatch.setAlpha(110);
            p.fillPath(outline,QBrush(hatch,j%2?Qt::BDiagPattern:Qt::FDiagPattern));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(focus?QColor("#ec662e"):ink,focus?3.:1.65));
            p.drawPath(outline);
        }
        const auto c=t.map(QPointF(section->center.x,section->center.y));
        if(principal&&section->iMax-section->iMin>1.e-9*section->iMax){
            const auto theta=.5*std::atan2(2*section->iuv,section->ivv-section->iuu);
            const auto r=2*std::hypot(box.width(),box.height());
            auto line=[&](QPointF direction,QColor color){
                p.setPen(QPen(color,1.5,Qt::DashLine));p.drawLine(c-r*direction,c+r*direction);
            };
            line({std::cos(theta),-std::sin(theta)},QColor("#824eaf"));
            line({std::sin(theta),std::cos(theta)},QColor("#0c8468"));
        }
        p.setBrush(Qt::white);p.setPen(QPen(QColor("#c64927"),2));
        p.drawEllipse(c,6,6);
        for(auto delta:{QPointF(11,0),QPointF(0,11)})p.drawLine(c-delta,c+delta);
        p.restore();
        small.setWeight(QFont::DemiBold);small.setPixelSize(12);p.setFont(small);
        p.setPen(QColor("#234760"));
        const QString label=section->uAxis+"  →    "+section->vAxis+"  ↑      /      mm";
        p.drawText(QRectF(15,1,170,35),Qt::AlignLeft|Qt::AlignVCenter,label);
        const auto size=QString::number(zoom*100,'f',0)+"%";
        p.drawText(QRectF(180,1,width()-196,35),Qt::AlignRight|Qt::AlignVCenter,
            section->axis+" = "+QString::number(section->offset,'g',10)+" mm     /     "+size);
    }
    void wheelEvent(QWheelEvent* event) override {
        if(section)zoomAt(std::pow(1.2,event->angleDelta().y()/120.),event->position());
        event->accept();
    }
    void mousePressEvent(QMouseEvent* event) override {
        if(!section||event->button()!=Qt::LeftButton)return;
        dragging=true;initial=pan;press=event->position();setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(dragging){pan=initial+event->position()-press;update();}
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(event->button()!=Qt::LeftButton||!dragging)return;
        dragging=false;unsetCursor();
        if(!section||(event->position()-press).manhattanLength()>4)return;
        auto q=mapping().inverted().map(event->position());
        for(int i=int(shapes.size())-1;i>=0;--i)if(shapes[i].contains(q)){pick(i);return;}
        pick(-1);
    }
    void mouseDoubleClickEvent(QMouseEvent*) override {fit();}
    void zoomAt(double factor,QPointF cursor) {
        auto next=std::clamp(zoom*factor,.5,80.);
        const auto delta=cursor-plot().center();
        pan=delta+(pan-delta)*(next/zoom);
        zoom=next;update();
    }
public:
    bool principal=false;
    std::function<void(int)> pick;
    Drawing(){
        setMinimumSize(415,300);
        setToolTip("Click a component to highlight it. Drag to pan, scroll to zoom, double-click to fit.");
    }
    void magnify(double factor){zoomAt(factor,plot().center());}
    void fit(){zoom=1;pan={};update();}
    void highlight(int row){selected=row;update();}
    void clear(const QString& message) {
        section=nullptr;shapes.clear();prompt=message;
        dragging=false;unsetCursor();selected=-1;update();
    }
    void showResult(const Section& s){
        section=&s;shapes.clear();bounds={};
        for(const auto& part:s.parts){
            QPainterPath path;
            for(const auto& loop:part.loops){
                bool first=true;
                for(const auto& edge:loop.edges){
                    for(auto point:edge.points){
                        if(first)path.moveTo(point.x,point.y);
                        else path.lineTo(point.x,point.y);
                        first=false;
                    }
                }
                path.closeSubpath();
            }
            bounds=bounds.united(path.boundingRect());
            shapes.push_back(std::move(path));
        }
        update();
    }
};

class SectionDialog final : public QDialog {
    const Assembly& source;
    const Build& model;
    SliceWorker worker;
    QTimer delay;
    quint64 generation=0;
    bool running=false;
    std::optional<Section> result;
    double low=0,high=0;
    QString axis="Z";
    Drawing* view=new Drawing;
    QComboBox* scope=new QComboBox;
    QButtonGroup* directions=new QButtonGroup(this);
    QDoubleSpinBox* position=new QDoubleSpinBox;
    QSlider* slider=new QSlider(Qt::Horizontal);
    QLabel *lo=new QLabel,*hi=new QLabel,*status=text("","muted"),*partsTitle=text("COMPONENTS","small");
    QTableWidget* table=new QTableWidget(0,3);
    QList<QLabel*> values,names;
    QCheckBox* axes=new QCheckBox("Principal axes");
    QList<QPushButton*> saveButtons;
    QPushButton* study=new QPushButton("Section study…");

    void message(const QString& value,bool error=false) {
        status->setText(value);status->setToolTip(value);
        status->setStyleSheet(error?"color:#a63d22":"color:#426175");
    }
    void reset(const QString& reason) {
        for(auto button:saveButtons)button->setEnabled(false);
        for(auto cell:values){cell->setText("—");cell->setToolTip({});}
        view->clear(reason);result.reset();table->setRowCount(0);
        partsTitle->setText("COMPONENTS");
        axes->setEnabled(false);
    }
    void syncSlider(){
        const QSignalBlocker block(slider);
        slider->setValue(qRound(std::clamp((position->value()-low)/(high-low),0.,1.)*slider->maximum()));
    }
    void schedule(){
        ++generation;syncSlider();
        study->setEnabled(false);
        reset("Computing the section…");message("Intersecting solids with the selected plane…");
        delay.start();
    }
    void changeRange(bool center){
        auto range=sectionRange(model,axis,scope->currentIndex());
        low=range.first;high=range.second;
        if(!std::isfinite(low)||!std::isfinite(high)||high<=low)
            throw std::runtime_error("The selected model has no extent on this axis.");
        lo->setText(QString::number(low,'g',6));hi->setText(QString::number(high,'g',6));
        lo->setToolTip(QString::number(low,'g',15));hi->setToolTip(QString::number(high,'g',15));
        const auto coordinate=QString("XYZ").indexOf(axis);
        const auto u=QString("YZX").mid(coordinate,1),v=QString("ZXY").mid(coordinate,1);
        names[2]->setText("CENTROID   "+u+"   /   mm");
        names[3]->setText("CENTROID   "+v+"   /   mm");
        names[4]->setText("I"+u+u);
        names[5]->setText("I"+v+v);
        names[6]->setText("I"+u+v);
        QSignalBlocker block(position);
        position->setSingleStep(std::clamp((high-low)/100,.00001,10.));
        if(center)position->setValue(std::midpoint(low,high));
        view->fit();schedule();
    }
    void refreshRange(bool center) {
        try{changeRange(center);}
        catch(const std::exception& e){
            ++generation;delay.stop();reset("Section unavailable");message(QString::fromUtf8(e.what()),true);
        }
    }
    void launch(){
        if(running)return;
        worker.axis=axis;worker.offset=position->value();worker.id=scope->currentIndex();
        worker.generation=generation;running=true;worker.start();
    }
    void ready(){
        worker.wait();running=false;
        if(worker.generation!=generation){
            if(!delay.isActive()&&high>low)launch();
            return;
        }
        study->setEnabled(true);
        if(!worker.result){
            reset("Could not calculate this section. Try a different offset.");
            message(worker.error,true);return;
        }
        if(worker.result->parts.empty()){
            reset("No material at this plane. Move the slider or choose another component.");
            message("The current plane has zero section area.");return;
        }
        result=std::move(worker.result);
        const auto& s=*result;
        auto populate=[&](int i,double n,int decimals=2){
            values[i]->setText(number(n,decimals));
            values[i]->setToolTip(QString::number(n,'g',15));
        };
        populate(0,s.area);populate(1,s.perimeter);
        populate(2,s.center.x,3);populate(3,s.center.y,3);
        populate(4,s.iuu);populate(5,s.ivv);populate(6,s.iuv);populate(7,s.iMin);populate(8,s.iMax);
        const auto count=int(s.parts.size());
        const bool unique=s.iMax-s.iMin>1.e-9*s.iMax;
        axes->setEnabled(unique);
        axes->setToolTip(unique?"Purple is the minimum moment axis. Green is the maximum moment axis.":
            "Principal directions are indeterminate when the moments coincide.");
        table->setRowCount(count);
        partsTitle->setText(QString("COMPONENTS   /   %1").arg(count));
        int regions=0,holes=0;
        for(int i=0;i<count;++i){
            const auto& part=s.parts[i];
            regions+=part.regions;
            holes+=std::count_if(part.loops.begin(),part.loops.end(),[](const auto& loop){return loop.hole;});
            auto name=new QTableWidgetItem(chip(part.rgb),component(part.id,part.name));
            name->setToolTip(QString("%1\nCentroid (%2, %3) mm").arg(part.name,number(part.center.x,3),number(part.center.y,3)));
            table->setItem(i,0,name);
            for(int j:{1,2}){
                const auto n=j==1?part.area:part.perimeter;
                auto m=new QTableWidgetItem(number(n));
                m->setToolTip(QString::number(n,'g',15));m->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                table->setItem(i,j,m);
            }
        }
        view->showResult(s);
        for(auto button:saveButtons)button->setEnabled(true);
        message(QString("Regions   %1      /      Holes   %2      /      Overlaps are counted per component.").arg(regions).arg(holes));
    }
    void save(const QString& ext){
        if(!result)return;
        const auto request=generation;
        QFileDialog dialog(this,"Save section "+ext.toUpper(),"Zerix-section."+ext,ext.toUpper()+" (*."+ext+")");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix(ext);
        if(dialog.exec()!=QDialog::Accepted||request!=generation||!result)return;
        const auto path=dialog.selectedFiles().first();
        if(!path.endsWith("."+ext,Qt::CaseInsensitive)){
            QMessageBox::warning(this,"Section","Choose a ."+ext+" filename.");return;
        }
        try{
            exportSection(*result,path);
            message("Saved "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Section export",QString::fromUtf8(e.what()));}
    }
    void toolbar(QVBoxLayout* root,int index){
        auto top=new QHBoxLayout;
        top->addWidget(text("Section properties","heading"));top->addSpacing(8);
        auto title=text(source.title,"muted");title->setToolTip(source.title);
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);top->addWidget(title,1);
        study->setToolTip("Compare parallel cuts across this component or assembly");
        top->addWidget(study);
        connect(study,&QPushButton::clicked,this,[this]{
            if(running||delay.isActive())return;
            try{
                if(auto offset=chooseSectionSample(this,source,model,axis,scope->currentIndex()))
                    position->setValue(*offset);
            }catch(const std::exception& e){message(QString::fromUtf8(e.what()),true);}
        });
        top->addSpacing(8);top->addWidget(text("SCOPE","small"));
        scope->addItem("All components");
        for(int i=0;i<int(source.parts.size());++i){
            const auto& c=source.parts[i];scope->addItem(chip(c.rgb),component(i+1,c.name));
        }
        scope->setAccessibleName("Scope");scope->setFixedWidth(244);scope->setCurrentIndex(index+1);
        top->addWidget(scope);
        connect(scope,&QComboBox::currentIndexChanged,this,[this]{refreshRange(false);});
        root->addLayout(top);
        auto panel=new QFrame;panel->setObjectName("inset");auto controls=new QHBoxLayout(panel);
        controls->setContentsMargins(12,9,12,9);controls->setSpacing(6);
        controls->addWidget(text("NORMAL","small"));
        for(int i=0;i<3;++i){
            auto btn=new QPushButton(QString("XYZ").mid(i,1));btn->setFixedWidth(34);
            btn->setObjectName("axisButton");btn->setCheckable(true);btn->setChecked(i==2);
            directions->addButton(btn,i);controls->addWidget(btn);
            connect(btn,&QPushButton::clicked,this,[this,btn]{
                if(axis!=btn->text()){axis=btn->text();refreshRange(true);}
            });
        }
        controls->addSpacing(10);
        slider->setRange(0,10000);slider->setAccessibleName("Plane offset");
        slider->setToolTip("Move the plane across the current scope.");
        for(auto v:{lo,hi})v->setObjectName("muted");
        controls->addWidget(lo);controls->addWidget(slider,1);controls->addWidget(hi);
        controls->addSpacing(8);
        position->setRange(-1.e9,1.e9);position->setDecimals(6);
        position->setKeyboardTracking(false);position->setSuffix(" mm");position->setFixedWidth(156);
        position->setToolTip("Signed world coordinate of the cutting plane.");
        position->setAccessibleName("World offset in mm");
        controls->addWidget(text("OFFSET","small"));controls->addWidget(position);
        auto center=new QPushButton("Midplane");
        controls->addWidget(center);root->addWidget(panel);
        connect(center,&QPushButton::clicked,this,[this]{position->setValue(std::midpoint(low,high));});
        connect(slider,&QSlider::valueChanged,this,[this](int n){
            position->setValue(std::lerp(low,high,double(n)/slider->maximum()));
        });
        connect(position,&QDoubleSpinBox::valueChanged,this,[this]{schedule();});
    }
    void readings(QVBoxLayout* side){
        auto panel=new QFrame;panel->setObjectName("inset");
        auto stats=new QGridLayout(panel);stats->setContentsMargins(15,13,15,12);
        stats->setHorizontalSpacing(16);stats->setVerticalSpacing(4);
        auto cell=[&](const QString& title){
            auto name=text(title,"small"),value=text("—","reading");
            name->setAlignment(Qt::AlignVCenter|Qt::AlignLeft);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            values.append(value);names.append(name);
        };
        cell("AREA   /   mm²");cell("PERIMETER   /   mm");cell("");cell("");
        for(int i=0;i<4;i++){
            const int row=3*(i/2);stats->setColumnStretch(i%2,1);
            stats->addWidget(names[i],row,i%2);
            stats->addWidget(values[i],row+1,i%2);stats->setRowMinimumHeight(row+2,6);
        }
        side->addWidget(panel);
        auto h=new QHBoxLayout;h->addWidget(partsTitle);h->addStretch();
        auto hint=text("Select a row to highlight","muted");h->addWidget(hint);
        side->addLayout(h);
        table->setAccessibleName("Section components");
        table->verticalHeader()->hide();table->setColumnCount(3);
        table->setHorizontalHeaderLabels({"Component","Area  /  mm²","Perim.  /  mm"});
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table->setColumnWidth(1,105);table->setColumnWidth(2,106);
        table->verticalHeader()->setDefaultSectionSize(28);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setMinimumHeight(113);table->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        side->addWidget(table,1);
        view->pick=[this](int row){
            if(row<0)table->clearSelection();
            else {table->selectRow(row);table->scrollToItem(table->item(row,0));}
        };
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{
            const auto rows=table->selectionModel()->selectedRows();
            view->highlight(rows.isEmpty()?-1:rows.front().row());
        });
        side->addWidget(text("CENTROIDAL AREA MOMENTS   /   mm⁴","small"));
        auto moments=new QFrame;moments->setObjectName("inset");
        auto grid=new QGridLayout(moments);grid->setContentsMargins(15,10,15,10);
        grid->setColumnStretch(1,1);grid->setVerticalSpacing(4);
        for(int i=0;i<5;++i){
            cell(i==3?"Minimum principal":i==4?"Maximum principal":"");
            auto l=names.last(),v=values.last();
            if(i==2)l->setToolTip("Signed product of area about the two centroidal axes.");
            l->setObjectName(i<3?"moment":"principal");v->setObjectName("value");
            v->setAlignment(Qt::AlignVCenter|Qt::AlignRight);
            if(i>2)l->setStyleSheet(i==3?"color:#824eaf":"color:#0c8468");
            grid->addWidget(l,i,0);grid->addWidget(v,i,1);
        }
        side->addWidget(moments);
    }
    void content(QVBoxLayout* root){
        auto body=new QHBoxLayout;body->setSpacing(14);
        auto left=new QVBoxLayout;left->setSpacing(6);left->addWidget(view,1);
        auto tools=new QHBoxLayout;
        auto mark=text("⊕  Centroid","small");mark->setStyleSheet("color:#b44324");
        tools->addWidget(mark);tools->addSpacing(10);tools->addWidget(axes);tools->addStretch();
        connect(axes,&QCheckBox::toggled,this,[this](bool on){view->principal=on;view->update();});
        auto less=new QPushButton("−"),more=new QPushButton("+"),fit=new QPushButton("Fit view");
        less->setAccessibleName("Zoom out");more->setAccessibleName("Zoom in");
        tools->addWidget(less);tools->addWidget(more);tools->addWidget(fit);left->addLayout(tools);
        connect(less,&QPushButton::clicked,this,[this]{view->magnify(.8);});
        connect(more,&QPushButton::clicked,this,[this]{view->magnify(1.25);});
        connect(fit,&QPushButton::clicked,this,[this]{view->fit();});
        auto dock=new QWidget;dock->setFixedWidth(403);
        auto side=new QVBoxLayout(dock);side->setContentsMargins(0,0,0,0);side->setSpacing(10);
        readings(side);body->addLayout(left,1);body->addWidget(dock);root->addLayout(body,1);
    }
    void footer(QVBoxLayout* root){
        auto row=new QHBoxLayout;status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        row->addWidget(status,1);
        auto close=new QPushButton("Close");
        row->addWidget(close);connect(close,&QPushButton::clicked,this,&QDialog::accept);
        for(QString ext:{"json","csv","svg","dxf"}){
            auto button=new QPushButton("Save "+ext.toUpper()+"…");
            if(ext=="dxf")button->setObjectName("primary");
            saveButtons.append(button);row->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,ext]{save(ext);});
        }
        root->addLayout(row);
    }
public:
    SectionDialog(QWidget* parent,const Assembly& a,const Build& b,int index)
        :QDialog(parent),source(a),model(b),worker(a,b){
        if(index < -1||index>=int(a.parts.size())||a.parts.empty())
            throw std::runtime_error("Select an assembly for section analysis.");
        setWindowTitle("Section properties   /   Zerix");resize(1230,735);
        setStyleSheet(R"(
            #axisButton:checked {background:#176985;color:white;border:1px solid #115875;}
            #inset {background:white;border:1px solid #c8d7e1;border-radius:5px;}
            #small {font-size:11px;font-weight:600;color:#476275;letter-spacing:1px;}
            #reading {font-size:19px;font-weight:600;color:#153b56;}
            #value {color:#153b56;font-weight:600;}
            #moment {color:#516d80;}
            #principal {font-weight:600;}
            QTableWidget {border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}
            QTableWidget::item {padding:3px;}
            QTableWidget::item:selected {background:#d1e8f1;color:#113e56;}
            QHeaderView::section {border:none;background:#203d54;color:white;padding:7px;}
            QSlider::groove:horizontal {height:5px;background:#d2e0e8;border-radius:2px;}
            QSlider::sub-page:horizontal {background:#298194;border-radius:2px;}
            QSlider::handle:horizontal {background:#136885;width:15px;margin:-5px 0;border-radius:7px;}
        )");
        auto root=new QVBoxLayout(this);root->setContentsMargins(18,14,18,14);root->setSpacing(12);
        toolbar(root,index);content(root);footer(root);
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(&worker,&QThread::finished,this,[this]{ready();},Qt::QueuedConnection);
        delay.setSingleShot(true);delay.setInterval(110);
        connect(&delay,&QTimer::timeout,this,[this]{launch();});
        refreshRange(true);delay.start(0);
    }
    ~SectionDialog() override {worker.wait();}

    void check(const QString& path){
        auto verify=[](bool pass){if(!pass)throw std::runtime_error("Section dialog check failed.");};
        auto settle=[&]{
            for(int i=0;i<8&&(running||delay.isActive());++i){
                if(!running){delay.stop();launch();}
                worker.wait();qApp->processEvents();
            }
            verify(!running&&!delay.isActive());
        };
        show();qApp->processEvents();settle();
        verify(result&&result->parts.size()==5&&saveButtons.last()->isEnabled());
        scope->setCurrentIndex(1);directions->button(0)->click();
        slider->setValue(5000);settle();
        verify(result&&result->axis=="X"&&result->parts.size()==1);
        position->setValue(high+1);settle();
        verify(!result&&!saveButtons.last()->isEnabled()&&table->rowCount()==0);
        scope->setCurrentIndex(0);directions->button(2)->click();
        position->setValue(13);delay.stop();launch();
        position->setValue(8);verify(!result&&!saveButtons.last()->isEnabled());
        settle();
        verify(result&&result->axis=="Z"&&result->offset==8&&table->rowCount()==5);
        verify(std::abs(result->center.x)<1.e-5&&std::abs(result->center.y)<1.e-5);
        view->pick(1);verify(table->selectionModel()->isRowSelected(1,QModelIndex()));
        view->pick(-1);view->magnify(1.25);view->fit();
        axes->click();axes->click();view->setFocus();qApp->processEvents();
        if(!path.isEmpty()&&!grab().save(path))throw std::runtime_error("Cannot save the section image.");
    }
};
}

void showSectionDialog(QWidget* parent,const Assembly& a,const Build& b,int index,const QString& screenshot) {
    SectionDialog dialog(parent,a,b,index);
    if(screenshot.isEmpty())dialog.exec();
    else dialog.check(screenshot);
}
}
