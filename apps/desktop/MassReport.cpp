#include "MassReport.h"
#include <QtWidgets>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
QLabel* text(const QString& value,const QString& role={}){
    auto l=new QLabel(value);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(role);
    return l;
}
QString number(double n,int decimals=3){
    if(std::abs(n)>=1.e8||(n!=0&&std::abs(n)<std::pow(.1,decimals)))
        return QString::number(n,'e',4);
    return QLocale(QLocale::English).toString(n,'f',decimals);
}
QLabel* reading(double n,int precision,const QString& role){
    auto l=text(number(n,precision),role);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setToolTip(QString::number(n,'g',15));
    return l;
}
QIcon marker(unsigned rgb){
    QPixmap icon(16,16);icon.fill(Qt::transparent);
    QPainter p(&icon);p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor::fromRgb(rgb));p.setPen(QColor(0,0,0,50));
    p.drawRoundedRect(1,1,13,13,3,3);p.end();
    return QIcon(icon);
}
class ShareBar final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& idx) const override {
        QStyledItemDelegate::paint(painter,option,idx);
        const auto width=option.rect.width()-option.fontMetrics.horizontalAdvance("100.00%")-28;
        if(width<14)return;
        painter->save();
        painter->setClipRect(option.rect);
        QRectF bar(option.rect.left()+9,option.rect.center().y()-3,width,6);
        painter->fillRect(bar,QColor("#dce8f0"));
        bar.setWidth(width*idx.data(Qt::UserRole).toDouble());
        painter->fillRect(bar,QColor("#238199"));
        painter->restore();
    }
};
}

