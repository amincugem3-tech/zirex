#include "FitStudyDialog.h"
#include "Viewport.h"
#include "adapters/FitStudy.h"
#include "adapters/FitScan.h"
#include "adapters/FitWindow.h"
#include "adapters/Variants.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using Json=QJsonObject;
const QColor navy("#102d40"),ink("#162f45"),muted("#526e84"),aqua("#83e9de");
const QColor positive("#007363"),negative("#a43b1e"),lowerBar("#43dbbe"),upperBar("#ffb968");

QString number(double n,int digits=8){
    return QString::number(std::abs(n)<1e-12?0.:n,'g',digits);
}
QString margin(double mm){
    const auto um=mm*1000;
    return (um>1e-7?"+":QString{})+number(std::abs(um)<1e-7?0.:um,6);
}
QString state(const Json& row){
    if(!row["ok"].toBool())return "Invalid";
    if(row["eligible"].toBool())return "Pass";
    if(row["interferences"].toInt()>0)return "Clash";
    if(row["lowerMarginMm"].toDouble() < -1e-10)
        return row["upperMarginMm"].toDouble() < -1e-10?"Both limits":"Too tight";
    return row["upperMarginMm"].toDouble() < -1e-10?"Too loose":"Review";
}
QString sampleId(int index){return QString("#%1").arg(index,2,10,QChar('0'));}
QLabel* label(const QString& value,const QString& role={}){
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
Json example(){
    return {{"holeLowUm",-20},{"holeHighUm",20},{"shaftLowUm",-10},{"shaftHighUm",10},
            {"holePpmK",23},{"shaftPpmK",12},{"holeStartC",0},{"holeDeltaC",20},
            {"shaftStartC",0},{"shaftDeltaC",80},{"requiredRadialMm",.13},{"maximumRadialMm",.18},
            {"boreStepUm",2}};
}
QString thermal(const Json& settings,const QString& role){
    return number(settings[role+"StartC"].toDouble())+" to "+number(settings[role+"DeltaC"].toDouble())+" °C";
}
QString gapRange(const Json& settings){
    return number(settings["requiredRadialMm"].toDouble())+" – "+number(settings["maximumRadialMm"].toDouble())+" mm";
}

void draw(QPainter& painter,QRect rect,const QString& str,int px,QColor color,bool bold=false,
          Qt::Alignment align=Qt::AlignLeft){
    auto f=painter.font();f.setPixelSize(px);f.setWeight(bold?QFont::DemiBold:QFont::Normal);
    painter.setFont(f);painter.setPen(color);
    painter.drawText(rect,align|Qt::AlignVCenter|Qt::TextSingleLine,
                     painter.fontMetrics().elidedText(str.simplified(),Qt::ElideRight,rect.width()));
}

constexpr int leftPad=74,rightPad=15,chartHead=43,chartFoot=34;
void bars(QPainter& p,int width,int height,const QJsonArray& rows,int selected){
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(0,0,width,height,navy);
    draw(p,{16,4,width-253,30},"CLEARANCE MARGINS    /    µm",12,aqua,true);
    for(int i=0;i<2;++i){
        int x=width-225+i*106;
        p.fillRect(x,14,12,10,i?upperBar:lowerBar);
        draw(p,{x+18,5,85,28},i?"To upper":"To lower",12,Qt::white);
    }
    if(rows.isEmpty()){
        draw(p,{12,chartHead,width-24,height-chartHead-chartFoot},
             "Compare designs to see the margins at both limits.",14,Qt::white,false,Qt::AlignHCenter);
        p.restore();return;
    }
    // A common scale across all rows and both limits. Zero is always visible.
    double lo=0,hi=0;
    for(const auto& item:rows){
        const auto row=item.toObject();
        if(!row["ok"].toBool())continue;
        for(const auto key:{"lowerMarginMm","upperMarginMm"}){
            auto v=row[key].toDouble()*1000;lo=std::min(lo,v);hi=std::max(hi,v);
        }
    }
    if(hi-lo<1e-7){hi=1;lo=-1;}
    int bottom=height-chartFoot;
    const double gap=(width-leftPad-rightPad)/double(rows.size());
    const double bar=std::min(23.,gap*.29);
    auto y=[&](double v){return chartHead+(hi-v)*(bottom-chartHead)/(hi-lo);};
    const double line=y(0);
    if(selected>=0&&selected<rows.size())
        p.fillRect(QRectF(leftPad+gap*selected+1,chartHead-7,gap-2,bottom-chartHead+35),QColor("#22485c"));
    for(int i=0;i<=4;++i){
        const auto v=std::lerp(hi,lo,i*.25);
        p.setPen(QPen(QColor("#3a586b"),1,Qt::DotLine));
        p.drawLine(QPointF(leftPad,y(v)),QPointF(width-rightPad,y(v)));
        if(std::abs(y(v)-line)>=16)
            draw(p,{0,qRound(y(v))-10,leftPad-11,20},number(v,4),11,QColor("#bfd8e8"),false,Qt::AlignRight);
    }
    for(int i=0;i<rows.size();++i){
        const auto row=rows.at(i).toObject();
        const double x=leftPad+(i+.5)*gap;
        if(!row["ok"].toBool()){
            draw(p,{int(x)-10,int(line)-30,20,25},"×",18,upperBar,true,Qt::AlignHCenter);
        }else{
            for(int j=0;j<2;++j){
                const auto v=1000*row[j?"upperMarginMm":"lowerMarginMm"].toDouble();
                const auto edge=j?upperBar:lowerBar;
                const auto side=j?x+1:x-1-bar;
                p.fillRect(QRectF(side,std::min(line,y(v)),bar,std::abs(line-y(v))),edge);
            }
        }
        const QString mark=gap>65?number(row["value"].toDouble()):sampleId(i+1);
        draw(p,{qRound(x-gap*.5)+1,bottom+4,int(gap)-2,24},mark,11,i==selected?aqua:Qt::white,i==selected,Qt::AlignHCenter);
    }
    p.setPen(QPen(QColor("#eaf3f9"),1.2));
    p.drawLine(QPointF(leftPad,line),QPointF(width-rightPad,line));
    draw(p,{0,qRound(line)-10,leftPad-11,20},"0",12,Qt::white,true,Qt::AlignRight);
    p.restore();
}

class Chart final : public QWidget {
    int index(QPointF pos)const{
        if(pos.x()<leftPad||pos.x()>=width()-rightPad||pos.y()<chartHead-8||rows.isEmpty())return -1;
        return int((pos.x()-leftPad)*rows.size()/(width()-leftPad-rightPad));
    }
public:
    QJsonArray rows;
    int selected=-1;
    std::function<void(int)> choose;
    Chart(){
        setMinimumSize(420,156);setMouseTracking(true);setCursor(Qt::PointingHandCursor);
        setAccessibleName("Margin to lower and upper clearance limits in micrometres");
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);bars(p,width(),height(),rows,selected);
    }
    void mousePressEvent(QMouseEvent* e)override{
        int i=index(e->position());
        if(i>=0&&e->button()==Qt::LeftButton&&choose)choose(i);
    }
    void mouseMoveEvent(QMouseEvent* e)override{
        int i=index(e->position());
        if(i<0){QToolTip::hideText();return;}
        const auto row=rows.at(i).toObject();
        QString detail=row["error"].toString();
        if(row["ok"].toBool())
            detail="Lower   "+margin(row["lowerMarginMm"].toDouble())+" µm      Upper   "+
                   margin(row["upperMarginMm"].toDouble())+" µm";
        QToolTip::showText(e->globalPosition().toPoint(),Qt::convertFromPlainText(
            sampleId(i+1)+"    /    "+number(row["value"].toDouble())+" mm    /    "+state(row)+"\n"+detail),this);
    }
};

