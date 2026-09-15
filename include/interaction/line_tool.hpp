#pragma once

#include "graphics/types.hpp"

#include <optional>

namespace interaction {

// Two-point selection, independent of Windows mouse messages or rendering.
class LineTool {
public:
    std::optional<graphics::LineSegment> click(graphics::Point point) {
        if (!start_) {
            start_ = point;
            return std::nullopt;
        }
        graphics::LineSegment line{*start_, point, {}};
        start_.reset();
        return line;
    }

    void cancel() { start_.reset(); }
    const std::optional<graphics::Point>& start() const { return start_; }

private:
    std::optional<graphics::Point> start_;
};

} // namespace interaction
