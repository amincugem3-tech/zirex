#include "FitDialog.h"
#include "FitWindowDialog.h"
#include "Viewport.h"
#include "adapters/Fit.h"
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
const QColor navy("#132e42"),ink("#18374c"),muted("#526e84"),aqua("#77e2d6");
const QColor positive("#037667"),negative("#b13d24"),bore("#16bbac"),shaft("#f79433");
const std::array<QString,2> roles{"hole","shaft"};
const std::array<QString,2> names{"Bore","Shaft"};
const std::array<QString,4> suffixes{"LowUm","HighUm","PpmK","DeltaC"};
const std::array<QString,4> fields{"Low    /   µm","High    /   µm","CTE    /   ppm/K","ΔT    /   °C"};
const std::array<QString,4> hints{
    "Lower manufacturing deviation on the diameter, in micrometres.",
    "Upper manufacturing deviation on the diameter, in micrometres.",
    "Linear thermal expansion coefficient in parts per million per kelvin.",
    "Change in temperature from the reference condition, in degrees Celsius."};
QString number(double n,int decimals=4){
    if(std::abs(n)<1e-11)n=0;
    if(std::abs(n)>=1e6||(n!=0&&std::abs(n)<.5*std::pow(.1,decimals)))return QString::number(n,'g',5);
    return QString::number(n,'f',decimals);
}
QString mm(const Json& r,QString key,int decimals=4){return number(r[key].toDouble(),decimals)+" mm";}
QString status(const Json& r){return r["meetsRequirement"].toBool()?"MEETS TARGET":"BELOW TARGET";}
QString component(const Json& r,const QString& role){
    return QString::number(r[role+"Id"].toInt())+"    /    "+r[role+"Name"].toString()+
           "    ·    Face "+QString::number(r[role+"Face"].toInt());
}
QLabel* text(QString value,QString role={}){
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
enum Mode{Pair,Bore,Shaft,AssemblyView};
Body drawParts(Viewport& view,const Build& b,const Json& r,int mode){
    Build display;
    const int hole=r["holeId"].toInt(),rod=r["shaftId"].toInt();
    std::vector<QColor> colors;
    for(int id=1;id<=int(b.world.size());++id){
        const bool a=id==hole,s=id==rod;
        if(mode!=AssemblyView&&!((a&&mode!=Shaft)||(s&&mode!=Bore)))continue;
        const auto& g=b.world.at(id-1);
        display.world.push_back(g);
        const int base=int(colors.size());
        colors.insert(colors.end(),g->faces,a?QColor("#7db9bf"):s?QColor("#e9ac68"):QColor("#b1c2d0"));
        if(a||s){
            const int face=r[a?"holeFace":"shaftFace"].toInt();
            if(face<1||face>g->faces)throw std::runtime_error("Missing cylindrical surface in the current model.");
            colors.at(base+face-1)=a?bore:shaft;
        }
    }
    if(display.world.empty())throw std::runtime_error("No fit geometry to display.");
    Body g=display.world.size()==1?display.world.front():std::make_shared<Geometry>(merged(display));
    view.setGeometryData(g);view.setFaceColors(colors);
    return g;
}
void clip(Viewport& view,const Geometry& g,const Json& r,int mode,double position){
    int axis=mode-2;
    if(mode==0){
        // Pick a coordinate section nearest to parallel with the cylinders.
        // On oblique axes the slice still passes through the overlap midpoint.
        const auto direction=r["axis"].toArray(),center=r["holeCenter"].toArray();
        const double lo[]={g.low.x,g.low.y,g.low.z},hi[]={g.high.x,g.high.y,g.high.z};
        axis=1;
        for(int i:{0,2})if(std::abs(direction.at(i).toDouble())<std::abs(direction.at(axis).toDouble()))axis=i;
        position=(center.at(axis).toDouble()-lo[axis])/(hi[axis]-lo[axis]);
    }
    view.setSection(axis,position,axis==1);
}
void font(QPainter& p,int px,bool bold=false){
    auto f=p.font();f.setPixelSize(px);f.setWeight(bold?QFont::DemiBold:QFont::Normal);p.setFont(f);
}
void label(QPainter& p,int x,int y,int w,int h,QString value,int px,QColor color=ink,bool bold=false,bool right=false){
    font(p,px,bold);p.setPen(color);
    p.drawText(QRect(x,y,w,h),Qt::AlignVCenter|Qt::TextSingleLine|(right?Qt::AlignRight:Qt::AlignLeft),
               p.fontMetrics().elidedText(value.simplified(),Qt::ElideRight,w));
}
constexpr int leftPad=86,rightPad=30;
void chart(QPainter& p,int width,int height,const Json& report,int hover=-1){
    const auto sweep=report["sweep"].toArray();
    if(sweep.isEmpty())return;
    const auto target=report["settings"].toObject()["requiredRadialMm"].toDouble();
    double low=target,high=target;
    for(const auto& item:sweep){
        auto row=item.toObject();
        low=std::min(low,row["minRadialMm"].toDouble());
        high=std::max(high,row["maxRadialMm"].toDouble());
    }
    // Include a little breathing room for constant dimensions and the target.
    const double pad=std::max(.0001,(high-low)*.13);low-=pad;high+=pad;
    const int top=48,bottom=height-34,right=width-rightPad;
    auto x=[&](double f){return leftPad+f*(right-leftPad);};
    auto y=[&](double value){return top+(bottom-top)*(high-value)/(high-low);};
    p.save();p.setRenderHint(QPainter::Antialiasing);
    label(p,18,8,width-250,26,"RADIAL CLEARANCE    /    mm",11,ink,true);
    const QColor edge("#148f92"),rule("#ce6924");
    p.fillRect(width-233,17,19,10,QColor("#b3e8e4"));
    label(p,width-205,8,90,26,"Min – max",12,muted);
    p.fillRect(width-113,20,19,3,rule);
    label(p,width-85,8,80,26,"Target",12,muted);
    for(int i=0;i<5;++i){
        const double f=i/4.,value=high-(high-low)*f;
        p.setPen(QPen(QColor("#dce7ed"),1));
        p.drawLine(QPointF(leftPad,y(value)),QPointF(right,y(value)));
        p.drawLine(QPointF(x(f),top),QPointF(x(f),bottom));
        label(p,3,int(y(value))-10,leftPad-12,20,number(value,high-low<.001?6:4),11,muted,false,true);
        const QString mark=i==0?"Reference":i==4?"Operating":QString::number(i*25)+"% ΔT";
        label(p,int(x(f))-(i==4?54:24),bottom+6,76,22,mark,11,muted);
    }
    QPolygonF mins,maxs;
    for(const auto& item:sweep){
        const auto row=item.toObject();
        const auto at=x(row["fraction"].toDouble());
        mins<<QPointF(at,y(row["minRadialMm"].toDouble()));
        maxs<<QPointF(at,y(row["maxRadialMm"].toDouble()));
    }
    QPolygonF area=mins;
    for(auto it=maxs.crbegin();it!=maxs.crend();++it)area<<*it;
    p.setPen(Qt::NoPen);p.setBrush(QColor("#c1eee9"));p.drawPolygon(area);
    p.setBrush(Qt::NoBrush);p.setPen(QPen(edge,1.8));p.drawPolyline(maxs);p.drawPolyline(mins);
    p.setPen(QPen(rule,1.6,Qt::DashLine));p.drawLine(QPointF(leftPad,y(target)),QPointF(right,y(target)));
    const auto crossing=report["crossingFraction"];
    if(crossing.isDouble()){
        const auto f=crossing.toDouble();
        p.setPen(QPen(Qt::white,1.3));p.setBrush(rule);p.drawEllipse(QPointF(x(f),y(target)),4.,4.);
        if(width>=560)label(p,199,8,width-436,26,"Crossing   "+number(f*100,2)+"% ΔT",12,negative,true);
    }
    const int index=hover<0?int(sweep.size()-1):std::min(hover,int(sweep.size()-1));
    if(hover>=0){p.setPen(QPen(navy,1.,Qt::DotLine));p.drawLine(QPointF(mins[index].x(),top),QPointF(mins[index].x(),bottom));}
    p.setPen(QPen(Qt::white,1.5));p.setBrush(edge);p.drawEllipse(maxs[index],4.,4.);
    p.setBrush(sweep.at(index).toObject()["meetsRequirement"].toBool()?positive:negative);
    p.drawEllipse(mins[index],4.7,4.7);
    p.restore();
}
class Plot final:public QWidget{
    int hover=-1;
public:
    Json report;
    Plot(){
        setMinimumWidth(435);setFixedHeight(194);setMouseTracking(true);
        setAccessibleName("Radial clearance by temperature change");
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),Qt::white);chart(p,width(),height(),report,hover);
    }
    void leaveEvent(QEvent*)override{hover=-1;update();QToolTip::hideText();}
    void mouseMoveEvent(QMouseEvent* e)override{
        const auto points=report["sweep"].toArray();
        if(points.isEmpty())return;
        const double u=(e->position().x()-leftPad)/(width()-leftPad-rightPad);
        hover=qRound(std::clamp(u,0.,1.)*(points.size()-1));update();
        const auto r=points.at(hover).toObject();
        QToolTip::showText(e->globalPosition().toPoint(),QString("%1% of ΔT    /    Bore %2 °C    Shaft %3 °C\n%4 – %5    /    %6")
            .arg(qRound(100*r["fraction"].toDouble())).arg(r["holeDeltaC"].toDouble()).arg(r["shaftDeltaC"].toDouble())
            .arg(mm(r,"minRadialMm",6),mm(r,"maxRadialMm",6),status(r)),this);
    }
};
}
namespace {
QString advice(const Json& r){
    if(r["meetsSweepRequirement"].toBool())return "Minimum radial clearance meets the target across the temperature range.";
    const double change=r["requiredBoreIncreaseUm"].toDouble();
    return "To meet the target across the full range, increase nominal bore Ø by at least "+
           number(std::ceil(change*1000)/1000,3)+" µm with all other inputs fixed.";
}
QString values(const Json& r,const QString& role){
    const auto settings=r["settings"].toObject();
    return "ΔT  "+number(settings[role+"DeltaC"].toDouble(),1)+" °C       CTE  "+
           number(settings[role+"PpmK"].toDouble(),2)+" ppm/K";
}
}

