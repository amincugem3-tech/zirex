#include "SequenceDialog.h"
#include "TraceDialog.h"
#include "SweepDialog.h"
#include "GuardDialog.h"
#include "AuditDialog.h"
#include "Viewport.h"
#include "branding.h"
#include "adapters/Exchange.h"
#include "adapters/Sequence.h"
#include "adapters/SceneGlb.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace zx {
namespace {
QString fmt(double d,int n=2){return QString::number(d,'f',n);}
QString units(const Component& c){return c.mate==4?"°":" mm";}
QString jointName(const Assembly& a,int j){
    return QString("%1    %2").arg(j+1,2,10,QChar('0')).arg(a.parts.at(j).name);
}
QLabel* text(QString value,const char* role){
    auto l=new QLabel(value);l->setTextFormat(Qt::PlainText);l->setObjectName(role);return l;
}
QColor laneColor(int index){
    static const QColor colors[]{"#01796e","#365bc3","#8552ad","#ae4b29","#297b9a","#9c3860"};
    return colors[index%6];
}
int keyAt(const MotionTrack& track,double t){
    for(int i=0;i<int(track.keys.size());++i)if(std::abs(track.keys[i].time-t)<1.e-8)return i;
    return -1;
}

// Draw the actual linear motion in each lane. The vertical scale is the
// corresponding joint's travel range, shared time runs horizontally.
class Lanes final:public QWidget{
    const Assembly& model;
    const Sequence& clip;
    int selected=0;
    double at=0;
    int start()const{return width()<800?170:220;}
    int span()const{return std::max(1,width()-start()-35);}
    double x(double t)const{return start()+t/clip.seconds*span();}
    double y(int i,double value)const{
        const auto& c=model.parts[clip.tracks[i].joint];
        return top+(i+1)*heightPerLane-10-(value-c.lower)/(c.upper-c.lower)*(heightPerLane-20);
    }
    void scrub(QPointF p,bool pressed){
        int i=p.y()<top?selected:std::clamp(int(p.y()-top)/heightPerLane,0,int(clip.tracks.size())-1);
        if(pressed&&p.x()<start()-16){seek(i,at);return;}
        const double t=std::clamp((p.x()-start())/span(),0.,1.)*clip.seconds;
        double chosen=t>=clip.seconds?clip.seconds:std::min(clip.seconds,std::round(t*1000)/1000);
        if(pressed&&p.y()>=top){
            double best=9;
            for(const auto& key:clip.tracks[i].keys){
                const auto delta=std::abs(p.x()-x(key.time));
                if(delta<best){best=delta;chosen=key.time;}
            }
        }
        seek(i,chosen);
    }
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)scrub(e->position(),true);}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)scrub(e->position(),false);}
    void keyPressEvent(QKeyEvent* e)override{
        switch(e->key()){
        case Qt::Key_Home:seek(selected,0);break;
        case Qt::Key_End:seek(selected,clip.seconds);break;
        case Qt::Key_Up:seek(std::max(0,selected-1),at);break;
        case Qt::Key_Down:seek(std::min(int(clip.tracks.size())-1,selected+1),at);break;
        case Qt::Key_Left:case Qt::Key_Right:
            seek(selected,std::clamp(at+(e->key()==Qt::Key_Left?-.01:.01),0.,clip.seconds));break;
        default:QWidget::keyPressEvent(e);
        }
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const QColor orange("#d85816"),ink("#193650");
        p.fillRect(rect(),Qt::white);p.fillRect(0,0,width(),top,ink);
        QFont font=p.font();font.setPixelSize(11);font.setWeight(QFont::DemiBold);p.setFont(font);
        p.setPen(QColor("#c4dbe8"));p.drawText(14,0,start()-18,top,Qt::AlignVCenter|Qt::AlignLeft,"JOINT    /    VALUE");
        for(int i=0;i<int(clip.tracks.size());++i){
            const int yy=top+i*heightPerLane;
            const auto color=laneColor(i);
            const auto& track=clip.tracks[i];
            const auto& c=model.parts[track.joint];
            p.fillRect(0,yy,width(),heightPerLane,QColor(i==selected?"#e9f2fa":i%2?"#f9fbfd":"#ffffff"));
            p.fillRect(0,yy,4,heightPerLane,color);
            p.setPen(QColor("#d3e2ec"));p.drawLine(4,yy+heightPerLane-1,width(),yy+heightPerLane-1);
            p.drawLine(start()-18,yy,start()-18,yy+heightPerLane);
            p.setPen(ink);font.setPixelSize(12);p.setFont(font);
            p.drawText(15,yy+17,p.fontMetrics().elidedText(jointName(model,track.joint),Qt::ElideRight,start()-38));
            font.setPixelSize(11);p.setFont(font);p.setPen(color);
            const auto value=fmt(trackValue(track,at))+units(c);
            const auto info=QString("%1    ·    %2 keys").arg(value).arg(track.keys.size());
            p.drawText(15,yy+34,p.fontMetrics().horizontalAdvance(info)<start()-38?info:value);
        }
        const int steps=span()>=550?8:4;
        for(int j=0;j<=steps*5;++j){
            double t=clip.seconds*j/(steps*5.);
            int xx=qRound(x(t));
            p.setPen(QColor("#85a9bc"));p.drawLine(xx,j%5?top-4:top-8,xx,top);
            if(j%5==0){
                p.setPen(QColor("#eef7fd"));
                p.drawText(QRect(xx-32,0,64,top-5),Qt::AlignCenter,fmt(t,clip.seconds<1?3:2));
                p.setPen(QColor("#cfdee9"));p.drawLine(xx,top,xx,height());
            }
        }
        for(int i=0;i<int(clip.tracks.size());++i){
            const auto& track=clip.tracks[i];
            const auto color=laneColor(i);
            QPolygonF path;
            for(const auto& k:track.keys)path<<QPointF(x(k.time),y(i,k.value));
            auto area=path;
            const double bottom=top+(i+1)*heightPerLane-1;
            area<<QPointF(x(clip.seconds),bottom)<<QPointF(x(0),bottom);
            QColor tint=color;tint.setAlpha(23);
            p.setPen(Qt::NoPen);p.setBrush(tint);p.drawPolygon(area);
            p.setPen(QPen(color,i==selected?2.3:1.75));p.drawPolyline(path);
            for(const auto& pt:path){
                const bool active=i==selected&&std::abs(x(at)-pt.x())<.01;
                p.save();p.translate(pt);p.rotate(45);
                p.setPen(QPen(Qt::white,1.3));p.setBrush(active?orange:color);
                double s=active?5.3:4.;p.drawRect(QRectF(-s,-s,2*s,2*s));p.restore();
            }
        }
        const double px=x(at);
        p.setPen(QPen(orange,1.7));p.drawLine(QPointF(px,top-3),QPointF(px,height()));
        p.setBrush(orange);p.drawPolygon(QPolygonF{{px-5,top-6.},{px+5,top-6.},{px,top+2.}});
        if(hasFocus()){
            p.setPen(QColor("#46829c"));p.setBrush(Qt::NoBrush);p.drawRect(rect().adjusted(0,0,-1,-1));
        }
    }
