#include "adapters/WorkspaceFile.h"
#include "adapters/Reports.h"
#include "AIWorkspace.h"
#include "Viewport.h"
#include <QtWidgets>
#include <algorithm>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const QString& style={}) {
    auto field=new QLabel(text);
    field->setTextFormat(Qt::PlainText);
    field->setObjectName(style);
    return field;
}

QString agentPath() {
    return QCoreApplication::applicationDirPath()+"/zerix-agent"
#ifdef _WIN32
        ".exe"
#endif
        ;
}

QString configuration(const QString& exe,const QString& folder,const QString& blender,const QString& freecad,bool readOnly,const QString& live={}) {
    QJsonArray args{"--workspace",QDir::toNativeSeparators(folder)};
    if(!live.isEmpty()){args.append("--live");args.append(live);}
    if(readOnly)args.append("--read-only");
    if(!blender.isEmpty()){
        args.append("--blender");
        args.append(QDir::toNativeSeparators(blender));
    }
    if(!freecad.isEmpty()){
        args.append("--freecad");
        args.append(QDir::toNativeSeparators(freecad));
    }
    const QJsonObject command{{"command",QDir::toNativeSeparators(exe)},{"args",args}};
    const QJsonObject servers{{"zerix",command}};
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"mcpServers",servers}}).toJson());
}

bool available(const QString& dir) {
    const QFileInfo root(dir);
    return !dir.isEmpty() && root.isAbsolute() && root.isDir() && !root.isRoot()
           && root.isReadable() && root.canonicalFilePath()==dir;
}

bool revision(const QFileInfo& entry,const QString& root) {
    const auto name=entry.fileName();
    static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1f\x7f])");
    static const QRegularExpression device(R"(^(?:con|nul|prn|aux|conin\$|conout\$|com[0-9¹²³]|lpt[0-9¹²³])$)",
                                             QRegularExpression::CaseInsensitiveOption);
    return name.endsWith(".zasm",Qt::CaseInsensitive) && name.size()<=160 &&
           !name.startsWith('.') && !name.front().isSpace() && !name.contains(invalid)
           && !name.section('.',0,0).trimmed().contains(device) && entry.isFile() && entry.isReadable() &&
           entry.canonicalPath()==root && regularWorkspaceFile(entry);
}

QString writeSnapshot(const QString& dir,const Assembly& design) {
    if(!available(dir))throw std::runtime_error("Choose a dedicated workspace folder first.");
    // Serialize outside the visible file list. Same-volume rename publishes a
    // complete assembly and refuses an existing filename, including a late arrival.
    const QDir folder(dir);
    QTemporaryDir stage(folder.filePath(".zerix-share-XXXXXX"));
    if(!stage.isValid())throw std::runtime_error("Cannot write in this folder.");
    const auto source=stage.filePath("assembly.zasm");
    saveAssembly(design,source);
    for(int i=1;i<=9999;++i) {
        const auto name=QString("snapshot-%1.zasm").arg(i,3,10,QChar('0'));
        const auto target=folder.filePath(name);
        QFileInfo info(target);
        if(info.exists()||info.isSymLink())continue;
        if(!QFile::rename(source,target))throw std::runtime_error("Cannot publish the snapshot. Try again.");
        return name;
    }
    throw std::runtime_error("Choose another workspace to save more snapshots.");
}

