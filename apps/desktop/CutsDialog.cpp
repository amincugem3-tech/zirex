#include "CutsDialog.h"
#include "Viewport.h"
#include "adapters/Parameters.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const QString& role) {
    auto l=new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(role);
    return l;
}

QString name(CutKind kind) {
    return kind==CutKind::Hole?"Hole":kind==CutKind::Pocket?"Pocket":"Slot";
}

QIcon symbol(CutKind kind) {
    QPixmap icon(40,40);
    icon.fill(Qt::transparent);
    QPainter p(&icon);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#166586"),3));
    p.setBrush(QColor("#c5e5ee"));
    if(kind==CutKind::Hole)p.drawEllipse(QPointF(20,20),13,13);
    else if(kind==CutKind::Pocket)p.drawRect(QRectF(4,8,32,24));
    else p.drawRoundedRect(QRectF(2,11,36,18),9,9);
    p.end();
    return QIcon(icon);
}

// Only a full assembly rebuild can yield a commit. Earlier stages are local
// solids for inspection and can omit later cuts that have formula bindings.
class Replay final : public QThread {
    const Build& initial;
    const int part;
    void run() override {
        error.clear();body.reset();
        try{
            const auto& feature=trial.parts.at(part).shape;
            if(!blank){
                auto base=feature;base.cuts.clear();
                blank=std::make_shared<Geometry>(makeFeature(base));
            }
            if(prefix<0)body=rebuild(trial,&initial).local.at(part);
            else if(prefix==0)body=blank;
            else{
                auto stage=feature;
                stage.cuts.resize(prefix);
                body=std::make_shared<Geometry>(makeFeature(stage));
            }
        }catch(const std::exception& e){error=QString::fromUtf8(e.what());}
        catch(...){error="Cannot rebuild the selected part. Check the dimensions and feature order.";}
    }
public:
    Replay(const Build& model,int index):initial(model),part(index){}
    Assembly trial;
    int prefix=-1;
    quint64 generation=0;
    Body blank,body;
    QString error;
};

class CutsDialog final : public QDialog {
    const Assembly& source;
    const int part;
    const Component& original;
    std::vector<CutFeature> cuts;
    Replay worker;
    QTimer delay;
    quint64 generation=0;
    bool running=false,loading=false;
    std::optional<Assembly> proposal;

    QTreeWidget* history=new QTreeWidget;
    QPushButton *hole=new QPushButton("+ Hole"),*pocket=new QPushButton("+ Pocket"),
                *slot=new QPushButton("+ Slot"),*up=new QPushButton("Move up"),
                *down=new QPushButton("Move down"),*suppress=new QPushButton("Suppress"),
                *remove=new QPushButton("Delete"),*apply=new QPushButton("Apply changes");
    QComboBox* mode=new QComboBox;
    QDoubleSpinBox *x=new QDoubleSpinBox,*y=new QDoubleSpinBox,*width=new QDoubleSpinBox,
                   *length=new QDoubleSpinBox,*depth=new QDoubleSpinBox,*angle=new QDoubleSpinBox;
    QLabel *sizeLabel=label("Width",""),*selected=label("","stat"),*tip=label("","muted"),
           *status=label("","note"),*count=label("","stat"),*volume=label("","stat"),*mass=label("","stat");
    Viewport* view=new Viewport;

    int index() const {return history->indexOfTopLevelItem(history->currentItem());}
    void message(const QString& text,bool error=false) {
        status->setText(text);status->setToolTip(text);
        status->setObjectName(error?"error":"note");
        status->style()->unpolish(status);status->style()->polish(status);
    }

    void queue() {
        ++generation;proposal.reset();apply->setEnabled(false);
        for(auto item:{count,volume,mass})item->setText("—");
        message("Rebuilding the feature history…");
        delay.start();
    }

    void launch() {
        if(running)return;
        worker.generation=generation;
        worker.trial=source;
        worker.trial.parts.at(part).shape.cuts=cuts;
        worker.prefix=mode->currentIndex()==0||index()<0?-1:index()+(mode->currentIndex()==2);
        running=true;
        worker.start();
    }

