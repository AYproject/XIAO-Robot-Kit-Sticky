#include "head_face.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "canvas.h"
#include "font.h"

namespace {
constexpr int kPanelWidth = 800;
constexpr int kPanelHeight = 480;
constexpr int kWidth = 480;
constexpr int kHeight = 800;
constexpr float kPi = 3.14159265f;

struct Rect {
    HeadHit hit;
    int x, y, w, h;
    const char *label;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Cradle-safe controls sit at y=552..608, well above the robot chest cradle lip (~y=640..799).
constexpr Rect kToolbar[] = {
    {HeadHit::Prev,        18, 552, 102, 56, "<"},
    {HeadHit::ToggleAuto, 132, 552, 102, 56, "AUTO"},
    {HeadHit::Flip,       246, 552, 102, 56, "FLIP"},
    {HeadHit::Next,       360, 552, 102, 56, ">"},
};

constexpr Rect kTopLeftHit  {HeadHit::ToggleSound, 0,   0, 240, 68, ""};
constexpr Rect kTopRightHit {HeadHit::ToggleTheme, 240, 0, 240, 68, ""};
constexpr Rect kForeheadHit {HeadHit::PetForehead, 0,  68, 480, 132, ""};
constexpr Rect kEyesHit     {HeadHit::PokeEyes,    0, 200, 480, 195, ""};
constexpr Rect kChinHit     {HeadHit::TickleChin,  0, 395, 480, 145, ""};

// Paired 480x800 portrait <-> 800x480 hardware panel transforms:
//   flipped=false (PortraitUp):   draw (px,py)->(py, 479-px);   touch (lx,ly)->(479-ly, lx)
//   flipped=true  (PortraitDown): draw (px,py)->(799-py, px);   touch (lx,ly)->(ly, 799-lx)
class PortraitCanvas {
public:
    PortraitCanvas(Canvas &canvas, bool flipped) : canvas_(canvas), flipped_(flipped) {}

    void clear(GrayLevel color) { canvas_.clear(color); }

    void pixel(int x, int y, GrayLevel color)
    {
        if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
        if (!flipped_) {
            canvas_.draw_pixel(y, kPanelHeight - 1 - x, color);
        } else {
            canvas_.draw_pixel(kPanelWidth - 1 - y, x, color);
        }
    }

    void hline(int x0, int x1, int y, GrayLevel color)
    {
        if (y < 0 || y >= kHeight) return;
        if (x0 > x1) std::swap(x0, x1);
        x0 = std::max(0, x0);
        x1 = std::min(kWidth - 1, x1);
        for (int x = x0; x <= x1; ++x) pixel(x, y, color);
    }

    void fill_rect(int x, int y, int w, int h, GrayLevel color)
    {
        if (w <= 0 || h <= 0) return;
        const int x0 = std::max(0, x);
        const int y0 = std::max(0, y);
        const int x1 = std::min(kWidth, x + w);
        const int y1 = std::min(kHeight, y + h);
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) pixel(px, py, color);
        }
    }

    void draw_rect(int x, int y, int w, int h, int thickness, GrayLevel color)
    {
        if (w <= 0 || h <= 0 || thickness <= 0) return;
        fill_rect(x, y, w, thickness, color);
        fill_rect(x, y + h - thickness, w, thickness, color);
        fill_rect(x, y, thickness, h, color);
        fill_rect(x + w - thickness, y, thickness, h, color);
    }

    void fill_circle(int cx, int cy, int r, GrayLevel color)
    {
        if (r <= 0) return;
        const int r2 = r * r;
        for (int dy = -r; dy <= r; ++dy) {
            const int dx = static_cast<int>(std::sqrt(static_cast<float>(r2 - dy * dy)) + 0.5f);
            hline(cx - dx, cx + dx, cy + dy, color);
        }
    }

