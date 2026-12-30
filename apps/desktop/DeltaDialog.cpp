#include "DeltaDialog.h"
#include "Viewport.h"
#include "adapters/Exchange.h"
#include "adapters/Revision.h"
#include "adapters/SectionStudy.h"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
const QColor navy("#132e42"),ink("#18374c"),muted("#526e84"),aqua("#77e2d6"),warning("#b43629");
const std::array<QColor,3> tones{QColor("#13b897"),QColor("#f46353"),QColor("#91a9be")};
const QStringList regions{"Added","Removed","Common"};
const QStringList headings{"Face A → B","Value","A","B","Δ","Axis"};
const QStringList keys{"addedMm3","removedMm3","commonMm3"};
enum Mode{Overlay,Changes,Added,Removed,Common,Before,After};
QString number(double n,int decimals=2,bool sign=false){
    if(std::abs(n)<1e-10)n=0;
    QString value=(std::abs(n)>=1e8||(n!=0&&std::abs(n)<.5*std::pow(.1,decimals)))?
        QString::number(n,'g',5):QLocale(QLocale::English).toString(n,'f',decimals);
    return sign&&n>0?"+"+value:value;
}
QString volume(const QJsonObject& report,const QString& key){
    return number(report[key].toDouble(),2,key=="netMm3")+" mm³";
}
QString summary(const QJsonObject& report){
    const auto changes=report["changes"].toObject();
    return QString("%1 outside tolerance   /   %2 matched").arg(changes["outsideCount"].toInt()).arg(changes["matchedCount"].toInt());
}
QString unmatched(const QJsonObject& report){
    const auto changes=report["changes"].toObject();
    return QString("Unmatched faces    A   %1     B   %2").arg(changes["unmatchedBefore"].toInt()).arg(changes["unmatchedAfter"].toInt());
}
double magnitude(const QJsonObject& row){
    return std::max(std::abs(row["deltaMm"].toDouble()),row["offsetMm"].toDouble());
}
std::vector<QJsonObject> ranked(const QJsonObject& report,bool outsideOnly=false){
    std::vector<QJsonObject> rows;
    for(auto value:report["changes"].toObject()["rows"].toArray()){
        const auto row=value.toObject();
        if(!outsideOnly||row["outside"].toBool())rows.push_back(row);
    }
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return magnitude(a)>magnitude(b);});
    return rows;
}
bool flaggedCell(const QJsonObject& row,int column,const QJsonObject& report){
    if(!row["outside"].toBool())return false;
    const auto limit=report["toleranceMm"].toDouble()+report["changes"].toObject()["resolutionMm"].toDouble();
    if(column==4)return std::abs(row["deltaMm"].toDouble())>limit;
    if(column==5)return row["offsetMm"].toDouble()>limit;
    return column==0;
}
QStringList fields(const QJsonObject& row){
    const bool bore=row["type"]=="Cylinder";
    return {QString("%1 → %2").arg(row["beforeFace"].toInt()).arg(row["afterFace"].toInt()),
        bore?"Ø":"Plane",number(row["beforeMm"].toDouble(),3),number(row["afterMm"].toDouble(),3),
        number(row["deltaMm"].toDouble(),3,true),bore?number(row["offsetMm"].toDouble(),3):"—"};
}
std::array<Body,3> solids(const Delta& d){return {d.added,d.removed,d.common};}
void renderRegions(Viewport& view,const Delta& delta,int mode){
    Build b;
    std::vector<QColor> colors;
    const auto regions=solids(delta);
    for(int i=0;i<3;++i){
        if(!regions[i]||!(mode==Overlay||(mode==Changes&&i!=2)||mode==Added+i))continue;
        b.world.push_back(regions[i]);
        colors.insert(colors.end(),regions[i]->faces,tones[i]);
    }
    if(b.world.empty())throw std::runtime_error("There is no solid material in this view.");
    view.setGeometryData(b.world.size()==1?b.world.front():std::make_shared<Geometry>(merged(b)));
    view.setFaceColors(colors);
}
QLabel* text(QString value,QString role={}){
    auto label=new QLabel(value);label->setTextFormat(Qt::PlainText);label->setObjectName(role);
    return label;
}
}

