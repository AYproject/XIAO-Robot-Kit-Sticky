#include "sticky_remote.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_timer.h"
#include "nimble/nimble_port.h"

#include "arm_action.h"
#include "chassis_action.h"
#include "dance.h"
#include "motor_control.h"
#include "robot_protocol.h"
#include "speed_control.h"

typedef enum { IDLE, DRIVE, ARM, CHASSIS, DANCE } remote_state_t;

// The GATT callback and callout run on the same NimBLE host queue.
static struct ble_npl_callout watchdog;
static sticky_remote_report_t report;
static bool enabled;
static remote_state_t state;
static bool action_includes_arm;
static uint16_t last_sequence;
static int left_speed, right_speed;
static int64_t deadline;

static void reply(char kind, uint16_t sequence, robot_result_t result)
{
    char frame[ROBOT_FRAME_SIZE];
    if (kind == 'K') {
        snprintf(frame, sizeof(frame), "K|%u", sequence);
    } else {
        snprintf(frame, sizeof(frame), "%c|%u|%u", kind, sequence, (unsigned)result);
    }
    report(frame);
}

static bool stop_motion(void)
{
    state = IDLE;
    ble_npl_callout_stop(&watchdog);
    speed_control_stop();
    const esp_err_t chassis = chassis_action_cancel();
    const esp_err_t dance = dance_hold();
    const esp_err_t arm = arm_action_cancel();
    speed_control_stop();
    return chassis == ESP_OK && dance == ESP_OK && arm == ESP_OK;
}

static bool motion_active(void)
{
    return arm_action_is_active() || chassis_action_is_active() || dance_is_active();
}

static void check_motion(struct ble_npl_event *event)
{
    if (state == IDLE) return;
    if (esp_timer_get_time() >= deadline) {
        stop_motion();
        reply('F', last_sequence, ROBOT_TIMED_OUT);
        return;
    }
    if (state != DRIVE && !motion_active()) {
        esp_err_t result = state == ARM ? arm_action_last_result() :
                           state == CHASSIS ? chassis_action_last_result() : dance_last_result();
        if (result == ESP_OK && action_includes_arm) result = arm_action_last_result();
        state = IDLE;
        reply('F', last_sequence, result == ESP_OK ? ROBOT_DONE :
              result == ESP_ERR_TIMEOUT ? ROBOT_TIMED_OUT : ROBOT_FAILED);
        return;
    }
    if (ble_npl_callout_reset(&watchdog, ble_npl_time_ms_to_ticks32(25)) != 0) {
        stop_motion();
        reply('F', last_sequence, ROBOT_FAILED);
    }
}

static bool number(const char **cursor, long minimum, long maximum, long *value)
{
    const char *start = *cursor;
    const char *digits = *start == '-' && minimum < 0 ? start + 1 : start;
    if (*digits < '0' || *digits > '9') return false;
    char *end;
    long parsed = strtol(start, &end, 10);
    if (parsed < minimum || parsed > maximum || (*end != '|' && *end != '\0')) return false;
    *cursor = end;
    *value = parsed;
    return true;
}

static bool next_number(const char **cursor, long minimum, long maximum, long *value)
{
    if (**cursor != '|') return false;
    ++*cursor;
    return number(cursor, minimum, maximum, value);
}

static esp_err_t start_action(robot_action_t action, remote_state_t *owner)
{
    static const arm_action_id_t arms[] = {
        ARM_ACTION_WAVE_HAND, ARM_ACTION_HANDSHAKE, ARM_ACTION_OPEN_ARMS, ARM_ACTION_CLOSE_ARMS,
    };
    if (action >= ROBOT_WAVE && action <= ROBOT_HOME) {
        *owner = ARM;
        return arm_action_start(arms[action - ROBOT_WAVE]);
    }
    *owner = CHASSIS;
    switch (action) {
    case ROBOT_GREETING: return chassis_action_start(CHASSIS_ACTION_GREETING);
    case ROBOT_SPIN: return chassis_action_start(CHASSIS_ACTION_SPIN_CLOCKWISE);
    case ROBOT_STEP_FORWARD: return chassis_action_start(CHASSIS_ACTION_MOVE_FORWARD);
    case ROBOT_STEP_BACKWARD: return chassis_action_start(CHASSIS_ACTION_MOVE_BACKWARD);
    case ROBOT_STEP_LEFT: return chassis_action_start(CHASSIS_ACTION_TURN_LEFT);
    case ROBOT_STEP_RIGHT: return chassis_action_start(CHASSIS_ACTION_TURN_RIGHT);
    case ROBOT_DANCE:
        *owner = DANCE;
        return dance_start_believer();
    default: return ESP_ERR_INVALID_ARG;
    }
}