    void draw_circle_ring(int cx, int cy, int r_outer, int thickness, GrayLevel color)
    {
        const int r_inner = std::max(0, r_outer - thickness);
        const int o2 = r_outer * r_outer;
        const int i2 = r_inner * r_inner;
        for (int dy = -r_outer; dy <= r_outer; ++dy) {
            for (int dx = -r_outer; dx <= r_outer; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= o2 && d2 >= i2) pixel(cx + dx, cy + dy, color);
            }
        }
    }

    void fill_rounded_rect(int x, int y, int w, int h, int r, GrayLevel color)
    {
        if (w <= 0 || h <= 0) return;
        r = std::min({r, w / 2, h / 2});
        fill_rect(x + r, y, w - 2 * r, h, color);
        fill_rect(x, y + r, r, h - 2 * r, color);
        fill_rect(x + w - r, y + r, r, h - 2 * r, color);
        fill_circle(x + r, y + r, r, color);
        fill_circle(x + w - 1 - r, y + r, r, color);
        fill_circle(x + r, y + h - 1 - r, r, color);
        fill_circle(x + w - 1 - r, y + h - 1 - r, r, color);
    }

    void draw_thick_line(int x0, int y0, int x1, int y1, int thickness, GrayLevel color)
    {
        const int radius = std::max(1, thickness / 2);
        const int dx = std::abs(x1 - x0);
        const int dy = std::abs(y1 - y0);
        const int steps = std::max({1, dx, dy});
        for (int i = 0; i <= steps; ++i) {
            const int x = x0 + (x1 - x0) * i / steps;
            const int y = y0 + (y1 - y0) * i / steps;
            fill_circle(x, y, radius, color);
        }
    }

    // Thick elliptical arc (degrees: 0=right, 90=down, 180=left, 270=up)
    void draw_thick_arc(int cx, int cy, int rx, int ry, float start_deg, float end_deg,
                        int thickness, GrayLevel color)
    {
        const int radius = std::max(1, thickness / 2);
        const float span = std::fabs(end_deg - start_deg);
        const int steps = std::max(16, static_cast<int>(span * 0.8f));
        for (int i = 0; i <= steps; ++i) {
            const float a = (start_deg + (end_deg - start_deg) * (static_cast<float>(i) / steps)) * kPi / 180.0f;
            const int x = cx + static_cast<int>(std::lround(std::cos(a) * rx));
            const int y = cy + static_cast<int>(std::lround(std::sin(a) * ry));
            fill_circle(x, y, radius, color);
        }
    }

    void fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, GrayLevel color)
    {
        if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); }
        if (y0 > y2) { std::swap(x0, x2); std::swap(y0, y2); }
        if (y1 > y2) { std::swap(x1, x2); std::swap(y1, y2); }
        if (y0 == y2) return;
        for (int y = y0; y <= y2; ++y) {
            const bool upper = y < y1 || y1 == y2;
            const int seg_h = upper ? (y1 - y0) : (y2 - y1);
            if (seg_h == 0) continue;
            const float alpha = static_cast<float>(y - y0) / (y2 - y0);
            const float beta = upper ? static_cast<float>(y - y0) / seg_h : static_cast<float>(y - y1) / seg_h;
            const int ax = x0 + static_cast<int>(std::lround((x2 - x0) * alpha));
            const int bx = upper ? (x0 + static_cast<int>(std::lround((x1 - x0) * beta)))
                                 : (x1 + static_cast<int>(std::lround((x2 - x1) * beta)));
            hline(ax, bx, y, color);
        }
    }

    void draw_text(int x, int y, const char *text, int scale, GrayLevel color)
    {
        if (text == nullptr || scale <= 0) return;
        int cursor_x = x;
        for (const char *ch = text; *ch != '\0'; ++ch) {
            const FontGlyph &glyph = font_get_glyph(*ch);
            for (uint8_t col = 0; col < kFontWidth; ++col) {
                for (uint8_t row = 0; row < kFontHeight; ++row) {
                    if ((glyph.columns[col] & (1U << row)) != 0U) {
                        fill_rect(cursor_x + col * scale, y + row * scale, scale, scale, color);
                    }
                }
            }
            cursor_x += (kFontWidth + kFontSpacing) * scale;
        }
    }

private:
    Canvas &canvas_;
    bool flipped_;
};

int text_width(const char *text, int scale)
{
    const int n = static_cast<int>(std::strlen(text));
    return n > 0 ? (n * (kFontWidth + kFontSpacing) - kFontSpacing) * scale : 0;
}

void draw_heart(PortraitCanvas &s, int cx, int cy, int size, GrayLevel color)
{
    // Two upper lobes + pointed bottom triangle
    const int r = size * 28 / 100;
    const int offset = size * 25 / 100;
    s.fill_circle(cx - offset, cy - r / 2, r, color);
    s.fill_circle(cx + offset, cy - r / 2, r, color);
    s.fill_triangle(cx - offset - r + 2, cy - r / 5,
                    cx + offset + r - 2, cy - r / 5,
                    cx, cy + size * 56 / 100, color);
    // Bridge the slight notch in the middle
    s.fill_rect(cx - offset, cy - r / 2, offset * 2, r / 2 + 4, color);
}

