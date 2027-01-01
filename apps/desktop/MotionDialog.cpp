#include "MotionDialog.h"
#include "Viewport.h"
#include "adapters/Exchange.h"
#include "adapters/SceneGlb.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const char* role){
    auto l=new QLabel(text);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
QString format(double value){return QString::number(value,'f',2);}

class Timeline final:public QWidget{
    double time=0,duration=4;
    bool loop=true;
    int x(double f)const{return 22+qRound(f*(width()-44));}
    void seek(QPointF p){onSeek(std::clamp((p.x()-22)/std::max(1,width()-44),0.,1.));}
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)seek(e->position());}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)seek(e->position());}
    void keyPressEvent(QKeyEvent* e)override{
        switch(e->key()){
        case Qt::Key_Home:onSeek(0);break;
        case Qt::Key_End:onSeek(1);break;
        case Qt::Key_Left:case Qt::Key_Right:
            onSeek(std::clamp(time+(e->key()==Qt::Key_Left?-.01:.01),0.,1.));break;
        default:QWidget::keyPressEvent(e);
        }
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#f8fafc"));
        p.setPen(QPen(QColor(hasFocus()?"#3290a1":"#d7e2ea")));
        p.drawRect(rect().adjusted(0,0,-1,-1));
        auto font=p.font();font.setPixelSize(11);p.setFont(font);
        const int steps=width()<540?4:8;
        for(int i=0;i<=steps*5;++i){
            const int pos=x(double(i)/(steps*5));
            p.setPen(QPen(QColor("#c1d3df")));
            p.drawLine(pos,22,pos,i%5?26:68);
            if(i%5==0){
                p.setPen(QColor("#39546d"));
                p.drawText(QRect(pos-23,2,46,16),Qt::AlignCenter,format(duration*i/(steps*5)));
            }
        }
        QPolygonF path;path<<QPointF(x(0),62);
        if(loop)path<<QPointF(x(.5),30);
        path<<QPointF(x(1),loop?62:30);
        auto shade=path;shade<<QPointF(x(1),68)<<QPointF(x(0),68);
        p.setBrush(QColor(20,144,157,24));p.setPen(Qt::NoPen);p.drawPolygon(shade);
        p.setPen(QPen(QColor("#13768a"),2));p.drawPolyline(path);
        p.setBrush(QColor("#12758c"));
        for(auto point:path)p.drawEllipse(point,3,3);
        p.setPen(QPen(QColor("#ce5818"),2));p.drawLine(x(time),20,x(time),75);
        p.setBrush(QColor("#ce5818"));
        p.drawPolygon(QPolygonF{{double(x(time)-5),20},{double(x(time)+5),20},{double(x(time)),26}});
    }
public:
    std::function<void(double)> onSeek;
    Timeline(){setFixedHeight(78);setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
        setAccessibleName("Clip timeline. Seek with arrow keys or Home and End.");}
    void set(double at,double seconds,bool back){time=at;duration=seconds;loop=back;update();}
};

