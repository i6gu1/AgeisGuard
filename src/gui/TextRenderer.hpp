#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aegis::gui {

// Minimal software canvas: every primitive is rasterized into an ARGB
// (0x00RRGGBB) buffer that is blitted to the X11 window once per frame.
// Text is shaped with HarfBuzz and rasterized with FreeType, which gives
// correct Arabic joining and antialiased glyphs.
class Canvas {
public:
    Canvas(int width, int height);
    ~Canvas();

    int width() const { return w_; }
    int height() const { return h_; }
    const uint32_t* pixels() const { return px_.data(); }

    void fillRect(int x, int y, int w, int h, uint32_t rgb);
    void fillRoundRect(int x, int y, int w, int h, int radius, uint32_t rgb);
    void strokeRoundRect(int x, int y, int w, int h, int radius, uint32_t rgb);
    void fillCircle(int cx, int cy, int radius, uint32_t rgb);
    void fillPolygon(const std::vector<std::pair<int, int>>& points, uint32_t rgb);
    void hline(int x1, int x2, int y, uint32_t rgb);

    // Draws UTF-8 text with the baseline at `baseline`. Returns the advance.
    int drawText(int x, int baseline, const std::string& utf8, int sizePx, bool bold,
                 uint32_t rgb);
    int textWidth(const std::string& utf8, int sizePx, bool bold);

private:
    struct Impl;
    Impl* impl_ = nullptr;
    int w_ = 0;
    int h_ = 0;
    std::vector<uint32_t> px_;
};

}  // namespace aegis::gui
