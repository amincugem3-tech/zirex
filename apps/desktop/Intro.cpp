#include "Intro.h"
#include "AssemblyWindow.h"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <exception>
#include <memory>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif QT_VERSION >= QT_VERSION_CHECK(6,12,0)
#include <QAccessibilityHints>
#endif

namespace zx {
bool reducedMotion(){
#ifdef Q_OS_WIN
    BOOL enabled=TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0)&&!enabled;
#elif QT_VERSION >= QT_VERSION_CHECK(6,12,0)
    return QGuiApplication::styleHints()->accessibility()->motionPreference()==Qt::MotionPreference::ReducedMotion;
#else
    return false;
#endif
}

namespace {
constexpr int frameCount=150,fps=30,durationMs=frameCount*1000/fps;
static_assert(durationMs==5000);
constexpr auto preference="startup/showIntro";
const QSize movieDimensions(1280,720);
QString introPath(){return QCoreApplication::applicationDirPath()+"/assets/zerix-intro";}

// Independently decodable frames allow a slow display to drop frames without
// moving the end time or retaining hundreds of megabytes of decoded pixels.
class Clip {
    QFile movie;
    std::array<int,frameCount+1> offsets{};
public:
    bool index(const QJsonObject& info,qint64 bytes){
        const auto entries=info.value("offsets").toArray();
        if(info.value("fps").toInt()!=fps||info.value("width").toInt()!=movieDimensions.width()||
           info.value("height").toInt()!=movieDimensions.height()||entries.size()!=frameCount+1||
           bytes<=0||bytes>64*1024*1024)return false;
        for(int i=0;i<=frameCount;++i){
            const int pos=entries.at(i).toInt(-1);
            if(i==0?pos!=0:(pos<=offsets[i-1]||pos-offsets[i-1]>2*1024*1024))return false;
            offsets[i]=pos;
        }
        return offsets.back()==bytes;
    }
    bool open(const QString& base){
        QFile info(base+".json");
        if(!info.open(QIODevice::ReadOnly)||info.size()>16*1024)return false;
        movie.setFileName(base+".mjpg");
        return movie.open(QIODevice::ReadOnly)&&
               index(QJsonDocument::fromJson(info.readAll()).object(),movie.size());
    }
    QImage read(int i){
        if(i<0||i>=frameCount||!movie.seek(offsets[i]))return {};
        const int length=offsets[i+1]-offsets[i];
        QByteArray bytes=movie.read(length);
        if(bytes.size()!=length||!bytes.startsWith("\xff\xd8")||!bytes.endsWith("\xff\xd9"))return {};
        QBuffer source(&bytes);
        if(!source.open(QIODevice::ReadOnly))return {};
        QImageReader reader(&source,"JPEG");
        if(reader.size()!=movieDimensions)return {};
        return reader.read();
    }
};

class Intro final:public QDialog {
    enum class Phase {Replay,Assembly,Viewport,Ready};
    Clip clip;
    QImage image;
    QTimer tick;
    QElapsedTimer clock;
    QEventLoop* handoffLoop=nullptr;
    Phase phase=Phase::Replay;
    bool skipped=false,waiting=false;
    int position=0;
    void reject()override{
        if(!handoffLoop){QDialog::reject();return;}
        skipped=true;
        tick.start(0);
    }
    void advance(){
        const auto elapsed=clock.elapsed();
        if(skipped||elapsed>=durationMs){
            if(!handoffLoop){accept();return;}
            if(phase==Phase::Ready){
                handoffLoop->exit(skipped?Rejected:Accepted);
                return;
            }
            // A slow machine or early skip should never block the UI on
            // geometry. Stop the film and show just the active task.
            waiting=true;
            update();
            tick.start(33);
            return;
        }
        const int next=int(elapsed*fps/1000);
        if(next!=position){
            if(!seek(next)){reject();return;}
            update();
        }
        const int due=((position+1)*1000+fps-1)/fps;
        tick.start(std::max(1,due-int(clock.elapsed())));
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const int h=height(),w=width();
        QFont cue=font();
        cue.setPixelSize(std::clamp(h/41,10,14));
        cue.setWeight(QFont::Medium);
        p.setFont(cue);
        auto label=phase==Phase::Assembly?"Preparing design tools":
                   phase==Phase::Viewport?"Preparing 3D view":"Workspace ready";
        const QColor accent("#76d8de");
        if(waiting){
            p.fillRect(rect(),QColor("#0c1925"));
            const int d=std::max(16,h/15);
            const QRectF ring((w-d)*.5,h*.45-d*.5,d,d);
            p.setPen(QPen(QColor("#21394a"),2));
            p.drawEllipse(ring);
            p.setPen(QPen(accent,2,Qt::SolidLine,Qt::RoundCap));
            p.drawArc(ring,-int(clock.elapsed()%900)*360*16/900,105*16);
            p.drawText(QRect(0,h/2,w,h/12),Qt::AlignCenter,label);
            return;
        }
        p.drawImage(rect(),image);
        p.setOpacity(std::clamp((frameCount-1-position)/5.,0.,1.));
        QLinearGradient shade(0,.91*h,0,h);
        shade.setColorAt(0,Qt::transparent);shade.setColorAt(1,QColor(3,14,22,148));
        p.fillRect(rect(),shade);
        p.setPen(QColor(231,245,248,213));
        p.drawText(QRect(0,h-h/11,w-w/42,h/11),Qt::AlignVCenter|Qt::AlignRight,"Esc   /   Skip");
        if(phase!=Phase::Replay){
            const int size=cue.pixelSize();
            const QPointF center(w/42+size*.5,h-h/22.);
            p.drawText(QRect(w/42+size*2,h-h/11,w/2,h/11),Qt::AlignVCenter|Qt::AlignLeft,label);
            p.setPen(QPen(accent,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(phase==Phase::Ready){
                const QPointF check[]={center+QPointF(-.4,.02)*size,center+QPointF(-.1,.3)*size,
                                       center+QPointF(.45,-.32)*size};
                p.drawPolyline(check,3);
            }else{
                p.drawArc(QRectF(center.x()-size*.4,center.y()-size*.4,size*.8,size*.8),
                          -int(clock.elapsed()%900)*360*16/900,225*16);
            }
        }
        p.fillRect(0,h-2,w,2,QColor(173,219,224,40));
        p.fillRect(0,h-2,w*(position+1)/frameCount,2,accent);
    }
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Escape||e->key()==Qt::Key_Space||e->key()==Qt::Key_Return)reject();
        else QDialog::keyPressEvent(e);
    }
    void mousePressEvent(QMouseEvent*)override{reject();}
public:
    explicit Intro(QWidget* parent=nullptr):QDialog(parent,Qt::Dialog|Qt::FramelessWindowHint){
        setWindowTitle("Zerix");
        setWindowIcon(QIcon(QCoreApplication::applicationDirPath()+"/assets/zerix.png"));
        setAccessibleName("Zerix introduction. Press Escape or Space to skip.");
        setAttribute(Qt::WA_QuitOnClose,false);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setCursor(Qt::PointingHandCursor);
        tick.setSingleShot(true);
        tick.setTimerType(Qt::PreciseTimer);
        connect(&tick,&QTimer::timeout,this,[this]{advance();});
    }
    bool seek(int index){
        auto next=clip.read(index);
        if(next.size()!=movieDimensions)return false;
        image=std::move(next);position=index;return true;
    }
    bool load(const QString& base=introPath()){
        // Fail before mapping the dialog if the install lacks its movie or
        // JPEG plugin. A broken or partial install must not block editing.
        if(!clip.open(base)||!seek(0))return false;
        auto target=parentWidget()?parentWidget()->screen():QGuiApplication::screenAt(QCursor::pos());
        if(!target)target=screen();
        const QRect area=target->availableGeometry();
        const int unit=std::max(1,std::min({55,(area.width()-24)/16,(area.height()-24)/9}));
        setFixedSize(16*unit,9*unit);
        move(area.center()-rect().center());
        return true;
    }
    int play(){
        clock.start();
        tick.start(0);
        const int result=exec();
        tick.stop();
        return result;
    }
    // Keep the splash responsive during both jobs. Exceptions must not
    // escape a Qt callback, so deliver them on the normal main() stack.
    bool playUntilHandoff(const std::function<bool()>& build,
                          const std::function<QMainWindow*(const QRect&)>& prepare,
                          std::unique_ptr<QMainWindow>& editor){
        QEventLoop loop;
        handoffLoop=&loop;
        phase=Phase::Assembly;
        std::exception_ptr failure;
        QTimer poll;
        connect(&poll,&QTimer::timeout,&loop,[&]{
            try{
                if(phase==Phase::Assembly){
                    if(!build())return;
                    phase=Phase::Viewport;
                }
                editor.reset(prepare(screen()->availableGeometry()));
                if(!editor)return;
                poll.stop();
                phase=Phase::Ready;
                update();
                if(waiting)tick.start(0);
            }catch(...){
                failure=std::current_exception();
                loop.exit(Rejected);
            }
        });
        clock.start();
        show();
        tick.start(0);
        poll.start(16);
        const bool completed=loop.exec()==Accepted;
        poll.stop();
        tick.stop();
        handoffLoop=nullptr;
        if(failure)std::rethrow_exception(failure);
        if(!editor)throw std::runtime_error("Zerix startup interrupted.");
        return completed;
    }
    bool preparing()const{return handoffLoop&&phase!=Phase::Ready;}
    QImage still(){
        // If a slow machine needed a load-only view, dissolve that view
        // instead of flashing the movie back onto the screen.
        return waiting?grab().toImage():image;
    }
    int current()const{return position;}
};

// Paint one cached frame over the real editor, avoiding native window
// opacity and per-frame desktop captures. Input already reaches the editor.
class Dissolve final:public QWidget{
    QImage still;
    QRect film;
    QVariantAnimation fade;
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setOpacity(fade.currentValue().toReal());
        p.setClipRegion(QRegion(rect()).subtracted(QRegion(film)));
        p.fillRect(rect(),QColor("#0c1925"));
        p.setClipping(false);
        p.drawImage(film,still);
    }
public:
    Dissolve(QWidget* owner,Intro& player):QWidget(owner),still(player.still()){
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(owner->rect());
        film=QRect(owner->mapFromGlobal(player.mapToGlobal(QPoint())),player.size());
        fade.setDuration(185);
        fade.setStartValue(1.);
        fade.setEndValue(0.);
        fade.setEasingCurve(QEasingCurve::InOutCubic);
        connect(&fade,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(&fade,&QVariantAnimation::finished,this,[this]{hide();deleteLater();});
    }
    void reveal(const Intro& player){
        auto owner=parentWidget();
        show();raise();
        owner->show();
        setGeometry(owner->rect());
        film.moveTopLeft(owner->mapFromGlobal(player.mapToGlobal(QPoint())));
        repaint();
        fade.start();
    }
};
}

