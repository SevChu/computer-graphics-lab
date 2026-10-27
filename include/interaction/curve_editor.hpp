#pragma once
#include "graphics/document.hpp"
#include "graphics/rasterize_stroke.hpp"
#include <optional>
#include <sstream>

namespace interaction {
struct CurvePanelState {
    bool visible=false,creating=false,spline=false,canFinish=false,canDelete=false,showControls=true,dragging=false,hoverHandle=false;
    int degree=3,count=0,point=-1;
    graphics::ObjectId id=0;
    graphics::PointD position{};
    std::string message;
};
class CurveEditor {
    graphics::Document& document_;
    std::optional<graphics::Geometry> moving_;
    std::vector<graphics::PointD> beforeDraft_;
    graphics::ObjectId draggingId_=0,pointOwner_=0;
    bool dragging_=false;
    std::optional<graphics::Point> hover_;
    static std::vector<graphics::PointD>* points(graphics::Geometry& g) {
        if(auto* c=std::get_if<graphics::BezierCurve>(&g)) return &c->controlPoints;
        if(auto* c=std::get_if<graphics::BSplineCurve>(&g)) return &c->controlPoints;
        return nullptr;
    }
    static void normalize(graphics::Geometry& g) {
        if(auto* c=std::get_if<graphics::BSplineCurve>(&g)) c->knots=graphics::uniformClampedKnots(c->controlPoints.size(),c->degree);
    }
    static graphics::PointD local(const graphics::SceneObject& o,graphics::PointD p) {
        const auto& m=o.transform;double det=m.a*m.d-m.b*m.c;
        if(!std::isfinite(det)||det==0) throw std::invalid_argument("对象变换不可逆");
        p.x-=m.tx;p.y-=m.ty;return {(m.d*p.x-m.c*p.y)/det,(-m.b*p.x+m.a*p.y)/det};
    }
    graphics::Geometry draftGeometry(const std::vector<graphics::PointD>& p) const {
        if(spline) return graphics::BSplineCurve{p,degree,graphics::uniformClampedKnots(p.size(),degree),document_.stroke()};
        return graphics::BezierCurve{p,document_.stroke()};
    }
    const graphics::SceneObject* selected() const {
        const auto& s=document_.scene();
        if(s.selection().size()!=1) return nullptr;
        auto* o=s.find(s.selection().front());
        return o&&(std::holds_alternative<graphics::BezierCurve>(o->geometry)||std::holds_alternative<graphics::BSplineCurve>(o->geometry))?o:nullptr;
    }
    static void marker(graphics::Canvas& canvas,graphics::PointD p,int index,bool active) {
        if(p.x<0||p.y<0||p.x>=canvas.width()||p.y>=canvas.height()) return;
        int x=int(std::round(p.x)),y=int(std::round(p.y));
        graphics::Color color=active?graphics::Color{230,130,30}:graphics::Color{50,110,220};
        for(int dy=-4;dy<=4;++dy) for(int dx=-4;dx<=4;++dx)
            canvas.setPixel({x+dx,y+dy},std::abs(dx)==4||std::abs(dy)==4?color:graphics::Color{245,250,255});
        // Tiny bitmap digits keep labels identical on both native backends.
        static const char* digits[]={"111101101101111","010110010010111","111001111100111","111001111001111","101101111001001","111100111001111","111100111101111","111001001001001","111101111101111","111101111001111"};
        int xx=x+7;
        for(char c:std::to_string(index)) {
            for(int r=0;r<5;++r) for(int q=0;q<3;++q) {
                if(digits[c-'0'][r*3+q]=='1') canvas.setPixel({xx+q,y-3+r},color);
            }
            xx+=4;
        }
    }
public:
    bool creating=false,spline=false,showControls=true;
    int degree=3,point=-1;
    std::string message;
    std::vector<graphics::PointD> draft;
    explicit CurveEditor(graphics::Document& d):document_(d) {}
    bool dragging() const {return dragging_;}
    void cancelDrag() {if(dragging_&&creating) draft=beforeDraft_;dragging_=false;moving_.reset();beforeDraft_.clear();hover_.reset();}
    void cancel() {cancelDrag();creating=false;draft.clear();point=-1;pointOwner_=0;message.clear();}
    void begin(bool b) {cancel();creating=true;spline=b;document_.scene().clearSelection();}
    void append(graphics::PointD p) {
        if(!creating) throw std::invalid_argument("请先选择曲线绘制工具");
        if(draft.size()>=128||!std::isfinite(p.x)||!std::isfinite(p.y)||std::abs(p.x)>1000000||std::abs(p.y)>1000000)
            throw std::invalid_argument("控制点数量或坐标超限");
        draft.push_back(p);point=int(draft.size())-1;hover_.reset();message.clear();
    }
    bool finish() {
        if(!creating) return false;
        auto g=draftGeometry(draft);auto id=document_.scene().add(g);
        cancel();document_.scene().select({id});document_.commit("创建曲线");return true;
    }
    void undoPoint() {cancelDrag();if(creating&&!draft.empty()) draft.pop_back();point=-1;hover_.reset();}
    CurvePanelState state() const {
        CurvePanelState s;s.creating=creating;s.visible=creating;s.spline=spline;s.degree=degree;s.showControls=showControls;s.message=message;s.dragging=dragging_;
        if(creating) {
            s.count=int(draft.size());s.point=point;s.canFinish=s.count>=(spline?degree+1:2);
            s.degree=spline?degree:std::max(0,s.count-1);
            if(point>=0&&point<s.count) s.position=draft[point];
        } else if(auto* o=selected()) {
            s.visible=true;s.id=o->id;auto g=moving_?*moving_:o->geometry;auto* p=points(g);
            s.count=int(p->size());s.point=pointOwner_==o->id?point:-1;
            s.spline=std::holds_alternative<graphics::BSplineCurve>(g);
            s.degree=s.spline?std::get<graphics::BSplineCurve>(g).degree:s.count-1;
            if(s.point>=0&&s.point<s.count) s.position=o->transform.apply((*p)[s.point]);
            else s.point=-1;
            s.canDelete=s.point>=0&&s.count>(s.spline?s.degree+1:2);
        }
        if(hover_) {
            std::vector<graphics::PointD> controls;
            if(creating) controls=draft;
            else if(auto* o=selected()) {auto g=moving_?*moving_:o->geometry;controls=*points(g);for(auto& p:controls) p=o->transform.apply(p);}
            for(auto p:controls) s.hoverHandle|=std::hypot(p.x-hover_->x,p.y-hover_->y)<=8;
        }
        return s;
    }
    bool press(graphics::Point p) {
        auto s=state();if(!s.visible) return false;
        std::vector<graphics::PointD> controls;
        const auto* o=selected();
        if(creating) controls=draft;
        else {auto g=o->geometry;controls=*points(g);for(auto& q:controls) q=o->transform.apply(q);}
        int hit=-1;double best=65;
        for(int i=0;i<int(controls.size());++i) {
            double d=std::pow(controls[i].x-p.x,2)+std::pow(controls[i].y-p.y,2);
            if(d<best) {best=d;hit=i;}
        }
        if(hit<0) {point=-1;if(creating) {append({double(p.x),double(p.y)});return true;}return false;}
        point=hit;pointOwner_=creating?0:o->id;dragging_=true;hover_.reset();
        if(creating) beforeDraft_=draft;
        else {moving_=o->geometry;draggingId_=o->id;}
        return true;
    }
    void move(std::optional<graphics::Point> p) {
        hover_=p;if(!dragging_||!p) return;
        graphics::PointD q{double(p->x),double(p->y)};
        if(creating) draft[point]=q;
        else {auto* o=document_.scene().find(draggingId_);if(!o) {cancelDrag();return;}
            auto candidate=*moving_;(*points(candidate))[point]=local(*o,q);
            // Validate preview before accepting this position; retain the last valid one.
            auto test=document_.scene();test.replace(draggingId_,candidate);moving_=std::move(candidate);
        }
    }
    void release() {
        if(!dragging_) return;
        if(moving_) {
            document_.scene().replace(draggingId_,*moving_);document_.commit("移动曲线控制点");
        }
        dragging_=false;moving_.reset();beforeDraft_.clear();hover_.reset();
    }
    void setPoint(graphics::ObjectId id,int index,graphics::PointD value,bool remove=false) {
        cancelDrag();auto* o=document_.scene().find(id);if(!o) throw std::invalid_argument("曲线对象不存在");
        auto g=o->geometry;auto* p=points(g);
        if(!p||index<0||index>=int(p->size())) throw std::invalid_argument("控制点编号无效");
        if(remove) p->erase(p->begin()+index);else (*p)[index]=local(*o,value);
        normalize(g);document_.scene().replace(id,g);document_.commit(remove?"删除曲线控制点":"修改曲线控制点");
        point=remove?-1:index;pointOwner_=id;
    }
    void setDegree(int value,graphics::ObjectId id=0) {
        if(value<1||value>127) throw std::invalid_argument("次数须为 1..127");
        cancelDrag();
        if(id==0) {if(!creating||!spline) throw std::invalid_argument("请先选择 B 样条工具");degree=value;return;}
        auto* o=document_.scene().find(id);if(!o) throw std::invalid_argument("对象不存在");
        auto g=o->geometry;auto* c=std::get_if<graphics::BSplineCurve>(&g);if(!c) throw std::invalid_argument("请选择 B 样条曲线");
        c->degree=value;normalize(g);document_.scene().replace(id,g);document_.commit("修改 B 样条次数");
    }
    void overlay(graphics::Canvas& canvas) {
        auto s=state();if(!s.visible) return;
        std::vector<graphics::PointD> controls;
        if(creating) {
            controls=draft;auto tentative=draft;
            if(hover_&&!dragging_&&!draft.empty()&&tentative.size()<128) {
                bool nearby=false;for(auto p:draft) nearby|=std::hypot(p.x-hover_->x,p.y-hover_->y)<=8;
                if(!nearby) tentative.push_back({double(hover_->x),double(hover_->y)});
            }
            if(tentative.size()>=std::size_t(spline?degree+1:2)) {
                try {auto temp=document_.scene();temp.add(draftGeometry(tentative));graphics::Canvas boundary(canvas.width(),canvas.height());temp.render(canvas,boundary);}
                catch(const std::exception& e) {message=e.what();}
            }
        } else if(auto* o=selected()) {
            if(moving_) {auto temp=document_.scene();temp.replace(o->id,*moving_);graphics::Canvas boundary(canvas.width(),canvas.height());temp.render(canvas,boundary);}
            auto g=moving_?*moving_:o->geometry;controls=*points(g);for(auto& p:controls) p=o->transform.apply(p);
        }
        if(showControls) for(std::size_t i=1;i<controls.size();++i) {
            // Clip auxiliary lines before rasterization to keep offscreen controls inexpensive.
            auto edge=graphics::clipLineCohenSutherland({controls[i-1],controls[i]},{0,0,double(canvas.width()-1),double(canvas.height()-1)});
            if(edge) {auto a=edge->start,b=edge->end;for(auto p:graphics::rasterizeStroke(graphics::rasterizeLine({int(std::round(a.x)),int(std::round(a.y))},{int(std::round(b.x)),int(std::round(b.y))}),{{150,150,150},1,graphics::LineStyle::Dashed})) canvas.setPixel(p,{150,150,150});}
        }
        for(int i=0;i<int(controls.size());++i) marker(canvas,controls[i],i,i==s.point || (hover_&&std::hypot(controls[i].x-hover_->x,controls[i].y-hover_->y)<=8));
    }
    void info(graphics::ObjectId id,std::ostream& out) const {
        auto* o=document_.scene().find(id);if(!o) throw std::invalid_argument("对象不存在");auto g=o->geometry;auto* p=points(g);
        if(!p) throw std::invalid_argument("对象不是曲线");
        out<<"#"<<id<<" "<<graphics::Scene::typeName(g)<<" 控制点 "<<p->size()<<"\n";
        for(std::size_t i=0;i<p->size();++i) {auto q=o->transform.apply((*p)[i]);out<<"P"<<i<<" "<<q.x<<" "<<q.y<<"\n";}
        if(auto* c=std::get_if<graphics::BSplineCurve>(&g)) {out<<"degree "<<c->degree<<" knots";for(auto u:c->knots) out<<" "<<u;out<<"\n";}
        else out<<"degree "<<p->size()-1<<"\n";
    }
};
}