void draw_star4(PortraitCanvas &s, int cx, int cy, int outer_r, int inner_r, GrayLevel color)
{
    // Crisp 4-point mecha sparkle / star
    s.fill_triangle(cx, cy - outer_r, cx - inner_r, cy, cx + inner_r, cy, color);
    s.fill_triangle(cx, cy + outer_r, cx - inner_r, cy, cx + inner_r, cy, color);
    s.fill_triangle(cx - outer_r, cy, cx, cy - inner_r, cx, cy + inner_r, color);
    s.fill_triangle(cx + outer_r, cy, cx, cy - inner_r, cx, cy + inner_r, color);
}

void draw_star5(PortraitCanvas &s, int cx, int cy, int outer_r, int inner_r, GrayLevel color)
{
    int vx[10], vy[10];
    for (int i = 0; i < 10; ++i) {
        const float angle = (-90.0f + i * 36.0f) * kPi / 180.0f;
        const int r = (i % 2 == 0) ? outer_r : inner_r;
        vx[i] = cx + static_cast<int>(std::lround(std::cos(angle) * r));
        vy[i] = cy + static_cast<int>(std::lround(std::sin(angle) * r));
    }
    for (int i = 0; i < 10; ++i) {
        const int next = (i + 1) % 10;
        s.fill_triangle(cx, cy, vx[i], vy[i], vx[next], vy[next], color);
    }
}

void draw_spiral(PortraitCanvas &s, int cx, int cy, int max_r, int thickness, GrayLevel color)
{
    const float turns = 2.65f;
    const int steps = 160;
    const int rad = std::max(1, thickness / 2);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps;
        const float angle = t * turns * 2.0f * kPi;
        const float r = 4.0f + t * (max_r - 4.0f);
        const int x = cx + static_cast<int>(std::lround(std::cos(angle) * r));
        const int y = cy + static_cast<int>(std::lround(std::sin(angle) * r));
        s.fill_circle(x, y, rad, color);
    }
}

void draw_blush(PortraitCanvas &s, int y, GrayLevel color)
{
    for (int side : {-1, 1}) {
        const int base_x = side < 0 ? 54 : 386;
        for (int i = 0; i < 3; ++i) {
            const int x = base_x + i * 14;
            s.draw_thick_line(x + 8, y - 10, x - 4, y + 12, 6, color);
        }
    }
}

void draw_music_note(PortraitCanvas &s, int x, int y, int scale, GrayLevel color)
{
    s.fill_circle(x, y, 7 * scale / 2, color);
    s.fill_rect(x + 3 * scale / 2, y - 24 * scale / 2, 4, 24 * scale / 2, color);
    s.draw_thick_line(x + 3 * scale / 2 + 2, y - 24 * scale / 2,
                      x + 15 * scale / 2, y - 18 * scale / 2, 5, color);
}

