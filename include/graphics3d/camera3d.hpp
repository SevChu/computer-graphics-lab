#pragma once

#include "graphics3d/math3d.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace graphics3d {

// Orbit camera around a target. World space is Y-up, the camera looks from
// eye toward target and the projection is a standard perspective matrix.
struct OrbitCamera {
    Vec3 target{};
    double yaw = 0.6;
    double pitch = 0.32;
    double distance = 4.0;
    double fovY = 0.9;
    double nearPlane = 0.05;
    double farPlane = 1000.0;

    Vec3 eye() const {
        const double cp = std::cos(pitch);
        return target + Vec3{std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp} * distance;
    }

    Mat4 view() const { return Mat4::lookAt(eye(), target, Vec3{0, 1, 0}); }

    Mat4 projection(double aspect) const {
        if (!(aspect > 0) || !std::isfinite(aspect)) throw std::invalid_argument("画布宽高比无效");
        return Mat4::perspective(fovY, aspect, nearPlane, farPlane);
    }

    void frame(const Vec3& center, double radius) {
        if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)
            || !std::isfinite(radius))
            throw std::invalid_argument("模型包围盒无效");
        target = center;
        distance = std::max(0.5, radius / std::sin(fovY * 0.5) * 1.3);
        yaw = 0.6;
        pitch = 0.32;
    }

    void orbit(double dxPixels, double dyPixels) {
        yaw -= dxPixels * 0.008;
        pitch = std::clamp(pitch + dyPixels * 0.008, -1.45, 1.45);
    }

    void zoom(double wheelSteps) {
        distance = std::clamp(distance * std::pow(1.12, -wheelSteps), 0.15, 10000.0);
    }
};

} // namespace graphics3d
