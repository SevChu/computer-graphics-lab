#include "graphics/scene.hpp"
#include "graphics/rasterize_line.hpp"
#include "graphics/rasterize_arc.hpp"
#include "graphics/rasterize_stroke.hpp"
#include "graphics/scan_convert_polygon.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <unordered_set>

namespace graphics {
namespace {
Point pixel(PointD p) {
    const double x = std::round(p.x), y = std::round(p.y);
    if (!std::isfinite(x) || !std::isfinite(y) || x < std::numeric_limits<int>::min()
        || x > std::numeric_limits<int>::max() || y < std::numeric_limits<int>::min()
        || y > std::numeric_limits<int>::max()) throw std::invalid_argument("坐标超出整数范围");
    return {static_cast<int>(x), static_cast<int>(y)};
}
bool fullCircle(const ArcSegment& arc) {
    constexpr double tau = 6.28318530717958647692;
    const double start = std::fmod(arc.startAngleRad, tau);
    const double end = std::fmod(arc.endAngleRad, tau);
    return std::fabs(std::remainder(start - end, tau)) < 1e-9;
}
constexpr double tau = 6.28318530717958647692;
double positiveAngle(double angle) {
    auto result=std::fmod(angle,tau); return result<0 ? result+tau : result;
}
PointD arcCentroid(PointD center, double radius, double start, double sweep) {
    const double half=sweep/2;
    const double factor=std::abs(half)<1e-12 ? 1 : std::sin(half)/half;
    return {center.x+radius*factor*std::cos(start+half),
            center.y-radius*factor*std::sin(start+half)};
}
PointD localCentroid(const Geometry& geometry) {
    return std::visit([](const auto& g) -> PointD {
        using T=std::decay_t<decltype(g)>;
        if constexpr (std::is_same_v<T,LineSegment>)
            return {(double(g.start.x)+g.end.x)/2,(double(g.start.y)+g.end.y)/2};
        else if constexpr (std::is_same_v<T,ArcSegment>) {
            if(fullCircle(g)) return {double(g.center.x),double(g.center.y)};
            return arcCentroid({double(g.center.x),double(g.center.y)},g.radius,
                               std::fmod(g.startAngleRad,tau),positiveAngle(std::fmod(g.endAngleRad,tau)-std::fmod(g.startAngleRad,tau)));
        } else if constexpr (std::is_same_v<T,ArcByEndpoints>) {
            const double dx=double(g.end.x)-g.start.x,dy=double(g.end.y)-g.start.y;
            const double chord=std::hypot(dx,dy), half=chord/2;
            const double h=std::sqrt(std::max(0.0,g.radius*g.radius-half*half));
            const PointD c{(double(g.start.x)+g.end.x)/2-g.side*h*dy/chord,
                           (double(g.start.y)+g.end.y)/2+g.side*h*dx/chord};
            return arcCentroid(c,g.radius,std::atan2(c.y-g.start.y,g.start.x-c.x),
                               -g.side*2*std::asin(std::min(1.0,half/g.radius)));
        } else if constexpr (std::is_same_v<T,ArcThroughThreePoints>) {
            const double ax=double(g.end.x)-g.start.x,ay=double(g.end.y)-g.start.y;
            const double bx=double(g.through.x)-g.start.x,by=double(g.through.y)-g.start.y;
            const double det=ax*by-ay*bx,u=(ax*ax+ay*ay)/2,v=(bx*bx+by*by)/2;
            const PointD c{g.start.x+(u*by-ay*v)/det,g.start.y+(ax*v-u*bx)/det};
            const double start=std::atan2(c.y-g.start.y,g.start.x-c.x);
            double sweep=positiveAngle(std::atan2(c.y-g.end.y,g.end.x-c.x)-start);
            if(positiveAngle(std::atan2(c.y-g.through.y,g.through.x-c.x)-start)>sweep+1e-9) sweep-=tau;
            return arcCentroid(c,std::hypot(g.start.x-c.x,g.start.y-c.y),start,sweep);
        } else if constexpr (std::is_same_v<T,Polygon>) {
            // Relative coordinates avoid cancellation for a small far-away polygon.
            const auto origin=g.vertices.front();
            long double crossSum=0,x=0,y=0;
            for(std::size_t i=0;i<g.vertices.size();++i) {
                const auto a=g.vertices[i],b=g.vertices[(i+1)%g.vertices.size()];
                const long double ax=static_cast<long double>(a.x)-origin.x,ay=static_cast<long double>(a.y)-origin.y;
                const long double bx=static_cast<long double>(b.x)-origin.x,by=static_cast<long double>(b.y)-origin.y;
                const auto cross=ax*by-ay*bx; crossSum+=cross; x+=(ax+bx)*cross; y+=(ay+by)*cross;
            }
            if(crossSum==0) throw std::invalid_argument("零面积多边形没有面积重心");
            return {origin.x+double(x/(3*crossSum)),origin.y+double(y/(3*crossSum))};
        } else if constexpr (std::is_same_v<T,RegionFill>) {
            long double weight=0,x=0,y=0;
            for(auto s:g.spans) {
                const long double n=static_cast<long double>(s.xEnd)-s.xBegin;
                weight+=n; x+=n*(static_cast<long double>(s.xBegin)+s.xEnd-1)/2; y+=n*s.y;
            }
            return weight ? PointD{double(x/weight),double(y/weight)} : PointD{double(g.seed.x),double(g.seed.y)};
        } else if constexpr (std::is_same_v<T,BezierCurve>) {
            // Arc-length centroid of a 512-segment de Casteljau approximation.
            long double weight=0,x=0,y=0; auto previous=g.controlPoints.front();
            for(int step=1;step<=512;++step) {
                const double t=step/512.0; auto work=g.controlPoints;
                for(std::size_t n=work.size()-1;n>0;--n)
                    for(std::size_t i=0;i<n;++i) work[i]={(1-t)*work[i].x+t*work[i+1].x,(1-t)*work[i].y+t*work[i+1].y};
                const auto p=work.front(); const double length=std::hypot(p.x-previous.x,p.y-previous.y);
                weight+=length; x+=length*(p.x+previous.x)/2; y+=length*(p.y+previous.y)/2; previous=p;
            }
            return weight ? PointD{double(x/weight),double(y/weight)} : previous;
        } else throw std::invalid_argument("裁剪参考框不参与变换");
    },geometry);
}
// Subdivide in floating point with de Casteljau. Flatness bounds the distance
// to the chord; distance to the segment also catches collinear overshoots.
std::vector<Point> bezierPixels(const BezierCurve& curve) {
    if (curve.controlPoints.size() < 2 || curve.controlPoints.size() > 128)
        throw std::invalid_argument("Bezier 控制点数量须为 2..128");
    for (auto p : curve.controlPoints) (void)pixel(p);
    std::vector<Point> points;
    std::size_t nodes = 0;
    const auto visit = [&](const auto& self, const std::vector<PointD>& controls, int depth) -> void {
        if (++nodes > 65536) throw std::length_error("Bezier subdivision limit");
        const auto a = controls.front(), b = controls.back();
        const double dx = b.x - a.x, dy = b.y - a.y, len2 = dx*dx + dy*dy;
        bool flat = true;
        for (auto p : controls) {
            const double t = len2 == 0 ? 0 : std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/len2, 0.0, 1.0);
            if (std::hypot(p.x-a.x-t*dx, p.y-a.y-t*dy) > 0.25) { flat = false; break; }
        }
        if (flat) {
            auto edge = rasterizeLine(pixel(a), pixel(b));
            if (points.size() + edge.size() > 100000) throw std::length_error("Bezier pixel limit");
            for (auto p : edge) if (points.empty() || p.x != points.back().x || p.y != points.back().y) points.push_back(p);
            return;
        }
        if (depth == 20) throw std::length_error("Bezier subdivision depth limit");
        auto work = controls;
        std::vector<PointD> left{work.front()}, right{work.back()};
        for (std::size_t n = work.size()-1; n > 0; --n) {
            for (std::size_t i=0; i<n; ++i) work[i] = {0.5*work[i].x+0.5*work[i+1].x, 0.5*work[i].y+0.5*work[i+1].y};
            left.push_back(work.front()); right.push_back(work[n-1]);
        }
        std::reverse(right.begin(), right.end());
        self(self, left, depth+1); self(self, right, depth+1);
    };
    visit(visit, curve.controlPoints, 0);
    return points;
}
}
Scene::Scene(int width, int height) : width_(width), height_(height) {
    if (width <= 0 || height <= 0) throw std::invalid_argument("Invalid scene dimensions");
}
SceneState Scene::snapshot() const {
    SceneState state{width_, height_, nextId_, objects_, {}, selected_};
    for (const auto& c : clipped_) state.clipped.push_back({c.id, c.line, c.transform});
    return state;
}
void Scene::restore(const SceneState& state, bool preserveIdHighWater) {
    if (state.width != width_ || state.height != height_ || state.nextId == 0)
        throw std::invalid_argument("文档画布尺寸或对象编号无效");
    Scene prepared(width_, height_);
    std::unordered_set<ObjectId> ids;
    std::size_t cachePoints = 0;
    const auto checkBudget = [&](const Raster& raster) {
        for (const auto& layer : raster.layers) cachePoints += layer.pixels.size() + layer.boundary.size() + layer.spans.size();
        if (cachePoints > 16000000) throw std::length_error("文档图形总量超出限制");
    };
    if (state.objects.size() > 10000) throw std::length_error("文档对象过多");
    for (const auto& object : state.objects) {
        if (!object.id || object.id >= state.nextId || !ids.insert(object.id).second)
            throw std::invalid_argument("文档对象编号重复或无效");
        auto raster = prepared.rasterize(object.geometry,object.transform); checkBudget(raster);
        prepared.objects_.push_back(object); prepared.rasters_.push_back(std::move(raster));
    }
    ids.clear();
    for (const auto& c : state.clipped) {
        const auto* original = prepared.find(c.id);
        if (!original || !std::holds_alternative<LineSegment>(original->geometry) || !ids.insert(c.id).second)
            throw std::invalid_argument("裁剪引用无效");
        if(!c.transform.finite() || c.transform.det()==0) throw std::invalid_argument("裁剪结果矩阵必须为有限数值的可逆变换");
        auto raster = c.line ? prepared.rasterize(*c.line,c.transform) : Raster{}; checkBudget(raster);
        prepared.clipped_.push_back({c.id, c.line, std::move(raster),c.transform});
    }
    prepared.select(state.selection);
    prepared.nextId_ = preserveIdHighWater ? std::max(nextId_, state.nextId) : state.nextId;
    prepared.revision_ = revision_ + 1;
    *this = std::move(prepared);
}
Scene::Raster Scene::rasterize(const Geometry& geometry) const {
    Raster result;
    const auto stroke = [&](const std::vector<Point>& path, StrokeStyle style, bool closed = false) {
        Layer layer;
        layer.pixels = rasterizeStroke(path, style, closed);
        layer.color = style.color;
        style.lineStyle = LineStyle::Solid;
        layer.boundary = rasterizeStroke(path, style, closed);
        result.stats.coverage += layer.pixels.size();
        result.layers.push_back(std::move(layer));
    };
    std::visit([&](const auto& shape) {
        using T = std::decay_t<decltype(shape)>;
        if constexpr (std::is_same_v<T, LineSegment>) stroke(rasterizeLine(shape.start, shape.end), shape.stroke);
        else if constexpr (std::is_same_v<T, ArcSegment>)
            stroke(rasterizeArc(shape.center, shape.radius, shape.startAngleRad, shape.endAngleRad), shape.stroke, fullCircle(shape));
        else if constexpr (std::is_same_v<T, ArcByEndpoints> || std::is_same_v<T, ArcThroughThreePoints>)
            stroke(rasterizeArc(shape), shape.stroke);
        else if constexpr (std::is_same_v<T, Polygon>) {
            auto path = rasterizePolygonPath(shape.vertices);
            if (shape.fill.enabled) {
                Layer fill;
                fill.color = shape.fill.color; fill.eraseBoundary = true;
                fill.spans = scanConvertPolygon(shape.vertices, {0,0,width_,height_});
                result.stats.spans = fill.spans.size();
                for (auto span : fill.spans) result.stats.filled += span.xEnd - span.xBegin;
                result.layers.push_back(std::move(fill));
            }
            stroke(path, shape.stroke, true);
        } else if constexpr (std::is_same_v<T, RegionFill>) {
            Layer fill; fill.color = shape.color; fill.spans = shape.spans;
            for (auto span : fill.spans) {
                if (span.y < 0 || span.y >= height_ || span.xBegin < 0 || span.xEnd > width_ || span.xBegin >= span.xEnd)
                    throw std::invalid_argument("Invalid region fill span");
                result.stats.filled += span.xEnd-span.xBegin;
            }
            result.stats.spans = fill.spans.size();
            result.layers.push_back(std::move(fill));
        } else if constexpr (std::is_same_v<T, ClipWindow>) {
            if (shape.vertices.empty()) throw std::invalid_argument("Empty clipping window");
            const bool closed = shape.vertices.size() > 2;
            stroke(closed ? rasterizePolygonPath(shape.vertices)
                          : rasterizeLine(shape.vertices.front(), shape.vertices.back()), shape.stroke, closed);
        } else if constexpr (std::is_same_v<T, BezierCurve>) stroke(bezierPixels(shape), shape.stroke);
    }, geometry);
    return result;
}
Scene::Raster Scene::rasterize(const Geometry& geometry, const Affine2D& transform) const {
    if(transform.isTranslation()) {
        // Pixel offset is derived afresh from the accumulated floating transform.
        const auto offset=pixel({transform.tx,transform.ty});
        const auto shifted=[&](Point p) { return pixel({double(p.x)+offset.x,double(p.y)+offset.y}); };
        if(std::holds_alternative<RegionFill>(geometry)) {
            auto result=rasterize(geometry); // Validate original spans before shifting.
            for(auto& layer:result.layers) for(auto& span:layer.spans) {
                const auto a=shifted({span.xBegin,span.y}),b=shifted({span.xEnd,span.y});
                span={a.y,a.x,b.x};
            }
            return result; // Canvas clips display only; source coverage is retained.
        }
        auto displayed=geometry;
        std::visit([&](auto& g) {
            using T=std::decay_t<decltype(g)>;
            if constexpr (std::is_same_v<T,LineSegment> || std::is_same_v<T,ArcByEndpoints>) {
                g.start=shifted(g.start); g.end=shifted(g.end);
            } else if constexpr (std::is_same_v<T,ArcThroughThreePoints>) {
                g.start=shifted(g.start); g.end=shifted(g.end); g.through=shifted(g.through);
            } else if constexpr (std::is_same_v<T,ArcSegment>) g.center=shifted(g.center);
            else if constexpr (std::is_same_v<T,Polygon> || std::is_same_v<T,ClipWindow>)
                for(auto& p:g.vertices) p=shifted(p);
            else if constexpr (std::is_same_v<T,BezierCurve>)
                for(auto& p:g.controlPoints) p=transform.apply(p);
        },displayed);
        return rasterize(displayed);
    }
    // Uniform/non-uniform axis-aligned scaling. Composition of translations and
    // scalings stays axis-aligned, so a diagonal matrix is the only other case.
    if(!transform.isScaleTranslation()) {
        // General affine (rotation composed with scaling/translation; shear
        // only arrives through files). Lines/polygons/curves move their control
        // points exactly; arcs additionally require a similarity so circles
        // stay circles; region fills resample their saved pixel coverage.
        if(!transform.finite() || transform.det()==0)
            throw std::invalid_argument("变换矩阵必须为有限数值且行列式非零");
        if(const auto* source=std::get_if<RegionFill>(&geometry)) {
            for(auto span:source->spans) // Validate the original coverage first.
                if(span.y<0||span.y>=height_||span.xBegin<0||span.xEnd>width_||span.xBegin>=span.xEnd)
                    throw std::invalid_argument("Invalid region fill span");
            std::map<int,std::vector<int>> rows;
            for(const auto& span:source->spans)
                for(int x=span.xBegin;x<span.xEnd;++x) {
                    const auto p=pixel(transform.apply({double(x),double(span.y)}));
                    rows[p.y].push_back(p.x);
                }
            Raster result;
            Layer fill; fill.color=source->color;
            for(auto& row:rows) {
                auto& xs=row.second;
                std::sort(xs.begin(),xs.end());
                xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
                for(std::size_t i=0;i<xs.size();) {
                    std::size_t j=i+1;
                    while(j<xs.size() && xs[j]==xs[j-1]+1) ++j;
                    fill.spans.push_back({row.first,xs[i],xs[j-1]+1}); // Half-open [begin,end).
                    i=j;
                }
            }
            result.stats.spans=fill.spans.size();
            for(auto span:fill.spans) result.stats.filled+=span.xEnd-span.xBegin;
            result.layers.push_back(std::move(fill));
            return result; // Canvas clips display only; source coverage is retained.
        }
        const auto placed=[&](Point p){ return pixel(transform.apply({double(p.x),double(p.y)})); };
        auto displayed=geometry;
        std::visit([&](auto& g) {
            using T=std::decay_t<decltype(g)>;
            if constexpr (std::is_same_v<T,ArcSegment> || std::is_same_v<T,ArcByEndpoints>
                         || std::is_same_v<T,ArcThroughThreePoints>) {
                // Non-uniform scaling or shear turns a circular arc into an
                // ellipse; rotation and uniform scaling keep it a circle.
                if(!transform.isSimilarity())
                    throw std::invalid_argument("圆弧暂只支持平移、等比放缩与旋转的组合");
                if constexpr (std::is_same_v<T,ArcSegment>) {
                    const double radius=g.radius*transform.uniformScale();
                    if(!std::isfinite(radius) || radius>std::numeric_limits<int>::max())
                        throw std::invalid_argument("变换后的圆弧半径超出范围");
                    const double angle=transform.rotationAngle();
                    g.center=placed(g.center);
                    g.radius=static_cast<int>(std::lround(radius));
                    g.startAngleRad+=angle; g.endAngleRad+=angle;
                } else if constexpr (std::is_same_v<T,ArcByEndpoints>) {
                    g.start=placed(g.start); g.end=placed(g.end);
                    g.radius*=transform.uniformScale();
                } else {
                    g.start=placed(g.start); g.end=placed(g.end); g.through=placed(g.through);
                }
            } else if constexpr (std::is_same_v<T,LineSegment>) {
                g.start=placed(g.start); g.end=placed(g.end);
            } else if constexpr (std::is_same_v<T,Polygon> || std::is_same_v<T,ClipWindow>) {
                for(auto& p:g.vertices) p=placed(p);
            } else if constexpr (std::is_same_v<T,BezierCurve>) {
                for(auto& p:g.controlPoints) p=transform.apply(p);
            }
        },displayed);
        return rasterize(displayed);
    }
    if(transform.a==0 || transform.d==0)
        throw std::invalid_argument("比例不能为 0");
    const auto scaled=[&](Point p) { return pixel(transform.apply({double(p.x),double(p.y)})); };
    const bool uniform=transform.isUniformPositiveScale();
    auto displayed=geometry;
    std::visit([&](auto& g) {
        using T=std::decay_t<decltype(g)>;
        if constexpr (std::is_same_v<T,RegionFill>) {
            // Scaling a saved pixel coverage needs resampling, which is not supported yet.
            throw std::invalid_argument("独立区域填充暂不支持放缩");
        } else if constexpr (std::is_same_v<T,ArcSegment> || std::is_same_v<T,ArcByEndpoints>
                             || std::is_same_v<T,ArcThroughThreePoints>) {
            // Non-uniform scaling turns a circular arc into an ellipse; keep it a circle.
            if(!uniform) throw std::invalid_argument("圆弧暂只支持等比且倍数为正的放缩");
            if constexpr (std::is_same_v<T,ArcSegment>) {
                const double radius=g.radius*transform.a;
                if(!std::isfinite(radius) || radius>std::numeric_limits<int>::max())
                    throw std::invalid_argument("放缩后的圆弧半径超出范围");
                g.center=scaled(g.center); g.radius=static_cast<int>(std::lround(radius));
            } else if constexpr (std::is_same_v<T,ArcByEndpoints>) {
                g.start=scaled(g.start); g.end=scaled(g.end); g.radius*=transform.a;
            } else {
                g.start=scaled(g.start); g.end=scaled(g.end); g.through=scaled(g.through);
            }
        } else if constexpr (std::is_same_v<T,LineSegment>) {
            g.start=scaled(g.start); g.end=scaled(g.end);
        } else if constexpr (std::is_same_v<T,Polygon> || std::is_same_v<T,ClipWindow>) {
            for(auto& p:g.vertices) p=scaled(p);
        } else if constexpr (std::is_same_v<T,BezierCurve>) {
            for(auto& p:g.controlPoints) p=transform.apply(p);
        }
    },displayed);
    return rasterize(displayed);
}
PointD Scene::centroid(ObjectId id) const {
    const auto* object=find(id);
    if(!object) throw std::invalid_argument("图形不存在");
    return object->transform.apply(localCentroid(object->geometry));
}
PointD Scene::selectionCentroid() const {
    if(selected_.empty()) throw std::invalid_argument("请先选择一个或多个图形");
    long double x=0,y=0;
    for(auto id:selected_) { const auto p=centroid(id); x+=p.x; y+=p.y; }
    return {double(x/selected_.size()),double(y/selected_.size())};
}
void Scene::transformBatch(const std::vector<ObjectId>& ids, const Affine2D& operation) {
    if(ids.empty()) throw std::invalid_argument("请先选择一个或多个图形");
    if(!operation.finite() || operation.det()==0)
        throw std::invalid_argument("当前版本仅支持有限数值的可逆变换：平移、放缩或旋转");
    auto state=snapshot();
    std::unordered_set<ObjectId> unique;
    for(auto id:ids) {
        auto it=std::find_if(state.objects.begin(),state.objects.end(),[&](const auto& o){return o.id==id;});
        if(it==state.objects.end() || std::holds_alternative<ClipWindow>(it->geometry) || !unique.insert(id).second)
            throw std::invalid_argument("变换对象不存在、重复或不可选择");
        it->transform=operation*it->transform;
        for(auto& c:state.clipped) if(c.id==id) c.transform=operation*c.transform;
    }
    if(operation.isIdentity()) return;
    restore(state,true); // Full validation before replacing any object/cache.
}
const SceneObject* Scene::find(ObjectId id) const {
    for (const auto& object : objects_) if (object.id == id) return &object;
    return nullptr;
}
ObjectId Scene::add(Geometry geometry) { return addBatch({std::move(geometry)}).front(); }
std::vector<ObjectId> Scene::addBatch(std::vector<Geometry> geometry) {
    if (geometry.size() > std::numeric_limits<ObjectId>::max() - nextId_) throw std::length_error("Object ID limit");
    std::vector<Raster> prepared;
    std::vector<ObjectId> ids;
    for (const auto& shape : geometry) { prepared.push_back(rasterize(shape)); ids.push_back(nextId_ + ids.size()); }
    objects_.reserve(objects_.size()+geometry.size()); rasters_.reserve(rasters_.size()+geometry.size());
    for (std::size_t i=0; i<geometry.size(); ++i) {
        objects_.push_back({ids[i], std::move(geometry[i])}); rasters_.push_back(std::move(prepared[i]));
    }
    nextId_ += geometry.size();
    if (!geometry.empty()) ++revision_;
    return ids;
}
void Scene::replace(ObjectId id, Geometry geometry) {
    replaceBatch({{id, std::move(geometry)}});
}
void Scene::replaceBatch(std::vector<std::pair<ObjectId, Geometry>> replacements) {
    std::vector<std::size_t> indices;
    std::vector<Raster> prepared;
    for (const auto& replacement : replacements) {
        const auto it = std::find_if(objects_.begin(),objects_.end(),[&](const auto& object){ return object.id == replacement.first; });
        if (it == objects_.end()) throw std::invalid_argument("Unknown object ID");
        const auto index = static_cast<std::size_t>(it-objects_.begin());
        if (std::find(indices.begin(),indices.end(),index)!=indices.end()) throw std::invalid_argument("Duplicate replacement ID");
        indices.push_back(index); prepared.push_back(rasterize(replacement.second,objects_[index].transform));
    }
    for (std::size_t i=0; i<indices.size(); ++i) {
        objects_[indices[i]].geometry = std::move(replacements[i].second);
        rasters_[indices[i]] = std::move(prepared[i]);
    }
    if (!replacements.empty()) { clearClipping(); ++revision_; }
}
bool Scene::erase(ObjectId id) {
    for (std::size_t i=0; i<objects_.size(); ++i) if (objects_[i].id == id) {
        objects_.erase(objects_.begin()+i); rasters_.erase(rasters_.begin()+i);
        selected_.erase(std::remove(selected_.begin(), selected_.end(), id), selected_.end());
        clipped_.erase(std::remove_if(clipped_.begin(), clipped_.end(), [=](const auto& c){ return c.id == id; }), clipped_.end());
        ++revision_;
        return true;
    }
    return false;
}
void Scene::clear() { if (!objects_.empty()) ++revision_; objects_.clear(); rasters_.clear(); clipped_.clear(); selected_.clear(); }
RenderStats Scene::stats(ObjectId id) const {
    for (std::size_t i=0; i<objects_.size(); ++i) if (objects_[i].id == id) return rasters_[i].stats;
    throw std::invalid_argument("Unknown object ID");
}
const Scene::Raster& Scene::visibleRaster(std::size_t index, bool original) const {
    if (!original) for (const auto& c : clipped_) if (c.id == objects_[index].id) return c.raster;
    return rasters_[index];
}
void Scene::render(Canvas& canvas, Canvas& boundary, bool original) const {
    if (canvas.width()!=width_ || canvas.height()!=height_ || boundary.width()!=width_ || boundary.height()!=height_)
        throw std::invalid_argument("Scene/canvas dimensions differ");
    canvas.clear(); boundary.clear();
    for (std::size_t i=0; i<objects_.size(); ++i) for (const auto& layer : visibleRaster(i,original).layers) {
        for (auto span : layer.spans) {
            canvas.fillSpan(span, layer.color);
            if (layer.eraseBoundary) boundary.fillSpan(span, {255,255,255});
        }
        for (auto p : layer.pixels) canvas.setPixel(p, layer.color);
        for (auto p : layer.boundary) boundary.setPixel(p, {0,0,0});
    }
}
void Scene::rebuild() {
    std::vector<Raster> prepared;
    for (const auto& object : objects_) prepared.push_back(rasterize(object.geometry,object.transform));
    auto clipped = clipped_;
    for (auto& c : clipped) c.raster = c.line ? rasterize(*c.line,c.transform) : Raster{};
    rasters_.swap(prepared); clipped_.swap(clipped);
}
std::size_t Scene::clipLines(const RectD& window) { return clip(window); }
std::size_t Scene::clipLines(const std::vector<PointD>& window) { return clip(window); }
std::size_t Scene::clip(const std::variant<RectD,std::vector<PointD>>& window) {
    std::vector<Clipped> prepared;
    std::size_t visible = 0;
    const auto apply = [&](SegmentD line) {
        return std::visit([&](const auto& w) {
            if constexpr (std::is_same_v<std::decay_t<decltype(w)>, RectD>) return clipLineCohenSutherland(line,w);
            else return clipLineConvexPolygon(line,w);
        }, window);
    };
    (void)apply({{0,0},{0,0}}); // Validate even when the scene contains no lines.
    for (const auto& object : objects_) if (const auto* line = std::get_if<LineSegment>(&object.geometry)) {
        const auto segment = apply({object.transform.apply({double(line->start.x),double(line->start.y)}),
                                    object.transform.apply({double(line->end.x),double(line->end.y)})});
        Clipped entry{object.id, std::nullopt, {}};
        if (segment) {
            entry.line = LineSegment{pixel(segment->start), pixel(segment->end), line->stroke};
            entry.raster = rasterize(*entry.line); ++visible;
        }
        prepared.push_back(std::move(entry));
    }
    clipped_.swap(prepared); ++revision_; return visible;
}
std::optional<ObjectId> Scene::hitTest(Point point, int tolerance) const {
    if (point.x<0 || point.y<0 || point.x>=width_ || point.y>=height_ || tolerance<0) return std::nullopt;
    for (std::size_t i=objects_.size(); i-- > 0;) {
        if (std::holds_alternative<ClipWindow>(objects_[i].geometry)) continue; // Reference guides are not editable shapes.
        for (const auto& layer : visibleRaster(i).layers) {
            for (auto span : layer.spans) if (point.y==span.y && point.x>=span.xBegin && point.x<span.xEnd) return objects_[i].id;
            for (auto p : layer.boundary) if (std::hypot(double(p.x)-point.x,double(p.y)-point.y)<=tolerance) return objects_[i].id;
        }
    }
    return std::nullopt;
}
void Scene::select(const std::vector<ObjectId>& ids) {
    std::vector<ObjectId> prepared;
    for (auto id : ids) {
        const auto* object = find(id);
        if (!object || std::holds_alternative<ClipWindow>(object->geometry)) throw std::invalid_argument("Unknown or non-selectable object ID");
        if (std::find(prepared.begin(), prepared.end(), id)==prepared.end()) prepared.push_back(id);
    }
    selected_.swap(prepared);
}
void Scene::selectAt(Point point, bool toggle) {
    const auto id = hitTest(point);
    if (!toggle) { if (id) select({*id}); else clearSelection(); return; }
    if (!id) return;
    auto next = selected_;
    const auto it = std::find(next.begin(),next.end(),*id);
    if (it==next.end()) next.push_back(*id); else next.erase(it);
    select(next);
}
void Scene::drawSelection(Canvas& overlay) const {
    for (std::size_t i=0; i<objects_.size(); ++i) {
        if (std::find(selected_.begin(),selected_.end(),objects_[i].id)==selected_.end()) continue;
        int x0=width_, y0=height_, x1=-1, y1=-1;
        const auto include = [&](Point p) {
            if (p.x<0 || p.y<0 || p.x>=width_ || p.y>=height_) return;
            x0=std::min(x0,p.x); x1=std::max(x1,p.x); y0=std::min(y0,p.y); y1=std::max(y1,p.y);
        };
        for (const auto& layer : visibleRaster(i).layers) {
            for (auto p : layer.boundary) include(p);
            for (auto span : layer.spans) if(span.xEnd>0 && span.xBegin<width_) {
                include({std::max(0,span.xBegin),span.y}); include({std::min(width_-1,span.xEnd-1),span.y});
            }
        }
        if (x1<0) continue;
        x0=std::max(0,x0-4); y0=std::max(0,y0-4); x1=std::min(width_-1,x1+4); y1=std::min(height_-1,y1+4);
        for (int x=x0; x<=x1; ++x) if ((x-x0)%6<3) { overlay.setPixel({x,y0},{50,110,220}); overlay.setPixel({x,y1},{50,110,220}); }
        for (int y=y0; y<=y1; ++y) if ((y-y0)%6<3) { overlay.setPixel({x0,y},{50,110,220}); overlay.setPixel({x1,y},{50,110,220}); }
    }
}
const char* Scene::typeName(const Geometry& geometry) {
    static const char* names[]{"直线","圆心角圆弧","两点圆弧","三点圆弧","多边形","区域填充","裁剪参考框","Bezier曲线"};
    return names[geometry.index()];
}
} // namespace graphics
