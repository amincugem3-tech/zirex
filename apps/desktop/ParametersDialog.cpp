#include "ParametersDialog.h"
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

// Keep edit fields round-trippable. Only the read-only result columns are rounded.
QString decimal(double value) {
    return QString::number(value,'g',QLocale::FloatingPointShortest);
}

// Match the Design panel. For example, "length" denotes the shaft's outside
// diameter. Store the stable automation key in item data, never in the label.
QString fieldName(const Feature& feature,const QString& key) {
    const auto kind=feature.kind;
    if(key.startsWith("constraint.")){
        const auto id=key.mid(11).toInt();
        const auto& c=feature.constraints.at(id-1);
        return QString("#%1  %2").arg(id).arg(ruleName(c.rule));
    }
    if(key.startsWith("cut."))return key.mid(4);
    if(key=="length"){
        switch(kind){
        case Kind::Plate:return "Length";
        case Kind::Loft:return "Base Ø X";
        case Kind::Nut:return "Across flats";
        case Kind::Bolt:return "Shank Ø";
        default:return "Outer Ø";
        }
    }
    if(key=="height")return kind==Kind::Bolt?"Length":kind==Kind::Gear?"Face width":"Height";
    if(key=="hub")return kind==Kind::Bolt?"Head AF":"Hub Ø";
    if(key=="rise")return kind==Kind::Bolt?"Head height":"Hub height";
    if(key=="pitch")return kind==Kind::Plate?"Pitch":"Circle Ø";
    if(key=="width")return kind==Kind::Plate?"Width":"Base Ø Y";
    static const QHash<QString,QString> names{
        {"bore","Bore Ø"},{"diameter","Hole Ø"},{"fillet","Corner R"},{"module","Module"},
        {"midX","Mid Ø X"},{"midY","Mid Ø Y"},{"endX","End Ø X"},{"endY","End Ø Y"},
        {"shiftX","Shift X"},{"shiftY","Shift Y"},{"wall","Wall inset"}};
    return names.value(key,key);
}

