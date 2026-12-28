#include "AuditDialog.h"
#include "GuardDialog.h"
#include "Viewport.h"
#include "branding.h"
#include "adapters/Audit.h"

#include <QtWidgets>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace zx {
namespace {
const QColor orange("#d35828"),teal("#0d8380"),navy("#18384f"),muted("#526f82");

void require(bool ok,const QString& message="Motion audit dialog check failed."){
    if(!ok)throw std::runtime_error(message.toStdString());
}
QString scalar(double v){return QString::number(v,'g',7);}
QString seconds(double t){return QString::number(t,'f',7)+" s";}
QString ms(double t){return QString::number(t*1000,'f',4);}
QLabel* label(const QString& text,const char* role="muted"){
    auto l=new QLabel(text);l->setObjectName(role);l->setTextFormat(Qt::PlainText);return l;
}
QString component(const Assembly& model,int id){
    return QString("%1  %2").arg(id,2,10,QChar('0')).arg(model.parts.at(id-1).name);
}

// The GUI polls two counters, so thousands of updates do not queue thousands
// of paint events. The output is read only after the worker has joined.
class Worker final:public QThread{
    const Assembly& model;
    const Sequence& clip;
    void run()override{
        try{
            result=motionAudit(model,clip,options,[this](int done,int total){
                count.store(total);processed.store(done);return !cancelled.load();
            });
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="The modeling kernel could not complete the motion audit.";}
    }
public:
    Worker(const Assembly& a,const Sequence& seq):model(a),clip(seq){}
    std::atomic_int processed{0},count{0};
    std::atomic_bool cancelled{false};
    AuditOptions options;
    QJsonObject result;
    QString error;
};

struct Row{
    QJsonObject data;
    int a,b;
    double hit;
    QString outcome;
    explicit Row(const QJsonObject& o):data(o),a(o["a"].toInt()),b(o["b"].toInt()),
        hit(o["firstHit"].toDouble(-1)),outcome(o["status"].toString()){}
    double previewTime()const{return hit>=0?hit:std::max(0.,data["possibleFrom"].toDouble());}
    bool review()const{return !data["resolved"].toBool();}
    int priority()const{return hit>=0?0:review()?1:2;}
};

class Results final:public QAbstractTableModel{
    const Assembly& model;
    std::vector<Row> records;
    std::vector<int> visible;
public:
    explicit Results(const Assembly& a):model(a){}
    int rowCount(const QModelIndex& parent={})const override{return parent.isValid()?0:int(visible.size());}
    int columnCount(const QModelIndex& parent={})const override{return parent.isValid()?0:6;}
    QVariant headerData(int section,Qt::Orientation orientation,int role)const override{
        if(role!=Qt::DisplayRole||orientation!=Qt::Horizontal)return {};
        static const QStringList labels{"Part A","Part B","Result","Hit / ms","Width / ms","Probes"};
        return labels.value(section);
    }
    const Row& at(int index)const{return records.at(visible.at(index));}
    QVariant data(const QModelIndex& index,int role)const override{
        if(!index.isValid())return {};
        const auto& row=at(index.row());
        const int col=index.column();
        if(role==Qt::TextAlignmentRole)return int(Qt::AlignVCenter|(col<3?Qt::AlignLeft:Qt::AlignRight));
        if(role==Qt::ForegroundRole&&col==2)
            return QBrush(row.hit>=0?QColor("#ad381e"):row.review()?QColor("#90500c"):teal);
        if(role==Qt::ToolTipRole){
            if(col==2)return row.data["error"].toString(row.outcome+"   /   "+row.data["method"].toString());
            if(col==3&&row.hit>=0)return seconds(row.hit);
            if(col==4&&row.hit>=0)return QString::number(row.data["bracketMs"].toDouble(),'g',12)+" ms";
        }
        if(role!=Qt::DisplayRole&&role!=Qt::ToolTipRole)return {};
        switch(col){
        case 0:return component(model,row.a);
        case 1:return component(model,row.b);
        case 2:return row.hit>=0?row.data["state"].toString()+(row.review()?" *":""):row.outcome;
        case 3:return row.hit>=0?ms(row.hit):QString("—");
        case 4:return row.hit>=0?scalar(row.data["bracketMs"].toDouble()):QString("—");
        case 5:return row.data["checks"].toInt();
        }
        return {};
    }
    void reset(const QJsonArray& rows){
        beginResetModel();visible.clear();records.clear();
        for(const auto& item:rows)records.emplace_back(item.toObject());
        std::stable_sort(records.begin(),records.end(),[](const Row& x,const Row& y){
            if(x.priority()!=y.priority())return x.priority()<y.priority();
            return x.previewTime()<y.previewTime();
        });
        endResetModel();filter(0);
    }
    void filter(int index){
        beginResetModel();visible.clear();
        for(int i=0;i<int(records.size());++i){
            const auto& r=records[i];
            if(index==0||(index==1&&r.hit>=0)||(index==2&&r.review())||
               (index==3&&r.outcome=="Clear"))visible.push_back(i);
        }
        endResetModel();
    }
};

// The chart always shows all measured hits, even if the table is filtered.
// It displays just the first witness for each pair, never a contact duration.
class HitStrip final:public QWidget{
    std::vector<double> hits;
    double duration=1;
    int active=-1;
    double x(double t)const{return 38.+t/duration*(width()-76.);}
    void mousePressEvent(QMouseEvent* event)override{
        if(event->button()!=Qt::LeftButton||hits.empty()||!pick)return;
        int target=0;
        for(int i=1;i<int(hits.size());++i)
            if(std::abs(x(hits[i])-event->position().x())<std::abs(x(hits[target])-event->position().x()))target=i;
        pick(target);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.fillRect(rect(),Qt::white);p.setPen(muted);
        QFont f=font();f.setPixelSize(11);p.setFont(f);
        p.drawText(13,20,"FIRST OBSERVATION PER PAIR    /    ms");
        if(active>=0){
            p.setPen(navy);f.setWeight(QFont::DemiBold);p.setFont(f);
            p.drawText(QRect(0,0,width()-15,30),Qt::AlignRight|Qt::AlignVCenter,ms(hits[active])+" ms");
            f.setWeight(QFont::Normal);p.setFont(f);
        }
        const int ticks=width()>=520?6:4,baseline=height()-29;
        for(int j=0;j<=ticks;++j){
            double t=duration*j/ticks;
            p.setPen(QColor("#deebf1"));p.drawLine(QPointF(x(t),32),QPointF(x(t),baseline));
            p.setPen(muted);p.drawText(QRectF(x(t)-38,baseline+4,76,19),Qt::AlignCenter,QString::number(t*1.e3,'g',6));
        }
        p.setPen(QColor("#acbfcc"));p.drawLine(QPointF(x(0),baseline),QPointF(x(duration),baseline));
        if(hits.empty()){
            p.setPen(muted);p.drawText(rect(),Qt::AlignCenter,"No measured breaches to display.");return;
        }
        p.setRenderHint(QPainter::Antialiasing);
        auto draw=[&](int i,bool selected){
            const double xx=x(hits[i]);
            p.setPen(QPen(selected?navy:orange,selected?2.:1.3));
            p.drawLine(QPointF(xx,40),QPointF(xx,baseline));
            p.setBrush(orange);p.setPen(Qt::white);p.drawEllipse(QPointF(xx,40),4.8,4.8);
            if(selected){p.setBrush(Qt::NoBrush);p.setPen(QPen(navy,1.3));p.drawEllipse(QPointF(xx,40),7.,7.);}
        };
        for(int i=0;i<int(hits.size());++i)draw(i,false);
        if(active>=0)draw(active,true);
    }
public:
    std::function<void(int)> pick;
    HitStrip(){
        setMinimumSize(360,100);setMaximumHeight(135);
        setToolTip("Click a marker to show the corresponding pair in All results. Overlapping markers may share a time.");
    }
    void load(const Results& rows,double seconds){
        hits.clear();active=-1;duration=seconds;
        for(int i=0;i<rows.rowCount()&&rows.at(i).hit>=0;++i)hits.push_back(rows.at(i).hit);
        setCursor(hits.empty()?Qt::ArrowCursor:Qt::PointingHandCursor);update();
    }
    void select(double t){
        active=-1;
        if(t>=0){
            auto pos=std::find(hits.begin(),hits.end(),t);
            if(pos!=hits.end())active=int(pos-hits.begin());
        }
        update();
    }
};

class Audit final:public QDialog{
    const Assembly& model;
    const Sequence& clip;
    const Build base;
    Worker worker;
    QTimer ticker;
    bool running=false,closing=false;
    QJsonObject report;
    Results results;
    QTableView* table=new QTableView;
    HitStrip* chart=new HitStrip;
    Viewport* preview=new Viewport;
    QPushButton *run=new QPushButton("Run audit"),*save=new QPushButton("Save JSON…"),
                *jump=new QPushButton("Go to time"),*drill=new QPushButton("Check pair…"),*first=new QPushButton("First hit");
    QLabel *badge=label("","stat"),*summary=label("","stat"),*status=label(""),*metrics=label(""),
           *pair=label("","stat"),*detail=label("");
    QComboBox *scope=new QComboBox,*filter=new QComboBox;
    QLineEdit *groupA=new QLineEdit,*groupB=new QLineEdit;
    QWidget *groups=new QWidget,*settings=new QWidget;
    QDoubleSpinBox *limit=new QDoubleSpinBox,*tolerance=new QDoubleSpinBox;
    QSpinBox *pairBudget=new QSpinBox,*budget=new QSpinBox;
    QCheckBox* isolate=new QCheckBox("Pair only");
    QProgressBar* progress=new QProgressBar;
    int selected=-1;
    double choice=-1;
    void note(const QString& text,bool error=false){
        status->setText(text);status->setToolTip(text);
        status->setStyleSheet(error?"color:#a73512;":"color:#42627d;");
    }
    void banner(const QString& title,const QString& message,const QString& fg,const QString& bg){
        badge->setText(title);
        badge->setStyleSheet("padding:7px 12px;border-radius:4px;color:"+fg+";background:"+bg+";font-weight:600;");
        summary->setText(message);summary->setToolTip(message);
    }
    AuditOptions options()const{
        AuditOptions o;
        o.scope=scope->currentData().toString();o.toleranceMs=tolerance->value();o.clearanceMm=limit->value();
        o.pairBudget=pairBudget->value();o.budget=budget->value();
        if(o.scope=="cross"){
            QSet<int> seen;
            auto read=[&](QLineEdit* field,std::vector<int>& group){
                for(const auto& part:field->text().split(',')){
                    bool ok=false;
                    auto id=part.trimmed().toInt(&ok);
                    require(ok&&id>=1&&id<=int(model.parts.size()),
                            QString("Enter comma-separated part IDs between 1 and %1 for both groups.").arg(model.parts.size()));
                    require(!seen.contains(id),"Each ID can appear only once across both groups.");
                    seen.insert(id);group.push_back(id);
                }
            };
            read(groupA,o.groupA);read(groupB,o.groupB);
        }
        return o;
    }
    void pose(){
        try{
            const Row* row=selected>=0?&results.at(selected):nullptr;
            const auto time=row?row->previewTime():0.;
            const auto state=rebuild(sequencePose(model,clip,time),&base);
            Build visible;
            std::vector<QColor> colors;
            for(int i=0;i<int(model.parts.size());++i){
                const bool a=row&&i+1==row->a,b=row&&i+1==row->b;
                if(row&&isolate->isChecked()&&!a&&!b)continue;
                visible.world.push_back(state.world[i]);
                colors.insert(colors.end(),state.world[i]->faces,a?orange:b?teal:
                              row?QColor("#b9cddd"):QColor::fromRgb(model.parts[i].rgb));
            }
            preview->setGeometryData(std::make_shared<Geometry>(merged(visible)),true);
            preview->setFaceColors(colors);
        }catch(const std::exception& e){preview->setGeometryData({});note(QString::fromUtf8(e.what()),true);}
    }
    void inspect(int index){
        selected=index;
        bool valid=index>=0;
        isolate->setEnabled(valid);jump->setEnabled(valid);drill->setEnabled(valid);
        if(!valid){
            chart->select(-1);jump->setText("Go to time");pair->setText("Assembly    /    0 s");
            detail->setText(report.isEmpty()?"Select a scope and run the audit.":"No pairs match this selection.");
        }else{
            const auto& row=results.at(index);
            chart->select(row.hit);
            jump->setText("Go to "+seconds(row.previewTime()));
            pair->setText(component(model,row.a)+"    /    "+component(model,row.b));
            QString info;
            if(row.hit>=0)info=row.data["state"].toString()+"    "+ms(row.data["possibleFrom"].toDouble())+" – "+ms(row.hit)+" ms"
                             +(row.review()?"   •   Wide bracket":"");
            else if(row.outcome=="Clear")info="Gap bound    "+scalar(row.data["lowerBoundMm"].toDouble())+" mm    /    "+row.data["method"].toString();
            else if(row.outcome=="Error")info=row.data["error"].toString();
            else info=row.data["method"]=="Skipped"?QString("Not checked. Increase total probes."):
                      QString("Unresolved from    ")+seconds(row.previewTime());
            detail->setText(info);
        }
        pair->setToolTip(pair->text());detail->setToolTip(detail->text());pose();
    }
    void pick(int index){
        auto pos=results.index(index,0);
        table->setCurrentIndex(pos);
        if(pos.isValid())table->scrollTo(pos,QAbstractItemView::PositionAtCenter);
        if(selected!=index)inspect(index);
    }
    void changeFilter(int mode){
        selected=-1;results.filter(mode);
        if(results.rowCount())pick(0);else inspect(-1);
    }
    void clear(){
        bool wasActive=!report.isEmpty();
        report={};choice=-1;selected=-1;
        save->setEnabled(false);first->setEnabled(false);
        QSignalBlocker block(filter);filter->setCurrentIndex(0);filter->setEnabled(false);
        results.reset({});chart->load(results,clip.seconds);metrics->clear();
        if(wasActive||pair->text().isEmpty())inspect(-1);
        groups->setVisible(scope->currentData()=="cross");
        const QString hint=scope->currentData()=="moving"?"Only pairs with relative motion are included.":
                      scope->currentData()=="all"?"Includes fixed contacts and joints.":"Every part in A is checked against every part in B.";
        banner("Ready",hint,"#214d67","#deecf5");
        try{
            auto o=options();
            run->setEnabled(true);
            note(o.scope=="cross"?QString("%1 pairs selected.").arg(o.groupA.size()*o.groupB.size()):
                 "The search uses the current motion, including unsaved edits.");
        }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);run->setEnabled(false);}
    }
    void busy(bool on){
        running=on;settings->setEnabled(!on);groups->setEnabled(!on);
        run->setEnabled(true);run->setText(on?"Cancel":"Run audit");
        progress->setVisible(on);
        if(on){progress->setRange(0,0);ticker.start(75);}else ticker.stop();
    }
    void start(){
        clear();
        if(!run->isEnabled())return;
        worker.options=options();worker.cancelled=false;worker.count=0;worker.processed=0;
        worker.result={};worker.error.clear();
        busy(true);banner("Running","Checking pairs across the clip…","#214d67","#deecf5");
        note("Checking the current motion…");worker.start();
    }
    void finish(){
        worker.wait();busy(false);
        if(closing){QDialog::reject();return;}
        if(worker.cancelled){clear();note("Audit cancelled. No results were kept.");return;}
        if(!worker.error.isEmpty()){clear();note(worker.error,true);return;}
        report=worker.result;
        results.reset(report["rows"].toArray());chart->load(results,clip.seconds);
        const auto n=[&](const char* key){return report[key].toInt();};
        const bool hit=report["firstHit"].isDouble(),complete=report["complete"].toBool();
        save->setEnabled(true);filter->setEnabled(results.rowCount()>0);first->setEnabled(hit);
        metrics->setText(QString("%1 / %2 pairs     •     %3 clear     •     %4 probes")
            .arg(n("selected")).arg(n("totalPairs")).arg(n("clear")).arg(n("checks")));
        metrics->setToolTip(report["warning"].toString());
        if(hit){
            auto range=ms(report["possibleFrom"].toDouble())+" – "+ms(report["firstHit"].toDouble())+" ms";
            banner(QString("%1 violation%2").arg(n("violations")).arg(n("violations")==1?"":"s"),
                   (report["resolved"].toBool()?"First breach    ":"First breach uncertain    ")+range,"#a93716","#ffeadf");
        }else if(report["status"]=="Clear"){
            banner("Clear","All selected pairs stayed above the limit.","#02635c","#daf2ed");
        }else banner("Unresolved",n("selected")?"A breach is still possible.":"No pairs in scope. Try All pairs.","#8c4a09","#fff1d2");
        if(!n("selected"))note("No pairs were checked. Choose another scope.",true);
        else if(!complete)note(QString("Incomplete    /    %1 need review, %2 errors. * Wide bracket.")
            .arg(n("unfinished")).arg(n("errors")),true);
        else note(QString("All selected pairs resolved. %1 cleared by bounds. Rigid motion only.").arg(n("culled")));
        if(results.rowCount())pick(0);else inspect(-1);
    }
    void cancel(){
        worker.cancelled=true;run->setEnabled(false);note("Cancelling…");
    }
    void reject()override{
        if(running){closing=true;cancel();}else QDialog::reject();
    }
    void saveReport(){
        QFileDialog dialog(this,"Save motion audit","audit.json","JSON (*.json)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix("json");
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        try{saveAudit(report,path);note("Saved "+QFileInfo(path).fileName());}
        catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void settingsRow(QVBoxLayout* root){
        auto inputs=new QHBoxLayout(settings);inputs->setContentsMargins(0,0,0,0);
        root->addWidget(settings);
        scope->addItem("Moving pairs","moving");scope->addItem("All pairs","all");scope->addItem("Cross groups","cross");
        scope->setAccessibleName("Scope");scope->setMinimumWidth(140);
        scope->setToolTip("Moving pairs omit shared rigid motion. All pairs and Cross groups include fixed contacts.");
        inputs->addWidget(label("Scope"));inputs->addWidget(scope,1);
        limit->setDecimals(4);limit->setRange(0,1000);limit->setSingleStep(.1);limit->setSuffix(" mm");
        tolerance->setDecimals(2);tolerance->setRange(.01,100);tolerance->setValue(.1);
        tolerance->setSingleStep(.1);tolerance->setSuffix(" ms");
        pairBudget->setRange(8,4096);pairBudget->setValue(512);pairBudget->setSingleStep(32);
        budget->setRange(8,100000);budget->setValue(8192);budget->setSingleStep(256);
        auto field=[&](QAbstractSpinBox* box,QString name,QString tip){
            box->setKeyboardTracking(false);box->setAccessibleName(name);box->setToolTip(tip);
            inputs->addSpacing(7);inputs->addWidget(label(name));inputs->addWidget(box,1);
        };
        field(limit,"Clearance","Count a breach when the gap reaches or falls below this value.");
        field(tolerance,"Tolerance","Requested time bracket for the first breach.");
        field(pairBudget,"Per pair","Maximum probes on one pair.");
        field(budget,"Total","Maximum probes shared by all selected pairs.");
        auto ids=new QHBoxLayout(groups);ids->setContentsMargins(0,0,0,0);root->addWidget(groups);
        auto group=[&](QLineEdit* edit,const QString& name){
            ids->addWidget(label(name));ids->addWidget(edit,1);
            edit->setAccessibleName(name);edit->setPlaceholderText("Comma-separated part IDs");
            edit->setClearButtonEnabled(true);
            edit->setToolTip("Each part ID may appear only once across both groups.");
        };
        group(groupA,"Group A");group(groupB,"Group B");
        auto parts=new QComboBox;
        parts->setAccessibleName("Component IDs");
        parts->setToolTip("Select a component and use + A or + B to add it to a group.");
        parts->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);parts->setMinimumWidth(110);
        for(int i=1;i<=int(model.parts.size());++i)parts->addItem(component(model,i));
        ids->addWidget(parts,1);
        auto append=[&](QLineEdit* edit,QString name){
            auto add=new QPushButton("+ "+name);ids->addWidget(add);
            add->setToolTip("Append the selected component to Group "+name);
            connect(add,&QPushButton::clicked,this,[parts,edit]{
                auto text=edit->text().trimmed();
                if(!text.isEmpty()&&!text.endsWith(','))text+=", ";
                edit->setText(text+QString::number(parts->currentIndex()+1));
            });
        };
        append(groupA,"A");append(groupB,"B");
    }
    void setup(){
        auto root=new QVBoxLayout(this);root->setContentsMargins(15,12,15,12);root->setSpacing(10);
        auto top=new QHBoxLayout;root->addLayout(top);
        top->addWidget(label("Motion audit","heading"));top->addSpacing(8);
        auto title=label(model.title+"    /    "+scalar(clip.seconds)+" s");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(title,1);top->addWidget(save);run->setObjectName("primary");run->setMinimumWidth(115);
        top->addWidget(run);
        settingsRow(root);
        auto headline=new QHBoxLayout;root->addLayout(headline);
        headline->addWidget(badge);headline->addSpacing(6);
        summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        headline->addWidget(summary,1);headline->addWidget(metrics);
        auto body=new QHBoxLayout;root->addLayout(body,1);body->setSpacing(12);
        auto left=new QVBoxLayout;body->addLayout(left,4);
        preview->setGrid(false);preview->setDimensions(false);
        preview->setMinimumSize(250,220);left->addWidget(preview,1);
        auto caption=new QHBoxLayout;left->addLayout(caption);
        auto description=new QVBoxLayout;
        pair->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        description->addWidget(pair);description->addWidget(detail);caption->addLayout(description,1);
        auto fit=new QPushButton(art::icon("fit"),"Fit");
        caption->addWidget(isolate);caption->addWidget(fit);connect(fit,&QPushButton::clicked,preview,&Viewport::fitAll);

        auto right=new QVBoxLayout;body->addLayout(right,6);
        right->addWidget(chart,2);
        auto actions=new QHBoxLayout;right->addLayout(actions);
        actions->addWidget(label("Pair results","stat"));actions->addStretch();
        filter->addItems({"All results","Violations","Needs review","Clear"});
        filter->setAccessibleName("Filter results");
        filter->setToolTip("Needs review includes wide time brackets, unresolved pairs and measurement errors.");
        actions->addWidget(filter);actions->addWidget(first);
        table->setModel(&results);table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(30);
        auto header=table->horizontalHeader();header->setMinimumSectionSize(60);
        header->setSectionResizeMode(QHeaderView::Stretch);
        for(int i=2;i<6;++i)header->setSectionResizeMode(i,QHeaderView::Fixed);
        table->setColumnWidth(2,118);table->setColumnWidth(3,104);
        table->setColumnWidth(4,108);table->setColumnWidth(5,68);
        table->setStyleSheet("QTableView{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableView::item{padding:3px;} QTableView::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
        right->addWidget(table,6);
        auto footer=new QHBoxLayout;root->addLayout(footer);
        auto close=new QPushButton("Close");
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        progress->setFormat("%v / %m");progress->setFixedSize(145,20);progress->hide();
        footer->addWidget(status,1);footer->addWidget(progress);footer->addWidget(close);footer->addWidget(drill);
        drill->setToolTip("Open Clearance guard with this pair, clearance, tolerance and per-pair budget.");
        jump->setObjectName("primary");jump->setMinimumWidth(172);footer->addWidget(jump);
        connect(close,&QPushButton::clicked,this,[this]{reject();});
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
    }
    void wire(){
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
        connect(&ticker,&QTimer::timeout,this,[this]{
            const int done=worker.processed.load(),total=worker.count.load();
            if(total>0){progress->setRange(0,total);progress->setValue(done);}
        });
        connect(scope,&QComboBox::currentIndexChanged,this,[this]{clear();});
        for(auto field:{groupA,groupB})connect(field,&QLineEdit::textChanged,this,[this]{clear();});
        for(auto field:{limit,tolerance})connect(field,&QDoubleSpinBox::valueChanged,this,[this]{clear();});
        for(auto field:{pairBudget,budget})connect(field,&QSpinBox::valueChanged,this,[this]{clear();});
        connect(run,&QPushButton::clicked,this,[this]{if(running)cancel();else start();});
        connect(save,&QPushButton::clicked,this,[this]{saveReport();});
        connect(filter,&QComboBox::currentIndexChanged,this,[this](int i){changeFilter(i);});
        connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,this,[this](const QModelIndex& idx){
            if(idx.isValid())inspect(idx.row());
        });
        chart->pick=[this](int i){filter->setCurrentIndex(0);pick(i);};
        connect(first,&QPushButton::clicked,this,[this]{chart->pick(0);});
        connect(isolate,&QCheckBox::toggled,this,[this]{pose();});
        connect(drill,&QPushButton::clicked,this,[this]{
            if(selected<0||running)return;
            const auto& row=results.at(selected);
            try{
                double t=guardDialog(this,model,clip,row.a-1,row.b-1,limit->value(),tolerance->value(),pairBudget->value());
                if(t>=0){choice=t;accept();}
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        connect(table,&QTableView::doubleClicked,this,[this]{drill->click();});
        connect(jump,&QPushButton::clicked,this,[this]{
            if(selected>=0&&!running){choice=results.at(selected).previewTime();accept();}
        });
    }
public:
    Audit(QWidget* parent,const Assembly& a,const Sequence& seq)
        :QDialog(parent),model(a),clip(seq),base(rebuild(model)),worker(a,seq),results(a){
        setWindowTitle("Motion audit   /   Zerix");
        resize(QSize(1210,720).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        require(a.parts.size()>=2,"Choose an assembly with at least two components.");
        validateSequence(a,seq);setup();wire();clear();
    }
    ~Audit()override{worker.cancelled=true;worker.wait();}
    double selectedTime()const{return result()==QDialog::Accepted?choice:-1;}
    void check(const QString& picture){
        if(!picture.isEmpty())resize(1210,720);
        show();qApp->processEvents();
        auto wait=[&]{
            require(worker.wait(120000),"Motion audit timed out.");
            qApp->processEvents();require(!running,"Motion audit did not return to the editor.");
        };
        auto search=[&]{run->click();wait();require(!report.isEmpty(),status->text());};
        require(!jump->isEnabled()&&!save->isEnabled()&&scope->currentData()=="moving");
        run->click();require(!settings->isEnabled());run->click();wait();
        require(!jump->isEnabled()&&!save->isEnabled()&&report.isEmpty()&&run->isEnabled());
        scope->setCurrentIndex(2);require(!run->isEnabled());
        groupA->setText("2,4");groupB->setText("4,5");require(!run->isEnabled());
        groupB->setText("3,5");search();
        require(results.rowCount()==4&&report["violations"].toInt()==2);
        scope->setCurrentIndex(1);search();
        require(results.rowCount()==15&&report["firstHit"].toDouble(-1)==0.);
        scope->setCurrentIndex(0);search();
        require(results.rowCount()==9&&selected==0&&results.at(0).a==4&&results.at(0).b==5);
        require(report["firstHit"].toDouble()>=.302&&report["firstHit"].toDouble()<=.3021);
        require(save->isEnabled()&&drill->isEnabled()&&jump->isEnabled());
        filter->setCurrentIndex(1);require(results.rowCount()==2);
        filter->setCurrentIndex(3);require(results.rowCount()==7);
        filter->setCurrentIndex(2);require(!jump->isEnabled()&&!drill->isEnabled());
        chart->pick(1);require(selected==1&&results.at(1).a==2);
        first->click();require(selected==0);isolate->click();isolate->click();
        QTemporaryDir tmp;require(tmp.isValid());
        auto path=tmp.filePath("report.json");saveAudit(report,path);
        QFile file(path);require(file.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(file.readAll()).object()==report);
        qApp->processEvents();
        require(picture.isEmpty()||grab().save(picture),"Cannot save motion audit preview.");
        const double hit=results.at(0).hit;
        limit->setValue(1);require(!jump->isEnabled()&&!save->isEnabled()&&results.rowCount()==0);
        limit->setValue(0);search();jump->click();require(std::abs(selectedTime()-hit)<1.e-9);
    }
};
}

double auditDialog(QWidget* parent,const Assembly& a,const Sequence& seq){
    Audit d(parent,a,seq);d.exec();return d.selectedTime();
}
void testAuditDialog(const QString& picture){
    const auto model=shuttleDemo();
    const auto clip=defaultSequence(model);
    Audit(nullptr,model,clip).check(picture);
}
}
