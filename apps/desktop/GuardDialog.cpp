#include "GuardDialog.h"
#include "Viewport.h"
#include "branding.h"
#include "adapters/Sweep.h"

#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <stdexcept>

namespace zx {
namespace {
const QColor orange("#d35828"),teal("#0d8380"),navy("#18384f"),muted("#526f82");

void require(bool ok,const QString& message="Clearance guard dialog check failed."){
    if(!ok)throw std::runtime_error(message.toStdString());
}
QString scalar(double v){return QString::number(v,'g',7);}
QString seconds(double t){return QString::number(t,'f',7)+" s";}
QLabel* label(const QString& text,const char* role){
    auto l=new QLabel(text);l->setObjectName(role);l->setTextFormat(Qt::PlainText);return l;
}
QColor ink(const QString& state){
    if(state=="Interference")return QColor("#ad381e");
    if(state=="Near")return QColor("#a26108");
    if(state=="Contact")return QColor("#623c8f");
    return teal;
}
struct Probe{
    double time,gap,overlap;
    QString state;
};

// Discrete stems mark actual measurements. Interpolating a curve between
// them could imply a clearance that the geometry kernel never measured.
class ProbePlot final : public QWidget {
    std::vector<Probe> points;
    double from=0,to=1,peak=1,limit=0,possible=-1,hit=-1,duration=1;
    int selected=-1;
    static constexpr int left=64,right=32,top=39,bottom=29;
    double x(double t)const{return left+(width()-left-right)*(t-from)/(to-from);}
    double y(double value)const{return top+(height()-top-bottom)*(1-value/peak);}
    bool visible(const Probe& p)const{return p.time>=from&&p.time<=to;}
    void pick(QPointF pos){
        if(!onPick||points.empty())return;
        int target=-1;double best=0;
        for(int i=0;i<int(points.size());++i){
            const auto& p=points[i];if(!visible(p))continue;
            double distance=std::abs(x(p.time)-pos.x());
            if(target<0||distance<best){target=i;best=distance;}
        }
        if(target>=0&&target!=selected)onPick(target);
    }
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)pick(e->position());}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)pick(e->position());}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),Qt::white);p.setPen(muted);
        if(points.empty()){
            p.drawText(rect(),Qt::AlignCenter,"Run guard to inspect measured gaps along the motion.");return;
        }
        auto f=font();f.setPixelSize(11);p.setFont(f);
        const double end=width()-right;
        p.drawText(12,21,"GAP  /  mm");
        p.setPen(QPen(QColor("#ad6412"),1.4,Qt::DashLine));p.drawLine(99,17,118,17);
        p.setPen(muted);p.drawText(124,21,"Limit  "+scalar(limit)+" mm");
        if(selected>=0){
            const auto& v=points[selected];
            p.setPen(navy);f.setWeight(QFont::DemiBold);p.setFont(f);
            p.drawText(QRect(0,0,width()-12,34),Qt::AlignRight|Qt::AlignVCenter,
                       seconds(v.time)+"    /    "+scalar(v.gap)+" mm");
            f.setWeight(QFont::Normal);p.setFont(f);
        }
        if(possible>=0){
            double a=std::clamp(x(possible),double(left),end),b=hit<0?end:std::clamp(x(hit),double(left),end);
            p.fillRect(QRectF(a,top,std::max(1.,b-a),y(0)-top),QColor("#fcebd8"));
        }
        for(int i=0;i<=4;++i){
            double value=i*.25*peak,yy=y(value);
            p.setPen(QColor("#dce6ec"));p.drawLine(QPointF(left,yy),QPointF(end,yy));
            p.setPen(muted);p.drawText(QRectF(1,yy-9,left-8,18),Qt::AlignRight|Qt::AlignVCenter,
                                        QString::number(value,'g',4));
        }
        int ticks=(width()>=550?4:3);
        for(int i=0;i<=ticks;++i){
            double time=std::lerp(from,to,double(i)/ticks);
            const auto tick=QString::number(time,'g',8)+" s";
            double xx=std::clamp(x(time),48.,width()-48.);
            p.drawText(QRectF(xx-48,y(0)+6,96,18),Qt::AlignCenter,tick);
        }
        p.setPen(QPen(QColor("#ad6412"),1.5,Qt::DashLine));
        p.drawLine(QPointF(left,y(limit)),QPointF(end,y(limit)));
        p.setRenderHint(QPainter::Antialiasing);
        for(const auto& v:points){
            if(!visible(v))continue;
            double xx=x(v.time),yy=y(v.gap);
            QColor color=ink(v.state);p.setPen(QPen(color.lighter(155),1.2));
            p.drawLine(QPointF(xx,y(0)),QPointF(xx,yy));
            p.setPen(Qt::NoPen);p.setBrush(color);p.drawEllipse(QPointF(xx,yy),3.1,3.1);
        }
        if(selected>=0&&visible(points[selected])){
            const auto& v=points[selected];const double xx=x(v.time);
            p.setPen(QPen(navy,1.3,Qt::DashLine));
            p.drawLine(QPointF(xx,top),QPointF(xx,y(0)+3));
            p.setPen(QPen(navy,1.6));p.setBrush(Qt::white);p.drawEllipse(QPointF(xx,y(v.gap)),6.,6.);
            p.setBrush(ink(v.state));p.setPen(Qt::NoPen);p.drawEllipse(QPointF(xx,y(v.gap)),3.4,3.4);
        }
    }
