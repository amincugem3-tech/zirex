#include "VariantsDialog.h"
#include "Viewport.h"
#include "adapters/Variants.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const QString& role) {
    auto l=new QLabel(text);
    l->setTextFormat(Qt::PlainText);l->setObjectName(role);
    return l;
}

QString display(double v,int digits=8) {
    return QString::number(std::abs(v)<1.e-12?0.:v,'g',digits);
}

double candidate(const QJsonObject& row) {
    return row["values"].toArray().at(0).toObject()["value"].toDouble();
}

QString state(const QJsonObject& row) {
    if(!row["ok"].toBool())return "Invalid";
    return row["pair"].toObject()["state"].toString("Valid");
}

QColor tone(const QString& status) {
    if(status=="Interference"||status=="Invalid")return QColor("#b2411d");
    if(status=="Contact")return QColor("#9c670b");
    return QColor("#087268");
}

class LengthInput final : public QDoubleSpinBox {
    QString textFromValue(double value) const override {
        auto text=QDoubleSpinBox::textFromValue(value);
        int point=text.indexOf('.');
        if(point>=0)while(text.size()>point+4&&text.endsWith('0'))text.chop(1);
        return text;
    }
};

// Each run works on its own assembly and builds independent OCCT bodies.
// Transfer the small JSON report back to the editor only after completion.
class Study final : public QThread {
    void run() override {
        try{report=evaluateVariants(source,candidates,a,b);}
        catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="The modeling kernel could not evaluate this study.";}
    }
public:
    Assembly source;
    QJsonArray candidates;
    int a=0,b=0;
    QJsonObject report;
    QString error;
};

// One dot per evaluated design. Never connect across a failed rebuild.
class MassPlot final : public QWidget {
    QJsonArray rows;
    int current=-1;
    static constexpr int left=98,right=36;
    double span() const {return width()-left-right;}
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()!=Qt::LeftButton||rows.size()<2)return;
        double t=std::clamp((e->position().x()-left)/span(),0.,1.);
        if(onSelect)onSelect(int(std::lround((rows.size()-1)*t)));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor("#c9d8e3"));p.setBrush(Qt::white);
        p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);
        auto font=this->font();font.setPixelSize(12);p.setFont(font);
        const int n=int(rows.size());
        auto low=std::numeric_limits<double>::max(),high=-low;
        for(auto raw:rows){
            const auto row=raw.toObject();
            if(!row["ok"].toBool())continue;
            const auto mass=row["massG"].toDouble();
            low=std::min(low,mass);high=std::max(high,mass);
        }
        p.setPen(QColor("#516e82"));
        if(n<2||low>high){
            p.drawText(rect(),Qt::AlignCenter,n?"No valid samples":"Run the study to compare mass by input value.");
            return;
        }
        const int top=29,base=height()-29;
        p.drawText(10,18,"Mass  /  g");
        for(int tick=0;tick<3;++tick){
            const double y=top+(base-top)*tick*.5;
            p.setPen(QColor("#dce6ee"));p.drawLine(QPointF(left,y),QPointF(width()-right,y));
            if(tick==1||high>low){
                p.setPen(QColor("#516e82"));
                p.drawText(QRectF(2,y-2,left-11,19),Qt::AlignRight,
                           display(std::lerp(high,low,tick*.5),7));
            }
        }
        QPointF previous;
        bool valid=false;
        QPainterPath trend;
        for(int i=0;i<n;++i){
            const auto row=rows.at(i).toObject();
            const auto x=left+span()*i/(n-1);
            if(i==current){
                p.setPen(QPen(QColor("#264960"),1,Qt::DashLine));
                p.drawLine(QPointF(x,top-8),QPointF(x,base+6));
            }
            if(i==current||n<=8||((!i||i==n-1)&&std::abs(i-current)>1)){
                p.setPen(QColor(i==current?"#124e69":"#516e82"));
                p.drawText(QRectF(x-36,base+8,72,18),Qt::AlignHCenter,display(candidate(row),5));
            }
            if(!row["ok"].toBool()){
                p.setPen(tone("Invalid"));p.drawText(QPointF(x-4,base),"×");
                valid=false;continue;
            }
            auto ratio=high>low?(row["massG"].toDouble()-low)/(high-low):.5;
            QPointF next(x,base-(base-top)*ratio);
            if(valid){
                const QLineF segment(previous,next);
                const auto pad=8./segment.length();
                trend.moveTo(segment.pointAt(pad));trend.lineTo(segment.pointAt(1-pad));
            }
            p.setPen(QPen(Qt::white,1.3));p.setBrush(tone(state(row)));
            p.drawEllipse(next,5.,5.);
            if(i==current){
                p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#234863"),1.5));
                p.drawEllipse(next,7.,7.);
            }
            previous=next;valid=true;
        }
        p.setPen(QPen(QColor("#569bb1"),1.8));p.setBrush(Qt::NoBrush);p.drawPath(trend);
    }
