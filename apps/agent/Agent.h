#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>
#include <memory>
#include <vector>

namespace zx::ai {
using Json=QJsonObject;
Json object(Json properties={},QStringList required={});
Json str(QString description={},QStringList choices={});
Json num(QString description={});
Json integer(QString description={});
Json boolean(QString description={});
Json array(Json items,int minimum=0,int maximum=256);
void validate(const Json& schema,const QJsonValue& value,const QString& path="arguments");

struct Context {
    QString workspace,blender,freecad,staging,live;
    bool readOnly=false;
    QString input(QString basename) const;
    QString output(QString basename);
    QStringList files() const;
    void publish(Json& result);
private:
    mutable QStringList snapshots;
    QString target;
};

using Handler=std::function<Json(Context&,const Json&)>;
// Publishing a new file and modifying the live desktop have different
// commit points. Never infer desktop permissions from an output argument.
enum class Effect { Read, Publish, View, Edit };
struct Tool {
    QString name,description;
    Json schema;
    Effect effect;
    Handler fn;
    bool readOnly()const{return effect==Effect::Read;}
    bool desktopChange()const{return effect==Effect::View||effect==Effect::Edit;}
};
struct Registry {
    std::vector<Tool> tools;
    void add(QString name,QString description, Json inputSchema, bool writes,Handler fn);
    void add(QString name,QString description, Json inputSchema, Effect effect,Handler fn);
    const Tool* find(const QString& name) const;
    QJsonArray list(bool readOnly) const;
};
QString sha256(const QString& path);
Json anchorField(QString description);
void addDesign(Registry& r);
void addSections(Registry& r);
void addInspection(Registry& r);
void addOperations(Registry& r);
void addRender(Registry& r);
void addCuts(Registry& r);
void addParameters(Registry& r);
void addPattern(Registry& r);
void addLive(Registry& r);
}
