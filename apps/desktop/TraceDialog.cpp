#include "TraceDialog.h"
#include "branding.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace zx {
namespace {
QString number(double v,int places=3){return QString::number(std::abs(v)<1.e-10?0:v,'f',places);}
QLabel* label(const QString& value,const char* role){
    auto l=new QLabel(value);l->setObjectName(role);l->setTextFormat(Qt::PlainText);return l;
}
void require(bool ok,const QString& message="Motion trace test failed."){
    if(!ok)throw std::runtime_error(message.toStdString());
}

// Both plots use the same evenly spaced samples. Lines between markers are
// visual guides only. The cursor always selects a measured pose.
class TracePlot final : public QWidget {
    QJsonArray rows;
    int selected=0;
    bool pair=false;
    static constexpr int left=64,right=24;
    int split()const{return pair?width()*3/5:width();}
    void pick(double px){
        if(rows.isEmpty())return;
        int offset=px<split()?0:split();
        double w=(offset?width()-split():split())-left-right;
        onPick(qRound(std::clamp((px-offset-left)/w,0.,1.)*(rows.size()-1)));
    }
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)pick(e->position().x());}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)pick(e->position().x());}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),Qt::white);
        if(rows.isEmpty()){
            p.setPen(QColor("#5a7487"));
            p.drawText(rect(),Qt::AlignCenter,"Run the trace to plot the component origin in world coordinates.");
            return;
        }
        const int n=int(rows.size());
        const QColor ink("#234760"),muted("#517087"),grid("#dce7ef"),cursor("#cf5518");
        auto font=[&](int size,bool bold=false){
            auto f=this->font();f.setPixelSize(size);f.setWeight(bold?QFont::DemiBold:QFont::Normal);p.setFont(f);
        };
        auto draw=[&](int x0,int x1,bool clearance){
            auto val=[&](int i,int axis){
                const auto row=rows[i].toObject();
                return clearance?row["gapMm"].toDouble():row["originMm"].toArray()[axis].toDouble();
            };
            const QColor series[]{clearance?QColor("#107d86"):QColor("#345abd"),QColor("#007e6e"),QColor("#9151a3")};
            const int count=clearance?1:3;
            double lo=val(0,0),hi=lo;
            for(int i=0;i<n;++i)for(int j=0;j<count;++j){
                lo=std::min(lo,val(i,j));hi=std::max(hi,val(i,j));
            }
            if(hi-lo<1.e-8){lo-=1;hi+=1;}
            const int a=x0+left,b=x1-right,top=39,bottom=height()-29;
            auto x=[&](int i){return a+double(i)*(b-a)/(n-1);};
            auto y=[&](double v){return bottom-(v-lo)/(hi-lo)*(bottom-top);};
            font(12,true);p.setPen(ink);
            p.drawText(x0+14,21,clearance?"Solid gap  /  mm":"World origin  /  mm");
            int end=b;
            for(int j=count-1;j>=0;--j){
                const auto txt=(clearance?QString():QString("XYZ").mid(j,1)+"  ")+number(val(selected,j),2);
                end-=p.fontMetrics().horizontalAdvance(txt);
                if(end<x0+(clearance?128:153))break;
                p.setPen(series[j]);p.drawText(end,21,txt);end-=18;
            }
            font(11);
            for(int i=0;i<=4;++i){
                const auto v=lo+(hi-lo)*i/4.;
                p.setPen(grid);p.drawLine(QPointF(a,y(v)),QPointF(b,y(v)));
                p.setPen(muted);p.drawText(QRectF(x0,y(v)-9,left-9,18),Qt::AlignRight|Qt::AlignVCenter,
                                           QString::number(v,'g',4));
            }
            for(int i=0;i<=4;++i){
                double px=a+(b-a)*i/4.;
                p.setPen(QPen(grid,1,Qt::DashLine));p.drawLine(QPointF(px,top),QPointF(px,bottom));
                p.setPen(muted);p.drawText(QRectF(px-27,bottom+4,54,21),Qt::AlignCenter,
                    QString::number(rows.last().toObject()["time"].toDouble()*i/4,'g',4)+" s");
            }
            p.setPen(QPen(cursor,1.5,Qt::DashLine));p.drawLine(QPointF(x(selected),top-6),QPointF(x(selected),bottom+5));
            for(int j=0;j<count;++j){
                QPolygonF path;
                for(int i=0;i<n;++i)path<<QPointF(x(i),y(val(i,j)));
                if(clearance){
                    auto area=path;area<<QPointF(b,bottom)<<QPointF(a,bottom);
                    p.setPen(Qt::NoPen);p.setBrush(QColor(13,134,137,24));p.drawPolygon(area);
                }
                p.setPen(QPen(series[j],1.7));p.drawPolyline(path);
                p.setBrush(series[j]);p.setPen(Qt::NoPen);
                for(const auto pt:path)p.drawEllipse(pt,1.7,1.7);
                p.setBrush(Qt::white);p.setPen(QPen(series[j],2.3));p.drawEllipse(path[selected],4.,4.);
            }
        };
        draw(0,split(),false);
        if(pair){
            p.setPen(grid);p.drawLine(split(),6,split(),height()-6);
            draw(split(),width(),true);
        }
    }
