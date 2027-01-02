#include "branding.h"
#include <QDialog>
#include <QFontDatabase>
#include <QEvent>
#include <QIconEngine>
#include <QMainWindow>
#include <QProxyStyle>
#include <QStyleOption>
#include <cmath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace art {
namespace {
bool graphite = true;

// Draw in device-independent coordinates. Icons remain sharp at noninteger
// Windows scale factors, including when the window moves between displays.
class Glyph final : public QIconEngine {
    QString keyName;
public:
    explicit Glyph(const QString& key):keyName(key){}
    QIconEngine* clone() const override {return new Glyph(keyName);}
    QPixmap pixmap(const QSize& size,QIcon::Mode mode,QIcon::State state) override {
        QPixmap out(size);
        out.fill(Qt::transparent);
        QPainter painter(&out);
        paint(&painter,QRect(QPoint(),size),mode,state);
        return out;
    }
    QPixmap scaledPixmap(const QSize& size,QIcon::Mode mode,QIcon::State state,qreal scale) override {
#if QT_VERSION >= QT_VERSION_CHECK(6,8,0)
        auto result=pixmap(size*scale,mode,state);
#else
        auto result=pixmap(size,mode,state);
#endif
        result.setDevicePixelRatio(scale);
        return result;
    }
    void paint(QPainter* painter,const QRect& rect,QIcon::Mode mode,QIcon::State state) override {
        auto& p=*painter;
        bool dark=graphite;
        if(auto* widget=dynamic_cast<QWidget*>(p.device()))
            dark=widget->palette().color(QPalette::Window).lightness()<128;
        const QColor sky(dark?"#78c2ff":"#157db4"),amber(dark?"#ffad5c":"#cc671a");
        const QColor ink=state==QIcon::On?sky:QColor(dark?"#d4dde8":"#324f65");
        QColor wash(sky);wash.setAlpha(38);
        const auto& k=keyName;
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        if(mode==QIcon::Disabled)p.setOpacity(p.opacity()*.36);
        double scale=qMin(rect.width(),rect.height())/24.;
        p.translate(QRectF(rect).center());p.scale(scale,scale);p.translate(-12,-12);
        auto pen=[&](QColor c,double w=1.65){p.setPen(QPen(c,w,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));};
        auto line=[&](double x,double y,double X,double Y){p.drawLine(QLineF(x,y,X,Y));};
        auto path=[&](QPolygonF points){p.drawPolyline(points);};
        auto circle=[&](double x,double y,double r){p.drawEllipse(QPointF(x,y),r,r);};
        auto box=[&](double x,double y,double w,double h,double r=1.5){p.drawRoundedRect(QRectF(x,y,w,h),r,r);};
        auto quarter=[&]{p.translate(24,0);p.rotate(90);};
        auto mirror=[&]{p.translate(24,0);p.scale(-1,1);};
        pen(ink);
        p.setBrush(Qt::NoBrush);
        if(k=="open"){
            path({{2,19},{2,5},{9,5},{11,7},{19,7},{19,10}});
            pen(amber);p.drawPolygon(QPolygonF{{2,19},{5,10},{22,10},{19,19}});
        }else if(k=="new"){
            p.drawPolygon(QPolygonF{{5,2},{14,2},{19,7},{19,22},{5,22}});
            path({{14,2},{14,7},{19,7}});pen(sky);line(9,14,15,14);line(12,11,12,17);
        }else if(k=="save"){
            p.drawPolygon(QPolygonF{{3,3},{17,3},{21,7},{21,21},{3,21}});
            path({{7,3},{7,9},{16,9},{16,3}});line(13,5,13,7);
            pen(sky);path({{7,20},{7,14},{17,14},{17,20}});
        }else if(k=="undo"||k=="redo"){
            if(k=="redo")mirror();
            path({{9,4},{3,10},{9,16}});
            QPainterPath a({3,10});a.lineTo(13,10);a.quadTo(21,10,21,19);p.drawPath(a);
        }else if(k=="search"||k=="command"){
            circle(10,10,7);line(15,15,21,21);
        }else if(k=="layers"){
            p.setBrush(wash);p.drawPolygon(QPolygonF{{2,7},{12,2},{22,7},{12,12}});
            path({{2,12},{12,17},{22,12}});pen(sky);path({{2,17},{12,22},{22,17}});
        }else if(k=="wire"||k=="cube"){
            if(k=="cube"){p.setBrush(wash);p.drawPolygon(QPolygonF{{3,7},{12,2},{21,7},{12,12}});}
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(QPolygonF{{3,7},{12,2},{21,7},{21,17},{12,22},{3,17}});
            path({{3,7},{12,12},{21,7}});line(12,12,12,22);
            if(k=="wire"){pen(sky,1.25);path({{3,17},{12,12},{12,2}});line(12,12,21,17);}
        }else if(k=="eye"||k=="hidden"){
            QPainterPath a({1.5,12});a.cubicTo(7,2,17,2,22.5,12);a.cubicTo(17,22,7,22,1.5,12);
            p.drawPath(a);circle(12,12,3);
            if(k=="hidden"){pen(amber,2);line(3,3,21,21);}
        }else if(k=="more"){
            p.setBrush(ink);for(int x:{5,12,19})circle(x,12,1.15);
        }else if(k=="chevron"){
            path({{5,9},{12,16},{19,9}});
        }else if(k=="home"){
            path({{2,11},{12,2},{22,11}});path({{5,9},{5,21},{10,21},{10,15},{14,15},{14,21},{19,21},{19,9}});
        }else if(k=="leftPanel"||k=="rightPanel"){
            if(k=="rightPanel")mirror();
            box(2,4,20,16,2);p.fillRect(QRect(3,5,5,14),wash);pen(sky);line(8,5,8,19);
        }else if(k=="fit"||k=="frame"||k=="full"||k=="scan"){
            for(int i=0;i<4;++i){path({{3,8},{3,3},{8,3}});quarter();}
            if(k=="scan"){box(6,6,8,8);pen(amber);box(10,10,8,8);}
            if(k=="fit"){pen(sky);circle(12,12,4);}
        }else if(k=="target"){
            circle(12,12,7);for(int i=0;i<4;++i){line(12,2,12,7);quarter();}
            pen(amber);circle(12,12,1.5);
        }else if(k=="orbit"){
            p.save();p.translate(12,12);p.rotate(-32);
            p.drawEllipse(QRectF(-11,-4,22,8));p.rotate(74);p.drawEllipse(QRectF(-11,-4,22,8));
            p.restore();pen(sky);p.setBrush(sky);circle(12,12,2);
        }else if(k=="hand"){
            QPainterPath a({7,13});a.lineTo(7,5);a.cubicTo(7,2,10,2,10,5);
            a.lineTo(10,11);a.lineTo(10,4);a.cubicTo(10,1,13,1,13,4);a.lineTo(13,11);
            a.lineTo(13,5);a.cubicTo(13,2,16,2,16,5);a.lineTo(16,12);
            a.lineTo(16,8);a.cubicTo(16,5,19,5,19,8);a.lineTo(19,15);
            a.cubicTo(19,23,11,24,7,19);a.lineTo(3,13);a.quadTo(2,10,5,11);a.closeSubpath();p.drawPath(a);
        }else if(k=="sun"){
            circle(12,12,5);p.translate(12,12);
            for(int i=0;i<8;++i){line(0,8,0,10);p.rotate(45);}
        }else if(k=="select"){
            p.drawPolygon(QPolygonF{{4,2},{21,13},{13,14},{9,21}});
        }else if(k=="play"||k=="prev"||k=="next"){
            if(k=="prev")mirror();
            p.setBrush(ink);p.drawPolygon(QPolygonF{{5,4},{18,12},{5,20}});
            if(k!="play")line(20,4,20,20);
        }else if(k=="stop"){
            p.setBrush(ink);box(5,5,14,14,1.6);
        }else if(k=="pause"){
            p.setBrush(ink);box(6,5,3,14,.5);box(15,5,3,14,.5);
        }else if(k=="trash"){
            line(3,6,21,6);path({{9,6},{9,3},{15,3},{15,6}});
            path({{5,6},{6,21},{18,21},{19,6}});line(10,10,10,17);line(14,10,14,17);
        }else if(k=="copy"){
            path({{5,16},{3,16},{3,3},{16,3},{16,5}});box(8,8,13,13);
        }else if(k=="gear"||k=="settings"){
            QPolygonF outline;
            for(int i=0;i<32;++i){
                double t=(i+.5)*3.14159265359/16,r=i%4==0||i%4==3?10:7.9;
                outline<<QPointF(12+r*std::cos(t),12+r*std::sin(t));
            }
            p.drawPolygon(outline);pen(k=="gear"?amber:ink);circle(12,12,3.4);
        }else if(k=="graph"){
            path({{3,3},{3,20},{22,20}});pen(sky);path({{6,14},{12,8},{16,12},{21,5}});
        }else if(k=="loft"){
            p.drawEllipse(QRectF(3,15,16,6));
            QPainterPath a({3,18});a.quadTo(9,13,9,5);a.moveTo(19,18);a.quadTo(17,12,21,5);
            p.drawPath(a);pen(sky);p.drawEllipse(QRectF(9,2,12,6));
        }else if(k=="lathe"){
            path({{6,8},{6,4},{18,4},{18,8}});path({{6,16},{6,20},{18,20},{18,16}});
            box(2,8,20,8);pen(sky);line(12,2,12,22);
        }else if(k=="cross"){
            circle(9,10,6);pen(amber);circle(15,14,6);
        }else if(k=="bolt"){
            box(5,3,14,5);path({{9,8},{9,21},{15,21},{15,8}});pen(sky);
            line(9,13,15,12);line(9,17,15,16);
        }else if(k=="measure"){
            p.translate(12,12);p.rotate(-42);box(-10.5,-4,21,8);
            for(int i=-7;i<8;i+=3)line(i,-4,i,i==-1?.5:-1);
        }else if(k=="grid"){
            for(int i=3;i<22;i+=6){line(3,i,21,i);line(i,3,i,21);}
        }else if(k=="dim"){
            line(3,5,3,19);line(21,5,21,19);pen(sky);line(3,12,21,12);
            path({{7,9},{4,12},{7,15}});path({{17,9},{20,12},{17,15}});
        }else if(k=="hole"){
            box(2,4,20,16);circle(12,12,5);pen(sky);line(12,2,12,8);line(12,16,12,22);
        }else if(k=="round"){
            QPainterPath a({3,20});a.lineTo(3,4);a.lineTo(10,4);a.quadTo(21,4,21,15);a.lineTo(21,20);
            a.closeSubpath();p.drawPath(a);pen(amber);line(10,15,18,7);
        }else if(k=="render"){
            p.drawPolygon(QPolygonF{{2,7},{7,7},{9,4},{15,4},{17,7},{22,7},{22,20},{2,20}});
            pen(sky);circle(12,13,4);
        }else if(k=="out"){
            path({{4,12},{4,20},{20,20},{20,12}});pen(sky);
            line(12,15,12,3);path({{6,9},{12,3},{18,9}});
        }else if(k=="align"){
            pen(sky);line(3,3,3,21);line(21,3,21,21);
            pen(ink);p.setBrush(wash);
            p.drawRoundedRect(QRectF(6.5,4.5,11,5.5),1,1);
            p.drawRoundedRect(QRectF(6.5,14,6.5,5.5),1,1);
        }else if(k=="rotate"){
            p.drawArc(QRectF(3,3,18,18),-41*16,277*16);
            path({{4,14},{6.8,19.6},{12,16.8}});pen(sky);
            p.drawEllipse(QRectF(8.8,8.8,6.4,6.4));line(14.3,14.3,20,20);
        }else if(k=="pointer"){
            p.setBrush(wash);p.drawPolygon(QPolygonF{{4,2},{20,12},{13,13},{17,21},{13.5,22.5},{9.5,14.5},{5,19}});
        }else if(k=="axes"){
            for(int i=0;i<4;++i){line(12,12,12,2);path({{9,5},{12,2},{15,5}});quarter();}
        }else if(k=="sketch"){
            path({{4,17},{4,4},{17,4}});path({{20,11},{20,20},{4,20}});
            pen(amber);p.drawPolygon(QPolygonF{{8,16},{9,12},{18,3},{21,6},{12,15}});
        }else if(k=="cyl"){
            p.drawArc(QRectF(4,13,16,8),180*16,180*16);
            line(4,7,4,17);line(20,7,20,17);p.setBrush(wash);p.drawEllipse(QRectF(4,3,16,8));
        }else if(k=="draw"){
            box(2,4,20,16);pen(sky);box(5,7,8,6);circle(17,10,2);line(7,17,17,17);
        }else if(k=="color"||k=="ai"){
            p.setBrush(wash);pen(sky);
            p.drawPolygon(QPolygonF{{10,3},{13,10},{20,13},{13,16},{10,22},{7,16},{1,13},{7,10}});
            pen(amber);line(19,2,19,8);line(16,5,22,5);
        }else{
            box(3,3,18,18,3);line(7,12,17,12);line(12,7,12,17);
        }
        p.restore();
    }
};

QPalette colors(bool dark){
    QPalette p;
    auto role=[&](QPalette::ColorRole r,const char* darkColor,const char* lightColor){
        p.setColor(r,QColor(dark?darkColor:lightColor));
    };
    role(QPalette::Window,"#1e2127","#f5f7fa");
    role(QPalette::Base,"#171a1f","#ffffff");
    role(QPalette::AlternateBase,"#21252b","#eef4f9");
    role(QPalette::WindowText,"#dae1eb","#223a4e");
    role(QPalette::Text,"#e1e7ef","#223a4e");
    role(QPalette::ButtonText,"#dce3ed","#223a4e");
    role(QPalette::Button,"#303640","#f8fafc");
    role(QPalette::Mid,"#414954","#b8c9d6");
    role(QPalette::Midlight,"#444c58","#dce6ed");
    role(QPalette::Light,"#525c69","#ffffff");
    role(QPalette::Dark,"#131518","#a3b8c7");
    role(QPalette::Shadow,"#101216","#819aae");
    role(QPalette::Highlight,"#305677","#176985");
    role(QPalette::Link,"#77c2ff","#176985");
    role(QPalette::HighlightedText,"#f3f8ff","#ffffff");
    role(QPalette::PlaceholderText,"#8d99ab","#708293");
    role(QPalette::ToolTipBase,"#13161c","#16344a");
    role(QPalette::ToolTipText,"#eef3fa","#ffffff");
    for(auto r:{QPalette::WindowText,QPalette::Text,QPalette::ButtonText})
        p.setColor(QPalette::Disabled,r,QColor(dark?"#77818e":"#8498a9"));
    return p;
}

QString styleSheet(bool dark){
    auto css=QString::fromLatin1(R"CSS(
        QWidget {font-size:13px;}
        QMainWindow, QDialog {background:$base;}
        QLabel,QCheckBox,QRadioButton,QGroupBox {color:$text;}
        QLabel:disabled,QCheckBox:disabled,QRadioButton:disabled {color:$disabled;}
        QMenuBar {background:$chrome;color:$text;padding:1px 4px;spacing:1px;}
        QMenuBar::item {padding:5px 9px; border-radius:3px;}
        QMenuBar::item:selected,QMenuBar::item:pressed {background:$hover;}
        QMenu {background:$panel;color:$text; border:1px solid $edge; padding:5px;}
        QMenu::item {padding:5px 27px; border-radius:3px;}
        QMenu::item:disabled {color:$disabled;}
        QMenu::item:selected {background:$selection;color:$selected;}
        QMenu::separator {height:1px; background:$edge; margin:4px 7px;}
        QToolTip {background:#14191f;color:#e5edf6;border:1px solid #424d5b;padding:4px;}
        QToolBar {background:$panel;border:0; border-top:1px solid $divider; border-bottom:1px solid $divider; padding:3px 6px; spacing:2px;}
        QToolBar::separator {width:1px; background:$edge; margin:5px 5px;}
        QToolButton {font-size:12px; color:$text; padding:4px 5px; background:transparent; border:1px solid transparent; border-radius:4px;}
        QToolButton:hover {background:$hover;}
        QToolButton:checked,QToolButton:pressed {color:$selected; background:$selection; border-color:$check;}
        QToolButton:disabled {color:$disabled;}
        QToolButton::menu-indicator {subcontrol-position:bottom right;}
        QToolButton#workspace,QPushButton#workspace {
            padding:5px 11px; color:$muted; background:transparent; border:0; border-bottom:2px solid transparent;
            min-height:18px; font-weight:600; font-size:12px; border-radius:0;
        }
        QToolButton#workspace:hover,QPushButton#workspace:hover {background:$hover;color:$text;}
        QToolButton#workspace:checked,QPushButton#workspace:checked {background:$active;color:$strong; border-bottom:2px solid $accent;}
        #brand {font-weight:700;font-size:15px;letter-spacing:2px;color:$strong; padding:0 9px 0 2px;}
        #panel,#panel QScrollArea,#sidebody {background:$panel;border:none;}
        #section {color:$section; font-size:11px; font-weight:600; letter-spacing:1px; padding:5px 0;}
        #heading {font-weight:600; color:$strong; font-size:14px;}
        #accent {font-size:12px; font-weight:600;color:$accent;}
        #muted {font-size:12px;color:$muted;}
        #stat {font-size:15px;color:$strong; font-weight:600;}
        #note {color:$message; background:$active; padding:7px 9px; border-radius:4px;font-size:12px;}
        #error {background:$warningBg; color:$warning; padding:7px 9px; border-radius:4px;font-size:12px;}
        #dock {background:$panel;border-top:1px solid $divider;}
        #status {padding:4px 12px; background:$chrome; color:$muted; font-size:11px;}
        #bar {background:$panel; border-bottom:1px solid $divider;}
        QLineEdit,QComboBox,QDoubleSpinBox,QSpinBox,QPlainTextEdit,QTextEdit {
            color:$strong; background:$field; border:1px solid $line; border-radius:4px;
            min-height:20px; padding:2px 6px; selection-background-color:$selection; selection-color:$selected;
        }
        QDoubleSpinBox,QSpinBox {padding-right:15px;}
        QComboBox {padding-right:19px;}
        QComboBox:hover,QLineEdit:hover,QDoubleSpinBox:hover,QSpinBox:hover {border-color:$edge;}
        QComboBox:focus,QLineEdit:focus,QDoubleSpinBox:focus,QSpinBox:focus,QTextEdit:focus,QPlainTextEdit:focus {border-color:$accent;}
        QAbstractSpinBox QLineEdit,QComboBox QLineEdit {padding:0; min-height:0; background:transparent;border:0;}
        QComboBox QAbstractItemView {background:$panel; color:$text; border:1px solid $edge;
            selection-background-color:$selection; selection-color:$selected;outline:none;}
        QComboBox QAbstractItemView::item {padding:4px;}
        QPushButton {padding:3px 9px; min-height:19px; font-weight:500; font-size:12px; background:$button;color:$text;border:1px solid $line; border-radius:4px;}
        QPushButton#subtle,QToolButton#subtle {background:transparent;color:$text;border:1px solid transparent;}
        QPushButton#subtle:hover,QToolButton#subtle:hover,QPushButton:hover {background:$hover; border-color:$edge;}
        QPushButton:pressed,QPushButton:checked {background:$selection;color:$selected;border-color:$check;}
        QPushButton#primary,QToolButton#primary {background:$primary; color:white; border:1px solid $primary; font-weight:600;}
        QPushButton#primary:hover,QToolButton#primary:hover {background:$lightBlue; border-color:$lightBlue;}
        QPushButton#primary:pressed,QToolButton#primary:pressed {background:$pressed; border-color:$pressed;}
        QPushButton:focus,QToolButton:focus {border-color:$accent;}
        QPushButton:disabled,QPushButton#primary:disabled,QToolButton#primary:disabled,QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled,QLineEdit:disabled {
            background:$inactive; color:$disabled; border-color:$line;
        }
        QCheckBox,QRadioButton {spacing:6px;}
        QSplitter::handle {background:$divider;}
        QSplitter::handle:hover {background:$accent;}
        QTreeWidget,QListWidget {background:transparent;outline:0;border:0; padding:0; color:$text;}
        QTreeWidget::item,QListWidget::item {height:25px;padding:0 2px;}
        QTreeWidget::item:hover,QListWidget::item:hover {background:$hover; border-radius:3px;}
        QTreeWidget::item:selected,QListWidget::item:selected {background:$selection;color:$selected;border-radius:3px;}
        QHeaderView::section {background:$button;color:$text; border:none;padding:5px 6px;font-weight:600;font-size:12px;}
        QTabWidget::pane {border:0;border-top:1px solid $line; background:transparent;}
        QTabBar::tab {background:transparent;color:$muted; font-weight:600; font-size:12px; padding:6px 10px; border-bottom:2px solid transparent;}
        QTabBar::tab:hover {background:$hover;color:$text;}
        QTabBar::tab:selected {background:$active; border-bottom:2px solid $accent; color:$strong;}
        QTabBar::tab:disabled {color:$disabled;}
        QSlider::groove:horizontal {height:4px;background:$track;border-radius:2px;}
        QSlider::sub-page:horizontal {background:$accent;border-radius:2px;}
        QSlider::handle:horizontal {width:12px; background:$accent; margin:-4px 0; border-radius:6px;}
        QSlider::handle:horizontal:hover {background:$strong;}
        QSlider::sub-page:horizontal:disabled,QSlider::handle:horizontal:disabled {background:$disabled;}
        QScrollBar {background:transparent; border:0; margin:0;}
        QScrollBar:vertical {width:9px;}
        QScrollBar:horizontal {height:9px;}
        QScrollBar::handle {background:$thumb;border-radius:3px;}
        QScrollBar::handle:vertical {min-height:24px;margin:2px 1px;}
        QScrollBar::handle:horizontal {min-width:24px; margin:1px 2px;}
        QScrollBar::handle:hover {background:$muted;}
        QScrollBar::add-line,QScrollBar::sub-line {width:0; height:0; border:0;}
        QScrollBar::add-page,QScrollBar::sub-page {background:none;}
    )CSS");
    struct Tone { const char *name,*dark,*light; };
    static constexpr Tone tones[]={
        {"$base","#1e2127","#f5f7fa"},{"$chrome","#191c21","#e5eef5"},{"$panel","#252930","#fafbfd"},
        {"$divider","#111419","#cbd8e2"},{"$line","#343a43","#c5d4df"},{"$edge","#4b5562","#95b3c6"},
        {"$field","#191c22","#ffffff"},{"$button","#323842","#ffffff"},{"$hover","#3b4350","#e4f0f9"},
        {"$text","#d8e0ea","#233e51"},{"$strong","#eff4fa","#102e43"},{"$section","#a7b5c7","#34586f"},
        {"$muted","#a1adbd","#536b7e"},{"$message","#a8c6e3","#14607b"},{"$active","#243343","#e5f3fb"},
        {"$warningBg","#4d2c26","#ffeadc"},{"$warning","#ffb694","#983700"},
        {"$accent","#66b9ff","#176985"},{"$selection","#254669","#d3eaf3"},{"$selected","#e6f4ff","#10384d"},
        {"$check","#396792","#90bdd3"},{"$primary","#206cba","#176985"},{"$lightBlue","#267ed8","#247890"},
        {"$pressed","#165997","#145672"},{"$inactive","#272b31","#edf2f6"},{"$disabled","#7c8796","#8399a9"},
        {"$track","#454e5a","#ccdae5"},{"$thumb","#505966","#b0c3d2"}
    };
    for(auto t:tones)css.replace(t.name,dark?t.dark:t.light);
    return css;
}

