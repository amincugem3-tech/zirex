#include "DraftDialog.h"
#include "Viewport.h"
#include "adapters/DraftDemo.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace zx {
namespace {
const QColor palette4[] = {QColor("#08b69e"),QColor("#497bdf"),QColor("#ffb338"),QColor("#ed4264")};
const QString caption[] = {"Positive pull","Negative pull","Shallow","Blocked"};
const QString hint[] = {"Clear sample toward the positive pull direction.",
    "Clear sample toward the negative pull direction.",
    "Absolute slope at or below the threshold. No occlusion ray is cast.",
    "Another surface on this part interrupts the outward ray."};
constexpr Vec world[] = {{1,0,0},{0,1,0},{0,0,1}};
double review(const DraftStats& s){return s.area>0?100*((s.areas[2]+s.areas[3])/s.area):0;}
QString num(double v,int places=1){
    if(std::abs(v)<.5*std::pow(.1,places))v=0;
    return QLocale(QLocale::English).toString(v,'f',places);
}
QString percent(double v){
    if(v>0&&v<.05)return "<0.1%";
    if(v>99.95&&v<99.999999)return ">99.9%";
    return num(v)+"%";
}
QString vectorText(Vec d){
    return QString("( %1,  %2,  %3 )").arg(num(d.x,3),num(d.y,3),num(d.z,3));
}
std::vector<QColor> paintMap(const DraftAnalysis& analysis,bool risk=false){
    std::vector<QColor> colors;
    colors.reserve(analysis.facets.size());
    const QColor muted("#afc3d1");
    for(const auto& f:analysis.facets){
        const int i=int(f.kind);
        colors.push_back(risk&&i<2?muted:palette4[i]);
    }
    return colors;
}
void distribution(QPainter& painter,QRect box,const DraftStats& stats){
    double cumulative=0;
    int start=0;
    for(int i=0;i<4;i++){
        cumulative+=stats.areas[i];
        const int end=i==3?box.width():qRound(box.width()*(cumulative/stats.area));
        painter.fillRect(box.x()+start,box.y(),end-start,box.height(),palette4[i]);
        start=end;
    }
}
void look(Viewport& view,Vec d){
    auto pose=view.cameraPose();
    pose.azimuth=std::hypot(d.x,d.y)<1.e-10?0:std::atan2(d.x,-d.y);
    pose.elevation=std::atan2(d.z,std::hypot(d.x,d.y));
    pose.orientation="Pull";
    view.restoreCamera(pose,false);
    view.fitAll();
}
void prepareView(Viewport& view){
    view.setDimensions(false);
    view.setGrid(false);
}
void saveImage(const QImage& image,const QString& path){
    QSaveFile file(path);
    if(!file.open(QFile::WriteOnly)||!image.save(&file,"PNG")||!file.commit())
        throw std::runtime_error("Cannot save the PNG inspection sheet.");
}
}

