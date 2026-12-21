#include "TravelStudy.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
QJsonObject travelStudy(const Assembly& input,const Build& initial,
                        int joint,int moving,int fixed,int samples) {
    const auto n=input.parts.size();
    if(samples<2 || samples>61)
        throw std::runtime_error("Choose 2 to 61 travel samples.");
    auto valid=[n](int id){return id>=0 && std::size_t(id)<n;};
    if(!valid(joint)||!valid(moving)||!valid(fixed))
        throw std::runtime_error("Choose existing joint, moving and reference components.");
    if(initial.world.size()!=n || initial.local.size()!=n || initial.keys.size()!=n || initial.poses.size()!=n)
        throw std::runtime_error("Rebuild the complete assembly before studying travel.");
    for(int i=0;i<int(n);++i){
        auto parent=input.parts[i].parent;
        if(parent < -1 || parent>=i || !initial.local[i] || !initial.world[i])
            throw std::runtime_error("Invalid assembly or incomplete travel geometry.");
    }
    const auto& driver=input.parts[joint];
    if(driver.mate!=4 && driver.mate!=5)
        throw std::runtime_error("Choose a hinge or slider joint.");
    if(!std::isfinite(driver.lower) || !std::isfinite(driver.upper) || driver.lower>=driver.upper)
        throw std::runtime_error("Choose distinct, increasing travel limits.");

    // Parent indices strictly decrease, so this also handles nested subassemblies.
    auto follows=[&](int i){
        for(;i>=joint;i=input.parts[i].parent)
            if(i==joint)return true;
        return false;
    };
    if(!follows(moving))
        throw std::runtime_error("The moving part must be the joint or one of its descendants.");
    if(follows(fixed))
        throw std::runtime_error("The reference must be outside the moving branch.");

    Assembly pose=input;
    QJsonArray rows;
    double minGap=std::numeric_limits<double>::infinity(),maxOverlap=0;
    int collisions=0,contacts=0;
    for(int i=0;i<samples;++i){
        const double value=std::lerp(driver.lower,driver.upper,double(i)/(samples-1));
        pose.parts[joint].travel=value;
        try {
            // Only reuse local geometry. Recompute the world poses throughout
            // the chain, including nested joints kept at their design values.
            auto state=rebuild(pose,&initial);
            auto measure=inspectPair(*state.world.at(moving),*state.world.at(fixed));
            if(!std::isfinite(measure.distance) || !std::isfinite(measure.volume) ||
               measure.distance<0 || measure.volume<0)
                throw std::runtime_error("Invalid clearance or volume.");
            auto relation=pairState(measure);
            if(relation=="Interference")++collisions;
            if(relation=="Contact")++contacts;
            minGap=std::min(minGap,measure.distance);
            maxOverlap=std::max(maxOverlap,measure.volume);
            rows.append(QJsonObject{{"value",value},{"state",relation},
                                    {"gapMm",measure.distance},{"overlapMm3",measure.volume}});
        } catch(const std::exception& e) {
            // Never report a partially evaluated path as collision-free.
            throw std::runtime_error(QString("Travel sample %1 of %2 at %3 failed. %4")
                .arg(i+1).arg(samples).arg(value,0,'g',12).arg(QString::fromUtf8(e.what())).toStdString());
        }
    }
    return {{"joint",joint+1},{"moving",moving+1},{"fixed",fixed+1},
            {"unit",driver.mate==4?"deg":"mm"},{"samples",samples},
            {"interferences",collisions},{"contacts",contacts},
            {"minGapMm",minGap},{"maxOverlapMm3",maxOverlap},{"rows",rows}};
}
}
