#pragma once
#include "graphics/clip_line.hpp"
#include "graphics/rasterize_line.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace graphics {
struct BezierCurve { std::vector<PointD> controlPoints; StrokeStyle stroke{}; };
struct BSplineCurve {
    std::vector<PointD> controlPoints;
    int degree = 3;
    std::vector<double> knots;
    StrokeStyle stroke{};
};
inline PointD curveLerp(PointD a, PointD b, double t) {
    return {(1-t)*a.x+t*b.x,(1-t)*a.y+t*b.y};
}
inline void validateControls(const std::vector<PointD>& points) {
    if(points.size()<2 || points.size()>128) throw std::invalid_argument("控制点数量须为 2..128");
    for(auto p:points) if(!std::isfinite(p.x)||!std::isfinite(p.y)||std::abs(p.x)>1000000||std::abs(p.y)>1000000)
        throw std::invalid_argument("控制点坐标须为有限数，绝对值不超过 1000000");
}
inline std::vector<double> uniformClampedKnots(std::size_t count,int degree) {
    if(count<2 || count>128 || degree<1 || degree>=int(count)) throw std::invalid_argument("次数须为 1..控制点数量减一");
    std::vector<double> u(count+degree+1,0);
    for(std::size_t i=degree+1;i<count;++i) u[i]=double(i-degree)/double(count-degree);
    for(std::size_t i=count;i<u.size();++i) u[i]=1;
    return u;
}
inline void validateBSpline(const BSplineCurve& c) {
    validateControls(c.controlPoints);
    const auto expected=uniformClampedKnots(c.controlPoints.size(),c.degree);
    // This teaching editor uses clamped uniform knots. Keep them explicit in files
    // so reopening preserves the exact definition and malformed data is rejected.
    if(c.knots!=expected) throw std::invalid_argument("B 样条节点须为与控制点及次数匹配的均匀夹持节点");
}
inline PointD evaluateBezier(const std::vector<PointD>& controls,double t) {
    validateControls(controls);
    if(!std::isfinite(t)||t<0||t>1) throw std::invalid_argument("参数须在 0..1 内");
    auto work=controls;
    for(std::size_t n=work.size()-1;n>0;--n)
        for(std::size_t i=0;i<n;++i) work[i]=curveLerp(work[i],work[i+1],t);
    return work.front();
}
namespace curve_detail {
inline PointD deBoor(const BSplineCurve& c,double u) {
    if(u==1) return c.controlPoints.back();
    const int p=c.degree;
    int k=int(std::upper_bound(c.knots.begin(),c.knots.end(),u)-c.knots.begin())-1;
    k=std::clamp(k,p,int(c.controlPoints.size())-1);
    std::vector<PointD> d(c.controlPoints.begin()+k-p,c.controlPoints.begin()+k+1);
    for(int r=1;r<=p;++r) for(int j=p;j>=r;--j) {
        const int i=k-p+j;
        const double a=(u-c.knots[i])/(c.knots[i+p-r+1]-c.knots[i]);
        d[j]=curveLerp(d[j-1],d[j],a);
    }
    return d[p];
}
inline void appendEdge(std::vector<Point>& result,PointD a,PointD b) {
    auto edge=rasterizeLine({int(std::round(a.x)),int(std::round(a.y))},{int(std::round(b.x)),int(std::round(b.y))});
    if(result.size()+edge.size()>100000) throw std::length_error("曲线像素数量超过限制");
    for(auto p:edge) if(result.empty() || p.x!=result.back().x || p.y!=result.back().y) result.push_back(p);
}
}
inline PointD evaluateBSpline(const BSplineCurve& c,double u) {
    validateBSpline(c);
    if(!std::isfinite(u)||u<0||u>1) throw std::invalid_argument("参数须在 0..1 内");
    return curve_detail::deBoor(c,u);
}
inline std::vector<Point> rasterizeBezier(const BezierCurve& c) {
    validateControls(c.controlPoints);
    std::vector<Point> result; std::size_t nodes=0;
    const auto visit=[&](const auto& self,const std::vector<PointD>& controls,int depth)->void {
        if(++nodes>65536 || nodes*controls.size()*controls.size()>32000000) throw std::length_error("曲线细分数量超过限制");
        auto a=controls.front(),b=controls.back(); const double dx=b.x-a.x,dy=b.y-a.y,len2=dx*dx+dy*dy;
        bool flat=true;
        for(auto p:controls) {
            const double t=len2==0?0:std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/len2,0.0,1.0);
            if(std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dy)>0.25) {flat=false;break;}
        }
        if(flat) {curve_detail::appendEdge(result,a,b);return;}
        if(depth==20) throw std::length_error("曲线细分深度超过限制");
        auto work=controls; std::vector<PointD> left{a},right{b};
        for(std::size_t n=work.size()-1;n>0;--n) {
            for(std::size_t i=0;i<n;++i) work[i]=curveLerp(work[i],work[i+1],0.5);
            left.push_back(work.front());right.push_back(work[n-1]);
        }
        std::reverse(right.begin(),right.end()); self(self,left,depth+1);self(self,right,depth+1);
    };
    visit(visit,c.controlPoints,0); return result;
}
inline std::vector<Point> rasterizeBSpline(const BSplineCurve& c) {
    validateBSpline(c);
    // Bound ||C''|| by its derivative control polygon. On each nonzero knot
    // span linear interpolation error is <= max||C''|| * h*h / 8.
    auto d=c.controlPoints;auto knots=c.knots;int p=c.degree;
    double bound=0;
    if(p>=2) {
        for(int order=0;order<2;++order) {
            std::vector<PointD> next;
            for(std::size_t i=0;i+1<d.size();++i) {
                double factor=p/(knots[i+p+1]-knots[i+1]);
                next.push_back({factor*(d[i+1].x-d[i].x),factor*(d[i+1].y-d[i].y)});
            }
            d=std::move(next);knots.erase(knots.begin());knots.pop_back();--p;
        }
        for(auto v:d) bound=std::max(bound,std::hypot(v.x,v.y));
    }
    std::vector<Point> result; std::size_t samples=0;
    auto previous=c.controlPoints.front();
    for(std::size_t k=c.degree;k<c.controlPoints.size();++k) {
        const double a=c.knots[k],b=c.knots[k+1];
        const double required=std::max(1.0,std::ceil((b-a)*std::sqrt(bound/2.0)));
        if(required>65536 || (samples+required)*c.degree*c.degree>16000000)
            throw std::length_error("B 样条采样数量超过限制");
        const int count=int(required);samples+=count;
        for(int j=1;j<=count;++j) {
            auto current=curve_detail::deBoor(c,j==count?b:a+(b-a)*j/count);
            curve_detail::appendEdge(result,previous,current);previous=current;
        }
    }
    return result;
}
}