QTableWidget* grid(const QStringList& headings) {
    auto t=new QTableWidget(0,headings.size());
    t->setHorizontalHeaderLabels(headings);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(34);
    auto h=t->horizontalHeader();
    h->setMinimumSectionSize(32);
    h->setSectionResizeMode(headings.size()-3,QHeaderView::Stretch);
    t->setColumnWidth(0,168);
    if(headings.size()==5)t->setColumnWidth(1,102);
    t->setColumnWidth(headings.size()-2,94);
    t->setColumnWidth(headings.size()-1,34);
    t->setSelectionMode(QAbstractItemView::NoSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setAlternatingRowColors(true);
    t->setShowGrid(false);
    t->setStyleSheet(
        "QTableWidget {border:1px solid #c8d7e1; alternate-background-color:#eff5f9; outline:none;}"
        "QTableWidget::item {padding:3px;}"
        "QHeaderView::section {background:#203d54; color:white; border:none; padding:6px;}"
        "QLineEdit {color:#135f80; background:transparent; min-height:20px; padding:2px 6px;"
                   "border:1px solid transparent; border-right-color:#dbe5ed; border-radius:0;}"
        "QLineEdit:hover {background:#e2eef6;}"
        "QLineEdit:focus {background:white; border:1px solid #23849b;}"
        "QPushButton {border:none; background:transparent; color:#637d90; padding:0; font-size:17px;}"
        "QPushButton:hover {background:#ffeadc; color:#983700;}");
    return t;
}

class ParametersDialog final : public QDialog {
    const Assembly& source;
    const Build& initial;
    QTableWidget *parameters=grid({"Name","Value or formula","mm",""}),
                 *links=grid({"Component","Field","Formula","mm",""});
    QComboBox *component=new QComboBox,*field=new QComboBox;
    QPushButton *add=new QPushButton("+ Parameter"),*link=new QPushButton("+ Link"),
                *apply=new QPushButton("Apply changes");
    Viewport* view=new Viewport;
    QLabel *mass=label("","stat"),*delta=label("","stat"),*linked=label("","stat"),
           *status=label("","note");
    QTimer delay;
    std::optional<Assembly> proposal;

    void message(const QString& text,bool error=false) {
        status->setText(text);
        status->setToolTip(text);
        status->setObjectName(error?"error":"note");
        status->style()->unpolish(status);
        status->style()->polish(status);
    }

    void queue() {
        proposal.reset();
        apply->setEnabled(false);
        if(!delay.isActive()){
            message("Updating the preview…");
            for(auto t:{parameters,links})
                for(int r=0;r<t->rowCount();++r){
                    auto cell=t->item(r,t->columnCount()-2);
                    cell->setText("—");cell->setToolTip({});
                }
            for(auto stat:{mass,delta,linked})stat->setText("—");
        }
        delay.start();
    }

    // Only offer fields that are available on this feature and still unbound.
    void choices() {
        const auto id=component->currentData().toInt();
        const auto previous=field->currentData().toString();
        field->clear();
        if(component->currentIndex()>=0){
            int count=0;
            auto available=parameterFields(source.parts.at(id).shape);
            for(int r=0;r<links->rowCount();++r)
                if(links->item(r,0)->data(Qt::UserRole).toInt()==id){
                    ++count;
                    available.removeAll(links->item(r,1)->data(Qt::UserRole).toString());
                }
            if(count>=64)available.clear();
            for(const auto& key:available){
                field->addItem(fieldName(source.parts.at(id).shape,key),key);
                field->setItemData(field->count()-1,key,Qt::ToolTipRole);
            }
            if(available.contains(previous))field->setCurrentIndex(available.indexOf(previous));
        }
        field->setEnabled(field->count()>0);
        link->setEnabled(field->isEnabled());
        add->setEnabled(parameters->rowCount()<64);
    }

    int row(QTableWidget* table) {
        const int r=table->rowCount(),last=table->columnCount()-1;
        table->insertRow(r);
        auto result=new QTableWidgetItem("—");
        result->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
        table->setItem(r,last-1,result);
        auto remove=new QPushButton("×");
        remove->setAutoDefault(false);
        remove->setToolTip(table==parameters?"Remove parameter":"Unlink and restore the original dimension");
        remove->setAccessibleName(remove->toolTip());
        table->setCellWidget(r,last,remove);
        const QPersistentModelIndex index(table->model()->index(r,last));
        connect(remove,&QPushButton::clicked,this,[this,table,index]{
            if(!index.isValid())return;
            table->removeRow(index.row());
            choices();queue();
        });
        return r;
    }

    QLineEdit* edit(QTableWidget* table,int r,int col,const QString& text,const QString& hint) {
        auto box=new QLineEdit(text);
        box->setPlaceholderText(hint);box->setAccessibleName(hint);
        box->setCursorPosition(0);
        table->setCellWidget(r,col,box);
        connect(box,&QLineEdit::textChanged,this,[this]{queue();});
        connect(box,&QLineEdit::returnPressed,this,[this]{preview();});
        return box;
    }

    static QLineEdit* editor(QTableWidget* table,int r,int col) {
        return static_cast<QLineEdit*>(table->cellWidget(r,col));
    }

    void parameterRow(const Parameter& p) {
        const auto r=row(parameters);
        edit(parameters,r,0,p.name,"Parameter name");
        edit(parameters,r,1,p.expression.isEmpty()?decimal(p.value):"= "+p.expression,"Value or formula");
    }

    QString part(int i) const {
        return QString("%1   ").arg(i+1,2,10,QChar('0'))+source.parts.at(i).name;
    }

    void bindingRow(int id,const Binding& binding) {
        const auto r=row(links);
        auto name=new QTableWidgetItem(part(id));
        name->setToolTip(name->text());name->setData(Qt::UserRole,id);
        links->setItem(r,0,name);
        auto target=new QTableWidgetItem(fieldName(source.parts.at(id).shape,binding.field));
        target->setData(Qt::UserRole,binding.field);target->setToolTip(binding.field);
        links->setItem(r,1,target);
        edit(links,r,2,binding.expression,"Dimension formula");
    }

    void focusNew(QTableWidget* t,int col) {
        const int r=t->rowCount()-1;
        choices();queue();
        t->scrollToBottom();
        auto input=editor(t,r,col);
        input->setFocus();input->selectAll();
    }

    void addParameter() {
        QSet<QString> used;
        for(int r=0;r<parameters->rowCount();++r)
            used.insert(editor(parameters,r,0)->text().trimmed());
        int n=1;
        while(used.contains("p"+QString::number(n)))++n;
        auto initialValue=field->count()?parameterField(source.parts.at(component->currentData().toInt()).shape,
                                                       field->currentData().toString()):1.;
        parameterRow({"p"+QString::number(n),initialValue,{}});
        focusNew(parameters,0);
    }

    void addBinding() {
        const int id=component->currentData().toInt();
        const auto key=field->currentData().toString();
        const double current=parameterField(source.parts.at(id).shape,key);
        auto expression=decimal(current);
        if(proposal){
            for(const auto& p:proposal->parameters)
                if(p.value==current){expression=p.name;break;}
        }
        bindingRow(id,{key,expression});
        focusNew(links,2);
    }

    Assembly draft() const {
        auto next=source;
        next.parameters.clear();
        for(auto& c:next.parts)c.bindings.clear();
        for(int r=0;r<parameters->rowCount();++r){
            Parameter p;
            p.name=editor(parameters,r,0)->text().trimmed();
            const auto text=editor(parameters,r,1)->text();
            bool number=false;
            const auto value=text.toDouble(&number);
            if(number&&std::isfinite(value))p.value=value;
            else{
                // A leading '=' also lets users keep a numeric formula distinct from an input.
                p.expression=text.startsWith("= ")?text.mid(2):text.startsWith('=')?text.mid(1):text;
                if(p.expression.trimmed().isEmpty())throw std::runtime_error("Enter a value or a formula for each parameter.");
            }
            next.parameters.push_back(p);
        }
        for(int r=0;r<links->rowCount();++r){
            auto& c=next.parts.at(links->item(r,0)->data(Qt::UserRole).toInt());
            const auto text=editor(links,r,2)->text();
            c.bindings.push_back({links->item(r,1)->data(Qt::UserRole).toString(),text.startsWith('=')?text.mid(1).trimmed():text});
        }
        updateParameters(next);
        return next;
    }

    static void resultCell(QTableWidget* table,int r,double value) {
        auto cell=table->item(r,table->columnCount()-2);
        cell->setText(QString::number(value,'g',8));cell->setToolTip(decimal(value)+" mm");
    }

    void preview() {
        delay.stop();proposal.reset();apply->setEnabled(false);
        try{
            auto next=draft();
            auto built=rebuild(next,&initial);
            auto shape=std::make_shared<Geometry>(merged(built));
            std::vector<QColor> colors;
            for(int i=0;i<int(next.parts.size());++i)
                colors.insert(colors.end(),built.world.at(i)->faces,QColor::fromRgb(next.parts[i].rgb));
            view->setGeometryData(shape);
            view->setFaceColors(colors);
            for(int r=0;r<parameters->rowCount();++r)
                resultCell(parameters,r,next.parameters.at(r).value);
            for(int r=0;r<links->rowCount();++r){
                auto& c=next.parts.at(links->item(r,0)->data(Qt::UserRole).toInt());
                resultCell(links,r,parameterField(c.shape,links->item(r,1)->data(Qt::UserRole).toString()));
            }
            auto grams=[](double g){return QLocale(QLocale::English).toString(g,'f',2)+" g";};
            mass->setText(grams(built.mass));
            delta->setText((built.mass>initial.mass?"+":QString{})+grams(built.mass-initial.mass));
            linked->setText(QString::number(links->rowCount()));
            bool changed=next.parameters!=source.parameters;
            for(size_t i=0;i<next.parts.size()&&!changed;++i)
                changed=next.parts[i].bindings!=source.parts[i].bindings;
            if(changed)message("The preview is valid. Apply all changes in one undo step.");
            else if(!component->count())message("This assembly has no supported dimensions. Add a parametric part to link its fields.");
            else if(!links->rowCount())message("Add a parameter, choose a field and click Link. Use the parameter name in the field formula.");
            else message("Edit a value or a formula to update every linked dimension.");
            proposal=std::move(next);apply->setEnabled(changed);
        }catch(const std::exception& e){
            view->setGeometryData({});
            message(QString::fromUtf8(e.what()),true);
        }
    }

    void controls(QVBoxLayout* column,int index) {
        auto named=new QHBoxLayout;
        named->addWidget(label("NAMED PARAMETERS","section"));
        named->addStretch();
        named->addWidget(add);
        column->addLayout(named);
        column->addWidget(parameters,4);
        auto help=label("Enter a value in mm or a formula such as   = shaft_d + 2 * clearance","muted");
        help->setWordWrap(true);
        help->setToolTip("Names are case sensitive. Use A–Z, a–z, digits and _ with no leading digit. Formulas support ( ) + - * /");
        column->addWidget(help);
        auto targets=new QHBoxLayout;
        targets->addWidget(label("LINKED FIELDS","section"));
        targets->addWidget(component,1);
        targets->addWidget(field);
        targets->addWidget(link);
        component->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        component->setMinimumContentsLength(8);
        field->setMinimumWidth(152);
        field->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        field->setMinimumContentsLength(12);
        if(std::any_of(source.parts.begin(),source.parts.end(),[](const auto& c){return !c.shape.cuts.empty()||isProfile(c.shape.kind);})){
            links->setColumnWidth(0,142);
            links->setColumnWidth(1,124);
        }
        column->addLayout(targets);
        column->addWidget(links,5);
        for(const auto& p:source.parameters)parameterRow(p);
        for(int i=0;i<int(source.parts.size());++i){
            const auto& c=source.parts[i];
            if(!parameterFields(c.shape).isEmpty())component->addItem(part(i),i);
            for(const auto& binding:c.bindings)bindingRow(i,binding);
        }
        if(component->findData(index)>=0)component->setCurrentIndex(component->findData(index));
        component->setEnabled(component->count()>0);
        choices();
        connect(component,&QComboBox::currentIndexChanged,this,[this]{choices();});
        connect(add,&QPushButton::clicked,this,[this]{addParameter();});
        connect(link,&QPushButton::clicked,this,[this]{addBinding();});
    }

public:
    ParametersDialog(QWidget* parent,const Assembly& assembly,const Build& model,int index)
        :QDialog(parent),source(assembly),initial(model) {
        setWindowTitle("Design parameters   /   Zerix");
        resize(1152,650);
        auto layout=new QVBoxLayout(this);
        layout->setContentsMargins(18,14,18,14);layout->setSpacing(10);
        auto header=new QHBoxLayout;
        header->addWidget(label("Design parameters","heading"));
        auto title=label(source.title,"muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(title,1);
        auto section=new QComboBox;
        section->addItems({"Full model","Section X","Section Y","Section Z"});
        auto camera=new QComboBox;
        camera->addItems({"Iso","Top","Front","Right","Left","Back","Bottom"});
        auto fit=new QPushButton("Fit view");
        header->addWidget(section);header->addWidget(camera);header->addWidget(fit);
        connect(section,&QComboBox::currentIndexChanged,this,[this](int i){view->setSection(i-1,.5);});
        connect(camera,&QComboBox::textActivated,view,&Viewport::orient);
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        layout->addLayout(header);
        auto body=new QHBoxLayout;body->setSpacing(16);
        auto left=new QVBoxLayout;
        left->setSpacing(8);controls(left,index);
        parameters->setMinimumWidth(524);
        body->addLayout(left,11);
        auto display=new QVBoxLayout;
        view->setDimensions(false);
        display->addWidget(view,1);
        auto stats=new QHBoxLayout;
        auto cell=[&](const QString& name,QLabel* value){
            auto column=new QVBoxLayout;column->setSpacing(0);
            column->addWidget(label(name,"section"));
            column->addWidget(value);stats->addLayout(column,1);
        };
        cell("LINKED FIELDS",linked);cell("TOTAL MASS",mass);cell("MASS CHANGE",delta);
        display->addLayout(stats);body->addLayout(display,10);
        layout->addLayout(body,1);
        auto footer=new QHBoxLayout;
        status->setWordWrap(true);footer->addWidget(status,1);
        auto cancel=new QPushButton("Cancel");
        apply->setObjectName("primary");apply->setEnabled(false);
        footer->addWidget(cancel);footer->addWidget(apply);layout->addLayout(footer);
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{if(proposal)accept();});
        delay.setSingleShot(true);delay.setInterval(260);
        connect(&delay,&QTimer::timeout,this,[this]{preview();});
        delay.start();
    }

    std::optional<Assembly> run() {
        if(exec()!=QDialog::Accepted)return {};
        return std::move(proposal);
    }

    void check(const QString& picture) {
        show();qApp->processEvents();
        auto ensure=[](bool pass){if(!pass)throw std::runtime_error("Unexpected parameter editor state.");};
        preview();ensure(proposal&&!apply->isEnabled()&&link->isEnabled());
        const int count=parameters->rowCount(),bound=links->rowCount();
        add->click();ensure(parameters->rowCount()==count+1&&!apply->isEnabled());
        preview();link->click();ensure(links->rowCount()==bound+1);
        preview();ensure(apply->isEnabled());
        static_cast<QPushButton*>(links->cellWidget(bound,4))->click();
        static_cast<QPushButton*>(parameters->cellWidget(count,3))->click();
        ensure(links->rowCount()==bound&&parameters->rowCount()==count);
        preview();ensure(proposal&&!apply->isEnabled());
        auto diameter=editor(parameters,0,1);
        diameter->setText("= shaft_d + 1");preview();ensure(!proposal&&!apply->isEnabled());
        diameter->setText("-1");preview();ensure(!proposal&&!apply->isEnabled());
        diameter->setText("26");preview();
        ensure(proposal&&proposal->parts.at(0).shape.length==26&&apply->isEnabled());
        auto formula=editor(links,0,2);
        const auto expression=formula->text();
        formula->setText("1/0");ensure(!proposal&&!apply->isEnabled());
        preview();ensure(!proposal);
        formula->setText(expression);preview();ensure(apply->isEnabled());
        parameters->scrollToTop();links->scrollToTop();view->setFocus();
        qApp->processEvents();view->fitAll();
        if(!picture.isEmpty()&&!grab().save(picture))throw std::runtime_error("Cannot save parameter preview.");
        apply->click();
        ensure(result()==QDialog::Accepted&&source.parts.at(0).shape.length==24);
    }
};
}

std::optional<Assembly> parametersDialog(QWidget* parent,const Assembly& current,const Build& model,int index) {
    return ParametersDialog(parent,current,model,index).run();
}

void testParametersDialog(const QString& picture) {
    auto source=parametersDemo();
    auto model=rebuild(source);
    ParametersDialog(nullptr,source,model,0).check(picture);
}
}
