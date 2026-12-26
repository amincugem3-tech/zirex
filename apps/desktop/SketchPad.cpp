#include "SketchPad.h"
#include "branding.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using Points = std::vector<Vec>;
using Rules = std::vector<Constraint>;
const QString linkedHint="Edit or unlink dimensions in Design parameters (Ctrl+Shift+D).";
const QStringList ruleNames={"Horizontal","Vertical","Fix X","Fix Y","Delta X","Delta Y","Length"};
bool axisRule(Rule r) { return r==Rule::Vertical || r==Rule::Horizontal; }
bool fixed(Rule r) { return r==Rule::FixX || r==Rule::FixY; }
QString concise(double value) {return QString::number(value,'g',7);}
QString reference(Constraint c){
    return fixed(c.rule)?QString("P%1").arg(c.a+1):QString("%1 → %2").arg(c.a+1).arg(c.b+1);
}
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
Stats analyze(const Points& points,bool lathe=false) {
    const int n=int(points.size());
    if(n<3) return {0,0,"Place at least three points."};
    if(n>capacity) return {0,0,"Keep at most 256 vertices."};
    auto p=[&](int i){return xy(points[i%n]);};
    for(int i=0;i<n;++i) {
        if(!(std::abs(p(i).x())<=limit && std::abs(p(i).y())<=limit) || points[i].z!=0)
            return {0,0,"Keep each XY coordinate within ±10,000 mm."};
        if(lathe){
            auto r=p(i).x();
            if(r<0||(r>0&&r<.0001))
                return {0,0,"Radius must be zero or at least 0.0001 mm."};
            if(r==0&&p(i+n-1).x()!=0&&p(i+1).x()!=0)
                return {0,0,"Use an edge along the axis instead of one isolated point."};
        }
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
    bool snap=true,ortho=false,lathe=false;
    std::function<void()> changed;
    std::function<void(QString)> cursorInfo;
    Stats stats;
    Rules rules;
    int dof=0, redundant=0, active=-1;
    QString warning;
    struct Snapshot { Points points; Rules rules; int selected,active,dof,redundant; };
    std::vector<Snapshot> past,future;
    const QMap<int,QString> links;
    int lastLinkedPoint=-1;
    explicit Canvas(const Points& initial,const Rules& initialRules,const QMap<int,QString>& links)
        :rules(initialRules),links(links) {
        for(auto it=links.cbegin();it!=links.cend();++it){
            if(it.key()<0||it.key()>=int(rules.size())||axisRule(rules[it.key()].rule))
                throw std::runtime_error("Missing or non-dimensional sketch link.");
            const auto& c=rules[it.key()];
            lastLinkedPoint=std::max({lastLinkedPoint,c.a,c.b});
        }
        install(solveSketch(initial,rules));
        setMinimumSize(360,310);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        selected=points.empty()?-1:0;
    }
    bool protectedRule(int i) const {return !links.isEmpty()&&i<=links.lastKey();}
    QString dimensionText(int i) const {
        return (links.contains(i)?"ƒ  ":"")+concise(rules[i].value);
    }
    void install(SolvedSketch solution) {
        points=std::move(solution.points);
        dof=solution.dof;redundant=solution.redundant;
        warning.clear();
    }
    void fail(const QString& reason) {
        warning=reason;
        if(changed)changed();
    }
    Snapshot snapshot() const { return {points,rules,selected,active,dof,redundant}; }
    void record() {
        if(past.size()>=256)past.erase(past.begin());
        past.push_back(snapshot());
        future.clear();
    }
    void history(bool redo) {
        auto& source=redo?future:past;
        auto& dest=redo?past:future;
        if(source.empty()||dragging)return;
        dest.push_back(snapshot());
        auto& state=source.back();
        rules=std::move(state.rules);
        selected=state.selected;active=state.active;
        install({std::move(state.points),state.dof,state.redundant});
        source.pop_back();
        refresh();
    }
    // A failed solve never mutates the accepted geometry, constraints or history.
    void revise(Points next,Rules proposed,int point,int current,bool protect=false) {
        if(dragging)return;
        try {
            auto result=solveSketch(next,proposed);
            if(protect && stats.error.isEmpty()) {
                auto error=analyze(result.points,lathe).error;
                if(!error.isEmpty()){fail("Change rejected. "+error);return;}
            }
            record();
            install(std::move(result));
            rules=std::move(proposed);
            selected=point;active=current;
            refresh();
        } catch(const std::exception& e){fail(QString::fromUtf8(e.what()));}
    }
    void addRules(const Rules& additions) {
        auto proposed=rules;
        for(auto r : additions) {
            const bool exists=std::any_of(proposed.begin(),proposed.end(),[&](const Constraint& c){
                return c.rule==r.rule && ((c.a==r.a && c.b==r.b)||(c.b==r.a && c.a==r.b));
            });
            if(!exists)proposed.push_back(r);
        }
        if(proposed.size()==rules.size()){
            fail(additions.empty()?"No edges within 1° of horizontal or vertical.":"Already defined. Select a constraint to edit it.");
            return;
        }
        const int row=int(proposed.size())-1;
        revise(points,std::move(proposed),selected,row,true);
    }
    void autoAxes() {
        Rules additions;
        int n=int(points.size());
        for(int i=0;i<n;++i){
            int j=(i+1)%n;
            auto d=xy(points[j])-xy(points[i]);
            double tol=norm(d)*.0174524064;
            if(tol<=0)continue;
            if(std::abs(d.y())<=tol)additions.push_back({Rule::Horizontal,i,j,0});
            else if(std::abs(d.x())<=tol)additions.push_back({Rule::Vertical,i,j,0});
        }
        addRules(additions);
    }
    void changeRule(double value) {
        if(active<0 || value==rules[active].value)return;
        if(links.contains(active)){fail(linkedHint);return;}
        auto proposed=rules;proposed[active].value=value;
        revise(points,std::move(proposed),selected,active,true);
    }
    void eraseRule() {
        if(active<0)return;
        // Deleting an earlier row would bind the formula to a different rule.
        if(protectedRule(active)){fail("This would remove or renumber a linked constraint. "+linkedHint);return;}
        auto proposed=rules;
        proposed.erase(proposed.begin()+active);
        revise(points,std::move(proposed),selected,-1);
    }
    void select(int i,int current=-1) {
        selected=i;active=current;warning.clear();
        if(changed)changed();
        update();
    }
    void moveSelected(QPointF p, int axis=0) {
        if(selected<0||norm(p-xy(points[selected]))<1.e-9)return;
        auto proposed=points;
        auto origin=xy(points[selected]);
        proposed[selected]=vertex(p);
        if(rules.empty()) {
            if(!dragging||!moved)record();
            points=std::move(proposed);warning.clear();
        } else {
            // Pin only the edited coordinate while solving. For a drag, try
            // both coordinates first, then slide along an available direction.
            auto attempt=[&](int mask){
                if((mask==1&&p.x()==origin.x())||(mask==2&&p.y()==origin.y()))return false;
                auto trial=rules;
                if(mask&1)trial.push_back({Rule::FixX,selected,selected,p.x()});
                if(mask&2)trial.push_back({Rule::FixY,selected,selected,p.y()});
                try {
                    const auto solved=solveSketch(proposed,trial);
                    auto result=solveSketch(solved.points,rules);
                    if(!dragging||!moved)record();
                    install(std::move(result));
                    return true;
                } catch(const std::exception&){return false;}
            };
            const int first=std::abs(p.x()-origin.x())>=std::abs(p.y()-origin.y())?1:2;
            if(!(axis?attempt(axis):attempt(3)||attempt(first)||attempt(3-first))){
                fail("Move blocked by constraints. Edit or remove a dimension first.");return;
            }
        }
        if(dragging)moved=true;
        refresh();
    }
    // Constraints refer to vertices. Splitting an edge keeps its dimension
    // between the original two endpoints, even if they are no longer adjacent.
    void insert(int index,QPointF q) {
        if(points.size()>=capacity||std::abs(q.x())>limit||std::abs(q.y())>limit)return;
        auto next=points;auto updated=rules;
        if(index<=lastLinkedPoint){fail("This would renumber a linked vertex. "+linkedHint);return;}
        next.insert(next.begin()+index,vertex(q));
        for(auto& c:updated){
            if(c.a>=index)++c.a;
            if(c.b>=index)++c.b;
        }
        revise(std::move(next),std::move(updated),index,-1);
    }
    void midpoint() {
        if(selected<0||points.size()<2||dragging)return;
        insert(selected+1,(xy(points[selected])+xy(points[(selected+1)%points.size()]))*.5);
    }
    void remove(bool all) {
        if(selected<0||dragging)return;
        if(!links.isEmpty()&&(all||selected<=lastLinkedPoint)){
            fail("This would remove or renumber a linked vertex. "+linkedHint);return;
        }
        if(all){revise({},{},-1,-1);return;}
        auto next=points;auto updated=rules;
        for(auto& c:updated){
            if(c.a==selected||c.b==selected){fail("Remove this point's constraints before deleting it.");return;}
            if(c.a>selected)--c.a;
            if(c.b>selected)--c.b;
        }
        next.erase(next.begin()+selected);
        revise(std::move(next),std::move(updated),std::min(selected,int(points.size())-2),-1);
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
            if(lathe)lo.setX(std::min(lo.x(),0.));
            focus=(lo+hi)*.5;
        }
        scale=std::clamp(std::min((width()-156)/std::max(hi.x()-lo.x(),1.),
                                  (height()-162)/std::max(hi.y()-lo.y(),1.)),.002,20000.);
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
        stats=analyze(points,lathe);
        if(changed)changed();
        update();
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
            if(points.size()>=3 && !(e->modifiers()&Qt::AltModifier)){
                for(int i=0;i<int(points.size());++i){
                    auto a=screen(xy(points[i])),b=screen(xy(points[(i+1)%points.size()]));
                    if(norm(a-b)>1 && QPointF::dotProduct(press-a,press-b)<0 && std::abs(side(a,b,press))<5){
                        select(i);return;
                    }
                }
            }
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
            moveSelected(q);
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
        if(lathe&&o.x()>0)p.fillRect(QRectF(0,0,std::min(o.x(),double(width())),height()),QColor("#faede8"));
        p.setPen(QColor("#deebf2"));
        auto start=[&](double value){return value-std::floor(value/stride)*stride;};
        for(double x=start(o.x());x<width();x+=stride)p.drawLine(int(x),0,int(x),height());
        for(double y=start(o.y());y<height();y+=stride)p.drawLine(0,int(y),width(),int(y));
        p.setPen(QColor("#dca6a2"));p.drawLine(QPointF(0,o.y()),QPointF(width(),o.y()));
        p.setPen(lathe?QPen(QColor("#137b75"),2,Qt::DashDotLine):QPen(QColor("#84bba6")));
        p.drawLine(QPointF(o.x(),0),QPointF(o.x(),height()));
        if(lathe&&o.x()>32&&o.x()<width()-24)p.drawText(QPointF(o.x()+5,50),"Z");
        p.setRenderHint(QPainter::Antialiasing);
        QPolygonF path;
        for(auto q:points)path.append(screen(xy(q)));
        const bool ok=stats.error.isEmpty();
        p.setPen(QPen(QColor(ok||path.size()<3?"#185b7c":"#b94722"),2));
        p.setBrush(ok?QColor(98,173,210,75):QColor(215,102,57,38));
        if(path.size()>=3)p.drawPolygon(path);
        else if(path.size()==2)p.drawPolyline(path);
        const int n=int(path.size());
        const QColor accent("#cc5a15"),ink("#176482"),green("#0c7566");
        if(n>=2 && selected>=0) {
            double winding=0;
            for(int i=0;i<n;++i)winding+=cross(path[i]-path[0],path[(i+1)%n]-path[0]);
            QFont small=font();small.setPixelSize(12);small.setWeight(QFont::DemiBold);p.setFont(small);
            auto caption=[&](QPointF center,QString text,QColor color){
                const double width=p.fontMetrics().horizontalAdvance(text)+12;
                QRectF box(center.x()-width*.5,center.y()-10,width,20);
                p.setPen(Qt::NoPen);p.setBrush(color);p.drawRoundedRect(box,4,4);
                p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,text);
            };
            std::vector<QString> flags(n),sizes(n);
            for(int j=0;j<int(rules.size());++j){
                const auto& r=rules[j];
                if(fixed(r.rule))continue;
                const int edge=(r.a+1)%n==r.b?r.a:(r.b+1)%n==r.a?r.b:-1;
                if(edge<0)continue;
                if(axisRule(r.rule))flags[edge]=(r.rule==Rule::Horizontal?"H":"V");
                else if(sizes[edge].isEmpty()||r.rule==Rule::Length)
                    sizes[edge]=(r.rule==Rule::DeltaX?"Δx  ":r.rule==Rule::DeltaY?"Δy  ":"")+dimensionText(j);
            }
            for(int i=0;i<n;++i) {
                const auto a=path[i],b=path[(i+1)%n];
                const bool hot=i==selected;
                if(hot){p.setPen(QPen(QColor("#f1802e"),3));p.drawLine(a,b);}
                const double len=norm(b-a);
                if(len<32 || (n>36&&!hot))continue;
                const auto mid=(a+b)*.5,dir=(b-a)/len;
                const auto normal=QPointF(-dir.y(),dir.x())*(winding<0?1.:-1.);
                if(!flags[i].isEmpty())caption(mid,flags[i],hot?accent:green);
                QString dim=sizes[i];
                if(dim.isEmpty()&&hot)dim=concise(len/scale)+" mm";
                if(dim.isEmpty())continue;
                auto offset=normal*(34.+std::abs(normal.x())*12.);
                auto color=hot?accent:ink;
                p.setPen(QPen(color,1));
                p.drawLine(a+normal*9,a+offset+normal*6);
                p.drawLine(b+normal*9,b+offset+normal*6);
                p.drawLine(a+offset,b+offset);
                for(double sign:{-1.,1.}){
                    auto pt=(sign<0?b:a)+offset;
                    p.drawLine(pt,pt+dir*sign*7+normal*3);
                    p.drawLine(pt,pt+dir*sign*7-normal*3);
                }
                caption(mid+offset,dim,color);
            }
            if(active>=0){
                const auto& c=rules[active];
                if(!fixed(c.rule)&&((c.a+1)%n!=c.b)&&((c.b+1)%n!=c.a)){
                    const auto a=path[c.a],b=path[c.b];
                    p.setPen(QPen(accent,1.8,Qt::DashLine));p.drawLine(a,b);
                    caption((a+b)*.5,axisRule(c.rule)?ruleNames[int(c.rule)]:dimensionText(active)+" mm",accent);
                }
            }
            p.setFont(font());
        }
        for(const auto& r:rules)if(fixed(r.rule)){
            const auto v=path[r.a];
            p.setPen(QPen(green,2));
            if(r.rule==Rule::FixX)p.drawLine(v+QPointF(-9,-7),v+QPointF(-9,9));
            else p.drawLine(v+QPointF(-9,9),v+QPointF(7,9));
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
        p.drawText(16,25,(lathe?QString("X = Radius    /    Y = Height    /    Grid %1 mm"):QString("XY    /    Grid %1 mm")).arg(stride/scale));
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
    QDoubleSpinBox *x,*y,*dimension;
    QTableWidget* constraints;
    QComboBox* type;
    QSpinBox* endpoint;
    QPushButton *add,*change,*eraseRule,*autoAxes,*pin;
    explicit Editor(QWidget* owner,const Points& initial,const Rules& rules={},bool lathe=false,
                    const QMap<int,QString>& links={}) : QDialog(owner) {
        setWindowTitle("Zerix   /   Sketch profile");
        resize(1200,660);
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
        tools->addWidget(label(lathe?"LATHE   /   R–Z":"SKETCH   /   XY","heading"));tools->addStretch();
        auto undo=button("Undo"),redo=button("Redo"),fit=button("Fit"),clear=button("Clear all");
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
        pad=new Canvas(initial,rules,links);pad->lathe=lathe;
        auto panel=new QWidget;panel->setObjectName("panel");panel->setFixedWidth(260);
        auto sidebar=new QVBoxLayout(panel);sidebar->setContentsMargins(14,8,14,10);
        row->addWidget(panel);
        auto count=label("","section");
        sidebar->addWidget(count);
        table=new QTableWidget(0,2);table->setHorizontalHeaderLabels({lathe?"X   /   Radius":"X   /   mm",lathe?"Y   /   Height":"Y   /   mm"});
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
        auto note=label("","note");note->setWordWrap(true);note->setMinimumHeight(83);
        note->setTextFormat(Qt::PlainText);
        sidebar->addWidget(note);
        row->addWidget(pad,1);
        auto right=new QWidget;right->setObjectName("panel");right->setFixedWidth(294);
        auto inspector=new QVBoxLayout(right);inspector->setContentsMargins(12,8,12,10);inspector->setSpacing(6);
        row->addWidget(right);
        auto status=label("","stat");
        auto header=label("","section");
        inspector->addWidget(header);inspector->addWidget(status);
        auto shortcuts=new QHBoxLayout;
        autoAxes=button("Auto H / V");pin=button("Pin XY");
        autoAxes->setToolTip("Make edges within 1° of horizontal or vertical axis-aligned.");
        pin->setToolTip("Keep both coordinates of the selected point fixed.");
        shortcuts->addWidget(autoAxes);shortcuts->addWidget(pin);inspector->addLayout(shortcuts);
        auto target=new QHBoxLayout;
        auto start=label("","muted");
        start->setMinimumWidth(140);
        endpoint=new QSpinBox;endpoint->setPrefix("P");endpoint->setMinimum(1);
        endpoint->setToolTip("Second endpoint for a new constraint");
        target->addWidget(start);target->addWidget(endpoint,1);inspector->addLayout(target);
        auto create=new QHBoxLayout;
        type=new QComboBox;type->addItems(ruleNames);type->setCurrentIndex(int(Rule::Length));
        type->setToolTip("Dimensions start at the current measurement. Deltas equal end minus start.");
        add=button("Add");
        create->addWidget(type,1);create->addWidget(add);inspector->addLayout(create);
        constraints=new QTableWidget(0,3);
        constraints->setHorizontalHeaderLabels({"Rule","Points","mm"});
        constraints->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        constraints->verticalHeader()->setDefaultSectionSize(26);
        constraints->verticalHeader()->hide();
        constraints->setEditTriggers(QAbstractItemView::NoEditTriggers);
        constraints->setSelectionBehavior(QAbstractItemView::SelectRows);
        constraints->setSelectionMode(QAbstractItemView::SingleSelection);
        constraints->setShowGrid(false);constraints->setAlternatingRowColors(true);
        constraints->setStyleSheet(table->styleSheet());
        constraints->setMinimumHeight(110);
        inspector->addWidget(constraints,1);
        auto active=label("","muted");inspector->addWidget(active);
        auto fields=new QHBoxLayout;
        dimension=field();dimension->setDecimals(6);
        change=button("Update");eraseRule=button("Remove");
        fields->addWidget(dimension,1);fields->addWidget(change);fields->addWidget(eraseRule);
        inspector->addLayout(fields);
        auto setAdd=[this,start]{
            bool single=fixed(Rule(type->currentIndex()));
            int a=pad->selected;
            int n=int(pad->points.size());
            endpoint->setEnabled(!single&&n>=2);
            start->setText(a<0?"Select a point":single?QString("Point %1").arg(a+1):QString("Point %1    →    To").arg(a+1));
            add->setEnabled(a>=0&&(single||(n>1&&a+1!=endpoint->value())));
        };
        connect(type,&QComboBox::currentIndexChanged,this,setAdd);
        connect(endpoint,&QSpinBox::valueChanged,this,setAdd);
        connect(pin,&QPushButton::clicked,this,[this]{
            const int i=pad->selected;
            if(i<0)return;
            auto p=pad->points[i];
            pad->addRules({{Rule::FixX,i,i,p.x},{Rule::FixY,i,i,p.y}});
        });
        connect(autoAxes,&QPushButton::clicked,this,[this]{pad->autoAxes();});
        connect(add,&QPushButton::clicked,this,[this]{
            Rule kind=Rule(type->currentIndex());
            int a=pad->selected,b=fixed(kind)?a:endpoint->value()-1;
            if(a<0||b<0||b>=int(pad->points.size()))return;
            auto p=xy(pad->points[a]),d=xy(pad->points[b])-p;
            double value=0;
            switch(kind) {
            case Rule::Length:value=norm(d);break;
            case Rule::FixX:value=p.x();break;
            case Rule::FixY:value=p.y();break;
            case Rule::DeltaX:value=d.x();break;
            case Rule::DeltaY:value=d.y();break;
            default:break;
            }
            pad->addRules({{kind,a,b,value}});
        });
        connect(constraints,&QTableWidget::currentCellChanged,this,[this](int i,int,int,int){
            if(i>=0&&i<int(pad->rules.size()))pad->select(pad->rules[i].a,i);
        });
        connect(change,&QPushButton::clicked,this,[this]{pad->changeRule(dimension->value());});
        connect(eraseRule,&QPushButton::clicked,this,[this]{pad->eraseRule();});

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
            pad->moveSelected(p,horizontal?1:2);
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
            erase->setEnabled(i>=0&&i>pad->lastLinkedPoint);
            insert->setEnabled(i>=0&&n>=2&&n<capacity&&i+1>pad->lastLinkedPoint);
            clear->setEnabled(n>0&&pad->links.isEmpty());
            for(auto b:{erase,insert,clear})
                b->setToolTip(!pad->links.isEmpty()&&!b->isEnabled()?linkedHint:QString{});
            x->setEnabled(i>=0);y->setEnabled(i>=0);
            auto& shape=pad->stats;
            const bool ok=shape.error.isEmpty();
            acceptButton->setEnabled(ok);
            values->setText(ok?QString("Area     %1 mm²\nPerimeter     %2 mm")
                              .arg(number(shape.area),number(shape.perimeter)):"Area     —\nPerimeter     —");
            bool warn=!pad->warning.isEmpty();
            note->setObjectName(warn||(!ok&&n>=3)?"error":"note");
            note->style()->unpolish(note);note->style()->polish(note);
            const auto help=pad->links.isEmpty()?
                QString("Select an edge or point. Add a rule, then edit its value with Update. Click empty space to append."):
                "ƒ   Linked rows and their vertex numbers are fixed. "+linkedHint;
            note->setText(warn?pad->warning:ok?help:shape.error);
            note->setToolTip(note->text());
            const QSignalBlocker block(constraints),to(endpoint);
            int r=int(pad->rules.size());
            const int current=pad->active;
            endpoint->setRange(1,std::max(n,1));endpoint->setValue(n>1?(i+1)%n+1:1);
            setAdd();
            autoAxes->setEnabled(n>=2);pin->setEnabled(i>=0);
            header->setText(QString("CONSTRAINTS     %1 / 512").arg(r));
            auto free=pad->dof;
            status->setText((n==0?"Sketch empty":free?QString("%1 degrees of freedom").arg(free):QString("Fully constrained"))
                            +(pad->redundant?QString("   ·   %1 dependent").arg(pad->redundant):""));
            status->setStyleSheet(!free&&n?"color:#0c7566;font-size:13px;":"font-size:13px;");
            status->setToolTip("Degrees of freedom use the local constraint rank. Dependent rows add no independent direction here.");
            constraints->setRowCount(r);
            for(int j=0;j<r;++j){
                const auto& c=pad->rules[j];
                const bool linked=pad->links.contains(j);
                QStringList cells{ruleNames[int(c.rule)],reference(c),axisRule(c.rule)?"—":pad->dimensionText(j)};
                const auto hint=linked?"ƒ   "+pad->links.value(j)+"\n"+linkedHint:cells.join("   ");
                for(int k=0;k<3;++k){
                    auto cell=constraints->item(j,k);
                    if(!cell){
                        cell=new QTableWidgetItem;
                        cell->setTextAlignment(Qt::AlignCenter);
                        constraints->setItem(j,k,cell);
                    }
                    cell->setText(cells[k]);cell->setToolTip(hint);
                    if(linked)cell->setForeground(QColor("#07645d"));
                }
            }
            const bool numeric=current>=0&&!axisRule(pad->rules[current].rule);
            const bool linked=pad->links.contains(current);
            const bool protectedRow=current>=0&&pad->protectedRule(current);
            dimension->setEnabled(numeric);dimension->setReadOnly(linked);
            dimension->setToolTip(linked?pad->links.value(current):QString{});
            dimension->setStyleSheet(linked?"color:#08665d;background:#e6f4f2;":"");
            change->setEnabled(numeric&&!linked);change->setToolTip(linked?linkedHint:QString{});
            eraseRule->setEnabled(current>=0&&!protectedRow);
            eraseRule->setToolTip(protectedRow?"This would remove or renumber a linked row. "+linkedHint:QString{});
            if(current>=0){
                constraints->setCurrentCell(current,0);
                const auto& c=pad->rules[current];
                active->setText(linked?active->fontMetrics().elidedText("ƒ   "+pad->links.value(current),Qt::ElideRight,260):
                    ruleNames[int(c.rule)]+"    ·    "+reference(c)+(numeric?"    /    mm":""));
                auto bound=fixed(c.rule)?limit:3.*limit;
                dimension->setRange(c.rule==Rule::Length?.000001:-bound,bound);
                dimension->setValue(c.value);
            } else {
                constraints->setCurrentCell(-1,-1);
                active->setText("Select a rule to edit or remove it");
            }
            active->setToolTip(linked?pad->links.value(current):QString{});
            if(!numeric)dimension->clear();
        };
        pad->refresh();pad->setFocus();
    }
protected:
    void showEvent(QShowEvent* e) override { QDialog::showEvent(e);pad->fit(); }
    void accept() override {
        if(analyze(pad->points,pad->lathe).error.isEmpty())QDialog::accept();
    }
};
}