public:
    std::function<void(int)> onSelect;
    MassPlot(){
        setMinimumSize(400,110);setCursor(Qt::CrossCursor);
        setToolTip("Click to select the nearest evaluated input in mm. Lines only connect sampled values.");
    }
    void reset(const QJsonArray& data={}) {rows=data;current=-1;update();}
    void select(int i) {current=i;update();}
};

class VariantsDialog final : public QDialog {
    const Assembly& source;
    const Build& initial;
    QComboBox *input=new QComboBox,*first=new QComboBox,*second=new QComboBox;
    LengthInput *start=new LengthInput,*end=new LengthInput;
    QSpinBox* count=new QSpinBox;
    QCheckBox* inspect=new QCheckBox("Inspect pair");
    QPushButton *evaluate=new QPushButton("Run study"),*save=new QPushButton("Save CSV…"),
                *apply=new QPushButton("Apply selected"),*cancel=new QPushButton("Cancel");
    QLabel *status=label("","note"),*summary=label("","muted"),
           *value=label("","stat"),*mass=label("","stat"),*gap=label("","stat");
    QProgressBar* progress=new QProgressBar;
    QTableWidget* table=new QTableWidget(0,7);
    QWidget* controls=new QWidget;
    MassPlot* chart=new MassPlot;
    Viewport* view=new Viewport;
    Study worker;
    bool running=false;
    std::optional<Assembly> proposal;
    QJsonObject report;

    void message(const QString& text,bool error=false) {
        status->setText(text);status->setToolTip(text);
        status->setObjectName(error?"error":"note");
        status->style()->unpolish(status);status->style()->polish(status);
    }

    void resetSelection() {
        proposal.reset();apply->setEnabled(false);
        for(auto stat:{value,mass,gap})stat->setText("—");
    }

    void render(const Assembly& design,const Build& model) {
        auto body=std::make_shared<Geometry>(merged(model));
        std::vector<QColor> colors;
        for(int i=0;i<int(design.parts.size());++i)
            colors.insert(colors.end(),model.world.at(i)->faces,QColor::fromRgb(design.parts[i].rgb));
        view->setGeometryData(body);view->setFaceColors(colors);
    }

    void invalidate() {
        if(running)return;
        first->setEnabled(inspect->isChecked());second->setEnabled(inspect->isChecked());
        if(!report.isEmpty()){
            report={};table->setRowCount(0);chart->reset();view->setGeometryData({});
        }
        resetSelection();save->setEnabled(false);summary->clear();
        const bool same=inspect->isChecked()&&first->currentIndex()==second->currentIndex();
        const bool flat=start->value()==end->value();
        evaluate->setEnabled(!same&&!flat&&input->count());
        if(!input->count())message("Add an independent value in Design parameters (Ctrl+Shift+D) before running a study.");
        else if(same)message("Choose two different components to measure the gap.",true);
        else if(flat)message("Use two different endpoints for the range.",true);
        else message("Run the study to compare equally spaced inputs, including both endpoints.");
    }

    void bounds() {
        const double current=input->currentData().toDouble();
        const auto half=current==0?1.:std::max(.000001,std::abs(current)*.2);
        for(auto spin:{start,end})spin->setSingleStep(half*.5);
        start->setValue(current-half);end->setValue(current+half);
        invalidate();
    }