bool compare(QWidget* parent,const Assembly& current,const Build& before,
             const Assembly& proposed,const QString& name,const QString& picture={},bool inPlace=false) {
    const auto after=rebuild(proposed,&before);
    QDialog panel(parent);
    panel.setWindowTitle("Review assembly   /   Zerix");
    panel.resize(1060,670);
    auto layout=new QVBoxLayout(&panel);
    layout->setContentsMargins(18,14,18,14);layout->setSpacing(8);
    auto title=new QHBoxLayout;
    title->addWidget(label("Review assembly","heading"));
    auto file=label(name,"muted");file->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    title->addWidget(file,1);
    auto angle=new QComboBox;
    angle->addItems({"Iso","Top","Front","Right","Left","Back","Bottom"});
    title->addWidget(angle);
    auto fit=new QPushButton("Reset views");
    title->addWidget(fit);layout->addLayout(title);
    auto panes=new QHBoxLayout;
    auto pane=[&](QString caption,const Assembly& doc,const Build& model){
        auto column=new QVBoxLayout;
        auto heading=new QHBoxLayout;
        heading->addWidget(label(caption,"section"));
        auto title=label(doc.title,"stat");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        heading->addWidget(title,1);column->addLayout(heading);
        auto view=new Viewport;
        auto geometry=std::make_shared<Geometry>(merged(model));
        view->setGeometryData(geometry);view->setDimensions(false);
        std::vector<QColor> colors;
        for(size_t i=0;i<doc.parts.size();++i)
            colors.insert(colors.end(),model.world[i]->faces,QColor::fromRgb(doc.parts[i].rgb));
        view->setFaceColors(colors);
        column->addWidget(view,1);
        column->addWidget(label(QString("%1 parts     /     %2 g     /     %3 mm³")
            .arg(doc.parts.size()).arg(model.mass,0,'f',3).arg(geometry->volume,0,'f',2),"muted"));
        panes->addLayout(column,1);
        return view;
    };
    auto left=pane("CURRENT",current,before);
    auto right=pane("PROPOSED",proposed,after);
    layout->addLayout(panes,1);
    auto reset=[=]{left->orient(angle->currentText());right->orient(angle->currentText());};
    QObject::connect(angle,&QComboBox::currentIndexChanged,&panel,reset);
    QObject::connect(fit,&QPushButton::clicked,&panel,reset);

    auto rows=new QTreeWidget;
    rows->setHeaderLabels({"Slot","Current component","Proposed component","Differences by list position"});
    rows->setRootIsDecorated(false);
    rows->setColumnWidth(0,58);rows->setColumnWidth(1,205);rows->setColumnWidth(2,205);
    rows->setStyleSheet("QTreeWidget {background:white;} QHeaderView::section {color:white;"
                        "background:#203e56; padding:6px; border:none; font-size:12px;}");
    for(size_t i=0;i<std::max(current.parts.size(),proposed.parts.size());++i) {
        auto differences=componentChanges(current,before,proposed,after,i);
        if(!differences.isEmpty())
            new QTreeWidgetItem(rows,{QString::number(i+1),
                i<current.parts.size()?current.parts[i].name:QString("—"),
                i<proposed.parts.size()?proposed.parts[i].name:QString("—"),differences});
    }
    for(auto change:equationChanges(current,proposed)){
        auto entry=change.toObject();
        auto display=[](QJsonValue v){
            if(!v.isObject())return QString("—");
            auto row=v.toObject();
            auto formula=row["expression"].toString();
            auto value=row.contains("value")?QString::number(row["value"].toDouble(),'g',15)+" mm":QString{};
            return formula.isEmpty()?value:value.isEmpty()?formula:formula+" = "+value;
        };
        const bool link=entry.contains("slot");
        auto item=new QTreeWidgetItem(rows,{link?QString::number(entry["slot"].toInt()):QString("ƒ"),
            display(entry["before"]),display(entry["after"]),
            link?"Link   ·   "+entry["field"].toString():"Parameter   ·   "+entry["name"].toString()});
        for(int col=1;col<=3;++col)item->setToolTip(col,item->text(col));
    }
    for(auto change:cutChanges(current,proposed)){
        auto entry=change.toObject();
        auto display=[](QJsonValue v){
            if(!v.isObject())return QString("—");
            const auto row=v.toObject();
            auto result=QString("%1 · %2").arg(row["position"].toInt()).arg(row["kind"].toString());
            if(row["suppressed"].toBool())result+=" (off)";
            return result+QString("   X %1   Y %2   W %3").arg(row["x"].toDouble()).arg(row["y"].toDouble())
                .arg(row["width"].toDouble())+(row.contains("length")?
                 QString("   L %1   %2°").arg(row["length"].toDouble()).arg(row["angle"].toDouble()):QString{})
                +(row["depth"].toDouble()==0?"   Through":QString("   Depth %1").arg(row["depth"].toDouble()));
        };
        auto item=new QTreeWidgetItem(rows,{QString::number(entry["slot"].toInt()),display(entry["before"]),
            display(entry["after"]),"Cut   ·   "+entry["key"].toString()});
        for(int col=1;col<=3;++col)item->setToolTip(col,item->text(col));
    }
    rows->setFixedHeight(154);
    if(rows->topLevelItemCount())layout->addWidget(rows);
    else {delete rows;layout->addWidget(label("No component differences found.","note"));}
    auto footer=new QHBoxLayout;
    auto hint=label(inPlace?"Apply the reviewed assembly as one undoable edit. Your saved file will not change.":"Open a separate copy. Save it under a new name to keep your edits.","muted");
    hint->setWordWrap(true);footer->addWidget(hint,1);
    auto back=new QPushButton("Back"),open=new QPushButton(inPlace?"Apply proposal":"Open as copy");
    open->setObjectName("primary");open->setAutoDefault(false);back->setDefault(true);
    footer->addWidget(back);footer->addWidget(open);layout->addLayout(footer);
    QObject::connect(back,&QPushButton::clicked,&panel,&QDialog::reject);
    QObject::connect(open,&QPushButton::clicked,&panel,&QDialog::accept);
    if(picture.isEmpty()){
        QTimer::singleShot(0,&panel,reset);
        return panel.exec()==QDialog::Accepted;
    }
    panel.show();qApp->processEvents();reset();
    if(!panel.grab().save(picture))throw std::runtime_error("Cannot save the review image.");
    // Only the screenshot fixture enters this branch. Exercise the actual
    // button without relying on an active native modal window in offscreen Qt.
    if(inPlace){
        open->click();
        return panel.result()==QDialog::Accepted;
    }
    return false;
}

