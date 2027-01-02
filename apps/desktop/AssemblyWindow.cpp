#include "AssemblyWindow.h"
#include "StudioStart.h"
#include "MovePanel.h"
#include "RotationPanel.h"
#include "AlignmentPanel.h"
#include "adapters/Rotation.h"
#include "Commands.h"
#include "Intro.h"
#include "CameraSheet.h"
#include "DraftDialog.h"
#include "WallDialog.h"
#include "CaliperDialog.h"
#include "DeltaDialog.h"
#include "FitDialog.h"
#include "FitStudyDialog.h"
#include "adapters/FitStudy.h"
#include "adapters/HousingDemo.h"
#include "adapters/DraftDemo.h"
#include "AIWorkspace.h"
#include "LiveSession.h"
#include "PatternDialog.h"
#include "ParametersDialog.h"
#include "CutsDialog.h"
#include "SheetDialog.h"
#include "MotionDialog.h"
#include "SequenceDialog.h"
#include "TraceDialog.h"
#include "SweepDialog.h"
#include "GuardDialog.h"
#include "AuditDialog.h"
#include "adapters/Guard.h"
#include "adapters/Audit.h"
#include "adapters/Sequence.h"
#include "adapters/Sweep.h"
#include "VariantsDialog.h"
#include "adapters/Parameters.h"
#include "Viewport.h"
#include "SketchPad.h"
#include "ScanReport.h"
#include "SectionDialog.h"
#include "SectionStudyDialog.h"
#include "MassReport.h"
#include "StudyReport.h"
#include "adapters/ProfileDxf.h"
#include "adapters/CutLayout.h"
#include "branding.h"
#include "adapters/Assembly.h"
#include "adapters/Exchange.h"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <exception>
#include <optional>
#include <thread>
#include <numbers>
#include <stdexcept>
#include <source_location>

namespace zx {
namespace {
QString fmt(double n,int decimals=2){return QLocale(QLocale::English).toString(n,'f',decimals);}
QLabel* text(QString t,QString style={}){
    auto l=new QLabel(t);l->setTextFormat(Qt::PlainText);if(!style.isEmpty())l->setObjectName(style);return l;
}
QString numbered(const Component& c,int i){return QString("%1   %2").arg(i+1,2,10,QChar('0')).arg(c.name);}
QVBoxLayout* column(QWidget* host,int margin=12){
    auto l=new QVBoxLayout(host);l->setContentsMargins(margin,margin,margin,margin);l->setSpacing(6);return l;
}
QHBoxLayout* row(QWidget* host=nullptr){
    auto l=new QHBoxLayout(host);l->setContentsMargins(0,0,0,0);l->setSpacing(6);return l;
}
struct Record {Assembly data;int selection;quint64 id;};
class CycleRuler final:public QSlider{
    int edge()const{return 14;}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        p.fillRect(rect(),art::isDark()?QColor("#1a1e24"):QColor("#e8edf5"));
        const QColor accent(art::isDark()?"#69baff":"#1074bf");
        auto f=font();f.setPixelSize(10);p.setFont(f);
        const auto at=[&](double i){return edge()+qRound(i*(width()-2.*edge())/maximum());};
        const int major=width()>=460?10:width()>=245?20:60;
        for(int i=0;i<=maximum();i+=major/5){
            const int x=at(i);
            if(i%major==0){
                p.setPen(art::isDark()?QColor("#aab6c6"):QColor("#465972"));
                p.drawText(QRect(x-14,2,28,14),Qt::AlignCenter,QString::number(i));
            }
            p.setPen(art::isDark()?QColor("#535c6b"):QColor("#92a4b8"));
            p.drawLine(x,i%major==0?17:23,x,30);
        }
        const int x=at(value());
        p.setPen(QPen(accent,2));p.drawLine(x,15,x,32);
        p.setPen(Qt::NoPen);p.setBrush(accent);p.drawRoundedRect(QRect(x-13,1,26,15),3,3);
        p.setPen(art::isDark()?QColor("#13232e"):QColor(Qt::white));
        p.drawText(QRect(x-13,1,26,15),Qt::AlignCenter,QString::number(value()));
        if(hasFocus()){p.setPen(accent);p.drawLine(0,32,width(),32);}
    }
    void seek(QMouseEvent* e){
        setValue(qRound((e->position().x()-edge())*maximum()/std::max(1,width()-2*edge())));
    }
    void mousePressEvent(QMouseEvent* e)override{
        if(e->button()==Qt::LeftButton){setSliderDown(true);seek(e);}else e->ignore();
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(isSliderDown())seek(e);}
    void mouseReleaseEvent(QMouseEvent* e)override{
        if(isSliderDown()&&e->button()==Qt::LeftButton){seek(e);setSliderDown(false);}
    }
public:
    CycleRuler():QSlider(Qt::Horizontal){
        setFixedHeight(34);setRange(0,120);setAccessibleName("Motion preview position");
        setToolTip("Scrub one cycle of a joint or one turn of the driving gear");
        setCursor(Qt::PointingHandCursor);
    }
};
class Studio final : public QMainWindow {
    Assembly data;
    Build model;
    LiveSession live{this,data,model};
    QAction *wire=nullptr,*dimensions=nullptr,*perspective=nullptr;
    QString file;
    int selected=0;
    Component draft;
    bool pending=false,loading=false,busy=false;
    quint64 id=0,checkpoint=0,serial=0;
    std::vector<Record> undoStack,redoStack;
    QTreeWidget* list=new QTreeWidget;
    Viewport* view=new Viewport;
    QTabWidget* tabs=new QTabWidget;
    QLabel *title=text("","heading"),*stats=text("","muted"),*hint=text("","note"),
        *status=text("","status"),*mass=text("","stat"),*info=text("","muted"),*type=text("","section");
    QPushButton *applyButton=new QPushButton("Apply"),*previewButton=new QPushButton("Preview"),
        *resetButton=new QPushButton("Reset");
    QSlider *explode=new QSlider(Qt::Horizontal),*slice=new QSlider(Qt::Horizontal);
    QComboBox* section=new QComboBox;
    QCheckBox* reverse=new QCheckBox("Flip");
    QAction *undoAction=nullptr,*redoAction=nullptr,*isolate=nullptr;
    QTimer motion;
    int driveA=-1,driveB=-1,driver=-1;
    double phase=0;
    QAction* spin=nullptr;
    std::vector<std::pair<int,int>> ranges;
    QComboBox* second=nullptr;
    QLabel* checkResult=nullptr;
    QToolBar* toolbar=nullptr;
    QHash<QString,QAction*> actions;
    QMenu *addMenu=nullptr,*samples=nullptr;
    QStackedWidget *shelf=new QStackedWidget,*inspector=new QStackedWidget;
    QButtonGroup* modes=new QButtonGroup(this);
    QLineEdit* filter=new QLineEdit;
    QListWidget* recents=new QListWidget;
    QWidget *leftPanel=nullptr,*rightPanel=nullptr,*lowerBar=nullptr,*summary=nullptr;
    StudioStart* welcome=nullptr;
    QAction *leftToggle=nullptr,*rightToggle=nullptr,*focusMode=nullptr,*startAction=nullptr;
    QLabel *treeCount=text("","accent"),*explosion=text("0 mm","muted");
    QSet<int> hidden;
    QSet<QAction*> needsModel;
    // The document and live session see only committed transforms.
    MovePanel* mover=new MovePanel;
    RotationPanel* rotator=new RotationPanel;
    AlignmentPanel* aligner=new AlignmentPanel;
    TransformPanel* transform=nullptr;
    bool moving=false;
    // Sibling of the viewport so image exports and live captures stay clean.
    QFrame* rail=nullptr;
    QAction* railToggle=nullptr;
    QToolButton *pointer=nullptr,*moveKey=nullptr,*rotateKey=nullptr,*alignKey=nullptr;
    void positionRail(){
        if(!rail)return;
        const bool show=!data.parts.empty()&&railToggle->isChecked()&&!focusMode->isChecked()&&
                        view->width()>310&&view->height()>=rail->height()+110;
        rail->setVisible(show);
        if(!show)return;
        rail->move(view->x()+12,view->y()+66);rail->raise();
        const bool measuring=actions["Measure"]->isChecked();
        pointer->setChecked(!moving&&!measuring);
        moveKey->setChecked(moving&&transform==mover);rotateKey->setChecked(moving&&transform==rotator);
        alignKey->setChecked(moving&&transform==aligner);
        alignKey->setEnabled(moving?transform==aligner:actions["Align"]->isEnabled());
        moveKey->setEnabled(!moving||transform==mover);rotateKey->setEnabled(!moving||transform==rotator);
    }
    void createRail(QWidget* host){
        rail=new QFrame(host);rail->setObjectName("toolRail");
        rail->setStyleSheet(art::isDark()?
            "QFrame#toolRail{background:#20252d;border:1px solid #495361;border-radius:6px;}"
            "QToolButton:checked{background:#24568a;border:1px solid #4384be;}":
            "QFrame#toolRail{background:white;border:1px solid #b6c5d1;border-radius:6px;}");
        auto layout=new QVBoxLayout(rail);layout->setContentsMargins(4,4,4,4);layout->setSpacing(3);
        auto add=[&](QString name,QString icon,auto fn){
            auto b=new QToolButton;b->setCheckable(true);
            b->setToolTip(name);b->setAccessibleName(name);b->setIcon(art::icon(icon));
            connect(b,&QToolButton::clicked,this,[this,fn]{safe(fn);positionRail();});
            layout->addWidget(b);return b;
        };
        pointer=add("Select    /    Cancel active tool","pointer",[this]{
            if(moving)finishMove(false);
            actions["Measure"]->setChecked(false);view->setFocus();
        });
        moveKey=add("Move    G","axes",[this]{if(moving)finishMove(false);else actions["Move"]->trigger();});
        rotateKey=add("Rotate    R","rotate",[this]{if(moving)finishMove(false);else actions["Rotate"]->trigger();});
        alignKey=add("Align    A","align",[this]{if(moving)finishMove(false);else actions["Align"]->trigger();});
        auto line=new QFrame;line->setFixedHeight(1);
        line->setStyleSheet(art::isDark()?"background:#46505c;":"background:#bbc8d4;");layout->addWidget(line);
        for(auto name:{"Measure","Isolate","Fit"})layout->addWidget(shortcutButton(actions[name]));
        for(auto b:rail->findChildren<QToolButton*>()){
            b->setCursor(Qt::PointingHandCursor);b->setIconSize({19,19});b->setFixedSize(32,32);
        }
        rail->setFixedSize(42,258);
        connect(actions["Measure"],&QAction::toggled,this,[this]{positionRail();});
        view->installEventFilter(this);positionRail();
    }

