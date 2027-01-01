#include "Commands.h"
#include "branding.h"
#include <QtWidgets>
#include <algorithm>
#include <stdexcept>

namespace zx {
namespace {
QString caption(QString label){
    // In a Qt menu "&Name" marks a mnemonic and "&&" prints one ampersand.
    label=label.section('\t',0,0);
    QString result;
    for(int i=0;i<label.size();++i){
        if(label[i]=='&'){
            if(i+1==label.size()||label[i+1]!='&')continue;
            ++i;
        }
        result+=label[i];
    }
    return result.simplified();
}

struct Command {
    QPointer<QAction> action;
    QString name,path,shortcut;
    bool available() const {return action&&action->isEnabled()&&action->isVisible();}
};

void collect(const QList<QAction*>& actions,const QString& path,QSet<QAction*>& visited,QList<Command>& commands){
    for(auto action:actions){
        if(visited.contains(action)||!action->isVisible()||!action->isEnabled()||action->isSeparator())continue;
        visited.insert(action);
        const auto name=caption(action->text());
        if(auto menu=action->menu()){
            collect(menu->actions(),path.isEmpty()?name:path+"  /  "+name,visited,commands);
        }else if(!name.isEmpty()&&action->shortcut()!=QKeySequence(Qt::Key_F3)){
            commands.append(Command{action,name,path,action->shortcut().toString(QKeySequence::NativeText)});
        }
    }
}

enum { Path=Qt::UserRole+1, Shortcut, Active, Index };
class ResultRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override {return {160,38};}
    void paint(QPainter* p,const QStyleOptionViewItem& opt,const QModelIndex& index) const override {
        const bool dark=art::isDark();
        const bool selected=opt.state&QStyle::State_Selected;
        const QColor accent(dark?"#72c1ff":"#156db5");
        const QColor muted(dark?"#a6b3c2":"#4a6175");
        const auto bounds=opt.rect.adjusted(5,1,-5,-1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if(selected||(opt.state&QStyle::State_MouseOver)){
            p->setBrush(QColor(selected?(dark?"#254669":"#d9ebff"):(dark?"#353b44":"#eaf2f8")));
            p->drawRoundedRect(bounds,4,4);
            if(selected){
                p->setBrush(accent);
                p->drawRoundedRect(QRect(bounds.left(),bounds.top()+6,3,bounds.height()-12),1,1);
            }
        }
        const int y=bounds.center().y();
        const auto icon=index.data(Qt::DecorationRole).value<QIcon>();
        icon.paint(p,QRect(bounds.left()+13,y-9,18,18));
        QFont small=opt.font;small.setPixelSize(11);
        QFont normal=opt.font;normal.setPixelSize(13);normal.setWeight(QFont::Medium);
        const auto name=index.data().toString(),path=index.data(Path).toString(),shortcut=index.data(Shortcut).toString();
        int right=bounds.right()-12;
        if(!shortcut.isEmpty()){
            p->setFont(small);
            const int w=std::min(p->fontMetrics().horizontalAdvance(shortcut)+16,bounds.width()/3);
            QRect key(right-w,y-10,w,21);
            p->setPen(QColor(dark?"#46505c":"#c1d3e2"));
            p->setBrush(QColor(dark?"#20252d":"#f8fbfe"));p->drawRoundedRect(key,4,4);
            p->setPen(QColor(dark?"#ced9e5":"#364d69"));
            p->drawText(key,Qt::AlignCenter,p->fontMetrics().elidedText(shortcut,Qt::ElideRight,w-6));
            right-=w+14;
        }
        if(index.data(Active).toBool()){
            p->setPen(Qt::NoPen);p->setBrush(accent);p->drawEllipse(QPoint(right-4,y),3,3);
            right-=20;
        }
        p->setFont(normal);
        const int left=bounds.left()+43;
        const int tw=std::min(p->fontMetrics().horizontalAdvance(name)+2,std::max(0,right-left-84));
        p->setPen(QColor(dark?"#eef3fa":"#142f48"));
        p->drawText(QRect(left,bounds.y(),tw,bounds.height()),Qt::AlignLeft|Qt::AlignVCenter,
                    p->fontMetrics().elidedText(name,Qt::ElideRight,tw));
        p->setFont(small);p->setPen(selected?QColor(dark?"#bddaff":"#236090"):muted);
        const int remaining=right-left-tw-16;
        if(remaining>0)
            p->drawText(QRect(left+tw+14,bounds.y(),remaining,bounds.height()),Qt::AlignLeft|Qt::AlignVCenter,
                        p->fontMetrics().elidedText(path,Qt::ElideLeft,remaining));
        p->restore();
    }
};

class Finder final : public QDialog {
    QList<Command> commands;
    QLineEdit* query=new QLineEdit;
    QListWidget* results=new QListWidget;
    QLabel* total=new QLabel;
    QLabel* empty=new QLabel("No matching commands. Try a tool name or a menu.");
    int maxRows=9;

