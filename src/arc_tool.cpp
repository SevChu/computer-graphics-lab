#include "interaction/arc_tool.hpp"
#include "graphics/rasterize_arc.hpp"

#include <cmath>

namespace interaction {
namespace {
std::optional<graphics::ArcSegment> makeArc(graphics::Point center,
                                           graphics::Point start, graphics::Point end) {
    const double dx = double(start.x) - center.x, dy = double(start.y) - center.y;
    const double radius = std::hypot(dx, dy);
    if (radius < 0.5 || radius > graphics::kMaxArcRadius
        || (end.x == center.x && end.y == center.y)) return std::nullopt;
    return graphics::ArcSegment{center, static_cast<int>(std::lround(radius)),
        std::atan2(-dy, dx), std::atan2(double(center.y) - end.y, double(end.x) - center.x), {}};
}
} // namespace

std::optional<graphics::ArcSegment> ArcTool::preview(graphics::Point point) const {
    if (state_ == State::HaveCenter) return makeArc(*center_, point, point);
    if (state_ == State::HaveStart) return makeArc(*center_, *startPoint_, point);
    return std::nullopt;
}

std::optional<graphics::ArcSegment> ArcTool::click(graphics::Point point) {
    switch (state_) {
    case State::Idle:
        center_ = point;
        state_ = State::HaveCenter;
        return std::nullopt;
    case State::HaveCenter:
        if (!makeArc(*center_, point, point)) return std::nullopt;
        startPoint_ = point;
        state_ = State::HaveStart;
        return std::nullopt;
    case State::HaveStart: {
        const auto arc = preview(point);
        if (arc) cancel();
        return arc;
    }
    }
    return std::nullopt;
}

void ArcTool::undo() {
    if (state_ == State::HaveStart) {
        startPoint_.reset();
        state_ = State::HaveCenter;
    } else cancel();
}

void ArcTool::cancel() {
    state_ = State::Idle;
    center_.reset();
    startPoint_.reset();
}
} // namespace interaction
