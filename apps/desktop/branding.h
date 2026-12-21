#pragma once
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QApplication>
#include <QPalette>

namespace art {
// Flat, line-drawn tool glyphs. Painter coordinates on a 24 x 24 grid.
inline QIcon icon(QString k) {
    QPixmap img(64,64); img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(64./24,64./24);
    const QColor ink("#234760"), blue("#287e98"), accent("#e37027"), pale("#c0e0ec");
    p.setPen(QPen(ink,1.55,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    auto line=[&](double x,double y,double X,double Y){p.drawLine(QPointF(x,y),QPointF(X,Y));};
    auto fill=[&](QColor c){p.setBrush(c);};
    auto disc=[&](double x,double y,double r){p.drawEllipse(QPointF(x,y),r,r);};
    auto box=[&](double x,double y,double w,double h){p.drawRoundedRect(QRectF(x,y,w,h),1.2,1.2);};
    auto tint=[&](QColor c){p.setPen(QPen(c,1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));};
    if(k=="gear"){
        fill(pale);
        for(int i=0;i<8;i++){p.save();p.translate(12,12);p.rotate(45*i);p.drawRect(QRectF(-1.6,-10,3.2,3.6));p.restore();}
        disc(12,12,7.5);tint(blue);fill(Qt::white);disc(12,12,3);
    }
    else if(k=="graph"){line(3,3,3,20);line(3,20,22,20);tint(blue);line(5,15,12,8);line(12,8,16,12);line(16,12,21,5);fill(accent);tint(accent);disc(12,8,1.3);}
    else if(k=="loft"){fill(pale);QPainterPath a({3,18});a.quadTo(10,12,9,5);a.lineTo(21,5);a.quadTo(15,13,19,18);a.closeSubpath();p.drawPath(a);p.drawEllipse(QRectF(3,15,16,6));fill(Qt::white);p.drawEllipse(QRectF(9,2,12,6));}
    else if(k=="scan"){for(int i=0;i<4;i++){line(3,8,3,3);line(3,3,8,3);p.translate(24,0);p.rotate(90);}
        fill(pale);box(6,7,8,8);fill(QColor(246,180,90,200));box(10,10,8,8);}
    else if(k=="lathe"){fill(pale);box(6,4,12,16);fill("#7fa8c3");box(3,8,18,8);tint(accent);line(12,1,12,23);}
    else if(k=="cross"){fill(pale);disc(9,10,6);fill(QColor(246,190,115,180));disc(15,14,6);}
    else if(k=="bolt"){fill(pale);box(5,3,14,5);box(9,8,6,13);tint(blue);line(9,13,15,12);line(9,17,15,16);}
    else if(k=="new"){fill("#ffffff");box(5,3,14,18);tint(blue);line(9,12,15,12);line(12,9,12,15);}
    else if(k=="open"){fill(pale);box(2,5,9,7);box(2,8,18,11);fill("#ffca7b");p.drawPolygon(QPolygonF{{2,19},{6,11},{22,11},{19,19}});}
    else if(k=="save"){fill(pale);box(3,3,18,18);fill("#ffffff");box(7,3,9,6);box(7,14,10,7);line(14,5,14,7);}
    else if(k=="undo"||k=="redo"){if(k=="redo"){p.translate(24,0);p.scale(-1,1);}QPainterPath path({4,9});path.cubicTo(16,3,22,10,19,18);p.drawPath(path);line(4,9,5,3);line(4,9,10,11);}
    else if(k=="fit"){for(int i=0;i<4;i++){line(3,9,3,3);line(3,3,9,3);p.translate(24,0);p.rotate(90);}fill(pale);disc(12,12,3);}
    else if(k=="measure"){fill(pale);p.translate(12,12);p.rotate(-38);box(-10,-4,20,8);for(int i=-7;i<8;i+=3)line(i,-4,i,-1);}
    else if(k=="grid"){tint(blue);for(int i=3;i<22;i+=6){line(3,i,21,i);line(i,3,i,21);}}
    else if(k=="dim"){line(3,5,3,19);line(21,5,21,19);tint(blue);line(3,12,21,12);line(3,12,7,9);line(3,12,7,15);line(21,12,17,9);line(21,12,17,15);}
    else if(k=="hole"){fill(pale);box(2,4,20,16);fill(Qt::white);disc(12,12,5);tint(accent);line(12,3,12,7);line(12,17,12,21);}
    else if(k=="round"){fill(pale);QPainterPath a({3,20});a.lineTo(3,4);a.lineTo(10,4);a.quadTo(21,4,21,15);a.lineTo(21,20);a.closeSubpath();p.drawPath(a);tint(accent);line(10,15,18,7);}
    else if(k=="render"){fill(blue);box(2,7,20,13);fill(pale);box(7,4,9,3);fill(Qt::white);disc(12,13,4);}
    else if(k=="out"){line(4,12,4,20);line(4,20,20,20);line(20,20,20,12);tint(blue);line(12,15,12,3);line(12,3,6,9);line(12,3,18,9);}
    else if(k=="axes"){tint(blue);line(8,15,8,2);tint(accent);line(8,15,21,17);tint("#338d6e");line(8,15,2,21);}
    else if(k=="sketch"){fill(pale);box(4,5,16,14);tint(accent);fill(Qt::white);for(int x:{4,20})for(int y:{5,19})disc(x,y,1.7);}
    else if(k=="cyl"){fill("#7fa8c3");p.drawEllipse(QRectF(4,14,16,7));p.fillRect(QRectF(4,6,16,11),p.brush());line(4,6,4,17);line(20,6,20,17);fill(pale);p.drawEllipse(QRectF(4,3,16,7));}
    else if(k=="draw"){fill("#ffffff");box(2,4,20,16);tint(blue);box(5,7,8,6);disc(17,10,2);line(7,17,17,17);}
    else if(k=="color"){p.setPen(Qt::NoPen);for(auto pt:QList<QPair<QPointF,QColor>>{{{12,8},accent},{{8,15},blue},{{16,15},ink}}){fill(pt.second);p.drawEllipse(pt.first,5.4,5.4);}}
    else {
        const bool solid=k!="wire";
        if(solid) fill("#81b3d2");
        p.drawPolygon(QPolygonF{{3,7},{12,12},{12,22},{3,17}});
        if(solid) fill("#4680a2");
        p.drawPolygon(QPolygonF{{12,12},{21,7},{21,17},{12,22}});
        if(solid) fill(pale);
        p.drawPolygon(QPolygonF{{3,7},{12,2},{21,7},{12,12}});
        if(k=="wire"){tint(accent);line(12,2,12,12);}
    }
    p.end();
    return QIcon(img);
}
inline void theme() {
    QApplication::setStyle("Fusion");
    auto pal=QApplication::palette();
    pal.setColor(QPalette::Window,QColor("#f5f7fa"));pal.setColor(QPalette::Base,Qt::white);
    pal.setColor(QPalette::Text,QColor("#223a4e"));pal.setColor(QPalette::WindowText,QColor("#223a4e"));
    pal.setColor(QPalette::ButtonText,QColor("#223a4e"));pal.setColor(QPalette::Button,QColor("#f8fafc"));
    pal.setColor(QPalette::Highlight,QColor("#1b6584"));pal.setColor(QPalette::HighlightedText,Qt::white);
    QApplication::setPalette(pal);
    qApp->setStyleSheet(R"(
        QWidget {font-size:13px;}
        QMenuBar {background:#162d40;color:#eff6fc; padding:3px;}
        QMenuBar::item {padding:5px 10px;}
        QMenuBar::item:selected, QMenuBar::item:pressed {background:#2a526a;}
        QMenu {background:white;color:#1c3547;border:1px solid #c5d3df;padding:5px;}
        QMenu::item {padding:6px 26px;} QMenu::item:selected {background:#d7eaf4;}
        QToolBar {background:#ffffff; border:none; border-bottom:1px solid #c6d3de; padding:4px; spacing:2px;}
        QToolBar::separator {width:1px; background:#d6e0e9; margin:5px 4px;}
        QToolButton {font-size:12px; color:#244156; padding:5px 6px; border:1px solid transparent; border-radius:4px;}
        QToolButton:disabled {color:#b4c1cc;} QToolButton:hover {background:#edf4fa;}
        QToolButton:checked {background:#dceef6;border-color:#add0df;color:#165371;}
        #brand {font-weight:700; font-size:17px; color:#152e43; letter-spacing:2px; padding:0 10px 0 3px;}
        #panel, #panel QScrollArea, #sidebody {background:#fafbfd; border:none;}
        #section {color:#31536a; font-size:11px; font-weight:700; letter-spacing:1px; padding:7px 0;}
        #heading {font-weight:600; color:#102e43; font-size:15px;}
        #muted {font-size:12px; color:#5e7585;}
        #stat {font-size:14px;color:#23455a; font-weight:600;}
        #note {background:#e5f3f6; color:#14607b; padding:9px; border-radius:4px;}
        #error {background:#ffeadc; color:#983700; padding:8px; border-radius:4px;}
        #dock {background:#f9fbfd; border-top:1px solid #cfdce6;}
        #status {padding:5px 14px; background:#173144; color:#ecf5fa; font-size:12px;}
        #bar {background:#f8fafc; border-bottom:1px solid #d5e0e9;}
        QPushButton, QLineEdit, QComboBox, QDoubleSpinBox, QSpinBox {
           background:white; color:#223c51; border:1px solid #c5d4df; border-radius:4px; min-height:23px; padding:3px 7px;
        }
        QDoubleSpinBox, QSpinBox {padding-right:16px;}
        QAbstractSpinBox:focus,QLineEdit:focus,QComboBox:focus {border:1px solid #23849b;}
        QPushButton {font-weight:500; padding:3px 11px;}
        QPushButton:hover {background:#e5f0f7;} QPushButton:pressed {background:#c9e2ef;}
        QPushButton#primary {background:#176985; color:white; border:1px solid #115875;}
        QPushButton#primary:hover {background:#145672;}
        QPushButton:disabled,QPushButton#primary:disabled {color:#8498a9;background:#edf2f6;border-color:#dbe4eb;}
        QSplitter::handle {background:#ccd9e2;}
        QTreeWidget {background:transparent;outline:0; border:none; padding:1px;}
        QTreeWidget::item {height:29px; padding:0 2px;}
        QTreeWidget::item:selected {background:#d3eaf3; color:#153c51; border-radius:4px;}
        QTreeWidget::item:hover {background:#e7f2f7;}
    )");
}
}
