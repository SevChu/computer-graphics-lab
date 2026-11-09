#pragma once
#include "graphics/canvas.hpp"
#include "graphics/transform2d.hpp"
#include <array>
#include <optional>
#include <string>

namespace graphics {
// Independent presentation state; never modifies Document or its undo history.
class ParkAnimation {
public:
    static constexpr int cabinCount = 8;
    static constexpr double radius = 175;
    static constexpr PointD center{450,239};
    ParkAnimation();
    bool playing() const { return playing_; }
    bool guides() const { return guides_; }
    bool night() const { return night_; }
    bool editingRoad() const { return editRoad_; }
    double speed() const { return speed_; }
    double scale() const { return scale_; }
    int direction() const { return direction_; }
    double angle() const { return angle_; }
    double angularVelocity() const { return velocity_; }
    PointD offset() const { return offset_; }
    const std::array<PointD,4>& road() const { return road_; }
    void setPlaying(bool value);
    void setSpeed(double value); // 0.2..2.0
    void setScale(double value); // 0.5..1.3, about wheel center
    void setOffset(PointD value); // finite, bounded so geometry stays inexpensive
    void reverse() { direction_ = -direction_; }
    void reset();
    bool update(double seconds); // exact exponential velocity integration; max 250 ms after a stall
    void action(const std::string& command); // strict command parser; throws on invalid input
    Affine2D worldTransform() const;
    Affine2D cabinTransform(int index) const;
    void press(Point point);
    void move(std::optional<Point> point);
    void release();
    void cancelDrag();
    const Canvas& render(); // lazily caches unchanged frames
private:
    bool playing_=false, guides_=false, night_=false, editRoad_=false, dirty_=true;
    double speed_=.6, scale_=1, angle_=0, velocity_=0;
    int direction_=1, drag_=-1; // -1 none, 0 wheel, 1..4 road controls
    PointD offset_{}, pressPoint_{}, originalOffset_{};
    std::array<PointD,4> road_{}, originalRoad_{};
    Canvas frame_{800,600};
};
} // namespace graphics