class ClipEditor final:public QDialog{
    const Assembly& source;
    const Build& initial;
    Viewport* view=new Viewport;
    Timeline* line=new Timeline;
    QComboBox *joint=new QComboBox,*mode=new QComboBox;
    QDoubleSpinBox* duration=new QDoubleSpinBox;
    QPushButton *play=new QPushButton("Play"),*save=new QPushButton("Export GLB…");
    QLabel *position=label("","stat"),*timer=label("","stat"),*details=label("","note"),
           *branch=label("","muted"),*status=label("","muted");
    QListWidget* parts=new QListWidget;
    QString resultPath;
    Vec low,high;
    double t=0,start=0;
    QElapsedTimer clock;
    QTimer tick;
    bool loop()const{return mode->currentIndex()==0;}
    int index()const{return joint->currentData().toInt();}
    void pause(){tick.stop();play->setText("Play");}
    void refresh(bool fit=false){
        try{
            Assembly frame=source;
            auto& c=frame.parts.at(index());
            const double fraction=loop()?1-std::abs(2*t-1):t;
            c.travel=std::lerp(c.lower,c.upper,fraction);
            const auto pose=rebuild(frame,&initial);
            auto mesh=std::make_shared<Geometry>(merged(pose));
            // Lock the camera to a fixed envelope so scrubbing never tracks the moving part.
            mesh->low=low;mesh->high=high;
            std::vector<QColor> colors;
            for(size_t i=0;i<frame.parts.size();++i)
                colors.insert(colors.end(),pose.world[i]->faces,QColor::fromRgb(frame.parts[i].rgb));
            view->setGeometryData(mesh,fit);view->setFaceColors(colors);
            timer->setText(format(t*duration->value())+"   /   "+format(duration->value())+" s");
            position->setText(format(c.travel)+(c.mate==4?"°":" mm"));
            line->set(t,duration->value(),loop());
            const auto segments=c.mate==4?std::ceil((c.upper-c.lower)/90.):1.;
            save->setEnabled(segments*(loop()?2:1)<=4096);
            status->setText(save->isEnabled()?"One animated joint   ·   Full assembly   ·   PBR colors   ·   Y up   ·   Metres":
                "Reduce angular travel to at most 4096 animation segments.");
        }catch(const std::exception& e){pause();save->setEnabled(false);status->setText(QString::fromUtf8(e.what()));}
    }
    void seek(double value){pause();t=value;refresh();}
    void choose(){
        pause();t=0;
        const int j=index();
        const auto& c=source.parts.at(j);
        const bool hinge=c.mate==4;
        details->setText(QString("%1    /    Local %2\n%3 to %4 %5")
            .arg(hinge?"Hinge":"Slider",c.axis,format(c.lower),format(c.upper),hinge?"°":"mm"));
        parts->clear();
        // Keep the entire slider range or hinge revolution in view, even off axis.
        const auto pivot=worldAnchor(source,initial,c.parent,c.target,c.hole,c.offset);
        const auto& r=initial.poses.at(c.parent).rotation;
        const int col=QStringList{"X","Y","Z"}.indexOf(c.axis);
        if(col<0)throw std::runtime_error("Invalid motion axis.");
        const Vec u{r[col],r[col+3],r[col+6]};
        low=initial.world.front()->low;high=initial.world.front()->high;
        auto include=[&](Vec p){
            low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
            high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
        };
        for(int i=0;i<int(source.parts.size());++i){
            const auto& g=*initial.world[i];
            include(g.low);include(g.high);
            int k=i;while(k>j)k=source.parts[k].parent;
            if(k!=j)continue;
            parts->addItem(QString("%1    %2").arg(i+1,2,10,QChar('0')).arg(source.parts[i].name));
            for(int bit=0;bit<8;++bit){
                Vec p{(bit&1)?g.high.x:g.low.x,(bit&2)?g.high.y:g.low.y,(bit&4)?g.high.z:g.low.z};
                if(!hinge){
                    for(double shift:{c.lower-c.travel,c.upper-c.travel})
                        include({p.x+shift*u.x,p.y+shift*u.y,p.z+shift*u.z});
                }else{
                    const double h=(p.x-pivot.x)*u.x+(p.y-pivot.y)*u.y+(p.z-pivot.z)*u.z;
                    const Vec center{pivot.x+h*u.x,pivot.y+h*u.y,pivot.z+h*u.z};
                    const double radius=std::hypot(p.x-center.x,p.y-center.y,p.z-center.z);
                    auto extent=[&](double v){return radius*std::sqrt(std::max(0.,1.-v*v));};
                    for(double s:{-1.,1.})
                        include({center.x+s*extent(u.x),center.y+s*extent(u.y),center.z+s*extent(u.z)});
                }
            }
        }
        branch->setText(QString("Moving parts    /    %1 of %2").arg(parts->count()).arg(source.parts.size()));
        refresh(true);
    }
    void write(){
        pause();
        QFileDialog dialog(this,"Export animated GLB","motion.glb","GLB animation (*.glb)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix("glb");
        if(dialog.exec()!=QDialog::Accepted)return;
        const auto path=dialog.selectedFiles().first();
        try{
            if(QFileInfo(path).suffix().toLower()!="glb")throw std::runtime_error("Use a .glb filename.");
            writeMotionGlb(source,initial,index(),duration->value(),loop(),nativePath(path));
            resultPath=path;accept();
        }catch(const std::exception& e){QMessageBox::warning(this,"Motion clip",QString::fromUtf8(e.what()));}
    }
public:
    ClipEditor(QWidget* parent,const Assembly& a,const Build& b,int selected)
        :QDialog(parent),source(a),initial(b){
        setWindowTitle("Motion clip   /   Zerix");
        resize(QSize(1100,670).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        auto layout=new QVBoxLayout(this);layout->setSpacing(10);layout->setContentsMargins(16,12,16,14);
        auto header=new QHBoxLayout;layout->addLayout(header);header->addWidget(label("Motion clip","heading"));
        auto title=label(a.title,"muted");title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(title,1);header->addWidget(label("GLTF  2.0    /    GLB","section"));
        auto row=new QHBoxLayout;layout->addLayout(row,1);auto left=new QVBoxLayout;row->addLayout(left,1);
        view->setDimensions(false);view->setMinimumSize(320,170);left->addWidget(view,1);
        auto bar=new QHBoxLayout;left->addLayout(bar);
        auto rewind=new QPushButton("Start");auto fit=new QPushButton("Fit");
        bar->addWidget(rewind);bar->addWidget(play);play->setMinimumWidth(75);
        bar->addWidget(timer);bar->addStretch();bar->addWidget(position);bar->addWidget(fit);
        left->addWidget(line);
        auto side=new QWidget;side->setFixedWidth(282);row->addWidget(side);
        auto panel=new QVBoxLayout(side);panel->setContentsMargins(8,0,0,0);panel->setSpacing(8);
        panel->addWidget(label("DRIVING JOINT","section"));
        for(int i=0;i<int(a.parts.size());++i)if(a.parts[i].mate>=4)
            joint->addItem(QString("%1   %2").arg(i+1,2,10,QChar('0')).arg(a.parts[i].name),i);
        joint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        joint->setCurrentIndex(joint->findData(selected));panel->addWidget(joint);
        panel->addWidget(details);
        panel->addWidget(label("PLAYBACK","section"));
        mode->addItems({"Out and back","One way"});panel->addWidget(mode);
        duration->setRange(.1,120);duration->setSuffix(" s");duration->setValue(4);duration->setSingleStep(.5);
        auto form=new QFormLayout;form->addRow("Total duration",duration);panel->addLayout(form);
        panel->addWidget(branch);parts->setSelectionMode(QAbstractItemView::NoSelection);
        parts->setStyleSheet("QListWidget{background:white;border:1px solid #d2e0eb;border-radius:4px;padding:4px} QListWidget::item{padding:4px}");
        panel->addWidget(parts,1);
        auto note=label("Playback uses joint limits. Check clearances separately with Travel study.","muted");
        note->setWordWrap(true);panel->addWidget(note);
        auto footer=new QHBoxLayout;layout->addLayout(footer);
        auto cancel=new QPushButton("Cancel");
        footer->addWidget(status,1);footer->addWidget(cancel);footer->addWidget(save);save->setObjectName("primary");
        for(auto button:{cancel,save,play,rewind,fit})button->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);connect(save,&QPushButton::clicked,this,[this]{write();});
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        connect(rewind,&QPushButton::clicked,this,[this]{seek(0);});
        connect(joint,&QComboBox::currentIndexChanged,this,[this]{choose();});
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{seek(t);});
        connect(duration,&QDoubleSpinBox::valueChanged,this,[this]{seek(t);});
        line->onSeek=[this](double f){seek(f);};
        connect(play,&QPushButton::clicked,this,[this]{
            if(tick.isActive()){pause();return;}
            if(t>=1)t=0;
            start=t;clock.restart();tick.start(40);play->setText("Pause");
        });
        connect(&tick,&QTimer::timeout,this,[this]{
            t=start+clock.elapsed()/(duration->value()*1000.);
            if(t>=1){if(loop())t=std::fmod(t,1.);else{t=1;pause();}}
            refresh();
        });
        choose();
    }
    QString run(){exec();return resultPath;}
    void check(const QString& screenshot){
        auto require=[](bool pass){if(!pass)throw std::runtime_error("Motion clip editor self-test failed.");};
        if(!screenshot.isEmpty())resize(1080,660);
        show();qApp->processEvents();view->fitAll();
        require(parts->count()==6&&save->isEnabled());
        play->click();require(tick.isActive());
        line->onSeek(.25);require(!tick.isActive()&&position->text()=="55.00 mm");
        mode->setCurrentIndex(1);require(position->text()=="27.50 mm");
        joint->setCurrentIndex(joint->findData(7));require(parts->count()==4);
        duration->setValue(6);mode->setCurrentIndex(0);seek(.325);
        require(save->isEnabled()&&position->text()=="70.50°");
        qApp->processEvents();
        if(!screenshot.isEmpty()&&!grab().save(screenshot))throw std::runtime_error("Cannot save clip preview.");
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("No temporary clip folder.");
        auto file=tmp.filePath("clip.glb");
        writeMotionGlb(source,initial,index(),duration->value(),loop(),nativePath(file));
        require(QFileInfo(file).size()>100);
    }
};
}
QString motionDialog(QWidget* parent,const Assembly& a,const Build& model,int initial){
    if(initial<0)throw std::runtime_error("Create a hinge or slider first, or open File > Examples > Linear stage.");
    return ClipEditor(parent,a,model,initial).run();
}
void testMotionDialog(const QString& picture){
    auto a=stageDemo();const auto b=rebuild(a);
    ClipEditor(nullptr,a,b,5).check(picture);
}
}
