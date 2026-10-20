#include "interaction/curve_editor.hpp"
#include "interaction/join_tool.hpp"
#include <iostream>
#include <random>
#include <limits>
using namespace graphics;
void require(bool b,const char* m) {if(!b) throw std::runtime_error(m);}
bool near(PointD a,PointD b,double e=1e-8) {return std::hypot(a.x-b.x,a.y-b.y)<e;}
template<class F> void rejects(F f) {bool failed=false;try{f();}catch(const std::exception&){failed=true;}require(failed,"invalid curve accepted");}
// Independent Cox-de Boor basis evaluation to check de Boor indexing at knots.
double basis(int i,int p,double u,const std::vector<double>& k) {
    if(p==0) return k[i]<=u&&u<k[i+1]?1:0;
    double a=0,b=0;
    if(k[i+p]!=k[i]) a=(u-k[i])/(k[i+p]-k[i])*basis(i,p-1,u,k);
    if(k[i+p+1]!=k[i+1]) b=(k[i+p+1]-u)/(k[i+p+1]-k[i+1])*basis(i+1,p-1,u,k);
    return a+b;
}
int main() {
 try {
    std::vector<PointD> p{{0,0},{100,200},{200,0}};
    require(near(evaluateBezier(p,.5),{100,100}),"quadratic midpoint");
    require(near(evaluateBezier(p,0),p.front())&&near(evaluateBezier(p,1),p.back()),"Bezier endpoints");
    for(int degree=1;degree<=7;++degree) {
        std::vector<PointD> controls;for(int i=0;i<=degree;++i) controls.push_back({double(i*21),double((i%3)*37)});
        BSplineCurve c{controls,degree,uniformClampedKnots(controls.size(),degree),{}};
        for(int j=0;j<=100;++j) require(near(evaluateBezier(controls,j/100.),evaluateBSpline(c,j/100.)),"Bezier/B-spline equivalence");
    }
    for(int degree=1;degree<=5;++degree) {
        BSplineCurve c{{{20,200},{70,30},{180,450},{240,90},{400,160},{480,280},{580,40},{700,220}},degree,{}, {}};
        c.knots=uniformClampedKnots(c.controlPoints.size(),degree);
        for(int j=0;j<100;++j) {
            double u=j/100.;PointD expected{};
            for(int i=0;i<int(c.controlPoints.size());++i) {double b=basis(i,degree,u,c.knots);expected.x+=b*c.controlPoints[i].x;expected.y+=b*c.controlPoints[i].y;}
            require(near(expected,evaluateBSpline(c,u)),"de Boor vs independent basis");
        }
        auto path=rasterizeBSpline(c);require(path.front().x==20&&path.back().x==700,"raster endpoints");
        for(std::size_t i=1;i<path.size();++i) require(std::abs(path[i].x-path[i-1].x)<=1&&std::abs(path[i].y-path[i-1].y)<=1,"continuous raster");
    }
    auto overshoot=rasterizeBezier({{{0,0},{200,0},{20,0}}, {}});
    require(std::any_of(overshoot.begin(),overshoot.end(),[](auto p){return p.x>90;}),"collinear overshoot preserved");
    require(rasterizeBezier({{{20,20},{20,20},{20,20}}, {}}).size()==1,"coincident controls");
    auto loop=rasterizeBezier({{{50,50},{200,50},{50,200},{50,50}}, {}});require(loop.size()>100,"closed endpoint does not collapse curve");
    rejects([&]{evaluateBezier({},0);});rejects([&]{evaluateBezier(p,1.01);});
    rejects([&]{uniformClampedKnots(3,3);});rejects([&]{rasterizeBezier({{{0,0},{std::numeric_limits<double>::infinity(),0}}, {}});});
    Document doc(800,600);interaction::CurveEditor editor(doc);
    editor.begin(false);editor.append({100,300});editor.append({200,100});editor.append({400,300});require(editor.finish(),"finish curve");
    auto id=doc.scene().selection().front();auto source=encodeDocument({doc.scene().snapshot(),doc.stroke(),doc.fill()});
    require(editor.press({200,100}),"hit control handle");editor.move(Point{250,150});
    require(encodeDocument({doc.scene().snapshot(),doc.stroke(),doc.fill()})==source,"drag must not mutate scene");
    editor.cancelDrag();require(encodeDocument({doc.scene().snapshot(),doc.stroke(),doc.fill()})==source,"cancel exact restore");
    editor.press({200,100});editor.move(Point{250,150});editor.release();
    require(near(std::get<BezierCurve>(doc.scene().find(id)->geometry).controlPoints[1],{250,150}),"release commits");
    require(doc.undo(),"drag undo");require(near(std::get<BezierCurve>(doc.scene().find(id)->geometry).controlPoints[1],{200,100}),"one undo restores entire drag");
    doc.redo();doc.transformObjects({id},Affine2D::translation(20,30));
    editor.setPoint(id,1,{300,200});require(near(std::get<BezierCurve>(doc.scene().find(id)->geometry).controlPoints[1],{280,170}),"world to local edit");
    BSplineCurve spline{{{50,300},{100,100},{200,100},{300,300},{400,200}},3,uniformClampedKnots(5,3),{}};
    auto sid=doc.scene().add(spline);doc.commit("spline");
    auto text=encodeDocument({doc.scene().snapshot(),doc.stroke(),doc.fill()});require(text.rfind("CGLDOC 3",0)==0,"new primitive format version");
    auto decoded=decodeDocument(text);Scene scene(800,600);scene.restore(decoded.scene);
    require(scene.count<BSplineCurve>()==1&&std::get<BSplineCurve>(scene.find(sid)->geometry).knots==spline.knots,"spline document roundtrip");
    rejects([&]{editor.setDegree(5,sid);});editor.setDegree(2,sid);editor.setPoint(sid,0,{},true);
    require(std::get<BSplineCurve>(doc.scene().find(sid)->geometry).controlPoints.size()==4,"delete regenerates knots");
    auto bad=spline;bad.knots[4]=.4;rejects([&]{doc.scene().add(bad);});
    auto line=doc.scene().add(LineSegment{{0,0},{300,0},{}});doc.scene().clipLines(RectD{100,0,200,100});
    editor.setPoint(id,1,{320,220});require(doc.scene().hasClipping()&&doc.scene().snapshot().clipped.front().id==line,"editing curve preserves unrelated clipping");
    // Compare transformed source curves with independently transformed controls.
    for(bool useSpline:{false,true}) {
        Document transformed(800,600);interaction::CurveEditor edit(transformed);
        Geometry g=BezierCurve{{{100,200},{140,80},{240,100},{300,220}},{}};
        if(useSpline) g=BSplineCurve{{{100,200},{140,80},{240,100},{300,220}},2,uniformClampedKnots(4,2),{}};
        auto object=transformed.scene().add(g);transformed.commit("curve");transformed.scene().select({object});
        const auto matrix=around({200,200},Affine2D::rotation(.4))*around({200,200},Affine2D::scaling(-1.5,.7));
        transformed.transformObjects({object},matrix);
        auto expected=g;
        std::visit([&](auto& curve) {
            using T=std::decay_t<decltype(curve)>;
            if constexpr(std::is_same_v<T,BezierCurve>||std::is_same_v<T,BSplineCurve>)
                for(auto& cp:curve.controlPoints) cp=matrix.apply(cp);
        },expected);
        Scene reference(800,600);auto rid=reference.add(expected);
        Canvas actual(800,600),wanted(800,600),boundary(800,600);
        transformed.scene().render(actual,boundary);reference.render(wanted,boundary);
        require(actual.pixels()==wanted.pixels(),"scale/rotate/mirror both curve types from source");
        require(near(transformed.scene().centroid(object),reference.centroid(rid)),"world arc-length centroid after nonuniform scale");
        auto pos=matrix.apply({140,80});
        require(edit.press({int(std::lround(pos.x)),int(std::lround(pos.y))}),"transformed handle hit");
        edit.move(Point{320,180});require(edit.dragging(),"transformed drag remains active");edit.release();
        require(near(edit.state().position,{320,180}),"inverse affine maps dragged handle exactly");
        transformed.undo();transformed.scene().render(actual,boundary);
        require(actual.pixels()==wanted.pixels(),"one undo restores transformed control geometry");
        auto saved=decodeDocument(encodeDocument({transformed.scene().snapshot(),transformed.stroke(),transformed.fill()}));
        Scene reopened(800,600);reopened.restore(saved.scene);reopened.render(actual,boundary);
        require(actual.pixels()==wanted.pixels(),"v2/v3 affine curve roundtrip");
    }
    Document joined(800,600);interaction::JoinTool join(joined);
    auto first=joined.scene().add(LineSegment{{20,30},{120,30},{}});
    auto second=joined.scene().add(BezierCurve{{{300,200},{350,100},{400,200}},{}});
    joined.commit("fixtures");join.begin();require(!join.click({119,32}),"source snapped without commit");
    auto before=encodeDocument({joined.scene().snapshot(),joined.stroke(),joined.fill()});
    join.move(Point{300,201});Canvas preview(800,600);join.overlay(preview);
    require(before==encodeDocument({joined.scene().snapshot(),joined.stroke(),joined.fill()}),"join preview preserves source document");
    join.cancel();require(!join.active&&!joined.canRedo(),"cancel never creates history");
    join.byCoordinates(first,{120,30},second,{300,200});
    require(joined.undoLabel()=="拼接"&&near(joined.scene().find(first)->transform.apply({120,30}),{300,200}),"only source translated to target");
    require(joined.scene().find(second)->transform.isIdentity(),"target fixed");
    joined.undo();require(joined.scene().find(first)->transform.isIdentity()
        &&joined.scene().selection()==std::vector<ObjectId>{first},"joining is one undo step and preserves source selection");
    rejects([&]{join.byCoordinates(first,{120,30},first,{20,30});});
    rejects([&]{join.byCoordinates(first,{500,500},second,{300,200});});
    require(joined.canRedo(),"invalid join preserves redo");
    std::cout<<"Curve tests passed: degree 1..7, independent basis comparison, raster continuity, degeneracy, transactional drag, transform editing, history and v3 persistence.\n";
 } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
