#include "graphics/canvas.hpp"
#include "graphics/scanline_fill.hpp"

#include <iostream>
#include <string>
#include <stdexcept>

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const graphics::Color kWhite{255, 255, 255};
const graphics::Color kBlack{0, 0, 0};
const graphics::Color kRed  {255, 0, 0};
const graphics::Color kGreen{0, 255, 0};

bool sameColor(graphics::Color a, graphics::Color b) {
    return a.red == b.red && a.green == b.green && a.blue == b.blue;
}

// 种子越界时必须原地不动，并返回 0。
void testOutOfBoundsSeed() {
    graphics::Canvas canvas(8, 6, kWhite);
    expect(graphics::scanlineFill(canvas, {-1, 3}, kRed) == 0,
           "negative x seed should do nothing");
    expect(graphics::scanlineFill(canvas, {8, 3}, kRed) == 0,
           "x out of range seed should do nothing");
    expect(graphics::scanlineFill(canvas, {3, -1}, kRed) == 0,
           "negative y seed should do nothing");
    expect(graphics::scanlineFill(canvas, {3, 6}, kRed) == 0,
           "y out of range seed should do nothing");

    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 8; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kWhite),
                   "canvas must stay white after out-of-range seed");
        }
    }
}

// 种子颜色已经等于填充色时必须立即返回 0，否则会陷入死循环。
void testSeedAlreadyFilled() {
    graphics::Canvas canvas(4, 4, kRed);
    expect(graphics::scanlineFill(canvas, {2, 2}, kRed) == 0,
           "seed already in fill color should return 0");
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kRed),
                   "canvas must stay red");
        }
    }
}

// 全部同色的整张画布应当被完整填充。
void testFillEntireCanvas() {
    graphics::Canvas canvas(8, 6, kWhite);
    const std::size_t filled = graphics::scanlineFill(canvas, {0, 0}, kRed);
    expect(filled == 48,
           "8x6 solid canvas has 48 pixels; filled=" + std::to_string(filled));
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 8; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kRed),
                   "every pixel should be red");
        }
    }
}

// 3x3 黑色方框内部只有一个像素，填充必须只命中这一个像素。
void testFillInteriorOfBox() {
    graphics::Canvas canvas(5, 5, kWhite);
    for (int x = 1; x <= 3; ++x) {
        canvas.setPixel({x, 1}, kBlack);
        canvas.setPixel({x, 3}, kBlack);
    }
    canvas.setPixel({1, 2}, kBlack);
    canvas.setPixel({3, 2}, kBlack);

    const std::size_t filled = graphics::scanlineFill(canvas, {2, 2}, kRed);
    expect(filled == 1,
           "3x3 ring interior is a single pixel; filled=" + std::to_string(filled));
    expect(sameColor(canvas.getPixel({2, 2}), kRed), "interior should be red");
    expect(sameColor(canvas.getPixel({2, 1}), kBlack), "border stays black");
    expect(sameColor(canvas.getPixel({1, 2}), kBlack), "border stays black");
    expect(sameColor(canvas.getPixel({3, 2}), kBlack), "border stays black");
    expect(sameColor(canvas.getPixel({2, 3}), kBlack), "border stays black");
    expect(sameColor(canvas.getPixel({0, 0}), kWhite), "outer stays white");
    expect(sameColor(canvas.getPixel({4, 4}), kWhite), "outer stays white");
}

// 中间有一整列黑墙时，填充不能跨过墙体。
void testBarrierNotCrossed() {
    graphics::Canvas canvas(5, 3, kWhite);
    for (int y = 0; y < 3; ++y) canvas.setPixel({2, y}, kBlack);

    const std::size_t filled = graphics::scanlineFill(canvas, {0, 1}, kRed);
    expect(filled == 6,
           "left half of 5x3 split canvas is 6 pixels; filled="
               + std::to_string(filled));

    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 2; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kRed), "left half red");
        }
        expect(sameColor(canvas.getPixel({2, y}), kBlack), "wall stays black");
        for (int x = 3; x < 5; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kWhite), "right half white");
        }
    }
}

// 4-连通的核心判据：四个白角在 3x3 加号屏障下互不连通，只能填到种子自己。
void testFourConnectivityCornersIsolated() {
    graphics::Canvas canvas(3, 3, kWhite);
    canvas.setPixel({1, 0}, kBlack);
    canvas.setPixel({0, 1}, kBlack);
    canvas.setPixel({2, 1}, kBlack);
    canvas.setPixel({1, 2}, kBlack);

    const std::size_t filled = graphics::scanlineFill(canvas, {0, 0}, kRed);
    expect(filled == 1,
           "corner seed touches only itself; filled=" + std::to_string(filled));
    expect(sameColor(canvas.getPixel({0, 0}), kRed), "seed corner red");
    expect(sameColor(canvas.getPixel({2, 0}), kWhite), "top-right stays white");
    expect(sameColor(canvas.getPixel({0, 2}), kWhite), "bottom-left stays white");
    expect(sameColor(canvas.getPixel({2, 2}), kWhite), "bottom-right stays white");
    expect(sameColor(canvas.getPixel({1, 1}), kWhite), "center stays white");
}