void draw_visor_frame(PortraitCanvas &s, const HeadState &state, GrayLevel fg, GrayLevel bg)
{
    // Sleek mecha visor corner brackets around the unobstructed upper face zone
    const int t = 4;
    const int len = 24;
    // Top-left
    s.fill_rect(12, 12, len, t, fg);
    s.fill_rect(12, 12, t, len, fg);
    // Top-right
    s.fill_rect(kWidth - 12 - len, 12, len, t, fg);
    s.fill_rect(kWidth - 12 - t, 12, t, len, fg);
    // Mid-bottom (above cradle lip, clear below toolbar y=552..608)
    s.fill_rect(12, 636, len, t, fg);
    s.fill_rect(12, 636 - len + t, t, len, fg);
    s.fill_rect(kWidth - 12 - len, 636, len, t, fg);
    s.fill_rect(kWidth - 12 - t, 636 - len + t, t, len, fg);

    // Top slim telemetry strip (y=24..44)
    char left_info[32];
    if (state.power_off) {
        std::snprintf(left_info, sizeof(left_info), "POWER OFF");
    } else {
        std::snprintf(left_info, sizeof(left_info), "%s:%s",
                      state.auto_mode ? "AUTO" : "LOCK",
                      expression_name(state.expression));
    }
    s.draw_text(30, 26, left_info, 2, fg);

    // Sound dot/mute indicator + temp + battery on top-right
    int right_x = 450;
    char bat[12] = "--%";
    if (state.battery >= 0) std::snprintf(bat, sizeof(bat), "%d%%", state.battery);
    const int bat_w = text_width(bat, 2);
    right_x -= bat_w;
    s.draw_text(right_x, 26, bat, 2, fg);
    right_x -= 28;
    s.draw_rect(right_x, 27, 20, 12, 2, fg);
    s.fill_rect(right_x + 20, 30, 3, 6, fg);
    if (state.battery > 0) {
        s.fill_rect(right_x + 3, 30, (state.battery * 14 + 99) / 100, 6, fg);
    }

    if (state.temp_c > -99) {
        char temp[12];
        std::snprintf(temp, sizeof(temp), "%dC", state.temp_c);
        right_x -= text_width(temp, 2) + 12;
        s.draw_text(right_x, 26, temp, 2, fg);
    }

    if (state.muted) {
        right_x -= text_width("MUTE", 2) + 10;
        s.draw_text(right_x, 26, "MUTE", 2, fg);
    }

    // Subtle divider below header
    s.fill_rect(26, 54, kWidth - 52, 2, fg);

    // Cradle-safe slim touch toolbar (y=552..608) or power-off wake hint
    if (state.power_off) {
        const char *hint = "Press AI key to wake";
        s.draw_rect(26, 554, kWidth - 52, 52, 2, fg);
        s.draw_text((kWidth - text_width(hint, 2)) / 2, 573, hint, 2, fg);
    } else {
        for (const auto &btn : kToolbar) {
            const char *label = btn.label;
            bool filled = false;
            if (btn.hit == HeadHit::ToggleAuto) {
                label = state.auto_mode ? "AUTO" : "LOCK";
                filled = !state.auto_mode;
            }
            if (filled) {
                s.fill_rounded_rect(btn.x, btn.y, btn.w, btn.h, 10, fg);
            } else {
                s.draw_rect(btn.x, btn.y, btn.w, btn.h, 2, fg);
            }
            const int tw = text_width(label, 2);
            s.draw_text(btn.x + (btn.w - tw) / 2, btn.y + (btn.h - 14) / 2,
                        label, 2, filled ? bg : fg);
        }
    }

    // Decorative mecha chest grille below cradle line (y=656..776)
    s.draw_text(132, 662, "MECHA HEAD // STICKY", 2, fg);
    for (int i = 0; i < 4; ++i) {
        const int y = 696 + i * 20;
        const int inset = 56 + i * 22;
        s.fill_rect(inset, y, kWidth - inset * 2, 6, fg);
    }
}