QStringList columns(const Json& row){
    QStringList fields{sampleId(row["index"].toInt()),number(row["value"].toDouble())};
    if(row["ok"].toBool()){
        fields<<number(row["holeDiameterMm"].toDouble())<<number(row["shaftDiameterMm"].toDouble())
              <<margin(row["lowerMarginMm"].toDouble())<<margin(row["upperMarginMm"].toDouble())
              <<number(row["massG"].toDouble(),7);
    }else fields<<"—"<<"—"<<"—"<<"—"<<"—";
    return fields<<state(row);
}
const QStringList titles{"ID","Input mm","Bore Ø","Shaft Ø","Low µm","High µm","Mass g","Status"};
}

QImage fitStudySheet(const Json& report){
    const auto rows=report["rows"].toArray();
    if(rows.isEmpty()||rows.size()>16)throw std::runtime_error("Expected a design comparison report.");
    QImage out(1800,1120,QImage::Format_RGB32);
    if(out.isNull())throw std::runtime_error("Could not allocate the comparison sheet.");
    out.fill(QColor("#eaf1f5"));
    QPainter p(&out);p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(0,0,1800,112,navy);
    p.drawImage(QRect(27,20,72,72),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    draw(p,{117,12,180,90},"ZERIX",34,Qt::white,true);
    p.fillRect(269,20,2,72,QColor("#375666"));
    draw(p,{309,13,935,32},"DESIGN    /    SHAFT & BORE",18,aqua,true);
    draw(p,{307,43,940,53},"Fit study    /    "+report["parameter"].toString(),35,Qt::white,true);
    draw(p,{1230,16,532,83},QString("%1 of %2 eligible").arg(report["eligibleCount"].toInt()).arg(rows.size()),
         29,aqua,true,Qt::AlignRight);
    const int best=report["balancedIndex"].toInt();
    p.save();p.translate(24,136);p.scale(1.7,1.7);bars(p,689,215,rows,best-1);p.restore();
    p.fillRect(1215,136,561,366,Qt::white);
    const auto settings=report["settings"].toObject();
    draw(p,{1240,148,510,36},QString("BORE %1    /    SHAFT %2").arg(report["holeId"].toInt())
         .arg(report["shaftId"].toInt()),19,muted,true);
    draw(p,{1240,187,510,41},"Radial limits   "+gapRange(settings),24,ink,true);
    for(int i=0;i<2;++i){
        const QString role=i?"shaft":"hole";
        const auto y=237+50*i;
        const QString detail=number(settings[role+"LowUm"].toDouble())+" to "+
            number(settings[role+"HighUm"].toDouble())+" µm   /   "+number(settings[role+"PpmK"].toDouble())+" ppm/K";
        draw(p,{1240,y,512,24},(i?"Shaft    ΔT   ":"Bore    ΔT   ")+thermal(settings,role),18,ink,true);
        draw(p,{1240,y+22,512,25},detail,18,muted);
    }
    draw(p,{1240,344,505,33},"Base input   "+number(report["baseValue"].toDouble())+" mm",19,muted);
    for(int i=0;i<2;++i){
        const int at=report[i?"balancedIndex":"nearestIndex"].toInt();
        const int y=385+52*i;
        p.fillRect(1230,y,530,48,i?QColor("#dcf4ef"):QColor("#edf3f7"));
        draw(p,{1244,y,205,48},i?"Balanced":"Nearest",21,ink,true);
        const auto value=at>0&&at<=rows.size()?sampleId(at)+"    /    "+number(rows.at(at-1).toObject()["value"].toDouble())+" mm":"—";
        draw(p,{1453,y,285,48},value,22,i?positive:ink,true,Qt::AlignRight);
    }
    constexpr int stops[]={24,136,367,578,786,1035,1281,1547,1776};
    p.fillRect(24,520,1752,46,navy);
    for(int i=0;i<titles.size();++i)
        draw(p,{stops[i]+16,520,stops[i+1]-stops[i]-32,46},titles.at(i),19,Qt::white,true);
    const int height=std::min(56,464/int(rows.size()));
    p.fillRect(24,566,1752,464,Qt::white);
    for(int i=0;i<rows.size();++i){
        int y=566+i*height;
        auto row=rows.at(i).toObject();
        p.fillRect(24,y,1752,height,i+1==best?QColor("#d5f3ed"):i%2?QColor("#edf4f8"):QColor(Qt::white));
        const auto data=columns(row);
        for(int j=0;j<data.size();++j){
            auto color=j==7?(row["eligible"].toBool()?positive:negative):ink;
            draw(p,{stops[j]+16,y,stops[j+1]-stops[j]-32,height},data.at(j),18,color,j==7||i+1==best);
        }
    }
    draw(p,{26,1037,1744,32},"Eligible designs meet both radial limits over independent temperatures and have no detected nominal interference. Diameters and inputs in mm.",18,ink);
    draw(p,{26,1070,1744,32},"Balanced maximizes the smaller margin. Nearest minimizes the parameter change. Results apply only to sampled values, with free expansion and fixed axes.",18,muted);
    p.end();return out;
}

namespace {
QDoubleSpinBox* field(const QString& name,double minimum,double maximum,int decimals,double step){
    auto box=new QDoubleSpinBox;
    box->setLocale(QLocale::c());
    box->setDecimals(decimals);box->setRange(minimum,maximum);box->setSingleStep(step);
    box->setKeyboardTracking(false);box->setAccessibleName(name);
    return box;
}

class Conditions final:public QDialog{
    QMap<QString,QDoubleSpinBox*> fields;
public:
    Conditions(QWidget* parent,const Json& current):QDialog(parent){
        setWindowTitle("Fit study    /    Conditions");
        auto layout=new QVBoxLayout(this);
        auto grid=new QGridLayout;
        grid->addWidget(label("DIAMETER LIMITS","section"),0,0);
        const QStringList names{"Low   /   µm","High   /   µm","CTE   /   ppm/K","Start ΔT   /   °C","End ΔT   /   °C"};
        const QStringList suffix{"LowUm","HighUm","PpmK","StartC","DeltaC"};
        for(int i=0;i<names.size();++i)grid->addWidget(label(names.at(i)),i+1,0);
        for(int i=0;i<2;++i){
            const QString role=i?"shaft":"hole",title=i?"Shaft":"Bore";
            grid->addWidget(label(title.toUpper(),"section"),0,i+1);
            for(int j=0;j<names.size();++j){
                const auto key=role+suffix.at(j);
                auto box=field(title+" "+names.at(j),j<2?-100000:j==2?-100:-1000,
                               j<2?100000:j==2?500:1000,3,j>=3?5:1);
                fields.insert(key,box);grid->addWidget(box,j+1,i+1);
            }
        }
        grid->setRowMinimumHeight(6,10);
        grid->addWidget(label("RADIAL LIMITS","section"),7,0);
        for(int i=0;i<2;++i){
            const auto title=i?"Maximum":"Minimum";
            grid->addWidget(label(title,"section"),7,i+1);
            auto box=field(QString(title)+" radial clearance in mm",0,10000,7,.005);
            fields.insert(i?"maximumRadialMm":"requiredRadialMm",box);grid->addWidget(box,8,i+1);
        }
        grid->addWidget(label("Gap   /   mm"),8,0);
        layout->addLayout(grid);
        for(auto it=fields.begin();it!=fields.end();++it)it.value()->setValue(current[it.key()].toDouble());
        auto description=label("All temperatures are changes from the same reference. Both ranges vary independently. "
            "Enter signed deviations on diameters. Inputs are sampled using From, To and Samples.","note");
        description->setWordWrap(true);layout->addWidget(description);
        auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
    }
    Json values()const{
        Json out;
        for(auto it=fields.cbegin();it!=fields.cend();++it)out[it.key()]=it.value()->value();
        return out;
    }
};

// The worker owns a snapshot of the inputs. Selection is rechecked through
// the same core before returning the new assembly to the undoable editor.
class Worker final:public QThread{
public:
    Assembly source;
    Json request,report;
    int index=0;
    QString error;
    std::optional<Assembly> design;
    void run()override{
        try{
            if(index)design=fitStudyCandidate(source,request,index);
            else report=fitStudy(source,request);
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="The modeling kernel could not complete this study.";}
    }
};

QJsonArray uniquePairs(const Assembly& source,const Build& model){
    const auto all=scanFits(source,model)["pairs"].toArray();
    QMap<QPair<int,int>,int> counts;
    auto key=[](const Json& pair){return qMakePair(pair["holeId"].toInt(),pair["shaftId"].toInt());};
    for(const auto& item:all)++counts[key(item.toObject())];
    QJsonArray rows;
    for(const auto& item:all)if(counts.value(key(item.toObject()))==1)rows.append(item);
    return rows;
}

class Panel final:public QDialog{
    const Assembly& source;
    const Build& initial;
    QJsonArray pairs;
    Json settings{{"maximumRadialMm",.18}},report,request,previewPair;
    Build preview;
    Worker worker;
    bool running=false,changing=false;
    QWidget* controls=new QWidget;
    QComboBox *pair=new QComboBox,*input=new QComboBox,*mode=new QComboBox;
    QDoubleSpinBox *from=field("From mm",-1.e6,1.e6,8,.001),*to=field("To mm",-1.e6,1.e6,8,.001);
    QSpinBox* count=new QSpinBox;
    QCheckBox* cut=new QCheckBox("Section");
    QPushButton *exampleButton=new QPushButton("Use example"),*compare=new QPushButton("Compare"),
                *apply=new QPushButton("Apply design"),*save=new QPushButton("Export…"),
                *cancel=new QPushButton("Cancel"),*nearest=new QPushButton("Nearest"),
                *balanced=new QPushButton("Balanced");
    QLabel *stats=label("","stat"),*chosen=label("","stat"),*limit=label("","muted"),
           *summary=label("","muted"),*info=label(""),*details=label("","muted"),
           *gap=label("","stat"),*worst=label("","stat"),*scan=label("","stat");
    Chart* chart=new Chart;
    QProgressBar* loading=new QProgressBar;
    QTableWidget* table=new QTableWidget(0,8);
    Viewport* view=new Viewport;
    Json current()const{return pairs.at(pair->currentIndex()).toObject();}
    void message(const QString& value,bool problem=false){
        info->setText(value);info->setToolTip(value);
        info->setStyleSheet(problem?"color:#a43b1e;":"color:#526e84;");
    }
    void display(){
        if(previewPair.isEmpty()){view->setGeometryData({});return;}
        try{
            Build shown;
            std::vector<QColor> colors;
            for(int i=0;i<int(preview.world.size());++i){
                const bool h=previewPair["holeId"].toInt()==i+1,s=previewPair["shaftId"].toInt()==i+1;
                if(mode->currentIndex()==0&&!h&&!s)continue;
                if(mode->currentIndex()==2&&!h)continue;
                const auto& g=preview.world.at(i);
                shown.world.push_back(g);
                const auto first=colors.size();
                colors.insert(colors.end(),g->faces,QColor(h?"#6eb6c5":s?"#f3a55d":"#a5bacd"));
                if(h||s){
                    const int face=previewPair[h?"holeFace":"shaftFace"].toInt();
                    if(face<1||face>g->faces)throw std::runtime_error("Missing face in the preview.");
                    colors[first+face-1]=QColor(h?"#00afa1":"#f48b32");
                }
            }
            if(shown.world.empty())throw std::runtime_error("Empty fit preview.");
            Body g=shown.world.size()==1?shown.world.front():std::make_shared<Geometry>(merged(shown));
            view->setGeometryData(g);view->setFaceColors(colors);
            if(!cut->isChecked()){view->setSection(-1,.5);return;}
            const auto direction=previewPair["axis"].toArray(),center=previewPair["holeCenter"].toArray();
            int axis=1;
            for(int i:{0,2})if(std::abs(direction.at(i).toDouble())<std::abs(direction.at(axis).toDouble()))axis=i;
            const double lo[]={g->low.x,g->low.y,g->low.z},hi[]={g->high.x,g->high.y,g->high.z};
            const double span=hi[axis]-lo[axis];
            view->setSection(axis,span>0?(center.at(axis).toDouble()-lo[axis])/span:.5,axis==1);
        }catch(const std::exception& e){
            view->setGeometryData({});message(QString::fromUtf8(e.what()),true);
        }
    }
    void resetStats(){
        apply->setEnabled(false);
        for(auto l:{gap,worst,scan})l->setText("—");
        worst->setStyleSheet({});details->clear();
    }
    void invalidate(){
        if(running||changing)return;
        report={};request={};chart->rows={};chart->selected=-1;chart->update();
        {QSignalBlocker block(table);table->setRowCount(0);}
        resetStats();save->setEnabled(false);nearest->setEnabled(false);balanced->setEnabled(false);
        stats->setText("SAMPLED DESIGNS");chosen->setText("Original assembly");
        summary->setText("Base   "+number(input->currentData().toDouble())+" mm");
        to->setEnabled(count->value()>1);
        try{
            const auto normalized=evaluateFitWindow(current(),settings);
            settings=normalized["settings"].toObject();
            limit->setText("Radial   "+gapRange(settings)+"     /     Bore   "+thermal(settings,"hole")+
                           "     /     Shaft   "+thermal(settings,"shaft"));
            limit->setToolTip(limit->text());
            const bool flat=count->value()>1&&from->value()==to->value();
            compare->setEnabled(!flat);
            message(flat?"Choose distinct endpoints for multiple samples.":"Compare the range to preview each rebuilt design.",flat);
        }catch(const std::exception& e){
            limit->setText("Check conditions");compare->setEnabled(false);message(QString::fromUtf8(e.what()),true);
        }
        if(previewPair!=current()||preview.world!=initial.world){
            preview=initial;previewPair=current();display();
        }
    }
    void range(){
        if(changing)return;
        changing=true;
        const double base=input->currentData().toDouble();
        const double step=std::max(.000001,std::abs(base)*.01);
        for(auto spin:{from,to})spin->setSingleStep(step);
        from->setValue(base-2*step);to->setValue(base+2*step);count->setValue(5);
        changing=false;invalidate();
    }
    void preset(){
        changing=true;
        for(int i=0;i<pairs.size();++i){
            auto p=pairs.at(i).toObject();
            if(p["holeId"]==2&&p["shaftId"]==1){pair->setCurrentIndex(i);break;}
        }
        input->setCurrentText("clearance");
        from->setSingleStep(.001);to->setSingleStep(.001);
        from->setValue(.155);to->setValue(.160);count->setValue(6);settings=example();
        changing=false;invalidate();
    }
    void adjust(){
        Conditions editor(this,settings);
        if(editor.exec()!=QDialog::Accepted)return;
        auto next=editor.values();
        try{
            auto result=evaluateFitWindow(current(),next);
            settings=result["settings"].toObject();invalidate();
        }catch(const std::exception& e){QMessageBox::warning(this,"Fit conditions",QString::fromUtf8(e.what()));}
    }
    void select(int row){
        resetStats();chart->selected=row;chart->update();
        if(row<0||row>=chart->rows.size()){
            previewPair={};display();chosen->setText("Select a sample");return;
        }
        const auto r=chart->rows.at(row).toObject();
        const auto index=r["index"].toInt();
        const auto value=r["value"].toDouble();
        const bool ok=r["eligible"].toBool();
        chosen->setText(sampleId(index)+"    /    "+number(value)+" mm    /    "+state(r));
        try{
            if(!r["ok"].toBool())throw std::runtime_error(r["error"].toString().toStdString());
            const auto design=applyVariant(source,QJsonArray{Json{{"name",request.value("parameter")},{"value",value}}});
            preview=rebuild(design,&initial);
            const auto candidates=scanFits(design,preview,report.value("holeId").toInt(),report.value("shaftId").toInt())["pairs"].toArray();
            if(candidates.size()!=1)throw std::runtime_error("The preview fit is missing or ambiguous.");
            previewPair=candidates.first().toObject();
            if(previewPair.value("holeFace")!=r["holeFace"]||previewPair.value("shaftFace")!=r["shaftFace"])
                throw std::runtime_error("Preview surface IDs changed.");
            gap->setText(number(r["minRadialMm"].toDouble())+" – "+number(r["maxRadialMm"].toDouble())+" mm");
            worst->setText(margin(r["worstMarginMm"].toDouble())+" µm");
            worst->setStyleSheet("color:"+(ok?positive:negative).name()+";");
            scan->setText(QString("%1 / %2").arg(r["interferences"].toInt()).arg(r["pairs"].toInt()));
            details->setText("Bore Ø "+number(r["holeDiameterMm"].toDouble())+" mm     /     Shaft Ø "+
                number(r["shaftDiameterMm"].toDouble())+" mm     /     "+number(r["massG"].toDouble(),7)+" g");
            const bool same=design.parameters==source.parameters;
            apply->setEnabled(ok&&!same&&!running);
            if(!ok)message(r["interferences"].toInt()?"Assembly interference detected. Choose a passing design.":
                "Outside the radial limits. Choose a passing design.",true);
            else if(same)message("This sample matches the current input.");
            else message("Preview only. Apply design rechecks this sample and adds one undo step.");
            display();
        }catch(const std::exception& e){
            previewPair={};display();message(QString::fromUtf8(e.what()),true);
        }
    }
    void jump(int index){
        if(index>0&&index<=table->rowCount())table->setCurrentCell(index-1,0);
    }
    void launch(int index){
        if(running)return;
        if(!index){
            invalidate();if(!compare->isEnabled())return;
            QJsonArray values;
            const auto n=count->value();
            for(int i=0;i<n;++i)values.append(n==1?from->value():std::lerp(from->value(),to->value(),double(i)/(n-1)));
            const auto p=current();
            request={{"parameter",input->currentText()},{"values",values},{"settings",settings},
                     {"holeId",p["holeId"]},{"shaftId",p["shaftId"]}};
        }else if(!apply->isEnabled())return;
        worker.request=request;worker.index=index;worker.source=source;
        worker.report={};worker.design.reset();worker.error.clear();
        running=true;loading->show();
        for(auto w:{controls,static_cast<QWidget*>(table),static_cast<QWidget*>(chart)})w->setEnabled(false);
        for(auto b:{apply,cancel,save,nearest,balanced})b->setEnabled(false);
        message(index?"Rechecking the selected design…":"Rebuilding samples and checking all nominal assembly pairs…");
        worker.start();
    }
    void finish(){
        worker.wait();running=false;loading->hide();
        controls->setEnabled(true);table->setEnabled(true);chart->setEnabled(true);cancel->setEnabled(true);
        if(worker.design){accept();return;}
        if(!worker.error.isEmpty()){invalidate();message(worker.error,true);return;}
        report=worker.report;chart->rows=report.value("rows").toArray();
        const auto n=int(chart->rows.size());
        if(!n){message("No results were returned.",true);return;}
        {
            QSignalBlocker block(table);
            table->setRowCount(n);
            for(int row=0;row<n;++row){
                const auto r=chart->rows.at(row).toObject();
                const auto data=columns(r);
                for(int col=0;col<data.size();++col){
                    auto cell=new QTableWidgetItem(data.at(col));
                    cell->setTextAlignment((col==0||col==7?Qt::AlignHCenter:Qt::AlignRight)|Qt::AlignVCenter);
                    if(col==7)cell->setForeground(r["eligible"].toBool()?positive:negative);
                    if(col==4||col==5)if(data.at(col).startsWith('-'))cell->setForeground(negative);
                    cell->setToolTip(Qt::convertFromPlainText(r["ok"].toBool()?data.at(col):r["error"].toString()));
                    table->setItem(row,col,cell);
                }
            }
        }
        stats->setText(QString("%1 / %2 eligible    ·    %3 invalid").arg(report.value("eligibleCount").toInt()).arg(n).arg(report.value("failed").toInt()));
        const auto a=report.value("nearestIndex").toInt(),b=report.value("balancedIndex").toInt();
        nearest->setEnabled(a>0);balanced->setEnabled(b>0);save->setEnabled(true);
        jump(b?b:1);
    }
    void publish(){
        if(running||report.isEmpty())return;
        QString format="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export fit study","fit-study",format+";;CSV comparison (*.csv);;JSON report (*.json)",&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("CSV")?".csv":format.startsWith("JSON")?".json":".png";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            if(path.endsWith(".png",Qt::CaseInsensitive)){
                QSaveFile file(path);
                if(!file.open(QIODevice::WriteOnly)||!fitStudySheet(report).save(&file,"PNG")||!file.commit())
                    throw std::runtime_error("Cannot save the study sheet.");
            }else exportFitStudy(report,path);
            message("Saved    "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Export fit study",QString::fromUtf8(e.what()));}
    }
    void setup(int selected){
        auto grid=new QVBoxLayout(controls);grid->setContentsMargins(15,9,15,10);grid->setSpacing(6);
        for(auto combo:{pair,input}){
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(combo==pair?18:9);
        }
        pair->setAccessibleName("Bore and shaft");input->setAccessibleName("Independent input in millimetres");
        int first=-1;
        bool hasDemoPair=false;
        for(int i=0;i<pairs.size();++i){
            auto p=pairs.at(i).toObject();
            if(first<0&&(p["holeId"]==selected+1||p["shaftId"]==selected+1))first=i;
            if(p["holeId"]==2&&p["shaftId"]==1)hasDemoPair=true;
            const auto title=QString("%1  %2   /   %3  %4").arg(p["holeId"].toInt()).arg(p["holeName"].toString())
                .arg(p["shaftId"].toInt()).arg(p["shaftName"].toString());
            pair->addItem(title);pair->setItemData(i,title,Qt::ToolTipRole);
        }
        pair->setCurrentIndex(std::max(first,0));
        for(const auto& item:source.parameters)if(item.expression.isEmpty())input->addItem(item.name,item.value);
        if(input->findText("clearance")>=0)input->setCurrentText("clearance");
        exampleButton->setEnabled(hasDemoPair&&input->findText("clearance")>=0);
        exampleButton->setToolTip("Use the illustrative clearance sweep on File > Examples > Shaft and housing.");
        auto top=new QHBoxLayout;
        auto settingsButton=new QPushButton("Conditions…");
        limit->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(label("BORE / SHAFT","section"));top->addWidget(pair,4);
        top->addWidget(limit,6);top->addWidget(settingsButton);top->addWidget(exampleButton);
        grid->addLayout(top);
        auto bottom=new QHBoxLayout;
        count->setRange(1,16);count->setAccessibleName("Number of samples");
        bottom->addWidget(label("INPUT    /    mm","section"));bottom->addWidget(input,2);
        for(auto box:{from,to}){
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);box->setMinimumWidth(118);
            bottom->addWidget(label(box==from?"From":"To","section"));bottom->addWidget(box,1);
            connect(box,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
        }
        bottom->addWidget(label("Samples","section"));bottom->addWidget(count);
        bottom->addWidget(summary);bottom->addSpacing(8);bottom->addWidget(compare);compare->setObjectName("primary");
        grid->addLayout(bottom);
        connect(settingsButton,&QPushButton::clicked,this,[this]{adjust();});
        connect(exampleButton,&QPushButton::clicked,this,[this]{preset();});
        connect(pair,&QComboBox::currentIndexChanged,this,[this]{invalidate();});
        connect(input,&QComboBox::currentIndexChanged,this,[this]{range();});
        connect(count,&QSpinBox::valueChanged,this,[this]{invalidate();});
        connect(compare,&QPushButton::clicked,this,[this]{launch(0);});
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
    }
    void results(QVBoxLayout* left){
        left->setSpacing(8);
        left->addWidget(chart,5);
        auto commands=new QHBoxLayout;
        commands->addWidget(stats);commands->addStretch();
        nearest->setToolTip("Passing sample with the smallest change from the original input.");
        balanced->setToolTip("Passing sample with the largest margin to its nearer limit.");
        commands->addWidget(nearest);commands->addWidget(balanced);
        left->addLayout(commands);
        table->setHorizontalHeaderLabels(titles);
        table->setAccessibleName("Sampled designs and clearance margins");
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(31);
        auto header=table->horizontalHeader();header->setSectionResizeMode(QHeaderView::Stretch);
        header->setMinimumSectionSize(46);
        for(int i:{0,7}){
            header->setSectionResizeMode(i,QHeaderView::Fixed);
            table->setColumnWidth(i,i?88:47);
        }
        table->setMinimumWidth(580);table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:2px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 1px;}");
        left->addWidget(table,5);
        chart->choose=[this](int i){jump(i+1);};
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{
            const auto rows=table->selectedRanges();select(rows.isEmpty()?-1:rows.first().topRow());
        });
        connect(nearest,&QPushButton::clicked,this,[this]{jump(report.value("nearestIndex").toInt());});
        connect(balanced,&QPushButton::clicked,this,[this]{jump(report.value("balancedIndex").toInt());});
    }
    void canvas(QVBoxLayout* right){
        auto commands=new QHBoxLayout;
        mode->addItems({"Fit pair","Assembly","Bore only"});
        mode->setAccessibleName("Visible components");commands->addWidget(mode);
        cut->setChecked(true);commands->addWidget(cut);commands->addStretch();
        for(QString name:{"Iso","Front","Fit"}){
            auto button=new QPushButton(name);commands->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,name]{if(name=="Fit")view->fitAll();else view->orient(name);});
        }
        right->addLayout(commands);
        view->setGrid(false);view->setDimensions(false);right->addWidget(view,1);
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{display();});
        connect(cut,&QCheckBox::toggled,this,[this]{display();});
        auto panel=new QFrame;panel->setObjectName("preview");
        panel->setStyleSheet("#preview{background:white;border:1px solid #cbdae3;border-radius:4px;}");
        auto layout=new QVBoxLayout(panel);layout->setSpacing(6);
        layout->addWidget(chosen);
        details->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);layout->addWidget(details);
        auto metrics=new QGridLayout;
        auto cell=[&](int i,const QString& title,QLabel* data){
            metrics->addWidget(label(title,"section"),0,i);metrics->addWidget(data,1,i);
        };
        cell(0,"RADIAL RANGE",gap);cell(1,"MIN. MARGIN",worst);cell(2,"CLASH / PAIRS",scan);
        gap->setWordWrap(true);layout->addLayout(metrics);right->addWidget(panel);
    }
    void reject()override{if(!running)QDialog::reject();}