public:
    std::function<void(int)> onPick;
    ProbePlot(){
        setMinimumSize(415,176);setCursor(Qt::CrossCursor);
        setToolTip("Click a measured instant. The shaded band starts at the first time not ruled out.");
    }
    void load(const std::vector<Probe>& rows,const QJsonObject& report){
        points=rows;selected=-1;
        duration=report["seconds"].toDouble(1);limit=report["clearanceMm"].toDouble();
        possible=report["possibleFrom"].toDouble(-1);hit=report["firstHit"].toDouble(-1);
        zoom(false);
    }
    void zoom(bool enabled){
        from=0;to=duration;
        if(enabled&&hit>=0){
            double span=std::max({duration*.00001,(hit-possible)*4,1.e-5});
            from=std::max(0.,hit-span);to=std::min(duration,hit+span);
        }
        peak=std::max(.000001,limit);
        for(const auto& v:points)if(visible(v))peak=std::max(peak,v.gap);
        peak*=1.08;update();
    }
    bool includes(int i)const{return visible(points.at(i));}
    void select(int i){selected=i;update();}
};

class Guard final: public QDialog {
    const Assembly& model;
    const Sequence& clip;
    const Build base;
    QComboBox *a=new QComboBox,*b=new QComboBox;
    QDoubleSpinBox *limit=new QDoubleSpinBox,*tolerance=new QDoubleSpinBox;
    QSpinBox* budget=new QSpinBox;
    QPushButton *run=new QPushButton("Run guard"),*save=new QPushButton("Save JSON…"),
                *jump=new QPushButton("Go to probe"),*first=new QPushButton("First hit");
    QCheckBox *isolate=new QCheckBox("Pair only"),*zoom=new QCheckBox("Zoom near hit");
    QLabel *badge=label("","stat"),*summary=label("","stat"),*status=label("","muted"),
           *count=label("","muted"),*detail=label("","stat");
    QTableWidget* table=new QTableWidget;
    ProbePlot* plot=new ProbePlot;
    Viewport* preview=new Viewport;
    QProgressBar* progress=new QProgressBar;
    std::vector<Probe> probes;
    QJsonObject report;
    int selected=-1,hitRow=-1;
    QProcess worker;
    std::unique_ptr<QTemporaryDir> snapshot;
    bool cancelled=false,closing=false;

