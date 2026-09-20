#include "interaction/arc_tool.hpp"

#include <cmath>
#include <limits>

namespace interaction {

std::optional<graphics::ArcSegment> ArcTool::click(graphics::Point point) {
    switch (state_) {
    case State::Idle:
        center_ = point;
        state_ = State::HaveCenter;
        return std::nullopt;
    case State::HaveCenter:
        startPoint_ = point;
        state_ = State::HaveStart;
        return std::nullopt;
    case State::HaveStart: {
        const double dx = (double(startPoint_->x) - center_->x);
        const double dy = (double(startPoint_->y) - center_->y);
        const double radius = std::sqrt(dx * dx + dy * dy);
        if (radius < 0.5 || radius > std::numeric_limits<int>::max()
            || (point.x == center_->x && point.y == center_->y)) {
            cancel();
            return std::nullopt;
        }

        const double startAngle = std::atan2(-dy, dx);
        const double dx2 = (double(point.x) - center_->x);
        const double dy2 = (double(point.y) - center_->y);
        const double endAngle = std::atan2(-dy2, dx2);

        graphics::ArcSegment arc;
        arc.center        = *center_;
        arc.radius        = static_cast<int>(std::lround(radius));
        arc.startAngleRad = startAngle;
        arc.endAngleRad   = endAngle;
        cancel();
        return arc;
    }
    }
    return std::nullopt;
}

void ArcTool::cancel() {
    state_ = State::Idle;
    center_.reset();
    startPoint_.reset();
}

} // namespace interaction