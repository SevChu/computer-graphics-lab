#pragma once

#include "graphics/types.hpp"
#include "graphics/scan_span.hpp"
#include <cstddef>

#include <cstdint>
#include <vector>

namespace graphics {

// A window-independent, top-to-bottom pixel buffer.
// Each value is 0x00RRGGBB; coordinate (0, 0) is the top-left pixel.
class Canvas {
public:
    Canvas(int width, int height, Color background = {255, 255, 255});

    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<std::uint32_t>& pixels() const { return pixels_; }

    void clear(Color color = {255, 255, 255});
    // Returns false outside the canvas. Never clamps points onto the border.
    bool setPixel(Point point, Color color);
    // Paint an exclusive-end horizontal run, clipped to the canvas.
    // Empty/reversed runs and off-canvas rows do nothing. Returns written count.
    std::size_t fillSpan(ScanSpan span, Color color);
    //读取指定像素的颜色
    Color getPixel(Point point) const;
private:
    int width_;
    int height_;
    std::vector<std::uint32_t> pixels_;
};

    
} // namespace graphics
