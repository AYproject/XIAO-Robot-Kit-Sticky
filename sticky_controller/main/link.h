#pragma once

#include "esp_err.h"

enum class LinkState { Searching, Connecting, Connected, UpdateRobot };
esp_err_t link_init();
bool link_send(const char *frame);
void link_drop();
void controller_link(LinkState state);
void controller_reply(const char *frame);