void draw_face(PortraitCanvas &s, const HeadState &state, GrayLevel fg, GrayLevel bg)
{
    const int lx = 142 + state.gaze_x;
    const int rx = 338 + state.gaze_x;
    const int ey = 290 + state.gaze_y;
    const int mx = 240;
    const int my = 448;

    // Blink overrides normal eyes briefly with sleek glowing horizontal slits
    if (state.blinking && (state.expression == Expression::Neutral ||
                           state.expression == Expression::LookLeft ||
                           state.expression == Expression::LookRight)) {
        s.fill_rounded_rect(lx - 68, ey - 10, 136, 20, 10, fg);
        s.fill_rounded_rect(rx - 68, ey - 10, 136, 20, 10, fg);
        s.draw_thick_arc(mx, my - 12, 34, 22, 22, 158, 9, fg);
        return;
    }

    switch (state.expression) {
    case Expression::Neutral: {
        // Classic bold Cozmo/Vector glowing rounded eyes with subtle specular notch
        s.fill_rounded_rect(lx - 62, ey - 74, 124, 148, 36, fg);
        s.fill_rounded_rect(rx - 62, ey - 74, 124, 148, 36, fg);
        // Subtle glossy catchlight cutout in upper-left of each eye
        s.fill_circle(lx - 26, ey - 36, 13, bg);
        s.fill_circle(rx - 26, ey - 36, 13, bg);
        // Gentle friendly smile
        s.draw_thick_arc(mx, my - 14, 38, 24, 20, 160, 9, fg);
        break;
    }

    case Expression::Happy: {
        // Big joyful upward crescent eyes (^ ^)
        s.draw_thick_arc(lx, ey + 26, 62, 64, 200, 340, 22, fg);
        s.draw_thick_arc(rx, ey + 26, 62, 64, 200, 340, 22, fg);
        draw_blush(s, 386, fg);
        // Big cheerful open smile
        s.draw_thick_arc(mx, my - 18, 52, 38, 12, 168, 12, fg);
        // Floating sparkles on forehead
        draw_star4(s, 96, 138, 22, 7, fg);
        draw_star4(s, 388, 126, 28, 9, fg);
        break;
    }

    case Expression::Love: {
        // Giant bold heart eyes!
        draw_heart(s, lx, ey + 4, 132, fg);
        draw_heart(s, rx, ey + 4, 132, fg);
        draw_blush(s, 392, fg);
        // Sweet cat/smile mouth
        s.draw_thick_arc(mx - 24, my - 10, 24, 20, 15, 165, 9, fg);
        s.draw_thick_arc(mx + 24, my - 10, 24, 20, 15, 165, 9, fg);
        // Floating mini heart above center forehead
        draw_heart(s, 240, 132, 54, fg);
        break;
    }

    case Expression::Wink: {
        // Left eye playful wink arc, right eye bright rounded eye
        s.draw_thick_arc(lx, ey + 22, 60, 56, 202, 338, 22, fg);
        s.fill_rounded_rect(rx - 62, ey - 74, 124, 148, 36, fg);
        s.fill_circle(rx - 24, ey - 34, 14, bg);
        s.fill_circle(rx + 20, ey + 28, 8, bg);
        // Cheeky smirk
        s.draw_thick_arc(mx + 12, my - 22, 52, 32, 24, 148, 10, fg);
        draw_star4(s, 392, 142, 24, 8, fg);
        break;
    }

    case Expression::Focused: {
        // Turbo / driving mecha eyes: solid rounded rects with aggressive inward eyebrow slash!
        s.fill_rounded_rect(lx - 64, ey - 58, 128, 126, 28, fg);
        s.fill_rounded_rect(rx - 64, ey - 58, 128, 126, 28, fg);
        // Carve slanted inner top corners for determined mecha look
        s.fill_triangle(lx - 68, ey - 74, lx + 70, ey - 74, lx + 70, ey - 10, bg);
        s.fill_triangle(rx - 70, ey - 74, rx + 68, ey - 74, rx - 70, ey - 10, bg);
        // Speed chevrons on forehead & sides
        for (int i = 0; i < 3; ++i) {
            const int y = 112 + i * 24;
            s.draw_thick_line(196, y + 16, 240, y, 7, fg);
            s.draw_thick_line(240, y, 284, y + 16, 7, fg);
        }
        // Speed streaks at outer edges
        s.fill_rect(24, 240, 32, 8, fg);
        s.fill_rect(24, 272, 22, 8, fg);
        s.fill_rect(424, 240, 32, 8, fg);
        s.fill_rect(434, 272, 22, 8, fg);
        // Confident flat mecha mouth
        s.fill_rounded_rect(mx - 42, my - 6, 84, 14, 7, fg);
        break;
    }

    case Expression::LookLeft: {
        // Dynamic left-glancing eyes with 3D perspective
        const int l_cx = 104;
        const int r_cx = 286;
        s.fill_rounded_rect(l_cx - 52, ey - 68, 104, 136, 32, fg);
        s.fill_rounded_rect(r_cx - 64, ey - 74, 128, 148, 36, fg);
        s.fill_circle(l_cx - 22, ey - 28, 12, bg);
        s.fill_circle(r_cx - 26, ey - 32, 13, bg);
        // Left chevron indicator
        s.draw_thick_line(432, 260, 404, 290, 10, fg);
        s.draw_thick_line(404, 290, 432, 320, 10, fg);
        s.draw_thick_arc(mx - 24, my - 12, 34, 20, 22, 158, 9, fg);
        break;
    }

    case Expression::LookRight: {
        // Dynamic right-glancing eyes with 3D perspective
        const int l_cx = 194;
        const int r_cx = 376;
        s.fill_rounded_rect(l_cx - 64, ey - 74, 128, 148, 36, fg);
        s.fill_rounded_rect(r_cx - 52, ey - 68, 104, 136, 32, fg);
        s.fill_circle(l_cx + 26, ey - 32, 13, bg);
        s.fill_circle(r_cx + 22, ey - 28, 12, bg);
        // Right chevron indicator
        s.draw_thick_line(48, 260, 76, 290, 10, fg);
        s.draw_thick_line(76, 290, 48, 320, 10, fg);
        s.draw_thick_arc(mx + 24, my - 12, 34, 20, 22, 158, 9, fg);
        break;
    }

    case Expression::Surprised: {
        // Wide open circular O_O rings + bright pupils + ! mark
        s.draw_circle_ring(lx, ey, 68, 18, fg);
        s.draw_circle_ring(rx, ey, 68, 18, fg);
        s.fill_circle(lx, ey, 20, fg);
        s.fill_circle(rx, ey, 20, fg);
        // Bold exclamation mark on forehead
        s.fill_rounded_rect(231, 96, 18, 56, 8, fg);
        s.fill_circle(240, 172, 10, fg);
        // Small round 'o' mouth
        s.draw_circle_ring(mx, my + 2, 24, 9, fg);
        break;
    }

    case Expression::Dizzy: {
        // Big concentric Archimedean spiral eyes (@_@)
        draw_spiral(s, lx, ey, 64, 10, fg);
        draw_spiral(s, rx, ey, 64, 10, fg);
        // Floating dizzy stars
        draw_star4(s, 136, 136, 24, 8, fg);
        draw_star4(s, 344, 124, 20, 7, fg);
        draw_star4(s, 244, 156, 16, 5, fg);
        // Squiggly wavy mouth
        int prev_x = mx - 56;
        int prev_y = my;
        for (int i = 1; i <= 28; ++i) {
            const float t = static_cast<float>(i) / 28.0f;
            const int nx = mx - 56 + static_cast<int>(t * 112.0f);
            const int ny = my + static_cast<int>(std::sin(t * 4.0f * kPi) * 12.0f);
            s.draw_thick_line(prev_x, prev_y, nx, ny, 8, fg);
            prev_x = nx;
            prev_y = ny;
        }
        break;
    }

    case Expression::Party: {
        // Giant 5-point star eyes + musical notes + huge happy grin!
        draw_star5(s, lx, ey, 68, 28, fg);
        draw_star5(s, rx, ey, 68, 28, fg);
        draw_music_note(s, 126, 152, 2, fg);
        draw_music_note(s, 336, 138, 2, fg);
        draw_star4(s, 240, 122, 18, 6, fg);
        // Wide open joyful 'D' smile
        s.fill_rect(mx - 54, my - 18, 108, 10, fg);
        s.draw_thick_arc(mx, my - 14, 52, 42, 0, 180, 12, fg);
        break;
    }

    case Expression::Cool: {
        // Cyber-visor sunglasses across both eyes with bold diagonal reflection!
        s.fill_rounded_rect(48, ey - 54, 174, 104, 18, fg);
        s.fill_rounded_rect(258, ey - 54, 174, 104, 18, fg);
        s.fill_rect(214, ey - 38, 52, 24, fg);
        // Temple arms
        s.fill_rect(24, ey - 42, 28, 18, fg);
        s.fill_rect(428, ey - 42, 28, 18, fg);
        // Diagonal specular shine stripes carved out of lenses
        s.draw_thick_line(88, ey + 42, 140, ey - 46, 14, bg);
        s.draw_thick_line(124, ey + 42, 176, ey - 46, 8, bg);
        s.draw_thick_line(298, ey + 42, 350, ey - 46, 14, bg);
        s.draw_thick_line(334, ey + 42, 386, ey - 46, 8, bg);
        // Cool asymmetric smirk
        s.draw_thick_line(mx - 36, my + 8, mx + 26, my + 2, 10, fg);
        s.draw_thick_line(mx + 26, my + 2, mx + 48, my - 14, 10, fg);
        break;
    }

    case Expression::Sleepy: {
        // Heavy half-closed droopy eyes + Z z z floating up-right
        s.fill_rounded_rect(lx - 62, ey - 10, 124, 62, 26, fg);
        s.fill_rounded_rect(rx - 62, ey - 10, 124, 62, 26, fg);
        // Heavy horizontal eyelid bar across top
        s.fill_rect(lx - 72, ey - 24, 144, 24, bg);
        s.fill_rect(rx - 72, ey - 24, 144, 24, bg);
        s.fill_rounded_rect(lx - 68, ey - 14, 136, 14, 7, fg);
        s.fill_rounded_rect(rx - 68, ey - 14, 136, 14, 7, fg);
        // Small sleepy oval yawn
        s.draw_circle_ring(mx, my + 6, 18, 7, fg);
        // Floating Z z z
        s.draw_text(294, 152, "z", 3, fg);
        s.draw_text(334, 122, "Z", 4, fg);
        s.draw_text(384, 92, "Z", 5, fg);
        break;
    }

    case Expression::Angry: {
        // Fierce > _ < chevron eyes + comic anger cross mark + zigzag mouth
        s.draw_thick_line(lx - 52, ey - 48, lx + 46, ey, 20, fg);
        s.draw_thick_line(lx + 46, ey, lx - 52, ey + 48, 20, fg);
        s.draw_thick_line(rx + 52, ey - 48, rx - 46, ey, 20, fg);
        s.draw_thick_line(rx - 46, ey, rx + 52, ey + 48, 20, fg);
        // Stylized comic anger mark at top-right forehead
        const int ax = 382, ay = 136;
        s.draw_thick_line(ax - 22, ay - 6, ax - 8, ay - 6, 7, fg);
        s.draw_thick_line(ax - 8, ay - 6, ax - 8, ay - 22, 7, fg);
        s.draw_thick_line(ax + 22, ay - 6, ax + 8, ay - 6, 7, fg);
        s.draw_thick_line(ax + 8, ay - 6, ax + 8, ay - 22, 7, fg);
        s.draw_thick_line(ax - 22, ay + 8, ax - 8, ay + 8, 7, fg);
        s.draw_thick_line(ax - 8, ay + 8, ax - 8, ay + 22, 7, fg);
        s.draw_thick_line(ax + 22, ay + 8, ax + 8, ay + 8, 7, fg);
        s.draw_thick_line(ax + 8, ay + 8, ax + 8, ay + 22, 7, fg);
        // Zigzag grumble mouth
        s.draw_thick_line(mx - 54, my + 8, mx - 27, my - 10, 9, fg);
        s.draw_thick_line(mx - 27, my - 10, mx, my + 8, 9, fg);
        s.draw_thick_line(mx, my + 8, mx + 27, my - 10, 9, fg);
        s.draw_thick_line(mx + 27, my - 10, mx + 54, my + 8, 9, fg);
        break;
    }

    default:
        break;
    }
}
}  // namespace

