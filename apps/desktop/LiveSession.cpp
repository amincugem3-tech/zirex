#include "LiveSession.h"
#include "DraftDialog.h"
#include "WallDialog.h"
#include "CaliperDialog.h"
#include "DeltaDialog.h"
#include "FitDialog.h"
#include "FitWindowDialog.h"
#include "FitStudyDialog.h"
#include "adapters/FitStudy.h"
#include "adapters/FitWindow.h"
#include "adapters/Fit.h"
#include "adapters/Revision.h"
#include "adapters/Inspection.h"
#include "adapters/Parameters.h"
#include "AIWorkspace.h"
#include <QtWidgets>
#include <stdexcept>

namespace zx {
namespace {
constexpr int maxAssembly=24*1024*1024;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void attachInspection(QJsonObject& result,const QImage& image){
    QBuffer bytes;
    if(!bytes.open(QIODevice::WriteOnly)||!image.save(&bytes,"PNG")||bytes.size()>8*1024*1024)
        throw std::runtime_error("Cannot encode this inspection sheet. Retry without an image.");
    result["data"]=QString::fromLatin1(bytes.data().toBase64());
    result["mimeType"]="image/png";
    result["width"]=image.width();result["height"]=image.height();
}
QString nextRevision(){return QUuid::createUuid().toString(QUuid::Id128);}
bool typing(QWidget* window){
    // Keyboard tracking is disabled on numeric fields. A partially typed
    // dimension may not have reached the document's pending flag yet.
    auto focus=QApplication::focusWidget();
    if(!focus||!window->isAncestorOf(focus))return false;
    auto edit=qobject_cast<QLineEdit*>(focus);
    if(auto spin=qobject_cast<QAbstractSpinBox*>(focus))edit=spin->findChild<QLineEdit*>();
    return edit&&edit->isModified();
}
QString modeTitle(const QString& mode){
    if(mode=="edit")return "Direct editing";
    if(mode=="review")return "Review proposals";
    return "Read only";
}
QString dedicatedFolder(const QString& folder){
    QFileInfo info(folder);
    auto path=info.canonicalFilePath();
    if(folder.isEmpty()||!info.isAbsolute()||!info.isDir()||!info.isReadable()||info.isRoot()
       ||path.isEmpty()||path==QDir::home().canonicalPath()
       ||path==QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath())return {};
    return path;
}
QLabel* line(const QString& message,const QString& style={}){
    auto l=new QLabel(message);l->setTextFormat(Qt::PlainText);l->setObjectName(style);return l;
}
QString snapshot(const Assembly& current){
    QTemporaryDir tmp;
    require(tmp.isValid(),"Cannot stage a snapshot.");
    QFile file(tmp.filePath("current.zasm"));
    saveAssembly(current,file.fileName());
    require(file.open(QFile::ReadOnly)&&file.size()>0&&file.size()<=maxAssembly,"Snapshot exceeds 24 MiB. Use file mode.");
    auto data=file.readAll();
    require(data.size()==file.size(),"Incomplete snapshot.");
    return QString::fromLatin1(data.toBase64());
}
Assembly decode(const QJsonValue& value){
    auto raw=QByteArray::fromBase64(value.toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    require(!raw.isEmpty()&&raw.size()<=maxAssembly,"Use a complete proposal up to 24 MiB.");
    QTemporaryDir tmp;
    require(tmp.isValid(),"Cannot stage a proposal.");
    QFile file(tmp.filePath("candidate.zasm"));
    require(file.open(QFile::WriteOnly|QFile::NewOnly)&&file.write(raw)==raw.size()&&file.flush(),"Cannot read proposal.");
    file.close();
    return loadAssembly(file.fileName());
}
}
LiveSession::LiveSession(QWidget* parent,const Assembly& data,const Build& build)
    :window(parent),current(data),model(build) {
    strip=new QWidget(parent);
    strip->setObjectName("liveStrip");
    strip->setStyleSheet("#liveStrip{background:#e5f4f1;border-bottom:1px solid #bcded8;}"
                         "#liveStrip QLabel{color:#145c58;font-weight:600;}"
                         "#liveStrip QPushButton{min-height:18px;padding:2px 10px;}");
    auto row=new QHBoxLayout(strip);row->setContentsMargins(14,6,12,6);row->setSpacing(10);
    badge=line("");details=line("");details->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    row->addWidget(badge);row->addWidget(details,1);
    review=new QPushButton("Review…");review->setObjectName("primary");
    dismiss=new QPushButton("Dismiss");
    auto settings=new QPushButton("Session…"),end=new QPushButton("Stop sharing");
    for(auto button:{review,dismiss,settings,end})row->addWidget(button);
    QObject::connect(settings,&QPushButton::clicked,strip,[this]{configure();});
    QObject::connect(end,&QPushButton::clicked,strip,[this]{stop();});
    QObject::connect(dismiss,&QPushButton::clicked,strip,[this]{
        proposal.reset();updateStrip("Proposal dismissed");
    });
    QObject::connect(review,&QPushButton::clicked,strip,[this]{
        if(!proposal)return;
        if(!ready()){updateStrip("Apply or reset your current edit and stop motion to review.");return;}
        try{
            if(reviewLiveAssembly(window,current,model,*proposal)){
                apply(*proposal);
                updateStrip("Reviewed change applied   /   Ctrl+Z to undo");
            }
        }catch(const std::exception& e){updateStrip(QString::fromUtf8(e.what()));}
    });
    strip->hide();
}
void LiveSession::updateStrip(const QString& event){
    badge->setText("●   LIVE    /    "+modeTitle(mode));
    details->setText(proposal&&event=="Proposal received"?"Proposal ready   ·   "+proposal->title:event);
    details->setToolTip(details->text());
    review->setVisible(bool(proposal));dismiss->setVisible(bool(proposal));
}
void LiveSession::stop(){
    channel.stop();proposal.reset();revision.clear();mode.clear();root.clear();strip->hide();
}
QString LiveSession::start(const QString& folder,const QString& access){
    const auto path=dedicatedFolder(folder);
    require(!path.isEmpty(),"Choose a dedicated project folder.");
    require(access=="review"||access=="edit"||access=="read","Invalid sharing mode.");
    require(access=="read"||QFileInfo(path).isWritable(),"Choose a writable project folder.");
    stop();
    channel.start([this](const QJsonObject& request){return dispatch(request);});
    mode=access;root=path;revision=nextRevision();
    updateStrip("Sharing this assembly and its viewport with a local client");strip->show();
    return channel.session();
}
void LiveSession::changed(){
    if(channel.session().isEmpty())return;
    revision=nextRevision();
    const bool stale=bool(proposal);proposal.reset();
    updateStrip(stale?"Assembly changed   /   Previous proposal expired":"Assembly updated");
}
QJsonObject LiveSession::state() const {
    auto result=status();
    if(typing(window))result["ready"]=false;
    result["ok"]=true;result["access"]=mode;result["revision"]=revision;
    result["title"]=current.title;result["parts"]=int(current.parts.size());
    result["parameters"]=parameterRows(current);
    result["massG"]=model.mass;result["pendingProposal"]=bool(proposal);
    return result;
}
QJsonObject LiveSession::dispatch(const QJsonObject& request){
    require(!channel.session().isEmpty()&&request["workspace"].toString()==root&&dedicatedFolder(root)==root,
            "The live session is bound to another workspace or has expired.");
    require(!QApplication::activeModalWidget()&&!QApplication::activePopupWidget(),
            "Close the editor dialog or menu before sending another live request.");
    const auto tool=request["tool"].toString();
    const auto args=request["args"].toObject();
    if(tool=="zerix_live_state"){
        updateStrip("Client inspected the assembly");return state();
    }
    require(!typing(window)&&ready(),"The editor is busy. Finish any pending edit and stop motion first.");
    if(tool=="zerix_live_image"){
        require(args.isEmpty()||(args.size()==1&&args["bookmarks"].isBool()),
                "The only image option is bookmarks (true or false).");
        const bool sheet=args["bookmarks"].toBool();
        if(sheet)require(!status()["bookmarks"].toArray().isEmpty(),
                         "Save a camera bookmark first with Ctrl+B.");
        auto result=capture(sheet);result["ok"]=true;result["revision"]=revision;
        updateStrip(sheet?"Client captured the camera sheet":"Client captured the CAD viewport");
        return result;
    }
    if(tool=="zerix_live_fit_study"){
        require(args["revision"].toString()==revision,"Stale revision. Read the current assembly and try again.");
        require(!args.contains("image")||args["image"].isBool(),"Invalid study image option.");
        auto study=args;
        study.remove("revision");
        const bool image=study.take("image").toBool();
        auto result=fitStudy(current,study);
        if(image)attachInspection(result,fitStudySheet(result));
        result["ok"]=true;result["revision"]=revision;
        updateStrip("Client compared shaft and bore design variants");
        return result;
    }
    const bool fitWindow=tool=="zerix_live_fit_window";
    if(tool=="zerix_live_fits"||tool=="zerix_live_fit"||fitWindow){
        require(args["revision"].toString()==revision,"Stale revision. Scan the current assembly and try again.");
        const bool scan=tool=="zerix_live_fits";
        require(!args.contains("image")||(!scan&&args["image"].isBool()),"Invalid fit image option.");
        for(auto key:{"holeId","shaftId"})
            require(!args.contains(key)||args[key].toInt(-1)>=0,"Use valid component numbers.");
        QJsonObject result;
        if(scan)result=scanFits(current,model,args["holeId"].toInt(),args["shaftId"].toInt());
        else if(fitWindow)result=fitWindowReport(current,model,args);
        else result=fitReport(current,model,args);
        if(args["image"].toBool()&&fitWindow){
            attachInspection(result,fitWindowSheet(result));
        }else if(args["image"].toBool()){
            std::size_t n=0;
            for(const auto& part:model.world)n+=part->triangles.size();
            require(n<=300000,"The assembly is too large for a live fit sheet. Retry without an image.");
            attachInspection(result,fitSheet(model,result));
        }
        result["ok"]=true;result["revision"]=revision;
        if(fitWindow)updateStrip("Client inspected the thermal clearance window");
        else updateStrip(scan?"Client inspected cylindrical fits":"Client checked shaft and bore limits");
        return result;
    }
    if(tool=="zerix_live_delta"){
        require(args["revision"].toString()==revision,"Stale revision. Read the current assembly and try again.");
        require(!args.contains("image")||args["image"].isBool(),"Invalid image option.");
        require(!args.contains("frame")||args["frame"]=="world"||args["frame"]=="local","Use world or local.");
        require(args["toleranceMm"].isDouble(),"Specify a tolerance in mm.");
        const int before=args["beforeId"].toInt(),after=args["afterId"].toInt();
        for(int id:{before,after}){
            require(id>0&&id<=int(model.world.size()),"Choose two existing components.");
            const auto& g=*model.world.at(id-1);
            require(g.faces<=256&&g.triangles.size()<=100000,
                    "Live comparison supports up to 256 faces and 100000 triangles per component. Use files for larger jobs.");
        }
        auto d=compareParts(current,model,before,after,args["toleranceMm"].toDouble(),args["frame"]=="local");
        if(args["image"].toBool())attachInspection(d.report,deltaSheet(d));
        d.report["ok"]=true;d.report["revision"]=revision;
        updateStrip("Client compared CAD components");
        return d.report;
    }
    if(tool=="zerix_live_faces"||tool=="zerix_live_caliper"){
        require(args["revision"].toString()==revision,"Stale revision. List faces on the current assembly and try again.");
        QJsonObject result;
        if(tool=="zerix_live_faces"){
            result=facePage(current,model,args["id"].toInt(),args.value("first").toInt(1),args.value("count").toInt(32));
        }else{
            require(!args.contains("image")||args["image"].isBool(),"Invalid image option.");
            result=inspectPair(current,model,args);
            if(args["image"].toBool()){
                std::size_t n=0;
                for(const auto& part:model.world)n+=part->triangles.size();
                require(n<=300000,"The assembly is too large for a live caliper sheet. Retry without an image.");
                attachInspection(result,caliperSheet(model,result));
            }
        }
        result["ok"]=true;result["revision"]=revision;
        updateStrip(tool=="zerix_live_faces"?"Client inspected CAD faces":"Client measured a CAD face pair");
        return result;
    }
    if(tool=="zerix_live_draft"||tool=="zerix_live_wall"){
        const bool thickness=tool=="zerix_live_wall";
        require(args["revision"].toString()==revision,"Stale revision. Read the current assembly and try again.");
        const int id=args["id"].toInt();
        require(id>0&&id<=int(model.world.size()),"Choose an existing component ID.");
        const auto v=args["direction"].toArray();
        if(thickness)require(args["lowerMm"].isDouble()&&args["upperMm"].isDouble(),"Specify both thickness limits.");
        else require(v.size()==3&&v[0].isDouble()&&v[1].isDouble()&&v[2].isDouble()&&args["minDeg"].isDouble(),
                "Provide a pull vector and minimum angle.");
        require(!args.contains("image")||args["image"].isBool(),"Invalid image option.");
        const auto& body=model.world.at(id-1);
        // Keep synchronous IPC bounded. For large jobs use the file worker.
        require(body->triangles.size()<=100000,"Live surface analysis supports up to 100,000 triangles. Use a file instead.");
        const auto& name=current.parts.at(id-1).name;
        const bool captureSheet=args["image"].toBool();
        QImage image;
        QJsonObject result;
        if(thickness){
            require(!args.contains("mode")||args["mode"]=="mesh"||args["mode"]=="surface","Choose mesh or surface.");
            auto measure=args["mode"]=="surface"?analyzeSurfaceWall:analyzeWall;
            auto analysis=measure(*body,args["lowerMm"].toDouble(),args["upperMm"].toDouble());
            result=wallReport(analysis,id,name,false);
            if(args.contains("face"))result["surface"]=wallFace(analysis,args["face"].toInt());
            if(captureSheet)image=wallSheet(body,name,id,analysis);
        }else{
            auto analysis=analyzeDraft(*body,{v[0].toDouble(),v[1].toDouble(),v[2].toDouble()},args["minDeg"].toDouble());
            result=draftReport(analysis,id,name,false);
            if(args.contains("face"))result["surface"]=draftFace(analysis,args["face"].toInt());
            if(captureSheet)image=draftSheet(body,name,id,analysis);
        }
        if(captureSheet)attachInspection(result,image);
        result["ok"]=true;result["revision"]=revision;
        updateStrip(thickness?"Client inspected wall thickness":"Client inspected mold draft");
        return result;
    }
    require(mode!="read","The editor is sharing in read-only mode.");
    require(args["revision"].toString()==revision,"Stale revision. Read the current assembly and re-evaluate the change.");
    if(tool=="zerix_live_snapshot"){
        auto bytes=snapshot(current);updateStrip("Shared an assembly snapshot");
        return {{"ok",true},{"revision",revision},{"assembly",bytes}};
    }
    if(tool=="zerix_live_view"){
        display(args);updateStrip("Client changed the view");return state();
    }
    if(tool=="zerix_live_propose"){
        require(!proposal,"A proposal is already waiting for review.");
        require(!args.contains("apply")||args["apply"].isBool(),"Invalid proposal mode.");
        const bool direct=args["apply"].toBool();
        require(!direct||mode=="edit","The editor requires review. Send a proposal with apply=false.");
        auto candidate=decode(request["assembly"]);
        if(direct){
            apply(std::move(candidate));updateStrip("Client edited the assembly   /   Ctrl+Z to undo");
        }else{
            rebuild(candidate,&model);
            proposal=std::move(candidate);updateStrip("Proposal received");
        }
        auto result=state();result["applied"]=direct;return result;
    }
    if(tool=="zerix_live_history"){
        require(mode=="edit","Only direct editing permits undo and redo.");
        const auto action=args["action"].toString();
        require(action=="undo"||action=="redo","Choose undo or redo.");
        history(action=="redo");updateStrip("Client used "+action);return state();
    }
    throw std::runtime_error("Unknown live operation.");
}
void LiveSession::configure(){
    QDialog panel(window);
    panel.setWindowTitle("Live session   /   Zerix");
    panel.resize(620,468);
    auto layout=new QVBoxLayout(&panel);layout->setSpacing(11);layout->setContentsMargins(22,18,22,18);
    auto title=new QHBoxLayout;
    title->addWidget(line("Live session","heading"),1);
    auto indicator=line("","section");title->addWidget(indicator);layout->addLayout(title);
    auto name=line(current.title+"    /    "+QString::number(current.parts.size())+" parts","stat");
    name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);layout->addWidget(name);
    auto explanation=line("Share this assembly, including unsaved edits, and its viewport with a local MCP client. "
                          "The client can also read project files and may send data to its provider.","muted");
    explanation->setWordWrap(true);layout->addWidget(explanation);
    auto path=new QHBoxLayout;
    auto folder=new QLineEdit;folder->setReadOnly(true);folder->setPlaceholderText("Choose a dedicated project folder…");
    auto choose=new QPushButton("Choose folder…");
    path->addWidget(folder,1);path->addWidget(choose);layout->addLayout(path);
    auto permissions=new QHBoxLayout;
    permissions->addWidget(line("Access","section"));
    auto level=new QComboBox;
    for(QString key:{"read","review","edit"})level->addItem(modeTitle(key),key);
    level->setCurrentIndex(mode.isEmpty()?1:level->findData(mode));
    permissions->addWidget(level,1);
    auto toggle=new QPushButton;permissions->addWidget(toggle);layout->addLayout(permissions);
    auto warning=line("","note");warning->setWordWrap(true);warning->setMinimumHeight(48);layout->addWidget(warning);
    auto status=line("","muted");status->setWordWrap(true);status->setMinimumHeight(48);
    auto box=new QFrame;box->setStyleSheet("QFrame#liveBox{background:#e8f2f6;border:1px solid #d5e4eb;border-radius:6px;}");
    box->setObjectName("liveBox");auto pad=new QVBoxLayout(box);
    auto steps=line("After starting, copy the configuration to your MCP client. Close this dialog and restart "
                    "the connection. Keep the session ID private. Opening another assembly ends sharing.");
    steps->setWordWrap(true);pad->addWidget(steps);
    auto keys=new QHBoxLayout;
    auto copy=new QPushButton("Copy MCP config"),token=new QPushButton("Copy session ID");
    copy->setObjectName("primary");keys->addWidget(copy,1);keys->addWidget(token);pad->addLayout(keys);
    layout->addWidget(box,1);
    auto footer=new QHBoxLayout;auto close=new QPushButton("Close");
    footer->addWidget(status,1);footer->addWidget(close);layout->addLayout(footer);
    QString dir=root.isEmpty()?QSettings().value("ai/liveFolder",QSettings().value("ai/workspace")).toString():root;
    auto update=[&]{
        bool running=!channel.session().isEmpty();
        indicator->setText(running?"●   SHARING":"LOCAL MCP    /    OFF");
        folder->setText(QDir::toNativeSeparators(dir));
        auto access=level->currentData().toString();
        QString text=access=="read"?"Inspect the assembly and capture its viewport or saved camera views. The generated configuration disables file creation."
                    :access=="review"?"Control the view, create project files and submit changes for your review. You decide what to apply."
                    :"Allow immediate changes to this assembly, including Undo and Redo. A client can replace all components. Save manually.";
        warning->setText(text);warning->setStyleSheet(access=="edit"?"color:#983f10;background:#fff0dc; padding:6px;":"");
        toggle->setText(running?"Stop sharing":"Start session");toggle->setEnabled(running||!dedicatedFolder(dir).isEmpty());
        level->setEnabled(!running);choose->setEnabled(!running);copy->setEnabled(running);token->setEnabled(running);
        status->setText(running?"Session active. Live commands pause while a dialog is open.":"Only this assembly is shared when you start a session.");
    };
    QObject::connect(choose,&QPushButton::clicked,&panel,[&]{
        auto chosen=QFileDialog::getExistingDirectory(&panel,"Choose a dedicated AI workspace",dir);
        if(chosen.isEmpty())return;
        dir=dedicatedFolder(chosen);update();
        if(dir.isEmpty())status->setText("Choose a dedicated local subfolder.");
    });
    QObject::connect(level,&QComboBox::currentIndexChanged,&panel,update);
    QObject::connect(toggle,&QPushButton::clicked,&panel,[&]{
        try{
            if(channel.session().isEmpty()){
                start(dir,level->currentData().toString());
                QSettings().setValue("ai/liveFolder",root);
            }else stop();
            update();
        }catch(const std::exception& e){update();status->setText(QString::fromUtf8(e.what()));}
    });
    QObject::connect(copy,&QPushButton::clicked,&panel,[&]{
        QApplication::clipboard()->setText(liveConfiguration(root,channel.session(),mode=="read"));
        status->setText("Copied. Merge the zerix entry into your client's mcpServers settings.");
    });
    QObject::connect(token,&QPushButton::clicked,&panel,[&]{
        QApplication::clipboard()->setText(channel.session());
        status->setText("Session ID copied for your local script. Do not send it to a model.");
    });
    QObject::connect(close,&QPushButton::clicked,&panel,&QDialog::accept);
    for(auto button:panel.findChildren<QPushButton*>())button->setAutoDefault(false);
    update();panel.exec();
}
void LiveSession::selfTest(const QString& folder){
    auto token=start(folder,"review");
    auto cfg=QJsonDocument::fromJson(liveConfiguration(root,token,true).toUtf8())
        .object()["mcpServers"].toObject()["zerix"].toObject()["args"].toArray();
    require(cfg.contains("--live")&&cfg.contains(token)&&cfg.contains("--read-only"),"Invalid live configuration.");
    auto candidate=current;
    candidate.parts.at(5).travel=90;
    auto offer=[&]{
        dispatch({{"workspace",root},{"tool","zerix_live_propose"},{"assembly",snapshot(candidate)},
                  {"args",QJsonObject{{"revision",revision}}}});
        require(proposal&&current.parts.at(5).travel==28,"Proposal applied without review.");
    };
    offer();dismiss->click();require(!proposal,"Proposal dismissal failed.");
    offer();
    auto old=revision;
    // Exercise the same pending data and commit callback as a successful
    // review. testAIWorkspace exercises the comparison and its Apply button.
    require(review->isVisible()&&review->isEnabled(),"Review action not available.");
    apply(*proposal);
    require(!proposal&&current.parts.at(5).travel==90&&revision!=old,"Reviewed change missing.");
    history(false);offer();history(true);
    require(!proposal,"Proposal survived a document change.");
    history(false);stop();
}
}
