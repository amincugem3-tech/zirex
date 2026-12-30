#include "WallDialog.h"
#include "WallSizes.h"
#include "adapters/WallVariants.h"
#include "Viewport.h"
#include "adapters/HousingDemo.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
const std::array<QColor,4> colors{QColor("#ef475e"),QColor("#13b597"),QColor("#4479dc"),QColor("#93a2b3")};
const QStringList titles{"Thin","In range","Thick","Unresolved"};
const QStringList tips{"Below the minimum thickness.","Between the two limits, including equality.",
    "Above the maximum thickness.","No accepted opposing surface at the first intersection."};
const QColor navy("#132f43"),ink("#18374c"),muted("#526e84"),aqua("#77e2d6");
QString number(double n,int places=2){
    if(n!=0 && (std::abs(n)<.5*std::pow(.1,places)||std::abs(n)>=1.e8))return QString::number(n,'g',4);
    return QLocale(QLocale::English).toString(n,'f',places);
}
QString percent(double area,double total){
    if(total<=0)return "–";
    const auto value=area/total*100;
    return value>0&&value<.005?"<0.01%":number(value)+"%";
}
double measuredArea(const WallStats& s){return s.areas[0]+s.areas[1]+s.areas[2];}
QString minimum(const WallStats& s){return s.measured?number(s.minMm,3)+" mm":"Unresolved";}
std::vector<QColor> paintMap(const WallAnalysis& analysis,int filter=-1){
    const QColor pale("#ccd6e0");
    std::vector<QColor> map;
    map.reserve(analysis.samples.size());
    for(const auto& ray:analysis.samples){
        const int i=int(ray.kind);
        map.push_back(filter<0||filter==i?colors[i]:pale);
    }
    return map;
}
void setup(Viewport& view,Body body){
    view.setGrid(false);view.setDimensions(false);
    view.setGeometryData(body);
    view.orient("Iso");
}
void mark(Viewport& view,const WallAnalysis& a,int index){
    if(index<0){view.clearWitness();return;}
    const auto& sample=a.samples.at(index);
    view.setWitness(sample.from,sample.to);
}
void saveImage(const QImage& image,QString path){
    QSaveFile file(path);
    if(!file.open(QFile::WriteOnly)||!image.save(&file,"PNG")||!file.commit())
        throw std::runtime_error("Cannot save the wall thickness sheet.");
}
void bar(QPainter& p,QRect rect,const WallStats& stats){
    if(stats.area<=0){p.fillRect(rect,QColor("#e4edf4"));return;}
    int offset=0;
    double sum=0;
    for(int i=0;i<4;i++){
        sum+=stats.areas[i];
        const int end=i==3?rect.width():qRound(rect.width()*sum/stats.area);
        p.fillRect(rect.left()+offset,rect.top(),end-offset,rect.height(),colors[i]);
        offset=end;
    }
}
// The same labels and proportions are used on screen and on the exported sheet.
void paintKey(QPainter& p,QRect r,const WallStats& stats,int scale){
    p.save();p.translate(r.topLeft());p.scale(scale,scale);
    const int w=r.width()/scale;
    auto put=[&](int left,int top,int width,QString value,bool right=false,bool bold=false,QColor color=ink){
        QFont font=p.font();font.setPixelSize(13);font.setBold(bold);p.setFont(font);p.setPen(color);
        p.drawText(QRect(left,top,width,22),Qt::AlignVCenter|(right?Qt::AlignRight:Qt::AlignLeft),
            p.fontMetrics().elidedText(value,Qt::ElideRight,width));
    };
    bar(p,{0,0,w,10},stats);
    put(0,17,110,"Surface",false,false,muted);
    put(110,17,w-190,"Area  /  mm²",true,false,muted);
    put(w-76,17,76,"Share",true,false,muted);
    for(int i=0;i<4;i++){
        const int y=43+i*27;
        p.fillRect(0,y+5,12,12,colors[i]);
        put(20,y,97,titles[i]);
        put(116,y,w-196,number(stats.areas[i],1),true);
        put(w-74,y,74,percent(stats.areas[i],stats.area),true,true);
    }
    p.restore();
}
}