    QList<QAction*> pausedActions;
    QTimer moveDelay;
    void bindMove(){
        moveDelay.setSingleShot(true);
        connect(&moveDelay,&QTimer::timeout,this,[this]{previewMove();});
        const auto schedule=[this]{
            if(!moving)return;
            if(transform->dragging()){
                if(!moveDelay.isActive())moveDelay.start(16);
            }else previewMove();
        };
        for(TransformPanel* panel:std::array<TransformPanel*,3>{mover,rotator,aligner}){
            panel->onPreview=schedule;
            panel->onCancel=[this]{safe([this]{finishMove(false);});};
            panel->onApply=[this]{safe([this]{finishMove(true);});};
        }
        view->onMoveBegin=[this](int axis){
            if(!moving||busy||axis<0||axis>2)return false;
            transform->begin(axis);
            return true;
        };
        view->onMoveDrag=[this](double delta){if(moving)transform->drag(delta);};
        view->onMoveEnd=[this](bool keep){
            if(!moving)return;
            transform->release(keep);
            previewMove();
        };
    }
    void beginMove(){beginTransform(mover);}
    void beginTransform(TransformPanel* tool){
        if(moving||!ready())return;
        if(!isolate->isChecked()&&hidden.contains(selected))
            throw std::runtime_error("Show the selected component first with H or Alt+H.");
        if(view->cameraMoving())throw std::runtime_error("Wait for the camera to stop before moving.");
        if(tool==aligner){
            if(isolate->isChecked()){message("Exit Isolate to pick an alignment reference.");return;}
            bool available=false;
            for(int i=0;i<int(data.parts.size());++i)
                if(!hidden.contains(i)&&alignmentTarget(data,selected,i)){available=true;break;}
            if(!available){
                message("Choose a part with a visible reference outside its moving branch.");return;
            }
            aligner->setHiddenParts(hidden);
        }
        if(explode->value())explode->setValue(0);
        actions["Measure"]->setChecked(false);
        tool->start(data,model,selected);transform=tool;
        moving=true;
        // Keep camera and rendering controls accessible. No other actions
        // may edit, replace or export the document behind the preview.
        const QSet<QString> keep={"Fit","Grid","Overlays","Studio lighting","Perspective","Wire",
            "Iso","Top","Bottom","Front","Back","Left","Right","Stop sharing","Viewport tools"};
        for(auto action:findChildren<QAction*>()){
            if(!action->isEnabled()||action->menu()||qobject_cast<QWidgetAction*>(action)||
               keep.contains(action->text())||!qobject_cast<QMenu*>(action->parent()))continue;
            pausedActions.append(action);action->setEnabled(false);
        }
        for(auto mode:modes->buttons())mode->setEnabled(false);
        leftPanel->setEnabled(false);lowerBar->setEnabled(false);timeline->setEnabled(false);
        rightPanel->show();inspector->setCurrentWidget(transform);positionRail();
        qApp->installEventFilter(this);view->setFocus();
        transform->handles(*view,data,model,model,selected);
        transform->result(model.poses.at(selected).origin);
        message(transform==aligner?aligner->status():transform==rotator?"Rotate    •    Drag a ring    •    X, Y, Z to select an axis    •    Enter to apply":
                "Move    •    Drag X, Y or Z    •    Enter to apply    •    Esc to cancel");
    }
    void previewMove(){
        if(!moving)return;
        moveDelay.stop();
        // Anchor the camera before the first alignment changes the scene bounds.
        if(transform==aligner)aligner->handles(*view,data,model,model,selected);
        try{
            auto next=data;
            next.parts[selected]=transform->candidate(data,model,selected);
            const auto built=rebuild(next,&model);
            showModel(built,next);
            transform->handles(*view,data,model,built,selected);
            transform->result(built.poses.at(selected).origin);
            message(transform->status());
        }catch(const std::exception& e){
            showModel(model,data);transform->handles(*view,data,model,model,selected);transform->result({},QString::fromUtf8(e.what()));
            message("Outside the allowed range. The original position is shown.");
        }
    }
    void finishMove(bool commit){
        if(!moving||transform->dragging())return;
        transform->readFields();
        Assembly next;
        if(commit){
            if(!transform->modified())return;
            try{
                next=data;
                next.parts[selected]=transform->candidate(data,model,selected);
                rebuild(next,&model); // Retain the editor and its inputs on a rejected transform.
            }catch(const std::exception& e){transform->result({},QString::fromUtf8(e.what()));return;}
        }
        const QString operation=transform==aligner?"Alignment":transform==rotator?"Rotation":"Move";
        transform=nullptr;
        qApp->removeEventFilter(this);moveDelay.stop();moving=false;view->clearMoveGizmo();
        for(auto action:pausedActions)action->setEnabled(true);
        pausedActions.clear();
        for(auto mode:modes->buttons())mode->setEnabled(true);
        leftPanel->setEnabled(true);arrange();
        if(commit)change(std::move(next),selected);
        else {buttons();showModel(model,data);}
        view->setFocus();
        message(operation+(commit?" applied    •    Ctrl+Z to undo":" cancelled    •    Original position restored"));
    }
    bool eventFilter(QObject* watched,QEvent* event)override{
        if(watched==view&&(event->type()==QEvent::Resize||event->type()==QEvent::Move||event->type()==QEvent::Show))
            positionRail();
        if(moving&&event->type()==QEvent::KeyPress&&!QApplication::activePopupWidget()&&
           !QApplication::activeModalWidget()&&!transform->dragging()){
            auto target=qobject_cast<QWidget*>(watched);
            auto key=static_cast<QKeyEvent*>(event);
            if(target&&target->window()==this){
                if((transform==rotator||transform==aligner)&&target==view&&key->modifiers()==Qt::NoModifier&&
                   key->key()>=Qt::Key_X&&key->key()<=Qt::Key_Z){
                    const int axis=key->key()-Qt::Key_X;
                    if(transform==aligner)aligner->toggleAxis(axis);else rotator->selectAxis(axis);
                    return true;
                }
                if(key->key()==Qt::Key_Escape){finishMove(false);return true;}
                if(key->key()==Qt::Key_Return||key->key()==Qt::Key_Enter){
                    if(target->inherits("QAbstractButton"))return false;
                    finishMove(true);return true;
                }
            }
        }
        return QMainWindow::eventFilter(watched,event);
    }
    void openFile(const QString& p){
        if(p.isEmpty())return;
        if(p.endsWith(".zasm",Qt::CaseInsensitive)){
            auto next=loadAssembly(p);replace(std::move(next),p);
        }else launchPart(p);
    }
    void recentFiles(const QString& path={}){
        QSettings settings;
        auto files=settings.value("studio/recent").toStringList();
        if(!path.isEmpty()){
            const auto absolute=QFileInfo(path).absoluteFilePath();
            files.removeAll(absolute);files.prepend(absolute);files=files.mid(0,8);
            settings.setValue("studio/recent",files);
        }
        recents->clear();
        for(const auto& item:files){
            auto entry=new QListWidgetItem(art::icon("layers"),QFileInfo(item).fileName(),recents);
            entry->setToolTip(item);entry->setData(Qt::UserRole,item);
        }
        if(files.isEmpty()){
            auto empty=new QListWidgetItem("No recent assemblies",recents);
            empty->setFlags(Qt::NoItemFlags);
        }
    }
    static QString symbol(Kind kind){
        return QStringList{"cube","cyl","hole","bolt","bolt","gear","sketch","cyl","lathe","loft","layers","sketch"}.value(int(kind),"cube");
    }
    QToolButton* shortcutButton(QAction* action,QString name={}){
        // QAction refreshes the button from iconText when its enabled state
        // changes. Keep compact shelf labels stable during previews.
        if(!name.isEmpty())action->setIconText(name);
        auto b=new QToolButton;b->setDefaultAction(action);b->setAutoRaise(true);
        b->setIconSize({17,17});b->setCursor(Qt::PointingHandCursor);
        if(!name.isEmpty())b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        auto label=action->text();label.replace("&&","&");
        if(!action->shortcut().isEmpty())label+="    "+action->shortcut().toString(QKeySequence::NativeText);
        b->setToolTip(label);b->setAccessibleName(action->text());return b;
    }
    QToolButton* menuButton(QString label,QString icon,QMenu* menu){
        auto b=new QToolButton;b->setText(label);b->setMenu(menu);b->setIcon(art::icon(icon));
        b->setToolTip(label.isEmpty()?menu->title():label);b->setIconSize({17,17});
        b->setPopupMode(QToolButton::InstantPopup);b->setCursor(Qt::PointingHandCursor);
        if(!label.isEmpty())b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        return b;
    }
    void arrange(){
        if(!leftPanel)return;
        const bool focus=focusMode->isChecked();
        leftPanel->setVisible(!focus&&leftToggle->isChecked());
        rightPanel->setVisible(!focus&&rightToggle->isChecked());
        leftToggle->setEnabled(!focus);rightToggle->setEnabled(!focus);
        toolbar->setVisible(!focus);lowerBar->setVisible(!focus);positionRail();
        timeline->setVisible(!focus&&modes->checkedId()==2);
    }
    void workspaces(QMenu* v,QMenu* e){
        auto command=tool(e,"Find command…","search","F3",[this]{findCommand(this);});
        command->setShortcuts({QKeySequence("F3"),QKeySequence("Ctrl+K")});
        actions["Find command…"]=command;
        auto bar=new QWidget;auto quick=row(bar);quick->setContentsMargins(4,1,8,1);
        quick->addWidget(shortcutButton(command,"Find    F3"));
        quick->addWidget(shortcutButton(actions["AI workspace…"],"AI"));
        menuBar()->setCornerWidget(bar,Qt::TopRightCorner);
        v->addSeparator();
        leftToggle=toggle(v,"Outliner","leftPanel",[this](bool){arrange();},false);
        rightToggle=toggle(v,"Inspector","rightPanel",[this](bool){arrange();},false);
        focusMode=toggle(v,"Focus viewport","full",[this](bool){arrange();},false);
        leftToggle->setChecked(true);rightToggle->setChecked(true);
        leftToggle->setShortcut(QKeySequence("Ctrl+["));rightToggle->setShortcut(QKeySequence("Ctrl+]"));
        focusMode->setShortcut(QKeySequence("Ctrl+Space"));
        railToggle=toggle(v,"Viewport tools","pointer",[this](bool){positionRail();},false);
        railToggle->setShortcut(QKeySequence("T"));railToggle->setChecked(true);
        auto lighting=toggle(v,"Studio lighting","sun",[this](bool b){view->setStudioLighting(b);},false);
        lighting->setChecked(true);lighting->setEnabled(art::isDark());
        toggle(v,"Overlays","layers",[this](bool b){view->setOverlays(b);},false)->setChecked(true);
        tool(v,"Show all components","eye","Alt+H",[this]{
            if(!ready())return;
            hidden.clear();isolate->setChecked(false);syncEyes();showModel(model,data,true);
        });
        tool(v,"Hide or show selected","hidden","H",[this]{visibility(selected);});
        auto logo=text("");logo->setPixmap(windowIcon().pixmap(24,24));
        toolbar->addWidget(logo);toolbar->addWidget(text("ZERIX","brand"));toolbar->addSeparator();
        for(auto n:{"New","Open","Save","Undo","Redo"})toolbar->addWidget(shortcutButton(actions[n]));
        auto makeShelf=[this](int index,QString label,QList<QPair<QString,QString>> entries){
            auto tab=new QToolButton;tab->setObjectName("workspace");tab->setText(label);
            tab->setCheckable(true);tab->setCursor(Qt::PointingHandCursor);
            tab->setShortcut(QKeySequence("Ctrl+"+QString::number(index+1)));
            tab->setToolTip(label+"   Ctrl+"+QString::number(index+1));
            modes->addButton(tab,index);toolbar->addWidget(tab);
            auto pane=new QWidget;auto group=row(pane);group->setSpacing(2);
            group->setContentsMargins(6,0,0,0);
            if(index==0)group->addWidget(menuButton("Insert","new",addMenu));
            for(const auto& entry:entries){
                auto a=actions.value(entry.first);
                if(!a)throw std::logic_error("Unregistered workspace command: "+entry.first.toStdString());
                group->addWidget(shortcutButton(a,entry.second));
            }
            group->addStretch();shelf->addWidget(pane);
        };
        makeShelf(0,"Design",{{"Sketch","Sketch"},{"Move","Move"},{"Rotate","Rotate"},{"Align","Align"},{"Pattern…","Pattern"},{"Design parameters…","Parameters"}});
        makeShelf(1,"Inspect",{{"Measure","Measure"},{"Scan all…","Scan"},{"Face caliper…","Caliper"},{"Wall thickness…","Wall"},{"Fit study…","Fits"}});
        makeShelf(2,"Motion",{{"Motion","Play"},{"Travel study…","Travel"},{"Motion studio…","Studio"},{"Motion clip…","Clip"}});
        makeShelf(3,"Output",{{"STEP","STEP"},{"GLB","GLB"},{"Drawing","Drawing"},{"BOM","BOM"},{"Render","Render"}});
        modes->button(0)->setChecked(true);
        connect(modes,&QButtonGroup::idClicked,this,[this](int i){
            shelf->setCurrentIndex(i);
            if(i!=2&&spin->isChecked())stopMotion();
            timeline->setVisible(i==2&&!focusMode->isChecked());
            if(!data.parts.empty()&&i<3)tabs->setCurrentIndex(i==1?2:i==2?1:0);
        });
        shelf->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
        toolbar->addWidget(shelf);
        auto space=new QWidget;space->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);toolbar->addWidget(space);
        toolbar->addWidget(shortcutButton(leftToggle));toolbar->addWidget(shortcutButton(rightToggle));
        for(auto name:{"Save","Save as…","Rename assembly…","AI workspace…","Live session…","Pattern…","Sheet metal…",
            "Feature history…","Design parameters…","Duplicate","Remove component","Move","Rotate","Align","Isolate","Measure","Inspect",
            "Scan all…","Motion","Travel study…","Compare variants…","Section properties…","Shaft && bore fits…",
            "Fit study…","Compare revisions…","Face caliper…","Wall thickness…","Draft analysis…","Mass properties…",
            "Show all components","Hide or show selected","Save current view…"})
            if(auto a=actions.value(name))needsModel.insert(a);
    }
    void syncEyes(){
        for(int i=0;i<list->topLevelItemCount();++i){
            auto item=list->topLevelItem(i);
            const bool off=hidden.contains(i);
            item->setIcon(1,art::icon(off?"hidden":"eye"));
            item->setToolTip(1,off?"Show component":"Hide component");
            item->setForeground(0,off?palette().brush(QPalette::Disabled,QPalette::Text):palette().brush(QPalette::Text));
        }
    }
    void visibility(int i){
        if(i<0||i>=int(data.parts.size())||!ready())return;
        if(hidden.contains(i))hidden.remove(i);else hidden.insert(i);
        {QSignalBlocker b(isolate);isolate->setChecked(false);}
        syncEyes();showModel(model,data);
        message("Visibility affects only this view.   Alt+H restores all components.");
    }

    struct Bookmark {
        QString label;
        Viewport::CameraPose pose{};
        QAction *recall=nullptr,*remove=nullptr;
    };
    std::array<Bookmark,9> cameras;
    QMenu *cameraMenu=nullptr,*deleteMenu=nullptr;
    QAction *saveCamera=nullptr;

