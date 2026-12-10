#include "robot_ui.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "canvas.h"
#include "font.h"

namespace {
constexpr auto Black = GrayLevel::Black;
constexpr auto White = GrayLevel::White;
constexpr int kPanelWidth = 800;
constexpr int kPanelHeight = 480;

struct Tile {
    Hit hit;
    int x, y, w, h;
    const char *label;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Layout {
    Tile rotate;
    Tile stop;
    Tile tabs[3];
    Tile drive[5];
    Tile speeds[3];
    Tile shortcuts[2];
    Tile actions[6];
};

constexpr Layout kLandscape = {
    {Hit::Rotate, 518, 20, 122, 56, "Portrait"},
    {Hit::Stop, 652, 20, 116, 56, "STOP"},
    {
        {Hit::Remote, 32, 96, 236, 46, "Remote"},
        {Hit::Actions, 282, 96, 236, 46, "Actions"},
        {Hit::Voice, 532, 96, 236, 46, "Voice"},
    },
    {
        {Hit::Up, 152, 158, 104, 78, ""},
        {Hit::Left, 38, 245, 104, 78, ""},
        {Hit::Stop, 152, 245, 104, 78, "STOP"},
        {Hit::Right, 266, 245, 104, 78, ""},
        {Hit::Down, 152, 332, 104, 78, ""},
    },
    {
        {Hit::Low, 422, 192, 108, 62, "Low"},
        {Hit::Medium, 540, 192, 108, 62, "Med"},
        {Hit::High, 658, 192, 110, 62, "High"},
    },
    {
        {Hit::Wave, 422, 310, 166, 100, "Wave"},
        {Hit::Home, 600, 310, 168, 100, "Home"},
    },
    {
        {Hit::Wave, 32, 158, 236, 122, "Wave"},
        {Hit::Dance, 282, 158, 236, 122, "Dance"},
        {Hit::Spin, 532, 158, 236, 122, "Spin"},
        {Hit::Greet, 32, 292, 236, 122, "Greeting"},
        {Hit::Handshake, 282, 292, 236, 122, "Handshake"},
        {Hit::Home, 532, 292, 236, 122, "Home"},
    },
};

constexpr Layout kPortrait = {
    {Hit::Rotate, 204, 20, 130, 54, "Landscape"},
    {Hit::Stop, 344, 20, 112, 54, "STOP"},
    {
        {Hit::Remote, 24, 118, 136, 48, "Remote"},
        {Hit::Actions, 172, 118, 136, 48, "Actions"},
        {Hit::Voice, 320, 118, 136, 48, "Voice"},
    },
    {
        {Hit::Up, 174, 186, 132, 88, ""},
        {Hit::Left, 28, 288, 132, 88, ""},
        {Hit::Stop, 174, 288, 132, 88, "STOP"},
        {Hit::Right, 320, 288, 132, 88, ""},
        {Hit::Down, 174, 390, 132, 88, ""},
    },
    {
        {Hit::Low, 24, 520, 136, 62, "Low"},
        {Hit::Medium, 172, 520, 136, 62, "Med"},
        {Hit::High, 320, 520, 136, 62, "High"},
    },
    {
        {Hit::Wave, 24, 626, 210, 92, "Wave"},
        {Hit::Home, 246, 626, 210, 92, "Home"},
    },
    {
        {Hit::Wave, 24, 186, 210, 162, "Wave"},
        {Hit::Dance, 246, 186, 210, 162, "Dance"},
        {Hit::Spin, 24, 364, 210, 162, "Spin"},
        {Hit::Greet, 246, 364, 210, 162, "Greeting"},
        {Hit::Handshake, 24, 542, 210, 162, "Handshake"},
        {Hit::Home, 246, 542, 210, 162, "Home"},
    },
};

const Layout &layout_for(Orientation orientation)
{
    return orientation == Orientation::Portrait ? kPortrait : kLandscape;
}

// Paired UI-boundary transform between portrait logical coordinates (480x800)
// and the hardware landscape framebuffer/touch coordinates (800x480):
//   Draw  (px, py) -> (lx = py, ly = 479 - px)
//   Touch (lx, ly) -> (px = 479 - ly, py = lx)
class Surface {
public:
    Surface(Canvas &canvas, Orientation orientation) : canvas_(canvas), portrait_(orientation == Orientation::Portrait) {}

    void clear(GrayLevel color = White) { canvas_.clear(color); }