class Workspace final : public QDialog {
    const Assembly& current;
    const Build& before;
    QString root,blender,freecad;
    QFileSystemWatcher watcher;
    QLineEdit *location=new QLineEdit,*engine=new QLineEdit,*console=new QLineEdit;
    QCheckBox* readOnly=new QCheckBox("Read-only MCP access");
    QPushButton *share=new QPushButton("New snapshot"),*copy=new QPushButton("Copy MCP config"),
                *review=new QPushButton("Review selected…");
    QPlainTextEdit* code=new QPlainTextEdit;
    QTreeWidget* list=new QTreeWidget;
    QLabel* status=label("","note");

    void notice(const QString& message,bool error=false) {
        status->setObjectName(error?"error":"note");
        status->style()->unpolish(status);status->style()->polish(status);status->setText(message);
    }
    void updateConfig() {
        const bool valid=available(root);
        const auto agent=agentPath();
        QString problem;
        if(!valid)problem="Choose a dedicated folder to generate your configuration.";
        else if(!QFileInfo(agent).isExecutable())problem="Keep zerix-agent beside the Zerix editor.";
        else if(!blender.isEmpty()&&(!QFileInfo(blender).isFile()||!QFileInfo(blender).isExecutable()))
            problem="Choose your installed Blender or clear the path.";
        else if(!freecad.isEmpty()&&(!QFileInfo(freecad).isFile()||!QFileInfo(freecad).isExecutable()))
            problem="Choose your installed FreeCADCmd or clear the path.";
        copy->setEnabled(problem.isEmpty());
        code->setPlainText(problem.isEmpty()?configuration(agent,root,blender,freecad,readOnly->isChecked()):problem);
        engine->setText(QDir::toNativeSeparators(blender));
        console->setText(QDir::toNativeSeparators(freecad));
        location->setText(QDir::toNativeSeparators(root));
        share->setEnabled(valid&&QFileInfo(root).isWritable());
    }
    void program(QVBoxLayout* setup,QLineEdit* field,const QString& name,
                 const QString& filter,const QString& key,QString* value) {
        auto row=new QHBoxLayout;
        field->setReadOnly(true);field->setPlaceholderText(name+" executable (optional)");
        auto browse=new QPushButton(name+"…"),clear=new QPushButton("Clear");
        browse->setMinimumWidth(128);
        row->addWidget(field,1);row->addWidget(browse);row->addWidget(clear);
        setup->addLayout(row);
        connect(browse,&QPushButton::clicked,this,[this,name,key,filter,value]{
            const auto path=QFileDialog::getOpenFileName(this,"Choose your installed "+name,{},filter);
            if(path.isEmpty())return;
            *value=path;QSettings().setValue(key,path);updateConfig();
            notice("Reapply the configuration in your client to enable "+name+".");
        });
        connect(clear,&QPushButton::clicked,this,[this,name,key,value]{
            value->clear();QSettings().remove(key);updateConfig();
            notice("Reapply the configuration in your client to remove "+name+".");
        });
    }
    void watch() {
        if(!watcher.directories().isEmpty())watcher.removePaths(watcher.directories());
        list->clear();
        if(available(root))watcher.addPath(root);
        refresh();
    }
    void refresh(const QString& select={}) {
        auto choice=select;
        if(choice.isEmpty()&&list->currentItem())choice=list->currentItem()->text(0);
        list->clear();
        updateConfig();
        review->setEnabled(false);
        if(!available(root))return;
        const auto entries=QDir(root).entryInfoList(QDir::Files|QDir::NoSymLinks,QDir::Time);
        for(const auto& item:entries){
            if(!revision(item,root))continue;
            auto row=new QTreeWidgetItem(list,{item.fileName(),
                item.lastModified().toString("dd MMM  HH:mm"),
                QLocale().formattedDataSize(item.size(),1)});
            row->setToolTip(0,item.fileName());
            if(item.fileName()==choice)list->setCurrentItem(row);
        }
    }
    void inspect() {
        if(!available(root)||!list->currentItem())return;
        const auto filename=list->currentItem()->text(0);
        const QFileInfo item(QDir(root),filename);
        try {
            if(!revision(item,root))throw std::runtime_error("Select an available assembly in this workspace.");
            auto proposal=loadAssembly(item.absoluteFilePath());
            if(compare(this,current,before,proposal,filename)){
                // Keep exactly what was previewed, even if the file changed during review.
                approved=std::move(proposal);
                accept();
            }
        } catch(const std::exception& e){notice(QString::fromUtf8(e.what()),true);}
    }
public:
    std::optional<Assembly> approved;

