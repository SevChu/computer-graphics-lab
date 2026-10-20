#pragma once

#include "graphics/arc_by_endpoints.hpp"
#include "graphics/arc_segment.hpp"
#include "graphics/canvas.hpp"
#include "graphics/clip_line.hpp"
#include "graphics/polygon.hpp"
#include "graphics/transform2d.hpp"
#include "graphics/curve.hpp"
#include <optional>
#include <variant>
#include <utility>
#include <vector>

namespace graphics {

using ObjectId = std::uint64_t; // Zero is invalid; IDs are never reused within a Scene.

// Region fill is an independent raster object, not implicitly owned by a shape.
// Keep the seed as provenance and spans as its authoritative coverage.
struct RegionFill {
    Point seed;
    Color color;
    std::vector<ScanSpan> spans;
};
struct ClipWindow {
    std::vector<Point> vertices; // One/two vertices represent a degenerate window.
    StrokeStyle stroke{{150,150,150}, 1, LineStyle::Dashed};
};
using Geometry = std::variant<LineSegment, ArcSegment, ArcByEndpoints,
                              ArcThroughThreePoints, Polygon, RegionFill,
                              ClipWindow, BezierCurve, BSplineCurve>;
struct SceneObject {
    ObjectId id;
    Geometry geometry;
    Affine2D transform{};
};
struct ClippedLineState {
    ObjectId id;
    std::optional<LineSegment> line; // nullopt means hidden by clipping.
    Affine2D transform{}; // Clipped geometry has its own local coordinate frame.
};
struct SceneState {
    int width = 800, height = 600;
    ObjectId nextId = 1;
    std::vector<SceneObject> objects;
    std::vector<ClippedLineState> clipped;
    std::vector<ObjectId> selection; // Session history only; omitted from files.
};
struct RenderStats {
    std::size_t coverage = 0;
    std::size_t filled = 0;
    std::size_t spans = 0;
};
struct ContourPoint {
    ObjectId id;
    PointD point; // World-space pixel on the displayed stroke, including clipping.
};

// Owns source geometry, drawing order, selection, and disposable render caches.
// No platform/window dependencies. Mutations validate before committing.
class Scene {
public:
    Scene(int width, int height);
    const std::vector<SceneObject>& objects() const { return objects_; }
    SceneState snapshot() const;
    void restore(const SceneState& state, bool preserveIdHighWater = false);
    std::uint64_t revision() const { return revision_; }
    const SceneObject* find(ObjectId id) const;
    ObjectId add(Geometry geometry);
    std::vector<ObjectId> addBatch(std::vector<Geometry> geometry);
    void replace(ObjectId id, Geometry geometry); // Same ID/order; restores source view.
    void replaceBatch(std::vector<std::pair<ObjectId, Geometry>> replacements);
    // Atomic world-space operation, preserving IDs/styles/clipping. Lab 3.1/3.2/3.3
    // accepts translations, axis-aligned scaling and rotations. Unsupported
    // combinations (e.g. non-uniform scaling or shear of circular arcs)
    // are rejected as a whole without touching
    // the scene.
    void transformBatch(const std::vector<ObjectId>& ids, const Affine2D& operation);
    PointD centroid(ObjectId id) const;
    PointD selectionCentroid() const; // Equal weight for each selected object.
    bool erase(ObjectId id);
    void clear();
    template<class T> std::size_t count() const {
        std::size_t result = 0;
        for (const auto& object : objects_) result += std::holds_alternative<T>(object.geometry);
        return result;
    }
    RenderStats stats(ObjectId id) const;
    // render replays caches; rebuild regenerates them from source geometry.
    // Both preserve independent clipping results; original=true bypasses clipping.
    void render(Canvas& canvas, Canvas& boundary, bool original = false) const;
    void rebuild();
    std::size_t clipLines(const RectD& window);
    std::size_t clipLines(const std::vector<PointD>& window);
    void clearClipping() { if (!clipped_.empty()) { clipped_.clear(); ++revision_; } }
    bool hasClipping() const { return !clipped_.empty(); }

    std::optional<ObjectId> hitTest(Point point, int tolerance = 4) const;
    std::optional<ContourPoint> nearestContour(PointD point, double tolerance = 8,
                                              ObjectId only = 0, ObjectId exclude = 0) const;
    void select(const std::vector<ObjectId>& ids); // All-or-nothing validation.
    void selectAt(Point point, bool toggle = false);
    void clearSelection() { selected_.clear(); }
    const std::vector<ObjectId>& selection() const { return selected_; }
    void drawSelection(Canvas& overlay) const; // Never changes the scene/boundary.
    static const char* typeName(const Geometry& geometry);

private:
    struct Layer {
        std::vector<Point> pixels;
        Color color{};
        std::vector<Point> boundary;
        std::vector<ScanSpan> spans;
        bool eraseBoundary = false;
    };
    struct Raster { std::vector<Layer> layers; RenderStats stats; };
    struct Clipped { ObjectId id; std::optional<LineSegment> line; Raster raster; Affine2D transform{}; };
    Raster rasterize(const Geometry& geometry) const;
    Raster rasterize(const Geometry& geometry, const Affine2D& transform) const;
    const Raster& visibleRaster(std::size_t index, bool original = false) const;
    std::size_t clip(const std::variant<RectD, std::vector<PointD>>& window);
    int width_, height_;
    ObjectId nextId_ = 1;
    std::uint64_t revision_ = 0;
    std::vector<SceneObject> objects_;
    std::vector<Raster> rasters_;
    std::vector<Clipped> clipped_;
    std::vector<ObjectId> selected_;
};

} // namespace graphics
