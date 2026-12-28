#pragma once
#include "ports/Geometry.h"
#include <QString>

namespace zx {
struct Assembly;
struct Build;
struct Sequence;
struct SceneMesh {
    const Geometry* shape;
    QString name;
    unsigned rgb;
};
// Each input mesh is already positioned in the assembly frame in millimetres.
void writeSceneGlb(const std::vector<SceneMesh>& parts, const std::filesystem::path& path);
// Animate one joint (zero-based) and all of its descendants as a rigid branch.
// Seconds specifies the entire clip, including the return leg when requested.
void writeMotionGlb(const Assembly& a,const Build& b,int joint,double seconds,bool pingPong,
                    const std::filesystem::path& path);
// Encode all tracks as one animation. Each pivot node follows its nearest
// driven ancestor. With playback off, the scene uses the saved CAD pose.
void writeSequenceGlb(const Assembly& a,const Build& b,const Sequence& sequence,
                      const std::filesystem::path& path);
}
