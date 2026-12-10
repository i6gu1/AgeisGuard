#include "gui/TextRenderer.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <hb.h>
#include <hb-ft.h>

#include <algorithm>
#include <cstring>

namespace aegis::gui {

namespace {

// ---------- UTF-8 ----------

std::u32string decodeUtf8(const std::string& s) {
    std::u32string out;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        char32_t cp = 0;
        int extra = 0;
        if (c < 0x80) {
            cp = c;
        } else if ((c >> 5) == 0x6) {
            cp = c & 0x1F;
            extra = 1;
        } else if ((c >> 4) == 0xE) {
            cp = c & 0x0F;
            extra = 2;
        } else if ((c >> 3) == 0x1E) {
            cp = c & 0x07;
            extra = 3;
        } else {
            ++i;
            continue;
        }
        if (i + static_cast<size_t>(extra) >= s.size()) break;
        for (int k = 1; k <= extra; ++k) {
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        }
        out.push_back(cp);
        i += static_cast<size_t>(extra) + 1;
    }
    return out;
}

bool isArabicChar(char32_t cp) {
    return (cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0x0750 && cp <= 0x077F) ||
           (cp >= 0x08A0 && cp <= 0x08FF) || (cp >= 0xFB50 && cp <= 0xFDFF) ||
           (cp >= 0xFE70 && cp <= 0xFEFF);
}

bool isLatinLetter(char32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
           (cp >= 0x00C0 && cp <= 0x024F);
}

// Paragraph direction from the first strong character.
bool paragraphIsRtl(const std::u32string& cps) {
    for (const char32_t cp : cps) {
        if (isArabicChar(cp)) return true;
        if (isLatinLetter(cp)) return false;
    }
    return false;
}

struct Run {
    bool rtl = false;
    std::u32string text;
};

std::vector<Run> splitRuns(const std::u32string& cps) {
    std::vector<Run> runs;
    for (const char32_t cp : cps) {
        const bool rtl = isArabicChar(cp);
        if (runs.empty() || runs.back().rtl != rtl) {
            runs.push_back(Run{rtl, {}});
        }
        runs.back().text.push_back(cp);
    }
    return runs;
}

}  // namespace

// ---------- Impl ----------

struct Canvas::Impl {
    FT_Library ft = nullptr;
    FT_Face latin = nullptr;
    FT_Face latinBold = nullptr;
    FT_Face arabic = nullptr;
    FT_Face arabicBold = nullptr;

    static FT_Face loadFace(FT_Library ft, const std::vector<const char*>& paths) {
        for (const char* p : paths) {
            FT_Face face = nullptr;
            if (FT_New_Face(ft, p, 0, &face) == 0) return face;
        }
        return nullptr;
    }

    FT_Face pick(bool rtl, bool bold) const {
        if (rtl) {
            FT_Face f = bold ? arabicBold : arabic;
            if (!f) f = bold ? latinBold : latin;
            return f;
        }
        FT_Face f = bold ? latinBold : latin;
        return f ? f : latin;
    }
};

