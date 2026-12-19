#include "SketchPad.h"
#include "branding.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using Points = std::vector<Vec>;
constexpr double limit = 10000;
constexpr int capacity = 256;
constexpr double epsilon = 1.e-7;
QPointF xy(Vec p) { return {p.x,p.y}; }
Vec vertex(QPointF p) { return {p.x(),p.y(),0}; }
double norm(QPointF p) { return std::hypot(p.x(),p.y()); }
double cross(QPointF a, QPointF b) { return a.x()*b.y()-a.y()*b.x(); }
QString number(double n) { return QString::number(n,'f',3); }

double side(QPointF a,QPointF b,QPointF p) {
    return cross(b-a,p-a)/norm(b-a);
}
struct Stats {
    double area=0, perimeter=0;
    QString error;
};
Stats analyze(const Points& points) {
    const int n=int(points.size());
    if(n<3) return {0,0,"Place at least three points."};
    if(n>capacity) return {0,0,"Keep at most 256 vertices."};
    auto p=[&](int i){return xy(points[i%n]);};
    for(int i=0;i<n;++i) {
        if(!(std::abs(p(i).x())<=limit && std::abs(p(i).y())<=limit) || points[i].z!=0)
            return {0,0,"Keep each XY coordinate within ±10,000 mm."};
        if(norm(p(i+1)-p(i))<.01)
            return {0,0,"Edge "+QString::number(i+1)+" is shorter than 0.01 mm."};
    }
    Stats out;
    for(int i=0;i<n;++i) {
        const auto a=p(i),b=p(i+1);
        // Keep the vertex clearance identical to the extrusion kernel tolerance.
        constexpr double gap=.0001;
        const auto bounds=QRectF(a,b).normalized().adjusted(-gap,-gap,gap,gap);
        for(int j=0;j<n;++j) {
            if(j==i||j==(i+1)%n)continue;
            const auto v=p(j),w=p(j+1);
            if(bounds.contains(v)&&std::abs(side(a,b,v))<=gap)
                return {0,0,QString("Point %1 touches edge %2.").arg(j+1).arg(i+1)};
            if(j>i&&(j+1)%n!=i && side(a,b,v)*side(a,b,w)<0 && side(v,w,a)*side(v,w,b)<0)
                return {0,0,QString("Edges %1 and %2 intersect.").arg(i+1).arg(j+1)};
        }
        out.area+=cross(a-p(0),b-p(0))/2;
        out.perimeter+=norm(b-a);
    }
    out.area=std::abs(out.area);
    if(out.area<=.00005)out.error="The profile must enclose an area.";
    return out;
}

