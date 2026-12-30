#include "CaliperDialog.h"
#include "Viewport.h"
#include "adapters/Caliper.h"
#include "adapters/HousingDemo.h"
#include "adapters/WallVariants.h"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
const QColor navy("#132e42"),ink("#18374c"),muted("#526e84"),aqua("#77e2d6");
const std::array<QColor,2> tones{QColor("#00b9a2"),QColor("#f68f2e")};
const std::array<QString,2> letters{"A","B"};
QString number(double n,int decimals=3){
    if(std::abs(n)<1e-10)n=0;
    if(std::abs(n)>=1e7||(n!=0&&std::abs(n)<.5*std::pow(.1,decimals)))return QString::number(n,'g',5);
    return QLocale(QLocale::English).toString(n,'f',decimals);
}
QString mm(double n){return number(n)+" mm";}
QString point(const QJsonValue& value,int k){return number(value.toArray().at(k).toDouble());}
Vec vectorOf(const QJsonValue& value){
    auto p=value.toArray();
    return {p.at(0).toDouble(),p.at(1).toDouble(),p.at(2).toDouble()};
}
QString properties(const QJsonObject& face){
    QStringList fields{face["type"].toString()};
    if(face["diameterMm"].isDouble())fields<<"Ø "+mm(face["diameterMm"].toDouble());
    fields<<number(face["areaMm2"].toDouble(),2)+" mm²";
    return fields.join("    ·    ");
}
QString axisInfo(const QJsonObject& report){
    QStringList fields;
    if(report["angleDeg"].isDouble())fields<<"Angle    "+number(report["angleDeg"].toDouble())+"°";
    if(report["axisDistanceMm"].isDouble())fields<<"Axis offset    "+mm(report["axisDistanceMm"].toDouble());
    return fields.join("      /      ");
}
QString toleranceInfo(const QJsonObject& report){
    if(!report.contains("withinTolerance"))return "No tolerance applied";
    const auto delta=report["deviationMm"].toDouble();
    return "Deviation    "+QString(delta>=0?"+":"")+mm(delta);
}
QLabel* text(QString value,QString role={}){
    auto label=new QLabel(value);label->setTextFormat(Qt::PlainText);label->setObjectName(role);
    return label;
}
void setup(Viewport& view,const Build& build){
    view.setGrid(false);view.setDimensions(false);
    view.setGeometryData(std::make_shared<Geometry>(merged(build)));
    view.orient("Iso");
}
void colorFaces(Viewport& view,const Build& build,int idA,int faceA,int idB,int faceB){
    std::vector<QColor> colors;
    for(int i=0;i<int(build.world.size());++i){
        const int base=int(colors.size()),count=build.world.at(i)->faces;
        colors.insert(colors.end(),count,QColor("#b2c4d5"));
        if(i+1==idA&&faceA>=1&&faceA<=count)colors[base+faceA-1]=tones[0];
        if(i+1==idB&&faceB>=1&&faceB<=count)colors[base+faceB-1]=tones[1];
    }
    view.setSelected(false);view.setFaceColors(colors);
}
void mark(Viewport& view,const QJsonObject& report){
    view.setWitness(vectorOf(report["from"]),vectorOf(report["to"]));
}
void gauge(QPainter& p,QRectF rect,const QJsonObject& report){
    const auto delta=report["deviationMm"].toDouble(),tol=report["toleranceMm"].toDouble();
    const auto pass=report["withinTolerance"].toBool();
    const double center=rect.center().x(),y=rect.center().y();
    const double extent=std::max({tol*1.6,std::abs(delta)*1.12,1.e-10});
    const double scale=rect.width()/(2*extent),half=std::max(1.,scale*tol);
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(rect.x(),y-4,rect.width(),8),QColor("#dce4ec"));
    p.fillRect(QRectF(center-half,y-4,2*half,8),QColor("#59ccb2"));
    p.setPen(QPen(QColor("#3a8b83"),1.4));
    for(auto x:{center-half,center+half})p.drawLine(QPointF(x,y-8),QPointF(x,y+8));
    p.setPen(QPen(Qt::white,2));p.setBrush(pass?navy:QColor("#d34934"));
    p.drawEllipse(QPointF(center+delta*scale,y),7,7);p.restore();
}
class Scale final:public QWidget{
public:
    QJsonObject report;
    Scale(){setFixedHeight(24);setToolTip("The marker shows the signed deviation from nominal. Green marks the allowed interval.");}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);gauge(p,QRectF(rect()).adjusted(9,0,-9,0),report);
    }
};
}

