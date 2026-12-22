#include "PatternDialog.h"
#include "Viewport.h"
#include "adapters/Pattern.h"
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
QLabel* label(const QString& text,const QString& role) {
    auto l=new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(role);
    return l;
}

class PatternDialog final : public QDialog {
    const Assembly& source;
    const Build& initial;
    const int seed;
    QTabWidget* modes=new QTabWidget;
    QSpinBox *columns=new QSpinBox,*rows=new QSpinBox,*instances=new QSpinBox;
    QDoubleSpinBox *dx=new QDoubleSpinBox,*dy=new QDoubleSpinBox,*dz=new QDoubleSpinBox,
                   *cx=new QDoubleSpinBox,*cy=new QDoubleSpinBox,*angle=new QDoubleSpinBox;
    QCheckBox *circle=new QCheckBox("Space evenly over 360°"),
              *children=new QCheckBox;
    Viewport* view=new Viewport;
    QPushButton* commit=new QPushButton("Apply pattern");
    QLabel *added=label("","stat"),*total=label("","stat"),*mass=label("","stat"),
           *spacing=label("","muted"),
           *status=label("","note");
    QTimer delay;
    std::optional<Assembly> proposal;

    void queue() {
        proposal.reset();
        commit->setEnabled(false);
        delay.start();
    }

    void options() {
        auto setup=[this](const QString& name){
            auto tab=new QWidget;
            modes->addTab(tab,name);
            auto form=new QFormLayout(tab);
            form->setContentsMargins(14,14,14,14);form->setVerticalSpacing(9);
            form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            return form;
        };
        auto grid=setup("Grid"),ring=setup("Circular");
        for(auto box:{columns,rows,instances}){
            box->setRange(box==instances?2:1,96);
            connect(box,&QSpinBox::valueChanged,this,[this]{queue();});
        }
        auto& body=*initial.world.at(seed);
        columns->setValue(2);rows->setValue(1);
        for(auto box:{dx,dy,dz,cx,cy,angle}){
            const auto limit=box==angle?360.:1.e6;
            box->setDecimals(4);box->setRange(-limit,limit);
            box->setSuffix(box==angle?" °":" mm");
            connect(box,&QDoubleSpinBox::valueChanged,this,[this]{queue();});
        }
        dx->setValue(std::ceil(body.high.x-body.low.x)+5);
        dy->setValue(std::ceil(body.high.y-body.low.y)+5);
        grid->addRow("Columns",columns);
        grid->addRow("X per column",dx);
        grid->addRow("Z per column",dz);
        grid->addRow("Rows",rows);
        grid->addRow("Y per row",dy);
        auto gridHint=label("Steps follow the world axes. Use one column or one row for a line.","muted");
        gridHint->setWordWrap(true);grid->addRow(gridHint);

        int n=6;
        const int parent=source.parts[seed].parent;
        if(parent>=0) {
            const auto origin=initial.poses.at(parent).origin;
            cx->setValue(origin.x);cy->setValue(origin.y);
            const auto& base=source.parts[parent].shape;
            if(base.kind==Kind::Flange)n=base.count;
        }
        instances->setValue(n);
        ring->addRow("Instances",instances);
        ring->addRow("Center X",cx);ring->addRow("Center Y",cy);
        ring->addRow(circle);
        ring->addRow("Angle per step",angle);
        auto axisHint=label("Each copy turns about the world Z axis through this center.","muted");
        axisHint->setWordWrap(true);ring->addRow(axisHint);
        auto updateAngle=[this]{
            angle->setEnabled(!circle->isChecked());
            if(circle->isChecked())angle->setValue(360./instances->value());
            queue();
        };
        connect(circle,&QCheckBox::toggled,this,updateAngle);
        connect(instances,&QSpinBox::valueChanged,this,updateAngle);
        circle->setChecked(true);

        int descendants=0;
        for(int i=seed+1;i<int(source.parts.size());++i){
            int p=source.parts[i].parent;
            while(p>seed)p=source.parts[p].parent;
            if(p==seed)++descendants;
        }
        children->setText(QString("Include attached parts (%1)").arg(descendants));
        children->setEnabled(descendants>0);
        children->setChecked(descendants>0);
        connect(children,&QCheckBox::toggled,this,[this]{queue();});
        connect(modes,&QTabWidget::currentChanged,this,[this]{queue();});
    }

