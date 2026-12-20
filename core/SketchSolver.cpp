#include "core/SketchSolver.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

namespace zx {
namespace {
constexpr double limit = 10000;
constexpr double tolerance = 1e-8; // mm
using Values = std::vector<double>;

[[noreturn]] void reject(int index, const char* reason) {
    throw std::runtime_error("Constraint " + std::to_string(index+1) + ": " + reason);
}

struct Link { int to, rule; double offset; };
struct Variable {
    double start, low, high, scale;
};

// Each node is one X or Y coordinate. An arc specifies to = from + offset.
// Every connected component gets one translation, except the one containing
// the datum. Initial translations minimize total squared vertex movement.
struct Layout {
    int datum;
    std::vector<std::vector<Link>> graph;
    std::vector<int> group;
    Values offset;
    std::vector<Variable> vars;
    std::vector<int> lengths;

    Layout(const std::vector<Vec>& points, const std::vector<Constraint>& rules)
        : datum(2*int(points.size())), graph(datum+1), group(datum+1,-1), offset(datum+1) {
        for(int i=0; i<int(rules.size()); ++i) {
            const auto [rule,a,b,d]=rules[i];
            if(a<0 || b<0 || a>=int(points.size()) || b>=int(points.size()))
                reject(i,"Missing vertex.");
            const bool fixed=rule==Rule::FixX || rule==Rule::FixY;
            if(fixed!=(a==b))
                reject(i,fixed?"Fix a single vertex.":"Choose two different vertices.");
            if(!std::isfinite(d)) reject(i,"Expected a finite dimension.");
            int u=2*a, v=2*b;
            switch(rule) {
            case Rule::FixX: case Rule::FixY:
                if(std::abs(d)>limit) reject(i,"Fixed coordinate exceeds +/-10000 mm.");
                u=datum;
                if(rule==Rule::FixY) ++v;
                break;
            case Rule::Vertical: case Rule::Horizontal:
                if(d!=0) reject(i,"Alignment requires a zero offset.");
                if(rule==Rule::Horizontal) { ++u; ++v; }
                break;
            case Rule::DeltaX: case Rule::DeltaY:
                if(std::abs(d)>2*limit) reject(i,"Offset exceeds the sketch extent.");
                if(rule==Rule::DeltaY) { ++u; ++v; }
                break;
            case Rule::Length:
                if(!(d>0 && d<=std::hypot(2*limit,2*limit)))
                    reject(i,"Length must be positive and fit the sketch extent.");
                lengths.push_back(i);
                continue;
            default: reject(i,"Unknown sketch constraint.");
            }
            graph[u].push_back({v,i,d});
            graph[v].push_back({u,i,-d});
        }

        // Process the datum first so all fixed coordinates use group zero.
        for(int root=datum; root>=0; --root) {
            if(group[root]!=-1) continue;
            group[root]=int(vars.size());
            std::vector<int> queue{root};
            double sum=0, low=-limit, high=limit;
            for(std::size_t k=0; k<queue.size(); ++k) {
                const int u=queue[k];
                if(u!=datum) {
                    const auto p=points[u/2];
                    sum+=(u%2?p.y:p.x)-offset[u];
                    low=std::max(low,-limit-offset[u]);
                    high=std::min(high,limit-offset[u]);
                }
                for(auto edge:graph[u]) {
                    const int v=edge.to;
                    const double target=offset[u]+edge.offset;
                    if(group[v]==-1) {
                        group[v]=group[root];
                        offset[v]=target;
                        queue.push_back(v);
                    } else if(std::abs(offset[v]-target)>tolerance) {
                        reject(edge.rule,"Conflicting alignment, offset or fixed coordinate.");
                    }
                }
            }
            if(low>high+tolerance || (root==datum && (low>tolerance || high<-tolerance)))
                throw std::runtime_error("Constrained coordinates exceed +/-10000 mm.");
            if(low>high) low=high;
            const double n=double(queue.size());
            if(root==datum) vars.push_back({0,0,0,0});
            else vars.push_back({std::clamp(sum/n,low,high),low,high,1/std::sqrt(n)});
        }
    }
    double position(const Values& x, int node) const {
        return x[group[node]]+offset[node];
    }
};

// A length can involve at most four translation variables.
struct Row {
    double error=0;
    int count=0;
    std::array<int,4> id{};
    std::array<double,4> coefficient{};
    void add(int i, double value) {
        if(i && value!=0) {
            id[count]=i;
            coefficient[count++]=value;
        }
    }
    double product(const Values& x) const {
        double result=0;
        for(int i=0; i<count; ++i) result+=coefficient[i]*x[id[i]];
        return result;
    }
    void accumulate(Values& x, double factor) const {
        for(int i=0; i<count; ++i) x[id[i]]+=coefficient[i]*factor;
    }
};

struct System {
    std::vector<Row> rows;
    double cost=0, worst=0;
    int worstIndex=-1;

