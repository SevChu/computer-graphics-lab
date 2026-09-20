#include "graphics/rasterize_stroke.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace graphics {
namespace {

// 沿路径累计距离，保留落在虚线实段内的中心线像素。
// 节奏总是从路径起点开始、按总周期取模，因此闭合路径（整圆）在接缝处
// 的实段与整圈起点自然衔接，无需额外处理。
std::vector<Point> applyDashPattern(const std::vector<Point>& centerline) {
    const double period = kDefaultDashOn + kDefaultDashOff;
    std::vector<Point> shown;
    shown.reserve(centerline.size());
    double distance = 0.0;
    for (std::size_t i = 0; i < centerline.size(); ++i) {
        if (i > 0) {
            const double dx = double(centerline[i].x) - centerline[i - 1].x;
            const double dy = double(centerline[i].y) - centerline[i - 1].y;
            distance += std::hypot(dx, dy);
        }
        const double phase = std::fmod(distance, period);
        if (phase < kDefaultDashOn) {
            shown.push_back(centerline[i]);
        }
    }
    return shown;
}

// 把保留下来的中心线像素沿法向扩展为 width 像素宽的覆盖像素。
// 每个像素用前后邻居估计切向，法向两侧对称取 offset = k-(w-1)/2。
std::vector<Point> expandWidth(const std::vector<Point>& centerline,
                               int width,
                               bool closed) {
    const std::size_t n = centerline.size();
    const double half = (width - 1) / 2.0;

    // 先去重计数估算上限，避免恶意输入先耗尽内存。
    // （中心线本身有序且无重复，此处按长度直接估算即可。）
    const std::uint64_t estimate = std::uint64_t(n) * std::uint64_t(width);
    if (estimate > kMaxStrokePixels) {
        throw std::length_error("Stroke coverage exceeds the pixel limit.");
    }

    std::vector<std::pair<int, int>> raw;
    raw.reserve(static_cast<std::size_t>(estimate));

    // 闭合路径首尾相接，邻居按下标环绕；非闭合端点用单侧邻居。
    auto prevIndex = [&](std::size_t i) {
        return i > 0 ? i - 1 : (closed ? n - 1 : 0);
    };
    auto nextIndex = [&](std::size_t i) {
        return i + 1 < n ? i + 1 : (closed ? 0 : n - 1);
    };

    for (std::size_t i = 0; i < n; ++i) {
        const Point& current = centerline[i];
        const Point& prev = centerline[prevIndex(i)];
        const Point& next = centerline[nextIndex(i)];

        double tx = double(next.x) - prev.x;
        double ty = double(next.y) - prev.y;
        const double length = std::hypot(tx, ty);
        if (length == 0.0) {
            // 退化点（理论上前述模块不产生），跳过不影响其余部分。
            continue;
        }
        tx /= length;
        ty /= length;
        const double nx = -ty; // 单位法向
        const double ny = tx;

        for (int k = 0; k < width; ++k) {
            const double offset = k - half;
            const int px = current.x + static_cast<int>(std::lround(offset * nx));
            const int py = current.y + static_cast<int>(std::lround(offset * ny));
            raw.emplace_back(px, py);
        }
    }

    std::sort(raw.begin(), raw.end());
    raw.erase(std::unique(raw.begin(), raw.end()), raw.end());

    if (raw.size() > kMaxStrokePixels) {
        throw std::length_error("Stroke coverage exceeds the pixel limit.");
    }

    std::vector<Point> coverage;
    coverage.reserve(raw.size());
    for (const auto& p : raw) {
        coverage.push_back(Point{p.first, p.second});
    }
    return coverage;
}

} // namespace

std::vector<Point> rasterizeStroke(const std::vector<Point>& centerline,
                                   const StrokeStyle& style,
                                   bool closed) {
    if (style.width < 1 || style.width > kMaxStrokeWidth) {
        throw std::invalid_argument("Line width must be within 1..kMaxStrokeWidth.");
    }
    if (centerline.empty()) {
        return {};
    }

    const bool solid = style.lineStyle == LineStyle::Solid;
    if (solid && style.width == 1) {
        // 宽度1实线直通：与第1题直线结果逐点一致。
        return centerline;
    }

    const std::vector<Point> shown =
        solid ? centerline : applyDashPattern(centerline);

    if (style.width == 1) {
        return shown;
    }
    return expandWidth(shown, style.width, closed);
}

} // namespace graphics
