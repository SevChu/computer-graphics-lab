#pragma once
#include "graphics/clip_line.hpp"
#include <algorithm>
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
    double det() const { return a*d-b*c; }
    bool invertible() const {return finite() && std::isfinite(det()) && det()!=0;}
    // Similarity: linear part is a uniform scale composed with a rotation
    // (a==d && c==-b up to composition error). Circles stay circles, so arcs
    // accept exactly this family plus plain scale/translations.
    bool isSimilarity() const {
        if(!finite()) return false;
        const double scale=std::max(1.0,std::hypot(a,c));
        return std::abs(a-d)<=1e-12*scale && std::abs(b+c)<=1e-12*scale;
    }
    // Signed CCW angle of the linear part: R(θ) has a=cosθ, c=sinθ.
    double rotationAngle() const { return std::atan2(c,a); }
    // Magnitude of the uniform scale (always non-negative).
    double uniformScale() const { return std::hypot(a,c); }
    // Pure rotation about the origin (similarity with unit scale).
    bool isRotation() const {
        return isSimilarity() && std::abs(uniformScale()-1.0)<=1e-12;
    }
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