// Use a private fitted camera for each sheet. Its framing is independent of
// the reviewer's zoom, section plane and selection, including in live sessions.
QImage draftSheet(Body body,const QString& name,int id,const DraftAnalysis& a){
    Viewport view;
    prepareView(view);
    view.setGeometryData(body);
    view.setFacetColors(paintMap(a));
    QImage page(1800,1090,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Not enough memory to create the inspection sheet.");
    const QColor navy("#112939"),teal("#7ae2db"),ink("#15394d"),gray("#526e84"),pale("#e0e9ef");
    page.fill(pale);
    QPainter p(&page);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto label=[&](int x,int y,int w,int h,QString value,int size,QColor color,bool bold=false,bool right=false){
        QFont font=view.font();font.setPixelSize(size);
        font.setWeight(bold?QFont::DemiBold:QFont::Normal);
        p.setFont(font);p.setPen(color);
        p.drawText(QRect(x,y,w,h),Qt::AlignVCenter|Qt::AlignAbsolute|Qt::TextSingleLine|
                   (right?Qt::AlignRight:Qt::AlignLeft),
                   p.fontMetrics().elidedText(value.simplified(),Qt::ElideRight,w));
    };
    p.fillRect(0,0,1800,118,navy);
    p.drawImage(QRect(26,21,76,76),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    label(114,12,154,90,"ZERIX",34,Qt::white,true);
    p.fillRect(264,24,2,70,QColor("#365768"));
    label(302,17,940,32,QString("MOLD DESIGN    /    DRAFT ANALYSIS    /    PART %1").arg(id,2,10,QChar('0')),17,teal,true);
    label(300,45,970,58,name,36,Qt::white,true);
    label(1270,17,496,32,"WORLD PULL    /    "+num(a.threshold,2)+"° MIN",17,teal,true,true);
    label(1270,47,496,54,vectorText(a.direction),26,Qt::white,true,true);
    const auto& s=a.total;
    auto shot=[&](QRect rect,QString title,QString detail){
        view.resize(rect.width(),rect.height()-57);
        view.fitAll();
        const auto images=view.renderShots({{view.cameraPose(),view.size()}});
        p.fillRect(rect,Qt::white);
        p.drawImage(rect.topLeft(),images[0]);
        label(rect.x()+22,rect.bottom()-56,rect.width()-44,54,title,21,ink,true);
        label(rect.x()+22,rect.bottom()-56,rect.width()-44,54,detail,18,gray,false,true);
    };
    view.orient("Iso");
    shot({26,142,940,888},"01    /    Isometric",QString("%1 faces     •     %2 triangles").arg(body->faces).arg(s.count));
    // A transverse quarter-turn exposes surfaces facing the other tool half.
    auto pose=view.cameraPose();
    pose.azimuth+=2.6;pose.elevation*=-.85;
    view.restoreCamera(pose,false);
    shot({984,142,790,394},"02    /    Opposite side","Oblique");
    p.fillRect(984,554,790,476,Qt::white);
    label(1016,574,440,48,"Surface to review",26,ink,true);
    label(1410,565,332,64,percent(review(s)),39,ink,true,true);
    distribution(p,{1016,642,726,14},s);
    label(1016,677,300,30,"CLASS",16,gray,true);
    label(1330,677,236,30,"AREA   /   mm²",16,gray,true,true);
    label(1586,677,156,30,"SHARE",16,gray,true,true);
    for(int i=0;i<4;i++){
        const int y=714+54*i;
        p.fillRect(1016,y+14,21,21,palette4[i]);
        label(1054,y,252,48,caption[i],22,ink,true);
        label(1320,y,246,48,num(s.areas[i]),22,ink,false,true);
        label(1586,y,156,48,percent(s.areas[i]/s.area*100),22,ink,true,true);
    }
    p.fillRect(1016,939,726,2,pale);
    label(1016,948,340,65,"Total mesh area",22,gray,true);
    label(1340,948,402,65,num(s.area)+" mm²",24,ink,true,true);
    label(26,1038,1740,44,"Review = shallow + blocked.   One ray per non-shallow triangle centre.   Self-occlusion only.   Validate tooling independently.",18,gray);
    p.end();
    return page;
}

namespace {
struct DirectionResult {
    DraftAnalysis analysis;
    std::array<double,3> axisReview;
};
class Worker final:public QThread {
public:
    Body body;
    Vec pull;
    double threshold=3;
    int generation=0;
    DirectionResult result;
    QString error;
    void run() override{
        try{
            result.analysis=analyzeDraft(*body,pull,threshold);
            for(int i=0;i<3;i++){
                if(isInterruptionRequested())return;
                const auto d=result.analysis.direction;
                if((d.x==world[i].x&&d.y==world[i].y&&d.z==world[i].z)||
                   (d.x==-world[i].x&&d.y==-world[i].y&&d.z==-world[i].z))
                    result.axisReview[i]=review(result.analysis.total);
                else result.axisReview[i]=review(analyzeDraft(*body,world[i],threshold).total);
            }
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="Draft analysis failed.";}
    }
};
class SurfaceBar final:public QWidget{
public:
    DraftStats stats;
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        if(stats.area>0)distribution(p,rect(),stats);
        else p.fillRect(rect(),QColor("#deebf1"));
    }
};
QLabel* text(QString value,QString role={}){
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
// Retain six decimals for normals without padding simple axis entries with zeros.
class Coordinate final:public QDoubleSpinBox {
    QString textFromValue(double value) const override {
        auto s=locale().toString(value,'f',decimals());
        while(s.endsWith(locale().zeroDigit()))s.chop(locale().zeroDigit().size());
        if(s.endsWith(locale().decimalPoint()))s.chop(locale().decimalPoint().size());
        return s;
    }
};
class Panel final:public QDialog{
    const Assembly& assembly;
    const Build& build;
    QComboBox *part=new QComboBox,*cut=new QComboBox;
    QDoubleSpinBox* pull[3]{},*angle=new QDoubleSpinBox;
    QPushButton* axis[3]{},*save=new QPushButton("Export…");
    QCheckBox* problems=new QCheckBox("Mute clear areas");
    Viewport* view=new Viewport;
    QLabel *headline=text("","heading"),*details=text("","muted"),*info=text("","muted"),
           *prompt=text("","note"),*faceTitle=text("","heading"),*faceNotes=text("","muted");
    QLabel *areas[4]{},*shares[4]{};
    SurfaceBar* bar=new SurfaceBar;
    QPushButton* align=new QPushButton("Use face normal");
    std::optional<Vec> normal;
    Worker worker;
    QTimer debounce;
    int generation=0;
    bool running=false;
    std::optional<DraftAnalysis> result;
    QString error;
    Body body()const{return build.world.at(part->currentIndex());}
    QString name()const{return assembly.parts.at(part->currentIndex()).name;}
    Vec direction()const{return {pull[0]->value(),pull[1]->value(),pull[2]->value()};}
    void submit(){
        ++generation;save->setEnabled(false);
        result.reset();error.clear();
        view->setFacetColors({});view->setSelected(false);
        prompt->setText("Checking slopes and exit paths…");headline->setText("Computing area…");
        details->clear();info->clear();bar->stats={};bar->update();
        for(int i=0;i<4;i++){areas[i]->setText("–");shares[i]->setText("–");}
        for(int i=0;i<3;i++){
            axis[i]->setChecked(false);axis[i]->setText(QString(QChar('X'+i))+"   …");
        }
        inspect(0);
        debounce.start(100);
    }
    void start(){
        if(running)return;
        worker.body=body();worker.threshold=angle->value();
        worker.pull=direction();worker.generation=generation;
        worker.error.clear();worker.result={};
        running=true;worker.start();
    }
    void finish(){
        worker.wait();running=false;
        if(worker.generation!=generation){debounce.start(0);return;}
        if(!worker.error.isEmpty()){
            error=worker.error;prompt->setText(error);headline->setText("No result");return;
        }
        result=std::move(worker.result.analysis);
        const auto& s=result->total;
        view->setFacetColors(paintMap(*result,problems->isChecked()));
        const auto d=result->direction;
        for(int i=0;i<3;i++){
            const double dot=d.x*world[i].x+d.y*world[i].y+d.z*world[i].z;
            axis[i]->setChecked(std::abs(dot)>.999999999);
            axis[i]->setText(QString(QChar('X'+i))+"   "+num(worker.result.axisReview[i],2)+"%");
        }
        headline->setText(percent(review(s))+"   to review");
        details->setText(num(s.areas[2]+s.areas[3])+" of "+num(s.area)+" mm²");
        bar->stats=s;bar->update();
        for(int i=0;i<4;i++){
            areas[i]->setText(num(s.areas[i]));
            shares[i]->setText(percent(100*s.areas[i]/s.area));
        }
        auto status=QString("Pull    %1     •     %2 faces").arg(vectorText(d)).arg(result->faces.size());
        status+=result->facetNormalCount?QString("     •     %1 mesh normals").arg(result->facetNormalCount):"     •     B-rep normals";
        info->setText(status);
        prompt->setText("Review shallow and blocked areas separately before choosing a pull direction.");
        inspect(0);save->setEnabled(true);
    }
    void selectPart(){
        view->setGeometryData(body());
        cut->setCurrentIndex(0);view->orient("Iso");
        submit();
    }
    void setDirection(Vec v){
        int i=0;
        for(double value:{v.x,v.y,v.z}){
            QSignalBlocker block(pull[i]);pull[i++]->setValue(value);
        }
        submit();
    }
    void inspect(int face){
        normal.reset();align->setEnabled(false);
        if(!result||face<1||face>int(result->faces.size())){
            faceTitle->setText("Pick a surface");
            faceNotes->setText("Click a face to check its signed angle range and blocked area. Drag to orbit. Scroll to zoom.");
            return;
        }
        const auto& stats=result->faces[face-1];
        faceTitle->setText(QString("Face %1    /    %2 mm²").arg(face).arg(num(stats.area)));
        if(!stats.count){faceNotes->setText("No drawable triangles.");return;}
        const int blocker=stats.sampleBlocker;
        // A curved face has no unique pull normal. Only accept coplanar facets.
        for(const auto& t:body()->triangles){
            if(t.face!=face)continue;
            if(!normal)normal=t.normal;
            else if(t.normal.x*normal->x+t.normal.y*normal->y+t.normal.z*normal->z<1.-1.e-10){
                normal.reset();break;
            }
        }
        align->setEnabled(normal.has_value());
        auto range=num(stats.minAngle,2)+"°";
        if(stats.maxAngle-stats.minAngle>.005)range+=" to "+num(stats.maxAngle,2)+"°";
        auto note=range+"    •    "+percent(review(stats))+" to review\nShallow "+num(stats.areas[2])+" mm²     Blocked "+num(stats.areas[3])+" mm²";
        if(blocker)note+=QString("\nA ray hit face %1 on this part.").arg(blocker);
        faceNotes->setText(note);
    }
    void publish(){
        if(!result)return;
        QString filter="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export draft analysis","draft",filter+";;CSV faces (*.csv);;JSON report (*.json)",&filter);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=filter.startsWith("PNG")?".png":filter.startsWith("CSV")?".csv":".json";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            const int id=part->currentIndex()+1;
            if(path.endsWith(".png",Qt::CaseInsensitive))saveImage(draftSheet(body(),name(),id,*result),path);
            else exportDraft(*result,id,name(),path);
            prompt->setText("Saved "+QFileInfo(path).fileName());
        }catch(const std::exception& e){QMessageBox::warning(this,"Export draft analysis",QString::fromUtf8(e.what()));}
    }
    void buildPanel(QVBoxLayout* controls){
        controls->setSpacing(8);controls->setContentsMargins(17,12,17,14);
        controls->addWidget(text("WORLD PULL    /    AREA TO REVIEW","section"));
        auto axes=new QHBoxLayout;
        for(int i=0;i<3;i++){
            auto button=axis[i]=new QPushButton;
            button->setCheckable(true);button->setAutoDefault(false);
            button->setStyleSheet("QPushButton{padding:5px 3px;} QPushButton:checked {background:#155772;color:white; border:1px solid #155772;}");
            button->setToolTip("Apply this axis. Percentage includes shallow and blocked area.");
            axes->addWidget(button,1);
            connect(button,&QPushButton::clicked,this,[this,i]{setDirection(world[i]);});
        }
        controls->addLayout(axes);
        auto vector=new QHBoxLayout;
        for(int i=0;i<3;i++){
            auto box=pull[i]=new Coordinate;
            box->setStyleSheet("padding:3px 4px; font-size:12px;");
            box->setAlignment(Qt::AlignCenter);
            box->setRange(-999,999);box->setDecimals(6);box->setButtonSymbols(QAbstractSpinBox::NoButtons);box->setSingleStep(.1);box->setKeyboardTracking(false);
            box->setValue(i==2?1:0);box->setMinimumWidth(54);
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            box->setAccessibleName("Pull "+QString(QChar('X'+i)));
            box->setToolTip("World "+QString(QChar('X'+i))+" component of the pull vector.");
            vector->addWidget(box,1);
            connect(box,&QDoubleSpinBox::valueChanged,this,[this]{submit();});
        }
        auto flip=new QPushButton("Flip");flip->setAutoDefault(false);
        vector->addWidget(flip);
        connect(flip,&QPushButton::clicked,this,[this]{const auto d=direction();setDirection({-d.x,-d.y,-d.z});});
        controls->addLayout(vector);
        auto min=new QHBoxLayout;
        min->addWidget(text("Shallow if  |angle| ≤"),1);
        angle->setRange(0,45);angle->setDecimals(2);angle->setSuffix("°");angle->setValue(3);angle->setSingleStep(.5);
        angle->setKeyboardTracking(false);min->addWidget(angle);controls->addLayout(min);
        connect(angle,&QDoubleSpinBox::valueChanged,this,[this]{submit();});
        controls->addSpacing(7);
        headline->setStyleSheet("color:#15364a; font-size:23px; font-weight:700;");
        controls->addWidget(headline);controls->addWidget(details);
        bar->setFixedHeight(10);controls->addWidget(bar);
        auto grid=new QGridLayout;
        grid->setColumnStretch(1,1);grid->setVerticalSpacing(9);
        grid->addWidget(text("Surface","muted"),0,0,1,2);
        grid->addWidget(text("mm²","muted"),0,2,Qt::AlignRight);
        grid->addWidget(text("Share","muted"),0,3,Qt::AlignRight);
        for(int i=0;i<4;i++){
            auto mark=new QWidget;mark->setFixedSize(12,12);
            mark->setStyleSheet("border-radius:3px;background:"+palette4[i].name()+";");
            auto title=text(caption[i]);title->setToolTip(hint[i]);mark->setToolTip(hint[i]);
            grid->addWidget(mark,i+1,0);grid->addWidget(title,i+1,1);
            grid->addWidget(areas[i]=text(""),i+1,2,Qt::AlignRight);
            grid->addWidget(shares[i]=text("","stat"),i+1,3,Qt::AlignRight);
        }
        controls->addLayout(grid);controls->addSpacing(6);
        prompt->setWordWrap(true);prompt->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        controls->addWidget(prompt);
        controls->addStretch();
        auto note=text("One ray per non-shallow triangle centre. This checks only the selected part. Confirm tooling independently.","muted");
        note->setWordWrap(true);controls->addWidget(note);
    }
public:
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected):QDialog(parent),assembly(a),build(b){
        setWindowTitle("Draft analysis   /   Zerix");
        resize(1100,738);
        auto layout=new QVBoxLayout(this);layout->setSpacing(0);layout->setContentsMargins(0,0,0,0);
        auto header=new QWidget;header->setStyleSheet("QWidget#draftTop{background:#122c3e;}");
        header->setObjectName("draftTop");
        auto top=new QHBoxLayout(header);top->setContentsMargins(16,12,16,12);
        auto title=text("Draft analysis");title->setStyleSheet("font-weight:600; font-size:19px;color:white;");
        auto context=text("MOLD DESIGN   /  ");context->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        top->addWidget(context);top->addWidget(title);top->addStretch();
        for(int i=0;i<int(a.parts.size());++i)
            part->addItem(QString("%1    /    ").arg(i+1,2,10,QChar('0'))+a.parts[i].name);
        part->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        part->setMinimumContentsLength(16);part->setFixedWidth(310);
        part->setCurrentIndex(std::clamp(selected,0,int(a.parts.size())-1));
        top->addWidget(part);layout->addWidget(header);
        auto row=new QHBoxLayout;row->setSpacing(0);layout->addLayout(row,1);
        auto panel=new QVBoxLayout;panel->setSpacing(0);row->addLayout(panel,1);
        auto tools=new QHBoxLayout;tools->setContentsMargins(10,8,10,8);tools->setSpacing(6);
        auto button=[&](QString label,auto fn){
            auto b=new QPushButton(label);b->setAutoDefault(false);tools->addWidget(b);
            connect(b,&QPushButton::clicked,this,fn);
        };
        button("Iso",[this]{view->orient("Iso");});
        button("Front",[this]{view->orient("Front");});
        for(int sign:{1,-1})button(sign==1?"+ Pull":"− Pull",[this,sign]{
            if(result){auto d=result->direction;look(*view,{sign*d.x,sign*d.y,sign*d.z});}
        });
        button("Fit",[this]{view->fitAll();});
        tools->addStretch();
        cut->addItems({"Full part","X section","Y section","Z section"});tools->addWidget(cut);
        connect(cut,&QComboBox::currentIndexChanged,this,[this](int i){
            view->setSection(i-1,.5);inspect(0);
        });
        panel->addLayout(tools);
        prepareView(*view);panel->addWidget(view,1);
        view->onPick=[this](int face){inspect(face);};
        auto face=new QVBoxLayout;face->setContentsMargins(17,11,17,8);face->setSpacing(2);
        auto labels=new QHBoxLayout;labels->addWidget(faceTitle,1);
        align->setAutoDefault(false);
        align->setToolTip("Pick a flat face to align the pull to its outward normal.");
        connect(align,&QPushButton::clicked,this,[this]{if(normal)setDirection(*normal);});
        labels->addWidget(align);labels->addSpacing(10);labels->addWidget(problems);face->addLayout(labels);
        faceNotes->setWordWrap(true);faceNotes->setMinimumHeight(52);face->addWidget(faceNotes);
        panel->addLayout(face);
        connect(problems,&QCheckBox::toggled,this,[this](bool b){
            if(result)view->setFacetColors(paintMap(*result,b));
        });
        auto scroll=new QScrollArea;scroll->setFixedWidth(355);scroll->setFrameShape(QFrame::NoFrame);
        auto sidebar=new QWidget;sidebar->setStyleSheet("QWidget#draftBody {background:white;}");sidebar->setObjectName("draftBody");
        buildPanel(new QVBoxLayout(sidebar));
        scroll->setWidget(sidebar);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,8,16,10);footer->setSpacing(8);
        footer->addWidget(info,1);footer->addWidget(save);save->setObjectName("primary");save->setAutoDefault(false);
        auto close=new QPushButton("Close");close->setAutoDefault(false);footer->addWidget(close);layout->addLayout(footer);
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(part,&QComboBox::currentIndexChanged,this,[this]{selectPart();});
        debounce.setSingleShot(true);
        connect(&debounce,&QTimer::timeout,this,[this]{start();});
        connect(&worker,&QThread::finished,this,[this]{finish();});
        selectPart();
        QTimer::singleShot(0,this,[this]{view->fitAll();});
    }
    ~Panel() override {worker.requestInterruption();worker.wait();}
    void check(const QString& picture,bool sheet){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Draft dialog regression.");};
        auto settle=[&]{
            QElapsedTimer clock;clock.start();
            while((running||debounce.isActive())&&clock.elapsed()<30000){
                qApp->processEvents();QThread::msleep(3);
            }
            qApp->processEvents();ensure(!running&&!debounce.isActive());
        };
        show();settle();
        ensure(result&&save->isEnabled());
        auto initial=result->total;
        for(auto area:initial.areas)ensure(area>0);
        ensure(result->faces.size()==19&&initial.areas[3]>1300&&initial.areas[3]<1500);
        if(!picture.isEmpty()){
            if(sheet)saveImage(draftSheet(body(),name(),1,*result),picture);
            else saveImage(grab().toImage(),picture);
            return;
        }
        inspect(7);ensure(!align->isEnabled());
        inspect(6);ensure(faceNotes->text().contains("ray hit")&&align->isEnabled());
        align->click();settle();ensure(result&&result->direction.z>.999999);
        axis[0]->click();settle();ensure(result&&result->direction.x==1);
        angle->setValue(1);setDirection({0,0,0});settle();ensure(!error.isEmpty()&&!result&&!save->isEnabled());
        angle->setValue(3);setDirection({1,1,1});settle();ensure(result&&result->direction.x>.57);
        setDirection({0,0,-1});settle();
        ensure(result&&std::abs(initial.areas[0]-result->total.areas[1])<1.e-6);
        auto baseline=view->grab().toImage();
        problems->setChecked(true);ensure(view->grab().toImage()!=baseline);
        cut->setCurrentIndex(2);ensure(!view->grab().isNull());
        auto page=draftSheet(body(),name(),1,*result);ensure(page.size()==QSize(1800,1090));
        reject();
    }
};
}
void showDraftDialog(QWidget* parent,const Assembly& a,const Build& b,int selected){
    if(a.parts.empty()||b.world.size()!=a.parts.size())throw std::runtime_error("Choose a valid component.");
    Panel dialog(parent,a,b,selected);
    dialog.exec();
}
void testDraftDialog(const QString& picture,bool sheet){
    auto a=draftDemo();auto b=rebuild(a);
    Panel dialog(nullptr,a,b,0);
    dialog.check(picture,sheet);
}
}
