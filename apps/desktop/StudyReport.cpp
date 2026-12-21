#include "StudyReport.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
struct Sample {
    double value, gap, overlap;
    QString state;
};

QString display(double v,int digits=6) {
    return QString::number(v==0?0:v,'g',digits);
}

QColor stateColor(const QString& state) {
    if(state=="Interference")return QColor("#b2411d");
    if(state=="Contact")return QColor("#875b0b");
    return QColor("#087268");
}

QLabel* label(const QString& name,const QString& style) {
    auto l=new QLabel(name);
    l->setTextFormat(Qt::PlainText);l->setObjectName(style);
    return l;
}

// Samples are equally spaced in travel. Both tracks share a horizontal axis,
// but never a vertical scale or unit. Dots denote evaluated poses only.
class TravelChart final : public QWidget {
    const std::vector<Sample> samples;
    const QString unit;
    double gapMax=0,volumeMax=0;
    int current=0;
    static constexpr int x0=78,margin=36;
    double span() const {return width()-x0-margin;}
    double x(int index) const {return x0+span()*index/(samples.size()-1);}
    void pick(double xpos) {
        const double t=std::clamp((xpos-x0)/span(),0.,1.);
        if(onSelect)onSelect(int(std::lround(t*(samples.size()-1))));
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton)pick(e->position().x());
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(e->buttons()&Qt::LeftButton)pick(e->position().x());
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor("#c9d8e3"));p.setBrush(Qt::white);
        p.drawRoundedRect(rect().adjusted(0,0,-1,-1),6,6);
        const int n=int(samples.size()),bands=std::min(n-1,4);
        const double h=(height()-60.)*.5;
        auto font=[&](int size,bool bold=false) {
            auto f=this->font();f.setPixelSize(size);
            f.setWeight(bold?QFont::DemiBold:QFont::Normal);p.setFont(f);
        };
        auto track=[&](bool gap) {
            const QColor tone(gap?"#13767c":"#c15b28");
            const double peak=gap?gapMax:volumeMax;
            const double top=(gap?0.:h)+48.,base=(gap?h:2*h)-9.;
            auto measure=[gap](const Sample& s){return gap?s.gap:s.overlap;};
            font(13,true);p.setPen(tone);
            p.drawText(16,int(top)-20,gap?"Gap   /   mm":"Overlap   /   mm³");
            p.drawText(QRectF(170,top-39,width()-188,28),Qt::AlignVCenter|Qt::AlignRight,
                       display(measure(samples[current]),8));
            font(11);
            for(int j=0;j<=2;++j) {
                double y=base-(base-top)*j*.5;
                p.setPen(QColor(j?"#dce7ef":"#b9ccdb"));
                p.drawLine(QPointF(x0,y),QPointF(x0+span(),y));
                if(j==0||peak>0){
                    p.setPen(QColor("#536e83"));
                    p.drawText(QRectF(3,y-10,x0-12,20),Qt::AlignVCenter|Qt::AlignRight,
                               display(peak*(.5*j),4));
                }
            }
            p.setPen(QPen(QColor("#dce7ef"),1,Qt::DashLine));
            for(int j=0;j<=bands;++j) {
                double xc=x(j*(n-1)/bands);
                p.drawLine(QPointF(xc,top),QPointF(xc,base));
            }
            p.setPen(QPen(QColor("#204b67"),1.4,Qt::DashLine));
            p.drawLine(QPointF(x(current),top-4),QPointF(x(current),base+5));
            const double r=std::clamp(span()/(n-1)*.31,1.8,3.8);
            for(int i=0;i<n;++i) {
                auto sample=QPointF(x(i),base-(peak>0?measure(samples[i])/peak:0)*(base-top));
                QColor fill=tone;fill.setAlpha(63);
                p.setPen(QPen(fill,2));p.drawLine(QPointF(x(i),base),sample);
                p.setPen(QPen(tone,1.4));p.setBrush(tone);
                p.drawEllipse(sample,r,r);
                if(i==current) {
                    p.setPen(QPen(QColor("#15374d"),2));p.setBrush(Qt::white);
                    p.drawEllipse(sample,5.5,5.5);
                    p.setPen(Qt::NoPen);p.setBrush(tone);p.drawEllipse(sample,3.,3.);
                }
            }
        };
        track(true);track(false);
        font(11);p.setPen(QColor("#536e83"));
        for(int j=0;j<=bands;++j) {
            const int i=j*(n-1)/bands;
            p.drawText(QRectF(x(i)-35,2*h+3,70,19),Qt::AlignCenter,display(samples[i].value,4));
        }
        font(12,true);p.setPen(QColor("#234863"));
        p.drawText(QRectF(12,2*h+25,width()-24,24),Qt::AlignCenter,
                   QString("Position   %1 %2     /     Sample %3 of %4")
                       .arg(display(samples[current].value,8),unit).arg(current+1).arg(n));
    }
