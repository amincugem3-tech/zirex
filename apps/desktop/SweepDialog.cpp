#include "SweepDialog.h"
#include "GuardDialog.h"
#include "Viewport.h"
#include "branding.h"
#include "adapters/Sweep.h"

#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace zx {
namespace {
QString number(double v,int places=3){
    // Preserve sub-micron gaps and distinguish samples even on a 0.1 s clip.
    if(v!=0&&std::abs(v)<.1)return QString::number(v,'g',6);
    return QString::number(v,'f',places);
}
QLabel* label(const QString& value,const char* role){
    auto l=new QLabel(value);l->setObjectName(role);l->setTextFormat(Qt::PlainText);return l;
}
void require(bool ok,const QString& message="Motion sweep dialog test failed."){
    if(!ok)throw std::runtime_error(message.toStdString());
}

const QStringList states{"Interference","Error","Contact","Near"};
const QStringList counts{"interferences","errors","contacts","near"};
const QColor inks[]{"#bc4424","#793d92","#1b648c","#00786e"};
const QColor partA("#da6632"),partB("#118688");

// Paint a discrete column per measured instant. Each lane uses its own peak
// count so a single interference is visible next to many permanent contacts.
class SweepChart final:public QWidget{
    QJsonArray frames;
    int selected=0;
    static constexpr int left=139,right=19,top=31,bottom=28;
    double step()const{return double(width()-left-right)/std::max(1,int(frames.size()));}
    double x(int index)const{return left+step()*(index+.5);}
    double row()const{return (height()-top-bottom)/4.;}
    void pick(QPointF p){
        if(frames.isEmpty()||!onPick)return;
        const int i=std::clamp(int((p.x()-left)/step()),0,int(frames.size())-1);
        onPick(i,std::clamp(int((p.y()-top)/row()),0,3));
    }
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)pick(e->position());}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)pick(e->position());}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),Qt::white);
        const QColor muted("#4a687e"),ink("#173b56");
        p.setPen(muted);
        if(frames.isEmpty()){
            p.drawText(rect(),Qt::AlignCenter,"Run sweep to see events across all pairs.");
            return;
        }
        auto f=font();f.setPixelSize(11);p.setFont(f);
        const int n=int(frames.size());
        const auto current=frames[selected].toObject();
        p.drawText(12,19,"PAIR COUNTS");
        p.drawText(left+3,19,"All pairs   /   independent scales");
        auto caption=QString("Sample %1 of %2      %3 s").arg(selected+1).arg(n).arg(number(current["time"].toDouble()));
        p.setPen(ink);f.setWeight(QFont::DemiBold);p.setFont(f);
        p.drawText(QRect(0,0,width()-right,top),Qt::AlignRight|Qt::AlignVCenter,caption);
        for(int j=0;j<4;++j){
            int peak=1;
            for(const auto& frame:frames)peak=std::max(peak,frame.toObject()[counts[j]].toInt());
            double y=top+j*row(),h=row()-3;
            p.setPen(inks[j]);
            p.drawText(QRectF(12,y,92,h),Qt::AlignLeft|Qt::AlignVCenter,states[j]);
            p.drawText(QRectF(95,y,34,h),Qt::AlignRight|Qt::AlignVCenter,QString::number(current[counts[j]].toInt()));
            const double gap=step()>=5?2:step()*.15;
            for(int i=0;i<n;++i){
                const int value=frames[i].toObject()[counts[j]].toInt();
                const double a=x(i)-step()*.5+gap*.5,w=step()-gap;
                p.fillRect(QRectF(a,y,w,h),QColor("#eef3f7"));
                if(value>0){
                    const double len=std::max(3.,(h-1)*value/peak);
                    p.fillRect(QRectF(a,y+h-len,w,len),inks[j]);
                }
            }
        }
        p.setPen(QPen(ink,1.5));
        p.drawRect(QRectF(x(selected)-step()*.5,top-2,step(),height()-top-bottom+1));
        f.setWeight(QFont::Normal);p.setFont(f);
        const int ticks=std::min(n-1,width()<560?3:5);
        for(int j=0;j<=ticks;++j){
            int index=qRound(double(n-1)*j/ticks);
            p.setPen(muted);
            p.drawText(QRectF(std::min(x(index),width()-31.)-31,height()-bottom+2,62,20),Qt::AlignCenter,
                QString::number(frames[index].toObject()["time"].toDouble(),'g',4)+" s");
        }
    }