    void finish() {
        worker.wait();running=false;
        if(worker.generation!=generation){
            if(!delay.isActive())launch();
            return;
        }
        if(!worker.body){
            view->setGeometryData({});
            message(worker.error,true);
            return;
        }
        const int shown=worker.prefix<0?int(cuts.size()):worker.prefix;
        const int active=std::count_if(cuts.begin(),cuts.begin()+shown,[](const CutFeature& c){return !c.suppressed;});
        const QLocale locale(QLocale::English);
        const double removed=std::max(0.,worker.blank->volume-worker.body->volume);
        count->setText(QString("%1 / %2").arg(active).arg(shown));
        volume->setText(locale.toString(removed,'f',2)+" mm³");
        mass->setText(locale.toString(worker.body->volume*original.density/1000.,'f',3)+" g");
        view->setGeometryData(worker.body);
        if(worker.prefix>=0){
            message("Viewing an earlier stage. Return to Full result to apply the entire history.");
        }else if(cuts==original.shape.cuts){
            message("Add a feature or edit a row. Dimensions are measured in the part’s local frame.");
        }else{
            proposal=std::move(worker.trial);
            apply->setEnabled(true);
            message("The assembly is valid. Apply the full feature history in one undo step.");
        }
    }

    QString prefix(const CutFeature& c) const {
        return "cut."+QString::fromStdString(c.key)+".";
    }

    void updateRow(int i) {
        const auto& c=cuts.at(i);
        auto item=history->topLevelItem(i);
        item->setText(0,QString("%1").arg(i+1,2,10,QChar('0')));
        item->setIcon(1,symbol(c.kind));item->setText(1,name(c.kind));
        item->setText(2,QString::fromStdString(c.key));
        item->setToolTip(2,item->text(2));
        item->setText(3,c.suppressed?"Suppressed":c.depth==0?"Through":QString::number(c.depth,'g',6)+" mm");
        for(int col=0;col<4;++col)
            item->setForeground(col,QColor(c.suppressed?"#8a99a3":col==3?"#146b68":"#193e54"));
    }

    void select() {
        loading=true;
        const int i=index();
        const bool valid=i>=0;
        const auto& c=valid?cuts.at(i):CutFeature{};
        bool linked=false;
        const QString path=prefix(c);
        for(const auto& binding:original.bindings)
            if(binding.field.startsWith(path))linked=true;
        auto fill=[&](QDoubleSpinBox* box,QString key,double value,bool applies=true){
            QString formula;
            for(const auto& binding:original.bindings)
                if(binding.field==path+key)formula=binding.expression;
            box->setEnabled(valid&&applies);
            box->setReadOnly(!formula.isEmpty());
            box->setButtonSymbols(formula.isEmpty()?QAbstractSpinBox::UpDownArrows:QAbstractSpinBox::NoButtons);
            box->setPrefix(formula.isEmpty()?"":"ƒ   ");
            box->setStyleSheet(formula.isEmpty()?"":"color:#08665d;background:#e6f4f2;");
            box->setToolTip(formula.isEmpty()?(applies&&valid?path+key:QString{}):
                path+key+" = "+formula+"   /   Ctrl+Shift+D");
            box->setValue(value);
            if(!valid||!applies)box->clear();
        };
        fill(x,"x",c.x);fill(y,"y",c.y);fill(width,"width",c.width);
        fill(length,"length",c.length,c.kind!=CutKind::Hole);
        fill(depth,"depth",c.depth);fill(angle,"angle",c.angle,c.kind!=CutKind::Hole);
        sizeLabel->setText(c.kind==CutKind::Hole?"Diameter":"Width");
        selected->setText(valid?QString::fromStdString(c.key):"Choose a feature");
        selected->setToolTip(selected->text());
        for(auto button:{hole,pocket,slot})button->setEnabled(cuts.size()<32);
        up->setEnabled(i>0);down->setEnabled(valid&&i+1<int(cuts.size()));
        suppress->setEnabled(valid);suppress->setText(c.suppressed?"Resume":"Suppress");
        remove->setEnabled(valid&&!linked);
        remove->setToolTip(linked?"Unlink all fields in Design parameters (Ctrl+Shift+D) before deleting.":"Delete this feature");
        tip->setText(linked?"ƒ   Edit linked dimensions in Design parameters (Ctrl+Shift+D).":
            "Depth starts at the top face. Set 0 for a through cut.");
        mode->setEnabled(valid);
        if(!valid)mode->setCurrentIndex(0);
        loading=false;
        if(mode->currentIndex())queue();
    }