QImage deltaSheet(const Delta& delta){
    const auto& r=delta.report;
    QImage page(1800,1120,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Cannot allocate the revision sheet.");
    page.fill(QColor("#e6edf3"));
    Viewport view;view.setGrid(false);view.setDimensions(false);
    QPainter p(&page);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto label=[&](int x,int y,int w,int h,QString value,int px,QColor color=ink,bool bold=false,bool right=false){
        QFont font=view.font();font.setPixelSize(px);font.setWeight(bold?QFont::DemiBold:QFont::Normal);
        p.setFont(font);p.setPen(color);
        p.drawText(QRect(x,y,w,h),Qt::AlignVCenter|Qt::TextSingleLine|(right?Qt::AlignRight:Qt::AlignLeft),
            p.fontMetrics().elidedText(value.simplified(),Qt::ElideRight,w));
    };
    p.fillRect(0,0,1800,122,navy);
    p.drawImage(QRect(28,23,76,76),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    label(116,14,147,90,"ZERIX",34,Qt::white,true);p.fillRect(261,24,2,73,QColor("#365768"));
    label(305,16,850,33,"INSPECTION    /    CAD SOLIDS",18,aqua,true);
    label(303,42,920,65,"Revision comparison",37,Qt::white,true);
    label(1170,15,592,34,"NET VOLUME    /    B − A",18,aqua,true,true);
    label(1170,42,592,65,volume(r,"netMm3"),37,Qt::white,true,true);
    auto shot=[&](int x,int y,int w,int h,int mode){
        view.resize(w,h);renderRegions(view,delta,mode);view.orient("Iso");
        p.drawImage(x,y,view.renderShots({{view.cameraPose(),view.size()}}).front());
    };
    p.fillRect(24,146,968,900,Qt::white);shot(24,146,968,674,Overlay);
    for(int i=0;i<3;++i){
        const int x=54+310*i;
        p.fillRect(x,846,19,19,tones[i]);label(x+32,834,247,42,regions[i],22,muted,true);
        label(x,876,295,49,volume(r,keys[i]),25,ink,true);
    }
    p.fillRect(54,936,908,2,QColor("#dde7ee"));
    for(int i=0;i<2;++i){
        const QString key=i?"after":"before";const int y=947+i*43;
        label(54,y,95,40,QString("%1   /   %2").arg(i?"B":"A").arg(r[key+"Id"].toInt()),20,muted,true);
        label(153,y,501,40,r[key+"Name"].toString(i?"Current":"Reference"),22,ink,true);
        label(665,y,296,40,volume(r,key+"Mm3"),21,ink,false,true);
    }
    p.fillRect(1012,146,764,344,Qt::white);
    if(delta.added||delta.removed)shot(1012,146,764,291,Changes);
    else label(1042,227,704,100,"No material change",34,ink,true);
    label(1042,437,339,49,"Changed material",22,ink,true);
    label(1381,437,365,49,volume(r,"changedMm3"),22,muted,false,true);
    p.fillRect(1012,510,764,536,Qt::white);
    label(1042,530,394,40,"LARGEST SHIFTS    /    mm",18,muted,true);
    label(1436,530,310,40,"± "+number(r["toleranceMm"].toDouble(),4)+" mm",20,ink,true,true);
    const auto rows=ranked(r);
    const std::array<int,7> edges{1042,1176,1263,1384,1505,1626,1746};
    for(int i=-1;i<std::min(7,int(rows.size()));++i){
        auto cells=i<0?headings:fields(rows[i]);const int y=574+47*(i+1);
        const bool outside=i>=0&&rows[i]["outside"].toBool();
        if(i%2==0)p.fillRect(1031,y,725,46,QColor("#edf4f8"));
        if(outside)p.fillRect(1023,y+8,5,30,tones[1]);
        for(int j=0;j<6;++j)label(edges[j],y,edges[j+1]-edges[j]-5,46,cells[j],i<0?17:19,
            i<0?muted:(flaggedCell(rows[i],j,r)?warning:ink),i<0||j==4,j>1);
    }
    label(1042,969,704,30,summary(r),20,ink,true);
    label(1042,1004,704,29,unmatched(r),19,muted);
    label(25,1062,1745,44,QString(r["frame"]=="local"?"Local":"World")+" coordinates. Matched values show diameter or plane position along the original normal. Axis is the lateral cylinder offset.",19,muted);
    p.end();return page;
}

namespace {
struct Busy {
    Busy(){QApplication::setOverrideCursor(Qt::WaitCursor);}
    ~Busy(){QApplication::restoreOverrideCursor();}
};
class Panel final:public QDialog{
    const Assembly& model;
    const Build& build;
    Assembly reference;
    Build baseline;
    Delta result;
    Viewport* view=new Viewport;
    QComboBox *before=new QComboBox,*after=new QComboBox,*mode=new QComboBox,*cut=new QComboBox;
    QSlider* position=new QSlider(Qt::Horizontal);
    QPushButton *save=new QPushButton("Export…"),*browse=new QPushButton("Open reference…");
    QDoubleSpinBox* tolerance=new QDoubleSpinBox;
    QTableWidget* table=new QTableWidget(0,6);
    QCheckBox* local=new QCheckBox("Local coordinates");
    QCheckBox* outside=new QCheckBox("Outside only");
    QLabel *filename=text("No reference loaded","muted"),*info=text("","muted"),*net=text("—"),
           *matches=text("","stat"),*leftovers=text("","muted"),*volumes=text("","muted");
    QLabel* metrics[3]{};
    std::vector<QJsonObject> rows;
    Body first()const{return (local->isChecked()?baseline.local:baseline.world).at(before->currentIndex());}
    Body second()const{return (local->isChecked()?build.local:build.world).at(after->currentIndex());}
    bool ready()const{return !result.report.isEmpty();}
    void message(const QString& value){
        info->setText(value);info->setToolTip(value);
    }
    void sourceColors(){
        const bool old=mode->currentIndex()==Before;
        auto body=old?first():second();
        auto changes=result.report["changes"].toObject();
        const auto missing=changes[old?"unmatchedBeforeIds":"unmatchedAfterIds"].toArray();
        std::vector<QColor> colors(body->faces,tones[2]);
        for(auto id:missing)colors.at(id.toInt()-1)=QColor("#e79d32");
        const auto index=table->currentRow();
        if(index>=0){
            int id=rows.at(index)[old?"beforeFace":"afterFace"].toInt();
            colors.at(id-1)=QColor("#1685eb");
        }
        view->setSelected(false);view->setFaceColors(colors);
    }
    void refresh(){
        const int index=mode->currentIndex();
        if(!ready()){view->setGeometryData(second());return;}
        try{
            if(index==Before||index==After){
                view->setGeometryData(index==Before?first():second());
                sourceColors();message("Pick a face to locate its match. Amber marks unmatched faces. Blue marks the selected pair.");
            }else{
                renderRegions(*view,result,index);
                message("Select a row to inspect its faces. Use Before and After to switch between the two solids.");
            }
        }catch(const std::exception& e){
            mode->setCurrentIndex(After);message(QString::fromUtf8(e.what()));
        }
    }
    void locate(int id){
        const int index=mode->currentIndex();
        if(!ready()||!id||(index!=Before&&index!=After)){
            view->setSelected(false);return;
        }
        outside->setChecked(false);
        for(int i=0;i<int(rows.size());++i){
            if(rows[i][index==Before?"beforeFace":"afterFace"].toInt()!=id)continue;
            table->selectRow(i);table->scrollToItem(table->item(i,0));sourceColors();
            message(QString("Face %1   /   Matched pair %2").arg(id).arg(fields(rows[i])[0]));return;
        }
        table->setCurrentCell(-1,-1);sourceColors();
        message(QString("Face %1 has no reliable planar or cylindrical match.").arg(id));
    }
    void populate(){
        QSignalBlocker silent(table);
        table->setCurrentCell(-1,-1);table->setRowCount(0);
        rows=ranked(result.report,outside->isChecked());
        table->setRowCount(int(rows.size()));
        for(int i=0;i<int(rows.size());++i){
            auto values=fields(rows[i]);const bool flagged=rows[i]["outside"].toBool();
            for(int j=0;j<values.size();++j){
                auto item=new QTableWidgetItem(values[j]);
                item->setTextAlignment(Qt::AlignVCenter|(j>=2?Qt::AlignRight:Qt::AlignCenter));
                if(flaggedCell(rows[i],j,result.report))item->setForeground(warning);
                item->setToolTip(values[j]+(flagged?"    /    Outside tolerance":"    /    Within tolerance"));
                table->setItem(i,j,item);
            }
        }
        matches->setText(ready()?summary(result.report):"Open a reference to compare the selected component.");
        leftovers->setText(ready()?unmatched(result.report):"");
        if(ready()&&mode->currentIndex()>=Before)sourceColors();
    }
    void compare(){
        result={};QString error;
        if(!baseline.world.empty()){
            try{
                Busy busy;
                result=compareBodies(first(),second(),tolerance->value());
                auto& r=result.report;
                r["frame"]=local->isChecked()?"local":"world";
                r["beforeId"]=before->currentIndex()+1;r["afterId"]=after->currentIndex()+1;
                r["beforeName"]=reference.parts.at(before->currentIndex()).name;
                r["afterName"]=model.parts.at(after->currentIndex()).name;
            }catch(const std::exception& e){result={};error=QString::fromUtf8(e.what());}
        }
        save->setEnabled(ready());mode->setEnabled(ready());before->setEnabled(!baseline.world.empty());
        outside->setEnabled(ready());
        const auto& r=result.report;
        const auto bodies=solids(result);
        auto items=static_cast<QStandardItemModel*>(mode->model());
        items->item(Changes)->setEnabled(result.added||result.removed);
        for(int i=0;i<3;++i){
            items->item(Added+i)->setEnabled(bool(bodies[i]));
            metrics[i]->setText(ready()?volume(r,keys[i]):"—");
        }
        {QSignalBlocker block(mode);mode->setCurrentIndex(ready()?Overlay:After);}
        net->setText(ready()?volume(r,"netMm3"):"—");
        volumes->setText(ready()?"A    "+volume(r,"beforeMm3")+"      →      B    "+volume(r,"afterMm3"):"");
        populate();refresh();
        if(!error.isEmpty()){
            matches->setText("Comparison unavailable");message(error);
        }else if(!ready())message("Choose a saved assembly, part or STEP solid. Ensure the two models share a coordinate system.");
        else if(r["relation"]=="separate")message("No common volume. Check alignment before interpreting these differences.");
        else if(r["relation"]=="equal")message("No solid volume was added or removed.");
    }
    void load(const QString& path){
        Busy busy;
        auto a=sectionSource(path);
        if(a.parts.empty())throw std::runtime_error("Choose a reference with at least one component.");
        auto b=rebuild(a);
        reference=std::move(a);baseline=std::move(b);
        filename->setText(QFileInfo(path).fileName());filename->setToolTip(path);
        {
            QSignalBlocker block(before);
            before->clear();
            for(int i=0;i<int(reference.parts.size());++i)
                before->addItem(QString("%1    /    ").arg(i+1,2,10,QChar('0'))+reference.parts[i].name);
            const int index=after->currentIndex();
            if(index<before->count())before->setCurrentIndex(index);
        }
        compare();
    }
    void publish(){
        if(!ready())return;
        const int region=mode->currentIndex()-Added;
        const Body body=region>=0&&region<3?solids(result)[region]:Body{};
        QString format="PNG sheet (*.png)";
        auto choices=format+";;CSV table (*.csv);;JSON report (*.json);;Full scene (*.glb)";
        if(body)choices+=";;"+regions[region]+" material (*.step *.stp)";
        auto path=QFileDialog::getSaveFileName(this,"Export comparison","revision",choices,&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("CSV")?".csv":format.startsWith("JSON")?".json":format.startsWith("PNG")?".png":format.startsWith("Full")?".glb":".step";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            Busy busy;
            const auto ext=QFileInfo(path).suffix().toLower();
            if(ext=="png"){
                QSaveFile file(path);
                if(!file.open(QIODevice::WriteOnly)||!deltaSheet(result).save(&file,"PNG")||!file.commit())
                    throw std::runtime_error("Cannot save the revision sheet.");
            }else if(ext=="glb")exportRevision(result,path);
            else if(body&&(ext=="step"||ext=="stp"))exportFile(path,*body);
            else exportDelta(result.report,path);
            message("Saved    "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Export comparison",QString::fromUtf8(e.what()));}
    }
    void canvas(QVBoxLayout* left){
        auto tools=new QHBoxLayout;tools->setContentsMargins(12,9,12,9);tools->setSpacing(6);
        mode->addItems({"Overlay","Changes only","Added","Removed","Common","Before","After"});
        mode->setAccessibleName("Comparison view");mode->setMinimumWidth(146);
        mode->setToolTip("Isolate added, removed or common material to export its STEP geometry.");
        tools->addWidget(mode);
        for(QString label:{"Iso","Top","Fit"}){
            auto button=new QPushButton(label);button->setAutoDefault(false);tools->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,label]{if(label=="Fit")view->fitAll();else view->orient(label);});
        }
        tools->addStretch();
        cut->addItems({"Full model","X section","Y section","Z section"});tools->addWidget(cut);
        position->setRange(1,99);position->setValue(50);position->setEnabled(false);
        position->setAccessibleName("Section position");position->setMaximumWidth(135);tools->addWidget(position);
        auto section=[this]{
            const int axis=cut->currentIndex()-1;position->setEnabled(axis>=0);
            view->setSection(axis,position->value()/100.,axis==1);
        };
        connect(cut,&QComboBox::currentIndexChanged,this,section);
        connect(position,&QSlider::valueChanged,this,section);
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{refresh();});
        left->addLayout(tools);left->addWidget(view,1);
        view->setGrid(false);view->setDimensions(false);
        view->onPick=[this](int id){locate(id);};
        auto grid=new QGridLayout;grid->setContentsMargins(19,12,19,20);grid->setHorizontalSpacing(12);
        for(int i=0;i<3;++i){
            auto color=new QWidget;color->setFixedSize(14,14);
            color->setStyleSheet("border-radius:3px;background:"+tones[i].name()+";");
            auto label=text(regions[i].toUpper(),"section");
            grid->addWidget(color,0,2*i);grid->addWidget(label,0,2*i+1);grid->setColumnStretch(2*i+1,1);
            metrics[i]=text("");metrics[i]->setStyleSheet("font-weight:600;font-size:18px;color:#163347;");
            metrics[i]->setTextInteractionFlags(Qt::TextSelectableByMouse);
            grid->addWidget(metrics[i],1,2*i,1,2);
        }
        left->addLayout(grid);
    }
    void sidebar(QVBoxLayout* controls,int selected){
        controls->setContentsMargins(19,14,19,14);controls->setSpacing(8);
        auto referenceBar=new QHBoxLayout;
        referenceBar->addWidget(text("A    /    BEFORE","section"));
        filename->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        referenceBar->addWidget(filename,1);referenceBar->addWidget(browse);
        browse->setAutoDefault(false);controls->addLayout(referenceBar);
        for(auto combo:{before,after}){
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(12);controls->addWidget(combo);
            combo->setAccessibleName(combo==before?"Reference component":"Current component");
            if(combo==before)controls->addWidget(text("B    /    CURRENT","section"));
        }
        for(int i=0;i<int(model.parts.size());++i)
            after->addItem(QString("%1    /    ").arg(i+1,2,10,QChar('0'))+model.parts[i].name);
        after->setCurrentIndex(selected);
        connect(browse,&QPushButton::clicked,this,[this]{
            const auto path=QFileDialog::getOpenFileName(this,"Choose an earlier revision",{},
                "CAD files (*.zasm *.zirex *.step *.stp);;All files (*)");
            if(path.isEmpty())return;
            try{load(path);}catch(const std::exception& e){QMessageBox::warning(this,"Open reference",QString::fromUtf8(e.what()));}
        });
        connect(before,&QComboBox::currentIndexChanged,this,[this]{compare();});
        connect(after,&QComboBox::currentIndexChanged,this,[this]{compare();});
        auto header=new QHBoxLayout;header->addWidget(text("NET VOLUME    /    B − A","section"));
        header->addStretch();header->addWidget(local);controls->addLayout(header);
        local->setToolTip("Ignore assembly placement. Local shape coordinates and internal STEP origins are preserved.");
        connect(local,&QCheckBox::toggled,this,[this]{compare();});
        net->setStyleSheet("color:#102f45;font-weight:600;font-size:30px;");
        net->setTextInteractionFlags(Qt::TextSelectableByMouse);
        controls->addWidget(net);controls->addWidget(volumes);
        auto rule=new QFrame;rule->setFixedHeight(1);rule->setStyleSheet("background:#d6e0e8;");
        controls->addSpacing(4);controls->addWidget(rule);controls->addSpacing(3);
        auto settings=new QHBoxLayout;
        settings->addWidget(text("TOLERANCE    /    ± mm","section"));
        tolerance->setDecimals(4);tolerance->setRange(0.,1.e8);tolerance->setValue(.1);
        tolerance->setKeyboardTracking(false);tolerance->setSingleStep(.01);
        tolerance->setAccessibleName("Face tolerance in mm");
        tolerance->setToolTip("Flags diameter changes, plane shifts or cylinder axis offsets. Volumes stay unchanged.");
        settings->addWidget(tolerance);settings->addStretch();settings->addWidget(outside);
        controls->addLayout(settings);controls->addWidget(matches);
        connect(tolerance,&QDoubleSpinBox::valueChanged,this,[this](double value){
            if(ready()){setDeltaTolerance(result.report,value);populate();}
        });
        connect(outside,&QCheckBox::toggled,this,[this]{populate();});
        table->setHorizontalHeaderLabels(headings);table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(29);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setAlternatingRowColors(true);table->setShowGrid(false);
        table->setStyleSheet("QTableWidget{border:1px solid #d5e0e9;alternate-background-color:#eff5f9;}"
            "QTableWidget::item{padding:3px;}QTableWidget::item:selected{background:#c9e6f3;color:#12394f;}"
            "QHeaderView::section{border:none;background:#dce7ef;color:#18384b;padding:6px 0;font-weight:600;font-size:12px;}");
        controls->addWidget(table,1);
        connect(table,&QTableWidget::currentCellChanged,this,[this](int row){
            if(row<0)return;
            if(mode->currentIndex()<Before)mode->setCurrentIndex(After);
            else sourceColors();
        });
        controls->addWidget(leftovers);
        auto help=text("Ø is the diameter. Plane positions use the A face normal. Axis measures lateral shift. Unmatched faces are excluded from the tolerance check.","muted");
        help->setWordWrap(true);controls->addWidget(help);
    }
public:
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected):QDialog(parent),model(a),build(b){
        setWindowTitle("Revision comparison   /   Zerix");resize(1220,780);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto header=new QFrame;header->setObjectName("deltaHeader");
        header->setStyleSheet("#deltaHeader{background:#122c3e;}");
        auto top=new QHBoxLayout(header);top->setContentsMargins(18,14,18,14);
        auto tag=text("INSPECTION   /  ");tag->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        auto title=text("Revision comparison");title->setStyleSheet("font-weight:600;font-size:19px;color:white;");
        auto name=text(a.title);name->setStyleSheet("color:#e2eef6;");name->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(tag);top->addWidget(title);top->addWidget(name,1);root->addWidget(header);
        auto row=new QHBoxLayout;row->setSpacing(0);root->addLayout(row,1);
        auto left=new QVBoxLayout;left->setSpacing(0);row->addLayout(left,1);canvas(left);
        auto scroll=new QScrollArea;scroll->setFixedWidth(495);scroll->setFrameShape(QFrame::NoFrame);
        auto side=new QWidget;side->setObjectName("deltaSide");side->setStyleSheet("#deltaSide{background:white;}");
        sidebar(new QVBoxLayout(side),std::clamp(selected,0,int(a.parts.size())-1));
        scroll->setWidget(side);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,9,16,10);
        auto close=new QPushButton("Close");save->setObjectName("primary");
        close->setAutoDefault(false);save->setAutoDefault(false);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(info,1);footer->addWidget(save);footer->addWidget(close);root->addLayout(footer);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        compare();
    }
    void exercise(const QString& path,const QString& picture,bool sheet){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Revision comparison regression.");};
        show();qApp->processEvents();ensure(!save->isEnabled());
        load(path);outside->setChecked(true);qApp->processEvents();
        ensure(ready()&&result.added&&result.removed&&result.common&&rows.size()==7);
        if(!picture.isEmpty())ensure((sheet?deltaSheet(result):grab().toImage()).save(picture));
        else{
            ensure(deltaSheet(result).size()==QSize(1800,1120));
            const auto added=result.added;
            tolerance->setValue(8);ensure(rows.empty()&&added==result.added);
            tolerance->setValue(5);ensure(rows.size()==1);
            table->selectRow(0);ensure(mode->currentIndex()==After);
            mode->setCurrentIndex(Before);locate(rows[0]["beforeFace"].toInt());
            ensure(table->currentRow()==0&&rows.size()>7);
            cut->setCurrentIndex(3);position->setValue(67);
            for(int i=0;i<=Common;++i){mode->setCurrentIndex(i);ensure(mode->currentIndex()==i);}
            local->setChecked(true);ensure(result.report["frame"]=="local");
            load(path);ensure(ready()&&mode->currentIndex()==Overlay);
        }
        reject();
    }
};
Assembly sample(bool b){
    Assembly a;Component p;auto& f=p.shape;
    a.title=b?"Bearing plate  /  B":"Bearing plate  /  A";
    p.name=b?"Bearing plate · Rev B":"Bearing plate · Rev A";
    f.length=118;f.width=82;f.height=16;f.fillet=10;
    f.cuts={{"bore",CutKind::Hole,0,0,b?44.:36.},
            {"mount1",CutKind::Hole,-43,-26,b?12.:16.},
            {"mount2",CutKind::Hole,43,-26,b?12.:16.},
            {"mount3",CutKind::Hole,-43,26,b?12.:16.},
            {"mount4",CutKind::Hole,b?46.:43.,26,b?12.:16.},
            {"guideL",CutKind::Slot,-43,0,8,26,b?4.:6.,90},
            {"guideR",CutKind::Slot,43,0,8,26,b?4.:6.,90}};
    a.parts.push_back(p);return a;
}
}
void showDeltaDialog(QWidget* parent,const Assembly& a,const Build& b,int selected){
    if(a.parts.empty()||b.world.size()!=a.parts.size()||b.local.size()!=a.parts.size())
        throw std::runtime_error("Choose a valid component.");
    Panel dialog(parent,a,b,selected);dialog.exec();
}
void testDeltaDialog(const QString& picture,bool sheet){
    QTemporaryDir directory;
    if(!directory.isValid())throw std::runtime_error("Could not create a temporary reference.");
    auto path=directory.filePath("bearing-A.zasm");saveAssembly(sample(false),path);
    auto a=sample(true);auto b=rebuild(a);
    Panel dialog(nullptr,a,b,0);dialog.exercise(path,picture,sheet);
}
}