bool startupIntroEnabled(){
    return QSettings().value(preference,true).toBool()&&!reducedMotion();
}

QMainWindow* playStartupIntro(const std::function<bool()>& build,
                              const std::function<QMainWindow*(const QRect&)>& prepare){
    Intro player;
    if(!player.load())return nullptr;
    std::unique_ptr<QMainWindow> window;
    if(!player.playUntilHandoff(build,prepare,window))return window.release();
    auto layer=new Dissolve(window.get(),player);
    layer->reveal(player);
    player.hide();
    return window.release();
}

void addIntroActions(QMenu* help,QWidget* owner){
    help->addSeparator();
    auto replay=help->addAction("Replay intro");
    auto automatic=help->addAction("Show intro at startup");
    automatic->setCheckable(true);
    // Refresh on opening the menu in case another editor changed the setting.
    QObject::connect(help,&QMenu::aboutToShow,automatic,[automatic]{
        automatic->setChecked(QSettings().value(preference,true).toBool());
    });
    QObject::connect(automatic,&QAction::triggered,automatic,[](bool enabled){
        QSettings().setValue(preference,enabled);
    });
    QObject::connect(replay,&QAction::triggered,owner,[owner]{
        Intro player(owner);
        if(player.load())player.play();
        else QMessageBox::information(owner,"Zerix","The startup movie is unavailable. Extract the full Zerix package to restore it.");
    });
}