    void filter(){
        const auto text=query->text().simplified().toCaseFolded();
        const auto terms=text.split(' ',Qt::SkipEmptyParts);
        QList<std::pair<int,int>> matches;
        for(int i=0;i<commands.size();++i){
            const auto& c=commands[i];
            if(!c.available())continue;
            const auto name=c.name.toCaseFolded();
            const auto group=c.path.toCaseFolded();
            int score=name==text?100:name.startsWith(text)?20:0;
            for(const auto& term:terms){
                if(name.startsWith(term))score+=10;
                else if(name.contains(term))score+=6;
                else if(group.contains(term)||c.shortcut.contains(term,Qt::CaseInsensitive))score+=1;
                else {score=-1;break;}
            }
            if(score>=0)matches.emplaceBack(-score,i);
        }
        std::sort(matches.begin(),matches.end());
        results->clear();
        for(const auto& [score,i]:matches){
            const auto& c=commands[i];
            const auto icon=c.action->icon();
            auto item=new QListWidgetItem(icon.isNull()?art::icon("command"):icon,c.name,results);
            item->setData(Path,c.path);item->setData(Shortcut,c.shortcut);item->setData(Index,i);
            item->setData(Active,c.action->isChecked());
            item->setData(Qt::AccessibleTextRole,c.name+", "+c.path+" "+c.shortcut);
            item->setToolTip(c.action->toolTip());
        }
        int n=results->count();
        total->setText(QString::number(n)+(n==1?" command":" commands"));
        results->setVisible(n>0);empty->setVisible(n==0);
        if(n){
            results->setFixedHeight(std::min(maxRows,n)*38);
            results->setCurrentRow(0);results->scrollToTop();
        }
        adjustSize();
    }
    void run(QListWidgetItem* item){
        if(!item)return;
        const auto& c=commands.at(item->data(Index).toInt());
        if(c.available()){choice=c.action;accept();}
    }
    bool eventFilter(QObject* obj,QEvent* event) override {
        if(obj==query&&event->type()==QEvent::KeyPress){
            const auto key=static_cast<QKeyEvent*>(event)->key();
            if(key==Qt::Key_Enter||key==Qt::Key_Return){run(results->currentItem());return true;}
            if(key==Qt::Key_Escape){reject();return true;}
            if(key==Qt::Key_Down||key==Qt::Key_Up||key==Qt::Key_PageUp||key==Qt::Key_PageDown){
                const int count=results->count();
                const int step=(key==Qt::Key_Down||key==Qt::Key_Up)?1:maxRows;
                const int direction=(key==Qt::Key_Down||key==Qt::Key_PageDown)?1:-1;
                if(count)results->setCurrentRow(std::clamp(results->currentRow()+direction*step,0,count-1));
                return true;
            }
        }
        return QDialog::eventFilter(obj,event);
    }
public:
    QPointer<QAction> choice;
    Finder(QMainWindow* host,const QString& initial):QDialog(host,Qt::Dialog|Qt::FramelessWindowHint){
        setProperty("studioDark",true);setWindowTitle("Find command");setObjectName("finder");
        QSet<QAction*> visited;
        collect(host->menuBar()->actions(),{},visited,commands);
        const auto screen=host->screen()->availableGeometry();
        setFixedWidth(std::min(630,screen.width()-20));
        maxRows=std::clamp((screen.height()-150)/38,1,9);
        auto layout=new QVBoxLayout(this);layout->setContentsMargins(1,1,1,1);layout->setSpacing(0);
        auto head=new QWidget;head->setObjectName("searchField");
        auto search=new QHBoxLayout(head);search->setContentsMargins(17,7,15,7);search->setSpacing(10);
        auto glyph=new QLabel;glyph->setPixmap(art::icon("search").pixmap(21,21));
        auto esc=new QLabel("Esc");esc->setObjectName("keycap");
        query->setPlaceholderText("Search commands, menus or shortcuts");
        query->setAccessibleName("Find command");query->setMaxLength(160);
        query->setText(initial);query->installEventFilter(this);
        search->addWidget(glyph);search->addWidget(query,1);search->addWidget(esc);
        layout->addWidget(head);
        results->setItemDelegate(new ResultRow(results));
        results->setFocusPolicy(Qt::NoFocus);results->setMouseTracking(true);
        results->setFrameShape(QFrame::NoFrame);results->setUniformItemSizes(true);
        results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        results->setTextElideMode(Qt::ElideRight);
        layout->addSpacing(5);layout->addWidget(results);
        empty->setAlignment(Qt::AlignCenter);empty->setFixedHeight(72);
        layout->addWidget(empty);layout->addSpacing(5);
        auto foot=new QWidget;foot->setObjectName("commandFooter");
        auto status=new QHBoxLayout(foot);status->setContentsMargins(16,8,16,8);
        status->addWidget(total,1);status->addWidget(new QLabel("↑  ↓   Navigate       Enter   Run"));
        layout->addWidget(foot);
        const bool dark=art::isDark();
        setStyleSheet(QString(R"(
            QDialog#finder{background:%1;border:1px solid %2;}
            QWidget#searchField{background:%3;border-bottom:1px solid %2;}
            QWidget#commandFooter{background:%3;border-top:1px solid %2;}
            QLabel{color:%4;font-size:12px;background:transparent;padding:0px;}
            QLabel#keycap{border:1px solid %2;border-radius:4px;padding:2px 6px;font-size:11px;}
            QLineEdit,QLineEdit:focus{font-size:16px;color:%5;background:transparent;border:0px;padding:4px;min-height:28px;}
            QListWidget{border:0px;background:%1;padding:0px;}
        )").arg(dark?"#252930":"#ffffff",dark?"#465363":"#bdcddd",dark?"#1e2127":"#f4f8fb",
                dark?"#adb9c7":"#49657d",dark?"#f1f6ff":"#152d41"));
        connect(query,&QLineEdit::textChanged,this,[this]{filter();});
        connect(results,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){run(item);});
        filter();query->setFocus();query->selectAll();
        const auto center=host->mapToGlobal(host->rect().center());
        move(std::clamp(center.x()-width()/2,screen.left(),screen.right()-width()+1),
             std::clamp(center.y()-195,screen.top(),std::max(screen.top(),screen.bottom()-maxRows*38-110)));
    }
};
}

