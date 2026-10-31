#pragma once

#include "graphics/canvas.hpp"
#include "graphics3d/camera3d.hpp"
#include "graphics3d/lighting3d.hpp"
#include "graphics3d/mesh3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace graphics3d {

struct RenderOptions {
    ShadingModel shading = ShadingModel::Phong;
    bool backfaceCull = true;
    graphics::Color background{245, 246, 248};
};

struct RenderStats3D {
    std::size_t triangles = 0;
    std::size_t culled = 0;
    std::size_t clipped = 0;
    std::size_t rasterized = 0;
    std::size_t pixels = 0;
};

namespace render_detail {

struct ClipVertex {
    Vec3 camera;
    Vec3 world;
    Vec3 normal;
};

struct ScreenVertex {
    double x = 0, y = 0, z = 0, invW = 0;
    Vec3 world;
    Vec3 normal;
};

inline double edge(double ax, double ay, double bx, double by, double px, double py) {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

} // namespace render_detail

// Software rasterizer with a per-pixel depth buffer and perspective-correct
// interpolation of world position and normals. Triangles are clipped against
// the near plane before projection, so geometry crossing the camera is safe.
inline RenderStats3D renderMesh(const Mesh& mesh, const OrbitCamera& camera,
                                const Material& material, const DirectionalLight& light,
                                graphics::Canvas& canvas, const RenderOptions& options = {}) {
    if (canvas.width() <= 0 || canvas.height() <= 0) throw std::invalid_argument("画布尺寸无效");
    canvas.clear(options.background);
    RenderStats3D stats;
    stats.triangles = mesh.triangles.size();
    if (mesh.empty()) return stats;

    const int width = canvas.width();
    const int height = canvas.height();
    std::vector<double> depth(static_cast<std::size_t>(width) * height,
                              std::numeric_limits<double>::infinity());
    const Mat4 view = camera.view();
    const Mat4 projection = camera.projection(static_cast<double>(width) / height);
    const Vec3 eye = camera.eye();

    for (const auto& triangle : mesh.triangles) {
        const auto& v0 = mesh.vertices[triangle.a];
        const auto& v1 = mesh.vertices[triangle.b];
        const auto& v2 = mesh.vertices[triangle.c];
        const Vec3 faceNormal = cross(v1.position - v0.position, v2.position - v0.position);
        if (options.backfaceCull && dot(faceNormal, eye - v0.position) <= 0) {
            ++stats.culled;
            continue;
        }

        const auto toCamera = [&](const Vec3& point) {
            const Vec4 clip = view * Vec4{point.x, point.y, point.z, 1.0};
            return Vec3{clip.x, clip.y, clip.z};
        };
        const std::array<render_detail::ClipVertex, 3> polygon{{
            {toCamera(v0.position), v0.position, v0.normal},
            {toCamera(v1.position), v1.position, v1.normal},
            {toCamera(v2.position), v2.position, v2.normal}}};
        std::vector<render_detail::ClipVertex> clipped;
        clipped.reserve(4);
        for (int i = 0; i < 3; ++i) {
            const auto& a = polygon[static_cast<std::size_t>(i)];
            const auto& b = polygon[static_cast<std::size_t>((i + 1) % 3)];
            const bool aInside = a.camera.z <= -camera.nearPlane;
            const bool bInside = b.camera.z <= -camera.nearPlane;
            if (aInside) clipped.push_back(a);
            if (aInside != bInside) {
                const double dz = b.camera.z - a.camera.z;
                if (std::abs(dz) > 1e-18) {
                    const double t = (-camera.nearPlane - a.camera.z) / dz;
                    if (t >= 0 && t <= 1) {
                        clipped.push_back({lerp(a.camera, b.camera, t),
                                           lerp(a.world, b.world, t),
                                           normalize(lerp(a.normal, b.normal, t))});
                    }
                }
            }
        }
        if (clipped.size() < 3) continue;
        if (clipped.size() > 3) ++stats.clipped;

        for (std::size_t fan = 1; fan + 1 < clipped.size(); ++fan) {
            const std::array<render_detail::ClipVertex, 3> part{{
                clipped[0], clipped[fan], clipped[fan + 1]}};
            std::array<render_detail::ScreenVertex, 3> screen;
            bool valid = true;
            for (int i = 0; i < 3; ++i) {
                const auto& vertex = part[static_cast<std::size_t>(i)];
                const Vec4 clip = projection * Vec4{vertex.camera.x, vertex.camera.y,
                                                    vertex.camera.z, 1.0};
                if (!(clip.w > 1e-9) || !std::isfinite(clip.w)) { valid = false; break; }
                const double invW = 1.0 / clip.w;
                const double ndcX = clip.x * invW;
                const double ndcY = clip.y * invW;
                const double ndcZ = clip.z * invW;
                if (!std::isfinite(ndcX) || !std::isfinite(ndcY) || !std::isfinite(ndcZ)) {
                    valid = false;
                    break;
                }
                screen[static_cast<std::size_t>(i)] = {
                    (ndcX * 0.5 + 0.5) * width,
                    (1.0 - (ndcY * 0.5 + 0.5)) * height,
                    ndcZ,
                    invW,
                    vertex.world,
                    vertex.normal};
            }
            if (!valid) continue;

            const auto& s0 = screen[0];
            const auto& s1 = screen[1];
            const auto& s2 = screen[2];
            const double area = render_detail::edge(s0.x, s0.y, s1.x, s1.y, s2.x, s2.y);
            if (std::abs(area) < 1e-12) continue;
            ++stats.rasterized;

            const int minX = std::max(0, static_cast<int>(std::floor(
                std::min({s0.x, s1.x, s2.x}))));
            const int maxX = std::min(width - 1, static_cast<int>(std::ceil(
                std::max({s0.x, s1.x, s2.x}))));
            const int minY = std::max(0, static_cast<int>(std::floor(
                std::min({s0.y, s1.y, s2.y}))));
            const int maxY = std::min(height - 1, static_cast<int>(std::ceil(
                std::max({s0.y, s1.y, s2.y}))));
            if (minX > maxX || minY > maxY) continue;

            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    const double px = x + 0.5;
                    const double py = y + 0.5;
                    const double w0 = render_detail::edge(s1.x, s1.y, s2.x, s2.y, px, py) / area;
                    const double w1 = render_detail::edge(s2.x, s2.y, s0.x, s0.y, px, py) / area;
                    const double w2 = 1.0 - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;

                    const double z = w0 * s0.z + w1 * s1.z + w2 * s2.z;
                    const std::size_t index = static_cast<std::size_t>(y) * width + x;
                    if (!(z < depth[index])) continue;

                    const double invW = w0 * s0.invW + w1 * s1.invW + w2 * s2.invW;
                    if (!(invW > 0)) continue;
                    const Vec3 world = (s0.world * (w0 * s0.invW) + s1.world * (w1 * s1.invW)
                        + s2.world * (w2 * s2.invW)) / invW;
                    const Vec3 normal = normalize(
                        (s0.normal * (w0 * s0.invW) + s1.normal * (w1 * s1.invW)
                         + s2.normal * (w2 * s2.invW)) / invW);
                    canvas.setPixel({x, y},
                        shadePixel(normal, world, eye, material, light, options.shading));
                    depth[index] = z;
                    ++stats.pixels;
                }
            }
        }
    }
    return stats;
}

} // namespace graphics3d