void sticky_remote_init(sticky_remote_report_t callback)
{
    report = callback;
    ble_npl_callout_init(&watchdog, nimble_port_get_dflt_eventq(), check_motion, NULL);
}

bool sticky_remote_write(const char *frame)
{
    if (strcmp(frame, ROBOT_HELLO) == 0) {
        if (!enabled) {
            if (!stop_motion()) {
                report("E|0|3");
                return true;
            }
            enabled = true;
        }
        report(ROBOT_VERSION);
        return true;
    }
    if (!enabled) return false;
    if (strcmp(frame, "stop") == 0) {
        const uint16_t cancelled = last_sequence;
        const bool had_motion = state != IDLE;
        const bool stopped = stop_motion();
        if (had_motion) reply('F', cancelled, stopped ? ROBOT_CANCELLED : ROBOT_FAILED);
        report(stopped ? "OK|stop|$" : "ERR|EXEC|$");
        return true;
    }
    const char *field = frame;
    long seq, a = 0, b = 0;
    if (strlen(frame) >= ROBOT_FRAME_SIZE || !strchr("DAS", *field) || !*field || field[1] != '|') {
        reply('E', 0, ROBOT_INVALID);
        return true;
    }
    const char kind = *field;
    field += 2;
    if (!number(&field, 1, UINT16_MAX, &seq)) {
        reply('E', 0, ROBOT_INVALID);
        return true;
    }
    if (kind == 'A' && !next_number(&field, 1, ROBOT_ACTION_COUNT - 1, &a)) {
        reply('E', seq, ROBOT_INVALID);
        return true;
    }
    if (kind == 'D') {
        if (!next_number(&field, -ROBOT_DRIVE_LIMIT, ROBOT_DRIVE_LIMIT, &a) ||
            !next_number(&field, -ROBOT_DRIVE_LIMIT, ROBOT_DRIVE_LIMIT, &b) ||
            (a == 0 && b == 0)) {
            reply('E', seq, ROBOT_INVALID);
            return true;
        }
    }
    if (*field != '\0') {
        reply('E', seq, ROBOT_INVALID);
        return true;
    }
    const uint16_t distance = (uint16_t)(seq - last_sequence);
    if (kind == 'S') {
        const bool stopped = stop_motion();
        if (distance < 32768) last_sequence = seq;
        reply(stopped ? 'F' : 'E', seq, stopped ? ROBOT_DONE : ROBOT_FAILED);
        return true;
    }
    if (state == DRIVE && kind == 'D' && seq == last_sequence && a == left_speed && b == right_speed) {
        if (esp_timer_get_time() < deadline) {
            deadline = esp_timer_get_time() + ROBOT_DRIVE_LEASE_MS * 1000LL;
        }
        return true;
    }
    if (distance == 0 || distance >= 32768 || state != IDLE || motion_active()) {
        reply('E', seq, ROBOT_BUSY);
        return true;
    }
    last_sequence = seq;
    action_includes_arm = kind == 'A' && a == ROBOT_GREETING;
    esp_err_t error;
    int duration_ms;
    if (kind == 'D') {
        speed_control_stop();
        error = motor_control_drive(a, b);
        state = DRIVE;
        left_speed = a;
        right_speed = b;
        duration_ms = ROBOT_DRIVE_LEASE_MS;
    } else {
        error = start_action((robot_action_t)a, &state);
        duration_ms = robot_action_limit_ms((robot_action_t)a);
    }
    if (error != ESP_OK) {
        stop_motion();
        reply('E', seq, ROBOT_FAILED);
        return true;
    }
    deadline = esp_timer_get_time() + duration_ms * 1000LL;
    if (ble_npl_callout_reset(&watchdog, ble_npl_time_ms_to_ticks32(25)) != 0) {
        stop_motion();
        reply('E', seq, ROBOT_FAILED);
        return true;
    }
    reply('K', seq, ROBOT_DONE);
    return true;
}

void sticky_remote_disconnect(void)
{
    if (enabled) stop_motion();
    enabled = false;
    last_sequence = 0;
}
