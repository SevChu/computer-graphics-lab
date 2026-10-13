#pragma once

#include "graphics/arc_segment.hpp"

#include <optional>

namespace interaction {

// 三次点击完成一段圆弧：
//   1) 圆心        -> 返回 nullopt
//   2) 圆弧起点    -> 返回 nullopt（同时确定半径与起始角）
//   3) 圆弧终点    -> 返回 ArcSegment（终止角由第三次点击方向决定）
class ArcTool {
public:
    enum class State { Idle, HaveCenter, HaveStart };

    State state() const { return state_; }
    std::optional<graphics::Point> center() const { return center_; }
    std::optional<graphics::Point> startPoint() const { return startPoint_; }

    std::optional<graphics::ArcSegment> click(graphics::Point point);
    // Preview never consumes selections. Invalid points preserve current state.
    std::optional<graphics::ArcSegment> preview(graphics::Point point) const;
    void undo();
    void cancel();

private:
    State state_ = State::Idle;
    std::optional<graphics::Point> center_;
    std::optional<graphics::Point> startPoint_;
};

} // namespace interaction