    Pattern spec() const {
        Pattern p;
        p.circular=modes->currentIndex()==1;
        p.children=children->isChecked();
        if(p.circular){
            p.columns=instances->value();
            p.cx=cx->value();p.cy=cy->value();
            // The displayed value is rounded for reading, not for construction.
            p.angle=circle->isChecked()?360./p.columns:angle->value();
        }else{
            p.columns=columns->value();p.rows=rows->value();
            p.dx=dx->value();p.dy=dy->value();p.dz=dz->value();
        }
        return p;
    }

    QString spacingText(const Pattern& p) const {
        auto mm=[](double n){return QString::number(n,'f',3)+" mm";};
        if(p.circular){
            const auto o=initial.poses.at(seed).origin;
            const auto radius=std::hypot(o.x-p.cx,o.y-p.cy);
            const auto chord=2*radius*std::abs(std::sin(p.angle*std::numbers::pi/360.));
            return "Source radius    "+mm(radius)+"\nChord length     "+mm(chord);
        }
        return "Column pitch    "+(p.columns>1?mm(std::hypot(p.dx,p.dz)):QString("—"))+
               "\nRow pitch          "+(p.rows>1?mm(std::abs(p.dy)):QString("—"));
    }

    void preview() {
        delay.stop();
        proposal.reset();commit->setEnabled(false);
        try{
            const auto p=spec();
            auto next=patterned(source,seed,p,initial);
            auto built=rebuild(next,&initial);
            auto shape=std::make_shared<Geometry>(merged(built));
            std::vector<QColor> colors;
            int first=1;
            for(int i=0;i<int(next.parts.size());++i){
                auto faces=built.world.at(i)->faces;
                if(i<seed)first+=faces;
                colors.insert(colors.end(),faces,QColor::fromRgb(next.parts[i].rgb));
            }
            view->setGeometryData(shape);
            view->setFaceColors(colors);
            view->setHighlight(first,first+built.world[seed]->faces-1);
            spacing->setText(spacingText(p));
            added->setText(QString("+%1").arg(next.parts.size()-source.parts.size()));
            total->setText(QString("%1 / 96").arg(next.parts.size()));
            mass->setText(QLocale(QLocale::English).toString(built.mass,'f',2)+" g");
            status->setObjectName("note");
            status->setText("Copies can be edited separately. Run Scan all after applying to check for interference.");
            proposal=std::move(next);commit->setEnabled(true);
        }catch(const std::exception& e){
            view->setGeometryData({});
            spacing->clear();
            for(auto item:{added,total,mass})item->setText("—");
            status->setObjectName("error");status->setText(QString::fromUtf8(e.what()));
        }
        status->style()->unpolish(status);status->style()->polish(status);
    }

public:
    PatternDialog(QWidget* parent,const Assembly& assembly,const Build& model,int index)
        :QDialog(parent),source(assembly),initial(model),seed(index) {
        setWindowTitle("Component pattern   /   Zerix");
        resize(1024,654);
        auto box=new QVBoxLayout(this);
        box->setContentsMargins(18,14,18,14);box->setSpacing(10);
        auto header=new QHBoxLayout;
        header->addWidget(label("Component pattern","heading"));
        auto title=label(source.title,"muted");
        title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        header->addWidget(title,1);
        auto camera=new QComboBox;
        camera->addItems({"Iso","Top","Front","Right","Left","Back","Bottom"});
        auto fit=new QPushButton("Fit view");
        header->addWidget(camera);header->addWidget(fit);box->addLayout(header);
        connect(camera,&QComboBox::textActivated,view,&Viewport::orient);
        connect(fit,&QPushButton::clicked,view,&Viewport::fitAll);
        auto body=new QHBoxLayout;body->setSpacing(16);
        box->addLayout(body,1);
        auto controls=new QVBoxLayout;
        auto side=new QWidget;
        side->setLayout(controls);side->setFixedWidth(302);
        controls->setContentsMargins(0,0,0,0);controls->setSpacing(9);
        controls->addWidget(label("SOURCE COMPONENT","section"));
        auto part=label(QString("%1    ").arg(seed+1,2,10,QChar('0'))+source.parts.at(seed).name,"stat");
        part->setToolTip(part->text());
        part->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        controls->addWidget(part);
        controls->addWidget(children);
        auto counts=label("All counts include the original.","muted");
        controls->addWidget(counts);
        delay.setSingleShot(true);delay.setInterval(140);
        connect(&delay,&QTimer::timeout,this,[this]{preview();});
        modes->setStyleSheet("QTabWidget::pane{background:white;border:1px solid #c5d4df;border-radius:4px;}"
            "QTabBar::tab{min-width:121px;padding:8px 12px;color:#23455a;background:#e1eaf1;}"
            "QTabBar::tab:selected{color:white;background:#176985;}");
        options();
        controls->addWidget(modes,1);
        controls->addWidget(label("PATTERN SPACING","section"));
        spacing->setMinimumHeight(spacing->fontMetrics().lineSpacing()*2);
        controls->addWidget(spacing);
        body->addWidget(side);
        auto display=new QVBoxLayout;
        view->setDimensions(false);
        display->addWidget(view,1);
        auto stats=new QHBoxLayout;
        auto cell=[&](const QString& caption,QLabel* value){
            auto column=new QVBoxLayout;column->setSpacing(0);
            column->addWidget(label(caption,"section"));
            column->addWidget(value);stats->addLayout(column,1);
        };
        cell("ADDED PARTS",added);cell("ASSEMBLY PARTS",total);cell("TOTAL MASS",mass);
        display->addLayout(stats);body->addLayout(display,1);
        auto bottom=new QHBoxLayout;
        status->setWordWrap(true);bottom->addWidget(status,1);
        auto cancel=new QPushButton("Cancel");
        commit->setObjectName("primary");commit->setEnabled(false);
        bottom->addWidget(cancel);bottom->addWidget(commit);box->addLayout(bottom);
        for(auto button:findChildren<QPushButton*>())button->setAutoDefault(false);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(commit,&QPushButton::clicked,this,[this]{if(proposal)accept();});
        delay.start(0);
    }

