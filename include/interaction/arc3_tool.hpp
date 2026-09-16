#pragma once

#include "graphics/arc_by_endpoints.hpp"

#include <optional>

namespace interaction {

// 挑战问题的鼠标交互：三次点击完成一段过三点的圆弧。
//   1) 圆弧起点   -> 返回 nullopt
//   2) 圆弧终点   -> 返回 nullopt
//   3) 弧上一点   -> 返回 ArcThroughThreePoints
// 工具只负责收集三个点；共线等无解情况由 rasterizeArc 在提交时报告，
// 与键盘 a3 命令走同一条求解路径。
class Arc3Tool {
public:
    enum class State { Idle, HaveStart, HaveEnd };

    State state() const { return state_; }
    std::optional<graphics::Point> startPoint() const { return start_; }
    std::optional<graphics::Point> endPoint() const { return end_; }

    std::optional<graphics::ArcThroughThreePoints> click(graphics::Point point) {
        switch (state_) {
        case State::Idle:
            start_ = point;
            state_ = State::HaveStart;
            return std::nullopt;
        case State::HaveStart:
            end_ = point;
            state_ = State::HaveEnd;
            return std::nullopt;
        case State::HaveEnd: {
            graphics::ArcThroughThreePoints arc;
            arc.start = *start_;
            arc.end = *end_;
            arc.through = point;
            cancel();
            return arc;
        }
        }
        return std::nullopt;
    }

    void cancel() {
        state_ = State::Idle;
        start_.reset();
        end_.reset();
    }

private:
    State state_ = State::Idle;
    std::optional<graphics::Point> start_;
    std::optional<graphics::Point> end_;
};

} // namespace interaction
