#include "WallSizes.h"
#include "adapters/HousingDemo.h"
#include "adapters/WallVariants.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
const QColor colors[]{QColor("#ef475e"),QColor("#13b597"),QColor("#4479dc"),QColor("#93a2b3")};
const QString keys[]{"thinMm2","inRangeMm2","thickMm2","unresolvedMm2"};
QString valueText(double v){return QString::number(v,'g',15);}
QString fixed(double v,int places=2){return QLocale(QLocale::English).toString(v,'f',places);}
QString delta(double v,int places=2){
    if(std::abs(v)<.5*std::pow(.1,places))v=0;
    return (v>0?"+":"")+fixed(v,places);
}
QString percent(double v){
    if(v>0&&v<.05)return "<0.1%";
    if(v>99.95&&v<99.999999)return ">99.9%";
    return fixed(v,1)+"%";
}
QLabel* line(const QString& text,const QString& role={}){
    auto l=new QLabel(text);
    l->setTextFormat(Qt::PlainText);l->setObjectName(role);
    return l;
}

// Render all four classes against total sampled area, including unmatched rays.
class ShareBar final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p,const QStyleOptionViewItem& opt,const QModelIndex& idx) const override {
        QStyledItemDelegate::paint(p,opt,idx);
        const auto parts=idx.data(Qt::UserRole).toList();
        if(parts.size()!=4)return;
        const auto box=opt.rect.adjusted(10,0,-10,0);
        const auto left=box.x(),top=box.center().y()-7;
        p->save();p->setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;clip.addRoundedRect(QRectF(left,top,box.width(),14),4,4);
        p->setClipPath(clip,Qt::IntersectClip);
        double total=0;
        int offset=0;
        for(int i=0;i<4;i++){
            total+=parts[i].toDouble();
            const auto next=(i==3)?box.width():qRound(box.width()*total);
            p->fillRect(left+offset,top,next-offset,14,colors[i]);
            offset=next;
        }
        p->restore();
    }
};

class Comparison final:public QThread {
public:
    Assembly source;
    int id=1;
    double lower=0,upper=0,current=0;
    bool surface=false;
    QString parameter,error;
    std::vector<double> trials;
    QJsonObject baseline;
    QJsonArray rows;
    std::optional<double> selected;
    std::optional<Assembly> candidate;
private:
    void run() override {
        try{
            if(selected){
                candidate=wallCandidate(source,parameter,*selected);
                return;
            }
            rows=wallVariants(source,id,lower,upper,parameter,trials,surface)["rows"].toArray();
            for(auto raw:rows){
                const auto row=raw.toObject();
                if(row["ok"].toBool()&&row["value"].toDouble()==current){baseline=row;return;}
            }
            // Deltas refer to the open model, even if the trial list omits it.
            baseline=wallVariants(source,id,lower,upper,parameter,{current},surface)["rows"].toArray().at(0).toObject();
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="The modeling kernel could not rebuild this design.";}
    }
};