class Canvas final : public QWidget {
public:
    Points points;
    int selected=-1;
    double step=5;
    bool snap=true,ortho=false;
    std::function<void()> changed;
    std::function<void(QString)> cursorInfo;
    Stats stats;
    struct Snapshot { Points points; int selected; };
    std::vector<Snapshot> past,future;
    explicit Canvas(const Points& initial) : points(initial) {
        setMinimumSize(380,310);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        selected=points.empty()?-1:0;
    }
    void fit() {
        hover=false;focus={};
        auto lo=QPointF(-40,-25), hi=QPointF(40,25);
        if(!points.empty()) {
            lo=hi=xy(points.front());
            for(auto q:points) {
                lo={std::min(q.x,lo.x()),std::min(q.y,lo.y())};
                hi={std::max(q.x,hi.x()),std::max(q.y,hi.y())};
            }
            focus=(lo+hi)*.5;
        }
        scale=std::clamp(std::min((width()-110)/std::max(hi.x()-lo.x(),1.),
                                  (height()-110)/std::max(hi.y()-lo.y(),1.)),.002,20000.);
        update();
    }
    QPointF screen(QPointF p) const {
        return {width()/2.+(p.x()-focus.x())*scale,height()/2.-(p.y()-focus.y())*scale};
    }
    QPointF world(QPointF p) const {
        return focus+QPointF(p.x()-width()/2.,height()/2.-p.y())/scale;
    }
    QPointF target(QPointF p,bool bypass=false) const {
        QPointF q=world(p);
        if(!bypass&&snap)q={std::round(q.x()/step)*step,std::round(q.y()/step)*step};
        else q={std::round(q.x()*10000.)/10000.,std::round(q.y()*10000.)/10000.};
        if(!bypass&&ortho&&!points.empty()) {
            const int i=dragging?(selected+int(points.size())-1)%int(points.size()):int(points.size())-1;
            const auto base=xy(points[i]);
            if(std::abs(q.x()-base.x())>=std::abs(q.y()-base.y()))q.setY(base.y());
            else q.setX(base.x());
        }
        return q;
    }
    void refresh() {
        stats=analyze(points);
        if(changed)changed();
        update();
    }
    void record() {
        if(past.size()>=256)past.erase(past.begin());
        past.push_back({points,selected});
        future.clear();
    }
    void history(bool redo) {
        auto& source=redo?future:past;
        auto& dest=redo?past:future;
        if(source.empty()||dragging)return;
        dest.push_back({points,selected});
        points=std::move(source.back().points);
        selected=source.back().selected;
        source.pop_back();
        refresh();
    }
    void select(int i) {
        selected=i;
        refresh();
    }
    void moveSelected(QPointF p) {
        if(selected<0||dragging||norm(p-xy(points[selected]))<1.e-9)return;
        record();
        points[selected]=vertex(p);
        refresh();
    }
    void insert(int index,QPointF q) {
        if(points.size()>=capacity||std::abs(q.x())>limit||std::abs(q.y())>limit)return;
        record();
        points.insert(points.begin()+index,vertex(q));
        select(index);
    }
    void midpoint() {
        if(selected<0||points.size()<2||dragging)return;
        insert(selected+1,(xy(points[selected])+xy(points[(selected+1)%points.size()]))*.5);
    }
    void remove(bool all) {
        if(selected<0||dragging)return;
        record();
        if(all)points.clear();else points.erase(points.begin()+selected);
        select(std::min(selected,int(points.size())-1));
    }
protected:
    void wheelEvent(QWheelEvent* e) override {
        hover=false;
        const auto old=world(e->position());
        scale=std::clamp(scale*std::pow(1.2,e->angleDelta().y()/120.),.002,20000.);
        focus+=old-world(e->position());
        update();
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(dragging||panning)return;
        setFocus();
        hover=false;update();
        press=e->position();
        if(e->button()==Qt::RightButton||e->button()==Qt::MiddleButton) {
            panning=true;setCursor(Qt::ClosedHandCursor);return;
        }
        if(e->button()!=Qt::LeftButton)return;
        int hit=-1;
        double best=9;
        for(int i=0;i<int(points.size());++i) {
            auto d=norm(screen(xy(points[i]))-press);
            if(d<best){best=d;hit=i;}
        }
        if(hit>=0) {
            select(hit);dragging=true;moved=false;
        } else {
            const auto q=target(press,e->modifiers()&Qt::AltModifier);
            for(int i=0;i<int(points.size());++i) {
                if(norm(xy(points[i])-q)<epsilon){select(i);return;}
            }
            insert(int(points.size()),q);
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const auto pos=e->position();
        if(panning) {
            focus+=world(press)-world(pos);
            press=pos;update();return;
        }
        auto q=target(pos,e->modifiers()&Qt::AltModifier);
        if(!dragging){
            hover=true;guide=screen(q);
            for(auto v:points)if(norm(screen(xy(v))-pos)<9){hover=false;q=xy(v);break;}
            update();
        }
        if(cursorInfo)cursorInfo("X   "+number(q.x())+"       Y   "+number(q.y())+"   mm");
        if(dragging&&(moved||norm(pos-press)>3)) {
            if(std::abs(q.x())>limit||std::abs(q.y())>limit)return;
            if(!moved){record();moved=true;}
            points[selected]=vertex(q);
            refresh();
        }
    }
    void leaveEvent(QEvent* e) override {
        hover=false;update();QWidget::leaveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton)dragging=false;
        else {panning=false;setCursor(Qt::CrossCursor);}
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Delete||e->key()==Qt::Key_Backspace)remove(false);
        else if(e->key()==Qt::Key_F)fit();
        else QWidget::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),QColor("#f1f6fa"));
        const double spacing=step*scale;
        double stride=spacing;
        while(stride<10)stride*=5;
        const auto o=screen({});
        p.setPen(QColor("#deebf2"));
        auto start=[&](double value){return value-std::floor(value/stride)*stride;};
        for(double x=start(o.x());x<width();x+=stride)p.drawLine(int(x),0,int(x),height());
        for(double y=start(o.y());y<height();y+=stride)p.drawLine(0,int(y),width(),int(y));
        p.setPen(QColor("#dca6a2"));p.drawLine(QPointF(0,o.y()),QPointF(width(),o.y()));
        p.setPen(QColor("#84bba6"));p.drawLine(QPointF(o.x(),0),QPointF(o.x(),height()));
        p.setRenderHint(QPainter::Antialiasing);
        QPolygonF path;
        for(auto q:points)path.append(screen(xy(q)));
        const bool ok=stats.error.isEmpty();
        p.setPen(QPen(QColor(ok||path.size()<3?"#185b7c":"#b94722"),2));
        p.setBrush(ok?QColor(98,173,210,75):QColor(215,102,57,38));
        if(path.size()>=3)p.drawPolygon(path);
        else if(path.size()==2)p.drawPolyline(path);
        if(path.size()>=2&&selected>=0) {
            const auto a=path[selected],b=path[(selected+1)%path.size()];
            p.setPen(QPen(QColor("#f1802e"),3));p.drawLine(a,b);
            const auto middle=(a+b)*.5;
            auto size=number(norm(a-b)/scale)+" mm";
            const double w=p.fontMetrics().horizontalAdvance(size)+16;
            if(norm(a-b)>w+20){
                QRectF box(middle.x()-w/2,middle.y()-11,w,22);
                p.setPen(Qt::NoPen);p.setBrush(QColor("#15354b"));p.drawRoundedRect(box,4,4);
                p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,size);
            }
        }
        for(int i=0;i<path.size();++i) {
            const auto q=path[i];
            p.setBrush(i==selected?QColor("#ed7623"):QColor("#ffffff"));
            p.setPen(QPen(QColor(i==selected?"#c65e15":"#1c5979"),1.8));
            const double radius=i==selected?5.5:4.2;
            p.drawEllipse(q,radius,radius);
            if(path.size()<=30||i==selected)p.drawText(q+QPointF(7,-7),QString::number(i+1));
        }
        if(hover && !panning && !dragging && points.size()<capacity) {
            p.setPen(QPen(QColor("#2a87a5"),1.5,Qt::DashLine));
            if(!path.isEmpty())p.drawLine(path.last(),guide);
            if(path.size()>=2)p.drawLine(guide,path.first());
            p.setBrush(QColor("#eafaff"));p.setPen(QPen(QColor("#2a87a5"),2));
            p.drawRect(QRectF(guide.x()-4,guide.y()-4,8,8));
        }
        p.setPen(QColor("#375971"));
        p.drawText(16,25,QString("XY    /    Grid %1 mm").arg(stride/scale));
        if(path.isEmpty())p.drawText(rect(),Qt::AlignCenter,"Click on the grid to start a profile");
        p.drawText(16,height()-15,"Right drag to pan     /     Wheel to zoom     /     F to fit");
    }