#ifdef Q_OS_WIN
// Load the system library explicitly. Older Windows 10 builds may expose the
// immersive dark frame under attribute 19 or support only a normal caption.
void tintFrame(QWidget* window){
    if(!window->isWindow()||!window->internalWinId())return;
    using SetAttribute=HRESULT (WINAPI*)(HWND,DWORD,LPCVOID,DWORD);
    static const auto dwm=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    static const auto set=dwm?reinterpret_cast<SetAttribute>(GetProcAddress(dwm,"DwmSetWindowAttribute")):nullptr;
    if(!set)return;
    const BOOL enabled=graphite;
    const HWND handle=reinterpret_cast<HWND>(window->internalWinId());
    if(FAILED(set(handle,20,&enabled,sizeof enabled)))set(handle,19,&enabled,sizeof enabled);
}
#endif

class StudioStyle final:public QProxyStyle {
public:
    StudioStyle():QProxyStyle("Fusion"){}
    bool eventFilter(QObject* object,QEvent* event) override {
        if(event->type()==QEvent::Polish&&graphite){
            // Analysis workbooks have printed, light plots and explicit ink
            // colours. Keep their tables, editors and labels on the same paper.
            auto* d=qobject_cast<QDialog*>(object);
            if(d&&!d->property("studioDark").toBool()&&!d->property("reportSheet").toBool()){
                d->setProperty("reportSheet",true);
                static const auto paper=styleSheet(false);
                d->setPalette(colors(false));
                d->setStyleSheet(paper+d->styleSheet());
            }
        }
#ifdef Q_OS_WIN
        if(event->type()==QEvent::Show||event->type()==QEvent::WinIdChange){
            if(auto* window=qobject_cast<QMainWindow*>(object))tintFrame(window);
        }
#endif
        return false;
    }
    void drawPrimitive(PrimitiveElement pe,const QStyleOption* opt,QPainter* p,const QWidget* w) const override {
        // Draw a small, high-contrast chevron for native combo and spin controls.
        if(pe==PE_IndicatorSpinUp||pe==PE_IndicatorSpinDown||
           pe==PE_IndicatorArrowDown||pe==PE_IndicatorArrowUp){
            p->save();p->setRenderHint(QPainter::Antialiasing);
            p->translate(QRectF(opt->rect).center());
            const double dx=qMin(3.4,qMin(opt->rect.width()*.31,opt->rect.height()*.33));
            const double dy=(pe==PE_IndicatorSpinUp||pe==PE_IndicatorArrowUp)?-.55*dx:.55*dx;
            p->setPen(QPen(opt->palette.color(opt->state&State_Enabled?QPalette::Active:QPalette::Disabled,
                                               QPalette::ButtonText),1.35,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p->drawPolyline(QPolygonF{{-dx,-dy*.5},{0,dy*.5},{dx,-dy*.5}});
            p->restore();
            return;
        }
        QProxyStyle::drawPrimitive(pe,opt,p,w);
    }
};

} // namespace

QIcon icon(QString key){return QIcon(new Glyph(key));}
bool isDark(){return graphite;}
void theme(bool dark){
    graphite=dark;
    static const auto studio=[]{
        auto* style=new StudioStyle;
        QApplication::setStyle(style);
        qApp->installEventFilter(style);
        return style;
    }();
    Q_UNUSED(studio);
    QFont font=QApplication::font();
#ifdef Q_OS_WIN
    font.setFamilies({"Segoe UI","Tahoma","Arial"});
#else
    font.setFamilies({"Inter","Noto Sans","DejaVu Sans"});
#endif
    // Register privately so the portable build never changes system fonts.
    static const int face=QFontDatabase::addApplicationFont(QCoreApplication::applicationDirPath()+"/assets/Vazirmatn.ttf");
    if(face>=0)font.setFamilies(QFontDatabase::applicationFontFamilies(face)+font.families());
    font.setPixelSize(13);
    font.setHintingPreference(QFont::PreferVerticalHinting);
    QApplication::setFont(font);
    QApplication::setPalette(colors(dark));
    qApp->setStyleSheet(styleSheet(dark));
#ifdef Q_OS_WIN
    for(auto* window:QApplication::topLevelWidgets())
        if(qobject_cast<QMainWindow*>(window))tintFrame(window);
#endif
}
} // namespace art