void testIntro(const QString& picture){
    auto require=[](bool pass,const char* why){if(!pass)throw std::runtime_error(why);};
    Intro player;
    require(player.load(),"Cannot load the installed movie, frame index or Qt JPEG plugin.");
    if(!picture.isEmpty()){
        require(player.seek(frameCount-9)&&player.grab().save(picture),"Cannot export the intro preview.");
        return;
    }
    for(int i=1;i<frameCount;++i)require(player.seek(i),"Corrupt intro frame.");
    require(player.seek(0),"Cannot rewind the startup clip.");
    QElapsedTimer elapsed;elapsed.start();
    require(player.play()==QDialog::Accepted&&elapsed.elapsed()>=durationMs&&player.current()>0,
            "The startup movie did not complete.");
    for(int key:{int(Qt::Key_Escape),int(Qt::Key_Space)}){
        require(player.seek(0),"Cannot replay the startup clip.");
        QTimer::singleShot(20,&player,[&player,key]{
            QKeyEvent press(QEvent::KeyPress,key,Qt::NoModifier);
            QCoreApplication::sendEvent(&player,&press);
        });
        require(player.play()==QDialog::Rejected,"Unable to skip the startup clip.");
    }
    QTimer::singleShot(20,&player,[&player]{
        QMouseEvent press(QEvent::MouseButtonPress,QPointF(8,8),QPointF(8,8),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(&player,&press);
    });
    require(player.play()==QDialog::Rejected,"Pointer skip failed.");
    QMainWindow editor;
    editor.resize(player.size());
    QPointer<Dissolve> layer=new Dissolve(&editor,player);
    require(layer->testAttribute(Qt::WA_TransparentForMouseEvents),"Transition captures editor input.");
    layer->reveal(player);
    QEventLoop reveal;
    QObject::connect(layer,&QObject::destroyed,&reveal,&QEventLoop::quit);
    QTimer::singleShot(1500,&reveal,&QEventLoop::quit);
    reveal.exec();
    require(!layer&&editor.isVisible(),"Transition did not release the editor.");
    Intro absent;
    require(!absent.load(introPath()+".missing")&&!absent.isVisible(),"Missing intro should bypass playback.");
    QFile file(introPath()+".json");
    require(file.open(QIODevice::ReadOnly),"Missing frame index.");
    auto invalid=QJsonDocument::fromJson(file.readAll()).object();
    auto offsets=invalid.value("offsets").toArray();
    offsets[1]=0;invalid["offsets"]=offsets;
    require(!Clip().index(invalid,offsets.last().toInt()),"Invalid frame boundaries must be rejected.");
    bool caught=false;
    try{
        std::unique_ptr<QMainWindow> unexpected(playStartupIntro(
            []()->bool{throw std::runtime_error("startup failure fixture");},
            [](const QRect&)->QMainWindow*{return nullptr;}));
    }catch(const std::runtime_error& error){
        caught=QString::fromUtf8(error.what())=="startup failure fixture";
    }
    require(caught,"Failed preparation did not return control to the caller.");

    // Exercise the real workspace preparation and the startup event loop as well
    // as the replay dialog, without reading or changing the user's settings.
    for(bool skip:{false,true}){
        // Observe actual construction, not a deadline or an assumed CPU speed.
        struct Watch final : QObject {
            QPointer<Intro> splash;
            QPointer<QMainWindow> prepared;
            bool eventFilter(QObject* object,QEvent* event)override{
                if(event->type()==QEvent::Show){
                    if(auto intro=dynamic_cast<Intro*>(object))splash=intro;
                }
                if(event->type()==QEvent::WindowTitleChange&&splash&&splash->preparing()){
                    auto editor=dynamic_cast<QMainWindow*>(object);
                    if(editor&&!editor->isVisible()&&editor->windowTitle().startsWith("Untitled assembly"))
                        prepared=editor;
                }
                return false;
            }
        } watch;
        qApp->installEventFilter(&watch);
        if(skip)QTimer::singleShot(0,&watch,[&]{
            if(watch.splash){
                QKeyEvent press(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
                QCoreApplication::sendEvent(watch.splash,&press);
            }
        });
        std::unique_ptr<QMainWindow> window(startupAssemblyWindow());
        qApp->removeEventFilter(&watch);
        require(window&&window.get()==watch.prepared.data(),"Editor was not prepared during the intro.");
        require(window->isVisible()!=skip,"Unexpected startup handoff.");
        if(skip)window->show();
        QApplication::processEvents();
        require(window->isVisible()&&window->windowTitle().startsWith("Untitled assembly"),
                "Startup did not open an empty workspace.");
    }
}
}
