#include "FitWindowDialog.h"
#include "adapters/FitWindow.h"
#include "adapters/FitScan.h"
#include "adapters/Parameters.h"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using Json=QJsonObject;
const QColor navy("#102d40"),ink("#18374c"),muted("#526e84"),aqua("#83e9de"),ice("#c4dbe8");
const QColor pass("#027263"),fail("#ae3e24"),paper("#ecf3f7");
constexpr double eps=1e-10;
QString decimal(double n,int digits=6,bool sign=false){
    if(std::abs(n)<1e-11)n=0;
    const auto body=(std::abs(n)>=1e5||(n!=0&&std::abs(n)<.5*std::pow(.1,digits)))?
        QString::number(n,'g',6):QString::number(n,'f',digits);
    return (sign&&n>0?"+":"")+body;
}
QString temp(double v){return QString::number(v,'g',6);}
QString margin(double mm){return decimal(mm*1000,4,true)+" µm";}
QString interval(const Json& r){
    if(!r["feasible"].toBool())return "No common diameter change";
    return decimal(r["minBoreChangeUm"].toDouble(),4,true)+" to "+
           decimal(r["maxBoreChangeUm"].toDouble(),4,true)+" µm";
}
QString adjustment(const Json& r){
    if(!r["feasible"].toBool())return "Limits conflict";
    if(!r["stepFeasible"].toBool())return "No step fits";
    if(r["meetsWindow"].toBool())return "Keep current Ø";
    return decimal(r["recommendedChangeUm"].toDouble(),3,true)+" µm";
}
QString explanation(const Json& r){
    if(!r["feasible"].toBool())return "Changing the bore alone cannot satisfy both limits. Review tolerances and operating conditions.";
    if(!r["stepFeasible"].toBool())return "No multiple of this step falls in the interval. Try a finer diameter step.";
    return "Nominal bore Ø "+decimal(r["recommendedDiameterMm"].toDouble())+" mm. Recheck the full assembly before changing the model.";
}
QString part(const Json& r,QString role){
    const auto s=r["settings"].toObject();
    return "Ø "+decimal(r[role+"DiameterMm"].toDouble(),4)+" mm     /     "+
        temp(s[role+"LowUm"].toDouble())+" to "+temp(s[role+"HighUm"].toDouble())+" µm     /     "+
        temp(s[role+"PpmK"].toDouble())+" ppm/K";
}
QString identity(const Json& r,QString role){
    return QString::number(r[role+"Id"].toInt())+" · F"+QString::number(r[role+"Face"].toInt())+
        "   "+r[role+"Name"].toString();
}
void draw(QPainter& p,QRectF box,QString text,int px,QColor color=ink,bool bold=false,
          Qt::Alignment align=Qt::AlignLeft){
    auto f=p.font();f.setPixelSize(px);f.setWeight(bold?QFont::DemiBold:QFont::Normal);
    p.setFont(f);p.setPen(color);
    p.drawText(box,int(align|Qt::AlignVCenter)|Qt::TextSingleLine,
               p.fontMetrics().elidedText(text.simplified(),Qt::ElideRight,int(box.width())));
}
QPointF corner(int i){return {double(i%2),double(i/2)};}
// x tracks shaft temperature and y tracks bore temperature. The two margins
// are affine on this unit square, including reversed or constant ranges.
struct Plane {
    double start,x,y;
    Plane(const QJsonArray& rows,QString key){
        auto at=[&](int i){return rows.at(i).toObject()[key].toDouble();};
        start=at(0);x=at(1)-start;y=at(2)-start;
    }
    double at(const QPointF& point)const{return start+x*point.x()+y*point.y();}
    QPolygonF outside(const QPolygonF& region)const{
        QPolygonF out;
        if(region.isEmpty())return out;
        QPointF prev=region.last();
        for(auto point:region){
            const auto a=at(prev)+eps,b=at(point)+eps;
            if((a<0)!=(b<0))out<<prev+(point-prev)*(a/(a-b));
            if(b<0)out<<point;
            prev=point;
        }
        return out;
    }
};
QRectF area(QSize size){return {70.,74.,size.width()-100.,size.height()-224.};}
void map(QPainter& p,QSize size,const Json& report,QPointF cursor,bool focused){
    const int w=size.width(),h=size.height();
    p.save();p.setRenderHint(QPainter::Antialiasing);p.fillRect(0,0,w,h,navy);
    const auto rows=report["corners"].toArray();
    if(rows.size()!=4){
        draw(p,{20.,0.,w-40.,double(h)},"Check the clearance limits and temperature inputs.",14,ice,true,Qt::AlignHCenter);
        p.restore();return;
    }
    const Plane lower(rows,"lowerMarginMm"),upper(rows,"upperMarginMm");
    const auto box=area(size);
    const QTransform toScreen(box.width(),0,0,-box.height(),box.left(),box.bottom());
    const QPolygonF square{corner(0),corner(1),corner(3),corner(2)};
    const auto below=lower.outside(square),above=upper.outside(square);
    // Clip each half-plane separately. A tolerance range can be wider than
    // the whole specification, so both failures can occur at one location.
    auto region=[&](const QPolygonF& polygon,QColor dark,QColor light){
        if(polygon.size()<3)return;
        QLinearGradient g(box.bottomRight(),box.topLeft());g.setColorAt(0,dark);g.setColorAt(1,light);
        p.setBrush(g);p.setPen(QPen(QColor("#c1e1ea"),1.1));p.drawPolygon(toScreen.map(polygon));
    };
    region(square,"#095565","#18a590");
    region(below,"#ba472d","#773c48");
    region(above,"#405482","#597bc3");
    region(upper.outside(below),"#813e69","#b35587");
    const auto sx=Plane(rows,"shaftDeltaC"),hy=Plane(rows,"holeDeltaC");
    for(int i=0;i<5;++i){
        double t=i*.25;
        auto at=toScreen.map(QPointF(t,t));
        p.setPen(QPen(QColor(231,251,255,60),1));
        p.drawLine(QPointF(at.x(),box.top()),QPointF(at.x(),box.bottom()));
        p.drawLine(QPointF(box.left(),at.y()),QPointF(box.right(),at.y()));
        if((sx.x==0&&i==2)||(sx.x!=0&&((box.width()>345)||i%2==0)))
            draw(p,{at.x()-40,box.bottom()+7,80,20},temp(sx.at({t,t})),12,ice,false,Qt::AlignHCenter);
        if((hy.y==0&&i==2)||(hy.y!=0&&((box.height()>125)||i%2==0)))
            draw(p,{2,at.y()-10,57,20},temp(hy.at({t,t})),12,ice,false,Qt::AlignRight);
    }
    draw(p,{20,38,235,22},hy.y==0?"BORE ΔT   /   °C    FIXED":"BORE ΔT   /   °C",11,aqua,true);
    draw(p,{w-232.,box.bottom()+26,210,22},sx.x==0?"SHAFT ΔT   /   °C    FIXED":"SHAFT ΔT   /   °C",11,aqua,true,Qt::AlignRight);
    const std::array<QString,4> tags{"In range","Too tight","Too loose","Both limits"};
    const std::array<QColor,4> swatch{QColor("#25baa4"),QColor("#ed7950"),QColor("#89aafa"),QColor("#f08bbf")};
    const int stride=std::min(123,(w-30)/4);
    for(int i=0;i<4;++i){
        const int x=20+stride*i;
        p.fillRect(x,18,11,11,swatch[i]);draw(p,{x+18.,10,stride-20.,26},tags[i],12,Qt::white);
    }
    p.setPen(QPen(QColor("#ffe3a2"),1.7,Qt::DashLine));
    p.drawLine(box.bottomLeft(),box.topRight());
    p.drawLine(QPointF(box.left(),box.bottom()+37),QPointF(box.left()+31,box.bottom()+37));
    draw(p,{box.left()+40,box.bottom()+26,164,22},"Proportional change",11,ice);
    const auto pick=toScreen.map(cursor);
    p.setPen(QPen(QColor(255,255,255,170),1.,Qt::DotLine));
    p.drawLine(QPointF(box.left(),pick.y()),QPointF(box.right(),pick.y()));
    p.drawLine(QPointF(pick.x(),box.top()),QPointF(pick.x(),box.bottom()));
    p.setPen(QPen(Qt::white,1.8));p.setBrush(navy);p.drawEllipse(pick,8.,8.);
    p.setBrush(Qt::white);p.setPen(Qt::NoPen);p.drawEllipse(pick,3.,3.);
    const double lo=lower.at(cursor),hi=upper.at(cursor);
    const int flag=(lo< -eps?1:0)+(hi< -eps?2:0);
    p.fillRect(14,h-90,w-28,76,QColor("#193e54"));p.fillRect(14,h-90,4,76,swatch[flag]);
    const double col=(w-50.)/3;
    draw(p,{30.,h-85.,col,25},tags[flag].toUpper(),11,swatch[flag],true);
    draw(p,{30.,h-60.,col,20},"Shaft   "+temp(sx.at(cursor))+" °C",12,Qt::white);
    draw(p,{30.,h-41.,col,20},"Bore    "+temp(hy.at(cursor))+" °C",12,Qt::white);
    for(int i=0;i<2;++i){
        const double x=30+(i+1)*col;
        const double m=i?hi:lo;
        const double value=Plane(rows,i?"maxRadialMm":"minRadialMm").at(cursor);
        draw(p,{x,h-85.,col,25},i?"HIGH   /   mm":"LOW   /   mm",11,ice,true);
        draw(p,{x,h-61.,col,21},decimal(value,7),16,Qt::white,true);
        draw(p,{x,h-39.,col,20},margin(m),12,m< -eps?"#ffaf93":"#83e9de",true);
    }
    if(focused){p.setPen(QPen(aqua,1,Qt::DotLine));p.setBrush(Qt::NoBrush);p.drawRect(3,3,w-7,h-7);}
    p.restore();
}
class Heatmap final:public QWidget{
    void select(QPointF pt){
        auto box=area(size());
        if(!box.contains(pt))return;
        cursorPos={(pt.x()-box.left())/box.width(),(box.bottom()-pt.y())/box.height()};
        update();if(legend)legend->update();
    }
public:
    QPointer<QWidget> legend;
    QPointF cursorPos{1,0};
    Json report;
    Heatmap(){
        setMinimumSize(452,334);setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);
        setAccessibleName("Shaft and bore temperature map. Use the arrow keys to inspect clearances.");
    }
    void paintEvent(QPaintEvent*)override{QPainter painter(this);map(painter,size(),report,cursorPos,hasFocus());}
    void mouseMoveEvent(QMouseEvent* e)override{select(e->position());}
    void mousePressEvent(QMouseEvent* e)override{select(e->position());}
    void keyPressEvent(QKeyEvent* e)override{
        const double d=e->modifiers()&Qt::ShiftModifier?.1:.01;
        switch(e->key()){
            case Qt::Key_Up:cursorPos.ry()+=d;break;
            case Qt::Key_Down:cursorPos.ry()-=d;break;
            case Qt::Key_Right:cursorPos.rx()+=d;break;
            case Qt::Key_Left:cursorPos.rx()-=d;break;
            case Qt::Key_Home:cursorPos=corner(0);break;
            case Qt::Key_End:cursorPos=corner(3);break;
            default:QWidget::keyPressEvent(e);return;
        }
        cursorPos={std::clamp(cursorPos.x(),0.,1.),std::clamp(cursorPos.y(),0.,1.)};
        update();if(legend)legend->update();
    }
};
void table(QPainter& p,int width,const Json& report,int selected=-1){
    const auto rows=report["corners"].toArray();
    const QStringList headers{"Shaft °C","Bore °C","Low mm","High mm","Margin µm"};
    const double edges[]{0,.155,.31,.54,.77,1};
    const int padding=width<565?5:12;
    auto cell=[&](int i,int line,QString text,QColor color,bool bold){
        const double left=edges[i]*width;
        draw(p,{left+padding,32.*line,(edges[i+1]-edges[i])*width-2*padding,32},text,
             width<565?11:12,color,bold,Qt::AlignRight);
    };
    p.fillRect(0,0,width,160,Qt::white);p.fillRect(0,0,width,32,paper);
    for(int i=0;i<5;++i)cell(i,0,headers[i],muted,true);
    for(int i=0;i<rows.size();++i){
        auto r=rows.at(i).toObject();
        double v=std::min(r["lowerMarginMm"].toDouble(),r["upperMarginMm"].toDouble());
        p.fillRect(0,32*(i+1),width,32,selected==i?QColor("#dceff5"):i%2?QColor("#f5f8fa"):QColor(Qt::white));
        p.fillRect(0,32*(i+1)+4,4,24,v< -eps?fail:pass);
        cell(0,i+1,temp(r["shaftDeltaC"].toDouble()),ink,false);
        cell(1,i+1,temp(r["holeDeltaC"].toDouble()),ink,false);
        cell(2,i+1,decimal(r["minRadialMm"].toDouble(),7),ink,false);
        cell(3,i+1,decimal(r["maxRadialMm"].toDouble(),7),ink,false);
        cell(4,i+1,decimal(v*1000,4,true),v< -eps?fail:pass,true);
    }
}
class Corners final:public QWidget{
    Heatmap* plot;
public:
    explicit Corners(Heatmap* mapView):plot(mapView){
        plot->legend=this;setFixedHeight(160);setCursor(Qt::PointingHandCursor);
        setAccessibleName("Temperature corners and closest radial margin");
        setToolTip("Click a row to inspect that corner. Margin is the smaller of the two margins.");
    }
    void paintEvent(QPaintEvent*)override{
        int selected=-1;
        for(int i=0;i<4;++i)if(plot->cursorPos==corner(i))selected=i;
        QPainter p(this);table(p,width(),plot->report,selected);
    }
    void mousePressEvent(QMouseEvent* e)override{
        const int row=int(e->position().y())/32-1;
        if(row>=0&&row<4){plot->cursorPos=corner(row);plot->update();update();}
    }
};
}
QImage fitWindowSheet(const Json& r){
    if(r["corners"].toArray().size()!=4)throw std::runtime_error("Run a clearance window analysis first.");
    const auto s=r["settings"].toObject();
    QImage page(1800,1120,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Cannot allocate the clearance window sheet.");
    page.fill(paper);
    QPainter p(&page);p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(0,0,1800,122,navy);
    p.drawImage(QRect(28,23,76,76),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    draw(p,{116,14,147,90},"ZERIX",34,Qt::white,true);p.fillRect(261,24,2,73,QColor("#365768"));
    draw(p,{305,16,850,33},"INSPECTION    /    INDEPENDENT TEMPERATURES",18,aqua,true);
    draw(p,{303,42,920,65},"Thermal clearance map",37,Qt::white,true);
    draw(p,{1180,15,582,34},"ALL TEMPERATURES   /   RADIAL",18,aqua,true,Qt::AlignRight);
    const bool ok=r["meetsWindow"].toBool();
    draw(p,{1140,42,620,65},ok?"WITHIN LIMITS":"OUTSIDE LIMITS",35,ok?aqua:QColor("#ffb793"),true,Qt::AlignRight);
    const int worst=r[r["lowerMarginMm"].toDouble()<=r["upperMarginMm"].toDouble()?"lowerCorner":"upperCorner"].toInt();
    p.save();p.translate(24,146);p.scale(1.6,1.6);
    map(p,{650,402},r,corner(worst),false);p.translate(0,404);table(p,650,r,worst);p.restore();
    p.fillRect(1084,146,692,903,Qt::white);
    for(int i=0;i<2;++i){
        const QString role=i?"shaft":"hole";
        const double y=160+123*i;
        p.fillRect(QRectF(1084,y+2,7,103),i?QColor("#e79d52"):QColor("#17b3a5"));
        draw(p,{1113,y,636,32},QString(i?"SHAFT    /    ":"BORE    /    ")+identity(r,role),21,ink,true);
        draw(p,{1113,y+36,636,34},part(r,role),21,ink);
        draw(p,{1113,y+73,636,34},"ΔT    "+temp(s[role+"StartC"].toDouble())+" to "+
             temp(s[role+"DeltaC"].toDouble())+" °C",20,muted);
    }
    const QStringList labels{"Axis offset","Required range","Lowest clearance","Lower margin","Highest clearance",
                             "Upper margin","Bore Ø step","Bore Ø change"};
    const QStringList values{decimal(r["axisOffsetMm"].toDouble())+" mm",
        decimal(s["requiredRadialMm"].toDouble())+" – "+decimal(s["maximumRadialMm"].toDouble())+" mm",
        decimal(r["minRadialMm"].toDouble(),7)+" mm",margin(r["lowerMarginMm"].toDouble()),
        decimal(r["maxRadialMm"].toDouble(),7)+" mm",margin(r["upperMarginMm"].toDouble()),
        temp(s["boreStepUm"].toDouble())+" µm",interval(r)};
    for(int i=0;i<labels.size();++i){
        const double y=416+50*i;
        if(i%2==0)p.fillRect(QRectF(1100,y,659,49),paper);
        auto color=i==3?(r["lowerMarginMm"].toDouble()< -eps?fail:pass):
                   i==5?(r["upperMarginMm"].toDouble()< -eps?fail:pass):ink;
        draw(p,{1113,y,220,49},labels[i],20,muted);
        draw(p,{1337,y,409,49},values[i],20,color,true,Qt::AlignRight);
    }
    draw(p,{1113,838,635,35},"NEAREST STEP   /   NOMINAL BORE Ø",17,muted,true);
    draw(p,{1113,879,635,55},adjustment(r),33,r["stepFeasible"].toBool()?ink:fail,true);
    auto f=p.font();f.setPixelSize(21);f.setWeight(QFont::Normal);p.setFont(f);p.setPen(ink);
    p.drawText(QRect(1113,943,636,100),Qt::TextWordWrap,explanation(r));
    draw(p,{25,1064,1745,42},"Temperatures are relative to the reference. Margins use the nearest side with fixed axes and free linear expansion. Verify loads and deformation separately.",18,muted);
    p.end();return page;
}

namespace {
QLabel* label(QString text,QString id={}){
    auto l=new QLabel(text);l->setObjectName(id);l->setTextFormat(Qt::PlainText);return l;
}
Json exampleSettings(){
    return {{"holeLowUm",-20},{"holeHighUm",20},{"holePpmK",23},{"holeDeltaC",20},
            {"shaftLowUm",-10},{"shaftHighUm",10},{"shaftPpmK",12},{"shaftDeltaC",80},
            {"requiredRadialMm",.13},{"maximumRadialMm",.18},{"boreStepUm",2}};
}
class Panel final:public QDialog{
    Json pair,initial,settings,report;
    Heatmap* plot=new Heatmap;
    Corners* tableView=new Corners(plot);
    QPushButton* save=new QPushButton("Export…");
    QMap<QString,QDoubleSpinBox*> fields;
    QLabel *badge=label(""),*identityMeta[2]{},*bound[2]{},*headroom[2]{},
           *change=label(""),*range=label("","stat"),*tip=label("","note"),*info=label("","muted");
    QDoubleSpinBox* input(QString key,QString title,double low,double high,int digits,double step){
        auto spin=new QDoubleSpinBox;
        spin->setAccessibleName(title);spin->setToolTip(title);
        spin->setDecimals(digits);spin->setRange(low,high);spin->setSingleStep(step);spin->setKeyboardTracking(false);
        spin->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);spin->setMinimumWidth(114);
        fields[key]=spin;
        connect(spin,&QDoubleSpinBox::valueChanged,this,[this]{calculate();});
        return spin;
    }
    void calculate(){
        for(auto it=fields.cbegin();it!=fields.cend();++it)settings[it.key()]=it.value()->value();
        report={};
        try{
            report=evaluateFitWindow(pair,settings);
            const bool ok=report["meetsWindow"].toBool();
            badge->setText(ok?"WITHIN LIMITS":"OUTSIDE LIMITS");
            badge->setStyleSheet(QString("font-weight:600; font-size:11px; border-radius:4px; padding:5px 8px; color:%1; background:%2;")
                .arg(ok?"#076953":"#af391e",ok?"#dff6ed":"#ffede5"));
            for(int i=0;i<2;++i){
                auto m=report[i?"upperMarginMm":"lowerMarginMm"].toDouble();
                bound[i]->setText(decimal(report[i?"maxRadialMm":"minRadialMm"].toDouble(),7));
                headroom[i]->setText(margin(m));
                headroom[i]->setStyleSheet("font-weight:600;color:"+(m< -eps?fail:pass).name()+";");
            }
            range->setText(interval(report));change->setText(adjustment(report));
            tip->setText(explanation(report));
            info->setText("Nearest-side clearance   /   Free expansion with fixed axes. The model stays unchanged.");
        }catch(const std::exception& e){
            badge->clear();range->clear();change->clear();
            for(int i=0;i<2;++i){bound[i]->clear();headroom[i]->clear();}
            tip->setText(QString::fromUtf8(e.what()));info->setText("Correct the inputs before exporting.");
        }
        tip->setStyleSheet(report.value("stepFeasible").toBool()?"":"#note{color:#973b21;background:#fff0e9;}");
        save->setEnabled(!report.isEmpty());
        plot->report=report;plot->update();tableView->update();
    }
    void load(const Json& s){
        settings=s;
        for(auto it=fields.cbegin();it!=fields.cend();++it){
            QSignalBlocker block(it.value());
            double fallback=0;
            if(it.key()=="maximumRadialMm")fallback=std::max(.18,settings["requiredRadialMm"].toDouble());
            if(it.key()=="boreStepUm")fallback=2;
            it.value()->setValue(settings[it.key()].toDouble(fallback));
        }
        for(int i=0;i<2;++i){
            const auto role=i?"shaft":"hole";
            auto desc=part(Json{{"settings",s},{QString(role)+"DiameterMm",pair[QString(role)+"DiameterMm"]}},role);
            identityMeta[i]->setText(QString(i?"Shaft     ":"Bore      ")+desc);
            identityMeta[i]->setToolTip(identity(pair,role)+"\n"+desc);
        }
        calculate();
        if(!report.isEmpty())plot->cursorPos=corner(report["lowerCorner"].toInt());
    }
    void publish(){
        if(report.isEmpty())return;
        QString format="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export thermal clearance map","thermal-map",format+";;CSV corners (*.csv);;JSON report (*.json)",&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("CSV")?".csv":format.startsWith("JSON")?".json":".png";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            if(path.endsWith(".png",Qt::CaseInsensitive)){
                QSaveFile file(path);
                if(!file.open(QIODevice::WriteOnly)||!fitWindowSheet(report).save(&file,"PNG")||!file.commit())
                    throw std::runtime_error("Cannot save the thermal clearance sheet.");
            }else exportFitWindow(report,path);
            info->setText("Saved    "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Export thermal map",QString::fromUtf8(e.what()));}
    }
    void sidebar(QVBoxLayout* side){
        side->setContentsMargins(18,9,18,14);side->setSpacing(6);
        auto rule=[side]{
            auto line=new QFrame;line->setFixedHeight(1);line->setStyleSheet("background:#dce7ed;");
            side->addSpacing(3);side->addWidget(line);
        };
        auto title=new QHBoxLayout;
        title->addWidget(label("RADIAL CLEARANCE    /    mm","section"));title->addStretch();
        title->addWidget(badge);side->addLayout(title);
        auto results=new QGridLayout;results->setHorizontalSpacing(10);results->setVerticalSpacing(3);
        for(int i=0;i<2;++i){
            auto desc=label(i?"Highest   /   upper margin":"Lowest   /   lower margin","muted");
            bound[i]=label("");bound[i]->setStyleSheet("color:#102f45;font-weight:600;font-size:23px;");
            headroom[i]=label("");results->setColumnStretch(i,1);
            results->addWidget(desc,0,i);results->addWidget(bound[i],1,i);results->addWidget(headroom[i],2,i);
        }
        side->addLayout(results);rule();
        auto grid=new QGridLayout;grid->setVerticalSpacing(6);grid->setHorizontalSpacing(9);
        grid->addWidget(label("TEMPERATURE","section"),0,0);
        grid->addWidget(label("START ΔT","section"),0,1);grid->addWidget(label("END ΔT","section"),0,2);
        for(int i=0;i<2;++i){
            const QString name=i?"Shaft":"Bore",role=i?"shaft":"hole";
            grid->addWidget(label(name+"   /   °C"),i+1,0);grid->setColumnStretch(i+1,1);
            grid->addWidget(input(role+"StartC",name+" starting ΔT from reference (°C)",-1000,1000,2,5),i+1,1);
            grid->addWidget(input(role+"DeltaC",name+" ending ΔT from reference (°C)",-1000,1000,2,5),i+1,2);
        }
        grid->addWidget(label("RADIAL LIMITS","section"),3,0);
        grid->addWidget(label("MINIMUM","section"),3,1);grid->addWidget(label("MAXIMUM","section"),3,2);
        grid->addWidget(label("Gap   /   mm"),4,0);
        grid->addWidget(input("requiredRadialMm","Minimum permitted nearest-side gap in mm",0,10000,6,.001),4,1);
        grid->addWidget(input("maximumRadialMm","Maximum permitted nearest-side gap in mm. Initial example limit 0.18 mm.",0,10000,6,.001),4,2);
        grid->addWidget(label("Bore Ø step   /   µm"),5,0,1,2);
        grid->addWidget(input("boreStepUm","Allowed diameter increments from the current nominal bore in µm",.001,10000,3,1),5,2);
        side->addLayout(grid);
        auto commands=new QHBoxLayout;
        auto example=new QPushButton("Use example");example->setAutoDefault(false);
        example->setToolTip("Use the example limits, coefficients and temperatures for a 24 mm shaft.");
        auto reset=new QPushButton("Restore inputs");reset->setAutoDefault(false);
        reset->setToolTip("Restore the conditions imported from the fit inspector and initial map limits.");
        commands->addWidget(example);commands->addWidget(reset);commands->addStretch();
        side->addLayout(commands);
        connect(example,&QPushButton::clicked,this,[this]{load(exampleSettings());});
        connect(reset,&QPushButton::clicked,this,[this]{load(initial);});
        rule();
        side->addWidget(label("DIAMETER    /    DEVIATIONS    /    CTE","section"));
        for(int i=0;i<2;++i){
            identityMeta[i]=label("","muted");identityMeta[i]->setWordWrap(true);
            side->addWidget(identityMeta[i]);
        }
        rule();
        side->addWidget(label("ALLOWABLE BORE Ø CHANGE    /    µm","section"));
        side->addWidget(range);range->setWordWrap(true);
        auto nearest=new QHBoxLayout;nearest->addWidget(label("Nearest step","muted"));nearest->addStretch();
        change->setStyleSheet("font-weight:600;font-size:20px;color:#102f45;");
        nearest->addWidget(change);side->addLayout(nearest);
        tip->setWordWrap(true);tip->setTextInteractionFlags(Qt::TextSelectableByMouse);
        side->addWidget(tip);side->addStretch();
    }
public:
    Panel(QWidget* parent,const Json& p,const Json& s):QDialog(parent),pair(p),initial(s){
        setWindowTitle("Thermal clearance map   /   Zerix");resize(1190,786);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto bar=new QFrame;bar->setObjectName("mapHeader");bar->setStyleSheet("#mapHeader{background:#122c3e;}");
        auto top=new QHBoxLayout(bar);top->setContentsMargins(18,14,18,14);
        auto tag=label("INSPECTION   /  ");tag->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        auto title=label("Thermal clearance map");title->setStyleSheet("font-weight:600;font-size:19px;color:white;");
        auto name=label(identity(pair,"hole")+"     /     "+identity(pair,"shaft"));
        name->setStyleSheet("color:#e2eef6;");name->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);name->setToolTip(name->text());
        top->addWidget(tag);top->addWidget(title);top->addWidget(name,1);root->addWidget(bar);
        auto row=new QHBoxLayout;row->setSpacing(0);root->addLayout(row,1);
        auto left=new QVBoxLayout;left->setSpacing(0);row->addLayout(left,1);
        left->addWidget(plot,1);
        auto head=new QHBoxLayout;head->setContentsMargins(13,2,13,2);
        head->addWidget(label("CORNERS    /    ΔT","section"));head->addStretch();
        auto hint=label("Hover or use arrows on the map. Click a row to inspect.","muted");
        hint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);hint->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        head->addWidget(hint,1);left->addLayout(head);left->addWidget(tableView);
        auto scroll=new QScrollArea;scroll->setFixedWidth(435);scroll->setFrameShape(QFrame::NoFrame);
        auto panel=new QWidget;panel->setObjectName("mapSide");panel->setStyleSheet("#mapSide{background:white;}");
        sidebar(new QVBoxLayout(panel));scroll->setWidget(panel);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,9,16,10);
        auto close=new QPushButton("Close");save->setObjectName("primary");
        close->setAutoDefault(false);save->setAutoDefault(false);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(info,1);footer->addWidget(save);footer->addWidget(close);root->addLayout(footer);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        load(initial);
    }
    void exercise(const QString& path,bool sheet){
        auto check=[](bool passed,const char* stage){
            if(!passed)throw std::runtime_error(std::string("Thermal map regression in ")+stage);
        };
        show();qApp->processEvents();load(exampleSettings());qApp->processEvents();
        check(!report["meetsWindow"].toBool()&&report["stepFeasible"].toBool(),"example result");
        check(std::abs(report["recommendedChangeUm"].toDouble()-14)<1.e-8,"example diameter change");
        check(std::abs(report["minRadialMm"].toDouble()-.1234752)<1.e-8,"example minimum clearance");
        check(report["lowerCorner"].toInt()==1&&report["upperCorner"].toInt()==2,"limiting corners");
        plot->cursorPos=corner(1);
        if(!path.isEmpty())check((sheet?fitWindowSheet(report):grab().toImage()).save(path),"saving example picture");
        else{
            check(fitWindowSheet(report).size()==QSize(1800,1120),"sheet dimensions");
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Up,Qt::NoModifier);
            qApp->sendEvent(plot,&key);check(plot->cursorPos.y()>0,"keyboard movement");
            fields["maximumRadialMm"]->setValue(.12);check(!save->isEnabled()&&report.isEmpty(),"inverted limit rejection");
            fields["maximumRadialMm"]->setValue(.168);check(save->isEnabled()&&!report["feasible"].toBool(),"incompatible limits");
            fields["maximumRadialMm"]->setValue(.18);fields["boreStepUm"]->setValue(20);
            check(report["feasible"].toBool()&&!report["stepFeasible"].toBool(),"coarse step rejection");
            fields["requiredRadialMm"]->setValue(.12);check(report["meetsWindow"].toBool(),"valid wider limits");
            fields["shaftStartC"]->setValue(80);fields["holeStartC"]->setValue(20);
            check(save->isEnabled()&&report["corners"].toArray().size()==4,"fixed temperatures");
            resize(918,640);qApp->processEvents();check(!grab().isNull(),"compact layout");
        }
        reject();
    }
};
}
void showFitWindowDialog(QWidget* parent,const Json& pair,const Json& settings){
    try{Panel dialog(parent,pair,settings);dialog.exec();}
    catch(const std::exception& e){QMessageBox::warning(parent,"Thermal clearance map",QString::fromUtf8(e.what()));}
}
void testFitWindowDialog(const QString& path,bool sheet){
    const auto a=parametersDemo();const auto b=rebuild(a);
    const auto rows=scanFits(a,b,2,1)["pairs"].toArray();
    if(rows.size()!=1)throw std::runtime_error("No unique example fit for the thermal map.");
    Panel dialog(nullptr,rows.first().toObject(),{});dialog.exercise(path,sheet);
}
}
