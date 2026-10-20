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
        Scene moving(800,600); Canvas view(800,600),mask(800,600);
        const auto near=[](double a,double b){return std::abs(a-b)<1e-8;};
        const auto segment=moving.add(LineSegment{{100,100},{200,100},{}});
        const auto triangle=moving.add(Polygon{{{0,0},{120,0},{0,60}},{},{true,{20,80,120}}});
        const auto concave=moving.add(Polygon{{{0,0},{6,0},{6,2},{2,2},{2,6},{0,6}},{},{}});
        expect(near(moving.centroid(segment).x,150)&&near(moving.centroid(triangle).x,40)
            &&near(moving.centroid(triangle).y,20)&&near(moving.centroid(concave).x,2.2),"centroids use midpoint and signed area, not bounding box");
        const double pi=std::acos(-1.0);
        const auto semicircle=moving.add(ArcSegment{{300,300},30,0,pi,{}});
        const auto circle=moving.add(ArcSegment{{400,300},30,0,2*pi,{}});
        const auto arc2=moving.add(ArcByEndpoints{{290,300},{310,300},10,1,{}});
        const auto arc3=moving.add(ArcThroughThreePoints{{290,300},{310,300},{300,290},{}});
        expect(near(moving.centroid(semicircle).y,300-60/pi)&&near(moving.centroid(circle).y,300)
            &&near(moving.centroid(arc2).y,300-20/pi)&&near(moving.centroid(arc3).y,300-20/pi),"all arc encodings use arc-length centroid including full circle");
        moving.select({segment,triangle});
        expect(near(moving.selectionCentroid().x,95)&&near(moving.selectionCentroid().y,60),"mixed objects have equal weight in common pivot");
        const auto group=moving.selection();
        moving.transformBatch(group,translationTo(moving.selectionCentroid(),{200.25,180.75}));
        expect(near(moving.selectionCentroid().x,200.25)&&near(moving.selectionCentroid().y,180.75),"reference maps to exact floating target");
        expect(std::get<LineSegment>(moving.find(segment)->geometry).start.x==100,"transform never overwrites source geometry");
        moving.transformBatch(group,Affine2D::scaling(2,2));
        expect(near(moving.find(segment)->transform.a,2)&&near(moving.find(segment)->transform.d,2)
            &&std::get<LineSegment>(moving.find(segment)->geometry).start.x==100
            &&std::get<LineSegment>(moving.find(segment)->geometry).end.x==200,
            "axis-aligned scaling composes into the transform while source geometry stays intact");
        moving.transformBatch(group,Affine2D::scaling(0.5,0.5));
        const auto prior=moving.find(segment)->transform;
        rejects([&]{moving.transformBatch({segment,99999},Affine2D::translation(10,20));});
        rejects([&]{moving.transformBatch(group,Affine2D::translation(1e100,0));});
        rejects([&]{moving.transformBatch(group,Affine2D::translation(std::numeric_limits<double>::infinity(),0));});
        rejects([&]{moving.transformBatch(group,Affine2D::scaling(0,2));});
        rejects([&]{moving.transformBatch(group,Affine2D{std::numeric_limits<double>::quiet_NaN(),0,0,1,0,0});});
        expect(moving.find(segment)->transform.tx==prior.tx,"invalid batch leaves all transforms unchanged");
        moving.transformBatch(group,Affine2D::rotation(pi/2));
        expect(near(moving.centroid(segment).x,220.75)&&near(moving.centroid(segment).y,-255.25),
            "rotation composes into the transform and moves the centroid exactly");
        moving.transformBatch(group,Affine2D{1,0.5,0.5,1,0,0});
        expect(near(moving.centroid(segment).x,93.125)&&near(moving.centroid(segment).y,-144.875),
            "shear is accepted for lines and polygons by moving their control points");
        const auto arcPrior=moving.find(semicircle)->transform;
        rejects([&]{moving.transformBatch({semicircle},Affine2D{1,0.5,0.5,1,0,0});});
        expect(moving.find(semicircle)->transform.a==arcPrior.a
            &&moving.find(semicircle)->transform.tx==arcPrior.tx,"shear of arcs is rejected atomically");
        const auto sheared=moving.find(segment)->transform;
        for(int i=0;i<10;++i) moving.transformBatch(group,Affine2D::translation(0.1,0));
        expect(near(moving.find(segment)->transform.tx,sheared.tx+1),"subpixel translations accumulate without per-edit rounding");
        moving.render(view,mask); const auto movedPixels=view.pixels(); moving.rebuild(); moving.render(view,mask);
        expect(view.pixels()==movedPixels,"rebuild preserves transformation");

        Scene clippedMove(800,600);
        const auto l1=clippedMove.add(LineSegment{{10,100},{300,100},{}});
        const auto l2=clippedMove.add(LineSegment{{10,200},{300,200},{}});
        clippedMove.clipLines(RectD{100,0,200,300});
        clippedMove.transformBatch({l1},Affine2D::translation(25,10)); clippedMove.render(view,mask);
        expect(view.getPixel({125,110}).red==0&&view.getPixel({124,110}).red==255
            &&view.getPixel({100,200}).red==0&&view.getPixel({99,200}).red==255,"moving clipped line preserves its displayed portion and untouched clips");
        expect(clippedMove.hitTest({150,110})==l1&&clippedMove.hitTest({150,200})==l2,"selection follows translated visible shape");
        clippedMove.clearClipping();clippedMove.render(view,mask);
        expect(view.getPixel({35,110}).red==0,"restore reveals translated original source");
        clippedMove.clipLines(RectD{50,0,100,300});clippedMove.render(view,mask);
        expect(view.getPixel({50,110}).red==0&&view.getPixel({49,110}).red==255,"new clipping uses transformed source");

        Scene fills(800,600);
        const auto outline=fills.add(Polygon{{{10,10},{90,10},{90,90},{10,90}},{},{false,{}}});
        const auto region=fills.add(RegionFill{{20,20},{20,80,120},{{20,20,80},{21,20,80}}});
        fills.transformBatch({outline},Affine2D::translation(100,0)); fills.render(view,mask);
        expect(view.getPixel({30,20}).red==20&&view.getPixel({130,20}).red==255,"independent fill does not follow selected outline");
        fills.transformBatch({region},Affine2D::translation(-100,0));fills.render(view,mask);
        expect(view.getPixel({30,20}).red==255,"selected fill may move outside canvas");
        fills.transformBatch({region},Affine2D::translation(100,0));fills.render(view,mask);
        expect(view.getPixel({30,20}).red==20,"offscreen fill retains coverage when brought back");
        const auto partial=fills.add(Polygon{{{-30,200},{30,200},{30,250},{-30,250}},{},{true,{10,30,50}}});
        fills.transformBatch({partial},Affine2D::translation(100,0));fills.render(view,mask);
        expect(view.getPixel({80,220}).red==10,"translation rerasterizes full polygon rather than shifting viewport-clipped fill");
        Scene spinning(800,600);
        const auto block=spinning.add(Polygon{{{100,100},{140,100},{140,120},{100,120}},{},{true,{10,20,30}}});
        spinning.render(view,mask);
        expect(view.getPixel({105,115}).red==10 && view.getPixel({120,95}).red!=10,"rotation fixture starts unrotated");
        spinning.transformBatch({block},around({120,110},Affine2D::rotation(pi/2)));
        spinning.render(view,mask);
        expect(view.getPixel({120,95}).red==10 && view.getPixel({105,115}).red!=10,
            "polygon fill rotates 90 degrees counterclockwise about the pivot");
        const auto blob=spinning.add(RegionFill{{115,105},{40,50,60},{{105,210,221},{106,210,221}}});
        spinning.transformBatch({blob},around({210,105},Affine2D::rotation(pi/2)));
        spinning.render(view,mask);
        expect(view.getPixel({210,100}).red==40 && view.getPixel({220,105}).red!=40,
            "region fill rotates by resampling its pixel coverage");
        const auto wheel=spinning.add(ArcSegment{{400,300},50,0,pi,{}});
        spinning.transformBatch({wheel},around({400,300},Affine2D::rotation(pi/2)));
        expect(near(spinning.centroid(wheel).x,400-100/pi)&&near(spinning.centroid(wheel).y,300),
            "semicircle centroid rotates with the arc");
        const auto ring=spinning.add(ArcSegment{{400,300},50,0,2*pi,{}});
        spinning.transformBatch({ring},around({400,300},Affine2D::rotation(pi/3)));
        expect(near(spinning.centroid(ring).x,400)&&near(spinning.centroid(ring).y,300),
            "full circle is invariant under rotation about its center");
        rejects([&]{spinning.transformBatch({wheel},Affine2D::scaling(2,3));});
        expect(near(spinning.centroid(wheel).x,400-100/pi),"non-uniform scaling of a rotated arc is rejected atomically");
        const auto rotated=around({10,10},Affine2D::rotation(pi/2)).apply({20,10});
        const auto scaled=around({10,10},Affine2D::scaling(2,3)).apply({20,20});
        expect(near(rotated.x,10)&&near(rotated.y,0)&&near(scaled.x,30)&&near(scaled.y,40),"future transforms share composition and arbitrary pivot conventions");
        Scene coverage(800,600);
        const auto area=coverage.add(RegionFill{{20,20},{40,50,60},{{20,20,40},{21,20,40}}});
        coverage.transformBatch({area},Affine2D::scaling(2,3));coverage.render(view,mask);
        for(int y=59;y<=64;++y) for(int x=39;x<=78;++x)
            expect(view.getPixel({x,y}).red==40,"inverse sampling fills scaled coverage without holes");
        coverage.transformBatch({area},Affine2D::translation(1000,0));
        coverage.transformBatch({area},Affine2D::translation(-1000,0));coverage.render(view,mask);
        expect(view.getPixel({50,60}).red==40,"offscreen fill retains source coverage");
        Scene contours(800,600);
        auto outlineId=contours.add(Polygon{{{50,50},{150,50},{150,150},{50,150}},{},{true,{80,90,100}}});
        expect(!contours.nearestContour({100,100}),"filled interiors cannot be joining points");
        auto contact=contours.nearestContour({54,100});
        expect(contact&&contact->id==outlineId&&contact->point.x==50,"contour snap uses displayed border");
        auto clippedLine=contours.add(LineSegment{{200,200},{400,200},{}});
        contours.clipLines(RectD{250,150,350,250});
        expect(!contours.nearestContour({200,200},8,clippedLine)
            &&contours.nearestContour({250,200},8,clippedLine),"joining respects clipped visible contour");
        rejects([&]{coverage.transformBatch({area},Affine2D::scaling(1e200,1e200));});
        std::cout<<"Scene tests passed, including translation, centroids, clipping, fill isolation and affine composition.\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
