#pragma once
#include "graphics/clip_line.hpp"
#include <cmath>
#include <stdexcept>

namespace graphics {
enum class ReferencePointMode { Centroid, Custom };

// Column vectors: [a c tx; b d ty; 0 0 1]. L * R applies R first.
// Source geometry stays in local coordinates; round only for rasterization.
struct Affine2D {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    PointD apply(PointD p) const { return {a*p.x+c*p.y+tx, b*p.x+d*p.y+ty}; }
    bool finite() const {
        return std::isfinite(a) && std::isfinite(b) && std::isfinite(c)
            && std::isfinite(d) && std::isfinite(tx) && std::isfinite(ty);
    }
    bool isTranslation() const { return finite() && a==1 && b==0 && c==0 && d==1; }
    // Pure axis-aligned scaling (plus translation): no rotation or shear.
    // Composition of translations and scalings always stays in this family.
    bool isScaleTranslation() const { return finite() && b==0 && c==0; }
    bool isUniformPositiveScale() const {
        return isScaleTranslation() && a>0 && a==d;
    }
    bool isIdentity() const { return isTranslation() && tx==0 && ty==0; }
    static Affine2D translation(double dx, double dy) { return {1,0,0,1,dx,dy}; }
    static Affine2D scaling(double sx, double sy) { return {sx,0,0,sy,0,0}; }
    // Positive rotation is visually counterclockwise on the y-down canvas.
    static Affine2D rotation(double radians) {
        return {std::cos(radians),-std::sin(radians),std::sin(radians),std::cos(radians),0,0};
    }
};
inline Affine2D operator*(const Affine2D& l, const Affine2D& r) {
    return {l.a*r.a+l.c*r.b, l.b*r.a+l.d*r.b,
            l.a*r.c+l.c*r.d, l.b*r.c+l.d*r.d,
            l.a*r.tx+l.c*r.ty+l.tx, l.b*r.tx+l.d*r.ty+l.ty};
}
inline Affine2D around(PointD pivot, const Affine2D& operation) {
    return Affine2D::translation(pivot.x,pivot.y)*operation*Affine2D::translation(-pivot.x,-pivot.y);
}
inline Affine2D translationTo(PointD reference, PointD target) {
    const auto result=Affine2D::translation(target.x-reference.x,target.y-reference.y);
    if(!result.finite()) throw std::invalid_argument("参考点和目标点必须为有限数值");
    return result;
}
} // namespace graphics