public:
    std::function<void(int,int)> onPick;
    SweepChart(){
        setMinimumSize(456,156);setCursor(Qt::CrossCursor);
        setToolTip("Click a lane to inspect a measured instant. Counts include all pairs. Each lane scales independently.");
    }
    void load(QJsonArray data){frames=std::move(data);selected=0;update();}
    void select(int i){selected=i;update();}
};

class Cell final:public QTableWidgetItem{
public:
    Cell(const QString& name,double order):QTableWidgetItem(name){setData(Qt::UserRole,order);}
    bool operator<(const QTableWidgetItem& b)const override{
        return data(Qt::UserRole).toDouble()<b.data(Qt::UserRole).toDouble();
    }
};

class Sweep final:public QDialog{
    const Assembly& model;
    const Sequence& clip;
    const Build initial;
    QSpinBox* samples=new QSpinBox;
    QDoubleSpinBox* clearance=new QDoubleSpinBox;
    QPushButton *run=new QPushButton("Run sweep"),*jump=new QPushButton("Go to sample"),
                *csv=new QPushButton("Save CSV…"),*json=new QPushButton("Save JSON…");
    QComboBox *stateFilter=new QComboBox,*componentFilter=new QComboBox;
    QCheckBox* isolate=new QCheckBox("Pair only");
    QLabel *status=label("","muted"),*stats=label("","muted"),*eventsLabel=label("","stat"),
           *warning=label("","muted"),*aName=label("","stat"),*bName=label("","stat");
    QProgressBar* progress=new QProgressBar;
    SweepChart* chart=new SweepChart;
    QTableWidget* table=new QTableWidget;
    Viewport* preview=new Viewport;
    QJsonObject report;
    QJsonArray events,frames;
    int chosen=-1,active=-1;
    QPushButton* guard=new QPushButton("Check pair…");
    double guardTime=-1;
    QProcess worker;
    std::unique_ptr<QTemporaryDir> snapshot;
    bool cancelled=false,closing=false;

