#pragma once

#include <cstdint>

namespace graphics {

// Canvas coordinates: x increases rightward, y increases downward.
// Integer coordinates are sufficient for the first rasterization exercise.
struct Point {
    int x = 0;
    int y = 0;
};

struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
};

enum class LineStyle {
    Solid,
    Dashed,
};

// Shared by lines and, later, arcs. Rendering these attributes is a later task.
struct StrokeStyle {
    Color color{};
    int width = 1;
    LineStyle lineStyle = LineStyle::Solid;
};

struct LineSegment {
    Point start{};
    Point end{};
    StrokeStyle stroke{};
};

} // namespace graphics
