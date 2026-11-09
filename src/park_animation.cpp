#include "graphics/park_animation.hpp"
#include "graphics/curve.hpp"
#include "graphics/rasterize_arc.hpp"
#include "graphics/rasterize_stroke.hpp"
#include "graphics/scan_convert_polygon.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace graphics {
namespace {
constexpr double pi=3.14159265358979323846;
const Color background{245,243,237}, ink{62,86,96}, body{138,159,166}, glass{229,236,236}, gold{184,164,119};
Point pixel(PointD p) { return {int(std::lround(p.x)),int(std::lround(p.y))}; }
// Draw only through the existing lab rasterizers, then present the RGB buffer.
class Painter {
public:
    Canvas& canvas;
    Affine2D transform{};
    Color edgeColor=ink;
    explicit Painter(Canvas& c):canvas(c) {}
    void stroke(const std::vector<Point>& p,Color color,int width=1,bool closed=false) {
        for(auto v:rasterizeStroke(p,{color,width,LineStyle::Solid},closed)) canvas.setPixel(v,color);
    }
    void line(PointD a,PointD b,Color color=ink,int width=2,bool dashed=false) {
        // Expand clip bounds for stroke thickness, preserving edge pixels.
        const auto segment=clipLineCohenSutherland({transform.apply(a),transform.apply(b)},
            {-double(width),-double(width),800.+width,600.+width});
        if(!segment) return;
        const auto points=rasterizeLine(pixel(segment->start),pixel(segment->end));
        for(auto p:rasterizeStroke(points,{color,width,dashed?LineStyle::Dashed:LineStyle::Solid})) canvas.setPixel(p,color);
    }
    void polygon(const std::vector<PointD>& vertices,Color fill,bool outline=true) {
        std::vector<Point> p;
        for(auto v:vertices) {auto q=pixel(transform.apply(v));if(p.empty()||q.x!=p.back().x||q.y!=p.back().y)p.push_back(q);}
        if(p.size()>1&&p.front().x==p.back().x&&p.front().y==p.back().y)p.pop_back();
        if(p.size()<3)return;
        for(auto s:scanConvertPolygon(p,{0,0,800,600}))canvas.fillSpan(s,fill);
        if(outline)for(std::size_t i=0;i<vertices.size();++i)line(vertices[i],vertices[(i+1)%vertices.size()],edgeColor);
    }
    void rect(double x,double y,double w,double h,Color fill,bool outline=true) {
        polygon({{x,y},{x+w,y},{x+w,y+h},{x,y+h}},fill,outline);
    }
    void circle(PointD center,double radius,Color color,int width=1,bool fill=false) {
        auto p=pixel(transform.apply(center));const int r=std::max(1,int(std::lround(radius*transform.uniformScale())));
        const auto edge=rasterizeArc(p,r,0,0);
        if(fill) {
            // Midpoint-circle samples give each horizontal span's extremes.
            std::vector<int> left(2*r+1,800),right(2*r+1,-800);
            for(auto v:edge){int y=v.y-p.y+r;left[y]=std::min(left[y],v.x);right[y]=std::max(right[y],v.x);}
            for(int y=0;y<=2*r;++y)if(left[y]<=right[y])canvas.fillSpan({p.y-r+y,left[y],right[y]+1},color);
        } else stroke(edge,color,width,true);
    }
    // Curved filled outlines are sampled using the lab's de Casteljau evaluator.
    static void cubic(std::vector<PointD>& path,PointD a,PointD b,PointD c,PointD d) {
        const std::vector<PointD> points{a,b,c,d};
        if(path.empty())path.push_back(a);
        for(int i=1;i<=16;++i)path.push_back(evaluateBezier(points,i/16.));
    }
};
void requireRange(double value,double low,double high,const char* message) {
    if(!std::isfinite(value)||value<low||value>high)throw std::invalid_argument(message);
}
}
ParkAnimation::ParkAnimation() { reset(); }
void ParkAnimation::reset() {
    playing_=false;guides_=false;night_=false;editRoad_=false;speed_=.6;scale_=1;direction_=1;
    angle_=-pi/2;velocity_=0;offset_={};drag_=-1;
    road_={PointD{170,600},PointD{190,547},PointD{300,545},PointD{330,525}};dirty_=true;
}
void ParkAnimation::setPlaying(bool value) {playing_=value;if(!value)velocity_=0;}
void ParkAnimation::setSpeed(double value) {requireRange(value,.2,2,"速度须为 0.2..2.0");speed_=value;}
void ParkAnimation::setScale(double value) {requireRange(value,.5,1.3,"缩放须为 0.5..1.3");scale_=value;dirty_=true;}
void ParkAnimation::setOffset(PointD value) {
    requireRange(value.x,-500,500,"水平位移须为 -500..500");requireRange(value.y,-350,350,"垂直位移须为 -350..350");offset_=value;dirty_=true;
}
bool ParkAnimation::update(double seconds) {
    if(!std::isfinite(seconds)||seconds<0)throw std::invalid_argument("时间步长须为有限非负数");
    if(!playing_||seconds==0)return false;
    const double dt=std::min(seconds,.25),target=direction_*.35*speed_,decay=std::exp(-4*dt);
    angle_=std::remainder(angle_+target*dt+(velocity_-target)*(1-decay)/4,2*pi);
    velocity_=target+(velocity_-target)*decay;dirty_=true;return true;
}
Affine2D ParkAnimation::worldTransform() const {
    return Affine2D::translation(offset_.x,offset_.y)*around(center,Affine2D::scaling(scale_,scale_));
}
Affine2D ParkAnimation::cabinTransform(int i) const {
    if(i<0||i>=cabinCount)throw std::out_of_range("吊舱编号超出范围");
    const double a=angle_+i*2*pi/cabinCount;
    return worldTransform()*Affine2D::translation(center.x,center.y)*Affine2D::rotation(-a)
        *Affine2D::translation(radius,0)*Affine2D::rotation(a);
}
void ParkAnimation::action(const std::string& command) {
    std::istringstream in(command);std::string op;in>>op;
    double a=0,b=0;
    if(op=="speed"||op=="scale") {if(!(in>>a))throw std::invalid_argument("缺少数值参数");}
    else if(op=="move") {if(!(in>>a>>b))throw std::invalid_argument("move 需要 dx dy");}
    in>>std::ws;if(!in.eof())throw std::invalid_argument("动画命令含多余参数");
    if(op=="play")setPlaying(true);
    else if(op=="pause")setPlaying(false);
    else if(op=="toggle")setPlaying(!playing_);
    else if(op=="reset")reset();
    else if(op=="reverse")reverse();
    else if(op=="speed")setSpeed(a);
    else if(op=="faster")setSpeed(std::min(2.,speed_+.2));
    else if(op=="slower")setSpeed(std::max(.2,speed_-.2));
    else if(op=="scale")setScale(a);
    else if(op=="zoom-in")setScale(std::min(1.3,scale_+.1));
    else if(op=="zoom-out")setScale(std::max(.5,scale_-.1));
    else if(op=="move")setOffset({a,b});
    else if(op=="guides") {guides_=!guides_;dirty_=true;}
    else if(op=="night") {night_=!night_;dirty_=true;}
    else if(op=="road") {cancelDrag();editRoad_=!editRoad_;dirty_=true;}
    else throw std::invalid_argument("未知动画命令");
}
void ParkAnimation::press(Point p) {
    cancelDrag();pressPoint_={double(p.x),double(p.y)};originalOffset_=offset_;originalRoad_=road_;
    if(editRoad_) {for(int i=0;i<4;++i)if(std::hypot(p.x-road_[i].x,p.y-road_[i].y)<=12){drag_=i+1;break;}}
    else {
        const auto q=worldTransform().apply(center);
        if(p.x>=q.x-205*scale_&&p.x<=q.x+205*scale_&&p.y>=q.y-185*scale_&&p.y<=q.y+286*scale_)drag_=0;
    }
}
void ParkAnimation::move(std::optional<Point> p) {
    if(!p||drag_<0)return;
    if(drag_==0)setOffset({std::clamp(originalOffset_.x+p->x-pressPoint_.x,-500.,500.),std::clamp(originalOffset_.y+p->y-pressPoint_.y,-350.,350.)});
    else {
        const int i=drag_-1;
        // Ordered y coordinates keep this road strip simple and scan-convertible.
        const double low=i==3?490:road_[i+1].y+5,high=i==0?600:road_[i-1].y-5;
        road_[i]={std::clamp(double(p->x),50.,680.),std::clamp(double(p->y),low,high)};dirty_=true;
    }
}
void ParkAnimation::release(){drag_=-1;}
void ParkAnimation::cancelDrag(){if(drag_>=0){offset_=originalOffset_;road_=originalRoad_;dirty_=true;}drag_=-1;}
const Canvas& ParkAnimation::render() {
    if(!dirty_)return frame_;
    const Color bg=night_?Color{30,43,53}:background;
    const Color outline=night_?Color{151,171,177}:ink;
    const Color fill=night_?Color{101,125,136}:body;
    const Color window=night_?Color{228,209,160}:glass;
    frame_.clear(bg);Painter p(frame_);p.edgeColor=outline;
    p.rect(0,480,800,120,night_?Color{47,62,70}:Color{229,232,227},false);
    std::vector<PointD> road;
    Painter::cubic(road,road_[0],road_[1],road_[2],road_[3]);
    Painter::cubic(road,{road_[3].x+25,road_[3].y},{road_[2].x+40,road_[2].y},{road_[1].x+60,road_[1].y},{road_[0].x+80,road_[0].y});
    // Add the other endpoint explicitly; cubic() assumes contiguous starts.
    road.insert(road.begin()+17,{road_[3].x+25,road_[3].y});
    p.polygon(road,night_?Color{108,113,107}:Color{215,209,193},false);
    // Three quiet silhouettes; all share the same outline and fill family.
    for(auto t:std::array<PointD,3>{{{105,493},{165,507},{718,505}}}) {
        p.rect(t.x-3,t.y-65,6,65,outline,false);
        std::vector<PointD> crown;
        Painter::cubic(crown,{t.x,t.y-132},{t.x-42,t.y-100},{t.x-40,t.y-48},{t.x,t.y-47});
        Painter::cubic(crown,{t.x,t.y-47},{t.x+40,t.y-48},{t.x+42,t.y-100},{t.x,t.y-132});
        p.polygon(crown,night_?Color{65,86,95}:Color{171,187,185},false);
    }
    const auto world=worldTransform();p.transform=world*Affine2D::translation(center.x,center.y);
    p.polygon({{-8,0},{-1,0},{-90,260},{-106,260}},outline,false);
    p.polygon({{1,0},{8,0},{106,260},{90,260}},outline,false);
    p.rect(-62,169,124,8,outline,false);p.rect(-124,260,248,15,fill,false);p.rect(-135,275,270,10,outline,false);
    p.transform=world;
    p.circle(center,radius,outline,3);p.circle(center,radius-10,fill,1);
    for(int i=0;i<cabinCount;++i){p.line(center,{center.x+radius*std::cos(angle_+i*pi/4),center.y+radius*std::sin(angle_+i*pi/4)},outline,2);}
    // Lamps are a fixed warm accent; no flashing or extra particle effects.
    if(night_)for(int i=0;i<24;++i){const double a=angle_+i*pi/12;p.circle({center.x+radius*std::cos(a),center.y+radius*std::sin(a)},2.4,window,1,true);}
    p.circle(center,14,outline,1,true);p.circle(center,7,gold,1,true);
    for(int i=0;i<cabinCount;++i){
        p.transform=cabinTransform(i)*Affine2D::scaling(.88,.88);
        p.line({0,0},{0,12},outline,2);p.circle({0,0},3,outline,1,true);
        std::vector<PointD> roof;
        Painter::cubic(roof,{-23,23},{-22,7},{22,7},{23,23});p.polygon(roof,fill);
        std::vector<PointD> shell{{-21,24},{21,24},{19,52}};
        Painter::cubic(shell,{19,52},{17,61},{-17,61},{-19,52});shell.push_back({-21,24});p.polygon(shell,fill);
        p.rect(-15,25,30,19,window);p.line({0,25},{0,44},outline,2);
        if(guides_){p.circle({0,0},5,gold);p.line({0,-10},{0,68},gold,1,true);}
    }
    p.transform={};
    for(int i=0;i<7;++i)p.rect(340+i*48,545,4,30,outline,false);
    p.rect(332,552,306,4,outline,false);
    if(guides_){p.transform=world;p.line({center.x-198,center.y},{center.x+198,center.y},gold,1,true);p.line({center.x,center.y-198},{center.x,center.y+235},gold,1,true);p.circle(center,4,gold,1,true);p.transform={};}
    if(editRoad_){for(int i=0;i<3;++i)p.line(road_[i],road_[i+1],gold,1,true);for(auto q:road_){p.circle(q,6,bg,1,true);p.circle(q,6,outline,2);}}
    dirty_=false;return frame_;
}
} // namespace graphics