    void begin() {
        if(running||!evaluate->isEnabled())return;
        invalidate();
        QJsonArray candidates;
        const double low=start->value(),high=end->value();
        for(int i=0;i<count->value();++i){
            const double v=std::lerp(low,high,double(i)/(count->value()-1));
            const auto name=QString("V%1").arg(i+1,2,10,QChar('0'));
            auto values=QJsonArray{QJsonObject{{"name",input->currentText()},{"value",std::abs(v)<1.e-12?0.:v}}};
            candidates.append(QJsonObject{{"name",name},{"values",values}});
        }
        worker.source=source;
        worker.a=inspect->isChecked()?first->currentIndex()+1:0;
        worker.b=inspect->isChecked()?second->currentIndex()+1:0;
        worker.candidates=candidates;worker.error.clear();worker.report={};
        running=true;progress->show();
        controls->setEnabled(false);cancel->setEnabled(false);
        message(QString("Rebuilding %1 designs and checking their geometry…").arg(candidates.size()));
        worker.start();
    }

    void finish() {
        worker.wait();running=false;progress->hide();
        controls->setEnabled(true);cancel->setEnabled(true);
        if(!worker.error.isEmpty()){message(worker.error,true);return;}
        report=worker.report;
        const auto rows=report["rows"].toArray();
        if(rows.isEmpty()){message("The study returned no samples.",true);return;}
        summary->setText(QString("%1 valid    /    %2 failed").arg(report["succeeded"].toInt()).arg(report["failed"].toInt()));
        table->setRowCount(rows.size());chart->reset(rows);
        int selected=-1;
        double nearest=std::numeric_limits<double>::max();
        for(int i=0;i<rows.size();++i){
            const auto row=rows.at(i).toObject();
            const auto pair=row["pair"].toObject();
            const auto ok=row["ok"].toBool();
            const auto distance=std::abs(candidate(row)-input->currentData().toDouble());
            if(ok&&distance<nearest){selected=i;nearest=distance;}
            auto number=[](QJsonValue v){return v.isDouble()?display(v.toDouble()):QString("—");};
            const QStringList cells{row["name"].toString(),display(candidate(row)),number(row["massG"]),
                number(row["volumeSumMm3"]),state(row),number(pair["gapMm"]),number(pair["overlapMm3"])};
            for(int col=0;col<cells.size();++col){
                auto item=new QTableWidgetItem(cells.at(col));
                if(col==4){
                    item->setForeground(tone(state(row)));
                    item->setTextAlignment(Qt::AlignCenter);
                }
                else if(col!=0)item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                item->setToolTip(ok?cells.at(col):row["error"].toString());
                table->setItem(i,col,item);
            }
        }
        save->setEnabled(true);
        table->setCurrentCell(std::max(0,selected),0);
    }

    void select(int i) {
        resetSelection();chart->select(i);
        const auto rows=report["rows"].toArray();
        if(i<0||i>=rows.size()){
            view->setGeometryData({});
            if(!rows.isEmpty())message("Select a sample to preview its geometry.");
            return;
        }
        const auto row=rows.at(i).toObject();
        try{
            if(!row["ok"].toBool())throw std::runtime_error(row["error"].toString().toStdString());
            auto next=applyVariant(source,row["values"].toArray());
            auto model=rebuild(next,&initial);
            render(next,model);
            value->setText(display(candidate(row))+" mm");
            mass->setText(display(model.mass)+" g");
            const auto pair=row["pair"].toObject();
            gap->setText(pair.isEmpty()?"Off":display(pair["gapMm"].toDouble())+" mm");
            if(next.parameters==source.parameters){message("This sample matches the current input. Select a different value to apply.");return;}
            if(state(row)=="Interference")
                message("The selected pair overlaps. Applying this design will keep the interference.",true);
            else message("Only sampled designs were evaluated. Run Scan all after applying to check other components.");
            proposal=std::move(next);apply->setEnabled(true);
        }catch(const std::exception& e){
            view->setGeometryData({});
            message(row["name"].toString()+"    /    "+QString::fromUtf8(e.what()),true);
        }
    }

