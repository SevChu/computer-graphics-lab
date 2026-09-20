#pragma once

#include "types.hpp"

namespace graphics {

// 由圆心、半径、起始/终止角（弧度）定义的一段圆弧。
// 角度按屏幕坐标逆时针测量：角度 = atan2(-(y - cy), x - cx)。
struct ArcSegment {
    Point center{};
    int radius = 0;
    double startAngleRad = 0.0;
    double endAngleRad = 0.0;
    StrokeStyle stroke{};   // 与 LineSegment 共享默认样式（黑色、1 像素、实线）
};

} // namespace graphics