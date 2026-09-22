#pragma once

#include "graphics/polygon.hpp"
#include <utility>

namespace interaction {

class PolygonTool {
public:
    // Reject an invalid new edge without losing previously accepted vertices.
    void click(graphics::Point point) {
        auto candidate = vertices_;
        candidate.push_back(point);
        graphics::validatePolygonPath(candidate, false);
        vertices_ = std::move(candidate);
    }

    // Does not consume the draft: the application clears it only after both
    // geometry validation and rendering have succeeded.
    graphics::Polygon finish(graphics::StrokeStyle stroke = {}, graphics::FillStyle fill = {}) const {
        graphics::validatePolygonPath(vertices_, true);
        return {vertices_, stroke, fill};
    }
    void undo() { if (!vertices_.empty()) vertices_.pop_back(); }
    void cancel() { vertices_.clear(); }
    const std::vector<graphics::Point>& vertices() const { return vertices_; }

private:
    std::vector<graphics::Point> vertices_;
};

} // namespace interaction