public:
    std::function<void(int)> onPick;
    TracePlot(){
        setMinimumSize(568,135);setMaximumHeight(275);setCursor(Qt::CrossCursor);
        setToolTip("Click or drag on a plot to select the nearest sample.");
    }
    void load(const QJsonArray& next,bool compare){rows=next;selected=0;pair=compare;update();}
    void select(int row){if(row>=0&&row<rows.size()){selected=row;update();}}
};

class Trace final : public QDialog {
    const Assembly& model;
    const Sequence& clip;
    QComboBox *component=new QComboBox,*reference=new QComboBox;
    QSpinBox* samples=new QSpinBox;
    QPushButton *run=new QPushButton("Run trace"),*save=new QPushButton(art::icon("save"),"Save CSV…"),
                *jump=new QPushButton("Go to sample");
    QLabel *status=label("","muted"),*position=label("","stat");
    QLabel* metrics[5]{};
    TracePlot* chart=new TracePlot;
    QTableWidget* table=new QTableWidget;
    QJsonObject report;
    std::unique_ptr<QTemporaryDir> snapshot;
    QProcess worker;
    bool cancelled=false,closing=false;
    double chosen=-1;

    void note(const QString& s,bool error=false){
        status->setText(s);status->setToolTip(s);status->setStyleSheet(error?"color:#a73512;":"color:#42627d;");
    }
    void clear(){
        report={};chosen=-1;
        save->setEnabled(false);jump->setEnabled(false);
        for(auto metric:metrics){metric->setText("—");metric->setStyleSheet({});}
        chart->load({},false);table->setRowCount(0);position->clear();
        note("Run a new trace for the current selection.");
    }
    void references(){
        const int old=reference->currentData().toInt();
        QSignalBlocker block(reference);reference->clear();reference->addItem("Path only",-1);
        for(int i=0;i<component->count();++i)if(i!=component->currentIndex())reference->addItem(component->itemText(i),i);
        reference->setCurrentIndex(std::max(0,reference->findData(old)));clear();
    }
    void showReport(const QJsonObject& data){
        const auto rows=data["rows"].toArray();
        const int n=samples->value();
        const int other=reference->currentData().toInt();
        const bool pair=other>=0;
        require(data["id"].toInt()==component->currentIndex()+1&&data["other"].toInt()==other+1&&
                data["samples"].toInt()==n&&rows.size()==n&&data["seconds"].toDouble()==clip.seconds&&
                data["sampledLengthMm"].isDouble(),"Unexpected trajectory report.");
        for(int i=0;i<n;++i){
            const auto row=rows[i].toObject();
            const auto p=row["originMm"].toArray();
            require(std::abs(row["time"].toDouble(-1)-clip.seconds*i/(n-1))<1.e-8&&p.size()==3&&
                    p[0].isDouble()&&p[1].isDouble()&&p[2].isDouble()&&row["pathMm"].isDouble()&&
                    (!pair||(row["gapMm"].isDouble()&&row["overlapMm3"].isDouble()&&row["state"].isString())),
                    "Incomplete trajectory sample.");
        }
        report=data;
        metrics[0]->setText(number(data["sampledLengthMm"].toDouble())+" mm");
        if(pair){
            metrics[1]->setText(number(data["minGapMm"].toDouble())+" mm");
            metrics[2]->setText(number(data["maxOverlapMm3"].toDouble())+" mm³");
            metrics[3]->setText(QString::number(data["contacts"].toInt()));
            metrics[4]->setText(QString::number(data["interferences"].toInt()));
            if(data["interferences"].toInt())metrics[4]->setStyleSheet("color:#b2411d;");
        }
        chart->load(rows,pair);
        for(int j=6;j<9;++j)table->setColumnHidden(j,!pair);
        table->setRowCount(n);
        int focus=0;
        for(int i=0;i<n;++i){
            const auto row=rows[i].toObject();
            const auto p=row["originMm"].toArray();
            auto add=[&](int j,QString text){
                auto item=new QTableWidgetItem(text);table->setItem(i,j,item);
                item->setTextAlignment(j==6?Qt::AlignCenter:Qt::AlignRight|Qt::AlignVCenter);
                return item;
            };
            auto scalar=[&](int j,double v){add(j,number(v))->setToolTip(QString::number(v,'g',15));};
            add(0,QString::number(i+1));scalar(1,row["time"].toDouble());
            for(int j=0;j<3;++j)scalar(2+j,p[j].toDouble());
            scalar(5,row["pathMm"].toDouble());
            if(pair){
                auto state=row["state"].toString();
                add(6,state)->setForeground(QColor(state=="Interference"?"#af431e":state=="Contact"?"#885b07":"#087468"));
                scalar(7,row["gapMm"].toDouble());scalar(8,row["overlapMm3"].toDouble());
                const auto best=rows[focus].toObject();
                if(row["overlapMm3"].toDouble()>best["overlapMm3"].toDouble()||
                   (row["overlapMm3"]==best["overlapMm3"]&&row["gapMm"].toDouble()<best["gapMm"].toDouble()))focus=i;
            }
        }
        save->setEnabled(true);table->setCurrentCell(focus,1);
        note(pair?"Select a sample to inspect its pose.":"Tracking the component origin only. Choose a reference for clearance.");
    }
    void busy(bool on){
        component->setEnabled(!on);reference->setEnabled(!on);samples->setEnabled(!on);
        run->setEnabled(true);run->setText(on?"Cancel":"Run trace");
    }
    void finished(bool failedStart=false){
        if(!snapshot)return;
        snapshot.reset();busy(false);
        if(closing){QDialog::reject();return;}
        if(cancelled){note("Trace cancelled.");return;}
        if(failedStart){note("Could not start zerix-cli. Keep it beside the editor.",true);return;}
        auto data=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
        if(worker.exitStatus()!=QProcess::NormalExit||worker.exitCode()!=0||!data["ok"].toBool()){
            note(data["error"].toString("Trace worker failed. No results were kept."),true);return;
        }
        try{showReport(data);}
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
            QStringList args{"assembly","sequence",a,s,"trace",QString::number(component->currentIndex()+1),
                             QString::number(samples->value())};
            const int other=reference->currentData().toInt();
            if(other>=0)args<<QString::number(other+1);
            busy(true);note(QString("Sampling %1 poses…").arg(samples->value()));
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
    void exportCsv(){
        QFileDialog dialog(this,"Save sampled trajectory","trajectory.csv","Comma-separated values (*.csv)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix("csv");
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        try{writeSequenceReport(report,path);note("Saved "+QFileInfo(path).fileName());}
        catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void setup(){
        auto root=new QVBoxLayout(this);root->setContentsMargins(15,12,15,12);root->setSpacing(9);
        auto title=new QHBoxLayout;root->addLayout(title);
        title->addWidget(label("Motion trace","heading"));title->addSpacing(10);
        auto caption=label(model.title+"     /     "+number(clip.seconds,2)+" s","muted");
        caption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        title->addWidget(caption,1);title->addWidget(save);
        auto bar=new QHBoxLayout;root->addLayout(bar);
        for(int i=0;i<int(model.parts.size());++i)
            component->addItem(QString("%1    %2").arg(i+1,2,10,QChar('0')).arg(model.parts[i].name),i);
        reference->addItem("Path only",-1);
        for(auto combo:{component,reference})combo->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        bar->addWidget(label("Component","muted"));bar->addWidget(component,1);bar->addSpacing(4);
        bar->addWidget(label("Reference","muted"));bar->addWidget(reference,1);bar->addSpacing(4);
        samples->setRange(2,121);samples->setValue(41);samples->setMinimumWidth(76);
        bar->addWidget(label("Samples","muted"));bar->addWidget(samples);bar->addSpacing(4);
        run->setObjectName("primary");run->setMinimumWidth(100);bar->addWidget(run);
        auto strip=new QHBoxLayout;root->addLayout(strip);
        const char* names[]{"PATH LENGTH","MINIMUM GAP","PEAK OVERLAP","CONTACTS","INTERFERENCES"};
        for(int j=0;j<5;++j){
            auto block=new QFrame;block->setStyleSheet("QFrame#card{background:#e5f1f6;border-radius:4px;}");
            block->setObjectName("card");auto box=new QVBoxLayout(block);box->setContentsMargins(11,0,9,7);box->setSpacing(0);
            box->addWidget(label(names[j],"section"));metrics[j]=label("—","stat");
            metrics[j]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            box->addWidget(metrics[j]);strip->addWidget(block,1);
        }
        root->addWidget(chart,4);root->addWidget(table,5);
        table->setColumnCount(9);
        table->setHorizontalHeaderLabels({"#","Time / s","X / mm","Y / mm","Z / mm","Path / mm","State","Gap / mm","Overlap / mm³"});
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(28);
        auto h=table->horizontalHeader();h->setSectionResizeMode(QHeaderView::Stretch);h->setMinimumSectionSize(78);
        h->setSectionResizeMode(0,QHeaderView::Fixed);h->resizeSection(0,78);
        for(int j:{6,8}){h->setSectionResizeMode(j,QHeaderView::Interactive);h->resizeSection(j,124);}
        table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px 9px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
        auto hint=label("Sampled poses only. Motion and collisions between samples can be missed.","muted");
        hint->setWordWrap(true);root->addWidget(hint);
        auto footer=new QHBoxLayout;root->addLayout(footer);
        auto close=new QPushButton("Close");status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(status,1);footer->addWidget(position);footer->addSpacing(10);
        footer->addWidget(close);jump->setObjectName("primary");footer->addWidget(jump);
        connect(close,&QPushButton::clicked,this,[this]{reject();});
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
    }
public:
    Trace(QWidget* parent,const Assembly& a,const Sequence& seq,int target):QDialog(parent),model(a),clip(seq){
        setWindowTitle("Motion trace   /   Zerix");
        resize(QSize(1150,700).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        setup();component->setCurrentIndex(std::clamp(target,0,component->count()-1));references();
        worker.setStandardInputFile(QProcess::nullDevice());
        connect(&worker,&QProcess::started,this,[this]{if(cancelled)worker.kill();});
        connect(&worker,&QProcess::finished,this,[this]{finished();});
        connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart)finished(true);
        });
        connect(component,&QComboBox::currentIndexChanged,this,[this]{references();});
        connect(reference,&QComboBox::currentIndexChanged,this,[this]{clear();});
        connect(samples,&QSpinBox::valueChanged,this,[this]{clear();});
        connect(run,&QPushButton::clicked,this,[this]{if(snapshot)cancel();else start();});
        connect(save,&QPushButton::clicked,this,[this]{exportCsv();});
        chart->onPick=[this](int i){table->setCurrentCell(i,1);};
        connect(table,&QTableWidget::currentCellChanged,this,[this](int i){
            const auto rows=report["rows"].toArray();
            if(i<0||i>=rows.size()){chosen=-1;jump->setEnabled(false);return;}
            chosen=rows[i].toObject()["time"].toDouble();
            position->setText(QString("Sample %1    /    %2 s").arg(i+1).arg(number(chosen)));
            chart->select(i);jump->setEnabled(true);
        });
        connect(jump,&QPushButton::clicked,this,[this]{if(!snapshot&&chosen>=0)accept();});
    }
    double selectedTime()const{return result()==QDialog::Accepted?chosen:-1;}
    void check(const QString& picture){
        if(!picture.isEmpty())resize(1150,700);
        show();qApp->processEvents();
        auto wait=[&]{
            QElapsedTimer clock;clock.start();
            while(snapshot&&clock.elapsed()<120000)QCoreApplication::processEvents(QEventLoop::AllEvents,50);
            require(!snapshot,"Motion trace worker timeout.");
        };
        require(component->currentIndex()==13&&samples->value()==41&&reference->findData(13)<0);
        run->click();require(!component->isEnabled());run->click();wait();
        require(!jump->isEnabled()&&report.isEmpty()&&samples->isEnabled());
        samples->setValue(3);run->click();wait();
        require(report["rows"].toArray().size()==3&&!report.contains("other"),status->text());
        reference->setCurrentIndex(reference->findData(0));samples->setValue(81);
        require(report.isEmpty()&&!save->isEnabled()&&!jump->isEnabled());
        run->click();wait();
        require(table->rowCount()==81&&report["other"].toInt()==1&&report["id"].toInt()==14,status->text());
        require(std::abs(report["sampledLengthMm"].toDouble()-385.045)<.01&&report["minGapMm"].toDouble()>90);
        QTemporaryDir tmp;require(tmp.isValid());
        const auto path=tmp.filePath("trace.csv");writeSequenceReport(report,path);
        QFile csv(path);require(csv.open(QIODevice::ReadOnly));
        const auto bytes=csv.readAll();require(bytes.count('\n')==82&&bytes.contains("Overlap mm3")&&bytes.contains("Clearance"));
        chart->onPick(23);table->scrollToItem(table->item(23,1),QAbstractItemView::PositionAtCenter);
        qApp->processEvents();require(std::abs(chosen-1.15)<1.e-9&&jump->isEnabled());
        require(picture.isEmpty()||grab().save(picture),"Cannot save motion trace preview.");
        jump->click();require(std::abs(selectedTime()-1.15)<1.e-9);
    }
};
}

double traceDialog(QWidget* parent,const Assembly& a,const Sequence& seq,int defaultJoint0){
    Trace d(parent,a,seq,defaultJoint0);d.exec();return d.selectedTime();
}
void testTraceDialog(const QString& picture){
    const auto a=robotDemo();
    const auto seq=defaultSequence(a);
    Trace(nullptr,a,seq,13).check(picture);
}
}
