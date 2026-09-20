#pragma once

#include "graphics/types.hpp"

#include <cstddef>
#include <vector>

namespace graphics {

// 挑战问题模块的资源限制。
inline constexpr int kMaxEndpointArcRadius = 100'000;
inline constexpr std::size_t kMaxEndpointArcPixels = 2'000'000;

// ---- 几何数据：端点指定的圆弧段 ----------------------------------------

// 两点 + 半径定义的圆弧段：自动求解圆心并生成劣弧。
struct ArcByEndpoints {
    Point start{};             // 起始端点（屏幕整数像素）
    Point end{};               // 终止端点
    double radius = 0.0;       // 半径（正数）
    int side = 1;              // 圆心侧：+1 取 M + h·(-uy,ux)，-1 取另一侧
    StrokeStyle stroke{};
};

// 三点定义的圆弧段：圆心为两条弦垂直平分线的交点，
// 从 start 经 through 走向 end，自动生成经过第三点的弧。
struct ArcThroughThreePoints {
    Point start{};
    Point end{};
    Point through{};           // 圆弧必须经过的第三点
    StrokeStyle stroke{};
};

// ---- 生成接口 -----------------------------------------------------------
// 返回沿圆弧行进方向有序、相邻去重的像素序列；首像素为 start 的舍入点，
// 末像素为 end 的舍入点。几何圆心为浮点，不取整，保证端点落在圆上。
// 无解（弦长 > 2r、三点共线、点重合）抛 std::invalid_argument；
// 超过像素上限抛 std::length_error。
std::vector<Point> rasterizeArc(const ArcByEndpoints& arc);
std::vector<Point> rasterizeArc(const ArcThroughThreePoints& arc);

} // namespace graphics
