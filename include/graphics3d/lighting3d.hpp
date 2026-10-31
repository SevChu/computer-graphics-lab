#pragma once

#include "graphics/types.hpp"
#include "graphics3d/math3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace graphics3d {

enum class ShadingModel { Lambert, Phong };

struct Material {
    graphics::Color color{222, 146, 82};
    double ambient = 0.18;   // Ambient coefficient ka (white ambient light).
    double diffuse = 0.82;   // Diffuse coefficient kd.
    double specular = 0.45;  // Specular coefficient ks (Phong only).
    double shininess = 48.0; // Phong exponent.
};

struct DirectionalLight {
    // Direction from the surface toward the light. Normalized during shading.
    Vec3 towardLight{0.35, 0.72, 0.60};
    graphics::Color color{255, 255, 255};
    double intensity = 1.0;
};

// Per-pixel lighting:
//   Lambert: ambient + kd * max(N.L, 0)
//   Phong:   ambient + kd * max(N.L, 0) + ks * max(R.V, 0)^shininess
inline graphics::Color shadePixel(const Vec3& normal, const Vec3& worldPosition, const Vec3& eye,
                                  const Material& material, const DirectionalLight& light,
                                  ShadingModel model) {
    Vec3 n = normalize(normal);
    const Vec3 view = normalize(eye - worldPosition);
    if (length(n) < 0.5) n = view; // Degenerate normal: keep the surface visible.
    const Vec3 toLight = normalize(light.towardLight);
    const double nDotL = std::max(0.0, dot(n, toLight));
    const double diffuse = material.diffuse * nDotL * std::max(0.0, light.intensity);

    double specular = 0;
    if (model == ShadingModel::Phong && nDotL > 0) {
        const Vec3 reflected = normalize(n * (2.0 * nDotL) - toLight);
        const double rDotV = std::max(0.0, dot(reflected, view));
        specular = material.specular * std::pow(rDotV, std::max(1.0, material.shininess))
            * std::max(0.0, light.intensity);
    }

    const double lightR = light.color.red / 255.0;
    const double lightG = light.color.green / 255.0;
    const double lightB = light.color.blue / 255.0;
    const auto channel = [&](std::uint8_t base, double lightChannel) {
        const double linear = (base / 255.0) * (material.ambient + diffuse * lightChannel)
            + specular * lightChannel;
        return static_cast<std::uint8_t>(std::clamp(linear, 0.0, 1.0) * 255.0 + 0.5);
    };
    return {channel(material.color.red, lightR),
            channel(material.color.green, lightG),
            channel(material.color.blue, lightB)};
}

} // namespace graphics3d
