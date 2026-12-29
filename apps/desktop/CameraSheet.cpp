#include "CameraSheet.h"
#include <QCoreApplication>
#include <QFontMetrics>
#include <QPainter>
#include <stdexcept>

namespace zx {
namespace {
constexpr int page=1800, pad=32, gap=16, top=136, caption=62, foot=58;
constexpr int content=page-2*pad;

// A pair of supplementary angles beside a large primary view works well
// for three shots. Balance all other counts across up to three rows.
std::vector<QRect> arrange(int count){
    if(count==3){
        constexpr int hero=1060, half=410;
        return {{pad,top,hero,2*half+gap},
                {pad+hero+gap,top,content-hero-gap,half},
                {pad+hero+gap,top+half+gap,content-hero-gap,half}};
    }
    const int rows=count<=2?1:count<=6?2:3;
    const int height=count==1?1010:count==2?620:rows==2?566:390;
    std::vector<QRect> cells;
    for(int row=0;row<rows;row++){
        const int n=count/rows+int(row<count%rows);
        const int width=(content-(n-1)*gap)/n;
        for(int col=0;col<n;col++)
            cells.emplace_back(pad+col*(width+gap),top+row*(height+gap),width,height);
    }
    return cells;
}
}

QImage makeCameraSheet(const Viewport& view,const QString& title,const QString& scope,
                       const std::vector<CameraEntry>& entries){
    if(entries.empty()||entries.size()>9)
        throw std::runtime_error("Save one or more views with Ctrl+B before exporting a camera sheet.");
    const auto boxes=arrange(int(entries.size()));
    std::vector<Viewport::Shot> shots;
    for(size_t i=0;i<entries.size();i++)
        shots.push_back({entries[i].pose,boxes[i].size()-QSize(0,caption)});
    const auto images=view.renderShots(shots);
    QImage pageImage(page,boxes.back().bottom()+1+foot,QImage::Format_RGB32);
    if(pageImage.isNull())throw std::runtime_error("Not enough memory to compose a camera sheet.");
    const QColor navy("#122636"),cyan("#76d8de"),muted("#526d81"),ink("#18374c");
    pageImage.fill(QColor("#e2eaf0"));
    QPainter p(&pageImage);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto label=[&](QRect rect,const QString& value,QColor color,int size,
                   QFont::Weight weight=QFont::Medium,bool right=false){
        QFont font=view.font();font.setPixelSize(size);font.setWeight(weight);
        p.setFont(font);p.setPen(color);
        const auto text=p.fontMetrics().elidedText(value.simplified(),Qt::ElideRight,rect.width());
        p.drawText(rect,Qt::AlignAbsolute|Qt::AlignVCenter|Qt::TextSingleLine|
                   (right?Qt::AlignRight:Qt::AlignLeft),text);
    };
    p.fillRect(QRect(0,0,page,top-24),navy);
    const QImage mark(QCoreApplication::applicationDirPath()+"/assets/zerix.png");
    p.drawImage(QRect(pad,19,74,74),mark);
    label({118,14,144,82},"ZERIX",Qt::white,34,QFont::Bold);
    p.fillRect(QRect(264,28,2,56),QColor("#38566c"));
    label({294,12,1000,36},"ASSEMBLY   /   CAMERA SHEET",cyan,16,QFont::DemiBold);
    label({294,41,1088,58},title,Qt::white,34,QFont::DemiBold);
    label({page-410,22,378,68},QString("%1   /   %2").arg(entries.size(),2,10,QChar('0'))
          .arg(entries.size()==1?"VIEW":"VIEWS"),cyan,22,QFont::DemiBold,true);
    for(size_t i=0;i<entries.size();i++){
        const auto& box=boxes[i];const auto& entry=entries[i];
        p.fillRect(box,Qt::white);
        p.drawImage(box.topLeft(),images[i]);
        int left=box.x(),y=box.bottom()+1-caption;
        p.fillRect(QRect(left,y,5,caption),QColor("#ff822c"));
        label({left+18,y,44,caption},QString("%1").arg(entry.slot,2,10,QChar('0')),muted,18,QFont::Bold);
        label({left+64,y,box.width()-236,caption},entry.label,ink,23,QFont::DemiBold);
        label({box.right()-166,y,146,caption},entry.pose.perspective?"Perspective":"Orthographic",muted,17,QFont::Medium,true);
        p.setPen(QColor("#c1d0da"));p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0,0,-1,-1));
    }
    const int bottom=pageImage.height()-foot;
    label({pad,bottom,1300,foot},scope,ink,17,QFont::DemiBold);
    label({page-429,bottom,397,foot},"VISUAL REVIEW    /    mm",muted,16,QFont::DemiBold,true);
    p.end();
    return pageImage;
}
}
