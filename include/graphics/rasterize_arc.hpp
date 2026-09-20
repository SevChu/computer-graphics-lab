#pragma once

#include "arc_segment.hpp"

#include <cstddef>
#include <vector>

namespace graphics {

// 圆弧生成的资源限制：中点圆算法整圈约产生 8r 个对称像素。
inline constexpr int kMaxArcRadius = 60'000;

// 用 Bresenham 中点圆算法光栅化一段圆弧。
// 只保留落在 [startAngleRad, endAngleRad] 逆时针范围内的像素。
// 若 start == end 则生成整圆。
// 返回的像素沿圆弧排列。
// 非有限角度或输出坐标超出 int 范围时抛 std::invalid_argument。
// 半径超过 kMaxArcRadius 时在生成前抛 std::length_error。
std::vector<Point> rasterizeArc(Point center, int radius,
                                double startAngleRad, double endAngleRad);

// 便捷重载：光栅化整个 ArcSegment。
std::vector<Point> rasterizeArc(const ArcSegment& arc);

} // namespace graphics