private:
    QPointF focus,press,guide;
    bool hover=false;
    double scale=4;
    bool dragging=false,panning=false,moved=false;
};

class Editor final : public QDialog {
public:
    Canvas* pad;
    QPushButton* acceptButton;
    QTableWidget* table;
    QDoubleSpinBox *x,*y;
    explicit Editor(QWidget* owner,const Points& initial) : QDialog(owner) {
        setWindowTitle("Zerix   /   Sketch profile");
        resize(1040,660);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto label=[](QString text,const char* style) {
            auto l=new QLabel(text);l->setObjectName(style);return l;
        };
        auto button=[](QString text) {
            auto b=new QPushButton(text);b->setAutoDefault(false);return b;
        };
        auto field=[] {
            auto spin=new QDoubleSpinBox;
            spin->setRange(-limit,limit);spin->setDecimals(4);spin->setKeyboardTracking(false);
            spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            spin->setAlignment(Qt::AlignRight);
            return spin;
        };
        auto bar=new QWidget;bar->setObjectName("bar");auto tools=new QHBoxLayout(bar);
        tools->addWidget(label("SKETCH   /   XY","heading"));tools->addStretch();
        auto undo=button("Undo"),redo=button("Redo"),fit=button("Fit"),clear=button("Clear");
        undo->setIcon(art::icon("undo"));redo->setIcon(art::icon("redo"));fit->setIcon(art::icon("fit"));
        undo->setShortcut(QKeySequence::Undo);redo->setShortcut(QKeySequence("Ctrl+Y"));
        for(auto b:{undo,redo,fit,clear})tools->addWidget(b);
        tools->addStretch();
        auto snap=new QCheckBox("Snap");snap->setChecked(true);
        auto step=new QComboBox;
        for(double value:{.01,.1,.25,.5,1.,2.,5.,10.,25.,50.,100.})
            step->addItem(QString::number(value)+" mm",value);
        step->setCurrentIndex(6);
        auto ortho=new QCheckBox("Orthogonal");
        tools->addWidget(snap);tools->addWidget(step);tools->addWidget(ortho);
        root->addWidget(bar);
        auto row=new QHBoxLayout;row->setSpacing(0);root->addLayout(row,1);
        pad=new Canvas(initial);row->addWidget(pad,1);
        auto panel=new QWidget;panel->setObjectName("panel");panel->setFixedWidth(302);
        auto sidebar=new QVBoxLayout(panel);sidebar->setContentsMargins(14,8,14,10);
        row->addWidget(panel);
        auto count=label("","section");
        sidebar->addWidget(count);
        table=new QTableWidget(0,2);table->setHorizontalHeaderLabels({"X   /   mm","Y   /   mm"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->setDefaultSectionSize(26);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setStyleSheet("QTableWidget {border:1px solid #d6e2eb;alternate-background-color:#eff6fa;}"
                             "QHeaderView::section {background:#dcebf2;padding:4px;border:none;}");
        sidebar->addWidget(table,1);
        auto pos=new QHBoxLayout;
        x=field();y=field();
        pos->addWidget(new QLabel("X"));pos->addWidget(x,1);
        pos->addWidget(new QLabel("Y"));pos->addWidget(y,1);
        sidebar->addLayout(pos);
        auto edit=new QHBoxLayout;
        auto insert=button("Split edge"),erase=button("Delete point");
        edit->addWidget(insert);edit->addWidget(erase);
        sidebar->addLayout(edit);
        sidebar->addWidget(label("CLOSED PROFILE","section"));
        auto values=label("","stat");
        sidebar->addWidget(values);
        auto note=label("","note");note->setWordWrap(true);note->setMinimumHeight(57);
        sidebar->addWidget(note);
        auto dock=new QWidget;dock->setObjectName("dock");
        auto footer=new QHBoxLayout(dock);
        auto coordinates=label("X   —       Y   —   mm","muted");
        auto cancel=button("Cancel");acceptButton=button("Use profile");
        acceptButton->setObjectName("primary");
        footer->addWidget(coordinates);footer->addStretch();
        footer->addWidget(cancel);footer->addWidget(acceptButton);
        root->addWidget(dock);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(acceptButton,&QPushButton::clicked,this,&QDialog::accept);
        connect(fit,&QPushButton::clicked,this,[this]{pad->fit();});
        connect(undo,&QPushButton::clicked,this,[this]{pad->history(false);});
        connect(redo,&QPushButton::clicked,this,[this]{pad->history(true);});
        connect(insert,&QPushButton::clicked,this,[this]{pad->midpoint();});
        connect(erase,&QPushButton::clicked,this,[this]{pad->remove(false);});
        connect(clear,&QPushButton::clicked,this,[this]{pad->remove(true);});
        connect(ortho,&QCheckBox::toggled,this,[this](bool on){pad->ortho=on;});
        connect(snap,&QCheckBox::toggled,this,[this](bool on){pad->snap=on;});
        connect(step,&QComboBox::currentIndexChanged,this,[this,step](int){pad->step=step->currentData().toDouble();pad->update();});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int i,int,int,int){
            if(i>=0&&i<int(pad->points.size()))pad->select(i);
        });
        auto commit=[this](bool horizontal) {
            if(pad->selected<0)return;
            auto p=xy(pad->points[pad->selected]);
            if(horizontal)p.setX(x->value());else p.setY(y->value());
            pad->moveSelected(p);
        };
        connect(x,&QDoubleSpinBox::valueChanged,this,[commit](double){commit(true);});
        connect(y,&QDoubleSpinBox::valueChanged,this,[commit](double){commit(false);});
        pad->cursorInfo=[coordinates](QString text){coordinates->setText(text);};
        pad->changed=[=,this]{
            const QSignalBlocker t(table),xs(x),ys(y);
            const int n=int(pad->points.size()),i=pad->selected;
            table->setRowCount(n);
            for(int j=0;j<n;++j) {
                for(int k=0;k<2;++k) {
                    auto cell=table->item(j,k);
                    if(!cell){
                        cell=new QTableWidgetItem;
                        cell->setTextAlignment(Qt::AlignCenter);
                        table->setItem(j,k,cell);
                    }
                    const auto p=pad->points[j];
                    cell->setText(QString::number(k?p.y:p.x,'f',4));
                }
            }
            if(i>=0) {
                table->setCurrentCell(i,0);
                x->setValue(pad->points[i].x);
                y->setValue(pad->points[i].y);
            } else {x->setValue(0);y->setValue(0);}
            count->setText(QString("VERTICES     %1 / 256").arg(n));
            undo->setEnabled(!pad->past.empty());redo->setEnabled(!pad->future.empty());
            erase->setEnabled(i>=0);insert->setEnabled(i>=0&&n>=2&&n<capacity);
            clear->setEnabled(n>0);x->setEnabled(i>=0);y->setEnabled(i>=0);
            auto& shape=pad->stats;
            const bool ok=shape.error.isEmpty();
            acceptButton->setEnabled(ok);
            values->setText(ok?QString("Area     %1 mm²\nPerimeter     %2 mm")
                              .arg(number(shape.area),number(shape.perimeter)):"Area     —\nPerimeter     —");
            note->setObjectName(!ok&&n>=3?"error":"note");
            note->style()->unpolish(note);note->style()->polish(note);
            note->setText(ok?"Click to append. Drag a point to move it. Hold Alt to bypass snap and ortho.":shape.error);
        };
        pad->refresh();pad->setFocus();
    }
protected:
    void showEvent(QShowEvent* e) override { QDialog::showEvent(e);pad->fit(); }
    void accept() override {
        if(analyze(pad->points).error.isEmpty())QDialog::accept();
    }
};
}