public:
    std::function<void(int)> onSelect;
    TravelChart(const std::vector<Sample>& s,const QString& u):samples(s),unit(u) {
        for(const auto& row:s){
            gapMax=std::max(row.gap,gapMax);
            volumeMax=std::max(row.overlap,volumeMax);
        }
        setMinimumSize(400,300);
        setCursor(Qt::CrossCursor);
        setToolTip("Click or drag to select the nearest sampled position.");
    }
    void select(int i){current=i;update();}
};

void writeCsv(const QString& file,const QJsonObject& report,const std::vector<Sample>& samples) {
    auto id=[&](const char* key){return QByteArray::number(report[key].toInt());};
    QByteArray csv="\xef\xbb\xbf" "Joint ID,Moving ID,Reference ID,Sample,Position ";
    csv+=report["unit"].toString().toUtf8()+",State,Gap mm,Overlap mm3\r\n";
    const auto prefix=id("joint")+","+id("moving")+","+id("fixed")+",";
    int index=0;
    for(const auto& s:samples){
        csv+=prefix+QByteArray::number(++index)+","+QByteArray::number(s.value,'g',17)+","
            +s.state.toUtf8()+","+QByteArray::number(s.gap,'g',17)+","+QByteArray::number(s.overlap,'g',17)+"\r\n";
    }
    QSaveFile out(file);
    if(!out.open(QIODevice::WriteOnly)||out.write(csv)!=csv.size()||!out.commit())
        throw std::runtime_error("Unable to save the study. Check the destination folder.");
}
}

