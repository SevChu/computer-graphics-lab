#include "graphics/scene.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace graphics;
namespace {
void expect(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) {
    bool rejected=false;
    try { action(); } catch (const std::exception&) { rejected=true; }
    expect(rejected, "invalid mutation must reject");
}
}
int main() {
    try {
        Scene scene(160,120);
        Canvas canvas(160,120), boundary(160,120);
        const auto at=[&](int x,int y){ return canvas.pixels()[y*160+x]; };
        Polygon polygon{{{10,10},{100,10},{100,100},{10,100}}, {{0,0,0},1,LineStyle::Dashed}, {true,{200,100,50}}};
        const auto poly=scene.add(polygon);
        const auto line=scene.add(LineSegment{{20,50},{90,50},{{0,0,255},1,LineStyle::Solid}});
        scene.render(canvas,boundary);
        expect(at(50,50)==0x0000FF && at(50,40)==0xC86432,"drawing order preserves polygon underlay");
        const auto original=canvas.pixels(), originalBoundary=boundary.pixels();
        scene.rebuild(); scene.render(canvas,boundary);
        expect(canvas.pixels()==original && boundary.pixels()==originalBoundary,"rebuild must preserve pixels and solid fill boundaries");
        scene.select({poly,line,poly});
        expect(scene.selection().size()==2,"selection deduplicates IDs");
        rejects([&]{scene.select({poly,999});});
        expect(scene.selection().size()==2,"invalid selection is atomic");
        expect(scene.hitTest({50,50})==line,"hit test chooses topmost object");
        expect(scene.hitTest({50,40})==poly,"filled interior selects its polygon");
        scene.selectAt({50,50},true);
        expect(scene.selection()==std::vector<ObjectId>{poly},"shift toggles existing selection");
        scene.selectAt({150,110},true);
        expect(scene.selection().size()==1,"shift empty click preserves selection");
        auto overlay=canvas; scene.drawSelection(overlay);
        expect(overlay.pixels()!=canvas.pixels() && canvas.pixels()==original,"selection overlay never mutates committed pixels");
        scene.selectAt({150,110}); expect(scene.selection().empty(),"empty click clears selection");
        const auto count=scene.objects().size();
        rejects([&]{ scene.addBatch({LineSegment{{0,0},{5,5},{}}, Polygon{}}); });
        expect(scene.objects().size()==count,"invalid batch must not partially append");
        scene.select({line});
        rejects([&]{scene.replace(line,Polygon{});});
        scene.render(canvas,boundary);
        expect(canvas.pixels()==original && scene.selection()==std::vector<ObjectId>{line},"invalid replacement retains geometry, selection, pixels");
        rejects([&]{scene.replaceBatch({{line,LineSegment{{20,60},{90,60},{}}},{poly,Polygon{}}});});
        scene.render(canvas,boundary);
        expect(canvas.pixels()==original,"invalid batch edit must preserve every object");
        scene.replace(line,LineSegment{{20,60},{90,60},{{0,0,255},1,LineStyle::Solid}});
        scene.render(canvas,boundary);
        expect(at(50,50)==0xC86432 && at(50,60)==0x0000FF,"edit clears old pixels by redrawing underlay");
        expect(scene.objects()[1].id==line && scene.selection().front()==line,"replacement retains ID, order, selection");
        expect(scene.clipLines(RectD{40,40,70,80})==1,"clipping sees edited geometry");
        scene.render(canvas,boundary);
        expect(at(30,60)==0xC86432 && at(50,60)==0x0000FF,"clipping reveals underlay");
        expect(scene.hitTest({30,60})==poly && scene.hitTest({50,60})==line,"hit test uses visible clipped geometry");
        const auto clipped=canvas.pixels();
        scene.rebuild(); scene.render(canvas,boundary);
        expect(canvas.pixels()==clipped,"rebuild retains clipped view");
        rejects([&]{scene.clipLines(RectD{70,40,40,80});});
        scene.render(canvas,boundary); expect(canvas.pixels()==clipped,"bad clipping preserves current view");
        expect(scene.clipLines(RectD{120,100,150,110})==0,"rejecting all lines is a valid view");
        scene.render(canvas,boundary);
        expect(at(50,60)==0xC86432 && scene.count<LineSegment>()==1,"empty clipped view retains source line");
        scene.clearClipping(); scene.render(canvas,boundary);
        expect(at(30,60)==0x0000FF,"restoring source recovers rejected line");
        scene.erase(line); scene.render(canvas,boundary);
        expect(at(50,60)==0xC86432 && scene.selection().empty(),"delete reveals underlay and drops stale selection");
        const auto next=scene.add(LineSegment{{1,1},{4,4},{}});
        expect(next>line && scene.find(poly),"delete does not recycle IDs or invalidate other identities");
        scene.clear();
        const auto afterClear=scene.add(LineSegment{{0,0},{10,0},{}});
        expect(afterClear>next,"clear does not recycle stale IDs");
        scene.add(ArcSegment{{50,50},10,0,3.141592653589793,{}});
        scene.add(ArcByEndpoints{{20,80},{40,80},15,1,{}});
        scene.add(ArcThroughThreePoints{{60,80},{80,80},{70,65},{}});
        scene.add(RegionFill{{50,100},{1,2,3},{{100,40,60}}});
        scene.add(ClipWindow{{{120,20}}, {}});
        scene.render(canvas,boundary);
        const auto mixed=canvas.pixels(), mixedBoundary=boundary.pixels();
        scene.rebuild(); scene.render(canvas,boundary);
        expect(canvas.pixels()==mixed && boundary.pixels()==mixedBoundary,"all legacy object types survive rebuild");
        expect(!scene.hitTest({120,20},0),"reference window is not selectable");
        const auto curve=scene.add(BezierCurve{{{20.25,20.25},{40.5,40.5},{60.25,20.25}}, {}});
        scene.render(canvas,boundary);
        expect(at(40,30)==0 && at(20,20)==0 && at(60,20)==0,"de Casteljau curve raster has expected midpoint and endpoints");
        const auto& controls=std::get<BezierCurve>(scene.find(curve)->geometry).controlPoints;
        expect(controls[0].x==20.25,"source control points retain floating precision");
        scene.replace(curve,BezierCurve{{{20.25,20.25},{40.5,60.5},{60.25,20.25}}, {}});
        scene.render(canvas,boundary);
        expect(at(40,40)==0 && at(40,30)==0xFFFFFF,"control point replacement regenerates curve without stale pixels");
        rejects([&]{scene.replace(curve,BezierCurve{{{0,0},{std::numeric_limits<double>::quiet_NaN(),0}}, {}});});
        std::cout<<"Scene tests passed: identities, order, mutation rollback, selection, clipping, rebuild and control points.\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