QImage wallSheet(Body body,const QString& name,int id,const WallAnalysis& a){
    Viewport view;
    setup(view,body);
    view.setFacetColors(paintMap(a));
    const auto& s=a.total;
    QImage page(1800,1120,QImage::Format_RGB32);
    if(page.isNull())throw std::runtime_error("Not enough memory to create the wall report.");
    page.fill(QColor("#e4ecf1"));
    QPainter p(&page);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto label=[&](int x,int y,int w,int h,QString value,int px,QColor color,bool bold=false,bool right=false){
        QFont f=view.font();f.setPixelSize(px);f.setWeight(bold?QFont::DemiBold:QFont::Normal);
        p.setFont(f);p.setPen(color);
        p.drawText(QRect(x,y,w,h),Qt::AlignAbsolute|Qt::AlignVCenter|Qt::TextSingleLine|
                   (right?Qt::AlignRight:Qt::AlignLeft),p.fontMetrics().elidedText(value.simplified(),Qt::ElideRight,w));
    };
    p.fillRect(0,0,1800,118,navy);
    p.drawImage(QRect(26,21,76,76),QImage(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
    label(114,12,154,90,"ZERIX",34,Qt::white,true);
    p.fillRect(264,24,2,70,QColor("#365768"));
    label(302,17,940,32,QString(a.surface?"CAD SURFACES    /    WALL THICKNESS    /    PART %1":"DISPLAY MESH    /    WALL THICKNESS    /    PART %1").arg(id,2,10,QChar('0')),17,aqua,true);
    label(300,45,970,58,name,36,Qt::white,true);
    label(1270,17,496,32,"THICKNESS BAND",17,aqua,true,true);
    label(1270,47,496,54,number(a.lower,3)+" – "+number(a.upper,3)+" mm",28,Qt::white,true,true);
    auto shot=[&](QRect rect,QString title,QString detail){
        view.resize(rect.width(),rect.height()-57);view.fitAll();
        const auto images=view.renderShots({{view.cameraPose(),view.size()}});
        p.fillRect(rect,Qt::white);
        p.drawImage(rect.topLeft(),images[0]);
        label(rect.x()+22,rect.bottom()-56,rect.width()-44,54,title,21,ink,true);
        label(rect.x()+22,rect.bottom()-56,rect.width()-44,54,detail,18,muted,false,true);
    };
    mark(view,a,s.thinnest);
    QString pair="No accepted ray";
    if(s.thinnest>=0)pair=QString("Face %1   →   Face %2").arg(body->triangles[s.thinnest].face).arg(a.samples[s.thinnest].opposite);
    shot({26,142,944,805},"01    /    Minimum sample",pair);
    view.clearWitness();view.setSection(1,.5,true);
    auto pose=view.cameraPose();pose.azimuth=.3;pose.elevation=.26;
    view.restoreCamera(pose,false);
    shot({988,142,786,428},"02    /    Y section","Midplane   •   hatched cut");
    p.fillRect(988,588,786,465,Qt::white);
    label(1024,608,397,54,"Thin surface",30,ink,true);
    label(1410,602,330,66,percent(s.areas[0],s.area),38,ink,true,true);
    paintKey(p,{1024,685,714,302},s,2);
    label(1024,984,710,46,percent(measuredArea(s),s.area)+" measured by surface area",20,muted);
    p.fillRect(26,963,944,90,Qt::white);
    const QStringList metrics{"MINIMUM","AREA-WEIGHTED MEAN","MAXIMUM"};
    const QStringList values{minimum(s),s.measured?number(s.weightedSum/measuredArea(s),3)+" mm":"–",
                             s.measured?number(s.maxMm,3)+" mm":"–"};
    for(int i=0;i<3;i++){
        label(51+310*i,971,290,26,metrics[i],16,muted,true);
        label(51+310*i,998,290,47,values[i],26,ink,true);
    }
    label(26,1060,1740,48,QString("%1 / %2 inward rays accepted.   All areas are estimates.   Local chords can miss small features or cross a solid core.   Verify before production.").arg(s.measured).arg(s.count),18,muted);
    p.end();
    return page;
}

namespace {
QLabel* text(QString value,QString role={}){
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
class Key final:public QWidget{
public:
    WallStats stats;
    Key(){setFixedHeight(152);setToolTip(titles.join("   /   ")+"\n"+tips.join("\n"));}
    void paintEvent(QPaintEvent*)override{QPainter p(this);paintKey(p,rect(),stats,1);}
};
class Worker final:public QThread{
public:
    Body part;
    std::optional<WallAnalysis> report,reference;
    bool surface=false;
    QString error;
    void run()override{
        try{
            if(surface){
                report=analyzeSurfaceWall(*part,3,7);
                // The reference is optional. Its absence must never replace a CAD result.
                try{reference=analyzeWall(*part,3,7);}catch(const std::runtime_error&){reference.reset();}
            }else report=analyzeWall(*part,3,7);
        }
        catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="Cannot inspect wall thickness on this part.";}
    }
};
class Panel final:public QDialog{
    const Assembly& assembly;
    const Build& build;
    QComboBox *part=new QComboBox,*cut=new QComboBox,*filter=new QComboBox,*method=new QComboBox;
    QDoubleSpinBox *lower=new QDoubleSpinBox,*upper=new QDoubleSpinBox;
    QSlider* slice=new QSlider(Qt::Horizontal);
    QSpinBox* faceId=new QSpinBox;
    QPushButton *save=new QPushButton("Export…"),*compare=new QPushButton("Compare sizes…"),
                *thinnest=new QPushButton("Find minimum");
    Viewport* view=new Viewport;
    Key* key=new Key;
    QLabel *headline=text("","heading"),*details=text("","muted"),*info=text("","muted"),
           *prompt=text("","note"),*faceTitle=text("","heading"),*faceNotes=text("","muted"),
           *mean=text("","stat"),*maxLabel=text("","stat");
    QLabel* comparison=text("","note");
    Worker worker;
    bool running=false,valid=false,editable=false;
    std::optional<WallAnalysis> report;
    Body body()const{return build.world.at(part->currentIndex());}
    QString name()const{return assembly.parts.at(part->currentIndex()).name;}
    void recolor(){
        if(valid)view->setFacetColors(paintMap(*report,filter->currentIndex()-1));
    }
    void inspect(int face){
        view->clearWitness();
        if(!valid||face<1||face>int(report->faces.size())){
            faceTitle->setText("Select a face to inspect");
            faceNotes->setText("The line marks the shortest accepted sample on the selected face, even through hidden surfaces.");
            return;
        }
        const auto& stat=report->faces[face-1];
        QSignalBlocker block(faceId);faceId->setValue(face);
        auto title=QString("Face %1").arg(face);
        if(stat.thinnest>=0){
            const auto& sample=report->samples.at(stat.thinnest);
            mark(*view,*report,stat.thinnest);
            title+=QString("   →   Face %1      /      %2").arg(sample.opposite).arg(minimum(stat));
        }else title+="    /    Unresolved";
        faceTitle->setText(title);
        faceNotes->setText(QString("%1 of %2 rays accepted    •    %3 thin surface    •    %4 unresolved")
           .arg(stat.measured).arg(stat.count).arg(percent(stat.areas[0],stat.area),percent(stat.areas[3],stat.area)));
    }
    void findMinimum(){
        if(!valid||report->total.thinnest<0)return;
        view->setSelected(false);
        filter->setCurrentIndex(0);
        cut->setCurrentIndex(0);
        view->orient("Iso");
        inspect(body()->triangles[report->total.thinnest].face);
    }
    void disable(QString message){
        valid=false;comparison->hide();
        for(auto b:{save,compare,thinnest})b->setEnabled(false);
        faceId->setEnabled(false);filter->setEnabled(false);
        view->setFacetColors({});view->setSelected(false);
        headline->setText("No measurement");details->clear();info->clear();
        mean->setText("–");maxLabel->setText("–");prompt->setText(message);
        key->stats={};key->update();inspect(0);
    }
    void classify(bool initial=false){
        if(!report)return;
        try{
            const double lo=lower->value(),hi=upper->value();
            if(lo!=report->lower||hi!=report->upper)reclassifyWall(*report,*body(),lo,hi);
            const auto& s=report->total;
            valid=true;
            save->setEnabled(true);compare->setEnabled(editable);thinnest->setEnabled(s.measured>0);
            faceId->setEnabled(true);filter->setEnabled(true);
            headline->setText(minimum(s));
            details->setText(percent(measuredArea(s),s.area)+" measured by surface area");
            mean->setText(s.measured?number(s.weightedSum/measuredArea(s),3)+" mm":"–");
            maxLabel->setText(s.measured?number(s.maxMm,3)+" mm":"–");
            key->stats=s;key->update();
            info->setText(QString("%1 faces    •    %2 / %3 rays accepted    •    %4 facet normals")
                .arg(report->faces.size()).arg(s.measured).arg(s.count).arg(report->facetNormalCount));
            if(report->surface&&worker.reference){
                auto& mesh=*worker.reference;
                if(mesh.lower!=lo||mesh.upper!=hi)reclassifyWall(mesh,*body(),lo,hi);
                comparison->setText("DISPLAY MESH    /    SAME LIMITS\nMinimum    "+minimum(mesh.total)+
                    "      Thin    "+percent(mesh.total.areas[0],mesh.total.area));
                comparison->show();
            }
            prompt->setText(report->surface?"CAD endpoints on trimmed faces. Edge hits and ambiguous rays remain unresolved.":
                "Each ray stops at the first surface. Grey areas have no reliable opposite wall.");
            recolor();
            if(initial)findMinimum();
            else inspect(faceId->value());
        }catch(const std::exception& e){disable(QString::fromUtf8(e.what()));}
    }
    void load(){
        method->setEnabled(false);worker.surface=method->currentIndex()==1;
        worker.reference.reset();
        disable(worker.surface?"Intersecting CAD surfaces…":"Tracing inward normals…");
        report.reset();worker.report.reset();worker.error.clear();
        worker.part=body();part->setEnabled(false);
        setup(*view,body());cut->setCurrentIndex(0);filter->setCurrentIndex(0);
        faceId->setRange(1,body()->faces);
        running=true;worker.start();
    }
    void finish(){
        worker.wait();running=false;part->setEnabled(true);method->setEnabled(true);
        if(!worker.error.isEmpty()){disable(worker.error);return;}
        report=std::move(worker.report);classify(true);
    }
    void section(){
        const int axis=cut->currentIndex()-1;
        slice->setEnabled(axis>=0);
        view->setSection(axis,slice->value()/100.,axis==1);
        // Keep the witness so a user can cut through its location.
    }
    void publish(){
        if(!valid)return;
        QString format="PNG sheet (*.png)";
        auto path=QFileDialog::getSaveFileName(this,"Export wall thickness","wall",format+";;CSV faces (*.csv);;JSON report (*.json)",&format);
        if(path.isEmpty())return;
        if(QFileInfo(path).suffix().isEmpty()){
            path+=format.startsWith("PNG")?".png":format.startsWith("CSV")?".csv":".json";
            if(QFileInfo::exists(path)&&QMessageBox::question(this,"Replace file?","Replace "+path+"?")!=QMessageBox::Yes)return;
        }
        try{
            const int id=part->currentIndex()+1;
            if(path.endsWith(".png",Qt::CaseInsensitive))saveImage(wallSheet(body(),name(),id,*report),path);
            else exportWall(*report,id,name(),path);
            prompt->setText("Saved "+QFileInfo(path).fileName());
        }catch(const std::exception& e){QMessageBox::warning(this,"Export wall thickness",QString::fromUtf8(e.what()));}
    }
    void buildPanel(QVBoxLayout* controls){
        controls->setSpacing(7);controls->setContentsMargins(19,12,19,12);
        controls->addWidget(text("THICKNESS BAND    /    mm","section"));
        auto limits=new QGridLayout;
        limits->setVerticalSpacing(4);
        for(int i=0;i<2;++i){
            auto spin=i?upper:lower;
            spin->setDecimals(3);spin->setRange(.001,100000);spin->setSingleStep(.25);
            spin->setValue(i?7.:3.);spin->setKeyboardTracking(false);
            auto caption=i?"Upper limit":"Lower limit";
            spin->setAccessibleName(caption);
            limits->addWidget(text(caption,"muted"),0,i);
            limits->addWidget(spin,1,i);
            connect(spin,&QDoubleSpinBox::valueChanged,this,[this]{classify();});
        }
        controls->addLayout(limits);
        controls->addWidget(text("MINIMUM SAMPLE","section"));
        headline->setStyleSheet("color:#17394d; font-size:25px; font-weight:700;");
        controls->addWidget(headline);controls->addWidget(details);
        auto stats=new QGridLayout;
        stats->addWidget(text("Weighted mean","muted"),0,0);
        stats->addWidget(text("Maximum","muted"),0,1);
        stats->addWidget(mean,1,0);stats->addWidget(maxLabel,1,1);
        controls->addLayout(stats);controls->addSpacing(8);controls->addWidget(key);
        filter->addItem("All surfaces");
        for(int i=0;i<4;i++){
            filter->addItem("Emphasize   /   "+titles[i]);
            filter->setItemData(i+1,tips[i],Qt::ToolTipRole);
        }
        connect(filter,&QComboBox::currentIndexChanged,this,[this]{recolor();});
        controls->addWidget(filter);
        comparison->setWordWrap(true);
        comparison->setStyleSheet("background:#e2f5ef;color:#135b54;padding:10px;font-weight:600;");
        comparison->hide();controls->addWidget(comparison);controls->addStretch();
        prompt->setWordWrap(true);prompt->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        controls->addWidget(prompt);
        auto note=text("Lengths are sampled through this part. Confirm local thickness before manufacturing.","muted");
        note->setWordWrap(true);controls->addWidget(note);
    }
    void compareSizes(){
        if(!valid||!editable)return;
        try{
            proposal=compareWallSizes(this,assembly,part->currentIndex()+1,report->lower,report->upper,report->surface);
            if(proposal)accept();
        }catch(const std::exception& e){QMessageBox::warning(this,"Compare sizes",QString::fromUtf8(e.what()));}
    }
public:
    std::optional<Assembly> proposal;
    Panel(QWidget* parent,const Assembly& a,const Build& b,int selected):QDialog(parent),assembly(a),build(b){
        setWindowTitle("Wall thickness   /   Zerix");
        resize(1120,760);
        editable=std::any_of(a.parameters.begin(),a.parameters.end(),[](const auto& p){return p.expression.isEmpty();});
        auto layout=new QVBoxLayout(this);layout->setSpacing(0);layout->setContentsMargins(0,0,0,0);
        auto header=new QWidget;header->setStyleSheet("QWidget#wallTop{background:#122c3e;}");
        header->setObjectName("wallTop");
        auto top=new QHBoxLayout(header);top->setContentsMargins(16,12,16,12);
        auto title=text("Wall thickness");title->setStyleSheet("font-weight:600; font-size:19px;color:white;");
        auto context=text("INSPECTION   /  ");context->setStyleSheet("color:#7ce1db;font-size:12px;font-weight:600;");
        top->addWidget(context);top->addWidget(title);top->addStretch();
        for(int i=0;i<int(a.parts.size());++i)
            part->addItem(QString("%1    /    ").arg(i+1,2,10,QChar('0'))+a.parts[i].name);
        part->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        part->setMinimumContentsLength(16);part->setFixedWidth(310);
        part->setCurrentIndex(std::clamp(selected,0,int(a.parts.size())-1));
        method->addItems({"Display mesh","CAD surfaces"});method->setMinimumWidth(166);
        method->setAccessibleName("Wall measurement method");
        method->setToolTip("CAD surfaces uses the trimmed solid at sample points and keeps area estimates from the mesh.");
        top->addWidget(method);top->addWidget(part);layout->addWidget(header);
        auto row=new QHBoxLayout;row->setSpacing(0);layout->addLayout(row,1);
        auto panel=new QVBoxLayout;panel->setSpacing(0);row->addLayout(panel,1);
        auto tools=new QHBoxLayout;tools->setContentsMargins(10,8,10,8);tools->setSpacing(6);
        for(QString label:{"Iso","Front","Top","Fit"}){
            auto b=new QPushButton(label);b->setAutoDefault(false);tools->addWidget(b);
            connect(b,&QPushButton::clicked,this,[this,label]{if(label=="Fit")view->fitAll();else view->orient(label);});
        }
        tools->addStretch();cut->addItems({"Full part","X section","Y section","Z section"});
        tools->addWidget(cut);slice->setRange(1,99);slice->setValue(50);slice->setEnabled(false);
        slice->setAccessibleName("Section position");slice->setMaximumWidth(185);tools->addWidget(slice);
        connect(cut,&QComboBox::currentIndexChanged,this,[this]{section();});
        connect(slice,&QSlider::valueChanged,this,[this]{section();});
        panel->addLayout(tools);panel->addWidget(view,1);
        view->onPick=[this](int id){inspect(id);};
        auto face=new QVBoxLayout;face->setContentsMargins(17,11,17,8);face->setSpacing(4);
        auto labels=new QHBoxLayout;labels->setSpacing(7);labels->addWidget(faceTitle,1);
        labels->addWidget(text("Face","muted"));labels->addWidget(faceId);faceId->setKeyboardTracking(false);
        labels->addWidget(thinnest);face->addLayout(labels);
        faceNotes->setWordWrap(true);faceNotes->setMinimumHeight(36);
        face->addWidget(faceNotes);panel->addLayout(face);
        connect(faceId,&QSpinBox::valueChanged,this,[this](int id){view->setSelected(false);inspect(id);});
        connect(thinnest,&QPushButton::clicked,this,[this]{findMinimum();});
        auto scroll=new QScrollArea;scroll->setFixedWidth(373);scroll->setFrameShape(QFrame::NoFrame);
        auto sidebar=new QWidget;sidebar->setStyleSheet("QWidget#wallBody {background:white;}");sidebar->setObjectName("wallBody");
        buildPanel(new QVBoxLayout(sidebar));
        scroll->setWidget(sidebar);scroll->setWidgetResizable(true);row->addWidget(scroll);
        auto footer=new QHBoxLayout;footer->setContentsMargins(16,8,16,10);footer->setSpacing(8);
        info->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);footer->addWidget(info,1);
        auto close=new QPushButton("Close");
        for(auto b:{compare,save,close}){b->setAutoDefault(false);footer->addWidget(b);}
        thinnest->setAutoDefault(false);compare->setObjectName("primary");
        if(!editable)compare->setToolTip("Create a design parameter first with Ctrl+Shift+D.");
        layout->addLayout(footer);
        connect(compare,&QPushButton::clicked,this,[this]{compareSizes();});
        connect(save,&QPushButton::clicked,this,[this]{publish();});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        connect(method,&QComboBox::currentIndexChanged,this,[this]{load();});
        connect(part,&QComboBox::currentIndexChanged,this,[this]{load();});
        connect(&worker,&QThread::finished,this,[this]{finish();});
        load();
    }
    ~Panel()override{worker.wait();}
    void check(const QString& picture,bool sheet,bool surface){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Wall thickness dialog regression.");};
        show();QElapsedTimer clock;clock.start();
        while(running&&clock.elapsed()<30000){qApp->processEvents();QThread::msleep(3);}
        qApp->processEvents();
        ensure(!running&&valid&&save->isEnabled()&&compare->isEnabled());
        if(surface){
            ensure(!report->surface&&report->total.minMm<3&&report->total.areas[0]>0);
            method->setCurrentIndex(1);clock.restart();
            while(running&&clock.elapsed()<30000){qApp->processEvents();QThread::msleep(3);}
            qApp->processEvents();
            ensure(!running&&valid&&report->surface&&comparison->isVisible());
            ensure(std::abs(report->total.minMm-3)<1e-6&&report->total.areas[0]==0);
            faceId->setValue(12);
            ensure(faceTitle->text().contains("Face 24"));
            if(!picture.isEmpty()){saveImage(grab().toImage(),picture);return;}
            lower->setValue(3.01);ensure(valid&&report->total.areas[0]>0);
            lower->setValue(3);ensure(valid&&report->total.areas[0]==0);
            reject();return;
        }
        const auto initial=report->total;
        for(auto area:initial.areas)ensure(area>0);
        ensure(initial.minMm>1.98&&initial.minMm<2.01&&faceId->value()==12);
        ensure(faceTitle->text().contains("Face 24"));
        if(!picture.isEmpty()){
            if(sheet)saveImage(wallSheet(body(),name(),1,*report),picture);
            else saveImage(grab().toImage(),picture);
            return;
        }
        const auto baseline=view->grab().toImage();
        filter->setCurrentIndex(1);
        ensure(view->grab().toImage()!=baseline);
        cut->setCurrentIndex(2);slice->setValue(62);
        ensure(slice->isEnabled()&&!view->grab().isNull());
        upper->setValue(2);ensure(!valid&&!compare->isEnabled()&&!save->isEnabled());
        lower->setValue(1.5);ensure(valid&&report->total.areas[0]==0&&report->total.thinnest==initial.thinnest);
        upper->setValue(7);lower->setValue(3);thinnest->click();
        ensure(valid&&report->total.areas==initial.areas&&cut->currentIndex()==0&&filter->currentIndex()==0);
        ensure(view->grab().toImage()==baseline);
        faceId->setValue(2);ensure(faceTitle->text().contains("Unresolved"));
        auto page=wallSheet(body(),name(),1,*report);ensure(page.size()==QSize(1800,1120));
        reject();
    }
};
}
std::optional<Assembly> showWallDialog(QWidget* parent,const Assembly& a,const Build& b,int selected){
    if(a.parts.empty()||b.world.size()!=a.parts.size())throw std::runtime_error("Choose a valid component.");
    Panel dialog(parent,a,b,selected);
    if(dialog.exec()!=QDialog::Accepted)return {};
    return std::move(dialog.proposal);
}
void testWallDialog(const QString& picture,bool sheet,bool surface){
    auto a=housingDemo();
    if(surface)a=wallCandidate(a,"wall",3);
    auto b=rebuild(a);
    Panel dialog(nullptr,a,b,0);
    dialog.check(picture,sheet,surface);
}
}
