#include "Variants.h"
#include <QSet>
#include <algorithm>
#include <stdexcept>

namespace zx {
namespace {
void require(bool ok,const QString& error){
    if(!ok)throw std::runtime_error(error.toStdString());
}
}

// Sum component volumes, including any interference, as in assemblyStats.
// Avoid copying an entire compound mesh for each design under consideration.
void addBuildMetrics(QJsonObject& row,const Build& model) {
    auto low=model.world.front()->low, high=model.world.front()->high;
    double volume=0;
    for(const auto& body:model.world){
        volume+=body->volume;
        low.x=std::min(low.x,body->low.x);
        low.y=std::min(low.y,body->low.y);
        low.z=std::min(low.z,body->low.z);
        high.x=std::max(high.x,body->high.x);
        high.y=std::max(high.y,body->high.y);
        high.z=std::max(high.z,body->high.z);
    }
    row["massG"]=model.mass;
    row["volumeSumMm3"]=volume;
    row["lowMm"]=QJsonArray{low.x,low.y,low.z};
    row["highMm"]=QJsonArray{high.x,high.y,high.z};
    row["sizeMm"]=QJsonArray{high.x-low.x,high.y-low.y,high.z-low.z};
}

Assembly applyVariant(const Assembly& source,const QJsonArray& values){
    require(values.size()>=1&&values.size()<=64,"Use 1 to 64 input values.");
    auto copy=source;
    QSet<QString> edited;
    for(auto item:values){
        const auto entry=item.toObject();
        auto name=entry["name"].toString();
        require(entry.size()==2&&entry["value"].isDouble()&&!name.isEmpty(),"Use name and numeric value for each input.");
        require(!edited.contains(name),"Duplicate input "+name+".");
        edited.insert(name);
        auto it=std::find_if(copy.parameters.begin(),copy.parameters.end(),[&](const Parameter& p){return p.name==name;});
        require(it!=copy.parameters.end(),"Unknown input "+name+".");
        require(it->expression.isEmpty(),"Cannot override derived parameter "+name+".");
        it->value=entry["value"].toDouble();
    }
    updateParameters(copy);
    return copy;
}

QJsonObject evaluateVariants(const Assembly& source,const QJsonArray& candidates,int a,int b){
    require(candidates.size()>=1&&candidates.size()<=16,"Use 1 to 16 variants.");
    require((!a&&!b)||(a>0&&b>0&&a!=b&&std::max(a,b)<=int(source.parts.size())),
            "Choose two distinct, existing component IDs.");
    QSet<QString> names;
    for(auto candidate:candidates){
        auto name=candidate.toObject()["name"].toString().trimmed();
        require(!name.isEmpty()&&name.size()<=64&&!names.contains(name),
                "Give each variant a distinct, non-empty name of at most 64 characters.");
        names.insert(name);
    }

    int failed=0;
    Build cache;
    QJsonArray rows;
    for(auto candidate:candidates){
        const auto variant=candidate.toObject();
        QJsonObject row=variant;
        try {
            // Always start from the input design. The cache only reuses
            // identical local geometry, never prior overrides or poses.
            auto copy=applyVariant(source,variant["values"].toArray());
            cache=rebuild(copy,&cache);
            if(a){
                auto contact=inspectPair(*cache.world[a-1],*cache.world[b-1]);
                row["pair"]=QJsonObject{{"a",a},{"b",b},{"state",pairState(contact)},
                                 {"gapMm",contact.distance},{"overlapMm3",contact.volume}};
            }
            addBuildMetrics(row,cache);
            row["parameters"]=parameterRows(copy);
            row["ok"]=true;
        }catch(const std::exception& e){
            ++failed;
            row["ok"]=false;
            row["error"]=QString::fromUtf8(e.what()).left(2048);
        }
        rows.append(row);
    }
    return {{"baseParameters",parameterRows(source)},{"rows",rows},{"complete",failed==0},{"succeeded",int(rows.size())-failed},{"failed",failed}};
}
}
