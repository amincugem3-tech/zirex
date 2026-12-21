#include "adapters/MassProperties.h"
#include "Kernel.h"

#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Trsf.hxx>
#include <math_Jacobi.hxx>

#include <QJsonArray>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace zx {
namespace {
using Triple = std::array<double,3>;
struct Contribution {
    double mass;
    Triple center;
    gp_Mat inertia;
};

double checked(double n){
    if (!std::isfinite(n)) throw std::runtime_error("Non-finite mass properties.");
    return n;
}
QJsonArray vectorJson(const Triple& v){
    return {checked(v[0]), checked(v[1]), checked(v[2])};
}

Contribution integrate(const Geometry& g, double rho, double& totalVolume){
    if (!g.valid || !g.solid || g.solid->shape.IsNull() || !(rho>0))
        throw std::runtime_error("Mass analysis requires a closed body with positive density.");

    // OCCT resets its integration reference to the root shape's location.
    // Recenter each B-rep near zero under an identity compound so its central
    // inertia never comes from subtracting world-scale quantities.
    const Triple anchor{std::midpoint(g.low.x,g.high.x),std::midpoint(g.low.y,g.high.y),
                        std::midpoint(g.low.z,g.high.z)};
    gp_Trsf move;
    move.SetTranslation(gp_Vec(-anchor[0],-anchor[1],-anchor[2]));
    BRep_Builder builder;
    TopoDS_Compound local;
    builder.MakeCompound(local);
    builder.Add(local,g.solid->shape.Moved(TopLoc_Location(move)));
    GProp_GProps props;
    BRepGProp::VolumeProperties(local,props,1.e-11,true);
    const double volume=checked(props.Mass());
    if (volume<=0 || std::abs(volume-g.volume)>1.e-8+1.e-5*g.volume)
        throw std::runtime_error("The integrated volume disagrees with the part volume.");
    totalVolume+=volume;
    const auto p=props.CentreOfMass();
    Triple c{anchor[0]+p.X(),anchor[1]+p.Y(),anchor[2]+p.Z()};
    const double gramsPerMm3=rho/1000.;
    return {checked(volume*gramsPerMm3),c,props.MatrixOfInertia().Multiplied(gramsPerMm3)};
}
}

QJsonObject massProperties(const Assembly& a,const Build& b){
    if (a.parts.empty()||b.world.size()!=a.parts.size())
        throw std::runtime_error("Rebuild the assembly before measuring its mass.");
    try {
        std::vector<Contribution> bodies;
        QJsonArray rows;
        Triple cm{};
        double total=0,volume=0;
        for (size_t i=0;i<a.parts.size();++i) {
            if (!b.world[i]) throw std::runtime_error("Missing component geometry.");
            auto body=integrate(*b.world[i],a.parts[i].density,volume);
            total=checked(total+body.mass);
            // Online weighted mean uses differences, even for distant origins.
            for (int j=0;j<3;++j) cm[j]+=(body.center[j]-cm[j])*(body.mass/total);
            rows.append(QJsonObject{{"id",int(i+1)},{"massG",body.mass},{"centerMm",vectorJson(body.center)}});
            bodies.push_back(body);
        }

        // Parallel-axis theorem in world axes at the assembly center of mass.
        // Sum the two transverse squares directly to retain thin-body moments.
        math_Matrix tensor(1,3,1,3,0.);
        for (const auto& body:bodies) {
            Triple d{};
            for (int i=0;i<3;++i) d[i]=body.center[i]-cm[i];
            for (int i=0;i<3;++i) {
                const double u=d[(i+1)%3], v=d[(i+2)%3];
                for (int j=i;j<3;++j) {
                    const double transfer=i==j ? u*u+v*v : -d[i]*d[j];
                    tensor(i+1,j+1)+=body.inertia.Value(i+1,j+1)+body.mass*transfer;
                    tensor(j+1,i+1)=tensor(i+1,j+1);
                }
            }
        }
        QJsonArray matrix;
        for (int i=1;i<=3;++i)
            matrix.append(vectorJson({tensor(i,1),tensor(i,2),tensor(i,3)}));
        const double scale=std::max({tensor(1,1),tensor(2,2),tensor(3,3)});
        if (scale<=0) throw std::runtime_error("Invalid inertia tensor.");
        tensor.Multiply(1./scale);
        math_Jacobi eigen(tensor);
        if (!eigen.IsDone()) throw std::runtime_error("Principal moments could not be resolved.");
        Triple principal{};
        for (int i=0;i<3;++i) principal[i]=checked(eigen.Value(i+1)*scale);
        std::sort(principal.begin(),principal.end());
        if (principal.front()<=0 || principal[2]>principal[0]+principal[1]+1.e-6*scale)
            throw std::runtime_error("Inconsistent inertia tensor. Check the solid geometry.");
        return {{"massG",total},{"volumeMm3",checked(volume)},{"centerMm",vectorJson(cm)},
                {"inertiaGmm2",matrix},{"principalGmm2",vectorJson(principal)},{"parts",rows}};
    } catch (const Standard_Failure& e) {
        const auto* detail=e.GetMessageString();
        throw std::runtime_error(std::string("Mass calculation failed. ")+(detail?detail:"Check the geometry."));
    }
}
}
