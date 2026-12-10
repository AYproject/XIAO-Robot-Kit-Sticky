#include <array>
#include <cassert>
#include <cstdio>

#include "canvas.h"
#include "robot_ui.h"

namespace {
constexpr int kPanelWidth = 800;
constexpr int kPanelHeight = 480;

uint8_t pixel_at(const std::array<uint8_t, kPanelWidth * kPanelHeight / 4> &fb, int lx, int ly)
{
    const size_t idx = static_cast<size_t>(ly) * (kPanelWidth / 4) + static_cast<size_t>(lx) / 4;
    const int shift = (3 - (lx & 3)) * 2;
    return static_cast<uint8_t>(((fb[idx] >> shift) & 3) * 85);
}

bool write_pgm(const char *path, Orientation orientation,
               const std::array<uint8_t, kPanelWidth * kPanelHeight / 4> &fb)
{
    auto *output = std::fopen(path, "wb");
    if (!output) return false;
    if (orientation == Orientation::Landscape) {
        std::fprintf(output, "P5\n%d %d\n255\n", kPanelWidth, kPanelHeight);
        for (int y = 0; y < kPanelHeight; ++y) {
            for (int x = 0; x < kPanelWidth; ++x) std::fputc(pixel_at(fb, x, y), output);
        }
    } else {
        std::fprintf(output, "P5\n%d %d\n255\n", kPanelHeight, kPanelWidth);
        // Apply the exact same inverse transform used by draw_robot_screen:
        // Portrait (px, py) is stored at framebuffer (lx = py, ly = 479 - px).
        for (int py = 0; py < kPanelWidth; ++py) {
            for (int px = 0; px < kPanelHeight; ++px) {
                std::fputc(pixel_at(fb, py, kPanelHeight - 1 - px), output);
            }
        }
    }
    return std::fclose(output) == 0;
}

void check_portrait_hit(Page page, int px, int py, Hit expected)
{
    // Inverse of robot_hit portrait transform: panel (lx, ly) = (py, 479 - px).
    const int lx = py;
    const int ly = kPanelHeight - 1 - px;
    assert(robot_hit(page, Orientation::Portrait, lx, ly) == expected);
}

void verify_hits()
{
    // Landscape spot checks: corners, Rotate, STOP, Tabs, D-pad, Speeds, Actions.
    assert(robot_hit(Page::Remote, Orientation::Landscape, 0, 0) == Hit::None);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 799, 479) == Hit::None);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 518, 20) == Hit::Rotate);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 639, 75) == Hit::Rotate);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 652, 20) == Hit::Stop);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 767, 75) == Hit::Stop);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 204, 197) == Hit::Up);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 90, 284) == Hit::Left);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 204, 284) == Hit::Stop);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 318, 284) == Hit::Right);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 204, 371) == Hit::Down);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 476, 223) == Hit::Low);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 594, 223) == Hit::Medium);
    assert(robot_hit(Page::Remote, Orientation::Landscape, 713, 223) == Hit::High);
    assert(robot_hit(Page::Actions, Orientation::Landscape, 150, 219) == Hit::Wave);
    assert(robot_hit(Page::Actions, Orientation::Landscape, 650, 353) == Hit::Home);
    assert(robot_hit(Page::Voice, Orientation::Landscape, 579, 48) == Hit::Rotate);
    assert(robot_hit(Page::Voice, Orientation::Landscape, 710, 48) == Hit::Stop);
    assert(robot_hit(Page::Voice, Orientation::Landscape, 204, 197) == Hit::None);

    // Portrait spot checks via paired (lx = py, ly = 479 - px) transform:
    check_portrait_hit(Page::Remote, 0, 0, Hit::None);
    check_portrait_hit(Page::Remote, 479, 0, Hit::None);
    check_portrait_hit(Page::Remote, 0, 799, Hit::None);
    check_portrait_hit(Page::Remote, 479, 799, Hit::None);
    check_portrait_hit(Page::Remote, 204, 20, Hit::Rotate);
    check_portrait_hit(Page::Remote, 333, 73, Hit::Rotate);
    check_portrait_hit(Page::Remote, 344, 20, Hit::Stop);
    check_portrait_hit(Page::Remote, 455, 73, Hit::Stop);
    check_portrait_hit(Page::Remote, 92, 142, Hit::Remote);
    check_portrait_hit(Page::Remote, 240, 142, Hit::Actions);
    check_portrait_hit(Page::Remote, 388, 142, Hit::Voice);
    check_portrait_hit(Page::Remote, 240, 230, Hit::Up);
    check_portrait_hit(Page::Remote, 94, 332, Hit::Left);
    check_portrait_hit(Page::Remote, 240, 332, Hit::Stop);
    check_portrait_hit(Page::Remote, 386, 332, Hit::Right);
    check_portrait_hit(Page::Remote, 240, 434, Hit::Down);
    check_portrait_hit(Page::Remote, 92, 551, Hit::Low);
    check_portrait_hit(Page::Remote, 240, 551, Hit::Medium);
    check_portrait_hit(Page::Remote, 388, 551, Hit::High);
    check_portrait_hit(Page::Remote, 129, 672, Hit::Wave);
    check_portrait_hit(Page::Remote, 351, 672, Hit::Home);
    check_portrait_hit(Page::Actions, 129, 267, Hit::Wave);
    check_portrait_hit(Page::Actions, 351, 267, Hit::Dance);
    check_portrait_hit(Page::Actions, 129, 445, Hit::Spin);
    check_portrait_hit(Page::Actions, 351, 445, Hit::Greet);
    check_portrait_hit(Page::Actions, 129, 623, Hit::Handshake);
    check_portrait_hit(Page::Actions, 351, 623, Hit::Home);
    check_portrait_hit(Page::Voice, 269, 47, Hit::Rotate);
    check_portrait_hit(Page::Voice, 400, 47, Hit::Stop);
    check_portrait_hit(Page::Voice, 240, 230, Hit::None);
}
} // namespace

int main(int argc, char **argv)
{
    verify_hits();
    if (argc != 4 && argc != 7) return 2;
    std::array<uint8_t, kPanelWidth * kPanelHeight / 4> framebuffer{};
    Canvas canvas(kPanelWidth, kPanelHeight, framebuffer.data(), framebuffer.size());
    const int orientations = argc == 7 ? 2 : 1;
    for (int o = 0; o < orientations; ++o) {
        const Orientation orientation = o == 0 ? Orientation::Landscape : Orientation::Portrait;
        for (int i = 0; i < 3; ++i) {
            Screen screen;
            screen.page = static_cast<Page>(i);
            screen.orientation = orientation;
            screen.battery = 83;
            screen.speed = 0;
            screen.link = "Connected";
            draw_robot_screen(canvas, screen);
            if (!write_pgm(argv[1 + o * 3 + i], orientation, framebuffer)) return 1;
        }
    }
    std::puts("PASS: landscape and portrait hit-alignment and preview export");
}