    void exportCsv() {
        const auto path=QFileDialog::getSaveFileName(this,"Export design study","Zerix-variants.csv","CSV (*.csv)");
        if(path.isEmpty())return;
        if(!path.endsWith(".csv",Qt::CaseInsensitive)){
            QMessageBox::warning(this,"Compare variants","Use a .csv filename.");return;
        }
        try{writeVariantsCsv(path,report);save->setToolTip(path);}
        catch(const std::exception& e){QMessageBox::warning(this,"Compare variants",QString::fromUtf8(e.what()));}
    }

    void options() {
        auto layout=new QVBoxLayout(controls);layout->setSpacing(6);layout->setContentsMargins(0,0,0,0);
        auto range=new QHBoxLayout;
        range->addWidget(label("Input","section"));range->addWidget(input,2);
        for(const auto& p:source.parameters)if(p.expression.isEmpty())input->addItem(p.name,p.value);
        for(auto box:{start,end}){
            box->setLocale(QLocale::c());box->setDecimals(8);box->setRange(-1.e6,1.e6);
            box->setSuffix(" mm");
            range->addWidget(label(box==start?"From":"To","section"));range->addWidget(box,1);
            connect(box,&QDoubleSpinBox::valueChanged,this,[this]{invalidate();});
        }
        count->setRange(2,16);count->setValue(5);
        range->addWidget(label("Samples","section"));range->addWidget(count);
        range->addSpacing(10);range->addWidget(evaluate);
        evaluate->setObjectName("primary");
        layout->addLayout(range);
        auto pair=new QHBoxLayout;
        pair->addWidget(inspect);
        for(auto box:{first,second}){
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(12);
            for(int i=0;i<int(source.parts.size());++i)
                box->addItem(QString("%1   ").arg(i+1,2,10,QChar('0'))+source.parts[i].name);
            pair->addWidget(box,1);
            connect(box,&QComboBox::currentIndexChanged,this,[this]{invalidate();});
        }
        inspect->setEnabled(source.parts.size()>=2);
        inspect->setChecked(inspect->isEnabled());
        if(inspect->isChecked())second->setCurrentIndex(1);
        pair->addStretch();pair->addWidget(summary);layout->addLayout(pair);
        connect(inspect,&QCheckBox::toggled,this,[this]{invalidate();});
        connect(input,&QComboBox::currentIndexChanged,this,[this]{bounds();});
        connect(count,&QSpinBox::valueChanged,this,[this]{invalidate();});
        connect(evaluate,&QPushButton::clicked,this,[this]{begin();});
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
        bounds();
    }

    void results() {
        table->setHorizontalHeaderLabels({"ID","Input / mm","Mass / g","Vol. / mm³","Pair state","Gap / mm","Overlap / mm³"});
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(32);
        auto header=table->horizontalHeader();
        header->setSectionResizeMode(QHeaderView::Stretch);
        for(int col:{0,4,6}){
            header->setSectionResizeMode(col,QHeaderView::Interactive);
            table->setColumnWidth(col,col==0?46:col==4?111:116);
        }
        table->setMinimumWidth(632);
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
        chart->onSelect=[this](int i){table->selectRow(i);};
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{
            const auto selected=table->selectedRanges();
            select(selected.isEmpty()?-1:selected.first().topRow());
        });
    }

    void reject() override {if(!running)QDialog::reject();}

