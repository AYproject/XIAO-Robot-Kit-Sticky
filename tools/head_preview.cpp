#include <array>
#include <cassert>
#include <cstdio>
#include <string>

#include "canvas.h"
#include "head_face.h"

namespace {
constexpr int kPanelWidth = 800;
constexpr int kPanelHeight = 480;

uint8_t pixel_at(const std::array<uint8_t, kPanelWidth * kPanelHeight / 4> &fb, int lx, int ly)
{
    const size_t idx = static_cast<size_t>(ly) * (kPanelWidth / 4) + static_cast<size_t>(lx) / 4;
    const int shift = (3 - (lx & 3)) * 2;
    return static_cast<uint8_t>(((fb[idx] >> shift) & 3) * 85);
}

bool write_portrait_pgm(const char *path, bool flipped,
                        const std::array<uint8_t, kPanelWidth * kPanelHeight / 4> &fb)
{
    auto *f = std::fopen(path, "wb");
    if (!f) return false;
    std::fprintf(f, "P5\n%d %d\n255\n", kPanelHeight, kPanelWidth);
    for (int py = 0; py < kPanelWidth; ++py) {
        for (int px = 0; px < kPanelHeight; ++px) {
            const int lx = flipped ? (kPanelWidth - 1 - py) : py;
            const int ly = flipped ? px : (kPanelHeight - 1 - px);
            std::fputc(pixel_at(fb, lx, ly), f);
        }
    }
    return std::fclose(f) == 0;
}

void check_hit(bool flipped, int px, int py, HeadHit expected)
{
    const int lx = flipped ? (kPanelWidth - 1 - py) : py;
    const int ly = flipped ? px : (kPanelHeight - 1 - px);
    assert(head_hit(flipped, lx, ly) == expected);
}

void verify_all_hits()
{
    for (bool flipped : {false, true}) {
        check_hit(flipped, 100, 30, HeadHit::ToggleSound);
        check_hit(flipped, 360, 30, HeadHit::ToggleTheme);
        check_hit(flipped, 240, 120, HeadHit::PetForehead);
        check_hit(flipped, 240, 290, HeadHit::PokeEyes);
        check_hit(flipped, 240, 450, HeadHit::TickleChin);
        check_hit(flipped, 60, 580, HeadHit::Prev);
        check_hit(flipped, 180, 580, HeadHit::ToggleAuto);
        check_hit(flipped, 290, 580, HeadHit::Flip);
        check_hit(flipped, 410, 580, HeadHit::Next);
        check_hit(flipped, 240, 720, HeadHit::None);
    }
}
}  // namespace

int main(int argc, char **argv)
{
    verify_all_hits();
    if (argc != 2) return 2;
    const std::string out_dir = argv[1];
    std::array<uint8_t, kPanelWidth * kPanelHeight / 4> fb{};
    Canvas canvas(kPanelWidth, kPanelHeight, fb.data(), fb.size());

    struct Sample {
        const char *name;
        Expression expr;
        bool dark;
        bool flipped;
    };
    const Sample samples[] = {
        {"head-neutral",   Expression::Neutral,   true,  false},
        {"head-happy",     Expression::Happy,     true,  false},
        {"head-love",      Expression::Love,      true,  false},
        {"head-focused",   Expression::Focused,   true,  false},
        {"head-dizzy",     Expression::Dizzy,     true,  false},
        {"head-party",     Expression::Party,     true,  false},
        {"head-cool",      Expression::Cool,      true,  false},
        {"head-surprised", Expression::Surprised, true,  false},
        {"head-sleepy",    Expression::Sleepy,    true,  false},
        {"head-angry",     Expression::Angry,     true,  false},
        {"head-light",     Expression::Happy,     false, true},
    };
    for (const auto &item : samples) {
        HeadState st{};
        st.expression = item.expr;
        st.dark_visor = item.dark;
        st.flipped = item.flipped;
        st.battery = 88;
        st.temp_c = 26;
        draw_head_screen(canvas, st);
        const std::string path = out_dir + "/" + item.name + ".pgm";
        if (!write_portrait_pgm(path.c_str(), st.flipped, fb)) return 1;
    }
    std::puts("PASS: sticky_head portrait 0/180 hit alignment and 11 face previews");
}