bool editSketch(QWidget* parent,std::vector<Vec>& points) {
    if(points.size()>capacity)throw std::runtime_error("Too many sketch vertices.");
    Editor dialog(parent,points);
    if(dialog.exec()!=QDialog::Accepted)return false;
    points=std::move(dialog.pad->points);
    return true;
}

void testSketchPad() {
    auto check=[](bool pass){if(!pass)throw std::runtime_error("Sketch editor regression");};
    Editor editor(nullptr,{});
    editor.show();
    auto pad=editor.pad;
    auto mouse=[pad](QEvent::Type type,QPointF xy) {
        const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
        const auto local=pad->screen(xy);
        QMouseEvent event(type,local,pad->mapToGlobal(local),button,
                          type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(pad,&event);
    };
    pad->ortho=true;
    for(QPointF p : {QPointF(0,0),QPointF(21,4),QPointF(20,10),QPointF(0,10)}) {
        mouse(QEvent::MouseButtonPress,p);mouse(QEvent::MouseButtonRelease,p);
    }
    check(editor.acceptButton->isEnabled()&&pad->stats.area==200&&pad->stats.perimeter==60);
    pad->ortho=false;
    mouse(QEvent::MouseButtonPress,{0,10});mouse(QEvent::MouseMove,{-5,10});mouse(QEvent::MouseButtonRelease,{-5,10});
    check(pad->stats.area==225);
    pad->history(false);check(pad->stats.area==200);
    editor.table->setCurrentCell(1,1);editor.x->setValue(30);
    check(pad->stats.area==250);
    pad->midpoint();check(pad->points.size()==5&&pad->stats.area==250);
    pad->remove(false);check(pad->points.size()==4&&pad->stats.area==250);
    pad->remove(true);check(!editor.acceptButton->isEnabled());
    pad->history(false);check(editor.acceptButton->isEnabled());
    pad->history(true);check(pad->points.empty());
    check(!analyze({{0,0},{3,3},{0,3},{3,0}}).error.isEmpty());
    check(!analyze({{0,0},{3,0},{2,0},{2,2}}).error.isEmpty());
    check(!analyze({{0,0},{3,0},{3,3},{0,0}}).error.isEmpty());
    check(analyze({{0,0},{0,3},{3,3},{3,0}}).error.isEmpty());
    check(!analyze({{0,0},{3,0},{3,3},{1,.00004},{0,3}}).error.isEmpty());
    editor.reject();
}
} // namespace zx
