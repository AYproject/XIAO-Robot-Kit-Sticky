#pragma once

class Canvas;

enum class Page { Remote, Actions, Voice };
enum class Orientation { Landscape, Portrait };
enum class Hit {
    None, Remote, Actions, Voice, Rotate, Stop, Up, Down, Left, Right, Low, Medium, High,
    Wave, Dance, Spin, Greet, Handshake, Home,
};

struct Screen {
    Page page = Page::Remote;
    Orientation orientation = Orientation::Landscape;
    bool power_off = false;
    int battery = -1;
    int speed = 0;
    const char *link = "Searching";
    const char *status = "Ready";
    const char *voice = "Ready";
};

Hit robot_hit(Page page, Orientation orientation, int x, int y);
void draw_robot_screen(Canvas &canvas, const Screen &screen);
