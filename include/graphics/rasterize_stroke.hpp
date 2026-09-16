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
// 输出：需要去重的覆盖像素集合，不再保留中心线路径顺序。
//
// 规则：
// - width == 1 且实线时原样返回输入序列（与第1题行为完全一致）。
// - 虚线沿路径累计像素中心距离取“实6空4”节奏，从路径起点开始；
//   closed 时按总周期取模，使整圆等闭合路径的接缝处节奏连续。
// - 线宽沿每个中心像素的法向两侧对称扩展，斜线厚度与横竖线一致；
//   端部为平头（butt）。宽度 w 的偏移量为 -(w-1)/2 … +(w-1)/2。
// - style.color 不影响覆盖位置，由调用方交给 Canvas::setPixel。
//
// 异常：宽度越界抛 std::invalid_argument；
// 预计覆盖像素超过 kMaxStrokePixels 时在分配前抛 std::length_error。
std::vector<Point> rasterizeStroke(const std::vector<Point>& centerline,
                                   const StrokeStyle& style,
                                   bool closed = false);

} // namespace graphics