public:
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected,const QJsonArray& rows)
        :QDialog(parent),source(a),initial(b),pairs(rows){
        setWindowTitle("Fit study    /    Zerix");resize(1220,774);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto banner=new QFrame;banner->setObjectName("studyHead");banner->setStyleSheet("#studyHead{background:#102d40;}");
        auto title=new QHBoxLayout(banner);title->setContentsMargins(17,10,17,10);
        auto prefix=label("DESIGN    /");prefix->setStyleSheet("font-weight:600;color:#83e9de;");
        auto name=label("Fit study");name->setStyleSheet("font-size:19px;font-weight:600;color:white;");
        auto subtitle=label(source.title);subtitle->setStyleSheet("color:#dcebf1;");subtitle->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        subtitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        title->addWidget(prefix);title->addWidget(name);title->addWidget(subtitle,1);root->addWidget(banner);
        setup(selected);root->addWidget(controls);
        auto body=new QHBoxLayout;body->setContentsMargins(15,0,15,6);body->setSpacing(14);
        auto left=new QVBoxLayout;results(left);body->addLayout(left,57);
        auto right=new QVBoxLayout;canvas(right);body->addLayout(right,43);
        root->addLayout(body,1);
        auto footer=new QHBoxLayout;footer->setContentsMargins(15,7,15,12);
        loading->setRange(0,0);loading->setFixedSize(94,8);loading->hide();
        footer->addWidget(save);footer->addWidget(loading);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(info,1);footer->addWidget(cancel);footer->addWidget(apply);apply->setObjectName("primary");
        root->addLayout(footer);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        connect(apply,&QPushButton::clicked,this,[this]{
            if(apply->isEnabled()&&chart->selected>=0)launch(chart->selected+1);
        });
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        range();
    }
    ~Panel()override{worker.wait();}
    std::optional<Assembly> run(){
        if(exec()!=QDialog::Accepted)return {};
        return std::move(worker.design);
    }
    void exercise(const QString& path,bool sheet){
        auto ensure=[](bool pass,const char* why){if(!pass)throw std::runtime_error(why);};
        auto complete=[&]{
            ensure(running&&!apply->isEnabled()&&!save->isEnabled(),"Study not running or stale actions enabled.");
            worker.wait();qApp->processEvents();
            ensure(!running&&worker.error.isEmpty(),"Study worker failed.");
        };
        show();qApp->processEvents();
        exampleButton->click();compare->click();complete();
        ensure(table->rowCount()==6&&save->isEnabled()&&apply->isEnabled(),"Example did not produce six rows.");
        ensure(chart->selected==3&&report.value("eligibleCount").toInt()==3,"Balanced row mismatch.");
        ensure(std::abs(previewPair.value("holeDiameterMm").toDouble()-24.316)<1e-8,"Preview diameter mismatch.");
        view->setFocus();view->fitAll();qApp->processEvents();
        if(!path.isEmpty()){
            const auto image=sheet?fitStudySheet(report):grab().toImage();
            ensure(image.save(path),"Failed to save the fit study image.");return;
        }
        ensure(fitStudySheet(report).size()==QSize(1800,1120),"Sheet dimensions mismatch.");
        chart->choose(0);ensure(!apply->isEnabled()&&chart->selected==0,"Rejected sample can be applied.");
        nearest->click();ensure(chart->selected==2&&apply->isEnabled(),"Nearest selection mismatch.");
        balanced->click();ensure(chart->selected==3&&apply->isEnabled(),"Balanced selection mismatch.");
        mode->setCurrentIndex(1);cut->setChecked(false);qApp->processEvents();
        count->setValue(1);ensure(!apply->isEnabled()&&!save->isEnabled()&&!table->rowCount()&&!to->isEnabled(),"Stale study actions.");
        compare->click();complete();
        ensure(!balanced->isEnabled()&&!nearest->isEnabled()&&!apply->isEnabled(),"A failing study has selectable winners.");
        from->setValue(.158);compare->click();complete();
        ensure(apply->isEnabled()&&chart->selected==0,"Single valid sample not selected.");
        apply->click();complete();
        ensure(result()==QDialog::Accepted&&worker.design.has_value(),"Eligible sample not accepted.");
        ensure(std::abs(worker.design->parts.at(1).shape.bore-24.316)<1e-8&&
               std::abs(source.parts.at(1).shape.bore-24.3)<1e-8,"Undoable copy mismatch.");
    }
};
}

std::optional<Assembly> fitStudyDialog(QWidget* parent,const Assembly& a,const Build& model,int selected){
    try{
        if(std::none_of(a.parameters.begin(),a.parameters.end(),[](const auto& p){return p.expression.isEmpty();})){
            QMessageBox::information(parent,"Fit study","Add an independent input with Ctrl+Shift+D, or open File > Examples > Shaft and housing.");
            return {};
        }
        const auto rows=uniquePairs(a,model);
        if(rows.isEmpty()){
            QMessageBox::information(parent,"Fit study","Choose an assembly with a single matching bore and shaft per component pair.");
            return {};
        }
        Panel dialog(parent,a,model,selected,rows);return dialog.run();
    }catch(const std::exception& e){QMessageBox::warning(parent,"Fit study",QString::fromUtf8(e.what()));return {};}
}
void testFitStudyDialog(const QString& path,bool sheet){
    const auto source=parametersDemo();const auto model=rebuild(source);
    const auto rows=uniquePairs(source,model);
    if(rows.isEmpty())throw std::runtime_error("No fit pairs in the example.");
    Panel dialog(nullptr,source,model,0,rows);dialog.exercise(path,sheet);
}
}
