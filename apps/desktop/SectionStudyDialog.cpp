#include "SectionStudyDialog.h"
#include "adapters/SectionStudy.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace zx {
namespace {
QString number(double n,int digits=8){
    return QString::number(n==0?0:n,'g',digits);
}

QLabel* label(const QString& caption,const QString& role){
    auto l=new QLabel(caption);
    l->setTextFormat(Qt::PlainText);l->setObjectName(role);
    return l;
}

class Worker final : public QThread {
    const Assembly& source;
    const Build& model;
    void run() override {
        try{report=sectionStudy(source,model,axis,id,samples);}
        catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="The modeling kernel could not complete the section study.";}
    }
public:
    const QString axis;
    const int id;
    int samples=0;
    QJsonObject report;
    QString error;
    Worker(const Assembly& a,const Build& b,const QString& direction,int scope)
        :source(a),model(b),axis(direction),id(scope){}
};

// Each marker is the midpoint of a slice, not its boundary. Side padding
// represents the two unsampled half intervals at the ends of the stock.
class AreaPlot final : public QWidget {
    QJsonArray rows;
    QString normal,placeholder;
    int selected=-1;
    double peak=0;
    QRectF plot() const {return QRectF(84,50,width()-119,height()-104);}
    double x(int index) const {return plot().left()+plot().width()*(index+.5)/rows.size();}
    double value(int index,const char* key) const {return rows.at(index).toObject()[key].toDouble();}
    void pick(double xpos){
        if(rows.isEmpty()||!onSelect)return;
        double t=(xpos-plot().left())/plot().width();
        onSelect(std::clamp(int(std::floor(t*rows.size())),0,int(rows.size())-1));
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton)pick(e->position().x());
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(e->buttons()&Qt::LeftButton)pick(e->position().x());
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const QColor muted("#516d80"),teal("#0f7c82"),navy("#153b56"),accent("#b45024");
        p.setPen(QColor("#c8d7e1"));p.setBrush(Qt::white);
        p.drawRoundedRect(rect().adjusted(0,0,-1,-1),5,5);
        auto font=[&](int size,bool bold=false){
            QFont f=this->font();f.setPixelSize(size);f.setWeight(bold?QFont::DemiBold:QFont::Normal);p.setFont(f);
        };
        if(rows.isEmpty()){
            p.setPen(muted);p.drawText(rect(),Qt::AlignCenter,placeholder);
            return;
        }
        const int n=int(rows.size());
        const auto bounds=plot();
        const double left=bounds.left(),right=bounds.right(),top=bounds.top(),base=bounds.bottom();
        font(14,true);p.setPen(navy);p.drawText(16,25,"Section area   /   mm²");
        if(selected>=0){
            p.setPen(accent);
            p.drawText(QRect(176,6,width()-194,28),Qt::AlignRight|Qt::AlignVCenter,
                QString("Sample %1     ·     %2 = %3 mm     ·     %4 mm²")
                    .arg(selected+1).arg(normal,number(value(selected,"offsetMm")),number(value(selected,"areaMm2"))));
        }
        const double maxY=peak>0?peak:1;
        font(11);
        for(int j=0;j<=4;++j){
            const auto y=base-(base-top)*j/4;
            p.setPen(QColor(j?"#dce7ef":"#b9ccdb"));
            p.drawLine(QPointF(left,y),QPointF(right,y));
            p.setPen(muted);
            p.drawText(QRectF(3,y-10,left-12,20),Qt::AlignRight|Qt::AlignVCenter,number(maxY*j/4,5));
        }
        const int ticks=std::min(n-1,std::max(1,int(bounds.width()/90)));
        for(int j=0;j<=ticks;++j){
            const int i=qRound(double(n-1)*j/ticks);
            p.setPen(QPen(QColor("#dce7ef"),1,Qt::DashLine));
            p.drawLine(QPointF(x(i),top),QPointF(x(i),base));
            p.setPen(muted);
            p.drawText(QRectF(x(i)-40,base+5,80,18),Qt::AlignCenter,number(value(i,"offsetMm"),6));
        }
        font(12,true);p.setPen(navy);
        p.drawText(QRectF(left,base+25,right-left,22),Qt::AlignCenter,"World "+normal+"   /   mm");
        auto point=[&](int i){return QPointF(x(i),base-bounds.height()*value(i,"areaMm2")/maxY);};
        QPainterPath line(point(0));
        for(int i=1;i<n;++i)line.lineTo(point(i));
        QPainterPath fill=line;
        fill.lineTo(x(n-1),base);fill.lineTo(x(0),base);fill.closeSubpath();
        QLinearGradient wash(0,top,0,base);
        wash.setColorAt(0,QColor(11,136,140,51));wash.setColorAt(1,QColor(11,136,140,5));
        p.fillPath(fill,wash);
        p.setPen(QPen(teal,2));p.setBrush(Qt::NoBrush);p.drawPath(line);
        const double radius=std::clamp(bounds.width()/n*.27,2.,4.);
        p.setBrush(teal);p.setPen(QPen(Qt::white,1.2));
        for(int i=0;i<n;++i)p.drawEllipse(point(i),radius,radius);
        if(selected>=0){
            p.setPen(QPen(accent,1.4,Qt::DashLine));
            p.drawLine(QPointF(x(selected),top-7),QPointF(x(selected),base+4));
            p.setPen(QPen(Qt::white,2));p.setBrush(accent);
            p.drawEllipse(point(selected),6.,6.);
        }
    }