    Workspace(QWidget* parent,const Assembly& data,const Build& model)
        :QDialog(parent),current(data),before(model) {
        setWindowTitle("AI workspace   /   Zerix");
        resize(960,628);
        auto box=new QVBoxLayout(this);box->setContentsMargins(18,16,18,16);box->setSpacing(10);
        auto title=new QHBoxLayout;
        title->addWidget(label("AI workspace","heading"),1);
        title->addWidget(label("MCP    /    LOCAL STDIO","section"));box->addLayout(title);
        auto path=new QHBoxLayout;
        location->setReadOnly(true);location->setPlaceholderText("Choose a dedicated local folder…");
        auto choose=new QPushButton("Choose folder…");
        path->addWidget(location,1);path->addWidget(choose);box->addLayout(path);
        auto warning=label("The client can read supported files in this folder and may send their content to "
                           "its provider. Share only designs you intend to use with that client.","muted");
        warning->setWordWrap(true);box->addWidget(warning);
        auto halves=new QHBoxLayout;halves->setSpacing(18);box->addLayout(halves,1);
        auto setup=new QVBoxLayout;
        setup->addWidget(label("01     CONNECT A CLIENT","section"));
#ifdef _WIN32
        const QString renderFilter="Blender (blender.exe)",cadFilter="FreeCAD console (FreeCADCmd.exe)";
#else
        const QString renderFilter="Blender (blender)",cadFilter="FreeCAD console (freecadcmd FreeCADCmd)";
#endif
        program(setup,engine,"Blender",renderFilter,"ai/blender",&blender);
        program(setup,console,"FreeCADCmd",cadFilter,"ai/freecad",&freecad);
        setup->addWidget(readOnly);
        code->setReadOnly(true);
        code->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        code->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        code->setStyleSheet("QPlainTextEdit{border:none; border-radius:5px; background:#163348;"
                            "color:#dcf4fb; padding:8px; font-size:12px;}");
        setup->addWidget(code,1);
        auto instructions=label("Merge the zerix entry into your client's mcpServers settings. Restart the "
                                "client after each configuration change.","muted");
        instructions->setWordWrap(true);setup->addWidget(instructions);
        copy->setObjectName("primary");setup->addWidget(copy);
        halves->addLayout(setup,1);
        auto files=new QVBoxLayout;
        files->addWidget(label("02     SHARE AND REVIEW","section"));
        auto line=new QHBoxLayout;
        auto name=label(current.title,"stat");name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        line->addWidget(name,1);line->addWidget(share);files->addLayout(line);
        auto help=label("A snapshot shares a separate copy of the current assembly, including embedded STEP parts."
                        " Ask your client to run zerix_files to find it.","muted");
        help->setWordWrap(true);files->addWidget(help);
        list->setHeaderLabels({"Assemblies","Modified","Size"});
        list->setRootIsDecorated(false);
        list->setStyleSheet("QTreeWidget {background:white;} QHeaderView::section {background:#dcebf1;"
                            "color:#244358; padding:5px; border:none; font-size:12px;}");
        list->header()->setStretchLastSection(false);
        list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
        list->setColumnWidth(1,113);list->setColumnWidth(2,89);
        files->addWidget(list,1);
        auto actions=new QHBoxLayout;
        auto reload=new QPushButton("Refresh");
        actions->addWidget(reload);actions->addWidget(review,1);files->addLayout(actions);
        halves->addLayout(files,1);
        auto bottom=new QHBoxLayout;status->setWordWrap(true);
        auto close=new QPushButton("Close");
        bottom->addWidget(status,1);bottom->addWidget(close);box->addLayout(bottom);
        for(auto b:findChildren<QPushButton*>())b->setAutoDefault(false);
        connect(choose,&QPushButton::clicked,this,[this]{
            auto selected=QFileDialog::getExistingDirectory(this,"Choose a dedicated AI workspace",root);
            if(selected.isEmpty())return;
            auto folder=QFileInfo(selected).canonicalFilePath();
            if(!available(folder)||folder==QDir::home().canonicalPath()||
               folder==QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath()){
                notice("Choose a dedicated subfolder for the designs you want to share.",true);return;
            }
            root=folder;QSettings().setValue("ai/workspace",root);watch();
            notice("Update your client configuration before using this folder.");
        });
        connect(readOnly,&QCheckBox::toggled,this,[this](bool b){
            QSettings().setValue("ai/readOnly",b);updateConfig();
            notice("Reapply the configuration in your client to change access.");
        });
        connect(copy,&QPushButton::clicked,this,[this]{
            updateConfig();if(!copy->isEnabled())return;
            QApplication::clipboard()->setText(code->toPlainText());
            notice("Configuration copied. Merge it with your existing MCP settings and restart the client.");
        });
        connect(&watcher,&QFileSystemWatcher::directoryChanged,this,[this]{refresh();});
        connect(reload,&QPushButton::clicked,this,[this]{refresh();});
        connect(list,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* item){review->setEnabled(item!=nullptr);});
        connect(share,&QPushButton::clicked,this,[this]{
            try {
                auto name=writeSnapshot(root,current);refresh(name);
                notice("Shared "+name+". Your open assembly is unchanged.");
            } catch(const std::exception& e){notice(QString::fromUtf8(e.what()),true);}
        });
        connect(review,&QPushButton::clicked,this,[this]{inspect();});
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        notice("For a live connection, close this dialog and press Ctrl+Shift+L.");
    }
    void restore() {
        QSettings settings;
        root=settings.value("ai/workspace").toString();
        blender=settings.value("ai/blender").toString();
        freecad=settings.value("ai/freecad").toString();
        QSignalBlocker guard(readOnly);
        readOnly->setChecked(settings.value("ai/readOnly",false).toBool());
        watch();
    }
    void check(const QString& folder) {
        root=folder;watch();
        share->click();share->click();
        if(list->topLevelItemCount()!=2||!list->currentItem()||!review->isEnabled()||
           list->currentItem()->text(0)!="snapshot-002.zasm"||approved||grab().isNull())
            throw std::runtime_error("Unexpected AI workspace file list.");
    }
};
}