    System(const Layout& l, const std::vector<Constraint>& rules, const Values& x, bool physical=false) {
        rows.reserve(l.lengths.size());
        for(int index:l.lengths) {
            const auto& rule=rules[index];
            const int a=2*rule.a, b=2*rule.b;
            const double dx=l.position(x,b)-l.position(x,a);
            const double dy=l.position(x,b+1)-l.position(x,a+1);
            const double distance=std::hypot(dx,dy);
            const bool freeX=l.group[a]!=l.group[b], freeY=l.group[a+1]!=l.group[b+1];
            auto& row=rows.emplace_back();
            row.error=distance-rule.value;
            double ux=distance?dx/distance:1, uy=distance?dy/distance:0;
            if(!freeX && !freeY && std::abs(row.error)>tolerance)
                reject(index,"Length conflicts with the fixed offsets.");
            if(!physical && freeX!=freeY) {
                // With one fixed separation, solve directly for the other.
                // This also handles a tangent circle where d(length)/dx = 0.
                const double fixed=std::abs(freeX?dy:dx), varying=freeX?dx:dy;
                if(fixed>rule.value+tolerance) reject(index,"Length is shorter than a fixed offset.");
                const double target=std::sqrt(std::max(0.,(rule.value-fixed)*(rule.value+fixed)));
                row.error=varying-std::copysign(target,varying);
                ux=freeX?1:0; uy=freeY?1:0;
            }
            auto derivative=[&](int node,double factor){
                const int i=l.group[node];
                row.add(i,factor*l.vars[i].scale);
            };
            if(freeX) { derivative(a,-ux); derivative(b,ux); }
            if(freeY) { derivative(a+1,-uy); derivative(b+1,uy); }
            cost+=row.error*row.error;
            if(std::abs(row.error)>worst) { worst=std::abs(row.error); worstIndex=index; }
        }
    }
};

double dot(const Values& a,const Values& b) {
    return std::inner_product(a.begin(),a.end(),b.begin(),0.);
}

// Damped Gauss-Newton. Conjugate gradients only need J and its transpose
// applied to vectors, avoiding dense factorization for every drag update.
Values step(const System& system,int n,double damping) {
    Values r(n), result(n), product(n);
    for(const auto& row:system.rows) row.accumulate(r,-row.error);
    Values p=r;
    double norm=dot(r,r), goal=norm*1e-20;
    for(int iter=0; iter<n && norm>goal; ++iter) {
        for(int j=0; j<n; ++j) product[j]=damping*p[j];
        for(const auto& row:system.rows) row.accumulate(product,row.product(p));
        const double alpha=norm/dot(p,product);
        for(int j=0; j<n; ++j) { result[j]+=alpha*p[j]; r[j]-=alpha*product[j]; }
        const double next=dot(r,r);
        for(int j=0; j<n; ++j) p[j]=r[j]+(next/norm)*p[j];
        norm=next;
    }
    return result;
}

Values fit(const Layout& l,const std::vector<Constraint>& rules) {
    Values start;
    for(auto var:l.vars) start.push_back(var.start);
    if(l.lengths.empty()) return start;
    const auto initial=System(l,rules,start);
    if(initial.worst<=tolerance) return start;
    int conflict=initial.worstIndex;
    double best=initial.cost;
    for(int trial=0; trial<4; ++trial) {
        Values x=start;
        // A straight chain may have no first-order motion towards a triangle.
        // Retry with deterministic transverse offsets only on unsatisfied links.
        if(trial) {
            for(std::size_t k=0; k<l.lengths.size(); ++k) {
                if(std::abs(initial.rows[k].error)<=tolerance) continue;
                const auto& c=rules[l.lengths[k]];
                for(int node:{2*c.a,2*c.a+1,2*c.b,2*c.b+1}) {
                    int i=l.group[node];
                    auto v=l.vars[i];
                    double delta=c.value*(trial==3?0.35:0.02)*std::sin((i+1)*1.77+trial*2.15);
                    x[i]=std::clamp(start[i]+delta,v.low,v.high);
                }
            }
        }
        auto system=System(l,rules,x);
        double damping=1e-5;
        for(int iter=0; iter<80; ++iter) {
            if(system.worst<=tolerance) return x;
            const auto change=step(system,int(x.size()),damping);
            Values next=x;
            for(std::size_t i=1; i<x.size(); ++i) {
                auto v=l.vars[i];
                next[i]=std::clamp(x[i]+v.scale*change[i],v.low,v.high);
            }
            System candidate(l,rules,next);
            if(candidate.cost<system.cost) {
                x.swap(next);
                system=std::move(candidate);
                if(system.cost<best) { best=system.cost; conflict=system.worstIndex; }
                damping=std::max(1e-12,damping*0.2);
            } else {
                damping*=10;
                if(damping>1e5) break;
            }
        }
        if(system.worst<=tolerance) return x;
    }
    reject(conflict,"Length solver did not converge. Check dimensions or move a vertex first.");
}

// Rank of the physical length gradients in the linear system's nullspace.
// A repeated or dependent dimension must not consume another degree of freedom.
int rank(const System& system, int n) {
    std::vector<Values> basis;
    std::vector<int> pivots;
    for(const auto& row:system.rows) {
        Values v(n);
        row.accumulate(v,1);
        for(std::size_t i=0; i<basis.size(); ++i) {
            const auto factor=v[pivots[i]];
            if(factor!=0) for(int j=1; j<n; ++j) v[j]-=factor*basis[i][j];
        }
        int pivot=0;
        for(int j=1; j<n; ++j) if(std::abs(v[j])>std::abs(v[pivot])) pivot=j;
        const double scale=v[pivot];
        if(std::abs(scale)<1e-8) continue;
        for(auto& d:v) d/=scale;
        pivots.push_back(pivot);
        basis.push_back(std::move(v));
    }
    return int(basis.size());
}
} // namespace

SolvedSketch solveSketch(const std::vector<Vec>& points,const std::vector<Constraint>& rules) {
    if(points.size()>256 || rules.size()>512)
        throw std::runtime_error("Use up to 256 points and 512 constraints.");
    for(auto p:points) if(!(std::abs(p.x)<=limit && std::abs(p.y)<=limit && p.z==0))
        throw std::runtime_error("Sketch points must lie on XY within +/-10000 mm.");
    const Layout layout(points,rules);
    const auto x=fit(layout,rules);
    const System final(layout,rules,x,true);
    if(final.worst>tolerance) reject(final.worstIndex,"Length outside solve tolerance.");
    const int dof=int(x.size())-1-rank(final,int(x.size()));
    SolvedSketch out{points,dof,int(rules.size())-int(2*points.size())+dof};
    for(int i=0; i<int(points.size()); ++i) {
        out.points[i].x=std::clamp(layout.position(x,2*i),-limit,limit);
        out.points[i].y=std::clamp(layout.position(x,2*i+1),-limit,limit);
    }
    return out;
}
}
