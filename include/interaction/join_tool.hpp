#pragma once
#include "graphics/document.hpp"

namespace interaction {
// Two contour picks define a translation. The target stays fixed; source
// geometry/ID/style survive. Picking and hovering never enter history.
class JoinTool {
public:
    explicit JoinTool(graphics::Document& document) : document_(document) {}
    bool active=false;
    std::optional<graphics::ContourPoint> source, target;
    std::string message;
    bool available() const {
        int count=0;
        for(const auto& o:document_.scene().objects())
            if(!std::holds_alternative<graphics::RegionFill>(o.geometry)
                && !std::holds_alternative<graphics::ClipWindow>(o.geometry)) ++count;
        return count>=2;
    }
    void begin() {
        if(!available()) throw std::invalid_argument("拼接需要至少两个有轮廓的图形");
        cancel(); active=true;
    }
    void cancel() {active=false;source.reset();target.reset();message.clear();}
    void move(std::optional<graphics::Point> point) {
        if(!active) return;
        target=point ? document_.scene().nearestContour(
            {double(point->x),double(point->y)},8,0,source?source->id:0) : std::nullopt;
    }
    bool click(graphics::Point point) {
        move(point);
        if(!target) {message="请在有效轮廓的 8 像素范围内选点；目标须是另一图形";return false;}
        message.clear();
        if(!source) {
            source=target;target.reset();document_.scene().select({source->id});return false;
        }
        apply(*source,*target);cancel();return true;
    }
    void byCoordinates(graphics::ObjectId moving,graphics::PointD from,
                       graphics::ObjectId fixed,graphics::PointD to) {
        if(moving==fixed || !moving || !fixed)
            throw std::invalid_argument("拼接须指定两个不同图形的 ID");
        auto a=document_.scene().nearestContour(from,8,moving);
        auto b=document_.scene().nearestContour(to,8,fixed);
        if(!a||!b) throw std::invalid_argument("拼接点必须位于指定图形的可见轮廓附近（8 像素内）");
        apply(*a,*b);cancel();
    }
    void overlay(graphics::Canvas& canvas) const {
        if(!active) return;
        auto scene=document_.scene();
        if(source&&target) scene.transformBatch({source->id},graphics::translationTo(source->point,target->point));
        graphics::Canvas boundary(canvas.width(),canvas.height());
        scene.render(canvas,boundary);scene.drawSelection(canvas);
        const auto marker=[&](graphics::PointD p,graphics::Color color) {
            for(int d=-6;d<=6;++d) {
                canvas.setPixel({int(p.x)+d,int(p.y)},color);
                canvas.setPixel({int(p.x),int(p.y)+d},color);
            }
        };
        if(source) marker(source->point,{230,130,30});
        if(target) marker(target->point,{40,160,90});
    }
private:
    void apply(const graphics::ContourPoint& a,const graphics::ContourPoint& b) {
        auto previous=document_.scene().selection();
        document_.scene().select({a.id});
        try {document_.transformObjects({a.id},graphics::translationTo(a.point,b.point),"拼接");}
        catch(...) {document_.scene().select(previous);throw;}
    }
    graphics::Document& document_;
};
} // namespace interaction
