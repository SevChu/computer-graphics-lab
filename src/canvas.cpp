#include "graphics/canvas.hpp"

#include <algorithm>
#include <stdexcept>

namespace graphics {
namespace {
std::uint32_t pack(Color color) {
    return (std::uint32_t(color.red) << 16)
         | (std::uint32_t(color.green) << 8) | color.blue;
}
} // namespace

Canvas::Canvas(int width, int height, Color background)
    : width_(width), height_(height) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("画布宽高必须为正整数。");
    }
    const auto count = std::uint64_t(width) * std::uint64_t(height);
    // Limit accidental allocation; independent of allowed geometry coordinates.
    if (count > 16'000'000) {
        throw std::length_error("画布不能超过1600万个像素。");
    }
    pixels_.assign(static_cast<std::size_t>(count), pack(background));
}

void Canvas::clear(Color color) {
    std::fill(pixels_.begin(), pixels_.end(), pack(color));
}

bool Canvas::setPixel(Point point, Color color) {
    if (point.x < 0 || point.y < 0 || point.x >= width_ || point.y >= height_) {
        return false;
    }
    pixels_[static_cast<std::size_t>(point.y) * width_ + point.x] = pack(color);
    return true;
}

std::size_t Canvas::fillSpan(ScanSpan span, Color color) {
    if (span.y < 0 || span.y >= height_) return 0;
    const int begin = std::max(0, span.xBegin), end = std::min(width_, span.xEnd);
    if (begin >= end) return 0;
    const auto row = static_cast<std::size_t>(span.y) * width_;
    std::fill(pixels_.begin() + row + begin, pixels_.begin() + row + end, pack(color));
    return static_cast<std::size_t>(end - begin);
}

Color Canvas::getPixel(Point point) const {
    if (point.x < 0 || point.y < 0 || point.x >= width_ || point.y >= height_) {
        throw std::out_of_range("像素坐标越界。");
    }
    const auto packed = pixels_[static_cast<std::size_t>(point.y) * width_ + point.x];
    return Color{static_cast<std::uint8_t>((packed >> 16) & 0xFFu),
                 static_cast<std::uint8_t>((packed >> 8) & 0xFFu),
                 static_cast<std::uint8_t>(packed & 0xFFu)};
}
} // namespace graphics
