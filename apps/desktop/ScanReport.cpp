#include "ScanReport.h"
#include <QtWidgets>
#include <stdexcept>

namespace zx {
namespace {
QString cell(QString s){
    auto trimmed=s.trimmed();
    if(!trimmed.isEmpty()&&QString("=+-@").contains(trimmed.front()))s.prepend(QChar(39));
    return QString("\"")+s.replace("\"","\"\"")+"\"";
}
QString number(QJsonValue v,int digits=6){
    return v.isDouble()?QString::number(v.toDouble(),'f',digits):QString{};
}
QString part(const Assembly& a,int id){
    return QString("%1   %2").arg(id,2,10,QChar('0')).arg(a.parts.at(id-1).name);
}
QLabel* label(QString s,QString role){
    auto l=new QLabel(s);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
}
void writeScanCsv(const Assembly& data,const QJsonObject& report,const QString& path){
    QByteArray csv="\xef\xbb\xbf" "ID A,Component A,ID B,Component B,State,Gap mm,Overlap mm3,Threshold mm,Complete,Error\r\n";
    for(auto entry:report["findings"].toArray()){
        auto r=entry.toObject();
        int a=r["a"].toInt(),b=r["b"].toInt();
        QStringList values{QString::number(a),cell(data.parts.at(a-1).name),QString::number(b),
            cell(data.parts.at(b-1).name),r["state"].toString(),number(r["gapMm"],9),number(r["overlapMm3"],9),
            number(report["clearanceMm"]),report["complete"].toBool()?"yes":"no",cell(r["error"].toString())};
        csv+=values.join(',').toUtf8()+"\r\n";
    }
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)||f.write(csv)!=csv.size()||!f.commit())
        throw std::runtime_error("Could not save the comparison report.");
}
QJsonObject showScan(QWidget* parent,const Assembly& data,const QJsonObject& report,const QString& screenshot){
    QDialog d(parent);d.setWindowTitle("Assembly scan   /   Zerix");d.resize(940,630);
    auto layout=new QVBoxLayout(&d);layout->setSpacing(10);layout->setContentsMargins(18,16,18,16);
    layout->addWidget(label(data.title,"heading"));
    auto get=[&](QString key){return report[key].toInt();};
    auto summary=QString("%1 pairs    /    %2 solid checks    /    %3 excluded by bounds    /    Clearance limit %4 mm")
                     .arg(get("pairs")).arg(get("checked")).arg(get("skipped")).arg(number(report["clearanceMm"],4));
    layout->addWidget(label(summary,"muted"));
    auto top=new QHBoxLayout;layout->addLayout(top);
    for(const auto& item:QStringList{"interferences","contacts","near","errors"}){
        auto count=get(item);
        auto title=item=="near"?QString("NEAR"):count==1?item.chopped(1).toUpper():item.toUpper();
        auto box=label(QString::number(count)+"    "+title,
                       count&&(item=="interferences"||item=="errors")?"error":"note");
        box->setAlignment(Qt::AlignCenter);top->addWidget(box,1);
    }
    if(!report["complete"].toBool())
        layout->addWidget(label("Incomplete scan. Check the errors before evaluating the assembly.","error"));
    auto findings=report["findings"].toArray();
    auto table=new QTableWidget(int(findings.size()),5);
    table->setHorizontalHeaderLabels({"State","Component A","Component B","Gap   /   mm","Overlap   /   mm³"});
    table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(30);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for(int col:{0,3,4}){table->horizontalHeader()->setSectionResizeMode(col,QHeaderView::Interactive);
        table->setColumnWidth(col,col==0?130:146);}
    table->setShowGrid(false);table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setStyleSheet("QTableWidget{border:1px solid #c8d7e1;alternate-background-color:#f1f6fa;}"
        "QTableWidget::item{padding:4px;} QTableWidget::item:selected{background:#d1e8f1;color:#113e56;}"
        "QHeaderView::section{border:none;background:#203d54;color:#ffffff;padding:7px;}");
    for(int i=0;i<findings.size();++i){
        auto r=findings.at(i).toObject();auto state=r["state"].toString();
        QStringList values{state,part(data,r["a"].toInt()),part(data,r["b"].toInt()),
                           number(r["gapMm"]),number(r["overlapMm3"],7)};
        for(int j=0;j<5;++j){
            auto item=new QTableWidgetItem(values[j]);table->setItem(i,j,item);
            if(j>=3)item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            if(!j)item->setForeground(QColor(state=="Near"?"#9e620b":state=="Contact"?"#147569":"#b64419"));
            item->setToolTip(r["error"].toString(values[j]));
        }
    }
    layout->addWidget(table,1);
    auto details=label("","muted");details->setWordWrap(true);layout->addWidget(details);
    auto actions=new QHBoxLayout;layout->addLayout(actions);
    auto add=[&](QString s){auto button=new QPushButton(s);actions->addWidget(button);return button;};
    auto save=add("Save CSV…");actions->addStretch();
    auto close=add("Close"),inspect=add("Inspect pair");inspect->setObjectName("primary");inspect->setDefault(true);
    inspect->setEnabled(!findings.isEmpty());save->setEnabled(!findings.isEmpty());
    QObject::connect(close,&QPushButton::clicked,&d,&QDialog::reject);
    QObject::connect(inspect,&QPushButton::clicked,&d,&QDialog::accept);
    QObject::connect(table,&QTableWidget::cellDoubleClicked,&d,&QDialog::accept);
    QObject::connect(table,&QTableWidget::currentCellChanged,&d,[&](int i){
        details->setText(findings.at(i).toObject()["error"].toString(
            "Double-click a row to compare both components. The table covers the applied design at rest."));
    });
    QObject::connect(save,&QPushButton::clicked,&d,[&]{
        auto p=QFileDialog::getSaveFileName(&d,"Save all findings","Zerix-inspection.csv","CSV (*.csv)");
        if(p.isEmpty())return;
        if(!p.endsWith(".csv",Qt::CaseInsensitive)){
            QMessageBox::warning(&d,"Save report","Use a .csv filename.");return;}
        try{writeScanCsv(data,report,p);details->setText("Saved "+p);}
        catch(const std::exception& e){QMessageBox::warning(&d,"Save report",e.what());}
    });
    if(!findings.isEmpty())table->setCurrentCell(0,0);
    else details->setText("No contact, interference or gap within the selected threshold.");
    if(!screenshot.isEmpty()){
        d.show();QApplication::processEvents();
        if(!d.grab().save(screenshot))throw std::runtime_error("Cannot save the scan image.");
        return {};
    }
    if(d.exec()!=QDialog::Accepted||table->currentRow()<0)return {};
    return findings.at(table->currentRow()).toObject();
}
}
