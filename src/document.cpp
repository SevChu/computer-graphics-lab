#include "graphics/document.hpp"
#include "graphics/rasterize_stroke.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <random>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace graphics {
namespace {
constexpr std::size_t kMaxFileBytes = 16 * 1024 * 1024;
constexpr std::size_t kHistoryBytes = 64 * 1024 * 1024;
constexpr std::size_t kHistorySteps = 100;
bool equal(Color a, Color b) { return a.red==b.red && a.green==b.green && a.blue==b.blue; }
bool equal(StrokeStyle a, StrokeStyle b) { return equal(a.color,b.color) && a.width==b.width && a.lineStyle==b.lineStyle; }
bool equal(FillStyle a, FillStyle b) { return equal(a.color,b.color) && a.enabled==b.enabled; }
void color(std::ostream& out, Color c) { out<<int(c.red)<<' '<<int(c.green)<<' '<<int(c.blue); }
void stroke(std::ostream& out, StrokeStyle s) {
    out<<" STROKE "; color(out,s.color); out<<' '<<s.width<<' '<<(s.lineStyle==LineStyle::Solid?"solid":"dash");
}
void point(std::ostream& out, Point p) { out<<' '<<p.x<<' '<<p.y; }
void matrix(std::ostream& out, const Affine2D& m) {
    out<<" MATRIX "<<m.a<<' '<<m.b<<' '<<m.c<<' '<<m.d<<' '<<m.tx<<' '<<m.ty;
}
void geometry(std::ostream& out, const Geometry& value) {
    std::visit([&](const auto& g) {
        using T=std::decay_t<decltype(g)>;
        if constexpr (std::is_same_v<T,LineSegment>) { out<<"LINE"; point(out,g.start); point(out,g.end); stroke(out,g.stroke); }
        else if constexpr (std::is_same_v<T,ArcSegment>) { out<<"ARC"; point(out,g.center); out<<' '<<g.radius<<' '<<g.startAngleRad<<' '<<g.endAngleRad; stroke(out,g.stroke); }
        else if constexpr (std::is_same_v<T,ArcByEndpoints>) { out<<"ARC2"; point(out,g.start); point(out,g.end); out<<' '<<g.radius<<' '<<g.side; stroke(out,g.stroke); }
        else if constexpr (std::is_same_v<T,ArcThroughThreePoints>) { out<<"ARC3"; point(out,g.start); point(out,g.end); point(out,g.through); stroke(out,g.stroke); }
        else if constexpr (std::is_same_v<T,Polygon> || std::is_same_v<T,ClipWindow>) {
            out<<(std::is_same_v<T,Polygon>?"POLYGON":"WINDOW")<<' '<<g.vertices.size();
            for (auto p:g.vertices) point(out,p);
            stroke(out,g.stroke);
            if constexpr (std::is_same_v<T,Polygon>) { out<<" FILL "<<int(g.fill.enabled)<<' '; color(out,g.fill.color); }
        } else if constexpr (std::is_same_v<T,RegionFill>) {
            out<<"REGION"; point(out,g.seed); out<<' '; color(out,g.color); out<<' '<<g.spans.size();
            for (auto span:g.spans) out<<' '<<span.y<<' '<<span.xBegin<<' '<<span.xEnd;
        } else if constexpr (std::is_same_v<T,BSplineCurve>) {
            out<<"BSPLINE "<<g.degree<<' '<<g.controlPoints.size();
            for(auto p:g.controlPoints) out<<' '<<p.x<<' '<<p.y;
            out<<' '<<g.knots.size(); for(auto u:g.knots) out<<' '<<u;
            stroke(out,g.stroke);
        } else if constexpr (std::is_same_v<T,BezierCurve>) {
            out<<"BEZIER "<<g.controlPoints.size();
            for (auto p:g.controlPoints) out<<' '<<p.x<<' '<<p.y;
            stroke(out,g.stroke);
        }
    },value);
}
struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text):in(text) { in.imbue(std::locale::classic()); }
    template<class T> T value() { T v{}; if (!(in>>v)) throw std::invalid_argument("文档数据缺失或数值无效"); return v; }
    void word(const char* expected) { if (value<std::string>()!=expected) throw std::invalid_argument(std::string("文档格式无效，需要 ")+expected); }
    std::size_t count(std::size_t max) {
        auto n=value<long long>(); if(n<0 || static_cast<unsigned long long>(n)>max) throw std::length_error("文档数量超出限制");
        return static_cast<std::size_t>(n);
    }
    ObjectId id() {
        auto token=value<std::string>();
        if(token.empty() || token.find_first_not_of("0123456789")!=std::string::npos) throw std::invalid_argument("无效对象编号");
        return std::stoull(token);
    }
    Color color() { auto r=count(255),g=count(255),b=count(255); return {static_cast<std::uint8_t>(r),static_cast<std::uint8_t>(g),static_cast<std::uint8_t>(b)}; }
    Point point() { auto x=value<int>(),y=value<int>(); return {x,y}; }
    Affine2D matrix() {
        word("MATRIX"); Affine2D m;
        m.a=value<double>(); m.b=value<double>(); m.c=value<double>();
        m.d=value<double>(); m.tx=value<double>(); m.ty=value<double>();
        if(!m.invertible()) throw std::invalid_argument("文档矩阵必须为有限数值的可逆变换");
        return m;
    }
    StrokeStyle stroke() {
        word("STROKE"); auto c=color(); auto width=count(kMaxStrokeWidth); auto style=value<std::string>();
        if(width==0 || (style!="solid" && style!="dash")) throw std::invalid_argument("文档描边样式无效");
        return {c,static_cast<int>(width),style=="solid"?LineStyle::Solid:LineStyle::Dashed};
    }
    FillStyle fill() { word("FILL"); bool enabled=count(1)!=0; return {enabled,color()}; }
    Geometry geometry() {
        auto type=value<std::string>();
        if(type=="LINE") { auto a=point(),b=point(); return LineSegment{a,b,stroke()}; }
        if(type=="ARC") { auto c=point(); auto r=value<int>(); auto a=value<double>(),b=value<double>(); return ArcSegment{c,r,a,b,stroke()}; }
        if(type=="ARC2") { auto a=point(),b=point(); auto r=value<double>(); auto side=value<int>(); return ArcByEndpoints{a,b,r,side,stroke()}; }
        if(type=="ARC3") { auto a=point(),b=point(),c=point(); return ArcThroughThreePoints{a,b,c,stroke()}; }
        if(type=="POLYGON" || type=="WINDOW") {
            const auto n=count(128); std::vector<Point> vertices; for(std::size_t i=0;i<n;++i) vertices.push_back(point());
            auto s=stroke(); if(type=="WINDOW") return ClipWindow{vertices,s};
            return Polygon{vertices,s,fill()};
        }
        if(type=="REGION") {
            RegionFill region; region.seed=point(); region.color=color(); const auto n=count(480000);
            for(std::size_t i=0;i<n;++i) { auto y=value<int>(),a=value<int>(),b=value<int>(); region.spans.push_back({y,a,b}); }
            return region;
        }
        if(type=="BSPLINE") {
            BSplineCurve curve; curve.degree=value<int>(); const auto n=count(128);
            for(std::size_t i=0;i<n;++i) { auto x=value<double>(),y=value<double>();curve.controlPoints.push_back({x,y}); }
            const auto k=count(256);for(std::size_t i=0;i<k;++i) curve.knots.push_back(value<double>());
            curve.stroke=stroke();validateBSpline(curve);return curve;
        }
        if(type=="BEZIER") {
            BezierCurve curve; const auto n=count(128);
            for(std::size_t i=0;i<n;++i) { auto x=value<double>(),y=value<double>(); curve.controlPoints.push_back({x,y}); }
            curve.stroke=stroke(); return curve;
        }
        throw std::invalid_argument("未知图形类型："+type);
    }
};
}
std::string encodeDocument(const DocumentContent& content) {
    std::ostringstream out; out.imbue(std::locale::classic()); out<<std::setprecision(std::numeric_limits<double>::max_digits10);
    const bool hasSpline=std::any_of(content.scene.objects.begin(),content.scene.objects.end(),[](const auto& o){return std::holds_alternative<BSplineCurve>(o.geometry);});
    out<<"CGLDOC "<<(hasSpline?3:2)<<"\nCANVAS "<<content.scene.width<<' '<<content.scene.height<<"\nNEXT_ID "<<content.scene.nextId<<"\nDEFAULT";
    stroke(out,content.stroke); out<<" FILL "<<int(content.fill.enabled)<<' '; color(out,content.fill.color);
    out<<"\nOBJECTS "<<content.scene.objects.size()<<'\n';
    for(const auto& object:content.scene.objects) { out<<"OBJECT "<<object.id<<' '; geometry(out,object.geometry); matrix(out,object.transform); out<<'\n'; }
    out<<"CLIPPED "<<content.scene.clipped.size()<<'\n';
    for(const auto& clip:content.scene.clipped) {
        out<<"CLIP "<<clip.id<<' '<<int(clip.line.has_value());
        if(clip.line) { out<<' '; geometry(out,*clip.line); } matrix(out,clip.transform); out<<'\n';
    }
    out<<"END\n";
    auto result=out.str(); if(result.size()>kMaxFileBytes) throw std::length_error("文档超过 16 MiB 限制");
    return result;
}
DocumentContent decodeDocument(const std::string& text) {
    if(text.size()>kMaxFileBytes) throw std::length_error("文档超过 16 MiB 限制");
    Reader r(text); r.word("CGLDOC"); const auto version=r.value<int>();
    if(version!=1 && version!=2 && version!=3) throw std::invalid_argument("不支持此文档版本");
    DocumentContent result; r.word("CANVAS"); result.scene.width=r.value<int>(); result.scene.height=r.value<int>();
    if(result.scene.width!=800 || result.scene.height!=600) throw std::invalid_argument("当前仅支持 800 × 600 文档");
    r.word("NEXT_ID"); result.scene.nextId=r.id(); r.word("DEFAULT"); result.stroke=r.stroke(); result.fill=r.fill();
    r.word("OBJECTS"); auto n=r.count(10000);
    for(std::size_t i=0;i<n;++i) {
        r.word("OBJECT"); auto id=r.id(); auto g=r.geometry();
        auto transform=version>=2 ? r.matrix() : Affine2D{};
        result.scene.objects.push_back({id,std::move(g),transform});
    }
    r.word("CLIPPED"); n=r.count(result.scene.objects.size());
    for(std::size_t i=0;i<n;++i) {
        r.word("CLIP"); auto id=r.id(); bool visible=r.count(1)!=0;
        std::optional<LineSegment> line;
        if(visible) { auto value=r.geometry(); if(!std::holds_alternative<LineSegment>(value)) throw std::invalid_argument("裁剪结果必须是直线"); line=std::get<LineSegment>(value); }
        auto transform=version>=2 ? r.matrix() : Affine2D{};
        result.scene.clipped.push_back({id,line,transform});
    }
    r.word("END"); r.in>>std::ws; if(!r.in.eof()) throw std::invalid_argument("文档末尾有额外数据");
    return result; // Scene::restore validates geometry and all cross references atomically.
}
Document::Document(int width,int height):scene_(width,height) {
    history_.push_back({content(),"",nextId_++,0}); savedId_=history_.back().id;
}
DocumentContent Document::content() const { return {scene_.snapshot(),stroke_,fill_}; }
void Document::commit(const std::string& label) {
    const auto& previous=history_[cursor_].content;
    if(sceneRevision_==scene_.revision() && equal(stroke_,previous.stroke) && equal(fill_,previous.fill)) return;
    auto state=content(); const auto encoded=encodeDocument(state); const auto bytes=encoded.size();
    if (encoded==encodeDocument(previous)) { sceneRevision_=scene_.revision(); return; }
    // Allocate before dropping a redo branch so allocation failure retains history.
    Entry entry{std::move(state),label,nextId_,bytes};
    history_.reserve(cursor_+2);
    history_.resize(cursor_+1); history_.push_back(std::move(entry)); ++nextId_; ++cursor_;
    std::size_t total=0; for(const auto& entry:history_) total+=entry.bytes;
    while(history_.size()>2 && (history_.size()>kHistorySteps+1 || total>kHistoryBytes)) {
        total-=history_.front().bytes; history_.erase(history_.begin()); --cursor_;
    }
    sceneRevision_=scene_.revision();
}
void Document::restore(std::size_t cursor) {
    const auto& state=history_[cursor].content;
    scene_.restore(state.scene,true); stroke_=state.stroke; fill_=state.fill;
    cursor_=cursor; sceneRevision_=scene_.revision();
}
bool Document::undo() { if(!canUndo()) return false; restore(cursor_-1); return true; }
bool Document::redo() { if(!canRedo()) return false; restore(cursor_+1); return true; }
std::string Document::undoLabel() const { return canUndo()?history_[cursor_].label:""; }
std::string Document::redoLabel() const { return canRedo()?history_[cursor_+1].label:""; }
void Document::reset(DocumentContent state,std::string path) {
    Scene prepared(state.scene.width,state.scene.height); prepared.restore(state.scene);
    auto bytes=encodeDocument(state).size();
    std::vector<Entry> history{{std::move(state),"",nextId_,bytes}};
    scene_=std::move(prepared); stroke_=history.front().content.stroke; fill_=history.front().content.fill;
    history_.swap(history); cursor_=0; savedId_=nextId_++; sceneRevision_=scene_.revision(); path_=std::move(path);
}
void Document::newDocument() { DocumentContent empty; reset(std::move(empty),{}); }
void Document::open(const std::string& path) {
    auto file=std::filesystem::u8path(path);
    if(std::filesystem::file_size(file)>kMaxFileBytes) throw std::length_error("文档超过 16 MiB 限制");
    std::ifstream in(file,std::ios::binary); if(!in) throw std::runtime_error("无法读取文档");
    // Bound reads even if a file grows after file_size().
    std::string text; char block[4096];
    while(in.read(block,sizeof(block)) || in.gcount()) {
        text.append(block,static_cast<std::size_t>(in.gcount()));
        if(text.size()>kMaxFileBytes) throw std::length_error("文档超过 16 MiB 限制");
    }
    if(in.bad()) throw std::runtime_error("读取文档失败");
    reset(decodeDocument(text),path);
}
void Document::save(const std::string& path) {
    commit("编辑");
    if(path.empty()) throw std::invalid_argument("未选择保存路径");
    const auto text=encodeDocument(content());
    const auto target=std::filesystem::absolute(std::filesystem::u8path(path));
    std::filesystem::path temporary;
    std::random_device random;
    for(int i=0;i<32;++i) {
        auto candidate=target.parent_path()/std::filesystem::u8path(".cgl-save-"+std::to_string(random()));
        if(std::filesystem::create_directory(candidate)) { temporary=std::move(candidate); break; }
    }
    if(temporary.empty()) throw std::runtime_error("无法创建临时保存文件");
    const auto data=temporary/"document";
    try {
        std::ofstream out(data,std::ios::binary|std::ios::trunc);
        out.write(text.data(),static_cast<std::streamsize>(text.size())); out.flush();
        if(!out) throw std::runtime_error("写入失败，原文件未修改");
        out.close(); if(out.fail()) throw std::runtime_error("关闭文件失败，原文件未修改");
#ifdef _WIN32
        if(!MoveFileExW(data.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("替换文件失败，原文件未修改");
#else
        std::filesystem::rename(data,target);
#endif
    } catch(...) { std::error_code ignored; std::filesystem::remove_all(temporary,ignored); throw; }
    std::error_code ignored; std::filesystem::remove(temporary,ignored);
    path_=path; savedId_=history_[cursor_].id;
}
void Document::changeStyle(const std::optional<Color>& strokeColor,const std::optional<Color>& fillColor,
                           const std::optional<int>& width,const std::optional<LineStyle>& style,bool selected) {
    if(width && (*width<1 || *width>kMaxStrokeWidth)) throw std::invalid_argument("线宽必须为 1～101");
    if(style && *style!=LineStyle::Solid && *style!=LineStyle::Dashed) throw std::invalid_argument("线型无效");
    auto state=scene_.snapshot(); bool changed=false;
    if(selected) for(auto& object:state.objects) {
        if(std::find(state.selection.begin(),state.selection.end(),object.id)==state.selection.end()) continue;
        std::visit([&](auto& g) {
            using T=std::decay_t<decltype(g)>;
            if constexpr (std::is_same_v<T,RegionFill>) {
                if(fillColor && !equal(g.color,*fillColor)) { g.color=*fillColor; changed=true; }
            } else {
                auto old=g.stroke;
                if(strokeColor) g.stroke.color=*strokeColor;
                if(width) g.stroke.width=*width;
                if(style) g.stroke.lineStyle=*style;
                changed=changed || !equal(old,g.stroke);
                if constexpr (std::is_same_v<T,Polygon>) if(fillColor && !equal(g.fill.color,*fillColor)) { g.fill.color=*fillColor; changed=true; }
            }
        },object.geometry);
    }
    if(changed) {
        // Styling must not throw away the current clipping view.
        for(auto& c:state.clipped) if(c.line) {
            const auto it=std::find_if(state.objects.begin(),state.objects.end(),[&](const auto& o){return o.id==c.id;});
            c.line->stroke=std::get<LineSegment>(it->geometry).stroke;
        }
        scene_.restore(state,true);
    }
    if(strokeColor) stroke_.color=*strokeColor;
    if(fillColor) fill_.color=*fillColor;
    if(width) stroke_.width=*width;
    if(style) stroke_.lineStyle=*style;
    commit("修改样式");
}
void Document::setStrokeColor(Color c,bool selected) { changeStyle(c,{},{},{},selected); }
void Document::setFillColor(Color c,bool selected) { changeStyle({},c,{},{},selected); }
void Document::setWidth(int w,bool selected) { changeStyle({},{},w,{},selected); }
void Document::setLineStyle(LineStyle s,bool selected) { changeStyle({},{},{},s,selected); }
void Document::transformObjects(const std::vector<ObjectId>& ids,const Affine2D& operation,
                                const std::string& label) {
    auto prepared=scene_; prepared.transformBatch(ids,operation);
    if(operation.isIdentity()) return;
    (void)encodeDocument({prepared.snapshot(),stroke_,fill_});
    // Selection is transient and may have changed since the previous edit.
    // Keep it on both sides of this geometry-only undo step.
    history_[cursor_].content.scene.selection=scene_.selection();
    auto previous=std::move(scene_); scene_=std::move(prepared);
    try { commit(!label.empty() ? label : operation.isTranslation() ? "平移" : operation.isRotation() ? "旋转" : "放缩"); }
    catch(...) { scene_=std::move(previous); throw; }
}
} // namespace graphics
