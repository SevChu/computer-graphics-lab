#pragma once

#include <cmath>

namespace graphics3d {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& other) const { return {x + other.x, y + other.y, z + other.z}; }
    Vec3 operator-(const Vec3& other) const { return {x - other.x, y - other.y, z - other.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double scale) const { return {x * scale, y * scale, z * scale}; }
    Vec3 operator/(double scale) const { return {x / scale, y / scale, z / scale}; }
    Vec3& operator+=(const Vec3& other) { x += other.x; y += other.y; z += other.z; return *this; }
    Vec3& operator-=(const Vec3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
};

inline Vec3 operator*(double scale, const Vec3& value) { return value * scale; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(const Vec3& value) { return std::sqrt(dot(value, value)); }
inline Vec3 normalize(const Vec3& value) {
    const double len = length(value);
    if (!(len > 1e-15) || !std::isfinite(len)) return {};
    return value / len;
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, double t) { return a + (b - a) * t; }
inline Vec3 minimum(const Vec3& a, const Vec3& b) {
    return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z};
}
inline Vec3 maximum(const Vec3& a, const Vec3& b) {
    return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z};
}

struct Vec4 {
    double x = 0, y = 0, z = 0, w = 0;
    Vec4() = default;
    Vec4(double x_, double y_, double z_, double w_) : x(x_), y(y_), z(z_), w(w_) {}
};

// Column-vector convention: [a c tx; b d ty; 0 0 1] style 4x4, stored row-major.
struct Mat4 {
    double m[4][4]{};

    static Mat4 identity() {
        Mat4 result;
        for (int i = 0; i < 4; ++i) result.m[i][i] = 1;
        return result;
    }
    static Mat4 translation(const Vec3& offset) {
        Mat4 result = identity();
        result.m[0][3] = offset.x;
        result.m[1][3] = offset.y;
        result.m[2][3] = offset.z;
        return result;
    }
    static Mat4 scaling(const Vec3& factors) {
        Mat4 result = identity();
        result.m[0][0] = factors.x;
        result.m[1][1] = factors.y;
        result.m[2][2] = factors.z;
        return result;
    }
    static Mat4 rotationX(double radians) {
        Mat4 result = identity();
        const double c = std::cos(radians), s = std::sin(radians);
        result.m[1][1] = c; result.m[1][2] = -s;
        result.m[2][1] = s; result.m[2][2] = c;
        return result;
    }
    static Mat4 rotationY(double radians) {
        Mat4 result = identity();
        const double c = std::cos(radians), s = std::sin(radians);
        result.m[0][0] = c; result.m[0][2] = s;
        result.m[2][0] = -s; result.m[2][2] = c;
        return result;
    }
    static Mat4 rotationZ(double radians) {
        Mat4 result = identity();
        const double c = std::cos(radians), s = std::sin(radians);
        result.m[0][0] = c; result.m[0][1] = -s;
        result.m[1][0] = s; result.m[1][1] = c;
        return result;
    }

    // OpenGL-style perspective for a camera looking down -Z in camera space.
    static Mat4 perspective(double fovYRadians, double aspect, double nearPlane, double farPlane) {
        Mat4 result;
        const double f = 1.0 / std::tan(fovYRadians * 0.5);
        result.m[0][0] = f / aspect;
        result.m[1][1] = f;
        result.m[2][2] = (farPlane + nearPlane) / (nearPlane - farPlane);
        result.m[2][3] = (2.0 * farPlane * nearPlane) / (nearPlane - farPlane);
        result.m[3][2] = -1.0;
        return result;
    }

    static Mat4 lookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        const Vec3 forward = normalize(center - eye);
        Vec3 side = normalize(cross(forward, up));
        if (length(side) < 1e-12) side = normalize(cross(forward, Vec3{0, 0, 1}));
        const Vec3 upward = cross(side, forward);
        Mat4 result = identity();
        result.m[0][0] = side.x; result.m[0][1] = side.y; result.m[0][2] = side.z;
        result.m[0][3] = -dot(side, eye);
        result.m[1][0] = upward.x; result.m[1][1] = upward.y; result.m[1][2] = upward.z;
        result.m[1][3] = -dot(upward, eye);
        result.m[2][0] = -forward.x; result.m[2][1] = -forward.y; result.m[2][2] = -forward.z;
        result.m[2][3] = dot(forward, eye);
        return result;
    }

    Vec4 operator*(const Vec4& value) const {
        return {
            m[0][0] * value.x + m[0][1] * value.y + m[0][2] * value.z + m[0][3] * value.w,
            m[1][0] * value.x + m[1][1] * value.y + m[1][2] * value.z + m[1][3] * value.w,
            m[2][0] * value.x + m[2][1] * value.y + m[2][2] * value.z + m[2][3] * value.w,
            m[3][0] * value.x + m[3][1] * value.y + m[3][2] * value.z + m[3][3] * value.w,
        };
    }

    Mat4 operator*(const Mat4& right) const {
        Mat4 result;
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                double sum = 0;
                for (int k = 0; k < 4; ++k) sum += m[row][k] * right.m[k][column];
                result.m[row][column] = sum;
            }
        }
        return result;
    }
};

} // namespace graphics3d