QImage caliperSheet(const Build& build,const QJsonObject& report){
    Viewport view;setup(view,build);
    colorFaces(view,build,report["idA"].toInt(),report["faceA"].toObject()["face"].toInt(),
               report["idB"].toInt(),report["faceB"].toObject()["face"].toInt());
    mark(view,report);
    view.resize(975,763);view.fitAll();
    const auto shot=view.renderShots({{view.cameraPose(),view.size()}});
    QImage page(1800,1120,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Cannot allocate the caliper sheet.");
    page.fill(QColor("#e6edf3"));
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
    label(305,16,850,33,"INSPECTION    /    CAD SURFACES",18,aqua,true);
    label(303,42,920,65,"Face caliper",37,Qt::white,true);
    label(1210,15,552,34,"SHORTEST DISTANCE",18,aqua,true,true);
    label(1210,42,552,65,mm(report["distanceMm"].toDouble()),39,Qt::white,true,true);
    p.fillRect(24,146,975,903,Qt::white);p.drawImage(24,146,shot[0]);
    label(53,921,910,52,"Closest points on the selected faces",26,ink,true);
    label(53,973,910,56,axisInfo(report).isEmpty()?"World coordinates in millimetres":axisInfo(report),23,muted);
    for(int i=0;i<2;++i){
        const auto key=letters[i];const int y=146+182*i;
        const auto face=report["face"+key].toObject();
        p.fillRect(1018,y,758,166,Qt::white);p.fillRect(1018,y,10,166,tones[i]);
        label(1057,y+16,685,30,key+"     /     PART "+QString::number(report["id"+key].toInt())+
              "     /     FACE "+QString::number(face["face"].toInt()),18,muted,true);
        label(1057,y+48,685,52,report["name"+key].toString(),27,ink,true);
        label(1057,y+103,685,42,properties(face),22);
    }
    p.fillRect(1018,510,758,272,Qt::white);
    const QStringList keys{"from","to","deltaMm"},names{"A","B","Δ"};
    label(1057,526,164,42,"WORLD  /  mm",17,muted,true);
    for(int i=0;i<3;++i){
        const int y=574+62*i;
        if(i==2)p.fillRect(1041,y,708,59,QColor("#edf6fa"));
        label(1057,y,94,58,names[i],23,ink,true);
        for(int k=0;k<3;++k){
            const int x=1145+202*k;
            if(i==0)label(x,526,186,42,QString("XYZ").mid(k,1),19,muted,true,true);
            label(x,y,186,58,point(report[keys[i]],k),22,ink,i==2,true);
        }
    }
    p.fillRect(1018,800,758,249,Qt::white);
    label(1057,821,400,40,"TOLERANCE    /    mm",18,muted,true);
    if(report.contains("withinTolerance")){
        const bool pass=report["withinTolerance"].toBool();
        label(1413,821,320,40,pass?"WITHIN LIMITS":"OUTSIDE LIMITS",20,pass?QColor("#087663"):QColor("#ba4132"),true,true);
        label(1057,868,670,52,number(report["nominalMm"].toDouble())+"   ±   "+mm(report["toleranceMm"].toDouble()),30,ink,true);
        p.save();p.translate(1074,951);p.scale(2,2);gauge(p,{0,-10,321,20},report);p.restore();
    }
    label(1057,977,685,48,toleranceInfo(report),24);
    label(25,1062,1745,44,"Distance is unsigned. A zero value can indicate contact or intersection. Face numbers refer to this model revision.",19,muted);
    p.end();return page;
}

namespace {
struct Choice{
    QComboBox* part=new QComboBox;
    QSpinBox* face=new QSpinBox;
    QLabel* detail=text("","muted");
    QPushButton* pick=new QPushButton;
    int id()const{return part->currentIndex()+1;}
};
class Panel final:public QDialog{
    const Assembly& model;
    const Build& build;
    Viewport* view=new Viewport;
    Choice choice[2];
    int active=0;
    QComboBox* cut=new QComboBox;
    QSlider* slice=new QSlider(Qt::Horizontal);
    QLabel *result=text("—"),*axis=text("","muted"),*info=text("","muted"),
           *deviation=text("","stat"),*status=text(""),*hint=text("","note");
    QLabel* coordinates[3][3]{};
    QCheckBox* check=new QCheckBox("Check tolerance");
    QDoubleSpinBox *nominal=new QDoubleSpinBox,*tol=new QDoubleSpinBox;
    QPushButton *save=new QPushButton("Export…");
    Scale* scale=new Scale;
    QJsonObject measurement,report;
    void activate(int i){
        active=i;
        for(int j=0;j<2;++j)choice[j].pick->setChecked(j==i);
        hint->setText("Click a surface for "+letters[i]+". Use a section to reach hidden faces.");
    }
    void tolerance(){
        const bool enabled=check->isChecked();
        nominal->setEnabled(enabled);tol->setEnabled(enabled);
        report=measurement;
        const bool show=enabled&&!report.isEmpty();
        if(show)setCaliperTolerance(report,nominal->value(),tol->value());
        scale->report=report;scale->setVisible(show);scale->update();
        deviation->setVisible(show);status->setVisible(show);
        if(show){
            const bool pass=report["withinTolerance"].toBool();
            status->setText(pass?"WITHIN LIMITS":"OUTSIDE LIMITS");
            status->setStyleSheet(QString("font-weight:600; font-size:11px; border-radius:4px; padding:5px 8px; color:%1; background:%2;")
                 .arg(pass?"#076953":"#af391e",pass?"#dff6ed":"#ffede5"));
            deviation->setText(toleranceInfo(report));
        }
    }
    void measure(){
        const int idA=choice[0].id(),idB=choice[1].id();
        const int faceA=choice[0].face->value(),faceB=choice[1].face->value();
        colorFaces(*view,build,idA,faceA,idB,faceB);
        view->clearWitness();measurement={};result->setText("—");axis->clear();save->setEnabled(false);
        for(auto& row:coordinates)for(auto cell:row)cell->setText("—");
        for(auto& c:choice)c.detail->setText(c.face->value()?"Surface selected":"Choose a face on the model or enter its ID.");
        try{
            if(faceA&&faceB){
                measurement=caliperReport(model,build,idA,faceA,idB,faceB);
                mark(*view,measurement);result->setText(mm(measurement["distanceMm"].toDouble()));
                axis->setText(axisInfo(measurement));
                for(int i=0;i<2;++i)choice[i].detail->setText(properties(measurement["face"+letters[i]].toObject()));
                const QStringList keys{"from","to","deltaMm"};
                for(int i=0;i<3;++i)for(int j=0;j<3;++j)coordinates[i][j]->setText(point(measurement[keys[i]],j));
                save->setEnabled(true);
                info->setText("Closest points on trimmed CAD faces    •    Zero can mean contact or intersection.");
            }else{
                info->setText("Select two distinct faces. Component and face numbers start at 1.");
                for(auto& c:choice)if(c.face->value())
                    c.detail->setText(properties(describeFace(*build.world.at(c.id()-1),c.face->value())));
            }
        }catch(const std::exception& e){info->setText(QString::fromUtf8(e.what()));}
        info->setToolTip(info->text());tolerance();
    }
    void choose(int id){
        if(id<=0)return;
        for(int i=0;i<int(build.world.size());++i){
            const int n=build.world.at(i)->faces;
            if(id>n){id-=n;continue;}
            auto& c=choice[active];
            QSignalBlocker one(c.part),two(c.face);
            c.part->setCurrentIndex(i);c.face->setRange(0,n);c.face->setValue(id);
            if(!choice[1-active].face->value())activate(1-active);
            measure();return;
        }
    }
    void publish(){
        if(report.isEmpty())return;
        QString format="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export caliper measurement","caliper",format+";;CSV table (*.csv);;JSON report (*.json)",&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("CSV")?".csv":format.startsWith("JSON")?".json":".png";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            if(path.endsWith(".png",Qt::CaseInsensitive)){
                QSaveFile file(path);
                if(!file.open(QIODevice::WriteOnly)||!caliperSheet(build,report).save(&file,"PNG")||!file.commit())
                    throw std::runtime_error("Cannot save the inspection sheet.");
            }else exportCaliper(report,path);
            info->setText("Saved    "+path);
        }catch(const std::exception& e){QMessageBox::warning(this,"Export caliper",QString::fromUtf8(e.what()));}
    }
    void sidebar(QVBoxLayout* controls,int selected){
        controls->setContentsMargins(18,12,18,16);controls->setSpacing(7);
        controls->addWidget(text("SHORTEST DISTANCE    /    mm","section"));
        result->setStyleSheet("color:#102f45;font-weight:600;font-size:33px;");
        controls->addWidget(result);controls->addWidget(axis);
        for(int i=0;i<2;++i){
            auto& c=choice[i];
            auto head=new QHBoxLayout;head->setSpacing(9);
            auto swatch=new QWidget;swatch->setFixedSize(13,13);
            swatch->setStyleSheet("border-radius:3px;background:"+tones[i].name()+";");
            c.pick->setText("Pick "+letters[i]);c.pick->setCheckable(true);c.pick->setAutoDefault(false);
            c.pick->setStyleSheet("QPushButton:checked {color:white;background:#15546a;border-color:#15546a;}");
            head->addWidget(swatch);head->addWidget(text("SURFACE  "+letters[i],"section"));head->addStretch();
            head->addWidget(c.pick);head->addWidget(text("Face","muted"));head->addWidget(c.face);
            c.face->setFixedWidth(85);
            c.face->setAccessibleName("Face "+letters[i]);c.part->setAccessibleName("Component "+letters[i]);
            c.face->setKeyboardTracking(false);c.face->setSpecialValueText("—");
            c.part->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            c.part->setMinimumContentsLength(12);
            for(int j=0;j<int(model.parts.size());++j)
                c.part->addItem(QString("%1    /    ").arg(j+1,2,10,QChar('0'))+model.parts[j].name);
            c.part->setCurrentIndex(selected);c.face->setRange(0,build.world.at(selected)->faces);
            controls->addSpacing(7);controls->addLayout(head);controls->addWidget(c.part);
            c.detail->setWordWrap(true);controls->addWidget(c.detail);
            connect(c.pick,&QPushButton::clicked,this,[this,i]{activate(i);});
            connect(c.part,&QComboBox::currentIndexChanged,this,[this,i](int index){
                auto spin=choice[i].face;QSignalBlocker block(spin);
                spin->setRange(0,build.world.at(index)->faces);spin->setValue(0);
                activate(i);measure();
            });
            connect(c.face,&QSpinBox::valueChanged,this,[this,i](int value){
                if(value&&!choice[1-i].face->value())activate(1-i);
                measure();
            });
        }
        controls->addSpacing(10);
        auto rule=new QFrame;rule->setFixedHeight(1);rule->setStyleSheet("background:#d6e0e8;");
        controls->addWidget(rule);controls->addSpacing(5);
        auto row=new QHBoxLayout;row->addWidget(check);row->addStretch();row->addWidget(status);controls->addLayout(row);
        auto fields=new QGridLayout;fields->setHorizontalSpacing(12);
        fields->addWidget(text("Nominal  /  mm","muted"),0,0);
        fields->addWidget(text("Tolerance  /  ± mm","muted"),0,1);
        for(auto field:{nominal,tol}){
            field->setDecimals(4);field->setRange(0.,1e8);field->setSingleStep(field==tol?.01:.1);
            field->setAccessibleName(field==nominal?"Nominal distance in mm":"Symmetric tolerance in mm");
            field->setKeyboardTracking(false);fields->addWidget(field,1,field==nominal?0:1);
            connect(field,&QDoubleSpinBox::valueChanged,this,[this]{tolerance();});
        }
        tol->setValue(.05);controls->addLayout(fields);
        connect(check,&QCheckBox::toggled,this,[this]{tolerance();});
        controls->addWidget(scale);controls->addWidget(deviation);
        controls->addStretch();hint->setWordWrap(true);controls->addWidget(hint);
    }
    void positions(QVBoxLayout* left){
        auto grid=new QGridLayout;grid->setContentsMargins(16,6,16,10);grid->setVerticalSpacing(4);
        grid->addWidget(text("WORLD    /    mm","section"),0,0);
        const QStringList names{"A    /    Start","B    /    End","Δ    /    B − A"};
        for(int i=0;i<3;++i){
            auto axis=text(QString("XYZ").mid(i,1),"section");
            axis->setAlignment(Qt::AlignRight|Qt::AlignVCenter);grid->addWidget(axis,0,i+1);
            grid->setColumnStretch(i+1,1);
            auto title=text(names[i],"stat");
            if(i<2)title->setStyleSheet(i?"color:#a75311;font-weight:600;":"color:#077267;font-weight:600;");
            grid->addWidget(title,i+1,0);
            for(int j=0;j<3;++j){
                auto cell=text("",i==2?"stat":"");
                cell->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
                cell->setTextInteractionFlags(Qt::TextSelectableByMouse);
                coordinates[i][j]=cell;grid->addWidget(cell,i+1,j+1);
            }
        }
        left->addLayout(grid);
    }
public:
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected):QDialog(parent),model(a),build(b){
        setWindowTitle("Face caliper   /   Zerix");resize(1160,768);
        auto root=new QVBoxLayout(this);root->setContentsMargins(0,0,0,0);root->setSpacing(0);
        auto header=new QFrame;header->setObjectName("caliperHeader");
        header->setStyleSheet("#caliperHeader{background:#122c3e;}");
        auto top=new QHBoxLayout(header);top->setContentsMargins(18,14,18,14);
        auto tag=text("INSPECTION   /  ");tag->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        auto title=text("Face caliper");title->setStyleSheet("font-weight:600;font-size:19px;color:white;");
        auto name=text(a.title);name->setStyleSheet("color:#e2eef6;");name->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(tag);top->addWidget(title);top->addWidget(name,1);root->addWidget(header);
        auto row=new QHBoxLayout;row->setSpacing(0);root->addLayout(row,1);
        auto left=new QVBoxLayout;left->setSpacing(0);row->addLayout(left,1);
        auto tools=new QHBoxLayout;tools->setContentsMargins(10,8,10,8);tools->setSpacing(6);
        for(QString label:{"Iso","Front","Top","Fit"}){
            auto button=new QPushButton(label);button->setAutoDefault(false);tools->addWidget(button);
            connect(button,&QPushButton::clicked,this,[this,label]{if(label=="Fit")view->fitAll();else view->orient(label);});
        }
        tools->addStretch();cut->addItems({"Full model","X section","Y section","Z section"});
        tools->addWidget(cut);slice->setRange(1,99);slice->setValue(50);slice->setEnabled(false);
        slice->setAccessibleName("Section position");slice->setMaximumWidth(185);tools->addWidget(slice);
        auto section=[this]{
            const int axis=cut->currentIndex()-1;slice->setEnabled(axis>=0);
            view->setSection(axis,slice->value()/100.,axis==1);
        };
        connect(cut,&QComboBox::currentIndexChanged,this,section);
        connect(slice,&QSlider::valueChanged,this,section);
        left->addLayout(tools);left->addWidget(view,1);
        setup(*view,b);view->onPick=[this](int id){choose(id);};
        positions(left);
        auto scroll=new QScrollArea;scroll->setFixedWidth(394);scroll->setFrameShape(QFrame::NoFrame);
        auto panel=new QWidget;panel->setObjectName("caliperSide");
        panel->setStyleSheet("#caliperSide{background:white;}");
        sidebar(new QVBoxLayout(panel),std::clamp(selected,0,int(a.parts.size())-1));
        scroll->setWidget(panel);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,9,16,10);
        auto close=new QPushButton("Close");save->setObjectName("primary");
        close->setAutoDefault(false);save->setAutoDefault(false);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(info,1);footer->addWidget(save);footer->addWidget(close);root->addLayout(footer);
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        activate(0);measure();
    }
    void exercise(const QString& path,bool sheet){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Face caliper regression.");};
        show();qApp->processEvents();ensure(!save->isEnabled());
        choose(12);ensure(active==1&&!save->isEnabled());
        choose(24);ensure(save->isEnabled()&&std::abs(report["distanceMm"].toDouble()-3)<1e-6);
        check->setChecked(true);nominal->setValue(3.2);ensure(report["withinTolerance"]==false);
        nominal->setValue(3);ensure(report["withinTolerance"]==true);
        cut->setCurrentIndex(2);auto pose=view->cameraPose();pose.azimuth=.43;pose.elevation=.32;
        view->restoreCamera(pose,false);qApp->processEvents();
        if(!path.isEmpty())ensure((sheet?caliperSheet(build,report):grab().toImage()).save(path));
        else{
            ensure(caliperSheet(build,report).size()==QSize(1800,1120));
            choice[0].pick->click();choose(24);ensure(!save->isEnabled()&&report.isEmpty());
            choice[0].face->setValue(12);check->setChecked(false);
            ensure(save->isEnabled()&&!report.contains("withinTolerance"));
        }
        reject();
    }
};
}
void showCaliperDialog(QWidget* parent,const Assembly& a,const Build& b,int selected){
    if(a.parts.empty()||b.world.size()!=a.parts.size())throw std::runtime_error("Choose a valid component.");
    Panel dialog(parent,a,b,selected);dialog.exec();
}
void testCaliperDialog(const QString& picture,bool sheet){
    auto a=wallCandidate(housingDemo(),"wall",3);auto b=rebuild(a);
    Panel dialog(nullptr,a,b,0);dialog.exercise(picture,sheet);
}
}