int showStudyReport(QWidget* parent,const Assembly& data,const QJsonObject& report,const QString& screenshot) {
    const auto rows=report["rows"].toArray();
    const int count=report["samples"].toInt();
    const auto unit=report["unit"].toString();
    if(count<2||count>61||rows.size()!=count||(unit!="deg"&&unit!="mm"))
        throw std::runtime_error("Incomplete travel study.");
    std::vector<Sample> samples;
    int focus=0;
    for(auto raw:rows){
        auto row=raw.toObject();
        Sample s{row["value"].toDouble(),row["gapMm"].toDouble(),row["overlapMm3"].toDouble(),row["state"].toString()};
        if(!row["value"].isDouble()||!row["gapMm"].isDouble()||!row["overlapMm3"].isDouble()||
           (s.state!="Interference"&&s.state!="Contact"&&s.state!="Clearance"))
            throw std::runtime_error("Invalid travel sample.");
        samples.push_back(s);
        if(s.overlap>samples[focus].overlap||
            (s.overlap==samples[focus].overlap&&s.gap<samples[focus].gap))
            focus=int(samples.size())-1;
    }
    auto part=[&](const char* which){
        const auto id=report[which].toInt();
        return QString("%1  ").arg(id,2,10,QChar('0'))+data.parts.at(id-1).name;
    };
    QDialog d(parent);d.setWindowTitle("Travel study   /   "+part("moving")+"   ·   "+part("fixed")+"   /   Zerix");
    d.resize(1080,620);
    auto layout=new QVBoxLayout(&d);layout->setSpacing(10);layout->setContentsMargins(16,14,16,14);
    auto name=[&](const QString& s,const QString& role){
        auto l=label(s,role);
        l->setToolTip(s);l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        layout->addWidget(l);
    };
    name("Travel study     /     "+part("joint"),"heading");
    name("Moving    "+part("moving")+"         /         Reference    "+part("fixed"),"muted");
    auto stats=new QHBoxLayout;layout->addLayout(stats);
    auto metric=[&](const QString& caption,const QString& value,bool warn=false){
        auto box=label(caption+"     "+value,warn?"error":"note");
        box->setAlignment(Qt::AlignCenter);stats->addWidget(box,1);
    };
    const int hits=report["interferences"].toInt();
    metric("Interference",QString("%1 / %2").arg(hits).arg(count),hits>0);
    metric("Contact",QString::number(report["contacts"].toInt()));
    metric("Min. gap",display(report["minGapMm"].toDouble())+" mm");
    metric("Peak overlap",display(report["maxOverlapMm3"].toDouble())+" mm³",hits>0);
    auto content=new QHBoxLayout;layout->addLayout(content,1);content->setSpacing(12);
    auto chart=new TravelChart(samples,unit);content->addWidget(chart,11);
    auto table=new QTableWidget(count,5);content->addWidget(table,10);
    table->setMinimumWidth(435);
    table->setHorizontalHeaderLabels({"#","Travel / "+unit,"State","Gap / mm","Overlap / mm³"});
    table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(30);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for(int col:{0,2,4}){
        table->horizontalHeader()->setSectionResizeMode(col,QHeaderView::Interactive);
        table->setColumnWidth(col,col==0?36:col==2?112:126);
    }
    table->setShowGrid(false);table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#eff5f9;}"
        "QTableWidget::item{padding:3px;} QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
        "QHeaderView::section{border:none;background:#203d54;color:white;padding:7px 2px;}");
    for(int i=0;i<count;++i){
        auto& s=samples[i];
        QStringList values{QString::number(i+1),display(s.value),s.state,display(s.gap),display(s.overlap)};
        for(int j=0;j<5;++j){
            auto item=new QTableWidgetItem(values[j]);table->setItem(i,j,item);
            if(j==2)item->setForeground(stateColor(s.state));
            else item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            if(j==1||j>=3)item->setToolTip(display(j==1?s.value:j==3?s.gap:s.overlap,15));
        }
    }
    auto hint=label("Only sampled positions were checked. Collisions may occur between samples.","muted");
    layout->addWidget(hint);
    auto actions=new QHBoxLayout;layout->addLayout(actions);
    auto button=[&](QString text){auto b=new QPushButton(text);actions->addWidget(b);return b;};
    auto save=button("Save CSV…");actions->addStretch();
    auto status=label("","stat");actions->addWidget(status);actions->addStretch();
    auto cancel=button("Close"),use=button("Use position");use->setDefault(true);use->setObjectName("primary");
    use->setToolTip("Preview this sample. Choose Apply in the editor to keep the change.");
    chart->onSelect=[table](int i){table->setCurrentCell(i,0);};
    QObject::connect(table,&QTableWidget::currentCellChanged,&d,[&](int i){
        if(i<0||i>=count)return;
        chart->select(i);
        const auto& s=samples[i];
        status->setText(s.state+"    /    "+display(s.value,8)+" "+unit);
        status->setStyleSheet("color:"+stateColor(s.state).name()+";");
    });
    QObject::connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(use,&QPushButton::clicked,&d,&QDialog::accept);
    QObject::connect(table,&QTableWidget::cellDoubleClicked,&d,&QDialog::accept);
    QObject::connect(save,&QPushButton::clicked,&d,[&]{
        auto path=QFileDialog::getSaveFileName(&d,"Export sampled positions","Zerix-travel.csv","CSV (*.csv)");
        if(path.isEmpty())return;
        if(!path.endsWith(".csv",Qt::CaseInsensitive)){
            QMessageBox::warning(&d,"Travel study","Use a .csv filename.");return;
        }
        try{writeCsv(path,report,samples);save->setText("Saved   /   CSV…");save->setToolTip(path);}
        catch(const std::exception& e){QMessageBox::warning(&d,"Travel study",e.what());}
    });
    table->setCurrentCell(focus,0);
    if(!screenshot.isEmpty()){
        d.show();QApplication::processEvents();
        table->scrollToItem(table->item(focus,0),QAbstractItemView::PositionAtCenter);
        if(!d.grab().save(screenshot))throw std::runtime_error("Could not save travel report image.");
        return -1;
    }
    return d.exec()==QDialog::Accepted?table->currentRow():-1;
}
}