class SizeDialog final:public QDialog{
    Comparison worker;
    bool running=false;
    QComboBox* parameter=new QComboBox;
    QLineEdit* values=new QLineEdit;
    QPushButton *run=new QPushButton("Compare sizes"),*apply=new QPushButton("Apply size"),
                *cancel=new QPushButton("Cancel");
    QLabel *current=line("","muted"),*message=line("","muted"),*title=line("","heading"),
           *change=line("","stat"),*summary=line("","muted");
    QTableWidget* table=new QTableWidget(0,8);
    QProgressBar* progress=new QProgressBar;
    std::optional<Assembly> proposal;
    void invalidate(){
        if(running)return;
        worker.rows={};worker.baseline={};proposal.reset();
        table->setRowCount(0);apply->setEnabled(false);change->clear();
        summary->clear();title->setText("Compare up to nine values");
        message->setText("Enter millimetres separated by spaces. Use a decimal point for fractions.");
        run->setEnabled(parameter->currentIndex()>=0&&!values->text().trimmed().isEmpty());
    }
    void suggest(){
        if(parameter->currentIndex()<0)return;
        const auto v=parameter->currentData().toDouble();
        current->setText("Current    "+valueText(v)+" mm");
        if(parameter->currentText()=="wall"&&v==2&&worker.source.title=="Sensor housing")
            values->setText("2   3   3.5   4");
        else{
            const auto step=v==0?1:std::abs(v)*.1;
            values->setText(QStringList{valueText(v-step),valueText(v),valueText(v+step)}.join("   "));
        }
        invalidate();
    }
    void start(std::optional<double> selected={}){
        if(running)return;
        if(!selected){
            invalidate();
            const auto inputs=values->text().simplified().split(' ',Qt::SkipEmptyParts);
            if(inputs.isEmpty()||inputs.size()>9){message->setText("Enter one to nine values.");return;}
            worker.trials.clear();
            for(const auto& token:inputs){
                bool ok=false;
                const double value=token.toDouble(&ok);
                if(!ok||!std::isfinite(value)){
                    message->setText("Invalid value. Use numbers separated by spaces, for example 2 3 3.5 4.");
                    return;
                }
                worker.trials.push_back(value);
            }
            worker.parameter=parameter->currentText();worker.current=parameter->currentData().toDouble();
        }
        worker.selected=selected;worker.candidate.reset();worker.error.clear();
        running=true;
        values->setEnabled(false);parameter->setEnabled(false);run->setEnabled(false);
        cancel->setEnabled(false);apply->setEnabled(false);table->setEnabled(false);progress->show();
        title->setText(selected?"Rebuilding the selected design…":"Computing wall thickness and mass…");
        message->setText("The original design stays open during the calculation.");
        worker.start();
    }
    QJsonObject selection()const{
        const auto ranges=table->selectedRanges();
        if(ranges.isEmpty())return {};
        const int row=ranges.first().topRow();
        if(row<0||row>=worker.rows.size())return {};
        return worker.rows.at(row).toObject();
    }
    void select(){
        if(running)return;
        const auto row=selection();
        apply->setEnabled(false);change->clear();message->clear();message->setToolTip({});
        if(row.isEmpty()){title->setText("Select a trial to review the change");return;}
        const auto value=row["value"].toDouble();
        title->setText(worker.parameter+"     "+valueText(worker.current)+"   →   "+valueText(value)+" mm");
        if(!row["ok"].toBool()){
            message->setText(row["error"].toString());message->setToolTip(message->text());return;
        }
        const auto& base=worker.baseline;
        if(base["ok"].toBool()){
            const auto min=row["minMm"].isDouble()&&base["minMm"].isDouble()
                ?delta(row["minMm"].toDouble()-base["minMm"].toDouble(),3)+" mm":QString("—");
            change->setText("Minimum    "+min+"       Thin area    "+
                delta(row["thinPercent"].toDouble()-base["thinPercent"].toDouble(),1)+
                " pp       Total mass    "+delta(row["assemblyMassG"].toDouble()-base["assemblyMassG"].toDouble())+" g");
        }else change->setText("The current design could not be measured for comparison.");
        const bool different=value!=worker.current;
        message->setText(different?"Changes are relative to the open model. Thin area changes are in percentage points."
                                  :"This row matches the current parameter. Select a different size to apply.");
        apply->setEnabled(different);
    }
    void finish(){
        worker.wait();running=false;progress->hide();
        parameter->setEnabled(true);values->setEnabled(true);run->setEnabled(true);table->setEnabled(true);cancel->setEnabled(true);
        if(!worker.error.isEmpty()){
            title->setText("Could not complete the calculation");
            message->setText(worker.error);return;
        }
        if(worker.candidate){
            proposal=std::move(worker.candidate);accept();return;
        }
        int valid=0;
        {
            QSignalBlocker paused(table);
            table->setRowCount(int(worker.rows.size()));
            for(int i=0;i<worker.rows.size();i++){
                const auto row=worker.rows.at(i).toObject();
                const bool ok=row["ok"].toBool();
                if(ok)++valid;
                QStringList cells{valueText(row["value"].toDouble())};
                QVariantList portions;
                if(ok){
                    cells.append(row["minMm"].isDouble()?fixed(row["minMm"].toDouble(),3):QString("—"));
                    for(auto key:keys){
                        const auto portion=row[key].toDouble()/row["areaMm2"].toDouble();
                        portions.append(portion);cells.append(percent(portion*100));
                    }
                    cells.append(fixed(row["assemblyMassG"].toDouble()));
                    cells.append("");
                }else cells.append("Invalid");
                for(int c=0;c<table->columnCount();c++){
                    auto item=new QTableWidgetItem(cells.value(c));
                    item->setTextAlignment(Qt::AlignCenter);
                    if(!ok)item->setForeground(QColor("#a44121"));
                    if(c==7&&ok)item->setData(Qt::UserRole,portions);
                    item->setToolTip(ok?cells.value(c):row["error"].toString());
                    table->setItem(i,c,item);
                }
            }
        }
        summary->setText(QString("%1 of %2 rebuilt").arg(valid).arg(worker.rows.size()));
        select();
    }
    void reject()override{if(!running)QDialog::reject();}
public:
    SizeDialog(QWidget* parent,const Assembly& a,int id,double lower,double upper,bool surface):QDialog(parent){
        if(id<=0||id>int(a.parts.size()))throw std::runtime_error("Choose an existing component.");
        worker.surface=surface;worker.source=a;worker.id=id;worker.lower=lower;worker.upper=upper;
        setWindowTitle("Compare sizes   /   Zerix");resize(1030,566);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto header=new QFrame;header->setObjectName("sizeHeader");
        header->setStyleSheet("#sizeHeader{background:#122c3e;}");
        auto top=new QHBoxLayout(header);top->setContentsMargins(20,14,20,14);
        auto tag=line(surface?"CAD SURFACES    /    ":"DISPLAY MESH    /    ");
        tag->setStyleSheet("font-weight:600; color:#7ce1db; font-size:12px;");
        auto heading=line("Compare sizes");heading->setStyleSheet("font-weight:600; color:white; font-size:19px;");
        top->addWidget(tag);top->addWidget(heading);
        auto name=line(QString("%1    /    ").arg(id,2,10,QChar('0'))+a.parts.at(id-1).name);
        name->setAlignment(Qt::AlignRight|Qt::AlignVCenter);name->setStyleSheet("color:#e2eef6;");
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);top->addWidget(name,1);
        root->addWidget(header);
        auto layout=new QVBoxLayout;layout->setContentsMargins(20,12,20,15);layout->setSpacing(9);
        root->addLayout(layout,1);
        auto controls=new QHBoxLayout;controls->setSpacing(10);
        for(const auto& p:a.parameters)if(p.expression.isEmpty())parameter->addItem(p.name,p.value);
        parameter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        parameter->setMinimumContentsLength(12);parameter->setAccessibleName("Design parameter");
        controls->addWidget(line("Parameter","section"));controls->addWidget(parameter,1);
        controls->addWidget(current);controls->addSpacing(14);
        controls->addWidget(line("Trial values   /   mm","section"));
        values->setMaxLength(220);values->setPlaceholderText("2  3  3.5  4");
        values->setAccessibleName("Trial values in millimetres");
        controls->addWidget(values,2);controls->addWidget(run);
        layout->addLayout(controls);
        auto legend=new QHBoxLayout;legend->setSpacing(7);
        legend->addWidget(line("Target    "+valueText(lower)+" – "+valueText(upper)+" mm","stat"));
        legend->addStretch();
        const QStringList classes{"Thin","In range","Thick","Unresolved"};
        for(int i=0;i<4;i++){
            auto swatch=new QWidget;swatch->setFixedSize(11,11);
            swatch->setStyleSheet("background:"+colors[i].name()+";border-radius:3px;");
            legend->addWidget(swatch);legend->addWidget(line(classes[i],"muted"));legend->addSpacing(8);
        }
        legend->addStretch();legend->addWidget(summary);layout->addLayout(legend);
        table->setHorizontalHeaderLabels({"Size / mm","Min / mm","Thin","In range","Thick","Unresolved","Mass / g","Surface share"});
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(46);
        auto columns=table->horizontalHeader();
        columns->setSectionResizeMode(QHeaderView::Stretch);columns->setMinimumSectionSize(91);
        columns->setSectionResizeMode(7,QHeaderView::Fixed);table->setColumnWidth(7,226);
        table->setItemDelegateForColumn(7,new ShareBar(table));
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setStyleSheet("QTableWidget{background:white;border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:8px 2px;}");
        layout->addWidget(table,1);
        auto review=new QFrame;review->setObjectName("review");
        review->setStyleSheet("#review{background:#e5f3f6;border-radius:4px;}");
        auto readout=new QVBoxLayout(review);readout->setSpacing(5);readout->setContentsMargins(13,10,13,10);
        for(auto text:{title,change,message}){
            text->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            readout->addWidget(text);
        }
        layout->addWidget(review);
        auto footer=new QHBoxLayout;
        auto warning=line("Minimum from sampled rays only. Unresolved regions need inspection. Mass includes the whole assembly.","muted");
        warning->setWordWrap(true);footer->addWidget(warning,1);
        progress->setRange(0,0);progress->setFixedSize(90,8);progress->hide();
        footer->addWidget(progress);footer->addWidget(cancel);footer->addWidget(apply);layout->addLayout(footer);
        apply->setObjectName("primary");
        for(auto button:{run,cancel,apply})button->setAutoDefault(false);
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
        connect(values,&QLineEdit::textChanged,this,[this]{invalidate();});
        connect(parameter,&QComboBox::currentIndexChanged,this,[this]{suggest();});
        connect(run,&QPushButton::clicked,this,[this]{start();});
        connect(values,&QLineEdit::returnPressed,this,[this]{if(run->isEnabled())start();});
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{select();});
        connect(apply,&QPushButton::clicked,this,[this]{
            const auto row=selection();
            if(apply->isEnabled()&&row["ok"].toBool())start(row["value"].toDouble());
        });
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        suggest();invalidate();
        if(!parameter->count()){
            values->setEnabled(false);title->setText("No editable design parameters");
            message->setText("Link a dimension in Design parameters with Ctrl+Shift+D before comparing sizes.");
        }
    }
    ~SizeDialog() override {worker.wait();}
    std::optional<Assembly> execute(){
        if(exec()==Accepted)return std::move(proposal);
        return std::nullopt;
    }
    void check(const QString& picture){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Wall size comparison regression.");};
        auto settle=[&]{
            QElapsedTimer clock;clock.start();
            while(running&&clock.elapsed()<60000){qApp->processEvents();QThread::msleep(3);}
            qApp->processEvents();ensure(!running);
        };
        show();run->click();settle();
        ensure(table->rowCount()==4&&!apply->isEnabled());
        table->selectRow(0);ensure(!apply->isEnabled());
        table->selectRow(worker.surface?1:2);
        ensure(apply->isEnabled()&&selection()["value"]==(worker.surface?3.:3.5));
        if(worker.surface)ensure(selection()["mode"]=="surface"&&selection()["thinPercent"].toDouble(-1)==0);
        if(!picture.isEmpty()){ensure(grab().save(picture));return;}
        values->setText("2 0 3.5");
        ensure(!apply->isEnabled()&&table->rowCount()==0);
        run->click();settle();ensure(table->rowCount()==3);
        table->selectRow(1);ensure(!apply->isEnabled()&&selection()["ok"]==false);
        table->selectRow(2);ensure(apply->isEnabled());
        apply->click();settle();
        ensure(result()==Accepted&&proposal&&proposal->parameters.at(0).value==3.5&&worker.source.parameters.at(0).value==2);
    }
};
}
std::optional<Assembly> compareWallSizes(QWidget* parent,const Assembly& a,int id,double lower,double upper,bool surface){
    SizeDialog dialog(parent,a,id,lower,upper,surface);
    return dialog.execute();
}
void testWallSizes(const QString& picture,bool surface){
    SizeDialog dialog(nullptr,housingDemo(),1,3,7,surface);
    dialog.check(picture);
}
}
