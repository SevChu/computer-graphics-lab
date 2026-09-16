#pragma once

#include "arc_segment.hpp"

#include <vector>

namespace graphics {

// 用 Bresenham 中点圆算法光栅化一段圆弧。
// 只保留落在 [startAngleRad, endAngleRad] 逆时针范围内的像素。
// 若 start == end 则生成整圆。
// 返回的像素沿圆弧排列。
std::vector<Point> rasterizeArc(Point center, int radius,
                                double startAngleRad, double endAngleRad);

// 便捷重载：光栅化整个 ArcSegment。
std::vector<Point> rasterizeArc(const ArcSegment& arc);

} // namespace graphics