    std::optional<Assembly> run() {
        if(exec()!=QDialog::Accepted)return {};
        return std::move(proposal);
    }

    void check(const QString& picture){
        show();qApp->processEvents();
        auto verify=[&](int size){
            preview();
            const int actual=proposal?int(proposal->parts.size()):0;
            if(actual!=size||commit->isEnabled()!=(size>0))
                throw std::runtime_error("Unexpected pattern preview or acceptance state.");
        };
        rows->setValue(2);verify(11);
        columns->setValue(96);verify(0);
        modes->setCurrentIndex(1);verify(15);
        circle->setChecked(false);angle->setValue(180);verify(0);
        angle->setValue(-60);verify(15);
        circle->setChecked(true);
        children->setChecked(false);verify(10);
        children->setChecked(true);verify(15);
        qApp->processEvents();view->fitAll();
        if(!picture.isEmpty()&&!grab().save(picture))throw std::runtime_error("Cannot save the pattern preview.");
        commit->click();
        if(result()!=QDialog::Accepted||source.parts.size()!=5)
            throw std::runtime_error("Unexpected pattern result.");
    }
};
}

std::optional<Assembly> patternDialog(QWidget* parent,const Assembly& current,const Build& model,int index){
    return PatternDialog(parent,current,model,index).run();
}

void testPatternDialog(const QString& picture){
    // One bolt and its nut are the source for a complete six-hole coupling.
    auto source=flangeDemo();
    source.parts.resize(5);
    auto& nut=source.parts[4];
    nut.parent=3;nut.mate=0;nut.offset.z-=source.parts[3].offset.z;
    auto model=rebuild(source);
    PatternDialog(nullptr,source,model,3).check(picture);
}
}
