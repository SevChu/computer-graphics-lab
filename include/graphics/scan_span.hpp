#pragma once

namespace graphics {

// Integer pixel coordinates, with exclusive right/bottom bounds.
// This bounds raster output/work, not geometric clipping of the input shape.
struct RasterBounds {
    int xBegin;
    int yBegin;
    int xEnd;
    int yEnd;
};

// A horizontal run of pixels: xBegin <= x < xEnd, at row y.
// Shared output representation for polygon and future seed-region filling.
struct ScanSpan {
    int y;
    int xBegin;
    int xEnd;
};

} // namespace graphics
