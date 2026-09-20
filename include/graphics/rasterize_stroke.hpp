#pragma once

#include "graphics/types.hpp"

#include <cstddef>
#include <vector>

namespace graphics {

// 样式处理的资源限制（教学程序用，不是画布坐标限制）。
inline constexpr int kMaxStrokeWidth = 101;          // 线宽上限（正整数）
inline constexpr double kDefaultDashOn = 6.0;        // 虚线实段长度（像素）
inline constexpr double kDefaultDashOff = 4.0;       // 虚线空段长度（像素）
inline constexpr std::size_t kMaxStrokePixels = 4'000'000; // 覆盖像素上限

// 把有序中心线像素按样式扩展为最终覆盖像素。
//
// 输入：沿路径有序的中心线像素（直线或圆弧均可）、样式、是否闭合路径。
// 输出：宽度大于1时为去重覆盖像素集合；宽度1时保留路径顺序。
//
// 规则：
// - width == 1 且实线时原样返回输入序列（与第1题行为完全一致）。
// - 虚线沿路径累计像素中心距离取“实6空4”节奏，从路径起点开始；
//   整圆接缝处允许截断周期；closed 用于首尾邻居的法向估计。
// - 线宽沿每个中心像素的法向两侧对称扩展，斜线厚度与横竖线一致；
//   端部不沿切向延长。横截面填满；偶数宽度的半像素平局取较大坐标。
//   同点路径绘制 width × width 方点。离散线宽存在约1像素误差。
// - style.color 不影响覆盖位置，由调用方交给 Canvas::setPixel。
//
// 异常：宽度或覆盖坐标越界抛 std::invalid_argument；
// 预计覆盖像素超过 kMaxStrokePixels 时在分配前抛 std::length_error。
std::vector<Point> rasterizeStroke(const std::vector<Point>& centerline,
                                   const StrokeStyle& style,
                                   bool closed = false);

} // namespace graphics