QImage fitSheet(const Build& b,const Json& r){
    Viewport view;view.setGrid(false);view.setDimensions(false);
    const auto g=drawParts(view,b,r,Pair);
    clip(view,*g,r,0,.5);view.resize(960,584);view.orient("Iso");
    const auto shot=view.renderShots({{view.cameraPose(),view.size()}});
    QImage page(1800,1120,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Cannot allocate the fit sheet.");
    page.fill(QColor("#e6edf3"));
    QPainter p(&page);p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(0,0,1800,122,navy);
    p.drawImage(QRect(28,23,76,76),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    label(p,116,14,147,90,"ZERIX",34,Qt::white,true);p.fillRect(261,24,2,73,QColor("#365768"));
    label(p,305,16,850,33,"INSPECTION    /    CYLINDRICAL FIT",18,aqua,true);
    label(p,303,42,920,65,"Shaft & bore fits",37,Qt::white,true);
    label(p,1180,15,582,34,"OPERATING MINIMUM    /    RADIAL",18,aqua,true,true);
    label(p,1180,42,582,65,mm(r,"minRadialMm",6),39,Qt::white,true,true);
    p.drawImage(24,146,shot[0]);p.fillRect(24,730,960,319,Qt::white);
    p.save();p.translate(24,730);p.scale(1.6,1.6);chart(p,600,199,r);p.restore();
    const auto settings=r["settings"].toObject();
    for(int i=0;i<2;++i){
        auto role=roles[i];
        const int y=146+213*i;
        p.fillRect(1003,y,773,197,Qt::white);p.fillRect(1003,y,10,197,i?shaft:bore);
        label(p,1041,y+13,694,37,names[i].toUpper()+"   /   "+component(r,role),22,ink,true);
        label(p,1041,y+56,330,43,"Ø "+mm(r,role+"DiameterMm"),27,ink,true);
        label(p,1368,y+56,364,43,number(settings[role+"LowUm"].toDouble(),2)+" to "+
              number(settings[role+"HighUm"].toDouble(),2)+" µm",22,muted,false,true);
        label(p,1041,y+105,682,36,values(r,role),20,muted);
        label(p,1041,y+146,688,36,"Operating Ø    "+number(r[role+"MinMm"].toDouble(),6)+" – "+mm(r,role+"MaxMm",6),22);
    }
    const QColor color=r["meetsRequirement"].toBool()?positive:negative;
    p.fillRect(1003,572,773,477,Qt::white);
    label(p,1041,588,360,45,"OPERATING    /    "+r["fit"].toString().toUpper(),18,muted,true);
    label(p,1393,588,340,45,status(r),20,color,true,true);
    const QStringList labels{"Reference radial","Axis offset","Axial overlap","Operating range","Required minimum","Operating margin"};
    const QStringList results{mm(r,"nominalRadialMm",6),mm(r,"axisOffsetMm"),mm(r,"overlapMm"),
        number(r["minRadialMm"].toDouble(),6)+" – "+mm(r,"maxRadialMm",6),
        mm(settings,"requiredRadialMm",6),mm(r,"marginMm",6)};
    for(int i=0;i<labels.size();++i){
        const int y=646+48*i;
        if(i%2)p.fillRect(1023,y,730,47,QColor("#eef5f9"));
        label(p,1041,y,271,47,labels[i],21,muted,i==5);
        label(p,1316,y,417,47,results[i],21,i==5?color:ink,true,true);
    }
    font(p,20);p.setPen(ink);p.drawText(QRect(1041,946,688,89),Qt::TextWordWrap|Qt::AlignVCenter,advice(r));
    label(p,25,1062,1745,44,"Linear, unconstrained diameter expansion with fixed axis positions. The section shows reference geometry. Verify tolerances and loads independently.",19,muted);
    p.end();return page;
}

namespace {
class Panel final:public QDialog{
    const Build& build;
    QJsonArray pairs;
    Body geometry;
    Json report;
    Viewport* view=new Viewport;
    Plot* plot=new Plot;
    QComboBox *zone=new QComboBox,*mode=new QComboBox,*cut=new QComboBox;
    QSlider* slice=new QSlider(Qt::Horizontal);
    QLabel *header=text("","muted"),*info=text("","muted"),*summary=text(""),*badge=text(""),
           *readout=text("","stat"),*tip=text("","note"),*radial=text("","muted");
    QLabel* captions[2]{};
    QLabel* diameters[2]{};
    QDoubleSpinBox* controls[2][4]{};
    QDoubleSpinBox* target=new QDoubleSpinBox;
    QPushButton *save=new QPushButton("Export…"),*windowMap=new QPushButton("Thermal map…");
    bool changing=false;
    Json current()const{return pairs.at(zone->currentIndex()).toObject();}
    void section(){
        slice->setEnabled(cut->currentIndex()>1);
        if(geometry)clip(*view,*geometry,current(),cut->currentIndex(),slice->value()/100.);
    }
    void display(){
        try{
            geometry=drawParts(*view,build,current(),mode->currentIndex());section();
        }catch(const std::exception& e){
            geometry.reset();view->setGeometryData({});info->setText(QString::fromUtf8(e.what()));
        }
    }
    void calculate(){
        if(changing)return;
        Json settings{{"requiredRadialMm",target->value()}};
        for(int i=0;i<2;++i)for(int j=0;j<4;++j)settings[roles[i]+suffixes[j]]=controls[i][j]->value();
        report={};
        try{
            report=evaluateFit(current(),settings);
            const bool pass=report["meetsRequirement"].toBool();
            badge->setText(status(report));
            badge->setStyleSheet(QString("font-weight:600; font-size:11px; border-radius:4px; padding:5px 8px; color:%1; background:%2;")
                .arg(pass?"#076953":"#af391e",pass?"#dff6ed":"#ffede5"));
            summary->setText(mm(report,"minRadialMm",6));
            radial->setText("Maximum    "+mm(report,"maxRadialMm",6)+"      /      Margin    "+mm(report,"marginMm",6));
            readout->setText(report["fit"].toString().toUpper());
            tip->setText(advice(report));
            tip->setStyleSheet(report["meetsSweepRequirement"].toBool()?"":"#note{color:#973b21;background:#fff0e9;}");
            info->setText("Reference geometry    /    Free diameter expansion with fixed axes. Check material data and loads separately.");
        }catch(const std::exception& e){
            summary->setText("—");badge->clear();readout->clear();radial->clear();
            tip->setText(QString::fromUtf8(e.what()));tip->setStyleSheet("#note{color:#973b21;background:#fff0e9;}");
            info->setText("Correct the inputs before exporting.");
        }
        windowMap->setEnabled(!report.isEmpty());save->setEnabled(!report.isEmpty());plot->report=report;plot->update();
    }
    void select(){
        auto r=current();
        for(int i=0;i<2;++i){
            auto s=component(r,roles[i]);
            captions[i]->setText(s);captions[i]->setToolTip(s);
            diameters[i]->setText("Ø "+mm(r,roles[i]+"DiameterMm",3));
        }
        header->setText("Radial  "+mm(r,"radialMm")+"    /    Offset  "+mm(r,"axisOffsetMm",3)+
                        "    /    Overlap  "+mm(r,"overlapMm",3));
        calculate();display();
    }
    void preset(bool example){
        changing=true;
        const double values[][4]={{-20,20,23,20},{-10,10,12,80}};
        for(int i=0;i<2;++i)for(int j=0;j<4;++j)controls[i][j]->setValue(example?values[i][j]:0.);
        target->setValue(example?.13:0.);
        changing=false;calculate();
    }
    void publish(){
        if(report.isEmpty())return;
        QString format="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export fit analysis","fit",format+";;CSV table (*.csv);;JSON report (*.json)",&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("CSV")?".csv":format.startsWith("JSON")?".json":".png";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            if(path.endsWith(".png",Qt::CaseInsensitive)){
                QSaveFile file(path);
                if(!file.open(QIODevice::WriteOnly)||!fitSheet(build,report).save(&file,"PNG")||!file.commit())
                    throw std::runtime_error("Cannot save the fit sheet.");
            }else exportFit(report,path);
            info->setText("Saved    "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Export fit",QString::fromUtf8(e.what()));}
    }
    void canvas(QVBoxLayout* left){
        auto tools=new QHBoxLayout;tools->setContentsMargins(12,9,12,9);tools->setSpacing(6);
        mode->addItems({"Fit pair","Bore only","Shaft only","Assembly"});
        mode->setAccessibleName("Visible components");tools->addWidget(mode);
        for(QString label:{"Iso","Front","Fit"}){
            auto button=new QPushButton(label);button->setAutoDefault(false);tools->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,label]{if(label=="Fit")view->fitAll();else view->orient(label);});
        }
        tools->addStretch();
        cut->addItems({"Auto section","Full model","X section","Y section","Z section"});
        cut->setToolTip("Auto section cuts through the bore axis at the overlap midpoint.");
        cut->setAccessibleName("Section plane");tools->addWidget(cut);
        slice->setRange(1,99);slice->setValue(50);slice->setMaximumWidth(110);
        slice->setAccessibleName("Section position");tools->addWidget(slice);
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{display();});
        connect(cut,&QComboBox::currentIndexChanged,this,[this]{section();});
        connect(slice,&QSlider::valueChanged,this,[this]{section();});
        view->setGrid(false);view->setDimensions(false);
        left->addLayout(tools);left->addWidget(view,1);
        auto grid=new QGridLayout;grid->setContentsMargins(16,12,16,12);grid->setHorizontalSpacing(8);
        for(int i=0;i<2;++i){
            auto mark=new QWidget;mark->setFixedSize(13,13);
            mark->setStyleSheet("border-radius:3px;background:"+(i?shaft:bore).name()+";");
            captions[i]=text("");captions[i]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            diameters[i]=text("","stat");
            grid->addWidget(mark,0,3*i);grid->addWidget(captions[i],0,3*i+1);
            grid->setColumnStretch(3*i+1,1);grid->addWidget(diameters[i],0,3*i+2);
        }
        left->addLayout(grid);left->addWidget(plot);
    }
    void sidebar(QVBoxLayout* side,int selected){
        side->setContentsMargins(18,10,18,14);side->setSpacing(7);
        side->addWidget(text("DETECTED PAIRS    /    "+QString::number(pairs.size()),"section"));
        zone->setMinimumContentsLength(20);zone->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        zone->setAccessibleName("Fit pair, bore first");
        int first=-1;
        for(int j=0;j<pairs.size();++j){
            const auto pair=pairs[j].toObject();
            if(first<0&&(pair["holeId"].toInt()==selected+1||pair["shaftId"].toInt()==selected+1))first=j;
            zone->addItem(QString::number(j+1)+"    /    "+pair["holeName"].toString()+"    +    "+pair["shaftName"].toString());
            zone->setItemData(j,component(pair,"hole")+"\n"+component(pair,"shaft"),Qt::ToolTipRole);
        }
        zone->setCurrentIndex(std::max(first,0));side->addWidget(zone);
        header->setWordWrap(true);side->addWidget(header);
        auto rule=[side]{
            auto line=new QFrame;line->setFixedHeight(1);line->setStyleSheet("background:#dce7ed;");
            side->addSpacing(4);side->addWidget(line);
        };
        rule();
        auto row=new QHBoxLayout;row->addWidget(text("MIN. RADIAL AT OPERATING ΔT","section"));
        row->addStretch();row->addWidget(badge);side->addLayout(row);
        summary->setStyleSheet("color:#102f45;font-weight:600;font-size:30px;");
        summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto result=new QHBoxLayout;result->addWidget(summary);result->addStretch();result->addWidget(readout);
        side->addLayout(result);radial->setWordWrap(true);side->addWidget(radial);
        rule();
        auto inputs=new QGridLayout;inputs->setHorizontalSpacing(11);inputs->setVerticalSpacing(7);
        inputs->addWidget(text("DIAMETER LIMITS","section"),0,0);
        for(int i=0;i<2;++i){
            auto title=text(names[i].toUpper(),"section");
            title->setStyleSheet(i?"#section{color:#a75311;}":"#section{color:#077267;}");
            inputs->addWidget(title,0,i+1);inputs->setColumnStretch(i+1,1);
        }
        for(int k=0;k<4;++k){
            auto label=text(fields[k]);label->setToolTip(hints[k]);inputs->addWidget(label,k+1,0);
            for(int i=0;i<2;++i){
                auto spin=new QDoubleSpinBox;controls[i][k]=spin;
                spin->setDecimals(k==3?1:2);spin->setSingleStep(k==3?5:1);
                if(k<2)spin->setRange(-100000,100000);
                else if(k==2)spin->setRange(-100,500);
                else spin->setRange(-1000,1000);
                spin->setKeyboardTracking(false);spin->setToolTip(hints[k]);spin->setAccessibleName(names[i]+" "+fields[k]);
                inputs->addWidget(spin,k+1,i+1);
                connect(spin,&QDoubleSpinBox::valueChanged,this,[this]{calculate();});
            }
        }
        side->addLayout(inputs);
        auto goal=new QHBoxLayout;goal->addWidget(text("Required radial clearance    /   mm"));goal->addStretch();
        target->setDecimals(6);target->setRange(0,10000);target->setSingleStep(.005);target->setMinimumWidth(128);
        target->setKeyboardTracking(false);target->setAccessibleName("Minimum acceptable radial clearance in millimetres");
        goal->addWidget(target);side->addLayout(goal);
        auto commands=new QHBoxLayout;
        auto example=new QPushButton("Use example");example->setAutoDefault(false);
        example->setToolTip("Illustrative limits for a 24 mm shaft. Always verify the values for your materials.");
        auto reset=new QPushButton("Reset");reset->setAutoDefault(false);
        reset->setToolTip("Set all deviations, temperatures, coefficients and target to zero.");
        commands->addWidget(example);commands->addWidget(reset);commands->addStretch();
        windowMap->setAutoDefault(false);
        windowMap->setToolTip("Vary both temperatures independently and check minimum and maximum radial clearance.");
        commands->addWidget(windowMap);side->addLayout(commands);
        connect(windowMap,&QPushButton::clicked,this,[this]{
            if(!report.isEmpty())showFitWindowDialog(this,current(),report["settings"].toObject());
        });
        auto note=text("Low and high are signed deviations on diameter. ΔT is relative to the reference temperature.","muted");
        note->setWordWrap(true);side->addWidget(note);
        side->addStretch();tip->setWordWrap(true);tip->setTextInteractionFlags(Qt::TextSelectableByMouse);side->addWidget(tip);
        connect(target,&QDoubleSpinBox::valueChanged,this,[this]{calculate();});
        connect(zone,&QComboBox::currentIndexChanged,this,[this]{select();});
        connect(example,&QPushButton::clicked,this,[this]{preset(true);});
        connect(reset,&QPushButton::clicked,this,[this]{preset(false);});
    }
public:
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected,const QJsonArray& rows)
        :QDialog(parent),build(b),pairs(rows){
        setWindowTitle("Shaft & bore fits   /   Zerix");resize(1190,786);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto bar=new QFrame;bar->setObjectName("fitHeader");
        bar->setStyleSheet("#fitHeader{background:#122c3e;}");
        auto top=new QHBoxLayout(bar);top->setContentsMargins(18,14,18,14);
        auto tag=text("INSPECTION   /  ");tag->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        auto title=text("Shaft & bore fits");title->setStyleSheet("font-weight:600;font-size:19px;color:white;");
        auto name=text(a.title);name->setStyleSheet("color:#e2eef6;");name->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(tag);top->addWidget(title);top->addWidget(name,1);root->addWidget(bar);
        auto row=new QHBoxLayout;row->setSpacing(0);root->addLayout(row,1);
        auto left=new QVBoxLayout;left->setSpacing(0);row->addLayout(left,1);canvas(left);
        auto scroll=new QScrollArea;scroll->setFixedWidth(439);scroll->setFrameShape(QFrame::NoFrame);
        auto panel=new QWidget;panel->setObjectName("fitSide");panel->setStyleSheet("#fitSide{background:white;}");
        sidebar(new QVBoxLayout(panel),selected);
        scroll->setWidget(panel);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,9,16,10);
        auto close=new QPushButton("Close");save->setObjectName("primary");
        close->setAutoDefault(false);save->setAutoDefault(false);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(info,1);footer->addWidget(save);footer->addWidget(close);root->addLayout(footer);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        select();
    }
    void exercise(const QString& path,bool sheet){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Shaft and bore fit regression.");};
        show();qApp->processEvents();ensure(save->isEnabled()&&pairs.size()>=2);
        ensure(report["holeId"]==2&&report["shaftId"]==1&&std::abs(report["minRadialMm"].toDouble()-.15)<1e-8);
        preset(true);qApp->processEvents();
        ensure(!report["meetsRequirement"].toBool()&&report["crossingFraction"].isDouble());
        ensure(std::abs(report["minRadialMm"].toDouble()-.1290596)<1e-8);
        if(!path.isEmpty())ensure((sheet?fitSheet(build,report):grab().toImage()).save(path));
        else{
            ensure(fitSheet(build,report).size()==QSize(1800,1120));
            controls[0][0]->setValue(22);ensure(report.isEmpty()&&!save->isEnabled()&&!windowMap->isEnabled());
            preset(false);ensure(save->isEnabled()&&report["meetsRequirement"].toBool());
            zone->setCurrentIndex(1);ensure(report["shaftId"]!=1||report["holeId"]!=2);
            for(int n=1;n<=AssemblyView;++n){mode->setCurrentIndex(n);ensure(bool(geometry));}
            cut->setCurrentIndex(3);slice->setValue(30);ensure(slice->isEnabled());
        }
        reject();
    }
};
}
void showFitDialog(QWidget* parent,const Assembly& a,const Build& b,int selected){
    try{
        const auto rows=scanFits(a,b)["pairs"].toArray();
        if(rows.isEmpty()){
            QMessageBox::information(parent,"Shaft & bore fits","No matching cylinders found. Choose an assembly with a shaft and a bore in separate components. Their axes must be parallel and their axial spans must overlap.");
            return;
        }
        Panel dialog(parent,a,b,selected,rows);dialog.exec();
    }catch(const std::exception& e){QMessageBox::warning(parent,"Shaft & bore fits",QString::fromUtf8(e.what()));}
}
void testFitDialog(const QString& picture,bool sheet){
    const auto a=parametersDemo();const auto b=rebuild(a);
    const auto rows=scanFits(a,b)["pairs"].toArray();
    if(rows.isEmpty())throw std::runtime_error("No fit candidates found.");
    Panel dialog(nullptr,a,b,0,rows);dialog.exercise(picture,sheet);
}
}
