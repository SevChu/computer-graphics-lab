#pragma once

#include "graphics3d/math3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace graphics3d {

struct MeshVertex {
    Vec3 position;
    Vec3 normal;
};

struct Triangle {
    std::uint32_t a = 0, b = 0, c = 0;
};

struct Mesh {
    std::vector<MeshVertex> vertices;
    std::vector<Triangle> triangles;
    Vec3 minimum{};
    Vec3 maximum{};
    bool normalsProvided = false; // True when every face corner carried vn.

    bool empty() const { return vertices.empty() || triangles.empty(); }
    std::size_t vertexCount() const { return vertices.size(); }
    std::size_t triangleCount() const { return triangles.size(); }

    Vec3 center() const { return (minimum + maximum) * 0.5; }
    double radius() const {
        const Vec3 mid = center();
        double result = 0;
        for (const auto& vertex : vertices)
            result = std::max(result, length(vertex.position - mid));
        return result;
    }
    void updateBounds() {
        if (vertices.empty()) {
            minimum = maximum = {};
            return;
        }
        minimum = maximum = vertices.front().position;
        for (const auto& vertex : vertices) {
            minimum = graphics3d::minimum(minimum, vertex.position);
            maximum = graphics3d::maximum(maximum, vertex.position);
        }
    }
};

} // namespace graphics3d
