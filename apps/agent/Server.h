#pragma once
#include "Agent.h"
#include <atomic>
#include <QJsonDocument>

namespace zx::ai {
struct Config {
    QString workspace,blender,freecad,live;
    bool readOnly=false;
};
inline QByteArray compact(const Json& j){return QJsonDocument(j).toJson(QJsonDocument::Compact);}
inline Json failure(const QString& s){return {{"ok",false},{"error",s}};}
constexpr int requestLimit=2*1024*1024;
constexpr int responseLimit=12*1024*1024;
Json invoke(const Registry&,const Config&,const QString&,const Json&,const std::atomic_bool* cancel=nullptr);
int serve(const Registry&,const Config&);
}