    QString name(int id)const{
        return QString("%1  %2").arg(id,2,10,QChar('0')).arg(model.parts.at(id-1).name);
    }
    void note(const QString& msg,bool error=false){
        status->setText(msg);status->setToolTip(msg);status->setStyleSheet(error?"color:#a73512;":"color:#42627d;");
    }
    double at(int i)const{return frames[i].toObject()["time"].toDouble();}
    int indexFor(double t)const{
        return std::clamp(qRound(t*(samples->value()-1)/clip.seconds),0,samples->value()-1);
    }
    void showPose(bool fit){
        try{
            const auto pose=sequencePose(model,clip,chosen<0?0:at(chosen));
            const auto state=rebuild(pose,&initial);
            const auto event=active<0?QJsonObject():events[active].toObject();
            const auto a=event["a"].toInt(),b=event["b"].toInt();
            isolate->setEnabled(active>=0);guard->setEnabled(active>=0);
            auto caption=[](QLabel* text,const QString& value){text->setToolTip(value);text->setText(value);};
            caption(aName,a?name(a):"Full assembly");
            caption(bName,b?name(b):"");
            Build visible;
            std::vector<QColor> colors;
            for(int i=0;i<int(state.world.size());++i){
                if(active>=0&&isolate->isChecked()&&i+1!=a&&i+1!=b)continue;
                auto color=active<0?QColor::fromRgb(model.parts[i].rgb):
                    i+1==a?partA:i+1==b?partB:QColor("#beccd7");
                visible.world.push_back(state.world[i]);
                colors.insert(colors.end(),state.world[i]->faces,color);
            }
            preview->setGeometryData(std::make_shared<Geometry>(merged(visible)),fit);
            preview->setFaceColors(colors);
        }catch(const std::exception& e){preview->setGeometryData({});note(QString::fromUtf8(e.what()),true);}
    }
    void inspect(int row,int sample=-1){
        const auto next=row<0?-1:table->item(row,0)->data(Qt::UserRole+1).toInt();
        const bool fit=next!=active&&isolate->isChecked();
        active=next;
        const auto event=active<0?QJsonObject():events[active].toObject();
        chosen=sample<0?indexFor(event["time"].toDouble()):sample;
        chart->select(chosen);jump->setEnabled(true);
        jump->setText("Go to "+number(at(chosen))+" s");
        if(event["state"]=="Error")note(event["error"].toString("This pair could not be measured."),true);
        else if(active<0)note("No listed pair matches this instant and the current filters.");
        else note("Selected event    /    "+event["state"].toString()+"    /    "+
                  QString::number(event["hits"].toInt())+" sampled positions");
        showPose(fit);
    }
    int eventAt(int row)const{return table->item(row,0)->data(Qt::UserRole+1).toInt();}
    void pick(int sample,int lane){
        if(frames.isEmpty())return;
        int target=-1,best=99;
        for(int r=0;r<table->rowCount();++r){
            auto e=events[eventAt(r)].toObject();
            if(at(sample)<e["first"].toDouble()-1.e-9||at(sample)>e["last"].toDouble()+1.e-9)continue;
            int rank=int(states.indexOf(e["state"].toString()));
            if(rank==lane)rank=-1;
            if(rank<best){best=rank;target=r;}
        }
        QSignalBlocker block(table);
        table->setCurrentCell(target,0);
        if(target>=0)table->scrollToItem(table->item(target,0));
        inspect(target,sample);
    }
    void filter(){
        QSignalBlocker block(table);
        const int old=active;
        table->setSortingEnabled(false);table->setRowCount(0);
        const int part=componentFilter->currentIndex();
        for(int i=0;i<events.size();++i){
            const auto e=events[i].toObject();
            int a=e["a"].toInt(),b=e["b"].toInt();
            const auto state=e["state"].toString();
            if((part&&part!=a&&part!=b)||(stateFilter->currentIndex()&&state!=stateFilter->currentText()))continue;
            const int row=table->rowCount();table->insertRow(row);
            auto cell=[&](int column,QString text,double order){
                auto item=new Cell(text,order);
                item->setData(Qt::UserRole+1,i);
                item->setToolTip(text);
                item->setTextAlignment((column<3?Qt::AlignLeft:Qt::AlignRight)|Qt::AlignVCenter);
                table->setItem(row,column,item);
                return item;
            };
            const int rank=int(states.indexOf(state));
            cell(0,state,rank)->setForeground(inks[rank]);
            cell(1,name(a),a);cell(2,name(b),b);
            auto scalar=[&](int j,QString key){
                const auto v=e[key];
                auto item=cell(j,v.isDouble()?number(v.toDouble()):QString("—"),v.toDouble(-1));
                item->setToolTip(v.isDouble()?QString::number(v.toDouble(),'g',16):e["error"].toString());
            };
            scalar(3,"first");scalar(4,"last");scalar(5,"time");
            cell(6,QString::number(e["hits"].toInt()),e["hits"].toInt());
            scalar(7,"gapMm");scalar(8,"overlapMm3");
        }
        table->setSortingEnabled(true);
        int target=-1;
        if(table->rowCount()){
            target=0;
            for(int r=0;r<table->rowCount();++r)if(eventAt(r)==old){target=r;break;}
            table->setCurrentCell(target,0);
        }
        eventsLabel->setText(QString("Events    %1 / %2").arg(table->rowCount()).arg(events.size()));
        if(frames.isEmpty())return;
        inspect(target,target<0?std::max(0,chosen):-1);
        if(events.isEmpty()&&report["complete"].toBool())note("No findings within this clearance at the sampled times.");
    }
    void clear(){
        report={};events={};frames={};active=-1;chosen=-1;
        table->setRowCount(0);chart->load({});
        jump->setEnabled(false);jump->setText("Go to sample");
        for(auto b:{csv,json})b->setEnabled(false);
        for(auto combo:{componentFilter,stateFilter})combo->setEnabled(false);
        eventsLabel->setText("Events");stats->clear();
        warning->setText("Only sampled positions are checked. Collisions between samples can be missed.");
        warning->setStyleSheet("");
        note("Run a sweep to check every pair at the selected sample times.");
        showPose(true);
    }
    void load(const QJsonObject& data){
        const int n=samples->value(),m=int(model.parts.size());
        const auto times=data["frames"].toArray(),rows=data["events"].toArray();
        auto check=[](bool pass){require(pass,"The worker returned an invalid motion sweep.");};
        check(data["complete"].isBool()&&data["truncated"].isBool()&&data["seconds"].toDouble()==clip.seconds&&
              data["clearanceMm"].toDouble(-1)==clearance->value()&&data["pairs"].toInt(-1)==m*(m-1)/2&&
              data["samples"].toInt()==n&&times.size()==n&&data["events"].isArray());
        for(int i=0;i<n;++i){
            auto frame=times[i].toObject();
            check(std::abs(frame["time"].toDouble(-1)-i*clip.seconds/(n-1))<1.e-8);
            for(const auto& key:counts)check(frame[key].toInt(-1)>=0);
        }
        for(const auto& row:rows){
            const auto e=row.toObject();
            const auto first=e["first"].toDouble(-1),last=e["last"].toDouble(-1),t=e["time"].toDouble(-1);
            const auto a=e["a"].toInt(),b=e["b"].toInt();
            check(a>0&&a<b&&b<=m&&states.contains(e["state"].toString())&&first>=0&&first<=t&&t<=last&&
                  last<=clip.seconds+1.e-9&&e["hits"].toInt()>0);
            check(e["state"]=="Error"||(e["gapMm"].isDouble()&&e["overlapMm3"].isDouble()));
        }
        report=data;frames=times;events=rows;
        chart->load(frames);
        stats->setText(QString("%1 pairs    ·    %2 solid checks    ·    %3 reused    ·    %4 skipped")
            .arg(data["pairs"].toInt()).arg(data["checked"].toInt()).arg(data["reused"].toInt()).arg(data["skipped"].toInt()));
        stats->setToolTip(stats->text());
        const bool incomplete=!data["complete"].toBool()||data["errors"].toInt()>0;
        const bool truncated=data["truncated"].toBool();
        if(incomplete||truncated){
            auto warningText=QString(incomplete?"Incomplete measurements.  ":"")+
                (truncated?"Event list truncated.  ":"")+"Collisions between samples can be missed.";
            warning->setText(warningText);
            warning->setStyleSheet("color:#a73512;font-weight:bold;");
        }
        for(auto b:{csv,json})b->setEnabled(true);
        for(auto combo:{componentFilter,stateFilter}){
            QSignalBlocker block(combo);combo->setCurrentIndex(0);combo->setEnabled(true);
        }
        table->horizontalHeader()->setSortIndicator(0,Qt::AscendingOrder);
        filter();
    }
    void busy(bool on){
        samples->setEnabled(!on);clearance->setEnabled(!on);
        run->setEnabled(true);run->setText(on?"Cancel":"Run sweep");
        progress->setVisible(on);
    }
    void finish(bool failedStart=false){
        if(!snapshot)return;
        snapshot.reset();busy(false);
        if(closing){QDialog::reject();return;}
        if(cancelled){note("Sweep cancelled.");return;}
        if(failedStart){note("Could not start zerix-cli. Keep it beside the editor.",true);return;}
        auto data=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
        if(worker.exitStatus()!=QProcess::NormalExit||worker.exitCode()!=0||!data["ok"].toBool()){
            note(data["error"].toString("Sweep worker failed. No results were kept."),true);return;
        }
        try{load(data);}
        catch(const std::exception& e){clear();note(QString::fromUtf8(e.what()),true);}
    }
    void start(){
        clear();cancelled=false;
        try{
            snapshot=std::make_unique<QTemporaryDir>();
            require(snapshot->isValid(),"Temporary folder unavailable.");
            auto a=snapshot->filePath("assembly.zasm"),s=snapshot->filePath("clip.zmotion");
            saveAssembly(model,a);saveSequence(model,clip,s);
            auto exe=QCoreApplication::applicationDirPath()+"/zerix-cli";
#ifdef _WIN32
            exe+=".exe";
#endif
            const QStringList args{"assembly","sweep",a,s,QString::number(samples->value()),
                                   QString::number(clearance->value(),'g',16)};
            busy(true);note(QString("Checking all pairs across %1 poses…").arg(samples->value()));
            worker.start(exe,args);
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
    void save(const QString& ext){
        QFileDialog dialog(this,"Save sweep report","sweep."+ext,ext.toUpper()+" (*."+ext+")");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix(ext);
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        if(QFileInfo(path).suffix().toLower()!=ext){note("Use the selected file extension.",true);return;}
        try{writeSweepReport(report,path);note("Saved "+QFileInfo(path).fileName());}
        catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void layoutControls(){
        auto root=new QVBoxLayout(this);root->setContentsMargins(15,12,15,12);root->setSpacing(9);
        auto top=new QHBoxLayout;root->addLayout(top);
        top->addWidget(label("Motion sweep","heading"));
        auto title=label(model.title+"     /     "+number(clip.seconds,2)+" s","muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);top->addSpacing(10);top->addWidget(title,1);
        samples->setRange(2,121);samples->setValue(17);samples->setMinimumWidth(75);
        clearance->setRange(0,1000);clearance->setDecimals(4);clearance->setValue(.2);
        clearance->setSingleStep(.1);clearance->setSuffix(" mm");clearance->setMinimumWidth(134);
        samples->setKeyboardTracking(false);clearance->setKeyboardTracking(false);
        top->addWidget(label("Samples","muted"));top->addWidget(samples);top->addSpacing(6);
        top->addWidget(label("Clearance","muted"));top->addWidget(clearance);
        run->setMinimumWidth(106);run->setObjectName("primary");top->addWidget(run);
        top->addSpacing(7);top->addWidget(csv);top->addWidget(json);
        csv->setToolTip("Save the reported events, independent of filters.");
        json->setToolTip("Save all reported samples and events, independent of filters.");

        auto upper=new QHBoxLayout;upper->setSpacing(12);root->addLayout(upper,7);
        auto scene=new QVBoxLayout;scene->setSpacing(5);upper->addLayout(scene,5);
        preview->setGrid(false);preview->setDimensions(false);scene->addWidget(preview,1);
        auto names=new QHBoxLayout;scene->addLayout(names);
        auto marker=[&](QLabel* part,QColor color){
            part->setStyleSheet(QString("border-left:4px solid %1; padding-left:6px; font-size:12px;").arg(color.name()));
            part->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            names->addWidget(part,1);
        };
        marker(aName,partA);marker(bName,partB);
        names->addWidget(isolate);
        auto fit=new QPushButton(art::icon("fit"),"Fit");names->addWidget(fit);
        connect(fit,&QPushButton::clicked,preview,&Viewport::fitAll);
        auto overview=new QVBoxLayout;overview->setSpacing(5);upper->addLayout(overview,6);
        overview->addWidget(chart,1);
        stats->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        overview->addWidget(stats);stats->setFixedHeight(31);

        auto options=new QHBoxLayout;root->addLayout(options);options->addWidget(eventsLabel);
        options->addSpacing(12);stateFilter->addItem("All states");stateFilter->addItems(states);
        stateFilter->setMinimumWidth(138);options->addWidget(stateFilter);
        componentFilter->addItem("All components");
        for(int i=1;i<=int(model.parts.size());++i)componentFilter->addItem(name(i));
        componentFilter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        componentFilter->setMaximumWidth(260);options->addWidget(componentFilter,1);
        options->addStretch(1);
        auto help=label("Select an event to inspect its worst sample.","muted");
        help->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);options->addWidget(help);
        root->addWidget(table,4);
        table->setColumnCount(9);
        table->setHorizontalHeaderLabels({"State","Component A","Component B","First / s","Last / s","Worst / s","Hits","Gap / mm","Overlap / mm³"});
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(28);
        auto header=table->horizontalHeader();header->setMinimumSectionSize(63);
        header->setSectionResizeMode(QHeaderView::Interactive);
        for(int col:{1,2})header->setSectionResizeMode(col,QHeaderView::Stretch);
        for(int col:{3,4,5})header->resizeSection(col,92);
        header->resizeSection(0,126);header->resizeSection(6,63);
        header->resizeSection(7,102);header->resizeSection(8,137);
        header->setSortIndicator(0,Qt::AscendingOrder);
        table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px 8px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
        warning->setWordWrap(true);root->addWidget(warning);
        auto footer=new QHBoxLayout;root->addLayout(footer);
        auto close=new QPushButton("Close");status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        progress->setRange(0,0);progress->setTextVisible(false);progress->setFixedSize(116,10);progress->hide();
        footer->addWidget(status,1);footer->addWidget(progress);footer->addWidget(close);
        footer->addWidget(guard);
        guard->setToolTip("Search for the first breach on this pair across the entire clip");
        connect(guard,&QPushButton::clicked,this,[this]{
            if(snapshot||active<0)return;
            const auto row=events[active].toObject();
            try{
                guardTime=guardDialog(this,model,clip,row["a"].toInt()-1,row["b"].toInt()-1,clearance->value());
                if(guardTime>=0)accept();
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        jump->setObjectName("primary");jump->setMinimumWidth(134);footer->addWidget(jump);
        connect(close,&QPushButton::clicked,this,[this]{reject();});
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
    }
public:
    Sweep(QWidget* parent,const Assembly& a,const Sequence& seq)
        :QDialog(parent),model(a),clip(seq),initial(rebuild(a)){
        setWindowTitle("Motion sweep   /   Zerix");
        resize(QSize(1150,700).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        layoutControls();clear();
        worker.setStandardInputFile(QProcess::nullDevice());
        connect(&worker,&QProcess::started,this,[this]{if(cancelled)worker.kill();});
        connect(&worker,&QProcess::finished,this,[this]{finish();});
        connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart)finish(true);
        });
        connect(samples,&QSpinBox::valueChanged,this,[this]{clear();});
        connect(clearance,&QDoubleSpinBox::valueChanged,this,[this]{clear();});
        connect(run,&QPushButton::clicked,this,[this]{if(snapshot)cancel();else start();});
        connect(csv,&QPushButton::clicked,this,[this]{save("csv");});
        connect(json,&QPushButton::clicked,this,[this]{save("json");});
        chart->onPick=[this](int i,int j){pick(i,j);};
        connect(isolate,&QCheckBox::toggled,this,[this]{showPose(true);});
        for(auto combo:{stateFilter,componentFilter})
            connect(combo,&QComboBox::currentIndexChanged,this,[this]{filter();});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int i){
            if(i>=0&&i<table->rowCount()&&!frames.isEmpty())inspect(i);
        });
        connect(jump,&QPushButton::clicked,this,[this]{if(!snapshot&&chosen>=0)accept();});
    }
    double selectedTime()const{return result()==QDialog::Accepted&&chosen>=0?(guardTime>=0?guardTime:at(chosen)):-1;}
    void check(const QString& picture, bool fixture){
        if(!picture.isEmpty())resize(1150,700);
        show();qApp->processEvents();
        auto wait=[&]{
            QElapsedTimer clock;clock.start();
            while(snapshot&&clock.elapsed()<120000)QCoreApplication::processEvents(QEventLoop::AllEvents,50);
            require(!snapshot,"Motion sweep worker timeout.");
        };
        if(fixture){
            samples->setValue(41);clearance->setValue(4);
            run->click();wait();require(!report.isEmpty(),status->text());
            require(report["interferences"].toInt()==16&&report["errors"].toInt()==0);
            componentFilter->setCurrentIndex(20);
            stateFilter->setCurrentText("Interference");
            require(table->rowCount()==4);
            chart->onPick(11,0);
            require(active>=0&&events[active].toObject()["b"].toInt()==20);
            qApp->processEvents();
            require(picture.isEmpty()||grab().save(picture),"Cannot save motion sweep preview.");
            samples->setValue(81);
            require(!jump->isEnabled()&&!csv->isEnabled()&&!json->isEnabled()&&table->rowCount()==0);
            run->click();wait();require(!report.isEmpty(),status->text());
            require(table->rowCount()==report["eventCount"].toInt()&&report["interferences"].toInt()==28,
                    "Expected the full event list after resampling.");
            require(componentFilter->currentIndex()==0&&stateFilter->currentIndex()==0);
            stateFilter->setCurrentText("Interference");
            require(table->rowCount()==4);
            chart->onPick(23,0);
            require(active>=0&&std::abs(events[active].toObject()["overlapMm3"].toDouble()-504)<1.e-5);
            jump->click();require(std::abs(selectedTime()-1.15)<1.e-9);
            return;
        }
        run->click();require(!samples->isEnabled());run->click();wait();
        require(!jump->isEnabled()&&report.isEmpty()&&samples->isEnabled());
        samples->setValue(21);clearance->setValue(12);
        run->click();wait();require(!report.isEmpty(),status->text());
        require(table->rowCount()>0&&json->isEnabled()&&csv->isEnabled());
        stateFilter->setCurrentText("Interference");componentFilter->setCurrentIndex(5);
        require(table->rowCount()>=1&&chosen==10&&jump->isEnabled());
        isolate->click();require(isolate->isChecked());isolate->click();
        componentFilter->setCurrentIndex(0);stateFilter->setCurrentIndex(0);
        table->sortItems(8,Qt::DescendingOrder);
        chart->onPick(10,0);
        const auto selected=events[active].toObject();
        require(selected["a"].toInt()==5&&selected["b"].toInt()==6&&selected["state"]=="Interference");
        QTemporaryDir tmp;require(tmp.isValid());
        for(auto ext:{"csv","json"}){
            auto path=tmp.filePath(QString("sweep.")+ext);writeSweepReport(report,path);
            require(QFileInfo(path).size()>50);
        }
        jump->click();require(std::abs(selectedTime()-2)<1.e-9);
    }
};
}

double sweepDialog(QWidget* parent,const Assembly& a,const Sequence& seq){
    Sweep d(parent,a,seq);d.exec();return d.selectedTime();
}
void testSweepDialog(const QString& picture){
    const auto a=stageDemo();
    auto seq=defaultSequence(a);
    for(auto& t:seq.tracks)if(t.joint==5)t.keys={{0,10},{2,110},{4,10}};
    Sweep(nullptr,a,seq).check({},false);
    const auto fixture=fixtureDemo();
    Sweep(nullptr,fixture,defaultSequence(fixture)).check(picture,true);
}
}