    void refresh(int row) {
        QSignalBlocker blocker(history);
        history->clear();
        for(int i=0;i<int(cuts.size());++i){
            new QTreeWidgetItem(history);
            updateRow(i);
        }
        if(row>=0)history->setCurrentItem(history->topLevelItem(row));
        select();queue();
    }

    void add(CutKind kind) {
        if(cuts.size()>=32)return;
        CutFeature c;c.kind=kind;
        // An existing mate may still refer to a key deleted in this draft.
        auto used=[&](const auto& list){
            return std::any_of(list.begin(),list.end(),[&](const auto& cut){return cut.key==c.key;});
        };
        for(int n=1;;++n){
            c.key=(name(kind).toLower()+QString::number(n)).toStdString();
            if(!used(cuts)&&!used(original.shape.cuts))break;
        }
        const auto& f=original.shape;
        if(f.height>.2&&kind==CutKind::Pocket)c.depth=f.height/2;
        if(f.kind==Kind::Sketch&&!f.points.empty()){
            Vec low=f.points.front(),high=low;
            for(const auto& p:f.points){
                low.x=std::min(low.x,p.x);low.y=std::min(low.y,p.y);
                high.x=std::max(high.x,p.x);high.y=std::max(high.y,p.y);
            }
            c.x=(low.x+high.x)/2;c.y=(low.y+high.y)/2;
        }
        cuts.push_back(c);refresh(int(cuts.size())-1);
        x->setFocus();x->selectAll();
    }

    void reorder(int direction) {
        int i=index(),target=i+direction;
        if(i<0||target<0||target>=int(cuts.size()))return;
        std::swap(cuts[i],cuts[target]);refresh(target);
    }