public:
    std::function<void(int)> onSelect;
    explicit AreaPlot(const QString& axis):normal(axis){
        setMinimumSize(520,215);setCursor(Qt::CrossCursor);
        setToolTip("Click or drag to choose a measured section. Lines only connect the sampled positions.");
    }
    void reset(const QString& reason){
        placeholder=reason;rows={};peak=0;selected=-1;update();
    }
    void assign(const QJsonArray& data){
        rows=data;peak=0;
        for(int i=0;i<int(rows.size());++i)peak=std::max(peak,value(i,"areaMm2"));
        update();
    }
    void select(int i){selected=i;update();}
    int current() const {return selected;}
};

class StudyDialog final : public QDialog {
    Worker worker;
    bool running=false;
    QJsonObject result;
    QJsonArray rows;
    AreaPlot* chart;
    QSpinBox* count=new QSpinBox;
    QPushButton *run=new QPushButton("Run study"),*csv=new QPushButton("Save CSV…"),
                *json=new QPushButton("Save JSON…"),*use=new QPushButton("Use section"),
                *small=new QPushButton("Minimum area"),*large=new QPushButton("Maximum area");
    QTableWidget* table=new QTableWidget;
    QLabel *status=label("","muted"),*detail=label("","stat");
    QList<QLabel*> readings;

