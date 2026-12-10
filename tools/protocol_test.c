#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "arm_action.h"
#include "chassis_action.h"
#include "dance.h"
#include "motor_control.h"
#include "nimble/nimble_port.h"
#include "robot_protocol.h"
#include "sticky_remote.h"

static int64_t now_us;
static bool moving, moving_arm, moving_chassis, dancing, timer_armed;
static esp_err_t arm_result, chassis_result, dance_result;
static int drive_starts;
static char response[32];
static struct ble_npl_callout *timer;

int64_t esp_timer_get_time(void) { return now_us; }
void *nimble_port_get_dflt_eventq(void) { return NULL; }
void ble_npl_callout_init(struct ble_npl_callout *t, void *q, void (*fn)(struct ble_npl_event *), void *arg)
{ t->callback = fn; timer = t; }
int ble_npl_callout_reset(struct ble_npl_callout *t, uint32_t ticks) { timer_armed = true; return 0; }
void ble_npl_callout_stop(struct ble_npl_callout *t) { timer_armed = false; }
esp_err_t motor_control_drive(int left, int right) { moving = left || right; ++drive_starts; return ESP_OK; }
void speed_control_stop(void) { moving = false; }
esp_err_t arm_action_start(arm_action_id_t action) { moving_arm = true; return ESP_OK; }
esp_err_t arm_action_cancel(void) { moving_arm = false; return ESP_OK; }
bool arm_action_is_active(void) { return moving_arm; }
esp_err_t arm_action_last_result(void) { return arm_result; }
esp_err_t chassis_action_start(chassis_action_id_t action) { moving_chassis = true; return ESP_OK; }
esp_err_t chassis_action_cancel(void) { moving_chassis = false; return ESP_OK; }
bool chassis_action_is_active(void) { return moving_chassis; }
esp_err_t chassis_action_last_result(void) { return chassis_result; }
esp_err_t dance_start_believer(void) { dancing = true; return ESP_OK; }
esp_err_t dance_hold(void) { dancing = false; return ESP_OK; }
bool dance_is_active(void) { return dancing; }
esp_err_t dance_last_result(void) { return dance_result; }

static void report(const char *frame) { snprintf(response, sizeof(response), "%s", frame); }
static void check(const char *request, const char *expected)
{
    assert(sticky_remote_write(request));
    assert(!strcmp(response, expected));
}
static void advance(int ms)
{
    now_us += ms * 1000LL;
    if (timer_armed) {
        timer_armed = false;
        timer->callback(NULL);
    }
}

int main(void)
{
    char frame[32];
    sticky_remote_init(report);
    assert(!sticky_remote_write("drive 45 45"));
    assert(!sticky_remote_write("D|1|70|70"));
    check("RV1", "V|1");
    check("drive 45 45", "E|0|5");
    snprintf(frame, sizeof(frame), "D|1|%d|70", ROBOT_DRIVE_LIMIT + 1);
    check(frame, "E|1|5");
    snprintf(frame, sizeof(frame), "D|1|-70|%d", -(ROBOT_DRIVE_LIMIT + 1));
    check(frame, "E|1|5");
    check("D|1|70|70|extra", "E|1|5");
    snprintf(frame, sizeof(frame), "D|1|%d|%d", ROBOT_DRIVE_LIMIT, ROBOT_DRIVE_LIMIT);
    check(frame, "K|1");
    assert(moving && drive_starts == 1);
    advance(400);
    check(frame, "K|1");
    assert(drive_starts == 1);
    advance(449);
    assert(moving);
    advance(1);
    assert(!moving && !strcmp(response, "F|1|2"));
    check(frame, "E|1|4");
    snprintf(frame, sizeof(frame), "D|2|%d|%d", -ROBOT_DRIVE_LIMIT, ROBOT_DRIVE_LIMIT);
    check(frame, "K|2");
    check("S|3", "F|3|0");
    assert(!moving);
    check(frame, "E|2|4");
    check("A|4|1", "K|4");
    assert(moving_arm);
    advance(25);
    assert(!strcmp(response, "K|4"));
    moving_arm = false;
    advance(25);
    assert(!strcmp(response, "F|4|0"));
    check("A|5|6", "K|5");
    moving_chassis = false;
    chassis_result = ESP_ERR_TIMEOUT;
    advance(25);
    assert(!strcmp(response, "F|5|2"));
    check("A|6|7", "K|6");
    advance(robot_action_limit_ms(ROBOT_DANCE));
    assert(!dancing && !strcmp(response, "F|6|2"));
    check("D|7|70|70", "K|7");
    sticky_remote_disconnect();
    assert(!moving && !timer_armed);
    assert(!sticky_remote_write("D|7|70|70"));
    check("RV1", "V|1");
    check("S|1", "F|1|0");
    puts("PASS: version, legacy routing, range, drive lease, STOP, ACK/completion, action timeout, disconnect");
}
