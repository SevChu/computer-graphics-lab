#include "graphics/park_animation.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <fstream>
#include <chrono>
#include <cstdlib>
using namespace graphics;
namespace {
void expect(bool b,const char* message){if(!b)throw std::runtime_error(message);}
bool near(double a,double b){return std::abs(a-b)<1e-9;}
template<class F>void invalid(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}expect(failed,"invalid input accepted");}
void image(const Canvas& c,const std::string& path){std::ofstream out(path,std::ios::binary);out<<"P6\n800 600\n255\n";for(auto v:c.pixels()){char rgb[]{char(v>>16),char(v>>8),char(v)};out.write(rgb,3);}}
}
int main(){
    ParkAnimation a;
    const auto initial=a.render().pixels();
    expect(!a.playing()&&!a.update(.02),"initial state must be paused");
    for(int hz:{30,60,120}) {
        ParkAnimation reference, other;reference.setPlaying(true);other.setPlaying(true);
        for(int i=0;i<300;++i)reference.update(1./30);
        for(int i=0;i<hz*10;++i)other.update(1./hz);
        expect(near(reference.angle(),other.angle())&&near(reference.angularVelocity(),other.angularVelocity()),"time integration depends on framerate");
    }
    a.setPlaying(true);for(int i=0;i<100;++i)a.update(.02);
    expect(a.render().pixels()!=initial,"playing must change pixels");
    a.setScale(.7);a.setOffset({-100,53});
    for(int i=0;i<8;++i){const auto t=a.cabinTransform(i);const auto pivot=t.apply({0,0});const auto c=a.worldTransform().apply(ParkAnimation::center);
        expect(near(std::hypot(pivot.x-c.x,pivot.y-c.y),.7*175),"cabin leaves wheel rim");
        const auto right=t.apply({10,0}),down=t.apply({0,10});expect(near(right.y,pivot.y)&&near(down.x,pivot.x)&&down.y>pivot.y,"cabin must remain upright");
    }
    const auto pausedAngle=a.angle();a.setPlaying(false);expect(!a.update(.2)&&a.angle()==pausedAngle,"pause must freeze angle");
    a.setPlaying(true);a.reverse();for(int i=0;i<120;++i)a.update(.02);expect(a.angularVelocity()<0,"reverse never changes rotation direction");
    a.setPlaying(false);const auto beforeInvalid=a.render().pixels();
    for(const auto& cmd:{"speed nan","speed inf","speed -1","scale 0","scale 2","move 1","move 1 99999","play extra","night extra","nonsense"})invalid([&]{a.action(cmd);});
    expect(a.render().pixels()==beforeInvalid,"invalid command changed display");invalid([&]{a.update(-1);});invalid([&]{a.setSpeed(std::numeric_limits<double>::quiet_NaN());});
    a.reset();a.press({450,239});a.move(Point{490,259});expect(a.offset().x==40&&a.offset().y==20,"drag does not move wheel");a.cancelDrag();expect(a.offset().x==0&&a.offset().y==0,"cancel must restore drag origin");
    a.action("road");const auto oldRoad=a.road();a.press({190,547});a.move(Point{230,560});a.render();expect(a.road()[1].x==230,"road control drag failed");a.cancelDrag();expect(a.road()[1].x==oldRoad[1].x,"road cancel failed");
    a.press({190,547});a.move(Point{230,560});a.release();a.cancelDrag();expect(a.road()[1].x==230,"released road edit was lost");
    // Rasterization at subpixel positions, clipping limits and night mode must
    // not create self-intersections or fail due to rounded curve vertices.
    for(double scale:{.5,.6,.7,.8,.9,1.,1.1,1.2,1.3}){
        a.reset();a.setScale(scale);a.setPlaying(true);
        for(int i=0;i<60;++i){a.update(.15);a.render();}
        for(PointD p: {PointD{-500,-350},PointD{500,350},PointD{-499.4,15.7}}){a.setOffset(p);a.render();}
    }
    a.reset();a.action("night");expect(a.render().pixels()!=initial,"night palette missing");a.action("guides");a.render();a.reset();expect(a.render().pixels()==initial,"reset must reproduce first frame");
    if(const char* dir=std::getenv("PARK_CAPTURE_DIR")){image(a.render(),std::string(dir)+"/park-day.ppm");a.action("night");image(a.render(),std::string(dir)+"/park-night.ppm");a.action("guides");a.action("road");image(a.render(),std::string(dir)+"/park-guides.ppm");}
    a.reset();a.setPlaying(true);auto start=std::chrono::steady_clock::now();for(int i=0;i<100;++i){a.update(.02);a.render();}
    std::cout<<"Park animation passed: timing, poses, controls, drag cancellation, clipping, reset; render average "<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/100<<" ms\n";
}