public:
    static constexpr int top=33,heightPerLane=44;
    std::function<void(int,double)> seek;
    Lanes(const Assembly& a,const Sequence& s):model(a),clip(s){
        setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
        setAccessibleName("Joint timeline. Up and down select a track. Left and right move 0.01 second.");
        setToolTip("Click a diamond to edit its key. Drag the playhead to scrub the sequence.");
    }
    void showTime(int row,double t){at=t;selected=row;update();}
};

struct EditState{
    Sequence clip;
    int row=0;
    double time=0;
    int revision=0;
};
class Studio final:public QDialog{
    const Assembly& source;
    const Build& initial;
    EditState state;
    int savedRevision=0,serial=0;
    std::vector<EditState> undo,redo;
    QString currentFile;
    Viewport* view=new Viewport;
    Lanes* lanes;
    QScrollArea* timeline=new QScrollArea;
    QComboBox *tracks=new QComboBox,*keys=new QComboBox;
    QDoubleSpinBox *duration=new QDoubleSpinBox,*at=new QDoubleSpinBox,
                   *when=new QDoubleSpinBox,*value=new QDoubleSpinBox;
    QPushButton *play=new QPushButton("Play"),*addKey=new QPushButton("Add key"),
                *removeKey=new QPushButton("Delete key"),*addTrack=new QPushButton("+ Track"),
                *removeTrack=new QPushButton("Remove"),*exportButton=new QPushButton("Export GLB…"),
                *back=new QPushButton,*forward=new QPushButton;
    QCheckBox* loop=new QCheckBox("Loop");
    QLabel *caption=text("","muted"),*detail=text("","note"),*count=text("","muted"),
           *readout=text("","stat"),*status=text("","muted");
    QTimer tick;
    QElapsedTimer clock;
    double from=0;
    Vec low,high;
    const MotionTrack& track()const{return state.clip.tracks.at(state.row);}
    const Component& part()const{return source.parts.at(track().joint);}
    int selectedKey()const{return keyAt(track(),state.time);}
    void pause(){tick.stop();play->setText("Play");}
    bool dirty()const{return savedRevision!=state.revision;}
    void title(){
        const auto name=currentFile.isEmpty()?QString("Untitled sequence"):QFileInfo(currentFile).fileName();
        const auto captionText=source.title+"    /    "+name+(dirty()?"   •   Modified":"");
        caption->setToolTip(captionText);
        caption->setText(caption->fontMetrics().elidedText(captionText,Qt::ElideMiddle,caption->width()));
        back->setEnabled(!undo.empty());forward->setEnabled(!redo.empty());
    }
    void note(const QString& s,bool error=false){
        status->setText(s);status->setToolTip(s);status->setStyleSheet(error?"color:#a73512;":"color:#42627d;");
    }
    int cameraRevision=-1;
    // Sample the transformed component boxes, not the CAD bodies. Reusing the
    // same bounds for every frame keeps the camera still while scrubbing.
    // These approximate bounds are for framing only, never for clearance checks.
    void envelope(){
        struct Driver{
            const MotionTrack* track=nullptr;
            QVector3D axis,pivot;
        };
        std::vector<Driver> drivers(source.parts.size());
        std::vector<double> times;
        for(int i=0;i<=40;++i)times.push_back(state.clip.seconds*i/40.);
        for(const auto& track:state.clip.tracks){
            const auto& c=source.parts[track.joint];
            const auto pivot=worldAnchor(source,initial,c.parent,c.target,c.hole,c.offset);
            const auto& r=initial.poses.at(c.parent).rotation;
            const int axis=c.axis=="X"?0:c.axis=="Y"?1:2;
            drivers[track.joint]={&track,QVector3D(r[axis],r[3+axis],r[6+axis]),QVector3D(pivot.x,pivot.y,pivot.z)};
            for(const auto& key:track.keys)times.push_back(key.time);
        }
        std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
        low=initial.world.front()->low;high=initial.world.front()->high;
        std::vector<QMatrix4x4> delta(source.parts.size());
        for(double t:times)for(size_t i=0;i<source.parts.size();++i){
            const auto& part=source.parts[i];
            auto& m=delta[i];
            m=part.parent<0?QMatrix4x4():delta[part.parent];
            const auto& d=drivers[i];
            if(d.track){
                const auto shift=float(trackValue(*d.track,t)-part.travel);
                if(part.mate==5)m.translate(d.axis*shift);
                else{m.translate(d.pivot);m.rotate(shift,d.axis);m.translate(-d.pivot);}
            }
            const auto& g=*initial.world[i];
            for(int bit=0;bit<8;++bit){
                const auto p=m.map(QVector3D(bit&1?g.high.x:g.low.x,bit&2?g.high.y:g.low.y,bit&4?g.high.z:g.low.z));
                low={std::min(low.x,double(p.x())),std::min(low.y,double(p.y())),std::min(low.z,double(p.z()))};
                high={std::max(high.x,double(p.x())),std::max(high.y,double(p.y())),std::max(high.z,double(p.z()))};
            }
        }
        cameraRevision=state.revision;
    }
    void resizeTimeline(){
        const int rows=std::min(tracks->count(),height()<580?2:height()<640?3:4);
        timeline->setFixedHeight(Lanes::top+rows*Lanes::heightPerLane);
        timeline->ensureVisible(0,Lanes::top+state.row*Lanes::heightPerLane+Lanes::heightPerLane/2,0,Lanes::heightPerLane/2);
    }
    void resizeEvent(QResizeEvent* e)override{
        QDialog::resizeEvent(e);resizeTimeline();title();
        count->setText(count->fontMetrics().elidedText(count->toolTip(),Qt::ElideRight,count->width()));
    }
    void showEvent(QShowEvent* e)override{QDialog::showEvent(e);view->fitAll();}
    void selection(){
        const int key=selectedKey();
        const bool endpoint=key==0||key+1==int(track().keys.size());
        const bool present=key>=0;
        const double position=trackValue(track(),state.time);
        QSignalBlocker b1(at),b2(when),b3(value),b4(keys);
        at->setMaximum(state.clip.seconds);at->setValue(state.time);
        keys->setCurrentIndex(key);
        when->setMaximum(state.clip.seconds);when->setValue(state.time);
        value->setRange(part().lower,part().upper);value->setSuffix(units(part()));value->setValue(position);
        readout->setText(fmt(position)+units(part()));
        when->setEnabled(present&&!endpoint&&!tick.isActive());
        value->setEnabled(present&&!tick.isActive());
        removeKey->setEnabled(when->isEnabled());
        addKey->setEnabled(!present&&track().keys.size()<64&&!tick.isActive());
        lanes->showTime(state.row,state.time);
    }
    void preview(bool fit=false){
        selection();
        try{
            const auto posed=sequencePose(source,state.clip,state.time);
            const auto b=rebuild(posed,&initial);
            if(fit||cameraRevision!=state.revision)envelope();
            auto mesh=std::make_shared<Geometry>(merged(b));
            mesh->low=low;mesh->high=high;
            std::vector<QColor> colors;
            for(size_t i=0;i<b.world.size();++i)
                colors.insert(colors.end(),b.world[i]->faces,QColor::fromRgb(source.parts[i].rgb));
            view->setGeometryData(mesh,fit);view->setFaceColors(colors);
            exportButton->setEnabled(true);
        }catch(const std::exception& e){
            pause();selection();view->setGeometryData({});exportButton->setEnabled(false);note(QString::fromUtf8(e.what()),true);
        }
    }
    void refresh(bool fit=false){
        title();
        QSignalBlocker b1(tracks),b2(keys),b3(duration);
        duration->setValue(state.clip.seconds);
        tracks->clear();keys->clear();
        int total=0;
        for(const auto& t:state.clip.tracks){tracks->addItem(jointName(source,t.joint));total+=int(t.keys.size());}
        tracks->setCurrentIndex(state.row);
        for(const auto& k:track().keys)
            keys->addItem(QString("%1    /    %2 s    ·    %3%4").arg(keys->count()+1,2,10,QChar('0')).arg(fmt(k.time,3),fmt(k.value),units(part())));
        detail->setText(QString("%1    ·    Local %2    ·    %3 to %4%5")
            .arg(part().mate==4?"Hinge":"Slider",part().axis,QString::number(part().lower),QString::number(part().upper),units(part())));
        count->setToolTip(QString("%1 tracks    ·    %2 keys    ·    Linear").arg(tracks->count()).arg(total));
        count->setText(count->fontMetrics().elidedText(count->toolTip(),Qt::ElideRight,count->width()));
        const int available=int(std::count_if(source.parts.begin(),source.parts.end(),[](const auto& c){return c.mate>=4;}));
        addTrack->setEnabled(tracks->count()<std::min(16,available));removeTrack->setEnabled(tracks->count()>1);
        const int rows=tracks->count();
        lanes->setFixedHeight(Lanes::top+rows*Lanes::heightPerLane);
        resizeTimeline();
        preview(fit);
    }
    void seek(int row,double t){
        pause();state.time=t;
        if(row!=state.row){state.row=row;refresh();}else preview();
    }
    void jump(int sign){
        double t=sign>0?state.clip.seconds:0;
        for(auto& k:track().keys){
            if(sign>0&&k.time>state.time+1.e-8)t=std::min(t,k.time);
            if(sign<0&&k.time<state.time-1.e-8)t=std::max(t,k.time);
        }
        seek(state.row,t);
    }
    void commit(EditState next){
        pause();
        try{validateSequence(source,next.clip);}
        catch(const std::exception& e){refresh();note(QString::fromUtf8(e.what()),true);return;}
        if(undo.size()>=64)undo.erase(undo.begin());
        undo.push_back(state);redo.clear();
        next.revision=++serial;state=std::move(next);note("Edited sequence. Save a .zmotion file to keep these changes.");refresh();
    }
    void history(bool future){
        pause();
        auto& pop=future?redo:undo;
        if(pop.empty())return;
        (future?undo:redo).push_back(state);
        state=std::move(pop.back());pop.pop_back();
        note(future?"Redid sequence edit.":"Undid sequence edit.");refresh();
    }
    void insert(){
        if(selectedKey()>=0||track().keys.size()>=64)return;
        auto next=state;
        auto& list=next.clip.tracks[next.row].keys;
        auto pos=std::lower_bound(list.begin(),list.end(),state.time,[](const auto& k,double t){return k.time<t;});
        list.insert(pos,MotionKey{state.time,trackValue(track(),state.time)});
        commit(std::move(next));
    }
    void erase(){
        const int key=selectedKey();
        if(key<1||key+1>=int(track().keys.size()))return;
        auto next=state;auto& list=next.clip.tracks[next.row].keys;
        list.erase(list.begin()+key);next.time=list[key].time;commit(std::move(next));
    }
    void append(int j){
        auto next=state;next.row=int(next.clip.tracks.size());
        const double v=source.parts.at(j).travel;
        MotionTrack item;item.joint=j;item.keys={{0,v},{next.clip.seconds,v}};
        next.clip.tracks.push_back(item);next.time=0;commit(std::move(next));
    }
    void addJoint(){
        pause();selection();QStringList names;QList<int> joints;
        for(int j=0;j<int(source.parts.size());++j){
            if(source.parts[j].mate<4)continue;
            if(std::any_of(state.clip.tracks.begin(),state.clip.tracks.end(),[&](const auto& t){return t.joint==j;}))continue;
            names<<jointName(source,j);joints<<j;
        }
        if(names.isEmpty())return;
        bool ok=false;
        auto name=QInputDialog::getItem(this,"Add track","Available joint",names,0,false,&ok);
        if(ok)append(joints.at(names.indexOf(name)));
    }
    bool confirm(){
        pause();selection();
        if(!dirty())return true;
        return QMessageBox::question(this,"Unsaved motion","Discard changes to this sequence?",
            QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Discard;
    }
    void reject()override{if(confirm())QDialog::reject();}
    void open(){
        pause();selection();
        auto path=QFileDialog::getOpenFileName(this,"Open sequence",{},"Zerix motion (*.zmotion)");
        if(path.isEmpty())return;
        try{
            auto next=loadSequence(source,path);
            if(!confirm())return;
            state={std::move(next)};currentFile=path;savedRevision=0;undo.clear();redo.clear();
            note("Loaded sequence for this assembly.");refresh(true);
        }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void save(const QString& ext){
        pause();selection();
        QFileDialog dialog(this,"Save "+ext.toUpper(),"sequence."+ext,ext.toUpper()+" (*."+ext+")");
        dialog.setAcceptMode(QFileDialog::AcceptSave);dialog.setDefaultSuffix(ext);
        if(dialog.exec()!=QDialog::Accepted)return;
        auto path=dialog.selectedFiles().first();
        if(QFileInfo(path).suffix().toLower()!=ext){note("Choose a ."+ext+" filename.",true);return;}
        try{
            if(ext=="glb")writeSequenceGlb(source,initial,state.clip,nativePath(path));
            else if(ext=="zasm"){
                auto pose=sequencePose(source,state.clip,state.time);
                rebuild(pose,&initial);saveAssembly(pose,path);
            }else{
                saveSequence(source,state.clip,path);savedRevision=state.revision;currentFile=path;title();
            }
            note("Saved "+QFileInfo(path).fileName());
        }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
    }
    void controls(QVBoxLayout* root){
        auto header=new QHBoxLayout;root->addLayout(header);
        header->addWidget(text("Motion studio","heading"));header->addSpacing(8);
        caption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);header->addWidget(caption,1);
        auto action=[&](QString name,QString icon,auto fn){
            auto b=new QPushButton(art::icon(icon),name);
            header->addWidget(b);connect(b,&QPushButton::clicked,this,fn);
        };
        back->setIcon(art::icon("undo"));forward->setIcon(art::icon("redo"));
        header->addWidget(back);header->addWidget(forward);
        back->setToolTip("Undo sequence edit");forward->setToolTip("Redo sequence edit");
        back->setShortcut(QKeySequence::Undo);forward->setShortcut(QKeySequence::Redo);
        connect(back,&QPushButton::clicked,this,[this]{history(false);});
        connect(forward,&QPushButton::clicked,this,[this]{history(true);});
        header->addSpacing(6);
        action("Open…","open",[this]{open();});
        action("Save motion…","save",[this]{save("zmotion");});
        action("Save pose…","cube",[this]{save("zasm");});
        exportButton->setObjectName("primary");header->addWidget(exportButton);
        connect(exportButton,&QPushButton::clicked,this,[this]{save("glb");});
        auto center=new QHBoxLayout;root->addLayout(center,1);
        view->setDimensions(false);view->setMinimumSize(310,156);center->addWidget(view,1);
        auto scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
        scroll->setFixedWidth(304);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);center->addWidget(scroll);
        auto body=new QWidget;scroll->setWidget(body);auto side=new QVBoxLayout(body);
        side->setContentsMargins(8,0,2,0);side->setSpacing(4);
        auto trackBar=new QHBoxLayout;side->addLayout(trackBar);
        trackBar->addWidget(text("JOINT TRACK","section"),1);trackBar->addWidget(addTrack);trackBar->addWidget(removeTrack);
        tracks->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);side->addWidget(tracks);
        detail->setWordWrap(true);side->addWidget(detail);
        auto keyBar=new QHBoxLayout;side->addLayout(keyBar);
        keyBar->addWidget(text("KEYFRAME","section"),1);keyBar->addWidget(readout);
        keys->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);keys->setPlaceholderText("Between keys");
        side->addWidget(keys);
        auto form=new QFormLayout;form->setVerticalSpacing(4);side->addLayout(form);
        form->addRow("Key time",when);form->addRow("Joint value",value);
        auto edit=new QHBoxLayout;side->addLayout(edit);
        edit->addWidget(addKey,1);edit->addWidget(removeKey,1);
        auto help=text("Click a key to edit it. Seek between keys to add one. End times are locked.","muted");
        help->setWordWrap(true);side->addWidget(help);side->addStretch();
        for(auto box:{duration,at,when,value}){
            box->setKeyboardTracking(false);box->setDecimals(box==at?7:box==value?4:3);
            if(box==when||box==value)box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            if(box!=value){box->setSuffix(" s");box->setSingleStep(.05);}
        }
        duration->setRange(.1,120);duration->setSingleStep(.5);
        auto bar=new QHBoxLayout;root->addLayout(bar);
        auto previous=new QPushButton("Prev"),next=new QPushButton("Next"),fit=new QPushButton(art::icon("fit"),"Fit");
        bar->addWidget(previous);bar->addWidget(play);bar->addWidget(next);
        play->setObjectName("primary");play->setMinimumWidth(76);bar->addSpacing(5);
        at->setFixedWidth(135);bar->addWidget(at);at->setAccessibleName("Playhead time");
        bar->addWidget(loop);loop->setChecked(true);
        count->setAlignment(Qt::AlignRight|Qt::AlignVCenter);count->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        bar->addWidget(count,1);bar->addSpacing(8);bar->addWidget(text("Duration","muted"));duration->setFixedWidth(106);
        duration->setToolTip("Scale all key times proportionally");bar->addWidget(duration);bar->addWidget(fit);
        play->setToolTip("Play or pause");previous->setToolTip("Previous key");next->setToolTip("Next key");
        connect(previous,&QPushButton::clicked,this,[this]{jump(-1);});
        connect(next,&QPushButton::clicked,this,[this]{jump(1);});
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        timeline->setFrameShape(QFrame::NoFrame);timeline->setWidgetResizable(true);
        timeline->setWidget(lanes);timeline->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        root->addWidget(timeline);
        lanes->seek=[this](int i,double t){seek(i,t);};
        auto bottom=new QHBoxLayout;root->addLayout(bottom);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);bottom->addWidget(status,1);
        auto audit=new QPushButton(art::icon("scan"),"Motion audit…");bottom->addWidget(audit);
        audit->setToolTip("Locate the earliest clearance breach across moving pairs, all parts or two groups");
        connect(audit,&QPushButton::clicked,this,[this]{
            pause();selection();
            try{
                const auto t=auditDialog(this,source,state.clip);
                if(t>=0)seek(state.row,t);
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        auto guard=new QPushButton(art::icon("measure"),"Clearance guard…");bottom->addWidget(guard);
        guard->setToolTip("Locate the first clearance breach on a pair, including between sampled positions");
        connect(guard,&QPushButton::clicked,this,[this]{
            pause();selection();
            try{
                const auto t=guardDialog(this,source,state.clip);
                if(t>=0)seek(state.row,t);
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        auto scan=new QPushButton(art::icon("measure"),"Motion scan…");bottom->addWidget(scan);
        scan->setToolTip("Check all component pairs at sampled positions and jump to a conflict");
        connect(scan,&QPushButton::clicked,this,[this]{
            pause();selection();
            try{
                const auto t=sweepDialog(this,source,state.clip);
                if(t>=0)seek(state.row,t);
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        auto trace=new QPushButton(art::icon("graph"),"Trace…");bottom->addWidget(trace);
        trace->setToolTip("Measure sampled paths and clearances using the current keyframes");
        connect(trace,&QPushButton::clicked,this,[this]{
            pause();selection();
            try{
                const auto t=traceDialog(this,source,state.clip,track().joint);
                if(t>=0)seek(state.row,t);
            }catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);}
        });
        auto close=new QPushButton("Close");bottom->addWidget(close);
        connect(close,&QPushButton::clicked,this,[this]{reject();});
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
    }
    void wire(){
        connect(tracks,&QComboBox::currentIndexChanged,this,[this](int i){if(i>=0)seek(i,state.time);});
        connect(keys,&QComboBox::activated,this,[this](int i){if(i>=0)seek(state.row,track().keys.at(i).time);});
        connect(addTrack,&QPushButton::clicked,this,[this]{addJoint();});
        connect(removeTrack,&QPushButton::clicked,this,[this]{
            if(state.clip.tracks.size()==1)return;
            auto next=state;
            next.clip.tracks.erase(next.clip.tracks.begin()+next.row);
            next.row=std::min(next.row,int(next.clip.tracks.size())-1);commit(std::move(next));
        });
        connect(addKey,&QPushButton::clicked,this,[this]{insert();});
        connect(removeKey,&QPushButton::clicked,this,[this]{erase();});
        connect(at,&QDoubleSpinBox::valueChanged,this,[this](double t){seek(state.row,t);});
        connect(when,&QDoubleSpinBox::valueChanged,this,[this](double t){
            const int key=selectedKey();
            if(key<1||key+1>=int(track().keys.size()))return;
            auto next=state;next.time=t;next.clip.tracks[next.row].keys[key].time=t;commit(std::move(next));
        });
        connect(value,&QDoubleSpinBox::valueChanged,this,[this](double v){
            const int key=selectedKey();
            if(key<0)return;
            auto next=state;next.clip.tracks[next.row].keys[key].value=v;commit(std::move(next));
        });
        connect(duration,&QDoubleSpinBox::valueChanged,this,[this](double d){
            auto next=state;next.clip.seconds=d;
            auto scale=[&](double t){return t/state.clip.seconds*d;};
            for(auto& row:next.clip.tracks)for(auto& k:row.keys)k.time=scale(k.time);
            next.time=scale(state.time);commit(std::move(next));
        });
        connect(play,&QPushButton::clicked,this,[this]{
            if(tick.isActive()){pause();selection();return;}
            if(state.time>=state.clip.seconds)state.time=0;
            from=state.time;clock.restart();tick.start(40);play->setText("Pause");selection();
        });
        connect(&tick,&QTimer::timeout,this,[this]{
            state.time=from+clock.elapsed()/1000.;
            if(state.time>=state.clip.seconds){
                if(loop->isChecked())state.time=std::fmod(state.time,state.clip.seconds);
                else{state.time=state.clip.seconds;pause();}
            }
            preview();
        });
    }
public:
    Studio(QWidget* parent,const Assembly& a,const Build& b)
        :QDialog(parent),source(a),initial(b),state{defaultSequence(a)},lanes(new Lanes(a,state.clip)){
        setWindowTitle("Motion studio   /   Zerix");
        resize(QSize(1150,700).boundedTo(screen()->availableGeometry().size()-QSize(30,60)));
        auto layout=new QVBoxLayout(this);layout->setSpacing(10);layout->setContentsMargins(14,12,14,10);
        controls(layout);wire();
        note("Preview only. Save motion separately from the assembly. Check clearances before manufacturing.");
        refresh(true);
    }
    void checkStage(){
        auto require=[](bool pass){if(!pass)throw std::runtime_error("Motion studio self-test failed.");};
        show();qApp->processEvents();
        const auto start=state.clip;
        require(start.tracks.size()==2&&start.tracks[0].joint==5&&start.tracks[1].joint==7);
        play->click();require(tick.isActive());
        lanes->seek(1,1.5);require(!tick.isActive()&&addKey->isEnabled());
        addKey->click();require(track().keys.size()==6&&selectedKey()==2);
        value->setValue(50);when->setValue(1.6);require(track().keys[2].time==1.6&&track().keys[2].value==50);
        when->setValue(3);require(state.time==1.6&&when->value()==1.6);
        removeKey->click();require(state.clip==start);
        removeTrack->click();require(state.clip.tracks.size()==1);
        append(7);require(state.clip.tracks.size()==2&&track().keys.size()==2);
        duration->setValue(6);require(track().keys.back().time==6);
        back->click();forward->click();require(duration->value()==6);
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("No temporary motion folder.");
        auto file=tmp.filePath("studio.zmotion");
        saveSequence(source,state.clip,file);
        require(loadSequence(source,file)==state.clip);
        while(!undo.empty())history(false);
        require(state.clip==start&&!dirty());
        seek(1,2);
        require(exportButton->isEnabled()&&selectedKey()==2&&trackValue(track(),state.time)==105);
    }
    void checkRobot(const QString& picture){
        auto require=[](bool pass){if(!pass)throw std::runtime_error("Robot preview self-test failed.");};
        if(!picture.isEmpty())resize(1150,700);
        show();qApp->processEvents();
        require(state.clip.tracks.size()==4&&track().keys.size()==6);
        const auto start=low;
        seek(2,2);view->fitAll();qApp->processEvents();
        require(exportButton->isEnabled()&&selectedKey()==3&&trackValue(track(),state.time)==-35);
        require(low.x==start.x&&low.y==start.y&&low.z==start.z);
        const auto center=view->rect().center();
        QWheelEvent zoom(center,view->mapToGlobal(center),{},QPoint(0,840),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        qApp->sendEvent(view,&zoom);
        require(zoom.isAccepted()&&at->geometry().right()<loop->geometry().left());
        if(!picture.isEmpty()&&!grab().save(picture))throw std::runtime_error("Cannot save the motion studio preview.");
    }
};
}
void sequenceDialog(QWidget* parent,const Assembly& a,const Build& b){
    Studio(parent,a,b).exec();
}
void testSequenceDialog(const QString& picture){
    const auto source=stageDemo();
    const auto b=rebuild(source);
    Studio(nullptr,source,b).checkStage();
    const auto robot=robotDemo();
    const auto arm=rebuild(robot);
    Studio(nullptr,robot,arm).checkRobot(picture);
}
}
