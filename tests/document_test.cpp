#include "graphics/document.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
using namespace graphics;
namespace {
void expect(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) { bool failed=false; try {action();} catch(const std::exception&) {failed=true;} expect(failed,"invalid operation must reject"); }
std::string contents(const std::filesystem::path& path) { std::ifstream in(path,std::ios::binary); return {std::istreambuf_iterator<char>(in),{}}; }
}
int main() {
    const auto root=std::filesystem::temp_directory_path()/ ("cgl-document-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(root);
    try {
        Document doc(800,600); Canvas canvas(800,600),boundary(800,600);
        auto pixels=[&] { doc.scene().render(canvas,boundary); return canvas.pixels(); };
        expect(!doc.dirty()&&!doc.canUndo()&&!doc.canRedo(),"new document starts clean");
        auto first=doc.scene().add(LineSegment{{10,10},{100,10},{}}); doc.commit("first");
        auto a=pixels();
        auto second=doc.scene().add(LineSegment{{10,20},{100,20},{}}); doc.commit("second");
        auto b=pixels();
        doc.scene().add(Polygon{{{20,30},{60,30},{60,70},{20,70}},{},{true,{200,100,50}}}); doc.commit("polygon");
        auto c=pixels();
        expect(doc.undo()&&pixels()==b&&doc.undo()&&pixels()==a,"multiple undo restores exact prior pixels");
        expect(doc.canRedo()&&doc.redoLabel()=="second","redo tracks next edit in order");
        doc.scene().select({first}); doc.scene().rebuild(); doc.commit("no-op");
        rejects([&]{doc.scene().add(Polygon{});}); doc.commit("rejected");
        expect(doc.canRedo(),"selection, redraw and invalid operations keep redo branch");
        expect(doc.redo()&&pixels()==b&&doc.redo()&&pixels()==c&&!doc.canRedo(),"multiple redo exactly reproduces all edits");
        doc.scene().clipLines(RectD{30,0,80,100}); doc.commit("clip"); auto clipped=pixels();
        expect(doc.undo()&&pixels()==c&&doc.redo()&&pixels()==clipped,"clipping is reversible including source and visible state");
        doc.scene().select({first,second});
        doc.setStrokeColor({30,80,200},true); auto colored=pixels();
        expect(colored!=clipped&&doc.scene().hasClipping(),"selected style edits preserve clipping");
        expect(doc.undo()&&pixels()==clipped&&doc.redo()&&pixels()==colored,"style redo restores exact color and clipping");
        doc.setWidth(5,true); auto thick=pixels();
        expect(thick!=colored,"line width edits selected shapes");
        doc.undo();
        doc.setStrokeColor(doc.stroke().color,false);
        expect(doc.canRedo(),"choosing unchanged default style keeps redo");
        doc.setLineStyle(LineStyle::Dashed,false);
        expect(!doc.canRedo(),"new style edit after undo drops only the abandoned redo branch");
        const auto path=(root/std::filesystem::u8path("图形 文档.cgl")).u8string();
        doc.save(path); const auto saved=pixels(); const auto savedText=contents(std::filesystem::u8path(path));
        expect(!doc.dirty()&&savedText.find("CGLDOC 2")==0,"save writes versioned editable document and clears dirty");
        auto added=doc.scene().add(LineSegment{{20,150},{100,150},{}}); doc.commit("after save");
        expect(doc.dirty()&&doc.undo()&&!doc.dirty(),"undo to savepoint becomes clean");
        expect(doc.redo()&&doc.dirty(),"redo away from savepoint becomes dirty");
        doc.undo(); doc.scene().add(LineSegment{{20,160},{100,160},{}});doc.commit("branch");
        expect(doc.dirty()&&!doc.canRedo(),"new branch is dirty even at an old history index");
        expect(doc.scene().objects().back().id>added,"undo must not reuse abandoned IDs");
        Document opened(800,600);opened.open(path);
        opened.scene().render(canvas,boundary);
        expect(canvas.pixels()==saved&&!opened.dirty()&&!opened.canUndo(),"open reproduces saved pixels/styles/clipping and starts a fresh history");
        expect(opened.scene().selection().empty(),"selection is transient and omitted from file");
        const auto originalText=encodeDocument({opened.scene().snapshot(),opened.stroke(),opened.fill()});
        const auto bad=root/"bad.cgl";
        {std::ofstream out(bad);out<<"CGLDOC 99\n";}
        rejects([&]{opened.open(bad.u8string());});
        expect(encodeDocument({opened.scene().snapshot(),opened.stroke(),opened.fill()})==originalText && opened.path()==path,"bad open leaves document and path intact");
        rejects([&]{opened.save((root/"missing"/"doc.cgl").u8string());});
        expect(opened.path()==path && contents(std::filesystem::u8path(path))==savedText,"failed save preserves previous file and path");
        opened.setWidth(7,false); opened.save(path);
        expect(!opened.dirty()&&contents(std::filesystem::u8path(path))!=savedText,"saving again atomically replaces an existing file");
        opened.scene().clear();opened.commit("clear");auto blank=Canvas(800,600).pixels();
        opened.scene().render(canvas,boundary);expect(canvas.pixels()==blank,"clear empties the document");
        opened.undo();opened.scene().render(canvas,boundary);expect(canvas.pixels()==saved,"undo clear restores entire scene");
        opened.redo();opened.scene().render(canvas,boundary);expect(canvas.pixels()==blank,"redo clear empties again");
        // Every geometry kind, full-precision controls, fill spans and hidden clips round trip.
        Document mixed(800,600);
        mixed.scene().add(ArcSegment{{200,200},40,0.125,4.123456789012345,{}});
        mixed.scene().add(ArcByEndpoints{{100,300},{200,300},70,1,{}});
        mixed.scene().add(ArcThroughThreePoints{{300,300},{400,300},{350,250},{}});
        mixed.scene().add(BezierCurve{{{100.125,100.5},{170.5,150.125},{210.25,101.75}}, {}});
        mixed.scene().add(RegionFill{{20,20},{10,30,50},{{20,20,40},{21,20,40}}});
        mixed.scene().add(ClipWindow{{{10,10},{20,10},{20,20},{10,20}}, {}});
        mixed.scene().add(LineSegment{{10,10},{20,10},{}});
        mixed.scene().clipLines(RectD{500,500,600,550});mixed.commit("mixed");
        auto text=encodeDocument({mixed.scene().snapshot(),mixed.stroke(),mixed.fill()});
        auto decoded=decodeDocument(text);Scene recovered(800,600);recovered.restore(decoded.scene);
        mixed.scene().render(canvas,boundary);const auto mixPixels=canvas.pixels(),mixBoundary=boundary.pixels();
        recovered.render(canvas,boundary);
        expect(canvas.pixels()==mixPixels&&boundary.pixels()==mixBoundary,"all types and boundary masks survive serialization");
        expect(encodeDocument(decoded)==text,"text roundtrip preserves every double and source ID exactly");
        auto duplicate=decoded.scene;duplicate.objects.push_back(duplicate.objects.front());
        rejects([&]{recovered.restore(duplicate);});
        auto dangling=decoded.scene;dangling.clipped.front().id=9999;rejects([&]{recovered.restore(dangling);});
        rejects([&]{decodeDocument(text+"junk");});
        rejects([&]{decodeDocument(text.substr(0,text.size()/2));});
        rejects([&]{decodeDocument("CGLDOC 1 CANVAS 800 600 NEXT_ID 1 DEFAULT STROKE 999 0 0 1 solid FILL 0 0 0 0 OBJECTS 0 CLIPPED 0 END");});
        Document translated(800,600);
        const auto moving=translated.scene().add(LineSegment{{10,10},{100,10},{}});translated.commit("line");
        translated.scene().clipLines(RectD{30,0,80,30});translated.commit("clip");
        translated.scene().select({moving});
        translated.transformObjects({moving},Affine2D::translation(10.25,20.75));
        const auto encodedMove=encodeDocument({translated.scene().snapshot(),translated.stroke(),translated.fill()});
        expect(translated.undo()&&translated.scene().find(moving)->transform.isIdentity(),"undo restores source transform");
        expect(translated.redo()&&translated.scene().find(moving)->transform.tx==10.25,"redo restores subpixel transform");
        auto recoveredMove=decodeDocument(encodedMove);Scene reloaded(800,600);reloaded.restore(recoveredMove.scene);
        translated.scene().render(canvas,boundary);auto translatedPixels=canvas.pixels();reloaded.render(canvas,boundary);
        expect(canvas.pixels()==translatedPixels&&reloaded.snapshot().clipped[0].transform.ty==20.75,"file preserves floating transforms of source and clipped view");
        auto legacy=decodeDocument("CGLDOC 1 CANVAS 800 600 NEXT_ID 2 DEFAULT STROKE 0 0 0 1 solid FILL 0 0 0 0 OBJECTS 1 OBJECT 1 LINE 10 10 100 10 STROKE 0 0 0 1 solid CLIPPED 0 END");
        reloaded.restore(legacy.scene);expect(reloaded.find(1)->transform.isIdentity(),"legacy v1 opens with identity transforms");
        const auto rotatedFile=decodeDocument("CGLDOC 2 CANVAS 800 600 NEXT_ID 2 DEFAULT STROKE 0 0 0 1 solid FILL 0 0 0 0 OBJECTS 1 OBJECT 1 LINE 10 10 100 10 STROKE 0 0 0 1 solid MATRIX 0 1 -1 0 0 0 CLIPPED 0 END");
        expect(rotatedFile.scene.objects[0].transform.isRotation(),"file accepts rotation transforms");
        rejects([&]{decodeDocument("CGLDOC 2 CANVAS 800 600 NEXT_ID 2 DEFAULT STROKE 0 0 0 1 solid FILL 0 0 0 0 OBJECTS 1 OBJECT 1 LINE 10 10 100 10 STROKE 0 0 0 1 solid MATRIX 0 0 0 2 0 0 CLIPPED 0 END");});
        const auto scaledFile=decodeDocument("CGLDOC 2 CANVAS 800 600 NEXT_ID 2 DEFAULT STROKE 0 0 0 1 solid FILL 0 0 0 0 OBJECTS 1 OBJECT 1 LINE 10 10 100 10 STROKE 0 0 0 1 solid MATRIX 2 0 0 3 0 0 CLIPPED 0 END");
        expect(scaledFile.scene.objects[0].transform.a==2&&scaledFile.scene.objects[0].transform.d==3,"file accepts axis-aligned scaling transforms");
        Document scaledDoc(800,600);
        const auto gear=scaledDoc.scene().add(LineSegment{{100,100},{200,100},{}});scaledDoc.commit("line");
        scaledDoc.scene().select({gear});
        scaledDoc.transformObjects({gear},Affine2D::scaling(2,3));
        expect(scaledDoc.scene().find(gear)->transform.a==2&&scaledDoc.scene().find(gear)->transform.d==3
            &&scaledDoc.undoLabel()=="放缩","scaling stores an exact transform and uses the scaling history label");
        expect(scaledDoc.undo()&&scaledDoc.scene().find(gear)->transform.isIdentity()
            &&scaledDoc.redo()&&scaledDoc.scene().find(gear)->transform.d==3,"scaling undo/redo restores the exact matrix");
        Document rotatedDoc(800,600);
        const auto blade=rotatedDoc.scene().add(LineSegment{{100,100},{200,100},{}});rotatedDoc.commit("line");
        rotatedDoc.scene().select({blade});
        const double pi=std::acos(-1.0);
        rotatedDoc.transformObjects({blade},around({150,100},Affine2D::rotation(pi/2)));
        expect(rotatedDoc.undoLabel()=="旋转","rotation uses the rotation history label");
        const auto encodedRotation=encodeDocument({rotatedDoc.scene().snapshot(),rotatedDoc.stroke(),rotatedDoc.fill()});
        auto decodedRotation=decodeDocument(encodedRotation);Scene reloadedRotation(800,600);reloadedRotation.restore(decodedRotation.scene);
        rotatedDoc.scene().render(canvas,boundary);const auto rotatedPixels=canvas.pixels();reloadedRotation.render(canvas,boundary);
        expect(canvas.pixels()==rotatedPixels,"rotation matrix survives a file roundtrip with exact pixels");
        expect(rotatedDoc.undo()&&rotatedDoc.scene().find(blade)->transform.isIdentity()
            &&rotatedDoc.redo()&&rotatedDoc.scene().find(blade)->transform.isRotation(),"rotation undo/redo restores the exact matrix");
        doc.newDocument();expect(!doc.dirty()&&!doc.canUndo()&&!doc.canRedo()&&doc.path().empty(),"new resets history and file identity");
        std::filesystem::remove_all(root);
        std::cout<<"Document tests passed: multi-step redo, branching, savepoints, styles, file roundtrip and atomic failures.\n";
    } catch(const std::exception& e) {std::filesystem::remove_all(root);std::cerr<<e.what()<<'\n';return 1;}
}