bool editSketch(QWidget* parent,std::vector<Vec>& points,Rules& rules,bool lathe,const QMap<int,QString>& links) {
    if(points.size()>capacity)throw std::runtime_error("Too many sketch vertices.");
    Editor dialog(parent,points,rules,lathe,links);
    if(dialog.exec()!=QDialog::Accepted)return false;
    points=std::move(dialog.pad->points);
    rules=std::move(dialog.pad->rules);
    return true;
}

void screenshotSketchPad(const QString& path) {
    Editor editor(nullptr,{{0,0},{80,0},{80,16},{48,16},{48,40},{24,40},{24,54},{0,54}},
        {{Rule::Horizontal,0,1},{Rule::Vertical,1,2},{Rule::Horizontal,2,3},{Rule::Vertical,3,4},
         {Rule::Horizontal,4,5},{Rule::Vertical,5,6},{Rule::Horizontal,6,7},{Rule::Vertical,7,0},
         {Rule::FixX,0,0,0},{Rule::FixY,0,0,0},{Rule::Length,0,1,80},{Rule::Length,1,2,16},
         {Rule::Length,2,3,32},{Rule::Length,3,4,24},{Rule::Length,4,5,24},{Rule::Length,5,6,14}});
    editor.resize(1290,702);
    editor.show();QApplication::processEvents();
    editor.pad->select(0,10);editor.pad->fit();
    QApplication::processEvents();
    if(!editor.grab().save(path))throw std::runtime_error("Cannot save the sketch image.");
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
    // Build a fully dimensioned rectangle with real inspector controls.
    pad->history(false);
    editor.table->setCurrentCell(1,0);editor.x->setValue(20);
    editor.autoAxes->click();
    check(pad->rules.size()==4&&pad->dof==4);
    pad->select(0);editor.pin->click();
    check(pad->rules.size()==6&&pad->dof==2);
    mouse(QEvent::MouseButtonPress,{10,0});mouse(QEvent::MouseButtonRelease,{10,0});
    check(pad->selected==0&&pad->points.size()==4&&editor.endpoint->value()==2);
    editor.type->setCurrentIndex(int(Rule::Length));editor.add->click();
    check(pad->rules.size()==7&&pad->dof==1&&editor.change->isEnabled());
    editor.dimension->setValue(40);editor.change->click();
    check(std::abs(pad->stats.area-400)<1.e-5);
    int prior=int(pad->past.size());
    editor.add->click();
    check(!pad->warning.isEmpty()&&int(pad->past.size())==prior);
    editor.table->setCurrentCell(1,0);editor.add->click();
    check(pad->rules.size()==8&&pad->dof==0);
    editor.constraints->setCurrentCell(6,0);
    check(pad->selected==0&&editor.dimension->value()==40);
    editor.dimension->setValue(50);editor.change->click();
    check(std::abs(pad->stats.area-500)<1.e-5);
    // Incompatible rules and deleting a constrained point leave history intact.
    prior=int(pad->past.size());
    editor.x->setValue(8);
    check(!pad->warning.isEmpty()&&editor.x->value()==0);
    editor.type->setCurrentIndex(int(Rule::Vertical));editor.add->click();
    check(!pad->warning.isEmpty()&&pad->rules.size()==8);
    pad->remove(false);
    check(!pad->warning.isEmpty()&&int(pad->past.size())==prior&&pad->points.size()==4);
    pad->midpoint();
    check(pad->points.size()==5&&pad->rules[6].b==2&&pad->dof==2);
    pad->remove(false);
    check(pad->points.size()==4&&pad->rules[6].b==1&&pad->dof==0);
    editor.constraints->setCurrentCell(6,1);editor.eraseRule->click();
    check(pad->rules.size()==7&&pad->dof==1);
    pad->history(false);check(pad->rules.size()==8&&pad->dof==0);
    pad->history(true);check(pad->rules.size()==7&&pad->dof==1);
    // Drag a free coordinate while the other one is locked.
    mouse(QEvent::MouseButtonPress,{50,0});mouse(QEvent::MouseMove,{55,5});
    mouse(QEvent::MouseMove,{60,5});mouse(QEvent::MouseButtonRelease,{60,5});
    check(std::abs(pad->stats.area-600)<1.e-5&&pad->dof==1);
    pad->history(false);check(std::abs(pad->stats.area-500)<1.e-5);
    pad->select(0);editor.endpoint->setValue(3);editor.type->setCurrentIndex(int(Rule::DeltaX));
    editor.add->click();check(pad->rules.back().b==2&&pad->dof==0);
    editor.dimension->setValue(36);editor.change->click();
    check(std::abs(pad->stats.area-360)<1.e-5);
    pad->remove(true);check(pad->rules.empty()&&pad->points.empty());
    pad->history(false);check(pad->rules.size()==8&&std::abs(pad->stats.area-360)<1.e-5);

    check(!analyze({{-1,0},{2,0},{2,2},{-1,2}},true).error.isEmpty());
    check(!analyze({{0,0},{2,0},{2,2}},true).error.isEmpty());
    check(analyze({{0,0},{2,0},{2,2},{0,2}},true).error.isEmpty());
    editor.reject();

    // A formula owns its row and its vertex references. Other dimensions and
    // appended geometry still participate in the ordinary local undo stack.
    Editor linked(nullptr,{{0,0},{40,0},{40,20},{0,20}},
        {{Rule::FixX,0,0,0},{Rule::DeltaX,0,1,40},{Rule::DeltaY,0,3,20}},false,{{1,"span / 2"}});
    auto canvas=linked.pad;
    linked.constraints->setCurrentCell(1,0);
    check(linked.dimension->isReadOnly()&&!linked.change->isEnabled()&&!linked.eraseRule->isEnabled());
    check(linked.constraints->item(1,2)->text().contains("ƒ")&&linked.constraints->item(1,2)->toolTip().contains("span / 2"));
    canvas->changeRule(50);canvas->eraseRule();canvas->remove(true);canvas->midpoint();
    check(canvas->past.empty()&&canvas->points.size()==4&&canvas->rules[1].value==40);
    linked.constraints->setCurrentCell(0,0);
    check(linked.change->isEnabled()&&!linked.eraseRule->isEnabled());
    canvas->eraseRule();check(canvas->rules.size()==3&&canvas->warning.contains("Ctrl+Shift+D"));
    linked.constraints->setCurrentCell(2,0);
    check(linked.change->isEnabled()&&linked.eraseRule->isEnabled()&&!linked.dimension->isReadOnly());
    linked.dimension->setValue(24);linked.change->click();check(canvas->rules.back().value==24);
    linked.eraseRule->click();check(canvas->rules.size()==2);
    canvas->history(false);check(canvas->rules.size()==3);
    canvas->history(true);check(canvas->rules.size()==2&&canvas->rules.at(1).value==40);
    canvas->select(1);canvas->midpoint();check(canvas->points.size()==5);
    canvas->remove(false);check(canvas->points.size()==4);
    canvas->addRules({{Rule::Horizontal,0,1}});
    check(canvas->rules.size()==3&&canvas->rules[1].value==40);
    linked.reject();
}
} // namespace zx