void showMassReport(QWidget* parent,const Assembly& data,const QJsonObject& report,const QString& screenshot){
    const auto rows=report.value("parts").toArray();
    const double mass=report.value("massG").toDouble();
    const auto center=report.value("centerMm").toArray();
    const auto matrix=report.value("inertiaGmm2").toArray();
    const auto principal=report.value("principalGmm2").toArray();
    if(!(mass>0)||rows.size()!=int(data.parts.size())||center.size()!=3||matrix.size()!=3||principal.size()!=3)
        throw std::runtime_error("Incomplete mass properties report.");
    QDialog d(parent);d.setWindowTitle("Mass properties   /   Zerix");d.resize(950,670);
    d.setStyleSheet(R"(
        #measurements {background:white;border:1px solid #c8d7e1;border-radius:5px;}
        #metric {font-size:20px;font-weight:600;color:#163b54;}
        #axis {font-size:11px;font-weight:600;color:#567185;letter-spacing:1px;}
        #tensor {padding:5px 9px;background:#f0f5f9;color:#344f65;}
        #diagonal {padding:5px 9px;background:#dceef2;color:#11677a;font-weight:600;}
        QTableWidget {border:1px solid #c8d7e1;alternate-background-color:#f1f6fa;}
        QTableWidget::item {padding:4px;}
        QTableWidget::item:selected {background:#d1e8f1;color:#113e56;}
        QHeaderView::section {border:none;background:#203d54;color:#ffffff;padding:7px;}
    )");
    auto root=new QVBoxLayout(&d);root->setContentsMargins(18,16,18,14);root->setSpacing(10);
    auto top=new QHBoxLayout;root->addLayout(top);
    top->addWidget(text("Mass properties","heading"));
    auto title=text(data.title,"muted");title->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);title->setToolTip(data.title);
    top->addWidget(title,1);
    auto summary=new QFrame;summary->setObjectName("measurements");root->addWidget(summary);
    auto values=new QGridLayout(summary);values->setContentsMargins(14,12,14,12);
    auto metric=[&](int i,QString label,double n,int decimals){
        values->addWidget(text(label,"axis"),0,i);
        values->addWidget(reading(n,decimals,"metric"),1,i);
        values->setColumnStretch(i,1);
    };
    metric(0,"TOTAL MASS   /   g",mass,3);
    metric(1,"VOLUME   /   mm³",report["volumeMm3"].toDouble(),2);
    QStringList axes{"X","Y","Z"};
    for(int i=0;i<3;++i)metric(2+i,"CENTER   "+axes[i]+"   /   mm",center[i].toDouble(),3);
    auto inertia=new QGridLayout;inertia->setHorizontalSpacing(5);inertia->setVerticalSpacing(3);
    root->addLayout(inertia);
    inertia->addWidget(text("INERTIA AT CENTER OF MASS   /   g·mm²","section"),0,0,1,4);
    inertia->addWidget(text("PRINCIPAL MOMENTS   /   g·mm²","section"),0,5,1,2);
    inertia->setColumnMinimumWidth(4,18);
    for(int i=0;i<3;++i){
        auto column=text(axes[i],"axis");column->setAlignment(Qt::AlignCenter);
        inertia->addWidget(column,1,1+i);inertia->setColumnStretch(i+1,1);
        inertia->addWidget(text(axes[i]+"  ","axis"),2+i,0);
        const auto line=matrix[i].toArray();
        if(line.size()!=3)throw std::runtime_error("Incomplete inertia tensor.");
        for(int j=0;j<3;++j){
            auto l=reading(line[j].toDouble(),3,i==j?"diagonal":"tensor");
            l->setAlignment(Qt::AlignVCenter|Qt::AlignRight);
            inertia->addWidget(l,2+i,1+j);
        }
        inertia->addWidget(text(QString("I%1").arg(i+1),"axis"),2+i,5);
        auto m=reading(principal[i].toDouble(),3,"tensor");m->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        inertia->addWidget(m,2+i,6);
    }
    inertia->addWidget(text("Smallest to largest","muted"),1,5,1,2);
    auto byPart=new QHBoxLayout;root->addLayout(byPart);
    byPart->addWidget(text(QString("COMPONENTS   /   %1").arg(rows.size()),"section"));
    byPart->addStretch();
    byPart->addWidget(text("Centers and tensor axes use the world frame.","muted"));
    auto table=new QTableWidget(int(rows.size()),6);root->addWidget(table,1);
    table->setHorizontalHeaderLabels({"Component","Mass   /   g","Share","X   /   mm","Y   /   mm","Z   /   mm"});
    table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(29);
    table->setAlternatingRowColors(true);table->setShowGrid(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    for(int col:{1,3,4,5})table->setColumnWidth(col,115);
    table->setColumnWidth(2,175);table->setItemDelegateForColumn(2,new ShareBar(table));
    for(int i=0;i<rows.size();++i){
        const auto part=rows.at(i).toObject();const auto centroid=part["centerMm"].toArray();
        int id=part["id"].toInt();
        if(id<1||id>int(data.parts.size())||centroid.size()!=3)
            throw std::runtime_error("Invalid mass properties row.");
        const auto& c=data.parts.at(id-1);
        auto name=new QTableWidgetItem(marker(c.rgb),QString("%1   %2").arg(id,2,10,QChar('0')).arg(c.name));
        name->setToolTip(c.name);table->setItem(i,0,name);
        auto set=[&](int col,double n){
            auto item=new QTableWidgetItem(col==2?QString::number(100*n,'f',2)+"%":number(n));
            item->setData(Qt::UserRole,n);item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            item->setToolTip(QString::number(col==2?n*100:n,'g',15)+(col==2?"%":""));
            table->setItem(i,col,item);
        };
        auto grams=part["massG"].toDouble();
        set(1,grams);set(2,grams/mass);
        for(int k=0;k<3;++k)set(3+k,centroid[k].toDouble());
    }
    auto actions=new QHBoxLayout;root->addLayout(actions);
    auto status=text("Each solid counts separately, including overlaps.","muted");
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);actions->addWidget(status,1);
    auto close=new QPushButton("Close"),save=new QPushButton("Save JSON…");
    save->setObjectName("primary");close->setDefault(true);
    actions->addWidget(close);actions->addWidget(save);
    QObject::connect(close,&QPushButton::clicked,&d,&QDialog::accept);
    QObject::connect(save,&QPushButton::clicked,&d,[&]{
        QFileDialog dialog(&d,"Save mass properties","Zerix-mass.json","JSON (*.json)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix("json");
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        if(!path.endsWith(".json",Qt::CaseInsensitive)){
            QMessageBox::warning(&d,"Mass report","Use a .json filename.");return;
        }
        QSaveFile file(path);
        auto bytes=QJsonDocument(report).toJson();
        if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){
            QMessageBox::warning(&d,"Mass report","Could not save the report. Check the destination.");return;
        }
        status->setText("Saved "+path);status->setToolTip(path);
    });
    if(!screenshot.isEmpty()){
        d.show();QApplication::processEvents();
        if(!d.grab().save(screenshot))throw std::runtime_error("Cannot save the mass report image.");
    }else d.exec();
}
}