Canvas::Canvas(int width, int height)
    : impl_(new Impl()), w_(width), h_(height), px_(static_cast<size_t>(width) * height, 0u) {
    FT_Init_FreeType(&impl_->ft);
    impl_->latin = Impl::loadFace(impl_->ft,
                                 {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                  "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                                  "/usr/share/fonts/TTF/DejaVuSans.ttf"});
    impl_->latinBold =
        Impl::loadFace(impl_->ft, {"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                                  "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
                                  "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"});
    impl_->arabic =
        Impl::loadFace(impl_->ft, {"/usr/share/fonts/truetype/noto/NotoSansArabic-Regular.ttf",
                                  "/usr/share/fonts/truetype/noto/NotoNaskhArabic-Regular.ttf",
                                  "/usr/share/fonts/truetype/noto/NotoKufiArabic-Regular.ttf"});
    impl_->arabicBold =
        Impl::loadFace(impl_->ft, {"/usr/share/fonts/truetype/noto/NotoSansArabic-Bold.ttf",
                                  "/usr/share/fonts/truetype/noto/NotoNaskhArabic-Bold.ttf",
                                  "/usr/share/fonts/truetype/noto/NotoKufiArabic-Bold.ttf"});
}

Canvas::~Canvas() {
    if (!impl_) return;
    for (FT_Face* f : {&impl_->latin, &impl_->latinBold, &impl_->arabic, &impl_->arabicBold}) {
        if (*f) FT_Done_Face(*f);
    }
    if (impl_->ft) FT_Done_FreeType(impl_->ft);
    delete impl_;
}

// ---------- primitives ----------

void Canvas::fillRect(int x, int y, int w, int h, uint32_t rgb) {
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(w_, x + w);
    const int y1 = std::min(h_, y + h);
    for (int row = y0; row < y1; ++row) {
        uint32_t* line = px_.data() + static_cast<size_t>(row) * w_;
        for (int col = x0; col < x1; ++col) line[col] = rgb;
    }
}

void Canvas::fillRoundRect(int x, int y, int w, int h, int radius, uint32_t rgb) {
    radius = std::min({radius, w / 2, h / 2});
    fillRect(x + radius, y, w - 2 * radius, h, rgb);
    fillRect(x, y + radius, radius, h - 2 * radius, rgb);
    fillRect(x + w - radius, y + radius, radius, h - 2 * radius, rgb);
    const int r2 = radius * radius;
    for (int dy = 0; dy < radius; ++dy) {
        for (int dx = 0; dx < radius; ++dx) {
            const int ox = radius - 1 - dx;
            const int oy = radius - 1 - dy;
            if (ox * ox + oy * oy > r2) continue;
            fillRect(x + dx, y + dy, 1, 1, rgb);
            fillRect(x + w - 1 - dx, y + dy, 1, 1, rgb);
            fillRect(x + dx, y + h - 1 - dy, 1, 1, rgb);
            fillRect(x + w - 1 - dx, y + h - 1 - dy, 1, 1, rgb);
        }
    }
}

void Canvas::strokeRoundRect(int x, int y, int w, int h, int radius, uint32_t rgb) {
    const int r = std::min({radius, w / 2, h / 2});
    hline(x + r, x + w - r, y, rgb);
    hline(x + r, x + w - r, y + h - 1, rgb);
    fillRect(x, y + r, 1, h - 2 * r, rgb);
    fillRect(x + w - 1, y + r, 1, h - 2 * r, rgb);
    // Corner quarter circles (Bresenham-ish).
    int cx = r, cy = 0, err = 0;
    while (cx >= cy) {
        const int px[4][2] = {{x + r - cx, y + r - cy},
                             {x + r - cy, y + r - cx},
                             {x + w - 1 - r + cy, y + h - 1 - r + cx},
                             {x + w - 1 - r + cx, y + h - 1 - r + cy}};
        for (auto& p : px) fillRect(p[0], p[1], 1, 1, rgb);
        // mirror corners
        fillRect(x + r - cx, y + h - 1 - r + cy, 1, 1, rgb);
        fillRect(x + r - cy, y + h - 1 - r + cx, 1, 1, rgb);
        fillRect(x + w - 1 - r + cy, y + r - cx, 1, 1, rgb);
        fillRect(x + w - 1 - r + cx, y + r - cy, 1, 1, rgb);
        ++cy;
        err += 1 + 2 * cy;
        if (2 * (err - cx) + 1 > 0) {
            --cx;
            err += 1 - 2 * cx;
        }
    }
}

void Canvas::fillCircle(int cx, int cy, int radius, uint32_t rgb) {
    const int r2 = radius * radius;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy <= r2) fillRect(cx + dx, cy + dy, 1, 1, rgb);
        }
    }
}

