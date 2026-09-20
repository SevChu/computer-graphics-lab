#include "graphics/rasterize_stroke.hpp"
#include "graphics/rasterize_line.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>

namespace graphics {

std::vector<Point> rasterizeStroke(const std::vector<Point>& centerline,
                                   const StrokeStyle& style, bool closed) {
    if (style.width < 1 || style.width > kMaxStrokeWidth) {
        throw std::invalid_argument("线宽超出支持范围。");
    }
    if (centerline.size() > kMaxStrokePixels / static_cast<std::size_t>(style.width)) {
        throw std::length_error("线宽覆盖像素超过上限。");
    }
    if (centerline.empty()) return {};
    const bool solid = style.lineStyle == LineStyle::Solid;
    if (solid && style.width == 1) return centerline;

    std::vector<Point> raw;
    raw.reserve(centerline.size() * style.width);
    auto emit = [&](std::int64_t x, std::int64_t y) {
        if (x < std::numeric_limits<int>::min() || x > std::numeric_limits<int>::max()
            || y < std::numeric_limits<int>::min() || y > std::numeric_limits<int>::max()) {
            throw std::invalid_argument("扩宽像素超出整数坐标范围。");
        }
        if (raw.size() == kMaxStrokePixels) {
            throw std::length_error("线宽覆盖像素超过上限。");
        }
        raw.push_back({static_cast<int>(x), static_cast<int>(y)});
    };
    // 半像素平局统一取较大的整数，偶数宽度不会在中心留下空洞。
    auto roundedOffset = [](double value) { return static_cast<int>(std::floor(value + 0.5)); };
    const double half = (style.width - 1) / 2.0;
    double distance = 0.0;
    for (std::size_t i = 0; i < centerline.size(); ++i) {
        const Point current = centerline[i];
        if (i > 0) {
            distance += std::hypot(double(current.x) - centerline[i - 1].x,
                                   double(current.y) - centerline[i - 1].y);
        }
        if (!solid && std::fmod(distance, kDefaultDashOn + kDefaultDashOff) >= kDefaultDashOn) {
            continue;
        }
        if (style.width == 1) { emit(current.x, current.y); continue; }

        // 从完整中心线估计方向；虚线空段不会使法向跨越缺口。
        const Point prev = centerline[i > 0 ? i - 1 : (closed ? centerline.size() - 1 : 0)];
        const Point next = centerline[i + 1 < centerline.size() ? i + 1 : (closed ? 0 : i)];
        double tx = double(next.x) - prev.x;
        double ty = double(next.y) - prev.y;
        if (tx == 0.0 && ty == 0.0) {
            tx = double(next.x) - current.x;
            ty = double(next.y) - current.y;
        }
        const double length = std::hypot(tx, ty);
        if (length == 0.0) {
            // 同点线段没有方向，约定绘制 width × width 方点。
            const int low = roundedOffset(-half);
            for (int y = low; y < low + style.width; ++y)
                for (int x = low; x < low + style.width; ++x)
                    emit(std::int64_t(current.x) + x, std::int64_t(current.y) + y);
            continue;
        }
        const double nx = -ty / length, ny = tx / length;
        const Point a{roundedOffset(-half * nx), roundedOffset(-half * ny)};
        const Point b{roundedOffset(half * nx), roundedOffset(half * ny)};
        // 连续填满横截面；斜向跨格时补一格，避免棋盘状内部空洞。
        const auto section = rasterizeLine(a, b);
        for (std::size_t j = 0; j < section.size(); ++j) {
            const Point p = section[j];
            emit(std::int64_t(current.x) + p.x, std::int64_t(current.y) + p.y);
            if (j > 0 && p.x != section[j - 1].x && p.y != section[j - 1].y) {
                emit(std::int64_t(current.x) + std::max(p.x, section[j - 1].x),
                     std::int64_t(current.y) + (p.x > section[j - 1].x ? section[j - 1].y : p.y));
            }
        }
    }
    if (style.width == 1) return raw; // 虚线保留原始路径顺序。
    std::sort(raw.begin(), raw.end(), [](Point a, Point b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });
    raw.erase(std::unique(raw.begin(), raw.end(), [](Point a, Point b) {
        return a.x == b.x && a.y == b.y;
    }), raw.end());
    return raw;
}

} // namespace graphics