// 一个完整闭合的黑框内部应当被恰好填满，且外部完全不受影响。
void testClosedRegionDoesNotLeak() {
    graphics::Canvas canvas(6, 6, kWhite);
    for (int x = 1; x <= 4; ++x) {
        canvas.setPixel({x, 1}, kBlack);
        canvas.setPixel({x, 4}, kBlack);
    }
    for (int y = 1; y <= 4; ++y) {
        canvas.setPixel({1, y}, kBlack);
        canvas.setPixel({4, y}, kBlack);
    }

    const std::size_t filled = graphics::scanlineFill(canvas, {2, 2}, kRed);
    expect(filled == 4,
           "interior of 4x4 box is 2x2 = 4 pixels; filled="
               + std::to_string(filled));
    for (int y = 2; y <= 3; ++y) {
        for (int x = 2; x <= 3; ++x) {
            expect(sameColor(canvas.getPixel({x, y}), kRed), "interior red");
        }
    }
    expect(sameColor(canvas.getPixel({0, 0}), kWhite), "exterior untouched");
    expect(sameColor(canvas.getPixel({5, 5}), kWhite), "exterior untouched");
    expect(sameColor(canvas.getPixel({3, 0}), kWhite), "exterior untouched");
    expect(sameColor(canvas.getPixel({0, 3}), kWhite), "exterior untouched");
}

// 阶梯形区域：一次填充要处理多段扫描线，且能正确穿过阶梯。
void testStaircaseRegion() {
    graphics::Canvas canvas(5, 5, kWhite);
    for (int y = 1; y < 5; ++y) {
        for (int x = 0; x < y; ++x) {
            canvas.setPixel({x, y}, kBlack);
        }
    }
    // 白色区域：第 0 行 5 个、第 1 行 4 个、第 2 行 3 个、第 3 行 2 个、第 4 行 1 个。
    const std::size_t filled = graphics::scanlineFill(canvas, {4, 4}, kRed);
    expect(filled == 15,
           "staircase region has 15 pixels; filled=" + std::to_string(filled));
    expect(sameColor(canvas.getPixel({0, 0}), kRed), "top-left corner red");
    expect(sameColor(canvas.getPixel({4, 4}), kRed), "seed corner red");
    expect(sameColor(canvas.getPixel({4, 0}), kRed), "top-right corner red");
    expect(sameColor(canvas.getPixel({0, 4}), kBlack), "barrier stays black");
}

// 画布上已有其他颜色时，填充只在“与种子同色的连通区域”内生效。
void testFillWithExistingColors() {
    graphics::Canvas canvas(4, 2, kWhite);
    // x=2 处两条红色像素，把画布分隔成左右两块白色区域。
    canvas.setPixel({2, 0}, kRed);
    canvas.setPixel({2, 1}, kRed);

    const std::size_t filled = graphics::scanlineFill(canvas, {0, 0}, kGreen);
    expect(filled == 4,
           "left region has 4 pixels; filled=" + std::to_string(filled));
    expect(sameColor(canvas.getPixel({0, 0}), kGreen), "(0,0) green");
    expect(sameColor(canvas.getPixel({0, 1}), kGreen), "(0,1) green");
    expect(sameColor(canvas.getPixel({1, 0}), kGreen), "(1,0) green");
    expect(sameColor(canvas.getPixel({1, 1}), kGreen), "(1,1) green");
    expect(sameColor(canvas.getPixel({2, 0}), kRed), "red stripe untouched");
    expect(sameColor(canvas.getPixel({2, 1}), kRed), "red stripe untouched");
    expect(sameColor(canvas.getPixel({3, 0}), kWhite), "right side stays white");
    expect(sameColor(canvas.getPixel({3, 1}), kWhite), "right side stays white");
}

void testProtectedEnclosedFill() {
    graphics::Canvas canvas(9,9), boundary(9,9);
    for (int x = 2; x <= 6; ++x) { boundary.setPixel({x,2}, kBlack); boundary.setPixel({x,6}, kBlack); }
    for (int y = 2; y <= 6; ++y) { boundary.setPixel({2,y}, kBlack); boundary.setPixel({6,y}, kBlack); }
    expect(graphics::scanlineFill(canvas, {3,3}, kBlack, {&boundary, true}) == 9,
           "mask encloses region even if visible boundary is white or dashed");
    expect(graphics::scanlineFill(canvas, {3,3}, kRed, {&boundary, true}) == 9,
           "fill matching boundary color must remain refillable without crossing boundary");
    expect(graphics::scanlineFill(canvas, {2,3}, kGreen, {&boundary, true}) == 0,
           "seed on boundary is protected");
    const auto before = canvas.pixels();
    bool rejected = false;
    try { graphics::scanlineFill(canvas, {0,0}, kGreen, {&boundary, true}); }
    catch (const std::invalid_argument&) { rejected = true; }
    expect(rejected && canvas.pixels() == before, "open exterior must be rejected before any write");
    boundary.setPixel({2,3}, kWhite); canvas.clear();
    const auto blank = canvas.pixels(); rejected = false;
    try { graphics::scanlineFill(canvas, {3,3}, kGreen, {&boundary, true}); }
    catch (const std::invalid_argument&) { rejected = true; }
    expect(rejected && canvas.pixels() == blank, "single-pixel gap must reject whole fill atomically");
}

} // namespace

int main() {
    testProtectedEnclosedFill();
    testOutOfBoundsSeed();
    testSeedAlreadyFilled();
    testFillEntireCanvas();
    testFillInteriorOfBox();
    testBarrierNotCrossed();
    testFourConnectivityCornersIsolated();
    testClosedRegionDoesNotLeak();
    testStaircaseRegion();
    testFillWithExistingColors();

    if (g_failures == 0) {
        std::cout << "All scanline_fill tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " scanline_fill test(s) failed.\n";
    return 1;
}