void findCommand(QMainWindow* host,QString initial,QString screenshot){
    QPointer<QAction> selected;
    {
        Finder finder(host,initial);
        bool saved=false;
        if(!screenshot.isEmpty()){
            QTimer::singleShot(80,&finder,[&]{saved=finder.grab().save(screenshot);finder.reject();});
        }
        if(finder.exec()==QDialog::Accepted&&screenshot.isEmpty())selected=finder.choice;
        if(!screenshot.isEmpty()&&!saved)throw std::runtime_error("Cannot save command palette image.");
    }
    // A command can replace the document, close the host, or launch another modal.
    if(selected&&selected->isEnabled()&&selected->isVisible())selected->trigger();
}

void testCommands(){
    QMainWindow host;
    auto menu=host.menuBar()->addMenu("&Analysis")->addMenu("Parts && fixtures");
    menu->addAction("Unavailable")->setEnabled(false);
    menu->addAction("Hidden")->setVisible(false);
    menu->addAction("Other tool");
    menu->addAction("Probe angle");
    auto target=menu->addAction("Probe bore");
    bool ran=false,ok=false;
    QObject::connect(target,&QAction::triggered,&host,[&]{ran=QApplication::activeModalWidget()==nullptr;});
    QTimer::singleShot(0,&host,[&]{
        auto dialog=QApplication::activeModalWidget();
        if(!dialog){if(auto prompt=host.findChild<QDialog*>())prompt->reject();return;}
        auto input=dialog->findChild<QLineEdit*>();
        auto list=dialog->findChild<QListWidget*>();
        if(!input||!list||list->count()!=3){dialog->close();return;}
        input->setText("Analysis fixtures probe");
        ok=list->count()==2&&list->currentRow()==0&&list->item(0)->data(Path).toString()=="Analysis  /  Parts & fixtures";
        for(int code:{Qt::Key_Down,Qt::Key_Up,Qt::Key_Down,Qt::Key_Return}){
            QKeyEvent event(QEvent::KeyPress,code,Qt::NoModifier);
            QApplication::sendEvent(input,&event);
        }
        if(dialog->isVisible())dialog->close();
    });
    findCommand(&host);
    if(!ok||!ran)throw std::runtime_error("Command search or dispatch failed.");
}
}
