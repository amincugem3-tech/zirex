#include "AssemblyWindow.h"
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
struct FirstModel {
    Assembly assembly=driveDemo();
    Build geometry=rebuild(assembly);
    Body display;
    FirstModel(){
        std::vector<const Geometry*> parts;
        for(const auto& part:geometry.world)parts.push_back(part.get());
        display=std::make_shared<Geometry>(compound(parts));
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
        connect(a,&QAction::triggered,this,[this,fn]{safe(fn);});if(onBar)toolbar->addAction(a);return a;
    }
    template<typename Fn>QAction* toggle(QMenu* m,QString name,QString icon,Fn f,bool bar=true){
        auto a=m->addAction(art::icon(icon),name);a->setCheckable(true);if(bar)toolbar->addAction(a);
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
        if(pending||motion.isActive()||view->cameraMoving())
            throw std::runtime_error("Finish the edit and stop motion before capturing saved cameras.");
        std::vector<CameraEntry> entries;
        for(int i=0;i<int(cameras.size());++i)if(!cameras[i].label.isEmpty())
            entries.push_back({i+1,cameras[i].label,cameras[i].pose});
        QString scope=isolate->isChecked()?"Isolated   /   "+data.parts[selected].name:
            QString("Assembly   /   %1 components").arg(data.parts.size());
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
        toolbar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);toolbar->setIconSize({24,24});
        auto logo=text("");logo->setPixmap(windowIcon().pixmap(32,32));toolbar->addWidget(logo);
        toolbar->addWidget(text("ZERIX","brand"));toolbar->addSeparator();
        tool(f,"New","new","Ctrl+N",[this]{
            bool ok=false;auto options=kinds();options.removeAll("STEP");
            auto choice=QInputDialog::getItem(this,"New assembly","First component",options,0,false,&ok);
            if(!ok)return;
            auto c=preset(Kind(kinds().indexOf(choice)));
            if(isProfile(c.shape.kind)&&!editSketch(this,c.shape.points,c.shape.constraints,c.shape.kind==Kind::Lathe))return;
            Assembly a;a.parts={c};replace(a);
        },true);
        tool(f,"Open","open","Ctrl+O",[this]{
            auto p=QFileDialog::getOpenFileName(this,"Open design",{},"Zerix designs (*.zasm *.zirex *.step *.stp *.STEP *.STP)");
            if(p.isEmpty())return;
            if(p.endsWith(".zasm",Qt::CaseInsensitive)){auto next=loadAssembly(p);replace(next,p);}
            else launchPart(p);
        },true);
        tool(f,"Save","save","Ctrl+S",[this]{save(false);},true);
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
        tool(f,"Sheet metal rail","sketch","",[this]{replace(sheetDemo());tabs->setCurrentIndex(0);});
        tool(f,"Machined plate","hole","",[this]{replace(machiningDemo());tabs->setCurrentIndex(0);});
        tool(f,"Shaft and housing","cyl","",[this]{replace(parametersDemo());tabs->setCurrentIndex(0);});
        tool(f,"Twin shuttle","axes","",[this]{replace(shuttleDemo(),{},3);tabs->setCurrentIndex(1);});
        tool(f,"Fast slider","axes","",[this]{replace(dashDemo(),{},1);tabs->setCurrentIndex(1);});
        tool(f,"SCARA fixture","axes","",[this]{replace(fixtureDemo(),{},19);tabs->setCurrentIndex(1);});
        tool(f,"SCARA robot","axes","",[this]{replace(robotDemo(),{},4);tabs->setCurrentIndex(1);});
        tool(f,"Linear stage","axes","",[this]{replace(stageDemo(),{},5);tabs->setCurrentIndex(1);});
        tool(f,"Transition duct","loft","",[this]{replace(ductDemo(),{},1);});
        tool(f,"Sensor housing","cyl","",[this]{replace(housingDemo(),{},0);});
        tool(f,"Panel grommet","lathe","",[this]{replace(draftDemo(),{},0);});
        tool(f,"Twin gear drive","gear","",[this]{replace(driveDemo(),{},2);});
        tool(f,"Flange coupling","hole","",[this]{replace(flangeDemo(),{},1);});
        tool(f,"Roller bearing","lathe","",[this]{replace(bearingDemo());});
        tool(f,"Parametric bracket","sketch","",[this]{replace(bracketDemo());});
        f->addSeparator();
        tool(f,"Part editor · .zirex","cube","Ctrl+P",[]{launchPart();});
        tool(f,"Close","out","Ctrl+Q",[this]{close();});
        toolbar->addSeparator();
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
        tool(e,"Duplicate","new","Ctrl+D",[this]{duplicate();});
        tool(e,"Remove component","out","Ctrl+Delete",[this]{removePart();});
        toolbar->addSeparator();
        for(int i=0;i<int(Kind::Step);++i)
            tool(add,kinds()[i],QStringList{"cube","cyl","hole","bolt","bolt","gear","sketch","cyl","lathe","loft"}[i],"",
                 [this,i]{insert(Kind(i));});
        tool(add,"Sheet metal","sketch","",[this]{insert(Kind::Sheet);});
        add->addSeparator();
        tool(add,"From STEP or .zirex…","open","Ctrl+I",[this]{insert(Kind::Step);});
        auto menu=new QToolButton;menu->setText("Insert");menu->setIcon(art::icon("new"));menu->setMenu(add);
        menu->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);menu->setIconSize({24,24});
        menu->setPopupMode(QToolButton::InstantPopup);toolbar->addWidget(menu);
        tool(e,"Sketch","sketch","",[this]{if(isProfile(draft.shape.kind))editProfile();else insert(Kind::Sketch);},true);
        tool(e,"Move","axes","",[this]{tabs->setCurrentIndex(1);},true);
        toolbar->addSeparator();
        tool(v,"Fit","fit","F",[this]{view->fitAll();},true);
        for(QString name:{"Iso","Front","Right","Top","Back","Bottom","Left"})
            tool(v,name,"cube","",[this,name]{view->orient(name);});
        cameraCommands(v);
        wire=toggle(v,"Wire","wire",[this](bool b){view->setWireframe(b);});
        toggle(v,"Grid","grid",[this](bool b){view->setGrid(b);},false)->setChecked(true);
        dimensions=toggle(v,"Dimensions","dim",[this](bool b){view->setDimensions(b);},false);
        perspective=toggle(v,"Perspective","cube",[this](bool b){view->setPerspective(b);},false);
        isolate=toggle(v,"Isolate","cyl",[this](bool){showModel(model,data,true);});
        toolbar->addSeparator();
        toggle(tools,"Measure","measure",[this](bool b){view->setMeasure(b);message(b?"Pick two points on the displayed mesh.":"Measurement off");});
        tool(tools,"Inspect","cross","",[this]{tabs->setCurrentIndex(2);},true);
        tool(tools,"Scan all…","scan","Ctrl+Shift+I",[this]{scan();},true);
        spin=toggle(tools,"Motion","gear",[this](bool b){play(b);});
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
        toolbar->addSeparator();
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
        tool(help,"Assembly basics","measure","F1",[this]{QMessageBox::information(this,"Zerix 0.23   /   زریکس",
            "Insert a part or a custom XY sketch. Pick a component to edit it.\n"
            "Use Move to set a position or follow an earlier component.\n"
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
    }
    QWidget* explorer(){
        auto host=new QWidget;host->setObjectName("panel");auto l=column(host);host->setMinimumWidth(175);
        l->addWidget(text("COMPONENTS","section"));
        list->setRootIsDecorated(false);list->setHeaderHidden(true);list->setIconSize({15,15});
        list->setIndentation(0);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);l->addWidget(list,1);
        connect(list,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* item){
            if(!loading&&item)safe([&]{select(list->indexOfTopLevelItem(item));});
        });
        auto ops=row();ops->addWidget(button("Duplicate",[this]{duplicate();}));ops->addWidget(button("Remove",[this]{removePart();}));
        l->addLayout(ops);l->addSpacing(8);l->addWidget(text("ASSEMBLY MASS","section"));l->addWidget(mass);l->addWidget(info);
        l->addWidget(button("Mass properties…",[this]{massReport();}));
        return host;
    }
    QWidget* scene(){
        auto host=new QWidget;auto l=column(host,0);l->setSpacing(0);
        auto h=new QWidget;h->setObjectName("bar");auto line=row(h);line->setContentsMargins(12,7,10,7);
        line->addWidget(title,1);title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto orientation=new QComboBox;orientation->addItems({"View…","Iso","Front","Top","Right","Left","Back","Bottom"});
        connect(orientation,&QComboBox::activated,this,[this,orientation](int i){if(i){view->orient(orientation->itemText(i));orientation->setCurrentIndex(0);}});
        auto camerasButton=new QToolButton;
        camerasButton->setMenu(cameraMenu);camerasButton->setIcon(art::icon("render"));
        camerasButton->setPopupMode(QToolButton::InstantPopup);
        camerasButton->setAccessibleName("Camera bookmarks");
        camerasButton->setToolTip("Camera bookmarks   /   Ctrl+B to save   /   Alt+1 to Alt+9 to recall");
        line->addWidget(stats);line->addWidget(orientation);line->addWidget(camerasButton);
        l->addWidget(h);l->addWidget(view,1);
        view->setDimensions(false);
        view->onStatus=[this](QString s){message(s);};
        view->onPick=[this](int face){
            if(!face||busy)return;
            for(int i=0;i<int(ranges.size());++i)if(face>=ranges[i].first&&face<=ranges[i].second){
                safe([&]{select(i);});break;
            }
        };
        auto dock=new QWidget;dock->setObjectName("dock");auto bottom=row(dock);bottom->setContentsMargins(12,9,12,9);
        bottom->addWidget(text("Explode"));explode->setRange(0,60);bottom->addWidget(explode,1);
        connect(explode,&QSlider::valueChanged,this,[this]{if(!loading)safe([&]{
            if(pending){note("Apply or reset the edit first.",true);QSignalBlocker b(explode);explode->setValue(0);return;}
            stopMotion();showModel(model,data,true);});});
        bottom->addSpacing(12);section->addItems({"Section off","X cut","Y cut","Z cut"});bottom->addWidget(section);
        slice->setRange(0,100);slice->setValue(50);bottom->addWidget(slice,1);bottom->addWidget(reverse);
        auto examine=button("Section properties…",[this]{sectionReport();});
        examine->setToolTip("Analyze the placed solids independently of viewport clipping   /   Ctrl+Shift+K");
        bottom->addWidget(examine);
        auto update=[this]{
            slice->setEnabled(section->currentIndex()!=0);reverse->setEnabled(slice->isEnabled());
            view->setSection(section->currentIndex()-1,slice->value()/100.,reverse->isChecked());};
        connect(section,&QComboBox::currentIndexChanged,this,update);connect(slice,&QSlider::valueChanged,this,update);
        connect(reverse,&QCheckBox::toggled,this,update);update();l->addWidget(dock);return host;
    }
    QWidget* properties(){
        auto host=new QWidget;host->setObjectName("panel");host->setMinimumWidth(265);auto l=column(host);
        l->addWidget(type);l->addWidget(tabs,1);tabs->setDocumentMode(true);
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
            stopMotion();QSignalBlocker block(explode);explode->setValue(0);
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
                b->setStyleSheet("color:#08665d;background:#e6f4f2;");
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
            throw std::runtime_error("Select a Sheet, use Insert > Sheet metal, or open File > Sheet metal rail.");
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
        field(design,"g/cm³",draft.density,.001,30);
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
        for(auto b:{resetButton,previewButton,applyButton})b->setEnabled(pending);
        undoAction->setEnabled(!undoStack.empty()&&!pending);redoAction->setEnabled(!redoStack.empty()&&!pending);
    }
    void showModel(const Build& b,const Assembly& a,bool fit=false,Body initial={}){
        auto parts=explode->value()?exploded(b,explode->value()):std::vector<Geometry>{};
        std::vector<const Geometry*> list;
        std::vector<QColor> colors;
        ranges.assign(a.parts.size(),{0,0});int face=1;
        for(int i=0;i<int(a.parts.size());++i){
            if(isolate->isChecked()&&selected!=i)continue;
            auto& g=parts.empty()?*b.world[i]:parts[i];
            list.push_back(&g);
            colors.insert(colors.end(),g.faces,QColor::fromRgb(a.parts[i].rgb));
            ranges[i]={face,face+g.faces-1};face+=g.faces;
        }
        auto g=initial?std::move(initial):std::make_shared<Geometry>(compound(list));
        view->setGeometryData(g,fit);view->setFaceColors(colors);
        if(!isolate->isChecked()&&!motion.isActive())view->setHighlight(ranges[selected].first,ranges[selected].second);
        auto countLabel=[](int n,QString singular){
            return QString::number(n)+" "+singular+(n==1?"":"s");
        };
        stats->setText(countLabel(int(list.size()),"part")+"   /   "+countLabel(g->faces,"face"));
        mass->setText(fmt(b.mass)+" g");
        info->setText(countLabel(int(a.parts.size()),"component")+"   /   "+countLabel(g->solids,"solid"));
    }
    void refresh(bool fit=false,Body initial={}){
        loading=true;
        selected=std::clamp(selected,0,int(data.parts.size())-1);
        pending=false;draft=data.parts[selected];
        list->clear();
        for(int i=0;i<int(data.parts.size());++i){
            auto& c=data.parts[i];QPixmap swatch(14,14);swatch.fill(Qt::transparent);
            QPainter p(&swatch);p.setPen(QColor::fromRgb(c.rgb).darker(120));p.setBrush(QColor::fromRgb(c.rgb));p.drawRoundedRect(1,1,12,12,3,3);p.end();
            auto item=new QTreeWidgetItem(list);item->setIcon(0,QIcon(swatch));item->setText(0,numbered(c,i));
            item->setToolTip(0,kinds()[int(c.shape.kind)]+(c.parent<0?" • World":QString(" • Parent %1").arg(c.parent+1)));
        }
        list->setCurrentItem(list->topLevelItem(selected));
        panel();buttons();loading=false;
        title->setText(data.title+(id==checkpoint?"":" *"));setWindowTitle(title->text()+"   —   Zerix  /  Assembly  •  زریکس");
        showModel(model,data,fit,std::move(initial));
        note("Edit a dimension, then preview or apply.");
        message("Drag to orbit   /   Right drag to pan   /   Wheel to zoom   /   F to fit");
    }
    void resetCameraModes(){
        QSignalBlocker ex(explode),iso(isolate);explode->setValue(0);isolate->setChecked(false);section->setCurrentIndex(0);
    }
    void select(int i){
        if(i==selected)return;
        if(!ready()){QSignalBlocker block(list);list->setCurrentItem(list->topLevelItem(selected));return;}
        selected=i;
        QSignalBlocker block(list);list->setCurrentItem(list->topLevelItem(i));
        draft=data.parts[i];panel();
        if(isolate->isChecked())showModel(model,data,true);
        else view->setHighlight(ranges[i].first,ranges[i].second);
        note("Edit a dimension, then preview or apply.");
    }
    bool ready(){
        stopMotion();
        if(!pending)return true;
        note("Apply or reset your current edit first.",true);return false;
    }
    void change(Assembly next,int item,bool fit=false){
        auto result=rebuild(next,&model);
        if(undoStack.size()>=48)undoStack.erase(undoStack.begin());
        undoStack.push_back({std::move(data),selected,id});redoStack.clear();
        model=std::move(result);data=std::move(next);id=++serial;selected=item;live.changed();
        refresh(fit);
    }
    void history(bool redo){
        if(!ready())return;
        auto& from=redo?redoStack:undoStack;auto& to=redo?undoStack:redoStack;
        if(from.empty())return;
        auto b=rebuild(from.back().data,&model);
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
        if(!ready())return;
        Component c=preset(k);
        if(k==Kind::Step){
            auto path=QFileDialog::getOpenFileName(this,"Insert component",{},"STEP or Zerix (*.zirex *.step *.stp *.STEP *.STP)");
            if(path.isEmpty())return;
            c=path.endsWith(".zirex",Qt::CaseInsensitive)?fromProject(path):embedStep(path);
        }
        if(isProfile(k)&&!editSketch(this,c.shape.points,c.shape.constraints,c.shape.kind==Kind::Lathe))return;
        if(k!=Kind::Step){c.parent=selected;c.mate=1;}
        if(k==Kind::Sheet)c.mate=3; // align the bottom of the folded bounds to the support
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
        if(data.parts.size()<2)throw std::runtime_error("Keep at least one component.");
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
        saveAssembly(data,p);file=p;checkpoint=id;refresh();message("Saved "+file);return true;
    }
    bool mayLeave(){
        if(busy)return false;
        stopMotion();
        if(pending){
            if(QMessageBox::question(this,"Unapplied edit","Discard this edit?",QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Discard)return false;
            refresh();
        }
        if(id==checkpoint)return true;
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
        live.stop();model=std::move(b);data=std::move(a);
        undoStack.clear();redoStack.clear();selected=selection;id=checkpoint=++serial;file=path;
        for(auto& camera:cameras){camera.label.clear();camera.pose={};}
        updateCameras();
        resetCameraModes();tabs->setCurrentIndex(0);refresh(true,std::move(initial));view->orient("Iso");
    }
    void stopMotion(){if(spin&&spin->isChecked())spin->setChecked(false);}
    void play(bool on){
        if(!on){motion.stop();showModel(model,data);message("Motion stopped. Original positions restored.");return;}
        auto stop=[&](QString why){QSignalBlocker block(spin);spin->setChecked(false);note(why,true);};
        if(pending){stop("Apply or reset the edit first.");return;}
        if(explode->value()){stop("Return Explode to zero for the motion preview.");return;}
        driver=jointForSelection();
        if(driver>=0){
            auto& c=data.parts[driver];
            double t=std::clamp((c.travel-c.lower)/(c.upper-c.lower),0.,1.);
            phase=std::acos(1-2*t);
            motion.start(70);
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
        phase=0;motion.start(70);
        message(QString("Gear ratio  %1 : %2    /    Kinematic preview only. Click Motion to stop.").arg(a.count).arg(b.count));
    }
    void advance(){
        if(driver>=0){
            phase=std::fmod(phase+.065,2*std::numbers::pi);
            auto next=data;auto& c=next.parts.at(driver);
            c.travel=std::lerp(c.lower,c.upper,(1-std::cos(phase))*.5);
            auto state=rebuild(next,&model);
            showModel(state,next);
            message(QString("Motion   /   %1    %2 %3    /    Preview only. Use Travel study to check sample positions.")
                    .arg(c.name,fmt(c.travel),c.mate==4?"°":"mm"));
            return;
        }
        phase=std::fmod(phase+2.,360.*data.parts[driveB].shape.count);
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
        live.ready=[this]{return !busy&&!pending&&!loading&&!motion.isActive()&&!view->cameraMoving();};
        live.status=[this]{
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
                    {"pendingEdit",pending},{"motion",motion.isActive()},{"ready",live.ready()},
                    {"canUndo",!undoStack.empty()},{"canRedo",!redoStack.empty()},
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
            if((redo?redoStack:undoStack).empty())throw std::runtime_error("No history entry is available.");
            history(redo);
        };
    }
public:
    QString startTest(const QString& folder,const QString& mode){
        replace(stageDemo(),{},5);tabs->setCurrentIndex(1);
        return live.start(folder,mode);
    }
    explicit Studio(const QString& path,FirstModel* first=nullptr){
        setWindowIcon(QIcon(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
        resize(1440,880);setMinimumSize(900,620);
        commands();
        auto host=new QWidget;setCentralWidget(host);auto l=column(host,0);l->setSpacing(0);
        l->addWidget(live.banner());
        auto split=new QSplitter;split->setChildrenCollapsible(false);split->setHandleWidth(1);
        split->addWidget(explorer());split->addWidget(scene());split->addWidget(properties());
        split->setStretchFactor(0,0);split->setStretchFactor(1,1);split->setStretchFactor(2,0);
        split->setSizes({235,906,297});l->addWidget(split,1);
        // The fixed version label sets the footer height. A bookmark in a
        // different script may use taller fallback glyphs. Do not let its
        // status message resize the viewport immediately after a recall.
        status->setTextFormat(Qt::PlainText);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        auto footer=row();footer->setSpacing(0);footer->addWidget(status,1);footer->addWidget(text("ASSEMBLY    /    mm    /    0.18","status"));
        l->addLayout(footer);
        connect(&motion,&QTimer::timeout,this,[this]{try{advance();}catch(const std::exception& e){stopMotion();note(e.what(),true);}});
        bindLive();
        if(first)installAssembly(std::move(first->assembly),std::move(first->geometry),{},2,std::move(first->display));
        else if(path.isEmpty())replace(driveDemo(),{},2);
        else replace(loadAssembly(path),path);
        if(!first)QTimer::singleShot(0,this,[this]{view->fitAll();});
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
    void exportSampleSheet(const QString& path){
        remember(1,"Drive assembly");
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
}
QMainWindow* assemblyWindow(const QString& path){return new Studio(path);}
void sampleCameraSheet(const QString& path){
    Studio sample({});
    sample.show();qApp->processEvents();qApp->processEvents();
    sample.exportSampleSheet(path);
}
QMainWindow* startupAssemblyWindow(){
    std::optional<FirstModel> model;
    std::unique_ptr<Studio> window;
    Viewport::InitialFrame frame;
    std::exception_ptr failure;
    std::atomic<bool> ready=false;
    // At most one worker. Its destructor joins before any captured data
    // can go away, even if the event loop exits unexpectedly.
    std::jthread worker;
    auto start=[&](auto task){
        ready=false;
        try{
            worker=std::jthread([&,task]{
                try{task();}
                catch(...){failure=std::current_exception();}
                ready=true;
            });
        }catch(const std::system_error&){
            task(); // No worker available. Do the same work synchronously.
            ready=true;
        }
    };
    auto complete=[&]{
        if(!ready)return false;
        if(worker.joinable())worker.join();
        if(failure)std::rethrow_exception(failure);
        return true;
    };
    auto result=playStartupIntro([&]{
        if(!worker.joinable())start([&]{model.emplace();});
        return complete();
    },[&](const QRect& area)->QMainWindow*{
        if(!window){
            window=std::make_unique<Studio>(QString{},&*model);
            frame=window->prepareWorkspace(area);
            start(frame.draw);
        }
        if(!complete())return nullptr;
        frame.install();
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
void testAssemblyWindow(){Studio w({});w.show();qApp->processEvents();w.test();}
}