std::optional<Assembly> aiWorkspace(QWidget* parent,const Assembly& current,const Build& model) {
    Workspace panel(parent,current,model);
    panel.restore();
    panel.exec();
    return std::move(panel.approved);
}

QString liveConfiguration(const QString& folder,const QString& key,bool readOnly) {
    QSettings settings;
    auto installed=[&](QString name){
        auto path=settings.value(name).toString();
        return QFileInfo(path).isExecutable()&&QFileInfo(path).isFile()?path:QString{};
    };
    return configuration(agentPath(),folder,installed("ai/blender"),installed("ai/freecad"),readOnly,key);
}
bool reviewLiveAssembly(QWidget* parent,const Assembly& current,const Build& before,const Assembly& proposal) {
    return compare(parent,current,before,proposal,"Live proposal",{},true);
}

void testAIWorkspace(const QString& picture) {
    const auto current=stageDemo();
    const auto model=rebuild(current);
    QTemporaryDir tmp;
    if(!tmp.isValid()||!QDir(tmp.path()).mkdir("طرح من"))throw std::runtime_error("Cannot stage AI workspace.");
    auto root=QFileInfo(tmp.filePath("طرح من")).canonicalFilePath();
    auto cmd=configuration(agentPath(),root,"C:/Program Files/Blender/blender.exe",
                           "C:/Program Files/FreeCAD/FreeCADCmd.exe",true);
    auto server=QJsonDocument::fromJson(cmd.toUtf8()).object()["mcpServers"].toObject()["zerix"].toObject();
    auto args=server["args"].toArray();
    if(server["command"].toString()!=QDir::toNativeSeparators(agentPath())||args.size()!=7||
       args[0]!="--workspace"||args[1]!=QDir::toNativeSeparators(root)||
       args[2]!="--read-only"||args[3]!="--blender"||!args[4].toString().contains("Program Files")||
       args[5]!="--freecad"||!args[6].toString().contains("FreeCADCmd"))
        throw std::runtime_error("Invalid MCP configuration.");
    Workspace panel(nullptr,current,model);
    panel.check(root);
    auto proposed=loadAssembly(QDir(root).filePath("snapshot-001.zasm"));
    proposed.parts.at(5).travel=90;
    proposed.parts.at(7).travel=95;
    proposed.title="Linear stage   /   Extended";
    const auto preview=picture.isEmpty()?tmp.filePath("review.png"):picture;
    if(!compare(nullptr,current,model,proposed,"Live proposal",tmp.filePath("apply.png"),true))
        throw std::runtime_error("Apply proposal did not accept the comparison.");
    if(compare(nullptr,current,model,proposed,"extended.zasm",preview)||QFileInfo(preview).size()<100||
       componentChanges(current,model,proposed,rebuild(proposed,&model),5).isEmpty())
        throw std::runtime_error("Missing AI workspace change.");
}
}