    void editor(QVBoxLayout* controls) {
        auto actions=[&](std::initializer_list<QPushButton*> buttons){
            auto row=new QHBoxLayout;
            for(auto b:buttons)row->addWidget(b);
            controls->addLayout(row);
        };
        actions({hole,pocket,slot});
        connect(hole,&QPushButton::clicked,this,[this]{add(CutKind::Hole);});
        connect(pocket,&QPushButton::clicked,this,[this]{add(CutKind::Pocket);});
        connect(slot,&QPushButton::clicked,this,[this]{add(CutKind::Slot);});
        history->setRootIsDecorated(false);
        history->setAlternatingRowColors(true);
        history->setHeaderLabels({"#","Feature","Key","Depth"});
        history->setIconSize({19,19});
        history->setStyleSheet("QTreeWidget {background:white; alternate-background-color:#eff5f9;"
            "border:1px solid #c8d7e1;} QTreeWidget::item {height:29px; padding:0 3px;}"
            "QHeaderView::section {color:white; background:#203d54; padding:6px; border:none; font-size:12px;}");
        auto h=history->header();
        h->setStretchLastSection(false);
        h->setSectionResizeMode(2,QHeaderView::Stretch);
        history->setColumnWidth(0,38);history->setColumnWidth(1,105);history->setColumnWidth(3,105);
        controls->addWidget(history,1);
        connect(history,&QTreeWidget::currentItemChanged,this,[this]{select();});
        actions({up,down,suppress,remove});
        connect(up,&QPushButton::clicked,this,[this]{reorder(-1);});
        connect(down,&QPushButton::clicked,this,[this]{reorder(1);});
        connect(suppress,&QPushButton::clicked,this,[this]{
            if(index()<0)return;
            auto& c=cuts.at(index());c.suppressed=!c.suppressed;refresh(index());
        });
        connect(remove,&QPushButton::clicked,this,[this]{
            int i=index();
            if(i<0||!remove->isEnabled())return;
            cuts.erase(cuts.begin()+i);
            refresh(std::min(i,int(cuts.size())-1));
        });

        auto caption=new QHBoxLayout;
        caption->addWidget(label("LOCAL DIMENSIONS","section"));
        selected->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        selected->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        caption->addWidget(selected,1);controls->addLayout(caption);
        auto grid=new QGridLayout;
        grid->setColumnStretch(1,1);grid->setColumnStretch(3,1);
        auto field=[&](int row,int col,QLabel* title,QDoubleSpinBox* box,double CutFeature::*member,double min,double max){
            box->setDecimals(5);box->setRange(min,max);
            box->setSuffix(box==angle?" °":" mm");
            box->setAccessibleName(title->text());
            box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            grid->addWidget(title,row,col);grid->addWidget(box,row,col+1);
            connect(box,&QDoubleSpinBox::valueChanged,this,[this,member](double value){
                if(loading||index()<0)return;
                cuts.at(index()).*member=value;updateRow(index());queue();
            });
        };
        field(0,0,label("Center X",""),x,&CutFeature::x,-10000,10000);
        field(0,2,label("Center Y",""),y,&CutFeature::y,-10000,10000);
        field(1,0,sizeLabel,width,&CutFeature::width,.1,10000);
        field(1,2,label("Length",""),length,&CutFeature::length,.1,10000);
        field(2,0,label("Depth",""),depth,&CutFeature::depth,0,10000);
        field(2,2,label("Angle",""),angle,&CutFeature::angle,-360,360);
        depth->setSpecialValueText("Through all");
        controls->addLayout(grid);
        tip->setWordWrap(true);
        controls->addWidget(tip);
    }

public:
    CutsDialog(QWidget* parent,const Assembly& assembly,const Build& model,int i)
        :QDialog(parent),source(assembly),part(i),original(assembly.parts.at(i)),
         cuts(original.shape.cuts),worker(model,i) {
        setWindowTitle("Feature history   /   Zerix");
        resize(1160,654);
        auto layout=new QVBoxLayout(this);
        layout->setContentsMargins(18,14,18,14);layout->setSpacing(10);
        auto header=new QHBoxLayout;
        header->addWidget(label("Feature history","heading"));
        auto title=label(QString("%1   /   ").arg(i+1,2,10,QChar('0'))+original.name,"muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);header->addWidget(title,1);
        mode->addItems({"Full result","Before selected","Through selected"});
        auto section=new QComboBox;section->addItems({"Full solid","Section X","Section Y","Section Z"});
        auto camera=new QComboBox;camera->addItems({"Iso","Top","Front","Right","Left","Back","Bottom"});
        auto fit=new QPushButton("Fit view");
        header->addWidget(mode);header->addWidget(section);header->addWidget(camera);header->addWidget(fit);
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{if(!loading)queue();});
        connect(section,&QComboBox::currentIndexChanged,this,[this](int i){view->setSection(i-1,.5);});
        connect(camera,&QComboBox::textActivated,view,&Viewport::orient);
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        layout->addLayout(header);
        auto body=new QHBoxLayout;body->setSpacing(16);
        auto left=new QWidget;left->setFixedWidth(444);
        auto controls=new QVBoxLayout(left);
        controls->setContentsMargins(0,0,0,0);controls->setSpacing(8);
        editor(controls);body->addWidget(left);
        view->setDimensions(false);
        view->setColor(QColor::fromRgb(original.rgb));
        auto preview=new QVBoxLayout;
        preview->addWidget(view,1);
        auto stats=new QHBoxLayout;
        auto cell=[&](const QString& name,QLabel* result){
            auto column=new QVBoxLayout;column->setSpacing(0);
            column->addWidget(label(name,"section"));
            column->addWidget(result);stats->addLayout(column,1);
        };
        cell("ACTIVE CUTS",count);cell("REMOVED VOLUME",volume);cell("PART MASS",mass);
        preview->addLayout(stats);body->addLayout(preview,1);layout->addLayout(body,1);
        auto footer=new QHBoxLayout;
        status->setWordWrap(true);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(status,1);
        auto cancel=new QPushButton("Cancel");
        apply->setObjectName("primary");
        footer->addWidget(cancel);footer->addWidget(apply);layout->addLayout(footer);
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{if(proposal)accept();});
        connect(&worker,&QThread::finished,this,[this]{finish();},Qt::QueuedConnection);
        delay.setSingleShot(true);delay.setInterval(180);
        connect(&delay,&QTimer::timeout,this,[this]{launch();});
        if(cuts.empty())worker.blank=model.local.at(i);
        refresh(cuts.empty()?-1:0);
        view->setGeometryData(model.local.at(i));
        delay.start(0);
    }

    ~CutsDialog() override {worker.wait();}

    std::optional<Assembly> run() {
        if(exec()!=QDialog::Accepted)return {};
        return std::move(proposal);
    }

    void check(const QString& picture) {
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Unexpected feature history result.");};
        auto settle=[&]{
            for(int i=0;i<8&&(running||delay.isActive());++i){
                if(!running){delay.stop();launch();}
                worker.wait();qApp->processEvents();
            }
            ensure(!running&&!delay.isActive());
        };
        show();qApp->processEvents();settle();
        ensure(cuts.size()==6&&index()==0&&!apply->isEnabled());
        ensure(width->isReadOnly()&&length->isReadOnly()&&!depth->isReadOnly()&&!remove->isEnabled());
        depth->setValue(original.shape.height);settle();
        ensure(!proposal&&!apply->isEnabled()&&status->objectName()=="error");
        depth->setValue(original.shape.cuts[0].depth);
        history->setCurrentItem(history->topLevelItem(1));
        mode->setCurrentIndex(1);settle();
        ensure(!proposal&&count->text()=="1 / 1");
        mode->setCurrentIndex(2);settle();
        ensure(!proposal&&count->text()=="2 / 2");
        mode->setCurrentIndex(0);
        suppress->click();settle();
        ensure(proposal&&proposal->parts.at(part).shape.cuts[1].suppressed);
        suppress->click();ensure(!apply->isEnabled());
        hole->click();ensure(index()==6&&remove->isEnabled()&&!angle->isEnabled());
        x->setValue(45);y->setValue(0);
        const auto key=cuts.back().key;
        up->click();ensure(index()==5&&cuts[5].key==key);
        down->click();ensure(index()==6&&cuts.back().key==key);
        remove->click();pocket->click();remove->click();slot->click();remove->click();
        ensure(cuts==original.shape.cuts);
        history->setCurrentItem(history->topLevelItem(1));
        angle->setValue(9);delay.stop();launch();
        angle->setValue(12);settle();
        ensure(proposal&&proposal->parts.at(part).shape.cuts.at(1).angle==12);
        view->setFocus();qApp->processEvents();view->fitAll();
        if(!picture.isEmpty()&&!grab().save(picture))throw std::runtime_error("Cannot save the feature history preview.");
        apply->click();
        ensure(result()==QDialog::Accepted&&original.shape.cuts[1].angle!=12);
    }
};
}

std::optional<Assembly> cutsDialog(QWidget* parent,const Assembly& current,const Build& model,int index) {
    const auto kind=current.parts.at(index).shape.kind;
    if(kind!=Kind::Plate&&kind!=Kind::Sketch){
        QMessageBox::information(parent,"Feature history","Select a Plate or an extruded Sketch to add holes, pockets or slots.");
        return {};
    }
    return CutsDialog(parent,current,model,index).run();
}

void testCutsDialog(const QString& picture) {
    const auto source=machiningDemo();
    const auto model=rebuild(source);
    CutsDialog(nullptr,source,model,0).check(picture);
}
}
