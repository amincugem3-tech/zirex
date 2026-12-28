#pragma once
#include "Assembly.h"

namespace zx {
// In memory the joint index is zero-based. Files and tool parameters are one-based.
struct MotionKey {
    double time=0,value=0;
    bool operator==(const MotionKey&) const = default;
};
struct MotionTrack {
    int joint=-1;
    std::vector<MotionKey> keys;
    bool operator==(const MotionTrack&) const = default;
};
struct Sequence {
    double seconds=4;
    std::vector<MotionTrack> tracks;
    bool operator==(const Sequence&) const = default;
};
void validateSequence(const Assembly&,const Sequence&);
Sequence defaultSequence(const Assembly&);
double trackValue(const MotionTrack&,double time);
Assembly sequencePose(const Assembly&,const Sequence&,double time);
QJsonObject sequenceJson(const Assembly&,const Sequence&);
Sequence sequenceFromJson(const Assembly&,const QJsonObject& object);
Sequence loadSequence(const Assembly&,const QString& path);
void saveSequence(const Assembly&,const Sequence&,const QString& path);
QJsonObject sequenceCli(const QStringList& args);
Assembly robotDemo();
QJsonObject sequenceReport(const Assembly& a,const Sequence& seq,int point,int samples,int other=-1);
void writeSequenceReport(const QJsonObject& report,const QString& path);
}