void Canvas::fillPolygon(const std::vector<std::pair<int, int>>& points, uint32_t rgb) {
    if (points.size() < 3) return;
    int minY = points[0].second, maxY = points[0].second;
    for (const auto& p : points) {
        minY = std::min(minY, p.second);
        maxY = std::max(maxY, p.second);
    }
    std::vector<int> xs;
    for (int y = minY; y <= maxY; ++y) {
        xs.clear();
        for (size_t i = 0; i < points.size(); ++i) {
            const auto& a = points[i];
            const auto& b = points[(i + 1) % points.size()];
            if ((a.second <= y && b.second > y) || (b.second <= y && a.second > y)) {
                xs.push_back(a.first + (y - a.second) * (b.first - a.first) / (b.second - a.second));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            fillRect(xs[i], y, xs[i + 1] - xs[i] + 1, 1, rgb);
        }
    }
}

void Canvas::hline(int x1, int x2, int y, uint32_t rgb) { fillRect(x1, y, x2 - x1, 1, rgb); }

// ---------- text ----------

namespace {

struct ShapedRun {
    std::vector<FT_UInt> glyphs;
    std::vector<int> advances;
    std::vector<int> xOffsets;
    std::vector<int> yOffsets;
    int totalAdvance = 0;
    bool rtl = false;
};

ShapedRun shapeRun(FT_Face face, const std::u32string& text, bool rtl, int sizePx) {
    ShapedRun out;
    out.rtl = rtl;
    if (!face || text.empty()) return out;
    FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(sizePx));
    hb_font_t* font = hb_ft_font_create(face, nullptr);
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf32(buf, reinterpret_cast<const uint32_t*>(text.data()),
                        static_cast<int>(text.size()), 0, static_cast<int>(text.size()));
    hb_buffer_set_direction(buf, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_set_script(buf, rtl ? HB_SCRIPT_ARABIC : HB_SCRIPT_LATIN);
    hb_buffer_set_language(buf, hb_language_from_string("ar", -1));
    hb_shape(font, buf, nullptr, 0);
    unsigned count = 0;
    hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buf, &count);
    hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, &count);
    for (unsigned i = 0; i < count; ++i) {
        out.glyphs.push_back(info[i].codepoint);
        out.advances.push_back(pos[i].x_advance / 64);
        out.xOffsets.push_back(pos[i].x_offset / 64);
        out.yOffsets.push_back(pos[i].y_offset / 64);
        out.totalAdvance += pos[i].x_advance / 64;
    }
    hb_buffer_destroy(buf);
    hb_font_destroy(font);
    return out;
}

}  // namespace

int Canvas::drawText(int x, int baseline, const std::string& utf8, int sizePx, bool bold,
                     uint32_t rgb) {
    const std::u32string cps = decodeUtf8(utf8);
    if (cps.empty()) return 0;
    auto runs = splitRuns(cps);
    const bool paraRtl = paragraphIsRtl(cps);
    if (paraRtl) std::reverse(runs.begin(), runs.end());

    const int r = static_cast<int>((rgb >> 16) & 0xFF);
    const int g = static_cast<int>((rgb >> 8) & 0xFF);
    const int b = static_cast<int>(rgb & 0xFF);

    int pen = x;
    for (const auto& run : runs) {
        FT_Face face = impl_->pick(run.rtl, bold);
        if (!face) continue;
        const ShapedRun shaped = shapeRun(face, run.text, run.rtl, sizePx);
        for (size_t i = 0; i < shaped.glyphs.size(); ++i) {
            if (FT_Load_Glyph(face, shaped.glyphs[i], FT_LOAD_DEFAULT) != 0) continue;
            if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) continue;
            const FT_Bitmap& bm = face->glyph->bitmap;
            const int gx = pen + shaped.xOffsets[i] + face->glyph->bitmap_left;
            const int gy = baseline - shaped.yOffsets[i] - face->glyph->bitmap_top;
            for (unsigned row = 0; row < bm.rows; ++row) {
                const int py = gy + static_cast<int>(row);
                if (py < 0 || py >= h_) continue;
                const unsigned char* src = bm.buffer + row * bm.pitch;
                uint32_t* dstLine = px_.data() + static_cast<size_t>(py) * w_;
                for (unsigned col = 0; col < bm.width; ++col) {
                    const int px = gx + static_cast<int>(col);
                    if (px < 0 || px >= w_) continue;
                    const int a = src[col];
                    if (a == 0) continue;
                    uint32_t& dst = dstLine[px];
                    const int dr = static_cast<int>((dst >> 16) & 0xFF);
                    const int dg = static_cast<int>((dst >> 8) & 0xFF);
                    const int db = static_cast<int>(dst & 0xFF);
                    const int nr = (r * a + dr * (255 - a)) / 255;
                    const int ng = (g * a + dg * (255 - a)) / 255;
                    const int nb = (b * a + db * (255 - a)) / 255;
                    dst = (static_cast<uint32_t>(nr) << 16) |
                          (static_cast<uint32_t>(ng) << 8) | static_cast<uint32_t>(nb);
                }
            }
            pen += shaped.advances[i];
        }
    }
    return pen - x;
}

int Canvas::textWidth(const std::string& utf8, int sizePx, bool bold) {
    const std::u32string cps = decodeUtf8(utf8);
    if (cps.empty()) return 0;
    const auto runs = splitRuns(cps);
    int total = 0;
    for (const auto& run : runs) {
        FT_Face face = impl_->pick(run.rtl, bold);
        if (!face) continue;
        total += shapeRun(face, run.text, run.rtl, sizePx).totalAdvance;
    }
    return total;
}

}  // namespace aegis::gui