public:
    VariantsDialog(QWidget* parent,const Assembly& assembly,const Build& model)
        :QDialog(parent),source(assembly),initial(model) {
        setWindowTitle("Compare variants   /   Zerix");resize(1180,654);
        auto layout=new QVBoxLayout(this);layout->setContentsMargins(18,14,18,14);layout->setSpacing(10);
        auto header=new QHBoxLayout;
        header->addWidget(label("Compare variants","heading"));
        auto title=label(source.title,"muted");title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(title,1);
        auto camera=new QComboBox;camera->addItems({"Iso","Top","Front","Right","Left","Back","Bottom"});
        auto fit=new QPushButton("Fit view");
        header->addWidget(camera);header->addWidget(fit);
        connect(camera,&QComboBox::textActivated,view,&Viewport::orient);
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        layout->addLayout(header);options();layout->addWidget(controls);
        auto body=new QHBoxLayout;body->setSpacing(14);
        auto left=new QVBoxLayout;left->setSpacing(10);
        results();left->addWidget(table,3);left->addWidget(chart,2);
        body->addLayout(left,60);
        auto right=new QVBoxLayout;view->setDimensions(false);
        right->addWidget(view,1);
        auto stats=new QHBoxLayout;
        auto cell=[&](const QString& name,QLabel* result){
            auto column=new QVBoxLayout;column->setSpacing(0);
            column->addWidget(label(name,"section"));
            column->addWidget(result);stats->addLayout(column,1);
        };
        cell("INPUT",value);cell("TOTAL MASS",mass);cell("PAIR GAP",gap);
        right->addLayout(stats);body->addLayout(right,40);
        layout->addLayout(body,1);
        auto footer=new QHBoxLayout;
        progress->setRange(0,0);progress->setFixedSize(110,8);progress->hide();
        status->setWordWrap(true);
        footer->addWidget(save);footer->addWidget(progress);footer->addWidget(status,1);
        apply->setObjectName("primary");
        footer->addWidget(cancel);footer->addWidget(apply);layout->addLayout(footer);
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{exportCsv();});
        connect(apply,&QPushButton::clicked,this,[this]{if(proposal)accept();});
        render(source,initial);
    }

    ~VariantsDialog() override {worker.wait();}

    std::optional<Assembly> run() {
        if(exec()!=QDialog::Accepted)return {};
        return std::move(proposal);
    }

    void check(const QString& picture) {
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Unexpected variant study state.");};
        show();qApp->processEvents();
        auto runStudy=[&]{
            evaluate->click();ensure(running&&!apply->isEnabled());
            worker.wait();qApp->processEvents();
            ensure(!running&&save->isEnabled()&&table->rowCount()==count->value());
        };
        inspect->setChecked(false);count->setValue(2);start->setValue(-1);end->setValue(28);
        runStudy();
        table->setCurrentCell(0,0);ensure(!apply->isEnabled()&&!proposal);
        table->setCurrentCell(1,0);ensure(apply->isEnabled()&&proposal);
        inspect->setChecked(true);ensure(!apply->isEnabled()&&!save->isEnabled()&&!table->rowCount());
        second->setCurrentIndex(0);ensure(!evaluate->isEnabled());
        second->setCurrentIndex(1);input->setCurrentText("clearance");
        count->setValue(5);start->setValue(-.1);end->setValue(.3);
        runStudy();
        ensure(table->item(0,4)->text()=="Interference"&&table->item(1,4)->text()=="Contact"
               &&table->item(1,1)->text()=="0"&&table->item(2,4)->text()=="Clearance");
        table->clearSelection();ensure(!proposal&&!apply->isEnabled());
        chart->onSelect(3);ensure(proposal&&apply->isEnabled());
        ensure(std::abs(proposal->parts.at(1).shape.bore-24.4)<1.e-8);
        view->setFocus();qApp->processEvents();view->fitAll();
        if(!picture.isEmpty()&&!grab().save(picture))throw std::runtime_error("Cannot save the design study.");
        apply->click();ensure(result()==QDialog::Accepted&&std::abs(source.parts.at(1).shape.bore-24.3)<1.e-8);
    }
};
}

std::optional<Assembly> variantsDialog(QWidget* parent,const Assembly& current,const Build& model,int) {
    if(std::none_of(current.parameters.begin(),current.parameters.end(),
                    [](const Parameter& p){return p.expression.isEmpty();})){
        QMessageBox::information(parent,"Compare variants",
            "Add an independent input in Edit > Design parameters (Ctrl+Shift+D) before running a study.");
        return {};
    }
    return VariantsDialog(parent,current,model).run();
}

void testVariantsDialog(const QString& picture) {
    auto source=parametersDemo();
    auto model=rebuild(source);
    VariantsDialog(nullptr,source,model).check(picture);
}
}
