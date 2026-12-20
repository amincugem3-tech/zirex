#include "core/SketchSolver.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace zx;
using enum Rule;
using Points = std::vector<Vec>;
using Rules = std::vector<Constraint>;

void check(bool valid,const char* why) {
    if(!valid) throw std::runtime_error(why);
}
void near(double actual,double expected) {
    if(!(std::abs(actual-expected)<1e-7))
        throw std::runtime_error(std::to_string(actual)+" differs from "+std::to_string(expected));
}
void reject(const Points& points,const Rules& rules) {
    try { solveSketch(points,rules); }
    catch(const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid constraints were accepted.");
}

void linear() {
    check(solveSketch({},{}).dof==0,"Empty draft has free dimensions.");
    const Points points{{1,4},{17,-4},{20,15},{3,14}};
    const auto aligned=solveSketch(points,{{Horizontal,0,1},{Vertical,3,0}});
    check(aligned.dof==6 && !aligned.redundant,"Wrong open draft rank.");
    near(aligned.points[0].x,2); near(aligned.points[3].x,2);
    near(aligned.points[0].y,0); near(aligned.points[1].y,0);
    Rules rectangle{{FixX,0,0,-10},{FixY,0,0,1},{Horizontal,0,1},{Vertical,1,2},
                    {Horizontal,2,3},{Vertical,3,0},{DeltaX,0,1,60},{DeltaY,3,0,-30}};
    auto solved=solveSketch(points,rectangle);
    check(solved.dof==0 && !solved.redundant,"Rectangle should be fully constrained.");
    near(solved.points[2].x,50); near(solved.points[2].y,31);
    near(points[2].x,20);
    rectangle[6].value=80;
    rectangle.push_back({DeltaX,3,2,80});
    rectangle.push_back({Length,0,2,std::hypot(80.,30.)});
    solved=solveSketch(solved.points,rectangle);
    check(!solved.dof && solved.redundant==2,"Dependent constraints changed rank.");
    near(solved.points[2].x,70); near(solved.points[3].x,-10);
    near(solved.points[1].y,1);
    rectangle[6].value=75;
    reject(points,rectangle);
}

void lengths() {
    const auto loose=solveSketch({{0,0},{6,8}},{{Length,0,1,20},{Length,1,0,20}});
    check(loose.dof==3 && loose.redundant==1,"Length rank mismatch.");
    near(loose.points[0].x,-3); near(loose.points[1].y,12);
    const auto negative=solveSketch({{1,1},{4,-8}},{{FixX,0,0,1},{FixY,0,0,1},
        {DeltaX,0,1,3},{Length,0,1,5}});
    near(negative.points[1].y,-3);

    Rules triangle{{FixX,0,0,0},{FixY,0,0,0},{Horizontal,0,1},
                   {Length,0,1,30},{Length,0,2,40},{Length,1,2,50}};
    for(double y:{-15.,0.,15.}) {
        auto solved=solveSketch({{0,0},{28,1},{12,y}},triangle);
        check(!solved.dof && !solved.redundant,"Triangle should be rigid.");
        near(solved.points[1].x,30); near(solved.points[2].x,0);
        near(std::abs(solved.points[2].y),40);
        if(y) check(solved.points[2].y*y>0,"Triangle branch flipped.");
        auto again=solveSketch(solved.points,triangle);
        near(again.points[2].x,solved.points[2].x);
        near(again.points[2].y,solved.points[2].y);
    }
    const auto tangent=solveSketch({{0,0},{2,4}},{{FixX,0,0,0},{FixY,0,0,0},
        {FixX,1,1,5},{Length,0,1,5}});
    near(tangent.points[1].y,0);
    check(tangent.dof==1 && tangent.redundant==1,"Expected singular tangent rank.");
    triangle.back().value=80;
    reject({{0,0},{28,1},{12,15}},triangle);
}

void invalid() {
    const Points points{{0,0},{3,4}};
    const double nan=std::numeric_limits<double>::quiet_NaN();
    reject(points,{{Horizontal,0,-1}});
    reject(points,{{Vertical,0,2}});
    reject(points,{{Rule(200),0,1}});
    reject(points,{{Length,1,1,1}});
    reject(points,{{FixX,0,1,2}});
    reject(points,{{Horizontal,0,1,2}});
    reject(points,{{DeltaY,0,1,nan}});
    reject(points,{{Length,0,1,0}});
    reject(points,{{Length,0,1,5},{Length,0,1,6}});
    reject(points,{{Length,0,1,5},{DeltaX,0,1,6}});
    reject(points,{{FixY,0,0,0},{FixY,1,1,1},{Horizontal,0,1}});
    reject(points,{{FixX,0,0,10000},{DeltaX,0,1,1}});
    reject({{0,0,1}},{});
    reject({{0,nan}},{});
    reject(Points(257),{});
    reject(points,Rules(513,{Horizontal,0,1}));
}

void capacity() {
    Points points(256);
    Rules rules{{FixX,0,0,0},{FixY,0,0,1}};
    for(int i=1;i<256;++i) {
        points[i].x=i*.9;
        rules.push_back({Horizontal,i-1,i});
        rules.push_back({Length,i-1,i,1});
    }
    const auto line=solveSketch(points,rules);
    check(!line.dof && !line.redundant,"Length chain rank mismatch.");
    near(line.points.back().x,255); near(line.points.back().y,1);
}
}
int main() {
    try {
        linear();
        lengths();
        invalid();
        capacity();
        std::cout<<"Sketch solver passed\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"Sketch solver failed: "<<e.what()<<'\n';
        return 1;
    }
}
