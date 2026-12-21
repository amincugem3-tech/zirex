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
    QString workspace,blender,freecad,staging;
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
struct Tool {
    QString name,description;
    Json schema;
    bool writes;
    Handler fn;
};
struct Registry {
    std::vector<Tool> tools;
    void add(QString name,QString description, Json inputSchema, bool writes,Handler fn);
    const Tool* find(const QString& name) const;
    QJsonArray list(bool readOnly) const;
};
QString sha256(const QString& path);
void addDesign(Registry& r);
void addInspection(Registry& r);
void addOperations(Registry& r);
void addRender(Registry& r);
}
