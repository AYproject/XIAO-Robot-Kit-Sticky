#pragma once

#include <cstdint>

class Canvas;

enum class Expression : uint8_t {
    Neutral = 0,
    Happy,
    Love,
    Wink,
    Focused,
    LookLeft,
    LookRight,
    Surprised,
    Dizzy,
    Party,
    Cool,
    Sleepy,
    Angry,
    Count
};

enum class HeadHit : uint8_t {
    None = 0,
    PetForehead,
    PokeEyes,
    TickleChin,
    Prev,
    ToggleAuto,
    Flip,
    Next,
    ToggleSound,
    ToggleTheme,
};

struct HeadState {
    Expression expression = Expression::Neutral;
    bool blinking = false;
    bool dark_visor = true;     // Default: black screen with glowing white eyes (matches mecha look)
    bool flipped = false;       // Portrait 180-deg flip for either cradle insertion direction
    bool auto_mode = true;      // Auto IMU reaction + living idle blinks/glances
    bool muted = false;
    bool power_off = false;     // Static sleeping power-off cover screen
    int8_t gaze_x = 0;          // Subtle idle eye offset (-28..+28)
    int8_t gaze_y = 0;          // Subtle idle eye offset (-12..+12)
    int battery = -1;           // 0..100 or -1
    int temp_c = -100;          // Integer Celsius or -100 if unavailable
    const char *badge = "READY";
};

const char *expression_name(Expression expr);
HeadHit head_hit(bool flipped, int panel_x, int panel_y);
void draw_head_screen(Canvas &canvas, const HeadState &state);