    void note(const QString& text,bool error=false){
        status->setText(text);status->setToolTip(text);
        status->setStyleSheet(error?"color:#a73512;":"color:#42627d;");
    }
    void outcome(QString name,QString message,QString fg,QString bg){
        badge->setText(name);
        badge->setStyleSheet("padding:7px 12px;border-radius:4px;color:"+fg+";background:"+bg+";font-weight:600;");
        summary->setText(message);summary->setToolTip(message);
    }
    void pose(bool fit){
        try{
            const double t=selected<0?0:probes.at(selected).time;
            const auto state=rebuild(sequencePose(model,clip,t),&base);
            Build visible;
            std::vector<QColor> colors;
            for(int i=0;i<int(state.world.size());++i){
                bool one=i==a->currentIndex(),two=i==b->currentIndex();
                if(isolate->isChecked()&&!one&&!two)continue;
                visible.world.push_back(state.world[i]);
                colors.insert(colors.end(),state.world[i]->faces,one?orange:two?teal:QColor("#c1d0dd"));
            }
            preview->setGeometryData(std::make_shared<Geometry>(merged(visible)),fit);
            preview->setFaceColors(colors);
        }catch(const std::exception& e){preview->setGeometryData({});note(QString::fromUtf8(e.what()),true);}
    }
    void inspect(int row){
        if(row<0||row>=int(probes.size()))return;
        selected=row;
        const auto& v=probes.at(row);
        if(!plot->includes(row))zoom->setChecked(false);
        plot->select(row);jump->setEnabled(true);jump->setText("Go to "+seconds(v.time));
        detail->setText(v.state+"    /    "+(v.overlap>0?scalar(v.overlap)+" mm³ overlap":scalar(v.gap)+" mm gap"));
        detail->setStyleSheet("color:"+ink(v.state).name()+";");
        pose(false);
    }
    void pick(int row){
        if(row<0||row>=table->rowCount())return;
        table->setCurrentCell(row,0);
        table->scrollToItem(table->item(row,0),QAbstractItemView::PositionAtCenter);
    }
    void clear(){
        report={};probes.clear();selected=hitRow=-1;
        plot->load({},{});table->setRowCount(0);count->clear();detail->clear();
        zoom->setChecked(false);zoom->setEnabled(false);first->setEnabled(false);
        jump->setEnabled(false);jump->setText("Go to probe");save->setEnabled(false);
        bool valid=a->currentIndex()!=b->currentIndex();
        run->setEnabled(valid);
        outcome("Ready","Find the first time the pair reaches the clearance limit.","#214d67","#deecf5");
        note(valid?"The search refines uncertain intervals between motion keys.":"Choose two different components.",!valid);
        pose(true);
    }
    void load(const QJsonObject& data){
        auto check=[](bool pass){require(pass,"The worker returned an invalid guard result.");};
        const auto result=data["status"].toString();
        const auto rows=data["probes"].toArray();
        const auto hit=data["firstHit"].toDouble(-1),possible=data["possibleFrom"].toDouble(-1);
        const auto resolved=data["resolved"].toBool();
        check(data["schema"]=="zerix.guard/1"&&data["a"].toInt()==a->currentIndex()+1&&
              data["b"].toInt()==b->currentIndex()+1&&data["seconds"].toDouble()==clip.seconds&&
              data["clearanceMm"].toDouble(-1)==limit->value()&&data["toleranceMs"].toDouble()==tolerance->value()&&
              data["budget"].toInt()==budget->value()&&data["resolved"].isBool()&&data["exhausted"].isBool()&&
              !rows.empty()&&rows.size()<=budget->value()&&rows.size()==data["checks"].toInt());
        check(result=="Clear"||result=="Unresolved"||result=="Violation");
        check((result=="Violation")==data["firstHit"].isDouble()&&
              (result=="Clear")==data["possibleFrom"].isNull());
        check(result=="Clear"?(resolved&&data["lowerBoundMm"].isDouble()):possible>=0&&possible<=clip.seconds);
        check(result!="Unresolved"||!resolved);
        if(hit>=0)check(possible<=hit&&hit<=clip.seconds&&data["bracketMs"].toDouble(-1)>=0);
        const QStringList states{"Clear","Contact","Interference","Near"};
        for(const auto& item:rows){
            const auto o=item.toObject();
            Probe v{o["time"].toDouble(-1),o["gapMm"].toDouble(-1),o["overlapMm3"].toDouble(-1),o["state"].toString()};
            check(v.time>=0&&v.time<=clip.seconds&&v.gap>=0&&v.overlap>=0&&states.contains(v.state));
            check(probes.empty()||probes.back().time<v.time);
            if(v.state!="Clear"&&hitRow<0)hitRow=int(probes.size());
            probes.push_back(v);
        }
        check((hitRow>=0)==(result=="Violation"));
        if(hitRow>=0)check(probes[hitRow].time==hit);
        report=data;plot->load(probes,report);
        int target=0;
        if(hitRow>=0){
            target=hitRow;first->setEnabled(true);zoom->setEnabled(true);
            auto text=seconds(possible)+"   –   "+seconds(hit)+"     /     "+scalar(data["bracketMs"].toDouble())+" ms";
            outcome(resolved?"Violation measured":"Violation • wide bracket",text,"#a93716","#ffeadf");
            note(resolved?"The first breach lies in the displayed time range. Later motion may be unchecked.":
                 "A breach was measured. Earlier times remain uncertain. Increase the budget or review the tolerance.",!resolved);
        }else if(result=="Clear"){
            outcome("Clear","Gap lower bound    "+scalar(data["lowerBoundMm"].toDouble())+" mm    /    entire clip",
                    "#02635c","#daf2ed");
            note("No breach under the rigid motion bounds and geometry tolerances. This is not a safety certification.");
            for(int i=1;i<int(probes.size());++i)if(probes[i].gap<probes[target].gap)target=i;
        }else{
            outcome("Unresolved","Possible breach from    "+seconds(possible),"#8c4a09","#fff1d2");
            note(data["exhausted"].toBool()?"Probe budget exhausted. Raise the budget and run again.":
                 "Numerical precision reached. Inspect the pair near the indicated time.",true);
            for(int i=1;i<int(probes.size());++i)
                if(std::abs(probes[i].time-possible)<std::abs(probes[target].time-possible))target=i;
        }
        count->setText(QString("%1 / %2 probes").arg(rows.size()).arg(budget->value()));
        count->setToolTip(data["warning"].toString());
        table->setRowCount(int(probes.size()));
        for(int i=0;i<int(probes.size());++i){
            const auto& v=probes[i];
            auto cell=[&](int col,const QString& text){
                auto item=new QTableWidgetItem(text);
                item->setTextAlignment((col==1?Qt::AlignLeft:Qt::AlignRight)|Qt::AlignVCenter);
                table->setItem(i,col,item);item->setToolTip(text);
                return item;
            };
            cell(0,QString::number(v.time,'f',7))->setToolTip(QString::number(v.time,'g',17));
            cell(1,v.state)->setForeground(ink(v.state));
            cell(2,scalar(v.gap))->setToolTip(QString::number(v.gap,'g',17));
            cell(3,scalar(v.overlap))->setToolTip(QString::number(v.overlap,'g',17));
        }
        save->setEnabled(true);pick(target);
    }
    void busy(bool on){
        a->setEnabled(!on);b->setEnabled(!on);limit->setEnabled(!on);
        tolerance->setEnabled(!on);budget->setEnabled(!on);progress->setVisible(on);
        run->setEnabled(true);run->setText(on?"Cancel":"Run guard");
    }
    void finish(bool failed=false){
        if(!snapshot)return;
        snapshot.reset();busy(false);
        if(closing){QDialog::reject();return;}
        if(cancelled){note("Search cancelled.");return;}
        if(failed){note("Keep zerix-cli in the same folder as Zerix.",true);return;}
        auto data=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
        if(worker.exitCode()!=0||worker.exitStatus()!=QProcess::NormalExit||!data["ok"].toBool()){
            note(data["error"].toString("Search failed. No results were kept."),true);return;
        }
        try{load(data);}
        catch(const std::exception& e){clear();note(QString::fromUtf8(e.what()),true);}
    }
    void start(){
        clear();cancelled=false;
        try{
            snapshot=std::make_unique<QTemporaryDir>();
            require(snapshot->isValid(),"Temporary folder unavailable.");
            auto input=snapshot->filePath("assembly.zasm"),motion=snapshot->filePath("clip.zmotion");
            saveAssembly(model,input);saveSequence(model,clip,motion);
            auto exe=QCoreApplication::applicationDirPath()+"/zerix-cli";
#ifdef _WIN32
            exe+=".exe";
#endif
            const QStringList args{"assembly","guard",input,motion,QString::number(a->currentIndex()+1),
                QString::number(b->currentIndex()+1),QString::number(limit->value(),'g',16),
                QString::number(tolerance->value(),'g',16),QString::number(budget->value())};
            busy(true);note("Checking motion intervals…");worker.start(exe,args);
        }catch(const std::exception& e){
            snapshot.reset();busy(false);note(QString::fromUtf8(e.what()),true);
        }
    }
    void cancel(){
        cancelled=true;run->setEnabled(false);note("Cancelling…");
        if(worker.state()==QProcess::Running)worker.kill();
    }
    void reject()override{
        if(snapshot){closing=true;cancel();}else QDialog::reject();
    }
    void write(const QString& path){
        const auto data=QJsonDocument(report).toJson();
        QSaveFile file(path);
        require(!report.isEmpty()&&file.open(QIODevice::WriteOnly)&&file.write(data)==data.size()&&file.commit(),
                "Could not save the guard report.");
    }
    void saveReport(){
        QFileDialog dialog(this,"Save guard report","guard.json","JSON (*.json)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix("json");
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        if(QFileInfo(path).suffix().toLower()!="json"){note("Use the .json extension.",true);return;}
        try{write(path);note("Saved "+QFileInfo(path).fileName());}
        catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void setup(){
        auto root=new QVBoxLayout(this);root->setContentsMargins(15,12,15,12);root->setSpacing(10);
        auto top=new QHBoxLayout;root->addLayout(top);
        top->addWidget(label("Clearance guard","heading"));
        auto title=label(model.title+"    /    "+scalar(clip.seconds)+" s","muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addSpacing(8);top->addWidget(title,1);top->addWidget(save);
        run->setObjectName("primary");run->setMinimumWidth(114);top->addWidget(run);

        auto inputs=new QHBoxLayout;root->addLayout(inputs);
        auto combo=[&](QComboBox* box,QString name,QColor color){
            auto l=label(name,"muted");
            l->setStyleSheet("color:"+color.name()+";font-weight:bold;");
            inputs->addWidget(l);
            for(int i=0;i<int(model.parts.size());++i)
                box->addItem(QString("%1  %2").arg(i+1,2,10,QChar('0')).arg(model.parts[i].name));
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->setMinimumWidth(92);inputs->addWidget(box,1);inputs->addSpacing(8);
        };
        combo(a,"Part A",orange);combo(b,"Part B",teal);
        limit->setDecimals(4);limit->setRange(0,1000);limit->setSingleStep(.1);limit->setSuffix(" mm");
        limit->setToolTip("A gap at or below this value counts as a breach.");
        tolerance->setDecimals(2);tolerance->setRange(.01,100);tolerance->setSingleStep(.1);
        tolerance->setValue(1);tolerance->setSuffix(" ms");
        tolerance->setToolTip("Target width of the time bracket for the first breach.");
        budget->setRange(8,4096);budget->setValue(512);budget->setSingleStep(32);
        budget->setToolTip("Maximum number of geometry probes.");
        auto setSpin=[&](QAbstractSpinBox* box,QString name){
            box->setKeyboardTracking(false);inputs->addWidget(label(name,"muted"));inputs->addWidget(box);
        };
        setSpin(limit,"Clearance");setSpin(tolerance,"Tolerance");setSpin(budget,"Budget");

        auto headline=new QHBoxLayout;root->addLayout(headline);
        headline->addWidget(badge);headline->addSpacing(6);
        summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        headline->addWidget(summary,1);headline->addWidget(count);
        auto body=new QHBoxLayout;root->addLayout(body,1);body->setSpacing(12);
        auto view=new QVBoxLayout;body->addLayout(view,5);
        preview->setGrid(false);preview->setDimensions(false);
        preview->setMinimumSize(250,220);view->addWidget(preview,1);
        auto fit=new QPushButton(art::icon("fit"),"Fit");
        auto caption=new QHBoxLayout;view->addLayout(caption);
        detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        caption->addWidget(detail,1);caption->addWidget(isolate);caption->addWidget(fit);
        connect(fit,&QPushButton::clicked,preview,&Viewport::fitAll);

        auto measurements=new QVBoxLayout;body->addLayout(measurements,6);
        measurements->addWidget(plot,5);
        auto tools=new QHBoxLayout;measurements->addLayout(tools);
        tools->addWidget(label("Measured probes","stat"));tools->addStretch(1);
        tools->addWidget(zoom);tools->addSpacing(8);tools->addWidget(first);
        measurements->addWidget(table,6);
        table->setColumnCount(4);table->setHorizontalHeaderLabels({"Time / s","State","Gap / mm","Overlap / mm³"});
        table->setAlternatingRowColors(true);table->setShowGrid(false);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(27);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->horizontalHeader()->setMinimumSectionSize(110);
        table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px 6px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
        auto footer=new QHBoxLayout;root->addLayout(footer);
        auto close=new QPushButton("Close");
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        progress->setRange(0,0);progress->setFixedSize(100,10);progress->hide();
        footer->addWidget(status,1);footer->addWidget(progress);footer->addWidget(close);
        jump->setObjectName("primary");jump->setMinimumWidth(172);footer->addWidget(jump);
        connect(close,&QPushButton::clicked,this,[this]{reject();});
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
    }
public:
    Guard(QWidget* parent,const Assembly& model_,const Sequence& clip_,int ia,int ib,double clearance=0,
          double toleranceMs=1,int pairBudget=512)
        :QDialog(parent),model(model_),clip(clip_),base(rebuild(model)){
        setWindowTitle("Clearance guard   /   Zerix");
        resize(QSize(1150,720).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        const int n=int(model.parts.size());
        require(n>=2,"Choose an assembly with at least two components.");
        validateSequence(model,clip);setup();
        bool fixture=n==20&&model.parts[19].name=="Transfer divider"&&model.parts[14].name=="Left jaw";
        if(ia<0||ia>=n)ia=fixture?14:clip.tracks.front().joint;
        if(ib<0||ib>=n||ib==ia){
            const bool dash=n==3&&ia==1&&model.parts[2].name=="Stop";
            ib=fixture&&ia!=19?19:dash?2:(ia==0?1:0);
        }
        limit->setValue(clearance);tolerance->setValue(toleranceMs);budget->setValue(pairBudget);
        a->setCurrentIndex(ia);b->setCurrentIndex(ib);clear();
        worker.setStandardInputFile(QProcess::nullDevice());
        connect(&worker,&QProcess::started,this,[this]{if(cancelled)worker.kill();});
        connect(&worker,&QProcess::finished,this,[this]{finish();});
        connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart)finish(true);
        });
        for(auto combo:{a,b})connect(combo,&QComboBox::currentIndexChanged,this,[this]{clear();});
        for(auto field:{limit,tolerance})connect(field,&QDoubleSpinBox::valueChanged,this,[this]{clear();});
        connect(budget,&QSpinBox::valueChanged,this,[this]{clear();});
        connect(run,&QPushButton::clicked,this,[this]{if(snapshot)cancel();else start();});
        connect(save,&QPushButton::clicked,this,[this]{saveReport();});
        connect(first,&QPushButton::clicked,this,[this]{pick(hitRow);});
        connect(zoom,&QCheckBox::toggled,this,[this](bool on){plot->zoom(on);if(on)pick(hitRow);});
        connect(isolate,&QCheckBox::toggled,this,[this]{pose(true);});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int row){inspect(row);});
        connect(jump,&QPushButton::clicked,this,[this]{if(selected>=0&&!snapshot)accept();});
        plot->onPick=[this](int row){pick(row);};
    }
    double selectedTime()const{return result()==QDialog::Accepted&&selected>=0?probes.at(selected).time:-1;}
    void check(const QString& picture){
        if(!picture.isEmpty())resize(1150,720);
        show();qApp->processEvents();
        auto wait=[&]{
            QElapsedTimer clock;clock.start();
            while(snapshot&&clock.elapsed()<120000)QCoreApplication::processEvents(QEventLoop::AllEvents,50);
            require(!snapshot,"Guard worker timeout.");
        };
        require(a->currentIndex()==14&&b->currentIndex()==19&&limit->value()==0&&tolerance->value()==1);
        b->setCurrentIndex(14);require(!run->isEnabled());
        b->setCurrentIndex(19);run->click();require(!a->isEnabled());run->click();wait();
        require(!jump->isEnabled()&&!save->isEnabled()&&report.isEmpty()&&run->isEnabled());
        auto search=[&]{run->click();wait();require(!report.isEmpty(),status->text());};
        search();
        require(hitRow>=0&&selected==hitRow&&first->isEnabled()&&save->isEnabled());
        require(report["firstHit"].toDouble()>0.5&&report["firstHit"].toDouble()<1.15);
        plot->onPick(0);require(selected==0);zoom->click();require(selected==hitRow);
        zoom->click();isolate->click();require(isolate->isChecked());isolate->click();
        plot->onPick(0);first->click();require(selected==hitRow);
        QTemporaryDir tmp;require(tmp.isValid());
        auto name=tmp.filePath("report.json");write(name);
        QFile file(name);require(file.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(file.readAll()).object()==report);
        qApp->processEvents();
        require(picture.isEmpty()||grab().save(picture),"Cannot save clearance guard preview.");
        const double hit=probes.at(hitRow).time;
        limit->setValue(1);require(!jump->isEnabled()&&!save->isEnabled()&&table->rowCount()==0);
        limit->setValue(0);search();
        jump->click();require(std::abs(selectedTime()-hit)<1.e-9);
    }
};
}

double guardDialog(QWidget* parent,const Assembly& a,const Sequence& seq,int first,int second,double clearance,
                   double toleranceMs,int pairBudget){
    Guard d(parent,a,seq,first,second,clearance,toleranceMs,pairBudget);d.exec();return d.selectedTime();
}
void testGuardDialog(const QString& picture){
    const auto a=fixtureDemo();
    const auto clip=defaultSequence(a);
    Guard(nullptr,a,clip,-1,-1).check(picture);
}
}