    void clear(const QString& message){
        result={};rows={};chart->reset(message);table->setRowCount(0);
        for(auto button:{csv,json,use,small,large})button->setEnabled(false);
        for(auto cell:readings){cell->setText("—");cell->setToolTip({});}
        detail->clear();status->setText(message);status->setToolTip(message);
        status->setStyleSheet("color:#516d80");
    }
    void start(){
        if(running)return;
        running=true;
        clear("Computing solid sections…");
        count->setEnabled(false);run->setEnabled(false);run->setText("Computing…");
        worker.report={};worker.error.clear();worker.samples=count->value();
        worker.start();
    }
    void select(int i){
        if(running||i<0||i>=rows.size())return;
        table->setCurrentCell(i,0);
        table->scrollToItem(table->item(i,0),QAbstractItemView::EnsureVisible);
    }
    void selected(int i){
        use->setEnabled(false);
        if(running||i<0||i>=rows.size())return;
        chart->select(i);
        const auto row=rows.at(i).toObject();
        const bool occupied=!row["empty"].toBool();
        detail->setText(QString("%1 = %2 mm     /     %3").arg(worker.axis,number(row["offsetMm"].toDouble(),10),
            occupied?QString("%1 mm²").arg(number(row["areaMm2"].toDouble())):QString("No material")));
        use->setEnabled(occupied);
    }
    void ready(){
        worker.wait();running=false;
        count->setEnabled(true);run->setEnabled(true);run->setText("Run study");
        if(!worker.error.isEmpty()){
            clear("No study results");status->setText(worker.error);status->setToolTip(worker.error);
            status->setStyleSheet("color:#a63d22");return;
        }
        if(worker.samples!=count->value()){clear("Run the study with the new sample count.");return;}
        result=worker.report;rows=result["rows"].toArray();chart->assign(rows);
        auto set=[&](int i,QString text){
            readings[i]->setText(text);readings[i]->setToolTip(text);
        };
        set(0,QString("%1 / %2").arg(result["occupied"].toInt()).arg(worker.samples));
        set(1,number(result["stepMm"].toDouble())+" mm");
        set(2,number(result["estimatedVolumeMm3"].toDouble(),10)+" mm³");
        set(3,number(result["referenceVolumeMm3"].toDouble(),10)+" mm³");
        const auto error=result["volumeErrorPercent"].toDouble();
        set(4,(std::abs(error)<1.e-9?QString("0"):number(error,6))+" %");
        table->setRowCount(int(rows.size()));
        for(int i=0;i<rows.size();++i){
            const auto row=rows.at(i).toObject();
            int col=0;
            for(const auto key:{"sample","offsetMm","areaMm2","perimeterMm","regions","holes","iMinMm4","iMaxMm4"}){
                double value=row[key].toDouble();
                auto item=new QTableWidgetItem(number(value));
                item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                item->setToolTip(number(value,16));
                if(col==2)item->setForeground(QColor("#086c70"));
                if(row["empty"].toBool())item->setForeground(QColor("#768a9a"));
                table->setItem(i,col++,item);
            }
        }
        small->setEnabled(result["minOccupiedSample"].isDouble());
        large->setEnabled(result["maxAreaSample"].isDouble());
        csv->setEnabled(true);json->setEnabled(true);
        status->setText("Midpoint samples can miss thin features. Overlapping parts count separately.");
        status->setToolTip(status->text());
        select(result["minOccupiedSample"].toInt(1)-1);
    }
    void save(const QString& ext){
        if(running||result.isEmpty())return;
        QFileDialog dialog(this,"Save section study","Zerix-section-study."+ext,ext.toUpper()+" (*."+ext+")");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix(ext);
        if(dialog.exec()!=QDialog::Accepted||running||result.isEmpty())return;
        const auto path=dialog.selectedFiles().first();
        if(!path.endsWith("."+ext,Qt::CaseInsensitive)){
            QMessageBox::warning(this,"Section study","Choose a ."+ext+" filename.");return;
        }
        try{
            exportSectionStudy(result,path);
            status->setText("Saved "+path);status->setToolTip(path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Section study",QString::fromUtf8(e.what()));}
    }

public:
    StudyDialog(QWidget* parent,const Assembly& a,const Build& b,const QString& axis,int id)
        :QDialog(parent),worker(a,b,axis,id),chart(new AreaPlot(axis)){
        if(id<0||id>int(a.parts.size()))throw std::runtime_error("Choose a valid component.");
        setWindowTitle("Section study   /   Zerix");resize(1140,700);
        setStyleSheet(R"(
            #summary {background:white;border:1px solid #c8d7e1;border-radius:5px;}
            #caption {font-size:11px;font-weight:600;color:#476275;letter-spacing:1px;}
            #value {color:#153b56;font-weight:600;}
            QTableWidget {border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}
            QTableWidget::item {padding:3px 8px;}
            QTableWidget::item:selected {background:#d1e8f1;color:#113e56;}
            QHeaderView::section {border:none;background:#203d54;color:white;padding:7px 3px;}
        )");
        auto root=new QVBoxLayout(this);root->setContentsMargins(18,14,18,14);root->setSpacing(11);
        auto toolbar=new QHBoxLayout;root->addLayout(toolbar);
        toolbar->addWidget(label("Section study","heading"));toolbar->addSpacing(10);
        auto title=label("World "+axis+"     /     "+(id?QString("%1  ").arg(id,2,10,QChar('0'))+a.parts[id-1].name:
                                                    QString("All components")),"muted");
        title->setToolTip(title->text());title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        toolbar->addWidget(title,1);toolbar->addWidget(label("SAMPLES","caption"));
        count->setRange(2,61);count->setValue(16);count->setMinimumWidth(75);
        count->setAccessibleName("Number of section planes");
        toolbar->addWidget(count);toolbar->addWidget(run);
        auto data=new QHBoxLayout;root->addLayout(data,5);data->setSpacing(12);
        data->addWidget(chart,1);
        auto summary=new QFrame;summary->setObjectName("summary");summary->setMinimumWidth(312);
        auto grid=new QGridLayout(summary);grid->setContentsMargins(14,12,14,12);grid->setHorizontalSpacing(14);
        grid->addWidget(label("VOLUME CHECK","caption"),0,0,1,2);
        for(auto key:{"Occupied planes","Slice thickness","Midpoint estimate","Solid volume","Relative error"}){
            auto value=label("—","value");value->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);readings.append(value);
            grid->addWidget(label(key,"muted"),int(readings.size()),0);
            grid->addWidget(value,int(readings.size()),1);
        }
        readings.last()->setStyleSheet("color:#116e71");
        grid->addWidget(small,6,0);grid->addWidget(large,6,1);
        small->setToolTip("Select the smallest nonempty section.");
        large->setToolTip("Select the largest section.");
        data->addWidget(summary);
        table->setColumnCount(8);
        table->setHorizontalHeaderLabels({"#","Offset / mm","Area / mm²","Perimeter / mm","Regions","Holes","I min / mm⁴","I max / mm⁴"});
        table->setMinimumHeight(140);table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(28);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->horizontalHeader()->setMinimumSectionSize(50);
        for(int col:{0,4,5}){
            table->horizontalHeader()->setSectionResizeMode(col,QHeaderView::Fixed);
            table->setColumnWidth(col,col==0?50:84);
        }
        table->setShowGrid(false);table->setAlternatingRowColors(true);
        root->addWidget(table,6);
        root->addWidget(status);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto footer=new QHBoxLayout;root->addLayout(footer);
        auto close=new QPushButton("Close");
        footer->addWidget(csv);footer->addWidget(json);footer->addStretch();
        footer->addWidget(detail);footer->addStretch();footer->addWidget(close);footer->addWidget(use);
        use->setObjectName("primary");
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(&worker,&QThread::finished,this,[this]{ready();},Qt::QueuedConnection);
        connect(run,&QPushButton::clicked,this,[this]{start();});
        connect(count,&QSpinBox::valueChanged,this,[this]{clear("Run the study with the new sample count.");});
        connect(table,&QTableWidget::currentCellChanged,this,[this](int i){selected(i);});
        connect(table,&QTableWidget::cellDoubleClicked,this,[this]{use->click();});
        chart->onSelect=[this](int i){select(i);};
        connect(small,&QPushButton::clicked,this,[this]{select(result["minOccupiedSample"].toInt()-1);});
        connect(large,&QPushButton::clicked,this,[this]{select(result["maxAreaSample"].toInt()-1);});
        connect(csv,&QPushButton::clicked,this,[this]{save("csv");});
        connect(json,&QPushButton::clicked,this,[this]{save("json");});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(use,&QPushButton::clicked,this,&QDialog::accept);
        start();
    }
    ~StudyDialog() override {worker.wait();}
    std::optional<double> selection() const {
        if(QDialog::result()!=QDialog::Accepted||running||!use->isEnabled()||table->currentRow()<0)return {};
        return rows.at(table->currentRow()).toObject()["offsetMm"].toDouble();
    }
    void check(const QString& screenshot){
        auto verify=[](bool pass){if(!pass)throw std::runtime_error("Section study dialog check failed.");};
        show();qApp->processEvents();worker.wait();qApp->processEvents();
        verify(!running&&rows.size()==16&&csv->isEnabled()&&json->isEnabled());
        verify(result["occupied"].toInt()==16&&std::abs(result["volumeErrorPercent"].toDouble())<1.e-5);
        large->click();verify(chart->current()<11);
        small->click();verify(chart->current()>=11);
        chart->onSelect(11);verify(table->currentRow()==11&&use->isEnabled());
        table->scrollToItem(table->item(11,0),QAbstractItemView::PositionAtCenter);
        table->setFocus();qApp->processEvents();
        if(!grab().save(screenshot))throw std::runtime_error("Could not save section study image.");
        use->click();verify(selection()&&std::abs(*selection()-11.5)<1.e-6);
    }
};
}

std::optional<double> chooseSectionSample(QWidget* parent,const Assembly& a,const Build& b,
                                          const QString& axis,int id,const QString& screenshot){
    StudyDialog d(parent,a,b,axis,id);
    if(screenshot.isEmpty())d.exec();
    else d.check(screenshot);
    return d.selection();
}
}