    void draw_line(int x0, int y0, int x1, int y1, GrayLevel color = Black)
    {
        if (!portrait_) {
            canvas_.draw_line(x0, y0, x1, y1, color);
        } else {
            canvas_.draw_line(y0, kPanelHeight - 1 - x0, y1, kPanelHeight - 1 - x1, color);
        }
    }

    void draw_rect(int x, int y, int w, int h, GrayLevel color = Black)
    {
        if (w <= 0 || h <= 0) return;
        if (!portrait_) {
            canvas_.draw_rect(x, y, w, h, color);
        } else {
            canvas_.draw_rect(y, kPanelHeight - x - w, h, w, color);
        }
    }

    void fill_rect(int x, int y, int w, int h, GrayLevel color)
    {
        if (w <= 0 || h <= 0) return;
        if (!portrait_) {
            canvas_.fill_rect(x, y, w, h, color);
        } else {
            canvas_.fill_rect(y, kPanelHeight - x - w, h, w, color);
        }
    }

    void draw_text(int x, int y, const char *text, uint8_t scale = 1, GrayLevel color = Black)
    {
        if (text == nullptr || scale == 0) return;
        if (!portrait_) {
            canvas_.draw_text(x, y, text, scale, color);
            return;
        }
        int cursor_x = x;
        for (const char *character = text; *character != '\0'; ++character) {
            const FontGlyph &glyph = font_get_glyph(*character);
            for (uint8_t column = 0; column < kFontWidth; ++column) {
                for (uint8_t row = 0; row < kFontHeight; ++row) {
                    if ((glyph.columns[column] & (1U << row)) != 0U) {
                        fill_rect(cursor_x + column * scale, y + row * scale, scale, scale, color);
                    }
                }
            }
            cursor_x += (kFontWidth + kFontSpacing) * scale;
        }
    }

private:
    Canvas &canvas_;
    bool portrait_;
};

template <size_t N>
Hit hit_tile(const Tile (&tiles)[N], int x, int y)
{
    for (const auto &tile : tiles) if (tile.contains(x, y)) return tile.hit;
    return Hit::None;
}

int text_width(const char *text, int size)
{
    const int length = static_cast<int>(std::strlen(text));
    return length > 0 ? (length * (kFontWidth + kFontSpacing) - kFontSpacing) * size : 0;
}

void center_text(Surface &s, const Tile &t, int y, const char *text, int size, GrayLevel color = Black)
{
    s.draw_text(t.x + (t.w - text_width(text, size)) / 2, y, text, static_cast<uint8_t>(size), color);
}

void button(Surface &s, const Tile &tile, bool filled = false, int size = 3)
{
    if (filled) s.fill_rect(tile.x, tile.y, tile.w, tile.h, Black);
    else s.draw_rect(tile.x, tile.y, tile.w, tile.h);
    center_text(s, tile, tile.y + (tile.h - kFontHeight * size) / 2, tile.label, size, filled ? White : Black);
}

void line(Surface &s, int x, int y, int dx, int dy)
{
    s.draw_line(x, y, x + dx, y + dy);
    s.draw_line(x + 1, y, x + dx + 1, y + dy);
    s.draw_line(x, y + 1, x + dx, y + dy + 1);
}

void arrow(Surface &s, const Tile &tile)
{
    s.draw_rect(tile.x, tile.y, tile.w, tile.h);
    const int x = tile.x + tile.w / 2;
    const int y = tile.y + tile.h / 2;
    const int dx = tile.hit == Hit::Left ? -1 : tile.hit == Hit::Right ? 1 : 0;
    const int dy = tile.hit == Hit::Up ? -1 : tile.hit == Hit::Down ? 1 : 0;
    line(s, x - 17 * dx, y - 17 * dy, 34 * dx, 34 * dy);
    for (int sign : {-1, 1}) {
        line(s, x + 17 * dx, y + 17 * dy, -13 * dx + sign * 13 * dy, -13 * dy + sign * 13 * dx);
    }
}

void icon(Surface &s, int x, int y, Hit action)
{
    switch (action) {
    case Hit::Home:
        line(s, x - 19, y - 4, 19, -15); line(s, x, y - 19, 19, 15);
        s.draw_rect(x - 13, y - 3, 27, 22); s.draw_rect(x - 4, y + 5, 9, 14); break;
    case Hit::Dance:
        line(s, x - 7, y + 14, 0, -31); line(s, x - 7, y - 17, 24, -6);
        line(s, x + 17, y - 23, 0, 31); s.fill_rect(x - 18, y + 10, 13, 8, Black);
        s.fill_rect(x + 6, y + 4, 13, 8, Black); break;
    case Hit::Spin:
        line(s, x - 15, y + 14, -5, -13); line(s, x - 20, y + 1, 8, -16);
        line(s, x - 12, y - 15, 24, 0); line(s, x + 12, y - 15, 8, 13);
        line(s, x + 20, y - 2, -12, 0); line(s, x + 20, y - 2, 0, -12);
        line(s, x + 15, y + 10, -11, 7); break;
    case Hit::Handshake:
        line(s, x - 24, y - 1, 14, -14); line(s, x - 10, y - 15, 12, 7);
        line(s, x - 24, y - 1, 21, 16); line(s, x - 3, y + 15, 14, -4);
        line(s, x + 11, y + 11, 14, -13); line(s, x + 25, y - 2, -15, -13);
        line(s, x + 10, y - 15, -17, 12); line(s, x - 7, y - 3, 16, 11); break;
    default:
        s.draw_rect(x - 10, y - 4, 22, 24);
        line(s, x - 10, y - 2, -10, -10); line(s, x - 20, y - 12, 4, -4);
        for (int offset = -10; offset <= 10; offset += 7) line(s, x + offset, y - 4, 0, -14);
        if (action == Hit::Greet) {
            line(s, x + 18, y - 8, 7, -2); line(s, x + 14, y - 17, 7, -5);
        }
        break;
    }
}

void card(Surface &s, const Tile &tile)
{
    s.draw_rect(tile.x, tile.y, tile.w, tile.h);
    icon(s, tile.x + tile.w / 2, tile.y + (tile.h - 30) / 2, tile.hit);
    center_text(s, tile, tile.y + tile.h - 34, tile.label, 3);
}

void draw_battery(Surface &s, int x, int y, int percent)
{
    char battery[12] = "--";
    if (percent >= 0) std::snprintf(battery, sizeof(battery), "%d%%", percent);
    s.draw_rect(x, y + 1, 20, 12);
    s.fill_rect(x + 20, y + 4, 2, 6, Black);
    if (percent > 0) s.fill_rect(x + 3, y + 4, (percent * 14 + 99) / 100, 6, Black);
    s.draw_text(x + 29, y, battery, 2);
}

void draw_link(Surface &s, int x, int y, const char *link)
{
    s.draw_rect(x, y, 13, 13);
    if (std::strcmp(link, "Connected") == 0) s.fill_rect(x + 3, y + 3, 7, 7, Black);
    s.draw_text(x + 22, y, link, 2);
}

void draw_microphone(Surface &s, int box_x, int box_y)
{
    s.draw_rect(box_x, box_y, 180, 160);
    s.fill_rect(box_x + 77, box_y + 24, 26, 57, Black);
    line(s, box_x + 64, box_y + 52, 0, 25);
    line(s, box_x + 115, box_y + 52, 0, 25);
    line(s, box_x + 64, box_y + 77, 12, 15);
    line(s, box_x + 115, box_y + 77, -12, 15);
    line(s, box_x + 76, box_y + 92, 27, 0);
    line(s, box_x + 89, box_y + 92, 0, 19);
    line(s, box_x + 70, box_y + 111, 38, 0);
}
} // namespace

Hit robot_hit(Page page, Orientation orientation, int x, int y)
{
    if (x < 0 || x >= kPanelWidth || y < 0 || y >= kPanelHeight) return Hit::None;
    const int lx = orientation == Orientation::Portrait ? (kPanelHeight - 1 - y) : x;
    const int ly = orientation == Orientation::Portrait ? x : y;
    const Layout &layout = layout_for(orientation);
    if (layout.stop.contains(lx, ly)) return Hit::Stop;
    if (layout.rotate.contains(lx, ly)) return Hit::Rotate;
    if (const Hit tab = hit_tile(layout.tabs, lx, ly); tab != Hit::None) return tab;
    if (page == Page::Actions) return hit_tile(layout.actions, lx, ly);
    if (page == Page::Voice) return Hit::None;
    if (const Hit direction = hit_tile(layout.drive, lx, ly); direction != Hit::None) return direction;
    if (const Hit speed = hit_tile(layout.speeds, lx, ly); speed != Hit::None) return speed;
    return hit_tile(layout.shortcuts, lx, ly);
}

void draw_robot_screen(Canvas &c, const Screen &screen)
{
    const bool portrait = screen.orientation == Orientation::Portrait;
    const Layout &layout = layout_for(screen.orientation);
    Surface s(c, screen.orientation);
    s.clear();

    if (screen.power_off) {
        const int w = portrait ? 480 : 800;
        const int h = portrait ? 800 : 480;
        const int margin = portrait ? 28 : 48;
        s.draw_rect(margin, margin, w - margin * 2, h - margin * 2);
        const char *title = "POWER OFF";
        const int title_scale = portrait ? 5 : 6;
        s.draw_text((w - text_width(title, title_scale)) / 2, h / 2 - 74, title, static_cast<uint8_t>(title_scale));
        const char *sub = "ROBOT KIT CONTROLLER";
        s.draw_text((w - text_width(sub, 2)) / 2, h / 2 - 12, sub, 2);
        s.draw_line(margin + 36, h / 2 + 22, w - margin - 36, h / 2 + 22);
        const char *hint = "Press side AI key to wake";
        s.draw_text((w - text_width(hint, 2)) / 2, h / 2 + 44, hint, 2);
        if (screen.status && screen.status[0] != '\0') {
            s.draw_text((w - text_width(screen.status, 2)) / 2, h / 2 + 78, screen.status, 2);
        }
        draw_battery(s, w - margin - 108, margin + 18, screen.battery);
        return;
    }

    if (!portrait) {
        s.draw_text(32, 22, "ROBOT KIT", 4);
        s.draw_text(34, 58, "STICKY CONTROLLER", 2);
        draw_link(s, 268, 25, screen.link);
        draw_battery(s, 268, 54, screen.battery);
    } else {
        s.draw_text(24, 24, "ROBOT KIT", 3);
        s.draw_text(24, 54, "CONTROLLER", 2);
        draw_link(s, 24, 88, screen.link);
        draw_battery(s, 358, 88, screen.battery);
    }

    button(s, layout.rotate, false, 2);
    button(s, layout.stop, true, 3);
    for (int i = 0; i < 3; ++i) button(s, layout.tabs[i], i == static_cast<int>(screen.page), 3);

    if (screen.page == Page::Actions) {
        for (const auto &tile : layout.actions) card(s, tile);
    } else if (screen.page == Page::Remote) {
        for (const auto &tile : layout.drive) {
            if (tile.hit == Hit::Stop) button(s, tile, true, 3);
            else arrow(s, tile);
        }
        if (!portrait) {
            s.draw_text(422, 165, "DRIVE SPEED", 2);
            s.draw_text(422, 283, "QUICK ACTIONS", 2);
        } else {
            s.draw_text(24, 496, "DRIVE SPEED", 2);
            s.draw_text(24, 602, "QUICK ACTIONS", 2);
        }
        for (int i = 0; i < 3; ++i) button(s, layout.speeds[i], i == screen.speed, 3);
        for (const auto &tile : layout.shortcuts) card(s, tile);
    } else if (!portrait) {
        s.draw_rect(32, 158, 736, 256);
        draw_microphone(s, 62, 205);
        s.draw_text(291, 199, screen.voice, 4);
        s.draw_text(291, 250, "Hold the side AI key to speak.", 2);
        s.draw_text(291, 276, "Release to send a command.", 2);
        s.draw_line(291, 310, 735, 310);
        s.draw_text(291, 335, "Qian jin   Hui shou   Ting zhi", 2);
        s.draw_text(291, 365, "Forward    Wave       Stop", 2);
    } else {
        s.draw_rect(24, 186, 432, 524);
        draw_microphone(s, 150, 216);
        const int voice_size = std::strlen(screen.voice) > 12 ? 3 : 4;
        const int voice_x = 24 + (432 - text_width(screen.voice, voice_size)) / 2;
        s.draw_text(voice_x, 404, screen.voice, static_cast<uint8_t>(voice_size));
        s.draw_text(48, 466, "Hold side AI key to speak.", 2);
        s.draw_text(48, 496, "Release to send a command.", 2);
        s.draw_line(48, 536, 431, 536);
        s.draw_text(56, 562, "Qian jin", 2);
        s.draw_text(248, 562, "Forward", 2);
        s.draw_text(56, 594, "Hui shou", 2);
        s.draw_text(248, 594, "Wave", 2);
        s.draw_text(56, 626, "Ting zhi", 2);
        s.draw_text(248, 626, "Stop", 2);
        s.draw_text(56, 658, "Fu wei", 2);
        s.draw_text(248, 658, "Home", 2);
    }

    if (!portrait) {
        s.draw_line(32, 434, 767, 434);
        s.draw_text(32, 451, "ROBOT", 2);
        s.draw_text(125, 449, screen.status, 3);
    } else {
        s.draw_line(24, 736, 455, 736);
        s.draw_text(24, 758, "ROBOT", 2);
        s.draw_text(106, 755, screen.status, 3);
    }
}