    void message(const QString& msg){status->setText(msg);status->setToolTip(msg);}
    void note(const QString& msg,bool error=false){
        hint->setObjectName(error?"error":"note");hint->style()->unpolish(hint);
        hint->style()->polish(hint);hint->setText(msg);hint->setToolTip(msg);
    }
    template<typename Fn>void safe(Fn fn){
        if(busy)return;
        try{fn();}catch(const std::exception& e){note(QString::fromUtf8(e.what()),true);message("Operation cancelled. The saved design has not changed.");}
    }
    template<typename Fn>QAction* tool(QMenu* menu,QString name,QString icon,QString key,Fn fn,bool onBar=false){
        auto a=menu->addAction(art::icon(icon),name);
        if(!key.isEmpty())a->setShortcut(QKeySequence(key));
        connect(a,&QAction::triggered,this,[this,fn]{safe(fn);});Q_UNUSED(onBar);actions[name]=a;return a;
    }
    template<typename Fn>QAction* toggle(QMenu* m,QString name,QString icon,Fn f,bool bar=true){
        auto a=m->addAction(art::icon(icon),name);a->setCheckable(true);Q_UNUSED(bar);actions[name]=a;
        connect(a,&QAction::toggled,this,[this,f](bool b){safe([&]{f(b);});});return a;
    }
    template<typename Fn>QPushButton* button(QString label,Fn fn){
        auto b=new QPushButton(label);connect(b,&QPushButton::clicked,this,[this,fn]{safe(fn);});return b;
    }
    void updateCameras(){
        int count=0;
        for(int i=0;i<int(cameras.size());++i){
            auto& item=cameras[i];
            const bool used=!item.label.isEmpty();
            count+=used;
            // An ampersand in a user label is literal, not a menu mnemonic.
            auto label=QString::number(i+1)+"    "+QString(item.label).replace("&","&&");
            for(auto action:{item.recall,item.remove}){
                action->setText(label);
                action->setVisible(used);
            }
        }
        saveCamera->setEnabled(count<int(cameras.size()));
        deleteMenu->menuAction()->setVisible(count>0);
    }
    void remember(int slot,QString label){
        auto& item=cameras.at(slot-1);
        if(!item.label.isEmpty())throw std::runtime_error("Delete the saved camera before reusing this slot.");
        if(view->cameraMoving())throw std::runtime_error("Wait for the camera to stop before saving.");
        if(!label.isValidUtf16()||label.toUcs4().size()>40||
           std::any_of(label.cbegin(),label.cend(),[](QChar c){
               return c.category()==QChar::Other_Control||c==QChar::LineSeparator||c==QChar::ParagraphSeparator;
           }))throw std::runtime_error("Enter a camera name of up to 40 characters on one line.");
        label=label.trimmed().normalized(QString::NormalizationForm_C);
        if(label.isEmpty())throw std::runtime_error("Enter a camera name.");
        for(const auto& other:cameras)if(!other.label.compare(label,Qt::CaseInsensitive))
            throw std::runtime_error("Choose a different name for this view.");
        item.pose=view->cameraPose();item.label=label;
        updateCameras();
        message(QString("Camera saved   /   Alt+%1 to recall   /   Kept until you close this assembly").arg(slot));
    }
    void recall(int slot,bool animated){
        const auto& item=cameras.at(slot-1);
        if(item.label.isEmpty())throw std::runtime_error("No camera is saved in this slot.");
        QSignalBlocker block(perspective);
        perspective->setChecked(item.pose.perspective);
        view->restoreCamera(item.pose,animated);
        message(QString("Camera %1   /   ").arg(slot)+item.label);
    }
    void forget(int slot){
        auto& item=cameras.at(slot-1);
        if(item.label.isEmpty())throw std::runtime_error("No camera is saved in this slot.");
        item.label.clear();item.pose={};updateCameras();
        message(QString("Removed camera %1").arg(slot));
    }
    QImage cameraSheet()const{
        if(data.parts.empty()||(!isolate->isChecked()&&hidden.size()==int(data.parts.size())))
            throw std::runtime_error("Show at least one component before capturing a camera sheet.");
        if(pending||spin->isChecked()||view->cameraMoving())
            throw std::runtime_error("Finish the edit and stop motion before capturing saved cameras.");
        std::vector<CameraEntry> entries;
        for(int i=0;i<int(cameras.size());++i)if(!cameras[i].label.isEmpty())
            entries.push_back({i+1,cameras[i].label,cameras[i].pose});
        QString scope=isolate->isChecked()?"Isolated   /   "+data.parts[selected].name:
            QString("Assembly   /   %1 of %2 visible").arg(data.parts.size()-hidden.size()).arg(data.parts.size());
        if(explode->value())scope+=QString("    •    Exploded %1 mm").arg(explode->value());
        if(section->currentIndex())scope+="    •    Section   /   "+section->currentText();
        if(wire->isChecked())scope+="    •    Wireframe";
        return makeCameraSheet(*view,data.title,scope,entries);
    }
    void cameraCommands(QMenu* menu){
        cameraMenu=menu->addMenu(art::icon("render"),"Camera bookmarks");
        saveCamera=tool(cameraMenu,"Save current view…","new","Ctrl+B",[this]{
            for(int i=0;i<int(cameras.size());++i)if(cameras[i].label.isEmpty()){
                bool ok=false;
                auto label=QInputDialog::getText(this,"Save camera",
                    QString("Name for Alt+%1 (up to 40 characters)\nSaved until you close this assembly.").arg(i+1),
                    QLineEdit::Normal,QString("View %1").arg(i+1),&ok);
                if(ok)remember(i+1,label);
                break;
            }
        });
        cameraMenu->addSeparator();
        deleteMenu=new QMenu("Delete bookmark",cameraMenu);
        for(int i=0;i<int(cameras.size());++i){
            cameras[i].recall=tool(cameraMenu,"","render",QString("Alt+%1").arg(i+1),
                                   [this,i]{recall(i+1,!reducedMotion());});
            cameras[i].remove=tool(deleteMenu,"","render","",[this,i]{forget(i+1);});
        }
        cameraMenu->addSeparator();cameraMenu->addMenu(deleteMenu);
        updateCameras();
    }
    void commands(){
        auto f=menuBar()->addMenu("&File"),e=menuBar()->addMenu("&Edit"),add=menuBar()->addMenu("&Insert"),
             v=menuBar()->addMenu("&View"),tools=menuBar()->addMenu("&Analysis"),ex=menuBar()->addMenu("E&xport"),
             ai=menuBar()->addMenu("A&I"),help=menuBar()->addMenu("&Help");
        toolbar=addToolBar("Mechanical design");toolbar->setMovable(false);toolbar->setFloatable(false);
        toolbar->setIconSize({18,18});toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        toolbar->toggleViewAction()->setVisible(false);
        addMenu=add;
        tool(f,"New","new","Ctrl+N",[this]{
            if(!mayLeave())return;
            installAssembly({}, {}, {}, -1);
        });
        tool(f,"Open","open","Ctrl+O",[this]{
            openFile(QFileDialog::getOpenFileName(this,"Open design",{},"Zerix designs (*.zasm *.zirex *.step *.stp *.STEP *.STP)"));
        });
        tool(f,"Save","save","Ctrl+S",[this]{save(false);});
        auto workspace=tool(ai,"AI workspace…","color","Ctrl+Shift+A",[this]{
            if(!ready())return;
            auto proposal=aiWorkspace(this,data,model);
            if(proposal)replace(std::move(*proposal));
        },true);
        workspace->setIconText("AI");
        tool(ai,"Live session…","axes","Ctrl+Shift+L",[this]{
            if(ready())live.configure();
        });
        tool(ai,"Stop sharing","out","",[this]{live.stop();});
        workspace->setToolTip("Connect an MCP client and review new assemblies   /   Ctrl+Shift+A");
        tool(f,"Save as…","save","Ctrl+Shift+S",[this]{save(true);});
        tool(f,"Rename assembly…","draw","",[this]{
            if(!ready())return;bool ok=false;
            auto n=QInputDialog::getText(this,"Assembly","Title",QLineEdit::Normal,data.title,&ok).trimmed();
            if(ok&&!n.isEmpty()&&n.size()<=120){auto next=data;next.title=n;change(std::move(next),selected);}
        });
        f->addSeparator();
        samples=f->addMenu(art::icon("layers"),"Examples");
        tool(samples,"Sheet metal rail","sketch","",[this]{replace(sheetDemo());tabs->setCurrentIndex(0);});
        tool(samples,"Machined plate","hole","",[this]{replace(machiningDemo());tabs->setCurrentIndex(0);});
        tool(samples,"Shaft and housing","cyl","",[this]{replace(parametersDemo());tabs->setCurrentIndex(0);});
        tool(samples,"Twin shuttle","axes","",[this]{replace(shuttleDemo(),{},3);tabs->setCurrentIndex(1);});
        tool(samples,"Fast slider","axes","",[this]{replace(dashDemo(),{},1);tabs->setCurrentIndex(1);});
        tool(samples,"SCARA fixture","axes","",[this]{replace(fixtureDemo(),{},19);tabs->setCurrentIndex(1);});
        tool(samples,"SCARA robot","axes","",[this]{replace(robotDemo(),{},4);tabs->setCurrentIndex(1);});
        tool(samples,"Linear stage","axes","",[this]{replace(stageDemo(),{},5);tabs->setCurrentIndex(1);});
        tool(samples,"Transition duct","loft","",[this]{replace(ductDemo(),{},1);});
        tool(samples,"Sensor housing","cyl","",[this]{replace(housingDemo(),{},0);});
        tool(samples,"Panel grommet","lathe","",[this]{replace(draftDemo(),{},0);});
        tool(samples,"Twin gear drive","gear","",[this]{replace(driveDemo(),{},2);});
        tool(samples,"Flange coupling","hole","",[this]{replace(flangeDemo(),{},1);});
        tool(samples,"Roller bearing","lathe","",[this]{replace(bearingDemo());});
        tool(samples,"Parametric bracket","sketch","",[this]{replace(bracketDemo());});
        f->addSeparator();
        tool(f,"Part editor · .zirex","cube","Ctrl+P",[]{launchPart();});
        tool(f,"Close","out","Ctrl+Q",[this]{close();});
        undoAction=tool(e,"Undo","undo","Ctrl+Z",[this]{history(false);},true);
        redoAction=tool(e,"Redo","redo","Ctrl+Y",[this]{history(true);},true);
        tool(add,"Pattern…","new","Ctrl+Shift+P",[this]{
            if(!ready())return;
            auto next=patternDialog(this,data,model,selected);
            if(next)change(std::move(*next),int(data.parts.size()),true);
        });
        add->addSeparator();
        tool(e,"Sheet metal…","sketch","Ctrl+Shift+B",[this]{editSheet();});
        tool(e,"Feature history…","hole","Ctrl+Shift+H",[this]{editCuts();});
        tool(e,"Design parameters…","measure","Ctrl+Shift+D",[this]{editParameters();});
        tool(e,"Duplicate","copy","Ctrl+D",[this]{duplicate();});
        tool(e,"Remove component","trash","Ctrl+Delete",[this]{removePart();});
        for(int i=0;i<int(Kind::Step);++i)
            tool(add,kinds()[i],QStringList{"cube","cyl","hole","bolt","bolt","gear","sketch","cyl","lathe","loft"}[i],"",
                 [this,i]{insert(Kind(i));});
        tool(add,"Sheet metal","sketch","",[this]{insert(Kind::Sheet);});
        add->addSeparator();
        tool(add,"From STEP or .zirex…","open","Ctrl+I",[this]{insert(Kind::Step);});
        tool(e,"Sketch","sketch","",[this]{if(!data.parts.empty()&&isProfile(draft.shape.kind))editProfile();else insert(Kind::Sketch);},true);
        tool(e,"Move","axes","G",[this]{beginMove();},true);
        tool(e,"Rotate","rotate","R",[this]{beginTransform(rotator);},true);
        tool(e,"Align","align","A",[this]{beginTransform(aligner);},true);
        tool(v,"Fit","fit","F",[this]{view->fitAll();},true);
        for(QString name:{"Iso","Front","Right","Top","Back","Bottom","Left"})
            tool(v,name,"cube","",[this,name]{view->orient(name);});
        cameraCommands(v);
        wire=toggle(v,"Wire","wire",[this](bool b){view->setWireframe(b);});
        toggle(v,"Grid","grid",[this](bool b){view->setGrid(b);},false)->setChecked(true);
        dimensions=toggle(v,"Dimensions","dim",[this](bool b){view->setDimensions(b);},false);
        perspective=toggle(v,"Perspective","cube",[this](bool b){view->setPerspective(b);},false);
        isolate=toggle(v,"Isolate","cyl",[this](bool){showModel(model,data,true);});
        toggle(tools,"Measure","measure",[this](bool b){view->setMeasure(b);message(b?"Pick two points on the displayed mesh.":"Measurement off");});
        tool(tools,"Inspect","cross","",[this]{tabs->setCurrentIndex(2);},true);
        tool(tools,"Scan all…","scan","Ctrl+Shift+I",[this]{scan();},true);
        spin=toggle(tools,"Motion","play",[this](bool b){play(b);});
        tool(tools,"Travel study…","graph","Ctrl+Shift+T",[this]{study();},true);
        tool(tools,"Compare variants…","graph","Ctrl+Shift+V",[this]{compareVariants();});
        tool(tools,"Section properties…","cross","Ctrl+Shift+K",[this]{sectionReport();});
        tool(tools,"Shaft && bore fits…","measure","Ctrl+Alt+F",[this]{
            if(ready())showFitDialog(this,data,model,selected);
        });
        tool(tools,"Fit study…","graph","Ctrl+Alt+B",[this]{compareFits();});
        tool(tools,"Compare revisions…","graph","Ctrl+Alt+R",[this]{
            if(ready())showDeltaDialog(this,data,model,selected);
        });
        tool(tools,"Face caliper…","measure","Ctrl+Alt+M",[this]{
            if(ready())showCaliperDialog(this,data,model,selected);
        });
        tool(tools,"Wall thickness…","measure","Ctrl+Alt+W",[this]{
            if(!ready())return;
            auto next=showWallDialog(this,data,model,selected);
            if(next)change(std::move(*next),selected,true);
        });
        tool(tools,"Draft analysis…","color","Ctrl+Alt+D",[this]{
            if(ready())showDraftDialog(this,data,model,selected);
        });
        tool(tools,"Mass properties…","dim","Ctrl+Shift+G",[this]{massReport();});
        tool(ex,"STEP","out","Ctrl+E",[this]{exportAs("step");},true);
        tool(ex,"GLB","cube","",[this]{exportAs("glb");});
        tool(ex,"Motion studio…","graph","Ctrl+Shift+J",[this]{
            if(ready()){stopMotion();sequenceDialog(this,data,model);}
        });
        tool(ex,"Motion clip…","graph","Ctrl+Shift+M",[this]{
            if(!ready())return;
            const auto path=motionDialog(this,data,model,jointForSelection());
            if(!path.isEmpty())message("Saved animated GLB to "+path);
        });
        tool(ex,"3MF assembly","cube","",[this]{exportAs("3mf");});
        tool(ex,"STL mesh","wire","",[this]{exportAs("stl");});
        tool(ex,"Drawing","draw","",[this]{exportAs("svg");},true);
        tool(ex,"BOM","grid","",[this]{exportAs("csv");},true);
        tool(ex,"Cut layout DXF…","hole","",[this]{cutLayout();});
        tool(ex,"Profile DXF…","sketch","",[this]{profileDxf();});
        tool(ex,"Selected component as STEP…","out","",[this]{
            if(!ready())return;auto p=destination("step","Component");if(!p.isEmpty())writeStep(*model.world[selected],nativePath(p));});
        tool(ex,"Viewport image…","render","",[this]{
            auto p=destination("png","Viewport");if(!p.isEmpty()&&!view->grab().save(p))throw std::runtime_error("Image export failed.");});
        tool(ex,"Camera sheet…","render","",[this]{
            if(std::none_of(cameras.begin(),cameras.end(),[](const auto& c){return !c.label.isEmpty();})){
                note("Save a view with Ctrl+B, then export a camera sheet.");return;
            }
            auto path=destination("png","Camera sheet");
            if(path.isEmpty())return;
            auto image=cameraSheet();
            QSaveFile file(path);
            if(!file.open(QIODevice::WriteOnly)||!image.save(&file,"PNG")||!file.commit())
                throw std::runtime_error("The camera sheet could not be saved.");
            message("Camera sheet exported to "+path);
        });
        tool(ex,"Blender scene…","cube","",[this]{studio("blend");});
        tool(ex,"Render","render","",[this]{studio("png");},true);
        tool(ex,"Choose Blender executable…","open","",[this]{chooseBlender();});
        tool(help,"Persian guide   /   راهنمای فارسی","draw","Shift+F1",[]{
            auto guide=QCoreApplication::applicationDirPath()+"/START.html";
            if(!QFileInfo::exists(guide)||!QDesktopServices::openUrl(QUrl::fromLocalFile(guide)))
                throw std::runtime_error("Open START.html in your extracted Zerix folder.");
        });
        tool(help,"Assembly basics","measure","F1",[this]{QMessageBox::information(this,"Zerix 0.27   /   زریکس",
            "Insert a part or a custom XY sketch. Pick a component to edit it.\n"
            "G moves a component. R rotates it. Enter applies and Esc cancels.\n"
            "A aligns a component to a second part. X, Y and Z toggle alignment axes.\n"
            "T shows or hides the viewport tools. X, Y and Z switch the rotation axis.\n"
            "Preview before applying. Ctrl+S saves the assembly as .zasm.\n\n"
            "Ctrl+B saves a camera for this session. Alt+1 through Alt+9 recall saved views.\n"
            "Sketch edits constraints. For Lathe, X is radius and Y is axial height.\n"
            "Ctrl+Shift+J opens Motion studio. Ctrl+Shift+G shows mass properties.\n"
            "Ctrl+Shift+M previews and exports a GLB animation.\n"
            "Ctrl+Shift+B edits sheet bends and exports flat patterns.\n"
            "Ctrl+Alt+F checks shaft and bore fits under size and temperature changes.\n"
            "Ctrl+Alt+B compares rebuilt designs against both radial limits and nominal interference.\n"
            "Ctrl+Alt+R compares two revisions of one solid.\n"
            "Ctrl+Alt+M measures two CAD faces, including faces on different components.\n"
            "Ctrl+Alt+W checks wall thickness on the selected component.\n"
            "Ctrl+Alt+D checks mold draft and blocked surfaces on the selected component.\n"
            "Ctrl+Shift+K measures a solid section and exports a drawing.\n"
            "Ctrl+Shift+H edits a sequence of holes, pockets and slots.\n"
            "Ctrl+Shift+D links dimensions. Ctrl+Shift+V compares design variants.\n"
            "Inspect compares two solids. Scan all checks the full assembly.\n"
            "Motion previews a joint or two gears. It does not simulate forces.\n"
            "Exports use the full assembly at its saved design positions.\n\n"
            "File > Part editor opens the original .zirex environment.\n"
            "Drag to orbit · Right drag to pan · Wheel to zoom · F to fit");});
        addIntroActions(help,this);
        workspaces(v,e);
        for(auto action:ex->actions())
            if(!action->isSeparator()&&!action->text().startsWith("Choose Blender"))needsModel.insert(action);
        startAction=tool(help,"Start panel","home","",[this]{
            if(data.parts.empty()&&welcome){welcome->show();welcome->raise();}
        });
    }
    QWidget* explorer(){
        auto host=new QWidget;host->setObjectName("panel");auto l=column(host,9);host->setMinimumWidth(162);
        auto header=row();header->addWidget(text("OUTLINER","section"));header->addWidget(treeCount);header->addStretch();
        header->addWidget(shortcutButton(actions["Show all components"]));
        header->addWidget(menuButton("","new",addMenu));l->addLayout(header);
        filter->setPlaceholderText("Filter components");filter->setClearButtonEnabled(true);
        filter->addAction(art::icon("search"),QLineEdit::LeadingPosition);
        connect(filter,&QLineEdit::textChanged,this,[this](QString s){
            for(int i=0;i<list->topLevelItemCount();++i){
                auto it=list->topLevelItem(i);
                it->setHidden(!it->text(0).contains(s.trimmed(),Qt::CaseInsensitive));
            }
        });
        l->addWidget(filter);
        list->setRootIsDecorated(false);list->setHeaderHidden(true);list->setIconSize({16,16});
        list->setColumnCount(2);list->header()->setStretchLastSection(false);
        list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
        list->header()->setMinimumSectionSize(22);
        list->header()->setSectionResizeMode(1,QHeaderView::Fixed);list->setColumnWidth(1,30);
        list->setIndentation(0);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setUniformRowHeights(true);list->setMinimumHeight(84);list->setFrameShape(QFrame::NoFrame);
        list->setSelectionBehavior(QAbstractItemView::SelectRows);l->addWidget(list,1);
        connect(list,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* item){
            if(!loading&&item&&list->currentColumn()!=1)safe([&]{select(list->indexOfTopLevelItem(item));});
        });
        connect(list,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int col){
            if(col!=1||loading)return;
            safe([&]{visibility(list->indexOfTopLevelItem(item));});
            QSignalBlocker block(list);list->setCurrentItem(list->topLevelItem(selected),0);
        });
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list,&QTreeWidget::customContextMenuRequested,this,[this](QPoint p){
            if(!list->itemAt(p))return;
            QMenu menu(this);
            for(auto label:{"Hide or show selected","Isolate","Show all components","Duplicate","Remove component"})
                menu.addAction(actions[label]);
            menu.exec(list->viewport()->mapToGlobal(p));
        });
        auto empty=text("Add a component to start.","muted");empty->setWordWrap(true);empty->setObjectName("muted");
        list->setObjectName("outliner");emptyHint=empty;
        l->insertWidget(2,emptyHint);
        summary=new QWidget;auto b=column(summary,0);auto ops=row();
        ops->addWidget(shortcutButton(actions["Duplicate"],"Duplicate"));ops->addStretch();
        ops->addWidget(shortcutButton(actions["Remove component"]));b->addLayout(ops);
        b->addSpacing(10);b->addWidget(text("ASSEMBLY MASS","section"));b->addWidget(mass);b->addWidget(info);
        b->addWidget(shortcutButton(actions["Mass properties…"],"Mass properties"));
        l->addWidget(summary);
        recentBox=new QWidget;auto recent=column(recentBox,0);auto line=row();
        line->addWidget(text("RECENT","section"));line->addStretch();
        auto clear=button("Clear",[this]{QSettings().remove("studio/recent");recentFiles();});
        clear->setObjectName("subtle");clear->setToolTip("Clear the local list. Files stay on disk.");
        line->addWidget(clear);recent->addLayout(line);recent->addWidget(recents);
        recents->setIconSize({15,15});recents->setFrameShape(QFrame::NoFrame);recents->setMaximumHeight(145);
        recents->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        connect(recents,&QListWidget::itemActivated,this,[this](QListWidgetItem* it){
            auto path=it->data(Qt::UserRole).toString();safe([&]{openFile(path);});
        });
        l->addWidget(recentBox);
        return host;
    }
    QWidget *emptyHint=nullptr,*recentBox=nullptr;
    QWidget* creation(){
        auto host=new QWidget;host->setObjectName("panel");auto box=column(host,12);
        box->addWidget(text("CREATE","section"));
        auto prompt=text("Choose your first component.","muted");prompt->setWordWrap(true);box->addWidget(prompt);
        box->addSpacing(6);
        auto make=[&](QString label){
            auto a=actions[label];auto b=new QPushButton(a->icon(),label);
            b->setIconSize({18,18});b->setCursor(Qt::PointingHandCursor);b->setMinimumHeight(31);
            b->setStyleSheet("QPushButton {text-align:left;padding:4px 9px;}");
            connect(b,&QPushButton::clicked,a,&QAction::trigger);return b;
        };
        auto grid=new QGridLayout;grid->setSpacing(6);
        int i=0;
        for(auto name:{"Plate","Cylinder","Shaft","Flange","Gear","Bolt","Nut","Loft","Lathe","Sheet metal"}){
            grid->addWidget(make(name),i/2,i%2);++i;
        }
        box->addLayout(grid);box->addSpacing(10);
        box->addWidget(text("PROFILE","section"));
        auto sketch=make("Sketch");sketch->setText("Sketch on XY plane");box->addWidget(sketch);
        box->addWidget(make("From STEP or .zirex…"));
        box->addStretch();
        box->addWidget(text("DOCUMENT","section"));
        auto units=row();units->addWidget(text("Length","muted"));units->addStretch();units->addWidget(text("Millimetres","accent"));
        box->addLayout(units);auto axes=row();axes->addWidget(text("Up axis","muted"));axes->addStretch();axes->addWidget(text("Z","accent"));
        box->addLayout(axes);return host;
    }
    CycleRuler* ruler=new CycleRuler;
    QToolButton *transport=new QToolButton;
    QWidget* timeline=nullptr;
    void updateTransport(){
        const bool active=motion.isActive();
        transport->setIcon(art::icon(active?"pause":"play"));
        transport->setToolTip(active?"Pause at this position":"Play motion");
        ruler->setEnabled(!pending&&!data.parts.empty()&&!explode->value());
    }
    void pausePlayback(){
        if(!motion.isActive())return;
        motion.stop();view->setAnimating(false);updateTransport();
        message("Paused preview    •    Reset to return to the design position");
    }
    void seek(int slot){
        if(pending||data.parts.empty()||explode->value())return;
        if(!spin->isChecked())spin->setChecked(true);
        if(!spin->isChecked()){
            QSignalBlocker block(ruler);ruler->setValue(0);return;
        }
        pausePlayback();
        phase=slot*(driver>=0?2*std::numbers::pi:360.)/ruler->maximum();
        try{drawMotion();}catch(...){stopMotion();throw;}
    }
    QWidget* motionTools(){
        timeline=new QWidget;timeline->setObjectName("dock");
        auto rowBar=row(timeline);rowBar->setContentsMargins(6,4,8,4);rowBar->setSpacing(2);
        auto transportButton=[this,rowBar](QToolButton* b,QString icon,QString tip,auto fn){
            rowBar->addWidget(b);b->setIcon(art::icon(icon));b->setToolTip(tip);b->setAccessibleName(tip);
            connect(b,&QToolButton::clicked,this,[this,fn]{safe(fn);});
        };
        transportButton(new QToolButton,"prev","Previous position",[this]{ruler->setValue(ruler->value()-1);});
        transportButton(transport,"play","Play or pause",[this]{
            if(motion.isActive()){pausePlayback();return;}
            if(spin->isChecked()){motion.start(70);updateTransport();}
            else spin->setChecked(true);
        });
        transportButton(new QToolButton,"next","Next position",[this]{ruler->setValue(ruler->value()+1);});
        rowBar->addWidget(ruler,1);
        auto reset=button("Reset",[this]{stopMotion();});reset->setToolTip("Restore original positions");
        rowBar->addWidget(reset);
        connect(ruler,&QSlider::sliderReleased,this,[this]{view->setAnimating(motion.isActive());});
        connect(ruler,&QSlider::sliderPressed,this,[this]{pausePlayback();});
        connect(ruler,&QSlider::valueChanged,this,[this](int i){safe([&]{seek(i);});});
        connect(explode,&QSlider::valueChanged,this,[this]{updateTransport();});
        timeline->hide();return timeline;
    }
    void resizeEvent(QResizeEvent* event)override{
        QMainWindow::resizeEvent(event);
        if(!shelf)return;
        const bool small=event->size().width()<1340;
        for(auto b:shelf->findChildren<QToolButton*>())
            b->setToolButtonStyle(small?Qt::ToolButtonIconOnly:Qt::ToolButtonTextBesideIcon);
    }
    QWidget* scene(){
        auto host=new QWidget;auto l=column(host,0);l->setSpacing(0);
        auto h=new QWidget;h->setObjectName("bar");auto line=row(h);line->setContentsMargins(10,3,5,3);line->setSpacing(3);
        line->addWidget(title,1);title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto angles=new QMenu("View direction",this);
        for(auto name:{"Iso","Front","Top","Right","Left","Back","Bottom"})angles->addAction(actions[name]);
        line->addWidget(menuButton("","cube",angles));
        for(auto name:{"Fit","Grid","Overlays","Perspective","Studio lighting","Wire","Isolate"})
            line->addWidget(shortcutButton(actions[name]));
        line->addWidget(menuButton("","render",cameraMenu));
        line->addWidget(shortcutButton(focusMode));
        l->addWidget(h);l->addWidget(view,1);
        view->setStudio(art::isDark());
        welcome=new StudioStart(view,actions["Open"],actions["Sketch"],actions["From STEP or .zirex…"],samples);
        welcome->hide();
        view->setDimensions(false);
        view->onStatus=[this](QString s){message(s);};
        view->onPick=[this](int face){
            if(!face||busy||(moving&&transform!=aligner))return;
            for(int i=0;i<int(ranges.size());++i)if(face>=ranges[i].first&&face<=ranges[i].second){
                safe([&]{
                    if(transform!=aligner){select(i);return;}
                    if(!aligner->pick(i)){
                        previewMove();
                        message("Pick a different component outside the moving branch.");
                    }
                });break;
            }
        };
        l->addWidget(motionTools());
        createRail(host);
        auto dock=new QWidget;lowerBar=dock;dock->setObjectName("dock");auto bottom=row(dock);
        bottom->setContentsMargins(9,5,8,5);bottom->setSpacing(5);
        bottom->addWidget(shortcutButton(spin));
        bottom->addWidget(text("Explode"));explode->setRange(0,60);bottom->addWidget(explode,1);
        connect(explode,&QSlider::valueChanged,this,[this]{if(!loading)safe([&]{
            if(pending){note("Apply or reset the edit first.",true);QSignalBlocker b(explode);explode->setValue(0);return;}
            stopMotion();showModel(model,data,true);});});
        bottom->addWidget(explosion);
        connect(explode,&QSlider::valueChanged,this,[this](int n){explosion->setText(QString::number(n)+" mm");});
        bottom->addSpacing(6);section->addItems({"Section off","X cut","Y cut","Z cut"});bottom->addWidget(section);
        slice->setRange(0,100);slice->setValue(50);bottom->addWidget(slice,1);bottom->addWidget(reverse);
        bottom->addWidget(shortcutButton(actions["Section properties…"]));
        auto update=[this]{
            slice->setEnabled(section->currentIndex()!=0);reverse->setEnabled(slice->isEnabled());
            view->setSection(section->currentIndex()-1,slice->value()/100.,reverse->isChecked());};
        connect(section,&QComboBox::currentIndexChanged,this,update);connect(slice,&QSlider::valueChanged,this,update);
        connect(reverse,&QCheckBox::toggled,this,update);update();l->addWidget(dock);return host;
    }
    QWidget* properties(){
        auto host=new QWidget;host->setObjectName("panel");host->setMinimumWidth(265);auto l=column(host);
        auto top=row();top->addWidget(type);top->addStretch();top->addWidget(shortcutButton(actions["Design parameters…"]));l->addLayout(top);
        l->addWidget(tabs,1);tabs->setDocumentMode(true);
        hint->setWordWrap(true);hint->setMinimumHeight(52);l->addWidget(hint);
        auto r=row();applyButton->setObjectName("primary");
        for(auto b:{resetButton,previewButton,applyButton})r->addWidget(b);
        connect(applyButton,&QPushButton::clicked,this,[this]{safe([this]{apply();});});
        connect(previewButton,&QPushButton::clicked,this,[this]{safe([this]{preview();});});
        connect(resetButton,&QPushButton::clicked,this,[this]{safe([this]{refresh();});});
        l->addLayout(r);return host;
    }
    QFormLayout* page(QString name){
        auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        auto content=new QWidget;content->setObjectName("sidebody");auto form=new QFormLayout(content);
        form->setContentsMargins(3,10,5,8);form->setHorizontalSpacing(8);form->setVerticalSpacing(7);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        scroll->setWidget(content);tabs->addTab(scroll,name);return form;
    }
    void changeField(){
        if(loading)return;
        if(!pending){
            stopMotion();QSignalBlocker block(explode);explode->setValue(0);explosion->setText("0 mm");
            pending=true;buttons();
        }
        showModel(model,data);
        note("Preview the edited solid or apply the change.");
    }
    template<typename T>void field(QFormLayout* form,QString label,T& value,double low=0,double high=10000){
        auto b=new QDoubleSpinBox;b->setDecimals(std::is_same_v<T,int>?0:4);b->setRange(low,high);b->setValue(value);
        b->setKeyboardTracking(false);b->setMinimumWidth(80);b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        if constexpr(std::is_same_v<T,double>){
            for(const auto& link:draft.bindings){
                if(&parameterFieldRef(draft.shape,link.field)!=&value)continue;
                b->setReadOnly(true);b->setButtonSymbols(QAbstractSpinBox::NoButtons);
                b->setPrefix("ƒ   ");
                b->setStyleSheet(art::isDark()?"color:#8cdbd8;background:#203738;":"color:#08665d;background:#e6f4f2;");
                b->setToolTip(link.field+" = "+link.expression+"    /    Ctrl+Shift+D");
                form->addRow(label,b);
                return;
            }
        }
        connect(b,&QDoubleSpinBox::valueChanged,this,[this,ptr=&value](double n){*ptr=T(n);changeField();});
        form->addRow(label,b);
    }
    void positionPanel(QFormLayout* form){
        auto parent=new QComboBox;parent->addItem("World origin");
        for(int i=0;i<selected;++i)parent->addItem(numbered(data.parts[i],i));
        parent->setCurrentIndex(draft.parent+1);parent->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        form->addRow(text("ATTACH TO","section"));form->addRow(parent);
        auto mate=new QComboBox;
        mate->addItems({"Local origin","Stack on top","Flange hole","Fixed anchors","Hinge","Slider"});
        mate->setCurrentIndex(draft.mate);mate->setEnabled(draft.parent>=0);form->addRow(mate);
        connect(parent,&QComboBox::activated,this,[this](int i){safe([&]{
            draft.parent=i-1;
            if(!i)draft.mate=0;
            changeField();panel();
        });});
        connect(mate,&QComboBox::activated,this,[this](int i){safe([&]{
            if(draft.mate==i)return;
            if(i>=4&&draft.mate!=i){
                draft.axis=i==4?"Z":"X";draft.lower=draft.travel=0;draft.upper=i==4?90:50;
            }
            draft.mate=i;changeField();panel();
        });});
        auto hole=[&](QString label,int& idx){
            auto spin=new QSpinBox;spin->setRange(1,64);spin->setValue(idx+1);form->addRow(label,spin);
            connect(spin,&QSpinBox::valueChanged,this,[this,ptr=&idx](int i){*ptr=i-1;changeField();});
        };
        if(draft.mate==2)hole("Hole number",draft.hole);
        if(draft.mate>=3){
            auto point=[&](QString label,const Feature& f,QString& current,int& index){
                auto box=new QComboBox;
                box->addItems({"Origin","Center","Top","Bottom","Left","Right","Front","Back"});
                if(f.kind==Kind::Plate||f.kind==Kind::Gear||f.kind==Kind::Flange)
                    box->addItems({"Hole","HoleTop"});
                if(f.kind==Kind::Shaft||f.kind==Kind::Bolt||f.kind==Kind::Flange)
                    box->addItem("Shoulder");
                if(f.kind==Kind::Loft)box->addItems({"Inlet","Outlet"});
                for(const auto& cut:f.cuts){
                    if(cut.suppressed)continue;
                    const auto key=QString::fromStdString(cut.key);
                    box->addItem("CutTop."+key);
                    box->addItem("CutFloor."+key);
                }
                box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                if(box->findText(current)<0)box->addItem(current);
                box->setCurrentText(current);form->addRow(label,box);
                connect(box,&QComboBox::activated,this,[this,box,ptr=&current](int){safe([&]{
                    *ptr=box->currentText();changeField();panel();
                });});
                if(current=="Hole"||current=="HoleTop")hole(label+" hole",index);
            };
            point("Parent",data.parts.at(draft.parent).shape,draft.target,draft.hole);
            point("Child",draft.shape,draft.source,draft.sourceHole);
        }
        if(draft.mate>=4){
            form->addRow(text(draft.mate==4?"HINGE   /   degrees":"SLIDER   /   mm","section"));
            auto axis=new QComboBox;axis->addItems({"X","Y","Z"});axis->setCurrentText(draft.axis);
            form->addRow("Local axis",axis);
            connect(axis,&QComboBox::currentTextChanged,this,[this](QString s){draft.axis=s;changeField();});
            field(form,"Minimum",draft.lower,-1e6,1e6);
            field(form,"Maximum",draft.upper,-1e6,1e6);
            field(form,"Travel",draft.travel,-1e6,1e6);
            auto jog=new QSlider(Qt::Horizontal);
            jog->setRange(0,1000);jog->setToolTip("Release to preview. Apply keeps this position.");
            if(draft.upper>draft.lower)
                jog->setValue(int(1000*std::clamp((draft.travel-draft.lower)/(draft.upper-draft.lower),0.,1.)));
            form->addRow("Preview",jog);
            connect(jog,&QSlider::valueChanged,this,[this,jog](int i){safe([&]{
                if(draft.upper<=draft.lower)throw std::runtime_error("Choose increasing travel limits.");
                draft.travel=std::lerp(draft.lower,draft.upper,i/1000.);
                changeField();note(QString("Travel   %1 %2").arg(fmt(draft.travel),draft.mate==4?"°":"mm"));
                if(!jog->isSliderDown()){panel();preview();}
            });});
            connect(jog,&QSlider::sliderReleased,this,[this]{safe([this]{panel();preview();});});
            form->addRow(button("Travel study…",[this]{study();}));
        }
        form->addRow(text("OFFSET   /   mm","section"));
        field(form,"X",draft.offset.x,-1e6,1e6);field(form,"Y",draft.offset.y,-1e6,1e6);field(form,"Z",draft.offset.z,-1e6,1e6);
        form->addRow(text("ROTATION   /   degrees","section"));
        field(form,"X",draft.angles.x,-1e6,1e6);field(form,"Y",draft.angles.y,-1e6,1e6);field(form,"Z",draft.angles.z,-1e6,1e6);
    }
    void compareFits(){
        if(!ready())return;
        stopMotion();
        auto next=fitStudyDialog(this,data,model,selected);
        if(next)change(std::move(*next),selected,true);
    }
    void compareVariants(){
        if(!ready())return;
        auto next=variantsDialog(this,data,model,selected);
        if(next)change(std::move(*next),selected,true);
    }
    void editSheet(){
        if(!ready())return;
        if(data.parts.at(selected).shape.kind!=Kind::Sheet)
            throw std::runtime_error("Select a Sheet, use Insert > Sheet metal, or open File > Examples > Sheet metal rail.");
        auto next=sheetDialog(this,data,model,selected);
        if(next)change(std::move(*next),selected,true);
    }
    void editCuts(){
        if(!ready())return;
        auto next=cutsDialog(this,data,model,selected);
        if(next)change(std::move(*next),selected,true);
    }
    void editParameters(){
        if(!ready())return;
        auto next=parametersDialog(this,data,model,selected);
        if(next)change(std::move(*next),selected,true);
    }
    void panel(){
        int tab=std::max(0,tabs->currentIndex());
        while(tabs->count()){auto w=tabs->widget(0);tabs->removeTab(0);w->deleteLater();}
        auto& f=draft.shape;type->setText(QString("%1    /    %2").arg(selected+1,2,10,QChar('0')).arg(kinds().value(int(f.kind)).toUpper()));
        auto design=page("Design");auto name=new QLineEdit(draft.name);name->setMaxLength(120);
        connect(name,&QLineEdit::textEdited,this,[this](QString v){draft.name=v;changeField();});
        design->addRow(name);
        auto parameters=button(draft.bindings.empty()?"Design parameters…":
            QString("Design parameters   ·   %1 linked").arg(draft.bindings.size()),[this]{editParameters();});
        parameters->setToolTip("Edit shared dimensions and formulas   /   Ctrl+Shift+D");
        design->addRow(parameters);
        if(f.kind==Kind::Plate||f.kind==Kind::Sketch){
            auto caption=f.cuts.empty()?QString("Add holes, pockets or slots…"):
                QString("Feature history   ·   %1 cuts").arg(f.cuts.size());
            auto cuts=button(caption,[this]{editCuts();});
            cuts->setToolTip("Edit or reorder local machining operations   /   Ctrl+Shift+H");
            design->addRow(cuts);
            if(!f.cuts.empty())design->addRow(button("Cut layout DXF…",[this]{cutLayout();}));
        }
        design->addRow(text("DIMENSIONS   /   mm","section"));
        auto drill=[&]{field(design,"Hole Ø",f.diameter);field(design,"Circle Ø",f.pitch);};
        switch(f.kind){
        case Kind::Plate:
            field(design,"Length",f.length);field(design,"Width",f.width);field(design,"Height",f.height);
            field(design,"Corner R",f.fillet);field(design,"Holes",f.count,0,64);field(design,"Hole Ø",f.diameter);field(design,"Pitch",f.pitch);break;
        case Kind::Cylinder:case Kind::Shaft:case Kind::Flange:
            field(design,"Outer Ø",f.length);field(design,"Height",f.height);field(design,"Bore Ø",f.bore);
            if(f.kind!=Kind::Cylinder){field(design,"Hub Ø",f.hub);field(design,"Hub height",f.rise);}
            if(f.kind==Kind::Flange){field(design,"Holes",f.count,0,64);drill();}break;
        case Kind::Bolt:
            field(design,"Shank Ø",f.length);field(design,"Length",f.height);field(design,"Head AF",f.hub);field(design,"Head height",f.rise);break;
        case Kind::Nut:
            field(design,"Across flats",f.length);field(design,"Bore Ø",f.bore);field(design,"Height",f.height);break;
        case Kind::Gear:
            field(design,"Teeth",f.count,12,96);field(design,"Module",f.module,.1,50);field(design,"Face width",f.height);
            field(design,"Bore Ø",f.bore);field(design,"Web holes",f.webHoles,0,64);drill();
            design->addRow(text(QString("Pitch Ø %1 mm    /    20°").arg(fmt(f.count*f.module)),"muted"));break;
        case Kind::Sketch:case Kind::Lathe:{
            bool lathe=f.kind==Kind::Lathe;
            if(lathe)field(design,"Sweep (°)",f.sweep,1,360);
            else field(design,"Height",f.height,.1);
            auto solution=solveSketch(f.points,f.constraints);
            design->addRow(text(QString("%1 constraints   /   %2 DOF").arg(f.constraints.size()).arg(solution.dof),"stat"));
            if(lathe)design->addRow(text("X = radius     Y = axial height","muted"));
            design->addRow(button("Edit profile and constraints…",[this]{editProfile();}));
            if(!f.constraints.empty()){
                auto choose=new QComboBox;
                for(int i=0;i<int(f.constraints.size());++i){
                    const auto& r=f.constraints[i];
                    if(r.rule==Rule::Vertical||r.rule==Rule::Horizontal)continue;
                    QString pts=QString::number(r.a+1);
                    if(r.b!=r.a)pts+=" → "+QString::number(r.b+1);
                    choose->addItem(QString("%1   %2   /   %3").arg(i+1).arg(ruleName(r.rule),pts),i);
                }
                if(choose->count()){
                    design->addRow(text("DRIVING DIMENSION","section"));
                    design->addRow(choose);
                    auto edit=button("Change value…",[this,choose]{editDimension(choose->currentData().toInt());});
                    auto update=[this,edit,choose]{
                        auto index=choose->currentData().toInt();
                        const auto formula=constraintLinks().value(index);
                        edit->setText((formula.isEmpty()?"Change   ":"ƒ   ")+fmt(draft.shape.constraints.at(index).value,4)+" mm…");
                        edit->setToolTip(formula.isEmpty()?"Edit this dimension":formula+"   /   Ctrl+Shift+D");
                    };
                    connect(choose,&QComboBox::currentIndexChanged,this,update);
                    choose->setCurrentIndex(choose->count()>=3?2:0);update();
                    design->addRow(edit);
                }else delete choose;
            }
            design->addRow(button("Profile DXF…",[this]{profileDxf();}));
            break;
        }
        case Kind::Loft:
            field(design,"Height",f.height,.1);
            field(design,"Wall inset",f.wall);
            field(design,"Base Ø X",f.length,.1);field(design,"Base Ø Y",f.width,.1);
            field(design,"Mid Ø X",f.midX,.1);field(design,"Mid Ø Y",f.midY,.1);
            field(design,"End Ø X",f.endX,.1);field(design,"End Ø Y",f.endY,.1);
            field(design,"Shift X",f.shiftX,-10000);field(design,"Shift Y",f.shiftY,-10000);
            field(design,"Twist (°)",f.twist,-60,60);
            break;
        case Kind::Sheet:{
            auto edit=button("Bends and flat pattern…",[this]{editSheet();});
            edit->setToolTip("Edit bend sequence and export   /   Ctrl+Shift+B");
            design->addRow(edit);
            auto plan=sheetPlan(f);
            const auto count=f.bends.size();
            design->addRow(text(QString("%1 %2   /   %3 mm flat").arg(count).arg(count==1?"bend":"bends")
                                .arg(fmt(plan.flatLength)),"stat"));
            field(design,"First straight",f.length,.1);field(design,"Width",f.width,.1);
            field(design,"Thickness",f.height,.1,100);
            break;
        }
        case Kind::Step:design->addRow(text("Imported solid  /  STEP","muted"));break;
        }
        design->addRow(text("MATERIAL","section"));
        auto colors=row();
        auto swatch=button("Finish…",[this]{
            auto next=QColorDialog::getColor(QColor::fromRgb(draft.rgb),this,"Choose finish");
            if(next.isValid()){draft.rgb=next.rgb()&0xffffff;changeField();panel();preview();}});
        auto icon=text("");icon->setStyleSheet("background:"+QColor::fromRgb(draft.rgb).name()+";border-radius:4px;");icon->setFixedSize(26,26);
        colors->addWidget(icon);colors->addWidget(swatch);design->addRow(colors);
        auto finishes=new QComboBox;finishes->setObjectName("materialPreset");finishes->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        struct Metal{QString name;double density;unsigned color;};
        static const std::array<Metal,6> metals={{
            {"Aluminium",2.70,0xa8bbca},{"Steel",7.85,0x8191a1},{"Titanium",4.51,0x8b8c92},
            {"Brass",8.50,0xd39543},{"Copper",8.96,0xc7754a},{"Graphite",2.25,0x383f49}}};
        finishes->addItem("Custom");
        for(auto& m:metals){
            QPixmap paint(14,14);paint.fill(QColor::fromRgb(m.color));finishes->addItem(QIcon(paint),m.name);
            if(m.color==draft.rgb&&std::abs(draft.density-m.density)<1e-8)finishes->setCurrentIndex(finishes->count()-1);
        }
        finishes->setToolTip("Set finish and nominal density. Check against the actual material specification.");
        connect(finishes,&QComboBox::activated,this,[this](int i){
            if(!i)return;
            safe([this,i]{const auto& m=metals.at(i-1);draft.rgb=m.color;draft.density=m.density;changeField();panel();preview();});
        });
        design->addRow("Preset",finishes);
        field(design,"g/cm³",draft.density,.001,30);
        auto density=qobject_cast<QDoubleSpinBox*>(design->itemAt(design->rowCount()-1,QFormLayout::FieldRole)->widget());
        if(density)connect(density,&QDoubleSpinBox::valueChanged,finishes,[finishes]{finishes->setCurrentIndex(0);});

        positionPanel(page("Position"));
        auto analysis=page("Inspect");analysis->addRow(text("COMPARE WITH","section"));
        second=new QComboBox;
        for(int i=0;i<int(data.parts.size());++i)if(i!=selected)second->addItem(numbered(data.parts[i],i),i);
        second->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);analysis->addRow(second);
        if(f.kind==Kind::Gear)for(int j=0;j<second->count();++j)
            if(data.parts[second->itemData(j).toInt()].shape.kind==Kind::Gear){second->setCurrentIndex(j);break;}
        auto test=button("Check gap or interference",[this]{inspect();});test->setObjectName("primary");analysis->addRow(test);
        checkResult=text("Select two different solids.","muted");checkResult->setWordWrap(true);analysis->addRow(checkResult);
        connect(second,&QComboBox::currentIndexChanged,this,[this]{checkResult->setText("Ready to check the selected pair.");});
        analysis->addRow(button("Scan all components…",[this]{scan();}));
        analysis->addRow(button("Fit study…",[this]{compareFits();}));
        analysis->addRow(button("Compare variants…",[this]{compareVariants();}));
        analysis->addRow(text("BOOLEAN OUTPUT   /   STEP","section"));
        auto tip=text("A is the selected component. B is the comparison. Save a separate result and keep both sources.","muted");tip->setWordWrap(true);analysis->addRow(tip);
        for(auto op:QStringList{"Cut   A − B","Fuse   A ∪ B","Common   A ∩ B"})
            analysis->addRow(button(op,[this,op]{booleanOut(op.section(' ',0,0).toLower());}));
        auto item=model.world[selected];
        analysis->addRow(text("SELECTED COMPONENT","section"));
        analysis->addRow(text(fmt(item->volume)+" mm³\n"+fmt(item->area)+" mm²\n"+fmt(item->volume*draft.density/1000.)+" g","stat"));
        tabs->setCurrentIndex(tab);
    }
    void buttons(){
        const bool solid=!data.parts.empty();
        for(auto a:needsModel)a->setEnabled(solid);
        actions["Align"]->setEnabled(data.parts.size()>1);positionRail();
        if(solid)updateCameras();
        startAction->setEnabled(!solid);
        updateTransport();timeline->setEnabled(solid);
        lowerBar->setEnabled(solid);summary->setVisible(solid);recentBox->setVisible(!solid);
        filter->setEnabled(solid);emptyHint->setVisible(!solid);
        inspector->setCurrentIndex(solid?1:0);
        for(auto b:{resetButton,previewButton,applyButton})b->setEnabled(pending);
        undoAction->setEnabled(!undoStack.empty()&&!pending);redoAction->setEnabled(!redoStack.empty()&&!pending);
    }
    void showModel(const Build& b,const Assembly& a,bool fit=false,Body initial={}){
        view->setAnimating(motion.isActive()||ruler->isSliderDown()||(moving&&transform->dragging()));
        auto parts=explode->value()?exploded(b,explode->value()):std::vector<Geometry>{};
        std::vector<const Geometry*> list;
        std::vector<QColor> colors;
        ranges.assign(a.parts.size(),{0,0});int face=1;
        for(int i=0;i<int(a.parts.size());++i){
            if(isolate->isChecked()?selected!=i:hidden.contains(i))continue;
            auto& g=parts.empty()?*b.world[i]:parts[i];
            list.push_back(&g);
            colors.insert(colors.end(),g.faces,QColor::fromRgb(a.parts[i].rgb));
            ranges[i]={face,face+g.faces-1};face+=g.faces;
        }
        if(list.empty()){
            view->setGeometryData(nullptr,fit);stats->setText("0 visible");mass->setText(fmt(b.mass)+" g");
            info->setText(a.parts.empty()?"Empty scene":"All components hidden");return;
        }
        auto g=initial?std::move(initial):std::make_shared<Geometry>(compound(list));
        view->setGeometryData(g,fit);view->setFaceColors(colors);
        if(!isolate->isChecked()&&!hidden.contains(selected)&&!spin->isChecked())view->setHighlight(ranges[selected].first,ranges[selected].second);
        auto countLabel=[](int n,QString singular){
            return QString::number(n)+" "+singular+(n==1?"":"s");
        };
        stats->setText(countLabel(int(list.size()),"part")+"   /   "+countLabel(g->faces,"face"));
        mass->setText(fmt(b.mass)+" g");
        info->setText(countLabel(int(list.size()),"visible component")+"   /   "+countLabel(g->solids,"solid"));
    }
    void refresh(bool fit=false,Body initial={}){
        loading=true;
        const int n=int(data.parts.size());
        selected=n?std::clamp(selected,0,n-1):-1;
        pending=false;draft=n?data.parts[selected]:Component{};
        welcome->hide();
        treeCount->setText(QString::number(n));list->clear();filter->clear();
        for(int i=0;i<n;++i){
            const auto& c=data.parts[i];
            auto item=new QTreeWidgetItem(list);item->setIcon(0,art::icon(symbol(c.shape.kind)));item->setText(0,numbered(c,i));
            item->setToolTip(0,kinds()[int(c.shape.kind)]+(c.parent<0?" • World":QString(" • Parent %1").arg(c.parent+1)));
        }
        if(n){
            syncEyes();list->setCurrentItem(list->topLevelItem(selected));panel();
        }else{
            while(tabs->count()){auto page=tabs->widget(0);tabs->removeTab(0);page->deleteLater();}
            second=nullptr;checkResult=nullptr;
        }
        buttons();loading=false;
        title->setText(data.title+(id==checkpoint?"":" *"));setWindowTitle(title->text()+"   —   Zerix  /  Assembly  •  زریکس");
        showModel(model,data,fit,std::move(initial));
        note("Edit dimensions, then preview or apply.");
        message(n?"Drag to orbit     •     Right drag to pan     •     Wheel to zoom     •     F to fit":
                  "Empty scene     •     Insert a component or draw a sketch     •     F3 to find a command");
    }
    void resetCameraModes(){
        explosion->setText("0 mm");QSignalBlocker ex(explode),iso(isolate);explode->setValue(0);isolate->setChecked(false);section->setCurrentIndex(0);
    }
    void select(int i){
        if(i<0||i>=int(data.parts.size())||i==selected)return;
        if(!ready()){QSignalBlocker block(list);list->setCurrentItem(list->topLevelItem(selected));return;}
        selected=i;
        QSignalBlocker block(list);list->setCurrentItem(list->topLevelItem(i));
        draft=data.parts[i];panel();
        if(isolate->isChecked())showModel(model,data,true);
        else view->setHighlight(ranges[i].first,ranges[i].second);
        note("Edit a dimension, then preview or apply.");
    }
    bool ready(bool allowEmpty=false){
        if(moving)return false;
        stopMotion();
        if(data.parts.empty()&&!allowEmpty){message("Add your first component with Insert.");return false;}
        if(!pending)return true;
        note("Apply or reset your current edit first.",true);return false;
    }
    void change(Assembly next,int item,bool fit=false){
        auto result=next.parts.empty()?Build{}:rebuild(next,&model);
        if(next.parts.size()!=data.parts.size())hidden.clear();
        if(next.parts.empty()){live.stop();resetCameraModes();}
        if(undoStack.size()>=48)undoStack.erase(undoStack.begin());
        undoStack.push_back({std::move(data),selected,id});redoStack.clear();
        model=std::move(result);data=std::move(next);id=++serial;selected=item;live.changed();
        refresh(fit);
    }
    void history(bool redo){
        if(!ready(true))return;
        auto& from=redo?redoStack:undoStack;auto& to=redo?undoStack:redoStack;
        if(from.empty())return;
        auto b=from.back().data.parts.empty()?Build{}:rebuild(from.back().data,&model);
        if(data.parts.size()!=from.back().data.parts.size())hidden.clear();
        if(from.back().data.parts.empty()){live.stop();resetCameraModes();}
        to.push_back({std::move(data),selected,id});
        auto next=std::move(from.back());from.pop_back();
        data=std::move(next.data);selected=next.selection;id=next.id;model=std::move(b);live.changed();refresh(true);
    }
    QMap<int,QString> constraintLinks() const {
        QMap<int,QString> result;
        for(const auto& link:draft.bindings)
            if(link.field.startsWith("constraint."))result[link.field.mid(11).toInt()-1]=link.expression;
        return result;
    }
    void editProfile(){
        stopMotion();
        if(editSketch(this,draft.shape.points,draft.shape.constraints,draft.shape.kind==Kind::Lathe,constraintLinks())){changeField();panel();preview();}
    }
    void editDimension(int index){
        if(constraintLinks().contains(index)){editParameters();return;}
        auto& r=draft.shape.constraints.at(index);
        bool ok=false;
        auto value=QInputDialog::getDouble(this,"Drive sketch dimension",ruleName(r.rule)+" (mm)",r.value,
            r.rule==Rule::Length?.000001:-20000.,30000.,6,&ok);
        if(!ok)return;
        auto updated=draft.shape;
        driveDimension(updated,index,value);
        // Keep the accepted draft unchanged if the new contour collapses.
        makeFeature(updated);
        draft.shape=std::move(updated);changeField();panel();preview();
    }
    void cutLayout(){
        if(!ready())return;
        const auto& part=data.parts[selected];
        if(std::none_of(part.shape.cuts.begin(),part.shape.cuts.end(),[](const auto& c){return !c.suppressed;}))
            throw std::runtime_error("Select a component with active machining features.");
        auto path=destination("dxf","Local cut layout");
        if(path.isEmpty())return;
        writeCutLayout(part,path);
        note("Nominal tool outlines in local XY. Overlapping cuts stay separate.");
        message("Exported "+path);
    }
    void profileDxf(){
        if(!ready())return;
        auto& shape=data.parts[selected].shape;
        if(!isProfile(shape.kind))throw std::runtime_error("Select a Sketch or Lathe component first.");
        bool ok=false;
        double offset=QInputDialog::getDouble(this,"Profile DXF","Offset in mm   /   positive expands, negative shrinks",0,-1000,1000,6,&ok);
        if(!ok)return;
        auto path=destination("dxf","Local profile");
        if(path.isEmpty())return;
        int n=exportProfileDxf(shape.points,offset,path);
        note(QString("Saved %1 closed contour(s) in local coordinates.").arg(n));
        message("Exported "+path);
    }
    void apply(){
        if(!pending)return;
        auto next=data;next.parts[selected]=draft;
        change(std::move(next),selected);
        note("Edit applied. Save to keep the new assembly.");
    }
    void preview(){
        if(!pending)return;
        auto next=data;next.parts[selected]=draft;
        try{
            auto b=rebuild(next,&model);
            showModel(b,next);
            note(QString("Preview   /   Mass %1 → %2 g").arg(fmt(model.mass),fmt(b.mass)));
        }catch(...){showModel(model,data);throw;}
    }
    void insert(Kind k){
        if(!ready(true))return;
        Component c=preset(k);
        if(k==Kind::Step){
            auto path=QFileDialog::getOpenFileName(this,"Insert component",{},"STEP or Zerix (*.zirex *.step *.stp *.STEP *.STP)");
            if(path.isEmpty())return;
            c=path.endsWith(".zirex",Qt::CaseInsensitive)?fromProject(path):embedStep(path);
        }
        if(isProfile(k)&&!editSketch(this,c.shape.points,c.shape.constraints,c.shape.kind==Kind::Lathe))return;
        if(!data.parts.empty()&&k!=Kind::Step){c.parent=selected;c.mate=k==Kind::Sheet?3:1;} // align the bottom of the folded bounds to the support
        auto next=data;next.parts.push_back(c);int i=int(next.parts.size())-1;
        change(std::move(next),i,true);tabs->setCurrentIndex(0);
    }
    void duplicate(){
        if(!ready())return;
        auto next=data;auto c=data.parts[selected];auto g=model.local[selected];
        c.offset.x+=g->high.x-g->low.x+4;
        next.parts.push_back(c);int i=int(next.parts.size())-1;
        change(std::move(next),i,true);tabs->setCurrentIndex(1);
    }
    void removePart(){
        if(!ready())return;
        // Removing the last part is still an edit to this assembly. Keep
        // its title and named parameters across an empty intermediate state.
        auto next=data;
        for(auto& c:next.parts){
            if(c.parent==selected)throw std::runtime_error("Reattach dependent components before removal.");
            if(c.parent>selected)--c.parent;
        }
        next.parts.erase(next.parts.begin()+selected);
        change(std::move(next),std::min(selected,int(data.parts.size())-2),true);
    }
    // Keep expensive kernel operations out of the editor process. The worker
    // receives a snapshot of the applied document, never the user's own path.
    QJsonObject runAnalysis(const QString& op={},const QString& out={},double limit=.2,const QStringList& extra={}){
        const bool whole=op=="scan"||op=="study"||op=="mass";
        if(!whole&&!second->count())throw std::runtime_error("Insert another component first.");
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("Temporary folder unavailable.");
        QString input=tmp.filePath("assembly.zasm"),result=tmp.filePath("output.step");
        saveAssembly(data,input);
        auto exe=QCoreApplication::applicationDirPath()+"/zerix-cli";
#ifdef _WIN32
        exe+=".exe";
#endif
        QStringList args{"assembly",whole?op:op.isEmpty()?"pair":"boolean",input};
        if(op=="scan")args<<QString::number(limit,'g',15);
        else if(whole)args<<extra;
        else{
            args<<QString::number(selected+1)<<QString::number(second->currentData().toInt()+1);
            if(!op.isEmpty())args<<op<<result;
        }
        auto n=data.parts.size();
        QProgressDialog task(op=="study"?QString("Sampling motion at %1 positions…").arg(extra.last()):
            op=="mass"?QString("Computing center of mass and inertia…"):
            whole?QString("Checking %1 component pairs…").arg(n*(n-1)/2):
            op.isEmpty()?"Checking the selected solids…":"Building the Boolean result…","Cancel",0,0,this);
        task.setWindowModality(Qt::ApplicationModal);task.setMinimumDuration(300);task.setWindowTitle("Zerix");
        task.setAutoClose(false);task.setValue(0);
        QProcess worker;worker.setStandardInputFile(QProcess::nullDevice());
        QScopedValueRollback<bool> lock(busy,true);
        worker.start(exe,args);
        if(!worker.waitForStarted(8000))throw std::runtime_error("Keep zerix-cli beside the editor.");
        while(worker.state()!=QProcess::NotRunning){
            worker.waitForFinished(50);qApp->processEvents();
            if(task.wasCanceled()){
                worker.kill();worker.waitForFinished(3000);note("Operation cancelled.");return {};
            }
        }
        auto reply=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
        if(worker.exitStatus()!=QProcess::NormalExit||worker.exitCode()!=0||!reply["ok"].toBool()){
            throw std::runtime_error(reply["error"].toString("Geometry analysis failed. The assembly was kept intact.").toStdString());
        }
        if(!whole&&!op.isEmpty()){
            QFile source(result);QSaveFile target(out);
            if(!source.open(QIODevice::ReadOnly)||!source.size()||!target.open(QIODevice::WriteOnly))
                throw std::runtime_error("Cannot save the resulting solid.");
            while(!source.atEnd()){
                auto block=source.read(1024*1024);
                if(block.isEmpty()||target.write(block)!=block.size())throw std::runtime_error("Incomplete STEP output.");
            }
            if(target.pos()!=source.size()||!target.commit())throw std::runtime_error("Could not finish saving the result.");
        }
        return reply;
    }
    int jointForSelection()const{
        for(int i=selected;i>=0;i=data.parts[i].parent)if(data.parts[i].mate>=4)return i;
        for(int i=0;i<int(data.parts.size());++i)if(data.parts[i].mate>=4)return i;
        return -1;
    }
    void study(){
        if(!ready())return;
        int initial=jointForSelection();
        if(initial<0)throw std::runtime_error("Select a parent and set a Hinge or Slider in Position first.");
        QDialog options(this);options.setWindowTitle("Travel study   /   Zerix");options.resize(480,295);
        auto layout=column(&options,16);
        auto form=new QFormLayout;layout->addLayout(form);
        auto driver=new QComboBox,moving=new QComboBox,fixed=new QComboBox;
        for(auto combo:{driver,moving,fixed})combo->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        for(int i=0;i<int(data.parts.size());++i)
            if(data.parts[i].mate>=4)driver->addItem(numbered(data.parts[i],i),i);
        driver->setCurrentIndex(driver->findData(initial));
        auto samples=new QSpinBox;samples->setRange(2,61);samples->setValue(12);
        form->addRow("Joint",driver);form->addRow("Moving part",moving);
        form->addRow("Reference",fixed);form->addRow("Samples",samples);
        auto detail=text("","note");detail->setWordWrap(true);layout->addWidget(detail);
        auto update=[&]{
            const int j=driver->currentData().toInt();auto& c=data.parts.at(j);
            moving->clear();fixed->clear();
            for(int i=0;i<int(data.parts.size());++i){
                int ancestor=i;
                while(ancestor>j)ancestor=data.parts[ancestor].parent;
                auto box=ancestor==j?moving:fixed;
                box->addItem(numbered(data.parts[i],i),i);
            }
            int pick=moving->findData(selected);moving->setCurrentIndex(std::max(0,pick));
            fixed->setCurrentIndex(fixed->findData(j-1));
            detail->setText(QString("Local %1    /    %2 to %3 %4\nChecks individual positions. Collisions between samples can be missed.")
                .arg(c.axis,fmt(c.lower),fmt(c.upper),c.mate==4?"°":"mm"));
        };
        update();connect(driver,&QComboBox::currentIndexChanged,&options,update);
        auto actions=new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto run=actions->addButton("Run study",QDialogButtonBox::AcceptRole);run->setObjectName("primary");
        connect(actions,&QDialogButtonBox::accepted,&options,&QDialog::accept);
        connect(actions,&QDialogButtonBox::rejected,&options,&QDialog::reject);
        layout->addWidget(actions);
        if(options.exec()!=QDialog::Accepted)return;
        int j=driver->currentData().toInt();
        auto reply=runAnalysis("study",{},0,{QString::number(j+1),QString::number(moving->currentData().toInt()+1),
                                    QString::number(fixed->currentData().toInt()+1),QString::number(samples->value())});
        if(reply.isEmpty())return;
        int sample=showStudyReport(this,data,reply);
        if(sample<0)return;
        resetCameraModes();select(j);tabs->setCurrentIndex(1);
        draft.travel=reply["rows"].toArray().at(sample).toObject()["value"].toDouble();
        changeField();panel();preview();
        note("Previewing travel "+fmt(draft.travel)+reply["unit"].toString()+". Apply to keep or Reset to return.");
    }
    void sectionReport(){
        if(ready())showSectionDialog(this,data,model,isolate->isChecked()?selected:-1);
    }
    void massReport(){
        if(!ready())return;
        auto reply=runAnalysis("mass");
        if(!reply.isEmpty())showMassReport(this,data,reply);
    }
    void scan(){
        if(!ready())return;
        if(data.parts.size()<2)throw std::runtime_error("Insert another component first.");
        bool ok=false;
        double limit=QInputDialog::getDouble(this,"Scan all components","Include clearances up to (mm)",.2,0,1000,6,&ok);
        if(!ok)return;
        auto result=runAnalysis("scan",{},limit);
        if(result.isEmpty())return;
        auto choice=showScan(this,data,result);
        if(choice.isEmpty())return;
        resetCameraModes();
        select(choice["a"].toInt()-1);
        showModel(model,data,true);
        tabs->setCurrentIndex(2);
        second->setCurrentIndex(second->findData(choice["b"].toInt()-1));
        if(choice["state"].toString()=="Error"){
            checkResult->setText("Incomplete measurement.");note(choice["error"].toString(),true);return;
        }
        checkResult->setText(choice["state"].toString()+"\nGap  "+fmt(choice["gapMm"].toDouble(),6)+
                             " mm\nOverlap  "+fmt(choice["overlapMm3"].toDouble(),7)+" mm³");
        note("Pair selected from the full scan.");
    }
    void inspect(){
        if(!ready())return;
        checkResult->setText("Checking both solids…");checkResult->repaint();
        try{
            auto c=runAnalysis();
            if(c.isEmpty()){checkResult->setText("Cancelled.");return;}
            checkResult->setText(c["state"].toString()+"\nGap  "+fmt(c["gapMm"].toDouble(),6)+
                                 " mm\nOverlap  "+fmt(c["overlapMm3"].toDouble(),6)+" mm³");
            note("Measured on the full assembled solids.");
        }catch(...){checkResult->setText("Comparison failed.");throw;}
    }
    void booleanOut(const QString& op){
        if(!ready())return;
        if(!second->count())throw std::runtime_error("Insert another component first.");
        auto p=destination("step",op);if(p.isEmpty())return;
        auto r=runAnalysis(op,p);if(!r.isEmpty())
            note(QString("Saved %1 solid(s), %2 mm³").arg(r["solids"].toInt()).arg(fmt(r["volumeMm3"].toDouble())));
    }
    QString destination(QString ext,QString purpose){
        QFileDialog dialog(this,purpose);dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(ext);dialog.setNameFilter(purpose+" (*."+ext+")");
        dialog.selectFile((file.isEmpty()?QString("Assembly"):QFileInfo(file).completeBaseName())+"."+ext);
        if(dialog.exec()!=QDialog::Accepted)return {};
        auto p=dialog.selectedFiles().first();
        if(QFileInfo(p).suffix().toLower()!=ext)throw std::runtime_error("Use the requested file extension.");
        return p;
    }
    void exportAs(QString ext){
        if(!ready())return;
        auto p=destination(ext,ext.toUpper()+" export");if(p.isEmpty())return;
        outputAssembly(data,model,p);message("Exported complete assembly to "+p);
    }
    bool save(bool rename){
        if(!ready())return false;
        auto p=rename||file.isEmpty()?destination("zasm","Zerix assembly"):file;if(p.isEmpty())return false;
        saveAssembly(data,p);file=p;recentFiles(p);checkpoint=id;refresh();message("Saved "+file);return true;
    }
    bool mayLeave(){
        if(busy)return false;
        if(moving){
            if(transform->dragging())return false;
            if(transform->modified()&&QMessageBox::question(this,"Transform preview","Discard the preview?",
                QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Discard)return false;
            finishMove(false);
        }
        stopMotion();
        if(pending){
            if(QMessageBox::question(this,"Unapplied edit","Discard this edit?",QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Discard)return false;
            refresh();
        }
        if(id==checkpoint)return true;
        if(data.parts.empty())
            return QMessageBox::question(this,"Empty workspace","Discard the empty workspace and its undo history?",
                   QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Discard;
        auto answer=QMessageBox::question(this,"Unsaved assembly","Save this assembly before leaving?",
            QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
        return answer==QMessageBox::Discard||(answer==QMessageBox::Save&&save(false));
    }
    void replace(Assembly a,QString path={},int selection=0){
        if(!mayLeave())return;
        auto b=rebuild(a,&model);
        installAssembly(std::move(a),std::move(b),path,selection);
    }
    void installAssembly(Assembly a,Build b,const QString& path,int selection,Body initial={}){
        live.stop();hidden.clear();modes->button(0)->click();model=std::move(b);data=std::move(a);
        recentFiles(path);
        undoStack.clear();redoStack.clear();selected=selection;id=checkpoint=++serial;file=path;
        for(auto& camera:cameras){camera.label.clear();camera.pose={};}
        updateCameras();
        resetCameraModes();tabs->setCurrentIndex(0);refresh(true,std::move(initial));view->orient("Iso");
    }
    void stopMotion(){if(spin&&spin->isChecked())spin->setChecked(false);}
    void play(bool on){
        if(data.parts.empty())return;
        spin->setIcon(art::icon(on?"stop":"play"));spin->setIconText(on?"Stop":"Play");
        if(!on){
            motion.stop();QSignalBlocker block(ruler);ruler->setValue(0);updateTransport();
            showModel(model,data);message("Motion stopped. Original positions restored.");return;
        }
        auto stop=[&](QString why){spin->setIcon(art::icon("play"));spin->setIconText("Play");QSignalBlocker block(spin);spin->setChecked(false);note(why,true);};
        if(pending){stop("Apply or reset the edit first.");return;}
        if(explode->value()){stop("Return Explode to zero for the motion preview.");return;}
        driver=jointForSelection();
        if(driver>=0){
            auto& c=data.parts[driver];
            double t=std::clamp((c.travel-c.lower)/(c.upper-c.lower),0.,1.);
            phase=std::acos(1-2*t);
            motion.start(70);updateTransport();
            return;
        }
        driveA=driveB=-1;
        for(int i=0;i<int(data.parts.size());++i)if(data.parts[i].shape.kind==Kind::Gear){
            if(driveA<0)driveA=i;else{driveB=i;break;}}
        if(driveB<0){stop("Insert two gears to preview their ratio.");return;}
        auto& a=data.parts[driveA].shape;auto& b=data.parts[driveB].shape;
        auto& p=model.poses[driveA];auto& q=model.poses[driveB];
        double d=std::hypot(p.origin.x-q.origin.x,p.origin.y-q.origin.y);
        if(std::abs(a.module-b.module)>1e-6||std::abs(d-a.module*(a.count+b.count)/2.)>.01||
            p.rotation[8]<.999999||q.rotation[8]<.999999||
            p.origin.z+a.height<=q.origin.z||q.origin.z+b.height<=p.origin.z){
            stop("Match gear modules, parallel Z axes and pitch circles first.");return;
        }
        phase=0;motion.start(70);updateTransport();
        message(QString("Gear ratio  %1 : %2    /    Kinematic preview only. Click Motion to stop.").arg(a.count).arg(b.count));
    }
    void advance(){
        if(driver>=0)phase=std::fmod(phase+.065,2*std::numbers::pi);
        else phase=std::fmod(phase+2.,360.*data.parts[driveB].shape.count);
        const double period=driver>=0?2*std::numbers::pi:360.;
        QSignalBlocker block(ruler);ruler->setValue(qRound(std::fmod(phase,period)/period*ruler->maximum()));
        drawMotion();
    }
    void drawMotion(){
        if(driver>=0){
            auto next=data;auto& c=next.parts.at(driver);
            c.travel=std::lerp(c.lower,c.upper,(1-std::cos(phase))*.5);
            auto state=rebuild(next,&model);
            showModel(state,next);
            message(QString("Motion   /   %1    %2 %3    /    Preview only. Use Travel study to check sample positions.")
                    .arg(c.name,fmt(c.travel),c.mate==4?"°":"mm"));
            return;
        }
        Build b=model;
        for(int i:{driveA,driveB}){
            double angle=i==driveA?phase:-phase*data.parts[driveA].shape.count/data.parts[driveB].shape.count;
            Pose p=model.poses[i];auto& m=p.rotation;
            double r=angle*std::numbers::pi/180.;
            for(int j:{0,3,6}){double a=m[j],b0=m[j+1];m[j]=a*std::cos(r)+b0*std::sin(r);m[j+1]=b0*std::cos(r)-a*std::sin(r);}
            b.world[i]=std::make_shared<Geometry>(placed(*b.local[i],p));
        }
        showModel(b,data);
    }
    QString chooseBlender(){
        auto p=QFileDialog::getOpenFileName(this,"Select installed Blender",{},
#ifdef _WIN32
            "Blender (blender.exe)"
#else
            "Blender (blender)"
#endif
        );
        if(!p.isEmpty())QSettings().setValue("studio/executable",p);
        return p;
    }
    void studio(QString ext){
        if(!ready())return;
        auto exe=QSettings().value("studio/executable").toString();
        if(exe.isEmpty()||!QFileInfo::exists(exe))exe=chooseBlender();if(exe.isEmpty())return;
        auto out=destination(ext,"Blender "+ext.toUpper());if(out.isEmpty())return;
        QTemporaryDir tmp;if(!tmp.isValid())throw std::runtime_error("Temporary folder unavailable.");
        auto src=tmp.filePath("assembly.glb");outputAssembly(data,model,src);
        auto script=QCoreApplication::applicationDirPath()+"/services/blender/assembly.py";
        if(!QFileInfo::exists(script))throw std::runtime_error("Install the Blender worker beside Zerix.");
        QProgressDialog task("Building your Blender scene…","Cancel",0,0,this);
        task.setWindowModality(Qt::ApplicationModal);task.setMinimumDuration(0);
        QProcess process;process.setProcessChannelMode(QProcess::MergedChannels);
        busy=true;
        process.start(exe,{"--background","--factory-startup","--disable-autoexec","--python-exit-code","1",
                           "--python",script,"--","--input",src,"--output",out});
        bool started=process.waitForStarted(8000);
        while(started&&process.state()!=QProcess::NotRunning){
            process.waitForFinished(80);qApp->processEvents();
            if(task.wasCanceled()){process.kill();process.waitForFinished();break;}
        }
        busy=false;
        if(task.wasCanceled()){message("Render cancelled.");return;}
        if(!started||process.exitCode()!=0||process.exitStatus()!=QProcess::NormalExit||!QFileInfo::exists(out))
            throw std::runtime_error("Blender export failed. "+process.readAll().right(500).toStdString());
        message("Saved "+out);
    }
    void bindLive(){
        live.ready=[this]{return !data.parts.empty()&&!busy&&!pending&&!moving&&!loading&&!spin->isChecked()&&!view->cameraMoving();};
        live.status=[this]{
            if(data.parts.empty())return QJsonObject{{"ready",false},{"canUndo",false},{"canRedo",false},{"selectedId",0}};
            const auto& c=data.parts.at(selected);
            QJsonObject part{{"name",c.name},{"kind",kinds()[int(c.shape.kind)]},{"parentId",c.parent+1}};
            if(c.mate==4||c.mate==5){
                part["joint"]=c.mate==4?"Hinge":"Slider";
                part["travel"]=c.travel;part["minimum"]=c.lower;part["maximum"]=c.upper;
            }
            QJsonArray bookmarks;
            for(int i=0;i<int(cameras.size());++i)if(!cameras[i].label.isEmpty())
                bookmarks.append(QJsonObject{{"slot",i+1},{"label",cameras[i].label}});
            const auto pose=view->cameraPose();
            QJsonObject camera{{"azimuth",pose.azimuth*180/std::numbers::pi},
                               {"elevation",pose.elevation*180/std::numbers::pi},
                               {"zoom",pose.zoom},{"panX",pose.pan.x()},{"panY",pose.pan.y()},
                               {"perspective",pose.perspective}};
            return QJsonObject{{"selectedId",selected+1},{"selected",part},{"unsaved",id!=checkpoint},
                    {"bookmarks",bookmarks},{"cameraPose",camera},{"cameraMoving",view->cameraMoving()},
                    {"pendingEdit",pending||moving},{"movePreview",transform==mover},{"rotationPreview",transform==rotator},{"alignmentPreview",transform==aligner},{"motion",spin->isChecked()},{"ready",live.ready()},
                    {"canUndo",!undoStack.empty()&&!undoStack.back().data.parts.empty()},{"canRedo",!redoStack.empty()},
                    {"isolate",isolate->isChecked()},{"wire",wire->isChecked()},
                    {"dimensions",dimensions->isChecked()},{"explode",explode->value()}};
        };
        live.capture=[this](bool sheet){
            auto image=sheet?cameraSheet():view->grab().toImage();
            if(image.width()>1920||image.height()>1440)
                image=image.scaled(1920,1440,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            QBuffer bytes;
            if(!bytes.open(QIODevice::WriteOnly)||!image.save(&bytes,"PNG")||bytes.size()>8*1024*1024)
                throw std::runtime_error("Cannot encode this viewport. Try a smaller window.");
            return QJsonObject{{"mimeType","image/png"},{"data",QString::fromLatin1(bytes.data().toBase64())},
                               {"width",image.width()},{"height",image.height()},{"selectedId",selected+1},{"cameraSheet",sheet}};
        };
        live.display=[this](const QJsonObject& a){
            if(a.contains("bookmark")){
                const auto op=a["bookmark"].toObject();
                const auto action=op["action"].toString();
                const int slot=op["slot"].toInt();
                if(a.size()!=2||!a.contains("revision")||slot<1||slot>int(cameras.size())||
                   op.size()!=2+int(op.contains("label"))||
                   (op.contains("label")&&(action!="save"||!op["label"].isString())))
                    throw std::runtime_error("Send only revision and a camera bookmark with slot 1 to 9.");
                if(action=="save")remember(slot,op["label"].toString(QString("View %1").arg(slot)));
                else if(action=="recall")recall(slot,false); // Captures must see the final frame immediately.
                else if(action=="delete")forget(slot);
                else throw std::runtime_error("Choose save, recall or delete for this camera.");
                return;
            }
            int index=a["id"].toInt(selected+1)-1;
            int space=a["explode"].toInt(explode->value());
            auto angle=a["camera"].toString();
            if(index<0||index>=int(data.parts.size())||space<0||space>60||
               (!angle.isEmpty()&&!QStringList{"Iso","Front","Right","Top","Back","Bottom","Left"}.contains(angle)))
                throw std::runtime_error("Invalid selection, camera or explosion distance.");
            if(!hidden.isEmpty()){hidden.clear();syncEyes();showModel(model,data,true);}
            select(index);
            if(a.contains("isolate"))isolate->setChecked(a["isolate"].toBool());
            if(a.contains("dimensions"))dimensions->setChecked(a["dimensions"].toBool());
            if(a.contains("wire"))wire->setChecked(a["wire"].toBool());
            explode->setValue(space);
            if(!angle.isEmpty())view->orient(angle);
            if(a["fit"].toBool())view->fitAll();
        };
        live.apply=[this](Assembly next){
            change(std::move(next),selected,true);
            resetCameraModes();showModel(model,data,true);
        };
        live.history=[this](bool redo){
            if(!redo&&!undoStack.empty()&&undoStack.back().data.parts.empty())
                throw std::runtime_error("Only the desktop can return to an empty workspace and close live sharing.");
            if((redo?redoStack:undoStack).empty())throw std::runtime_error("No history entry is available.");
            history(redo);
        };
    }
public:
    QString startTest(const QString& folder,const QString& mode){
        replace(stageDemo(),{},5);tabs->setCurrentIndex(1);
        return live.start(folder,mode);
    }
    explicit Studio(const QString& path){
        setWindowIcon(QIcon(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
        resize(1440,880);setMinimumSize(900,620);
        commands();
        auto host=new QWidget;setCentralWidget(host);auto l=column(host,0);l->setSpacing(0);
        l->addWidget(live.banner());
        auto split=new QSplitter;split->setChildrenCollapsible(false);split->setHandleWidth(1);
        inspector->addWidget(creation());inspector->addWidget(properties());inspector->addWidget(mover);inspector->addWidget(rotator);inspector->addWidget(aligner);bindMove();
        leftPanel=explorer();rightPanel=inspector;
        split->addWidget(leftPanel);split->addWidget(scene());split->addWidget(rightPanel);
        split->setStretchFactor(0,0);split->setStretchFactor(1,1);split->setStretchFactor(2,0);
        split->setSizes({226,914,296});l->addWidget(split,1);
        // The fixed version label sets the footer height. A bookmark in a
        // different script may use taller fallback glyphs. Do not let its
        // status message resize the viewport immediately after a recall.
        status->setTextFormat(Qt::PlainText);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        auto footer=row();footer->setSpacing(0);footer->addWidget(status,1);footer->addWidget(stats);stats->setObjectName("status");
        footer->addWidget(text("ASSEMBLY    /    mm    /    0.27","status"));
        l->addLayout(footer);
        connect(&motion,&QTimer::timeout,this,[this]{try{advance();}catch(const std::exception& e){stopMotion();note(e.what(),true);}});
        bindLive();
        if(path.isEmpty()){
            installAssembly({}, {}, {}, -1);
            if(QSettings().value("studio/quickStart",true).toBool())welcome->show();
        }else replace(loadAssembly(path),path);
        QTimer::singleShot(0,this,[this]{view->fitAll();});
    }
    Viewport::InitialFrame prepareWorkspace(const QRect& area){
        resize(size().boundedTo(area.size()-QSize(12,48)));
        move(area.center()-rect().center());
        // Resolve nested splitter/layout geometry without mapping the window
        // or asking its children to paint a full scene on the GUI thread.
        QImage tile(1,1,QImage::Format_ARGB32_Premultiplied);
        render(&tile,QPoint(),QRegion(tile.rect()),QWidget::DrawWindowBackground);
        return view->prepareInitialFrame();
    }
    void closeEvent(QCloseEvent* ev)override{
        try{if(mayLeave()){live.stop();ev->accept();}else ev->ignore();}
        catch(const std::exception& e){note(e.what(),true);ev->ignore();}
    }
    void alignmentChecks();
    void rotationChecks();
    void moveChecks();
    void studioChecks(){
        auto check=[](bool valid,std::source_location line=std::source_location::current()){
            if(!valid)throw std::runtime_error("Studio check failed at "+std::to_string(line.line()));
        };
        check(data.parts.empty()&&selected==-1&&model.world.empty()&&list->topLevelItemCount()==0);
        check(!actions["Save"]->isEnabled()&&actions["Plate"]->isEnabled()&&!live.ready());
        actions["Plate"]->trigger();qApp->processEvents();
        check(data.parts.size()==1&&selected==0&&data.parts[0].parent==-1&&!welcome->isVisible());
        const auto untouched=data.parts[0];
        auto presetBox=tabs->widget(0)->findChild<QComboBox*>("materialPreset");
        check(presetBox!=nullptr);presetBox->activated(2);
        check(pending&&draft.density==7.85&&data.parts[0].density==untouched.density);
        resetButton->click();check(!pending&&draft.density==untouched.density);
        check(undoAction->isEnabled()&&inspector->currentIndex()==1);
        history(false);check(data.parts.empty()&&redoAction->isEnabled()&&id==checkpoint);
        history(true);check(data.parts.size()==1&&selected==0&&id!=checkpoint);
        actions["Cylinder"]->trigger();check(data.parts.size()==2&&data.parts[1].parent==0);
        filter->setText("cylinder");check(list->topLevelItem(0)->isHidden()&&!list->topLevelItem(1)->isHidden());
        filter->clear();visibility(0);check(hidden.contains(0)&&ranges[0].first==0&&ranges[1].first==1);
        visibility(1);check(hidden.size()==2&&stats->text()=="0 visible");actions["Show all components"]->trigger();
        check(hidden.isEmpty()&&ranges[0].first==1&&ranges[1].first>1);
        modes->button(1)->click();check(shelf->currentIndex()==1&&tabs->currentIndex()==2);
        modes->button(2)->click();check(tabs->currentIndex()==1);
        modes->button(0)->click();check(tabs->currentIndex()==0);
        leftToggle->trigger();focusMode->trigger();check(leftPanel->isHidden()&&rightPanel->isHidden());
        focusMode->trigger();check(leftPanel->isHidden()&&!rightPanel->isHidden());leftToggle->trigger();
        removePart();removePart();check(data.parts.empty()&&selected==-1);
        history(false);check(data.parts.size()==1);
        history(false);check(data.parts.size()==2);
        history(false);history(false);check(data.parts.empty()&&id==checkpoint);
        actions["New"]->trigger();check(undoStack.empty()&&redoStack.empty()&&data.parts.empty());
        actions["Twin gear drive"]->trigger();check(data.parts.size()==15&&selected==2);
        modes->button(2)->click();ruler->setValue(30);check(!motion.isActive()&&spin->isChecked()&&phase==90.);
        transport->click();check(motion.isActive());transport->click();check(!motion.isActive());
        modes->button(0)->click();check(!spin->isChecked()&&ruler->value()==0);
        replace(stageDemo(),{},5);const auto before=data.parts[5].travel;
        modes->button(2)->click();ruler->setValue(60);check(driver==5&&spin->isChecked()&&data.parts[5].travel==before);
        stopMotion();check(!motion.isActive()&&!spin->isChecked());
        actions["New"]->trigger();check(data.parts.empty()&&model.world.empty());
        resize(960,640);qApp->processEvents();check(view->width()>240&&view->height()>300);
        Assembly named;named.title="Fixture";named.parameters.push_back({"pitch",12,{}});
        named.parts.push_back(preset(Kind::Plate));
        replace(named);removePart();
        check(data.parts.empty()&&selected==-1&&data.title==named.title&&data.parameters==named.parameters);
        check(!actions["Save"]->isEnabled()&&windowTitle().startsWith("Fixture *"));
        actions["Cylinder"]->trigger();
        check(data.parts.size()==1&&data.parts[0].parent==-1&&data.title==named.title&&data.parameters==named.parameters);
        history(false);history(false);check(data.parts.size()==1&&data.parts[0].shape.kind==Kind::Plate&&id==checkpoint);
        actions["New"]->trigger();check(data.parts.empty()&&data.parameters.empty()&&data.title==Assembly{}.title);
    }
    void picture(QString mode,QString output){
        if(mode=="--align"){replace(stageDemo(),{},5);}
        else if(mode=="--rotate"){replace(stageDemo(),{},7);}
        else if(mode=="--move"){replace(stageDemo(),{},5);}
        else if(mode=="--motion-space"){replace(robotDemo(),{},4);modes->button(2)->click();ruler->setValue(23);}
        else if(mode=="--blank"){welcome->hide();}
        else {
            replace(driveDemo(),{},2);
            if(mode=="--focus")focusMode->setChecked(true);
            if(mode=="--compact")resize(1024,680);
        }
        show();qApp->processEvents();view->fitAll();qApp->processEvents();
        if(mode=="--align"){
            beginTransform(aligner);
            aligner->pick(4);
            aligner->findChild<QDoubleSpinBox*>("alignGapX")->setValue(-12);
            qApp->processEvents();
        }
        if(mode=="--rotate"){
            beginTransform(rotator);
            rotator->findChild<QComboBox*>("rotationSnap")->setCurrentIndex(4);
            rotator->findChild<QDoubleSpinBox*>("rotationDegrees")->setValue(-45);
            qApp->processEvents();
        }
        if(mode=="--move"){
            beginMove();mover->findChild<QComboBox*>("moveSnap")->setCurrentIndex(4);
            mover->findChild<QDoubleSpinBox*>("deltaX")->setValue(12);
            mover->findChild<QDoubleSpinBox*>("deltaZ")->setValue(9);qApp->processEvents();
        }
        if(mode=="--commands"){findCommand(this,"fit",output);return;}
        if(!grab().save(output))throw std::runtime_error("Could not save studio preview.");
    }
    void exportSampleSheet(const QString& path){
        replace(driveDemo(),{},2);remember(1,"Drive assembly");
        view->orient("Top");remember(2,"Centre distance");
        auto detail=cameras[0].pose;
        detail.azimuth=-.24;detail.elevation=.75;detail.zoom*=2.6;
        detail.perspective=true;detail.orientation="Orbit";
        view->restoreCamera(detail,false);remember(3,"Tooth engagement");
        if(!cameraSheet().save(path,"PNG"))throw std::runtime_error("Cannot export the sample camera sheet.");
    }
    void test(){
        auto ensure=[](bool b,std::source_location where=std::source_location::current()){
            if(!b)throw std::runtime_error("Assembly UI validation failed at line "+std::to_string(where.line()));
        };
        ensure(data.parts.empty()&&selected==-1);
        replace(driveDemo(),{},2);
        ensure(data.parts.size()==15&&model.world.size()==15&&selected==2);
        const auto initialId=id;
        auto detail=view->cameraPose();
        detail.azimuth=-2.91;detail.elevation=.42;detail.zoom*=1.6;
        detail.pan={37.5,-18.25};detail.orientation="Orbit";detail.perspective=true;
        perspective->setChecked(true);view->restoreCamera(detail,false);
        remember(1,"  دنده  ");remember(2,"Detail");
        auto cameraState=live.status()["cameraPose"].toObject();
        ensure(cameras[0].label=="دنده"&&cameras[0].recall->isVisible());
        ensure(live.status()["bookmarks"].toArray().size()==2);
        auto beforeSheet=view->grab().toImage();
        auto sheet=cameraSheet();
        ensure(sheet.width()==1800&&sheet.height()<=1440&&sheet.height()>600);
        ensure(view->grab().toImage()==beforeSheet&&live.status()["cameraPose"].toObject()==cameraState);
        bool rejected=false;
        try{remember(3,"detail");}catch(const std::runtime_error&){rejected=true;}
        ensure(rejected&&cameras[2].label.isEmpty());
        cameras[1].remove->trigger();
        ensure(!cameras[1].recall->isVisible()&&cameras[0].recall->isVisible());
        view->orient("Top");perspective->setChecked(false);
        live.display({{"revision","test"},{"bookmark",QJsonObject{{"action","recall"},{"slot",1}}}});
        ensure(live.status()["cameraPose"].toObject()==cameraState&&perspective->isChecked()&&!view->cameraMoving());
        view->orient("Right");recall(1,true);
        ensure(view->cameraMoving()&&!live.ready());
        view->fitAll();ensure(!view->cameraMoving()&&view->cameraPose().pan.isNull());
        view->orient("Back");perspective->setChecked(false);recall(1,true);
        QEventLoop wait;
        QTimer poll;
        connect(&poll,&QTimer::timeout,&wait,[&]{if(!view->cameraMoving())wait.quit();});
        poll.start(20);QTimer::singleShot(4000,&wait,&QEventLoop::quit);
        wait.exec();poll.stop();
        // A deferred splitter layout can change the viewport while moving.
        // Match the exact lens and the pan relative to its fitted scale.
        auto returned=view->cameraPose();
        ensure(!view->cameraMoving()&&returned.azimuth==detail.azimuth&&
               returned.elevation==detail.elevation&&returned.perspective==detail.perspective&&
               returned.zoom==detail.zoom&&returned.orientation==detail.orientation);
        ensure(QLineF(returned.pan/returned.span,detail.pan/detail.span).length()<1.e-10);
        ensure(id==initialId&&undoStack.empty()&&selected==2);
        perspective->setChecked(false);view->orient("Iso");
        spin->setChecked(true);ensure(motion.isActive());advance();stopMotion();
        section->setCurrentIndex(1);explode->setValue(12);
        ensure(!view->grab().isNull());explode->setValue(0);section->setCurrentIndex(0);
        duplicate();ensure(data.parts.size()==16);history(false);ensure(data.parts.size()==15);
        history(true);ensure(data.parts.size()==16);removePart();ensure(data.parts.size()==15);
        select(0);auto z=model.poses[1].origin.z;draft.shape.height+=4;changeField();preview();
        ensure(model.poses[1].origin.z==z);apply();ensure(std::abs(model.poses[1].origin.z-z-4)<1.e-6);
        history(false);ensure(std::abs(model.poses[1].origin.z-z)<1.e-6);
        QTemporaryDir dir;file=dir.filePath("drive.zasm");ensure(save(false));
        ensure(cameras[0].recall->isVisible());
        replace(loadAssembly(file),file);ensure(model.world.size()==15);
        ensure(live.status()["bookmarks"].toArray().isEmpty()&&!cameras[0].recall->isVisible());
        replace(flangeDemo(),{},1);select(3);tabs->setCurrentIndex(2);inspect();
        ensure(checkResult->text().startsWith("Clearance"));
        Assembly pair;pair.parts={preset(Kind::Plate),preset(Kind::Plate)};
        pair.parts[0].shape.fillet=pair.parts[1].shape.fillet=0;pair.parts[1].offset.x=60;
        replace(pair);
        auto dest=dir.filePath("cut.step");auto output=runAnalysis("cut",dest);
        ensure(std::abs(output["volumeMm3"].toDouble()-30000)<1.e-6&&QFileInfo(dest).size()>100);
        auto scan=runAnalysis("scan");
        auto rows=scan["findings"].toArray();
        ensure(scan["complete"].toBool()&&scan["interferences"].toInt()==1&&rows.size()==1);
        ensure(std::abs(rows[0].toObject()["overlapMm3"].toDouble()-10000)<1.e-6);
        showScan(this,data,scan,dir.filePath("report.png"));
        ensure(QFileInfo(dir.filePath("report.png")).size()>100);
        writeScanCsv(data,scan,dir.filePath("report.csv"));
        ensure(QFileInfo(dir.filePath("report.csv")).size()>100);
        replace(bracketDemo());driveDimension(draft.shape,2,80);
        changeField();preview();apply();ensure(std::abs(model.mass-74.25)<1.e-6);
        history(false);ensure(std::abs(model.mass-60.75)<1.e-6);
        ensure(exportProfileDxf(draft.shape.points,1,dir.filePath("angle.dxf"))==1);
        file=dir.filePath("bracket.zasm");ensure(save(false));
        replace(loadAssembly(file),file);
        ensure(draft.shape.constraints.size()==12);
        replace(bearingDemo());ensure(model.world.size()==14);
        replace(stageDemo(),{},5);tabs->setCurrentIndex(1);
        ensure(model.world.size()==15&&driver==-1);
        auto grip=model.poses.at(9).origin;
        spin->setChecked(true);ensure(motion.isActive()&&driver==5);advance();stopMotion();
        ensure(data.parts[5].travel==28);
        draft.travel=48;changeField();preview();apply();
        ensure(std::abs(model.poses[9].origin.x-grip.x-20)<1.e-6);history(false);
        select(7);spin->setChecked(true);ensure(driver==7);advance();stopMotion();
        auto samples=runAnalysis("study",{},0,{"6","6","5","12"});
        ensure(samples["contacts"].toInt()==1&&samples["interferences"].toInt()==1);
        showStudyReport(this,data,samples,dir.filePath("study.png"));
        auto masses=runAnalysis("mass");ensure(std::abs(masses["massG"].toDouble()-model.mass)<.001);
        showMassReport(this,data,masses,dir.filePath("mass.png"));
        replace(ductDemo(),{},1);auto outlet=model.poses.at(2).origin;
        draft.shape.shiftX+=7;draft.shape.height+=4;changeField();preview();apply();
        ensure(std::abs(model.poses[2].origin.x-outlet.x-7)<1.e-5);
        ensure(std::abs(model.poses[2].origin.z-outlet.z-4)<1.e-5);
        history(false);ensure(id==checkpoint);
        testAIWorkspace();
        testPatternDialog();
        testSequenceDialog();
        testTraceDialog();
        testSweepDialog();
        testGuardDialog();
        testAuditDialog();
        testMotionDialog();
        testSheetDialog();
        replace(sheetDemo());
        ensure(data.parts[0].shape.kind==Kind::Sheet);
        const auto initial=model.local[0];
        auto calibrated=data;
        calibrated.parts[0].shape.kFactor=.36;
        change(std::move(calibrated),0);
        ensure(model.local[0]==initial);
        history(false);ensure(data.parts[0].shape.kFactor==.42);
        history(true);ensure(data.parts[0].shape.kFactor==.36);
        history(false);ensure(id==checkpoint);
        testCutsDialog();
        replace(machiningDemo());
        showSectionDialog(this,data,model,-1,dir.filePath("section.png"));
        ensure(QFileInfo(dir.filePath("section.png")).size()>1000);
        auto pick=chooseSectionSample(this,data,model,"Z",1,dir.filePath("section-study.png"));
        ensure(pick&&std::abs(*pick-11.5)<1.e-5&&QFileInfo(dir.filePath("section-study.png")).size()>1000);
        ensure(constraintLinks().size()==4);
        auto plate=data;plate.parameters.at(0).value=150;
        updateParameters(plate);change(std::move(plate),0);
        ensure(std::abs(model.poses[1].origin.x+63)<1.e-6);
        history(false);ensure(std::abs(model.poses[1].origin.x+48)<1.e-6&&id==checkpoint);
        history(true);ensure(data.parts[0].shape.cuts.size()==6);
        history(false);
        testParametersDialog();
        testVariantsDialog();
        replace(parametersDemo());
        const QJsonObject fitInputs{{"holeId",2},{"shaftId",1},{"parameter","clearance"},
            {"values",QJsonArray{.157,.158}},{"settings",QJsonObject{{"requiredRadialMm",.13},{"maximumRadialMm",.18}}}};
        change(fitStudyCandidate(data,fitInputs,2),1,true);
        ensure(std::abs(data.parts.at(1).shape.bore-24.316)<1.e-8);
        history(false);ensure(id==checkpoint&&std::abs(data.parts.at(1).shape.bore-24.3)<1.e-8);
        history(true);ensure(std::abs(data.parts.at(1).shape.bore-24.316)<1.e-8);
        history(false);
        auto resized=data;
        resized.parameters.at(0).value=28;
        updateParameters(resized);
        change(std::move(resized),0);
        ensure(std::abs(data.parts.at(1).shape.bore-28.3)<1.e-8);
        history(false);ensure(data.parts.at(0).shape.length==24&&id==checkpoint);
        history(true);ensure(data.parts.at(0).shape.length==28);
        history(false);
        replace(stageDemo(),{},5);live.selfTest(dir.path());
        testSketchPad();
    }
};

void Studio::alignmentChecks(){
    auto check=[](bool ok,std::source_location line=std::source_location::current()){
        if(!ok)throw std::runtime_error("Alignment check failed at "+std::to_string(line.line()));
    };
    auto close=[](double a,double b){return std::abs(a-b)<1.e-6;};
    auto key=[this](int code){
        QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier);
        QApplication::sendEvent(view,&press);
    };
    auto mouse=[this](QEvent::Type kind,QPointF point,Qt::MouseButton button,Qt::MouseButtons buttons){
        QMouseEvent event(kind,point,point,button,buttons,Qt::NoModifier);
        QApplication::sendEvent(view,&event);
    };
    check(!actions["Align"]->isEnabled()&&!rail->isVisible());
    replace(stageDemo(),{},5);qApp->processEvents();view->fitAll();
    const auto initial=id;
    const double travel=data.parts[5].travel;
    auto origin=model.poses[5].origin,grip=model.poses[9].origin;
    auto reference=model.poses[4].origin;
    visibility(4);alignKey->click();check(moving&&!aligner->pick(4));
    key(Qt::Key_Escape);visibility(4);
    isolate->setChecked(true);actions["Align"]->trigger();check(!moving);isolate->setChecked(false);
    alignKey->click();qApp->processEvents();
    check(moving&&transform==aligner&&aligner->isVisible()&&!live.ready()&&alignKey->isChecked());
    check(!actions["Save"]->isEnabled()&&!rotateKey->isEnabled()&&!moveKey->isEnabled());
    check(!aligner->pick(5)&&!aligner->pick(6)&&!aligner->pick(9)&&aligner->reference()==-1);
    key(Qt::Key_Return);check(moving&&id==initial);
    auto gap=aligner->findChild<QDoubleSpinBox*>("alignGapX");
    auto chooser=aligner->findChild<QComboBox*>("alignTarget");
    auto active=aligner->findChild<QToolButton*>("alignX");
    auto centers=aligner->findChild<QPushButton*>("alignPreset1");
    auto stack=aligner->findChild<QPushButton*>("alignPreset2");
    check(gap&&chooser&&active&&centers&&stack);
    view->orient("Top");
    chooser->setCurrentIndex(chooser->findData(4));
    check(aligner->reference()==4&&aligner->modified()&&active->isChecked());
    auto hit=view->alignmentTargetPoint();check(!hit.isNull());
    key(Qt::Key_Escape);check(!moving&&view->alignmentTargetPoint().isNull()&&undoStack.empty());
    // Select the same exposed stop through the real viewport pick buffer.
    actions["Align"]->trigger();qApp->processEvents();
    mouse(QEvent::MouseButtonPress,hit,Qt::LeftButton,Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease,hit,Qt::LeftButton,Qt::NoButton);
    check(selected==5&&aligner->reference()==4&&aligner->modified());
    key(Qt::Key_X);check(!aligner->hasAxes()&&!aligner->modified());
    key(Qt::Key_Return);check(moving&&id==initial);
    key(Qt::Key_X);gap->setValue(-72);check(!aligner->modified());
    key(Qt::Key_Return);check(moving&&id==initial);
    gap->setValue(-12);check(aligner->modified()&&close(model.poses[5].origin.x,origin.x));
    auto diagram=aligner->findChild<QWidget*>("alignDiagram");
    check(diagram&&diagram->isVisible());
    auto scrub=[diagram](QEvent::Type type,int x,Qt::MouseButton button,Qt::MouseButtons held){
        const QPointF at(x,40);
        QMouseEvent event(type,at,at,button,held,Qt::ControlModifier);
        QApplication::sendEvent(diagram,&event);
    };
    scrub(QEvent::MouseButtonPress,101,Qt::LeftButton,Qt::LeftButton);
    scrub(QEvent::MouseMove,121,Qt::NoButton,Qt::LeftButton);
    check(aligner->dragging()&&gap->value()>-12&&gap->value()==std::round(gap->value()));
    QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QApplication::sendEvent(diagram,&esc);
    check(!aligner->dragging()&&close(gap->value(),-12)&&id==initial);
    scrub(QEvent::MouseButtonPress,101,Qt::LeftButton,Qt::LeftButton);
    scrub(QEvent::MouseButtonRelease,83,Qt::LeftButton,Qt::NoButton);
    check(!aligner->dragging()&&gap->value()<-12);
    gap->setValue(-12);
    auto candidate=aligner->candidate(data,model,5);
    check(close(candidate.offset.x-data.parts[5].offset.x,60.));
    centers->click();check(aligner->findChild<QToolButton*>("alignY")->isChecked());
    stack->click();check(!active->isChecked()&&aligner->findChild<QToolButton*>("alignZ")->isChecked());
    pointer->click();check(!moving&&id==initial&&undoStack.empty()&&live.ready());
    actions["Align"]->trigger();check(aligner->pick(4));
    gap->setValue(-12);key(Qt::Key_Return);
    check(!moving&&undoStack.size()==1&&live.ready()&&actions["Save"]->isEnabled());
    check(close(model.world[4]->low.x-model.world[5]->high.x,12.));
    check(close(model.poses[5].origin.x-origin.x,60.)&&close(model.poses[9].origin.x-grip.x,60.));
    check(close(data.parts[5].travel,travel)&&close(model.poses[4].origin.x,reference.x));
    history(false);check(id==initial&&close(model.poses[9].origin.x,grip.x));
    history(true);check(close(model.world[4]->low.x-model.world[5]->high.x,12.));
    history(false);focusMode->trigger();actions["Align"]->trigger();
    check(aligner->pick(4));key(Qt::Key_Escape);check(!moving&&rightPanel->isHidden());
    focusMode->trigger();actions["New"]->trigger();check(data.parts.empty()&&!actions["Align"]->isEnabled());
}
void Studio::rotationChecks(){
    auto check=[](bool ok,std::source_location line=std::source_location::current()){
        if(!ok)throw std::runtime_error("Rotation check failed at "+std::to_string(line.line()));
    };
    auto close=[](double a,double b){return std::abs(a-b)<1.e-6;};
    auto key=[this](int code){
        QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier);
        QApplication::sendEvent(view,&press);
    };
    auto mouse=[this](QEvent::Type kind,QPointF point,Qt::MouseButton button,Qt::MouseButtons buttons){
        QMouseEvent event(kind,point,point,button,buttons,Qt::NoModifier);
        QApplication::sendEvent(view,&event);
    };
    check(!actions["Rotate"]->isEnabled()&&!rail->isVisible());
    replace(stageDemo(),{},7);qApp->processEvents();view->fitAll();
    check(rail->isVisible()&&pointer->isChecked());
    railToggle->trigger();check(!rail->isVisible());railToggle->trigger();
    const auto initial=id;
    const auto pivotBefore=rotationPivot(data,model,7,"attachment");
    const auto grip=model.poses[9].origin;
    const auto travel=data.parts[7].travel;
    rotateKey->click();qApp->processEvents();
    check(moving&&transform==rotator&&rotator->isVisible()&&!live.ready()&&rotateKey->isChecked());
    check(!actions["Save"]->isEnabled()&&!moveKey->isEnabled());
    auto angle=rotator->findChild<QDoubleSpinBox*>("rotationDegrees");
    auto snap=rotator->findChild<QComboBox*>("rotationSnap");
    auto frame=rotator->findChild<QComboBox*>("rotationFrame");
    auto pivot=rotator->findChild<QComboBox*>("rotationPivot");
    check(angle&&snap&&frame&&pivot);
    snap->setCurrentIndex(0);
    for(int axis=0;axis<3;++axis){
        const auto hit=view->rotationHandle(axis);
        check(!hit.isNull());
        mouse(QEvent::MouseButtonPress,hit,Qt::LeftButton,Qt::LeftButton);
        check(rotator->dragging());
        mouse(QEvent::MouseMove,hit+QPointF(42,25),Qt::NoButton,Qt::LeftButton);
        check(rotator->modified()&&id==initial);
        key(Qt::Key_Escape);
        check(moving&&!rotator->dragging()&&!rotator->modified());
        mouse(QEvent::MouseButtonRelease,hit+QPointF(42,25),Qt::LeftButton,Qt::NoButton);
    }
    snap->setCurrentIndex(snap->findData(15.));
    rotator->begin(2);rotator->drag(37.6);rotator->release(true);previewMove();
    check(close(angle->value(),45)&&id==initial);
    key(Qt::Key_X);frame->setCurrentIndex(2);pivot->setCurrentIndex(1);previewMove();
    check(close(angle->value(),45)&&rotator->status().contains("Local X"));
    rotator->begin(1);rotator->drag(-28);check(close(angle->value(),-30));
    rotator->release(false);check(close(angle->value(),45)&&rotator->status().contains("Local X"));
    pointer->click();check(!moving&&undoStack.empty()&&live.ready()&&id==initial);
    rotateKey->click();check(moving);rotateKey->click();check(!moving&&id==initial);
    actions["Rotate"]->trigger();
    check(frame->currentIndex()==0&&pivot->currentIndex()==0&&!rotator->modified());
    angle->setValue(360);finishMove(true);check(moving&&id==initial);
    angle->setValue(-45);key(Qt::Key_Z);previewMove();key(Qt::Key_Return);
    check(!moving&&undoStack.size()==1&&live.ready()&&actions["Save"]->isEnabled());
    const auto pivotAfter=rotationPivot(data,model,7,"attachment");
    check(close(pivotBefore.x,pivotAfter.x)&&close(pivotBefore.y,pivotAfter.y)&&close(pivotBefore.z,pivotAfter.z));
    check(close(travel,data.parts[7].travel));
    const auto movedGrip=model.poses[9].origin;
    check(!close(grip.x,movedGrip.x)||!close(grip.y,movedGrip.y));
    check(close(movedGrip.x,pivotBefore.x+(grip.x-pivotBefore.x+grip.y-pivotBefore.y)/std::sqrt(2.)));
    history(false);check(id==initial&&close(model.poses[9].origin.y,grip.y));
    history(true);check(close(model.poses[9].origin.x,movedGrip.x));
    history(false);focusMode->trigger();check(!rail->isVisible());
    actions["Rotate"]->trigger();key(Qt::Key_Escape);check(!moving&&rightPanel->isHidden());
    focusMode->trigger();actions["New"]->trigger();check(data.parts.empty()&&!rail->isVisible());
}
void Studio::moveChecks(){
    auto check=[](bool ok,std::source_location line=std::source_location::current()){
        if(!ok)throw std::runtime_error("Move check failed at "+std::to_string(line.line()));
    };
    auto close=[](double a,double b){return std::abs(a-b)<1.e-6;};
    auto key=[this](int code){
        QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier);
        QApplication::sendEvent(view,&press);
    };
    auto mouse=[this](QEvent::Type kind,QPointF point,Qt::MouseButton button,Qt::MouseButtons buttons){
        QMouseEvent event(kind,point,point,button,buttons,Qt::NoModifier);
        QApplication::sendEvent(view,&event);
    };
    check(!actions["Move"]->isEnabled());
    Assembly a;
    auto base=preset(Kind::Plate);
    base.angles.z=90;
    auto pin=preset(Kind::Cylinder);pin.parent=0;pin.mate=1;
    auto top=preset(Kind::Cylinder);top.parent=1;top.mate=1;
    a.parts={base,pin,top};replace(a,{},1);
    qApp->processEvents();view->fitAll();
    auto origin=model.poses[1].origin,child=model.poses[2].origin;
    const auto initial=id;
    actions["Move"]->trigger();qApp->processEvents();
    check(moving&&!live.ready()&&mover->isVisible()&&mover->world());
    check(!actions["Save"]->isEnabled()&&!actions["Duplicate"]->isEnabled()&&!actions["New"]->isEnabled());
    auto x=mover->findChild<QDoubleSpinBox*>("deltaX"),y=mover->findChild<QDoubleSpinBox*>("deltaY");
    auto frame=mover->findChild<QComboBox*>("moveFrame"),snap=mover->findChild<QComboBox*>("moveSnap");
    check(x&&y&&frame&&snap);
    x->setValue(5.75);frame->setCurrentIndex(1);
    check(close(x->value(),0)&&close(y->value(),-5.75));
    frame->setCurrentIndex(0);check(close(x->value(),5.75)&&close(y->value(),0));
    check(id==initial&&model.poses[1].origin.x==origin.x);
    key(Qt::Key_Escape);check(!moving&&id==initial&&undoStack.empty()&&live.ready());
    beginMove();qApp->processEvents();
    snap->setCurrentIndex(snap->findData(1.));
    auto handle=view->moveHandle(0);
    check(!handle.isNull());
    mouse(QEvent::MouseButtonPress,handle,Qt::LeftButton,Qt::LeftButton);
    check(mover->activeAxis()==0);
    QKeyEvent fit(QEvent::ShortcutOverride,Qt::Key_F,Qt::NoModifier);
    fit.ignore();QApplication::sendEvent(view,&fit);check(fit.isAccepted());
    mouse(QEvent::MouseMove,handle+QPointF(42,0),Qt::NoButton,Qt::LeftButton);
    check(x->value()!=0&&x->value()==std::round(x->value()));
    key(Qt::Key_Escape);check(moving&&!mover->dragging()&&!mover->modified());
    mouse(QEvent::MouseButtonRelease,handle+QPointF(42,0),Qt::LeftButton,Qt::NoButton);
    view->setPerspective(true);
    handle=view->moveHandle(1);check(!handle.isNull());
    mouse(QEvent::MouseButtonPress,handle,Qt::LeftButton,Qt::LeftButton);
    check(mover->activeAxis()==1);
    mouse(QEvent::MouseButtonRelease,handle+QPointF(46,35),Qt::LeftButton,Qt::NoButton);
    check(!mover->dragging()&&mover->modified()&&id==initial);
    const auto orientation=view->cameraPose().orientation;
    QKeyEvent workspace(QEvent::KeyPress,Qt::Key_3,Qt::ControlModifier);
    QApplication::sendEvent(view,&workspace);check(view->cameraPose().orientation==orientation);
    mover->resetValues();view->setPerspective(false);
    x->setValue(1000001.);finishMove(true);check(moving&&id==initial);
    x->setValue(12.345);y->setValue(2.5);key(Qt::Key_Return);
    check(!moving&&undoStack.size()==1&&live.ready()&&actions["Save"]->isEnabled());
    check(close(model.poses[1].origin.x-origin.x,12.345)&&close(model.poses[1].origin.y-origin.y,2.5));
    check(close(model.poses[2].origin.x-child.x,12.345)&&close(model.poses[2].origin.y-child.y,2.5));
    check(close(data.parts[1].offset.y,-12.345)&&close(data.parts[1].offset.x,2.5));
    check(data.parts[1].parent==0&&data.parts[1].mate==1&&data.parts[2].parent==1);
    history(false);check(id==initial&&close(model.poses[2].origin.x,child.x));
    history(true);check(close(model.poses[2].origin.x-child.x,12.345));
    history(false);
    visibility(1);actions["Move"]->trigger();check(!moving);visibility(1);
    replace(stageDemo(),{},5);
    const double travel=data.parts[5].travel;
    const auto before=model.poses[5].origin;
    focusMode->trigger();actions["Move"]->trigger();qApp->processEvents();
    check(mover->isVisible());x->setValue(7);finishMove(true);
    check(!moving&&rightPanel->isHidden()&&close(data.parts[5].travel,travel));
    check(close(model.poses[5].origin.x-before.x,7));
    history(false);focusMode->trigger();
    actions["New"]->trigger();check(data.parts.empty());
}
}
QMainWindow* assemblyWindow(const QString& path){return new Studio(path);}
void sampleCameraSheet(const QString& path){
    Studio sample({});
    sample.show();qApp->processEvents();qApp->processEvents();
    sample.exportSampleSheet(path);
}
QMainWindow* startupAssemblyWindow(){
    std::unique_ptr<Studio> window;
    // Build the actual menus, tools and empty viewport during the film.
    // No sample solids are generated or added to the user's document.
    auto result=playStartupIntro([&]{
        if(!window)window=std::make_unique<Studio>(QString{});
        return true;
    },[&](const QRect& area)->QMainWindow*{
        auto frame=window->prepareWorkspace(area);
        frame.draw();frame.install();
        return window.release();
    });
    return result?result:assemblyWindow();
}
int liveFixture(const QString& folder,const QString& mode,const QString& picture){
    Studio w({});
    auto session=w.startTest(folder,mode);
    w.show();qApp->processEvents();
    if(!picture.isEmpty())return w.grab().save(picture)?0:1;
    auto dir=QDir(folder);
    QFile ready(dir.filePath("live-test.id"));
    if(!ready.open(QFile::WriteOnly|QFile::NewOnly))return 2;
    ready.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    if(ready.write(session.toLatin1())!=32||!ready.flush())return 2;
    ready.close();
    QTimer end;
    QObject::connect(&end,&QTimer::timeout,&w,[&]{
        if(dir.exists("live-test.stop"))qApp->exit(0);
    });
    end.start(100);
    QTimer::singleShot(180000,&w,[]{qApp->exit(3);});
    int result=qApp->exec();
    ready.remove();return result;
}
void testAlignment(){Studio w({});w.show();qApp->processEvents();w.alignmentChecks();}
void testRotation(){Studio w({});w.show();qApp->processEvents();w.rotationChecks();}
void testMove(){Studio w({});w.show();qApp->processEvents();w.moveChecks();}
void testStudio(){Studio w({});w.show();qApp->processEvents();w.studioChecks();}
void studioPicture(QString mode,QString output){Studio w({});w.picture(mode,output);}
void testAssemblyWindow(){Studio w({});w.show();qApp->processEvents();w.test();}
}