const char *expression_name(Expression expr)
{
    switch (expr) {
    case Expression::Neutral:   return "IDLE";
    case Expression::Happy:     return "HAPPY";
    case Expression::Love:      return "LOVE";
    case Expression::Wink:      return "WINK";
    case Expression::Focused:   return "TURBO";
    case Expression::LookLeft:  return "LEFT";
    case Expression::LookRight: return "RIGHT";
    case Expression::Surprised: return "WHOA!";
    case Expression::Dizzy:     return "DIZZY";
    case Expression::Party:     return "PARTY";
    case Expression::Cool:      return "COOL";
    case Expression::Sleepy:    return "SLEEP";
    case Expression::Angry:     return "GRUMP";
    default:                    return "MECHA";
    }
}

HeadHit head_hit(bool flipped, int panel_x, int panel_y)
{
    if (panel_x < 0 || panel_x >= kPanelWidth || panel_y < 0 || panel_y >= kPanelHeight) {
        return HeadHit::None;
    }
    const int px = flipped ? panel_y : (kPanelHeight - 1 - panel_y);
    const int py = flipped ? (kPanelWidth - 1 - panel_x) : panel_x;
    for (const auto &btn : kToolbar) {
        if (btn.contains(px, py)) return btn.hit;
    }
    if (kTopLeftHit.contains(px, py))  return kTopLeftHit.hit;
    if (kTopRightHit.contains(px, py)) return kTopRightHit.hit;
    if (kForeheadHit.contains(px, py)) return kForeheadHit.hit;
    if (kEyesHit.contains(px, py))     return kEyesHit.hit;
    if (kChinHit.contains(px, py))     return kChinHit.hit;
    return HeadHit::None;
}

void draw_head_screen(Canvas &canvas, const HeadState &state)
{
    const GrayLevel bg = state.dark_visor ? GrayLevel::Black : GrayLevel::White;
    const GrayLevel fg = state.dark_visor ? GrayLevel::White : GrayLevel::Black;
    PortraitCanvas surface(canvas, state.flipped);
    surface.clear(bg);
    draw_visor_frame(surface, state, fg, bg);
    draw_face(surface, state, fg, bg);
}
