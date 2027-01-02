#include "AssemblyWindow.h"
#include "Commands.h"
#include "Intro.h"
#include "AgentView.h"
#include "AIWorkspace.h"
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
#include "adapters/Sequence.h"
#include "VariantsDialog.h"
#include "SketchPad.h"
#include "ScanReport.h"
#include "SectionDialog.h"
#include "SectionStudyDialog.h"
#include "MassReport.h"
#include "DraftDialog.h"
#include "WallDialog.h"
#include "CaliperDialog.h"
#include "DeltaDialog.h"
#include "FitDialog.h"
#include "FitWindowDialog.h"
#include "FitStudyDialog.h"
#include "WallSizes.h"
#include "StudyReport.h"
#include "adapters/Parameters.h"
#include "adapters/TravelStudy.h"
#include "adapters/MassProperties.h"
#include "adapters/Clash.h"
#include "adapters/PartJson.h"
#include "Viewport.h"
#include "adapters/Exchange.h"
#include "adapters/sqlite/Project.h"
#include "branding.h"
#include <QtWidgets>
#include <QProcess>
#include <cmath>
#include <optional>
#include <stdexcept>
using namespace zx;

namespace {
using Shape=std::shared_ptr<const Geometry>;
QString asset(QString name) {
    return QCoreApplication::applicationDirPath()+"/"+name;
}
QString number(double n) { return QLocale(QLocale::English).toString(n,'f',2); }
QLabel* label(const QString& text, const QString& id={}) {
    auto l=new QLabel(text); l->setObjectName(id); l->setTextFormat(Qt::PlainText); return l;
}
QVBoxLayout* column(QWidget* host, int x=13,int y=12,int gap=7) {
    auto v=new QVBoxLayout(host);v->setContentsMargins(x,y,x,y);v->setSpacing(gap);return v;
}
QHBoxLayout* row(QWidget* host=nullptr, int x=0,int y=0) {
    auto h=host?new QHBoxLayout(host):new QHBoxLayout;
    h->setContentsMargins(x,y,x,y);h->setSpacing(7);return h;
}
Part sample() {
    Part p; p.fillet=6; p.holes=3; p.pitch=21; p.diameter=9;
    return p;
}
class Workbench final: public QMainWindow {
    Document doc{Part{}};
    Shape actual, shown;
    std::optional<Proposal> proposal;
    QString file;
    bool imported=false,dirty=false,updating=false,modified=false;
    QColor color{"#83a8c3"};
    Viewport *view=new Viewport;
    QTreeWidget* tree=new QTreeWidget;
    QTreeWidgetItem *body=nullptr;
    QComboBox *profile=new QComboBox;
    QDoubleSpinBox *length=nullptr,*widthField=nullptr,*pad=nullptr,*radius=nullptr,*diameter=nullptr,*pitch=nullptr;
    QSpinBox* count=new QSpinBox;
    QWidget *panel=nullptr,*assistant=nullptr;
    QLineEdit* prompt=new QLineEdit;
    QLabel *hint=nullptr,*status=nullptr,*stat=nullptr,*modelTitle=nullptr,*revision=nullptr,*lengthLabel=nullptr,
           *volume=nullptr,*surface=nullptr,*mass=nullptr,*selection=nullptr,*swatch=nullptr;
    QComboBox* material=new QComboBox;
    QPushButton* accept=nullptr,*reset=nullptr,*preview=nullptr;
    QAction *undoAction=nullptr,*redoAction=nullptr,*hideAction=nullptr,*saveAction=nullptr,*saveAsAction=nullptr;
    QList<QAction*> nativeOnly;
    QTimer autoPreview;
    bool busy=false;
    QString partName() const {
        return file.isEmpty()?QStringLiteral("Untitled part"):QFileInfo(file).fileName();
    }
    void message(const QString& t){status->setText(t);status->setToolTip(t);}
    void notice(const QString& t,bool problem=false) {
        hint->setObjectName(problem?"error":"note");
        hint->style()->unpolish(hint); hint->style()->polish(hint);
        hint->setText(t); hint->setToolTip(t);
    }
    void report(const std::exception& e){QMessageBox::warning(this,"Zerix",QString::fromUtf8(e.what()));}
    template<typename F> QAction* action(QMenu* m,QString text,QString key,QString icon,F callback) {
        auto a=m->addAction(art::icon(icon),text);
        if (!key.isEmpty()) a->setShortcut(QKeySequence(key));
        connect(a,&QAction::triggered,this,[this,callback](){
            try { callback(); } catch(const std::exception& e){report(e);}
        });
        return a;
    }
    void commands() {
        auto f=menuBar()->addMenu("&File"), edit=menuBar()->addMenu("&Edit");
        auto v=menuBar()->addMenu("&View"), ex=menuBar()->addMenu("E&xport"), help=menuBar()->addMenu("&Help");
        action(f,"Assembly studio…","Ctrl+Shift+A","gear",[]{
            auto w=assemblyWindow();w->setAttribute(Qt::WA_DeleteOnClose);w->show();
        });
        auto fresh=action(f,"New plate","Ctrl+N","new",[this]{newPart(Part{});});
        fresh->setIconText("New");
        action(f,"Mounting plate example","","hole",[this]{newPart(sample());});
        action(f,"Bushing example","","cyl",[this]{Part p;p.profile=Part::Profile::Cylinder;p.length=40;p.thickness=30;p.holes=1;p.diameter=22;newPart(p);});
        auto open=action(f,"Open…","Ctrl+O","open",[this]{
            auto name=QFileDialog::getOpenFileName(this,"Open part",{},"Zerix and STEP (*.zirex *.step *.stp *.STEP *.STP)");
            if (!name.isEmpty()&&mayLeave()) load(name);
        });
        open->setIconText("Open");
        saveAction=action(f,"Save","Ctrl+S","save",[this]{save(false);});
        saveAsAction=action(f,"Save as…","Ctrl+Shift+S","save",[this]{save(true);});
        f->addSeparator();
        action(f,"Close","Ctrl+Q","out",[this]{close();});
        undoAction=action(edit,"Undo","Ctrl+Z","undo",[this]{history(false);});
        redoAction=action(edit,"Redo","Ctrl+Y","redo",[this]{history(true);});
        auto fit=action(v,"Fit","F","fit",[this]{view->fitAll();});
        for(QString name:{"Iso","Front","Right","Top","Back","Bottom","Left"})
            action(v,name,"","cube",[this,name]{view->orient(name);});
        v->addSeparator();
        auto toggle=[&](QString text,QString ic,bool checked,void(Viewport::*fn)(bool)){
            auto a=v->addAction(art::icon(ic),text);a->setCheckable(true);a->setChecked(checked);
            connect(a,&QAction::toggled,view,fn); (view->*fn)(checked);return a;
        };
        auto wire=toggle("Wire","wire",false,&Viewport::setWireframe);
        auto grid=toggle("Grid","grid",true,&Viewport::setGrid);
        auto dims=toggle("Dimensions","dim",true,&Viewport::setDimensions);
        dims->setIconText("Dims");
        toggle("Perspective","cube",false,&Viewport::setPerspective);
        auto measure=toggle("Measure","measure",false,&Viewport::setMeasure);
        connect(measure,&QAction::toggled,this,[this](bool on){message(on?"Pick two points on the mesh to estimate the distance.":"Measurement off");});
        hideAction=toggle("Show solid","cube",true,&Viewport::setPartVisible);
        auto change=action(v,"Color","","color",[this]{
            auto next=QColorDialog::getColor(color,this,"Display and render color");
            if(next.isValid()){color=next;applyColor();}
        });
        change->setToolTip("Change display and render color for this session");
        auto step=action(ex,"STEP…","Ctrl+E","out",[this]{output("step");});
        step->setIconText("STEP");
        action(ex,"STL mesh (mm)…","","cube",[this]{output("stl");});
        action(ex,"3MF print mesh (mm)…","","cube",[this]{output("3mf");});
        nativeOnly<<action(ex,"OpenSCAD model…","","sketch",[this]{output("scad");})
                  <<action(ex,"FreeCAD document…","","cube",[this]{freecad();});
        auto glb=action(ex,"GLB (metres)…","","wire",[this]{output("glb");});
        glb->setIconText("GLB");
        ex->addSeparator();
        nativeOnly<<action(ex,"DXF profile (mm)…","","sketch",[this]{output("dxf");})
                  <<action(ex,"SVG profile (1:1)…","","sketch",[this]{output("svg");});
        auto drawing=action(ex,"Drawing sheet (SVG)…","","draw",[this]{output("svg",true);});
        drawing->setIconText("Drawing");nativeOnly<<drawing;
        ex->addSeparator();
        action(ex,"Blender scene…","","cube",[this]{studio("blend");});
        auto render=action(ex,"Studio render (PNG)…","","render",[this]{studio("png");});
        render->setIconText("Render");
        action(ex,"Choose FreeCADCmd executable…","","open",[this]{chooseFreeCAD();});
        action(ex,"Choose Blender executable…","","open",[this]{chooseBlender();});
        action(help,"Controls & scope","F1","measure",[this]{
            QMessageBox::information(this,"Zerix 0.27  /  Part design",
                "Edit dimensions in mm. Preview is temporary until Apply.\n"
                "Use File > New plate for the 80 × 50 × 10 benchmark.\n"
                "The local command accepts one thickness in English or Persian.\n\n"
                "Drag to orbit · Right drag to pan · Wheel to zoom · F to fit\n"
                "0 Iso · 1 Front · 3 Right · 7 Top · Esc clears face picking\n"
                "Select Measure, then pick two mesh points for an estimate.\n\n"
                "STEP opens as read-only solids without the feature history.\n"
                "Material and color are session settings. STL uses mm.\n"
                "Installed Blender enables PNG and .blend output.\n"
                "FreeCADCmd 1.0+ enables editable FCStd output.\n"
                "Engineering preview. Verify dimensions independently before fabrication.");
        });
        action(help,"Find command…","F3","search",[this]{findCommand(this);});
        addIntroActions(help,this);
        auto bar=addToolBar("Part design");bar->setMovable(false);bar->setFloatable(false);
        bar->setIconSize({18,18});bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        auto logo=label("");logo->setPixmap(windowIcon().pixmap(24,24));bar->addWidget(logo);
        bar->addWidget(label("ZERIX","brand"));
        for(auto group:{QList<QAction*>{fresh,open,saveAction},QList<QAction*>{undoAction,redoAction},
                        QList<QAction*>{fit,wire,grid,dims,measure},QList<QAction*>{change,step,glb,drawing,render}}){
            bar->addSeparator(); for(auto a:group)bar->addAction(a);
        }
    }
    QWidget* explorer() {
        auto host=new QWidget;host->setObjectName("panel");host->setMinimumWidth(180);
        auto box=column(host,12,12,5);
        box->addWidget(label("MODEL TREE","section"));
        tree->setHeaderHidden(true); tree->setIndentation(13); tree->setIconSize({17,17});
        tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree->setMinimumHeight(100); box->addWidget(tree,1);
        connect(tree,&QTreeWidget::itemSelectionChanged,this,[this]{view->setSelected(tree->currentItem()!=nullptr);});
        connect(tree,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem* item,int){
            if(imported)return;
            switch(item->data(0,Qt::UserRole).toInt()){
              case 1:length->setFocus();break;case 2:pad->setFocus();break;
              case 3:radius->setFocus();break;case 4:count->setFocus();break;default:view->fitAll();
            }
        });
        selection=label("No face selected","muted");box->addWidget(selection);
        box->addWidget(label("PHYSICAL PROPERTIES","section"));
        material->addItem("Aluminium   ·   2.70",2.70);material->addItem("Steel   ·   7.85",7.85);
        material->addItem("Titanium   ·   4.51",4.51);material->addItem("ABS   ·   1.04",1.04);
        material->addItem("Brass   ·   8.50",8.5);
        material->setToolTip("Nominal density in g/cm³ • session only");
        auto line=row();swatch=label("");swatch->setFixedSize(14,24);line->addWidget(swatch);line->addWidget(material,1);box->addLayout(line);
        connect(material,&QComboBox::currentIndexChanged,this,[this](int i){
            static const char* colors[]={"#83a8c3","#82929d","#747c8a","#4a8c82","#cba568"};
            color=QColor(colors[i]);applyColor();if(shown)metrics();
        });
        auto metric=[&](QString name){box->addWidget(label(name,"muted"));auto l=label("","stat");box->addWidget(l);return l;};
        volume=metric("Volume");surface=metric("Surface area");mass=metric("Estimated mass");
        return host;
    }
    void applyColor(){
        view->setColor(color);swatch->setStyleSheet("background:"+color.name()+";border-radius:3px;");
    }
    void metrics(){
        volume->setText(number(shown->volume)+" mm³");
        surface->setText(number(shown->area)+" mm²");
        mass->setText(number(shown->volume*material->currentData().toDouble()/1000.)+" g");
        stat->setText(QString("%1 %2    /    %3 faces").arg(shown->solids)
                      .arg(shown->solids==1?"solid":"solids").arg(shown->faces));
    }
    void rebuildTree(){
        const QSignalBlocker block(tree);tree->clear();
        auto item=[](QTreeWidgetItem* p,QString name,QString glyph,int id=0){
            auto it=new QTreeWidgetItem(p,{name});it->setIcon(0,art::icon(glyph));it->setData(0,Qt::UserRole,id);
            return it;
        };
        auto root=item(tree->invisibleRootItem(),imported?"Imported STEP":"Part.1","cube");
        body=item(root,imported?"B-rep":"PartBody","wire");
        if(!imported){
            const auto& p=doc.part();
            item(body,"Sketch.1   ·   XY",p.profile==Part::Profile::Cylinder?"cyl":"sketch",1);
            item(body,"Pad.1","cube",2);
            if(p.fillet)item(body,"Fillet.1","round",3);
            if(p.holes)item(body,"Pocket.1","hole",4);
            if(p.holes>1)item(body,QString("Pattern.1   × %1").arg(p.holes),"grid",4);
        }
        tree->expandAll();selection->setText("No face selected");
    }
    QWidget* editor(){
        panel=new QWidget;panel->setObjectName("panel");panel->setMinimumWidth(255);
        auto col=column(panel,12,12,8);
        col->addWidget(label("Part parameters","heading"));
        auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto contents=new QWidget;contents->setObjectName("sidebody");scroll->setWidget(contents);
        auto form=column(contents,0,0,7);col->addWidget(scroll,1);
        auto field=[&](QString text,QWidget* input){
            auto h=row(); auto title=label(text); h->addWidget(title,1);input->setMinimumWidth(110);
            input->setAccessibleName(text); h->addWidget(input);form->addLayout(h);return title;
        };
        auto mm=[this]{
            auto w=new QDoubleSpinBox; w->setDecimals(4);w->setRange(0.1,10000.);w->setSingleStep(1.);
            w->setKeyboardTracking(false);w->setAlignment(Qt::AlignRight);w->setMinimumWidth(115);
            connect(w,&QDoubleSpinBox::valueChanged,this,[this]{changed();});return w;
        };
        form->addWidget(label("01     SKETCH   /   mm","section"));
        profile->addItems({"Rectangle","Circle"});form->addWidget(profile);
        lengthLabel=field("Length",length=mm());field("Width",widthField=mm());
        form->addWidget(label("02     PAD & EDGES","section"));
        field("Thickness",pad=mm());field("Corner R",radius=mm());radius->setMinimum(0);
        form->addWidget(label("03     THROUGH HOLES","section"));
        count->setRange(0,64);count->setAlignment(Qt::AlignRight);count->setKeyboardTracking(false);
        field("Count",count);field("Diameter",diameter=mm());field("Pitch",pitch=mm());
        auto small=label("Pattern centred along X. Set count to zero for a solid profile.","muted");
        small->setWordWrap(true);form->addWidget(small);form->addStretch();
        connect(count,&QSpinBox::valueChanged,this,[this]{changed();});
        connect(profile,&QComboBox::currentIndexChanged,this,[this]{changed();});
        hint=label("","note");hint->setWordWrap(true);col->addWidget(hint);
        auto h=row();preview=new QPushButton("Preview");accept=new QPushButton("Apply");accept->setObjectName("primary");
        reset=new QPushButton("Reset");
        h->addWidget(reset);h->addWidget(preview);h->addWidget(accept);col->addLayout(h);
        connect(reset,&QPushButton::clicked,this,[this]{cancel();});
        connect(preview,&QPushButton::clicked,this,[this]{previewNow();});
        connect(accept,&QPushButton::clicked,this,[this]{apply();});
        return panel;
    }
    void enableFields() {
        const bool circ=profile->currentIndex()==1;
        lengthLabel->setText(circ?"Outer Ø":"Length");
        widthField->setEnabled(!circ);radius->setEnabled(!circ);
        diameter->setEnabled(count->value()>0);pitch->setEnabled(count->value()>1&&!circ);
        const QSignalBlocker block(count);count->setMaximum(circ?1:64);
    }
    void fill(const Part& p){
        updating=true;
        profile->setCurrentIndex(p.profile==Part::Profile::Cylinder?1:0);
        length->setValue(p.length);widthField->setValue(p.width);pad->setValue(p.thickness);
        radius->setValue(p.fillet);diameter->setValue(p.diameter);pitch->setValue(p.pitch);
        count->setMaximum(64);count->setValue(p.holes);enableFields();updating=false;
    }
    Part inputs() const{
        Part p;
        bool circ=profile->currentIndex()==1;
        p.profile=circ?Part::Profile::Cylinder:Part::Profile::Plate;
        p.length=length->value();p.width=circ?p.length:widthField->value();
        p.thickness=pad->value();p.fillet=circ?0:radius->value();
        p.holes=count->value();p.diameter=diameter->value();p.pitch=pitch->value();return p;
    }
    void changed(){
        if(updating||imported)return;
        enableFields();proposal.reset();accept->setEnabled(false);modified=true;
        notice("Updating preview…");autoPreview.start();
    }
    void display(Shape g,bool fit=false){
        shown=std::move(g); view->setGeometryData(shown,fit);view->setPreview(proposal.has_value());
        selection->setText("No face selected");metrics();
    }
    void refresh(bool fit=false){
        autoPreview.stop();proposal.reset();modified=false;accept->setEnabled(false);
        fill(doc.part());panel->setEnabled(!imported);assistant->setEnabled(!imported);
        for(auto* a:nativeOnly)a->setEnabled(!imported);
        undoAction->setEnabled(!imported&&doc.canUndo());redoAction->setEnabled(!imported&&doc.canRedo());
        saveAction->setEnabled(!imported);saveAsAction->setEnabled(!imported);
        notice(imported?"STEP  /  Read-only solid. No editable feature history.":"Edit a value to preview the result before applying.");
        auto name=partName()+(dirty?" *":"");
        setWindowTitle(name+"   —   Zerix  /  Part design  •  زریکس");
        modelTitle->setText(fontMetrics().elidedText(name,Qt::ElideMiddle,200));modelTitle->setToolTip(name);
        revision->setText(imported?"STEP   /   mm":QString("Rev %1   /   mm").arg(doc.revision()));
        rebuildTree();display(actual,fit);
    }
    void cancel(){refresh();message("Preview cleared. Committed geometry restored.");}
    void showProposal(Proposal p){
        autoPreview.stop();
        auto g=std::make_shared<Geometry>(build(p.part));
        if(p.part==doc.part()){refresh();notice("The current dimensions are unchanged.");return;}
        proposal=p;modified=true;display(g);accept->setEnabled(true);hideAction->setChecked(true);
        const double change=100*(g->volume/actual->volume-1);
        notice(QString("Volume   %1%2%\n%3 → %4 mm³").arg(change>=0?"+":"").arg(change,0,'f',2)
            .arg(number(actual->volume),number(g->volume)));
        message("Preview only    /    Apply to commit or Reset to discard");
    }
    void previewNow(){
        autoPreview.stop();
        try {showProposal(doc.preview(inputs()));}
        catch(const std::exception& e){
            proposal.reset();display(actual);accept->setEnabled(false);
            notice(QString::fromUtf8(e.what()),true);message("Invalid geometry. Showing the committed part.");
        }
    }
    void suggest(){
        if(imported)return;
        if(modified){notice("Apply or reset the current edit first.",true);return;}
        try{
            auto p=doc.suggest(prompt->text().toStdString());
            showProposal(p);fill(p.part);
        }catch(const std::exception& e){notice(QString::fromUtf8(e.what()),true);}
    }
    void apply(){
        if(!proposal)return;
        try{
            doc.commit(*proposal);actual=shown;dirty=true;refresh();message("Edit applied. Save to keep the new revision.");
        }catch(const std::exception& e){notice(QString::fromUtf8(e.what()),true);}
    }
    bool ready() {
        if(!modified)return true;
        message("Apply or reset the preview first.");notice("Resolve the current preview first.",true);return false;
    }
    void history(bool redo){
        if(!ready()||imported)return;
        auto next=doc;if(redo)next.redo();else next.undo();
        auto g=std::make_shared<Geometry>(build(next.part()));
        doc=std::move(next);actual=g;dirty=true;refresh();message(redo?"Redone":"Undone");
    }
    bool mayLeave(){
        if(busy){message("Wait for the render to finish or cancel it.");return false;}
        if(modified){
            if(QMessageBox::question(this,"Unapplied preview","Discard the pending preview?",
                QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Discard)return false;
            cancel();
        }
        if(!dirty)return true;
        auto choice=QMessageBox::question(this,"Unsaved changes","Save this part before leaving?",
            QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
        if(choice==QMessageBox::Save)return save(false);
        return choice==QMessageBox::Discard;
    }
    void newPart(Part p){
        if(!mayLeave())return;
        auto g=std::make_shared<Geometry>(build(p));actual=g;doc=Document(p);file.clear();prompt->clear();
        imported=false;dirty=false;hideAction->setChecked(true);refresh(true);view->orient("Iso");message("New part    /    Dimensions in mm");
    }
    void load(const QString& path){
        auto ext=QFileInfo(path).suffix().toLower();
        Document next; Shape g;
        if(ext=="step"||ext=="stp")g=std::make_shared<Geometry>(readStep(nativePath(path)));
        else if(ext=="zirex"){next=loadProject(nativePath(path));g=std::make_shared<Geometry>(build(next.part()));}
        else throw std::runtime_error("Choose a .step, .stp or .zirex file.");
        doc=std::move(next);imported=ext!="zirex";actual=g;
        dirty=false;file=path;prompt->clear();hideAction->setChecked(true);refresh(true);
        message(imported?"Imported STEP geometry without CAD history.":"Opened "+file);
    }
    QString destination(QString ext,QString purpose,bool sheet=false){
        auto base=file.isEmpty()?QString("Part"):QFileInfo(file).completeBaseName();
        QFileDialog dialog(this,purpose);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setNameFilter(purpose+" (*."+ext+")");
        dialog.setDefaultSuffix(ext);
        dialog.selectFile(base+(sheet?"-drawing.":".")+ext);
        if(!dialog.exec())return {};
        const auto path=dialog.selectedFiles().first();
        if(QFileInfo(path).suffix().compare(ext,Qt::CaseInsensitive)!=0)
            throw std::runtime_error("Use the requested file extension.");
        if(imported&&QFileInfo(path)==QFileInfo(file))throw std::runtime_error("Choose a different file from the imported original.");
        return path;
    }
    bool save(bool as){
        if(imported||!ready())return false;
        QString name=file;if(as||name.isEmpty())name=destination("zirex","Zerix project");
        if(name.isEmpty())return false;
        saveProject(nativePath(name),doc);dirty=false;file=name;refresh();message("Saved "+file);return true;
    }
    void output(const QString& ext,bool sheet=false) {
        if(!ready())return;
        auto name=destination(ext,sheet?"Technical sheet":ext.toUpper()+" export",sheet);
        if(name.isEmpty())return;
        exportFile(name,*actual,imported?nullptr:&doc.part(),color.rgb()&0xffffff,sheet);
        message("Exported "+name);
    }
    QString chooseFreeCAD(){
        auto cmd=QFileDialog::getOpenFileName(this,"Choose FreeCADCmd 1.0 or later",{},
#ifdef _WIN32
            "FreeCAD console (FreeCADCmd.exe)"
#else
            "FreeCAD console (freecadcmd FreeCADCmd)"
#endif
        );
        if(!cmd.isEmpty())QSettings().setValue("freecad/console",cmd);
        return cmd;
    }
    void freecad(){
        if(imported||!ready()||busy)return;
        auto cmd=QSettings().value("freecad/console").toString();
        if(cmd.isEmpty()||!QFileInfo::exists(cmd))cmd=chooseFreeCAD();
        if(cmd.isEmpty())return;
        auto name=destination("FCStd","FreeCAD document");
        if(!name.isEmpty()&&makeFreeCAD(cmd,name))message("Editable FreeCAD document saved to "+name);
    }
    bool makeFreeCAD(const QString& cmd,const QString& name){
        auto script=asset("services/freecad/part.FCMacro");
        if(!QFileInfo::exists(script))throw std::runtime_error("Install the FreeCAD worker beside Zerix.");
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("Could not create temporary folder.");
        auto output=tmp.filePath("part.FCStd");
        QFile spec(tmp.filePath("input.json"));
        auto bytes=QJsonDocument(QJsonObject{{"ok",true},{"editable",true},{"geometryValid",actual->valid},
                            {"volumeMm3",actual->volume},{"part",partJson(doc.part())}}).toJson();
        if(!spec.open(QIODevice::WriteOnly)||spec.write(bytes)!=bytes.size()||!spec.flush())
            throw std::runtime_error("Cannot prepare the model for FreeCAD.");
        spec.close();
        auto env=QProcessEnvironment::systemEnvironment();
        env.insert("ZIREX_INPUT",spec.fileName());env.insert("ZIREX_OUTPUT",output);
        QProcess worker;worker.setProcessEnvironment(env);
        worker.setStandardInputFile(QProcess::nullDevice());worker.setWorkingDirectory(tmp.path());
        worker.setProcessChannelMode(QProcess::MergedChannels);
        QProgressDialog task("Rebuilding the feature tree in FreeCAD…","Cancel",0,0,this);
        task.setWindowModality(Qt::ApplicationModal);task.setMinimumDuration(0);
        task.setWindowTitle("Zerix");task.setAutoClose(false);
        QElapsedTimer timer;timer.start();
        busy=true;
        worker.start(cmd,{"-u",tmp.filePath("user.cfg"),"-s",tmp.filePath("system.cfg"),script});
        bool started=worker.waitForStarted(8000);
        while(started&&worker.state()!=QProcess::NotRunning){
            worker.waitForFinished(70);qApp->processEvents();
            if(task.wasCanceled()||timer.elapsed()>120000){worker.kill();worker.waitForFinished(2000);break;}
        }
        bool canceled=task.wasCanceled();task.close();busy=false;
        if(canceled){message("FreeCAD export cancelled.");return false;}
        QFile statusFile(output+".status.json");
        QJsonObject reply;
        if(statusFile.open(QIODevice::ReadOnly))reply=QJsonDocument::fromJson(statusFile.read(4096)).object();
        if(!started||worker.exitStatus()!=QProcess::NormalExit||worker.exitCode()!=0||!reply["ok"].toBool()){
            auto msg=reply["error"].toString();
            if(msg.isEmpty())msg=started?QString::fromLocal8Bit(worker.readAll().right(500)):worker.errorString();
            throw std::runtime_error("Use FreeCADCmd 1.0 or later. Export failed. "+msg.toStdString());
        }
        QFile encoded(output);
        if(!encoded.open(QIODevice::ReadOnly)||encoded.size()<4||encoded.size()>64*1024*1024||
            encoded.peek(4)!=QByteArray::fromHex("504b0304"))
            throw std::runtime_error("FreeCAD did not produce a valid document.");
        const auto data=encoded.readAll();
        QSaveFile target(name);
        if(data.size()!=encoded.size()||!target.open(QIODevice::WriteOnly)||
           target.write(data)!=data.size()||!target.commit())
            throw std::runtime_error("Could not save FreeCAD document.");
        return true;
    }
    QString chooseBlender(){
        auto path=QFileDialog::getOpenFileName(this,"Choose your installed Blender executable",{},
#ifdef _WIN32
            "Blender (blender.exe)"
#else
            "Blender (blender)"
#endif
        );
        if(!path.isEmpty())QSettings().setValue("studio/executable",path);
        return path;
    }
    void studio(const QString& ext){
        if(!ready()||busy)return;
        auto blender=QSettings().value("studio/executable").toString();
        if(blender.isEmpty()||!QFileInfo::exists(blender))blender=chooseBlender();
        if(blender.isEmpty())return;
        auto script=asset("services/blender/studio.py");
        if(!QFileInfo::exists(script))throw std::runtime_error("Install the Blender worker beside Zerix.");
        auto name=destination(ext,"Blender "+ext.toUpper());if(name.isEmpty())return;
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("Could not create temporary folder.");
        auto input=tmp.filePath("source.stl");writeStl(*actual,nativePath(input));
        busy=true;
        QProgressDialog task("Creating a Blender studio scene…","Cancel",0,0,this);
        task.setWindowModality(Qt::ApplicationModal);task.setMinimumDuration(0);
        task.setWindowTitle("Zerix Studio");task.setAutoClose(false);
        QProcess worker;worker.setProcessChannelMode(QProcess::MergedChannels);
        worker.start(blender,{"--background","--factory-startup","--disable-autoexec","--python-exit-code","1",
                     "--python",script,"--","--input",input,"--output",name,"--color",color.name()});
        bool started=worker.waitForStarted(8000);
        while(started&&worker.state()!=QProcess::NotRunning){
            worker.waitForFinished(70);qApp->processEvents();
            if(task.wasCanceled()){worker.kill();worker.waitForFinished();break;}
        }
        bool canceled=task.wasCanceled();task.close();busy=false;
        if(canceled){message("Render cancelled.");return;}
        if(!started||worker.exitStatus()!=QProcess::NormalExit||worker.exitCode()!=0||!QFileInfo::exists(name))
            throw std::runtime_error("Blender export failed. "+(started?worker.readAll().right(500).toStdString():worker.errorString().toStdString()));
        message("Studio output saved to "+name);
    }
    QWidget* central(){
        auto host=new QWidget;auto base=column(host,0,0,0);
        auto top=new QWidget;top->setObjectName("bar");auto line=row(top,13,7);
        line->addWidget(modelTitle=label("","heading"));line->addStretch();
        line->addWidget(stat=label("","muted"));line->addSpacing(10);
        auto orient=new QComboBox;orient->addItems({"View…","Iso","Front","Top","Right","Left","Back","Bottom"});
        connect(orient,&QComboBox::activated,this,[this,orient](int i){if(i){view->orient(orient->itemText(i));orient->setCurrentIndex(0);}});
        line->addWidget(orient);base->addWidget(top);
        base->addWidget(view,1);
        assistant=new QWidget;assistant->setObjectName("dock");auto tools=row(assistant,12,10);
        tools->addWidget(label("LOCAL","section"));tools->addWidget(prompt,1);
        prompt->setPlaceholderText("Set thickness to 12 mm");prompt->setClearButtonEnabled(true);
        prompt->setToolTip("English or Persian thickness command • offline rules only");
        auto propose=new QPushButton("Propose");tools->addWidget(propose);
        connect(prompt,&QLineEdit::returnPressed,this,[this]{suggest();});
        connect(propose,&QPushButton::clicked,this,[this]{suggest();});
        base->addWidget(assistant);return host;
    }
public:
    explicit Workbench(){
        setWindowIcon(QIcon(asset("assets/zerix.png")));
        resize(1280,800);setMinimumSize(845,600);view->setStudio(art::isDark());
        commands();
        auto host=new QWidget;setCentralWidget(host);auto v=column(host,0,0,0);
        auto split=new QSplitter;split->setHandleWidth(1);split->setChildrenCollapsible(false);
        split->addWidget(explorer());split->addWidget(central());split->addWidget(editor());
        split->setStretchFactor(0,0);split->setStretchFactor(1,1);split->setStretchFactor(2,0);
        split->setSizes({218,779,281});v->addWidget(split,1);
        auto bar=row();bar->setSpacing(0);
        status=label("","status");status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        bar->addWidget(status,1);bar->addWidget(revision=label("","status"));v->addLayout(bar);
        view->onStatus=[this](QString text){message(text);};
        view->onPick=[this](int i){
            QSignalBlocker block(tree);
            tree->setCurrentItem(i?body:nullptr);
            selection->setText(i?QString("Face %1   /   %2").arg(i).arg(shown->faces):"No face selected");
        };
        autoPreview.setSingleShot(true);autoPreview.setInterval(260);
        connect(&autoPreview,&QTimer::timeout,this,[this]{previewNow();});
        actual=std::make_shared<Geometry>(build(doc.part()));refresh();applyColor();
        message("Drag to orbit    /    Right drag to pan    /    Wheel to zoom    /    F to fit");
        QTimer::singleShot(0,this,[this]{view->fitAll();});
    }
    void openArgument(const QString& path){load(QFileInfo(path).absoluteFilePath());}
    void closeEvent(QCloseEvent* ev)override{
        try{if(mayLeave())ev->accept();else ev->ignore();}
        catch(const std::exception& e){report(e);ev->ignore();}
    }
    void test(QString freecadCmd={}){
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("UI workflow check failed");};
        if(!freecadCmd.isEmpty()){
            QTemporaryDir output;
            ensure(output.isValid()&&makeFreeCAD(freecadCmd,output.filePath("sample.FCStd")));
        }
        newPart({});
        ensure(std::abs(actual->volume-40000)<1.e-6&&actual->faces==6);
        prompt->setText("ضخامت را به ۱۲ میلی‌متر برسان");suggest();
        ensure(proposal&&std::abs(shown->volume-48000)<1.e-6&&doc.revision()==0);
        cancel();ensure(!proposal&&doc.part().thickness==10);
        pad->setValue(12);previewNow();apply();
        ensure(doc.part().thickness==12&&doc.revision()==1);
        history(false);ensure(doc.part().thickness==10);history(true);ensure(doc.part().thickness==12);
        count->setValue(64);previewNow();ensure(!proposal&&!accept->isEnabled());
        cancel();QTemporaryDir tmp;ensure(tmp.isValid());
        file=tmp.filePath("test.zirex");ensure(save(false));load(file);
        ensure(doc.part().thickness==12&&doc.canUndo());
        auto st=tmp.filePath("part.step");exportFile(st,*actual);load(st);
        ensure(imported&&!panel->isEnabled()&&!saveAction->isEnabled());
        ensure(!view->grab().isNull());
    }
};
}
void zx::launchPart(const QString& path){
    std::unique_ptr<Workbench> w=std::make_unique<Workbench>();
    if(!path.isEmpty())w->openArgument(path);
    w->setAttribute(Qt::WA_DeleteOnClose);w->show();w.release();
}
int main(int argc,char** argv){
    QApplication app(argc,argv);
    app.setApplicationName("Zerix");app.setOrganizationName("Zerix");app.setApplicationVersion("0.27.0");
    auto args=app.arguments().mid(1);
    const bool bypass=args.value(0)=="--no-intro";
    if(bypass)args.removeFirst();
    const bool check=args.value(0)=="--test-align"||args.value(0)=="--test-rotate"||args.value(0)=="--test-move"||args.value(0)=="--test-commands"||args.value(0)=="--test-studio"||args.value(0)=="--test-fit-study"||args.value(0)=="--test-fit-window"||args.value(0)=="--test-fit"||args.value(0)=="--test-delta"||args.value(0)=="--test-caliper"||args.value(0)=="--test-wall"||args.value(0)=="--test-draft"||args.value(0)=="--test-intro"||args.value(0)=="--test-live"||args.value(0)=="--self-test"||args.value(0)=="--test-assembly";
    const bool agent=args.value(0)=="--agent-view";
    const bool shot=args.value(0)=="--screenshot"&&args.size()>=2;
    try{
        configureResources();
        const bool classic=args.removeAll("--classic")>0;
        art::theme(!classic);
        if(agent){agentView(args);return 0;}
        if(check){
            if(args.first()=="--test-align"){testAlignment();return 0;}
            if(args.first()=="--test-rotate"){testRotation();return 0;}
            if(args.first()=="--test-move"){testMove();return 0;}
            if(args.first()=="--test-commands"){testCommands();return 0;}
            if(args.first()=="--test-studio"){testStudio();return 0;}
            if(args.first()=="--test-fit-study"){testFitStudyDialog();return 0;}
            if(args.first()=="--test-fit-window"){testFitWindowDialog();return 0;}
            if(args.first()=="--test-fit"){testFitDialog();return 0;}
            if(args.first()=="--test-delta"){testDeltaDialog();return 0;}
            if(args.first()=="--test-caliper"){testCaliperDialog();return 0;}
            if(args.first()=="--test-wall"){testWallDialog();testWallSizes();testWallDialog({},false,true);testWallSizes({},true);return 0;}
            if(args.first()=="--test-draft"){testDraftDialog();return 0;}
            if(args.first()=="--test-intro"){testIntro();return 0;}
            if(args.first()=="--test-live")return args.size()==3?liveFixture(args[1],args[2]):2;
            if(args.first()=="--test-assembly"){testAssemblyWindow();return 0;}
            Workbench window;window.show();app.processEvents();window.test(args.size()==2?args.last():QString{});return 0;
        }
        QString picture;if(shot){args.removeFirst();picture=args.takeLast();}
        auto path=args.value(0);
        if(shot&&QStringList{"--align","--rotate","--move","--studio","--blank","--focus","--commands","--compact","--motion-space"}.contains(path)){
            studioPicture(path,picture);return 0;
        }
        if(shot&&path=="--intro"){testIntro(picture);return 0;}
        if(shot&&(path=="--fit-study"||path=="--fit-study-sheet")){testFitStudyDialog(picture,path=="--fit-study-sheet");return 0;}
        if(shot&&(path=="--fit-window"||path=="--fit-window-sheet")){testFitWindowDialog(picture,path=="--fit-window-sheet");return 0;}
        if(shot&&(path=="--fit"||path=="--fit-sheet")){testFitDialog(picture,path=="--fit-sheet");return 0;}
        if(shot&&(path=="--delta"||path=="--delta-sheet")){testDeltaDialog(picture,path=="--delta-sheet");return 0;}
        if(shot&&(path=="--caliper"||path=="--caliper-sheet")){testCaliperDialog(picture,path=="--caliper-sheet");return 0;}
        if(shot&&path=="--surface-sizes"){testWallSizes(picture,true);return 0;}
        if(shot&&path=="--surface-wall"){testWallDialog(picture,false,true);return 0;}
        if(shot&&path=="--wall-sizes"){testWallSizes(picture);return 0;}
        if(shot&&(path=="--wall"||path=="--wall-sheet")){testWallDialog(picture,path=="--wall-sheet");return 0;}
        if(shot&&(path=="--draft"||path=="--draft-sheet")){testDraftDialog(picture,path=="--draft-sheet");return 0;}
        if(shot&&path=="--cameras"){sampleCameraSheet(picture);return 0;}
        if(shot&&path=="--variants"){testVariantsDialog(picture);return 0;}
        if(shot&&path=="--audit"){testAuditDialog(picture);return 0;}
        if(shot&&path=="--guard"){testGuardDialog(picture);return 0;}
        if(shot&&path=="--sweep"){testSweepDialog(picture);return 0;}
        if(shot&&path=="--trace"){testTraceDialog(picture);return 0;}
        if(shot&&path=="--sequence"){testSequenceDialog(picture);return 0;}
        if(shot&&path=="--motion"){testMotionDialog(picture);return 0;}
        if(shot&&path=="--sheet"){testSheetDialog(picture);return 0;}
        if(shot&&path=="--cuts"){testCutsDialog(picture);return 0;}
        if(shot&&path=="--parameters"){testParametersDialog(picture);return 0;}
        if(shot&&path=="--pattern"){testPatternDialog(picture);return 0;}
        if(shot&&path=="--live"){QTemporaryDir tmp;return liveFixture(tmp.path(),"review",picture);}
        if(shot&&path=="--ai"){testAIWorkspace(picture);return 0;}
        if(shot&&path=="--study"){
            auto a=stageDemo();showStudyReport(nullptr,a,travelStudy(a,rebuild(a),5,5,4,12),picture);return 0;
        }
        if(shot&&path=="--section-study"){
            auto a=machiningDemo();chooseSectionSample(nullptr,a,rebuild(a),"Z",1,picture);return 0;
        }
        if(shot&&path=="--section"){
            auto a=machiningDemo();showSectionDialog(nullptr,a,rebuild(a),-1,picture);return 0;
        }
        if(shot&&path=="--mass"){
            auto a=stageDemo();showMassReport(nullptr,a,massProperties(a,rebuild(a)),picture);return 0;
        }
        if(shot&&path=="--scan"){
            auto a=driveDemo();a.parts.at(5).angles.z=0;
            showScan(nullptr,a,scanAssembly(a,rebuild(a),.2),picture);return 0;
        }
        if(shot&&path=="--sketch"){screenshotSketchPad(picture);return 0;}
        std::unique_ptr<QMainWindow> window;
        if(!bypass&&!shot&&args.isEmpty()&&startupIntroEnabled())window.reset(startupAssemblyWindow());
        else if(path.isEmpty()||path.endsWith(".zasm",Qt::CaseInsensitive))window.reset(assemblyWindow(path));
        else{
            auto part=new Workbench;window.reset(part);
            if(path!="--part")part->openArgument(path);
        }
        if(!window->isVisible()){
            if(!shot){const auto area=window->screen()->availableGeometry();
                window->resize(window->size().boundedTo(area.size()-QSize(14,54)));}
            window->show();
        }
        if(shot){app.processEvents();app.processEvents();return window->grab().save(picture)?0:1;}
        window->setAttribute(Qt::WA_DeleteOnClose);window.release();return app.exec();
    }catch(const std::exception& e){
        qCritical("%s",e.what());if(!check&&!agent&&!shot)QMessageBox::critical(nullptr,"Zerix",QString::fromUtf8(e.what()));return 1;
    }
}
