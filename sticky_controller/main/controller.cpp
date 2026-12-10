#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "board.h"
#include "controller_input.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "link.h"
#include "nvs_flash.h"
#include "robot_protocol.h"
#include "robot_ui.h"
#include "sticky_battery.h"
#include "sticky_buttons.h"
#include "sticky_buzzer.h"
#include "sticky_display.h"
#include "sticky_sht40.h"
#include "sticky_touch.h"
#include "voice.h"

namespace {
constexpr char Tag[] = "sticky_robot";
enum class EventType { Hit, Page, Ptt, Recognizing, Recognized, Reply };
struct Event {
    EventType type;
    int value;
    uint32_t generation;
    uint32_t token = 0;
    char reply[ROBOT_FRAME_SIZE]{};
};

constexpr uint32_t pack_view(Page page, Orientation orientation)
{
    return (static_cast<uint32_t>(orientation) << 8) | static_cast<uint32_t>(page);
}

constexpr Page unpack_page(uint32_t view)
{
    return static_cast<Page>(view & 0xFFU);
}

constexpr Orientation unpack_orientation(uint32_t view)
{
    return static_cast<Orientation>((view >> 8) & 0xFFU);
}

const char *hit_name(Hit hit)
{
    switch (hit) {
    case Hit::None: return "None";
    case Hit::Remote: return "Remote";
    case Hit::Actions: return "Actions";
    case Hit::Voice: return "Voice";
    case Hit::Rotate: return "Rotate";
    case Hit::Stop: return "Stop";
    case Hit::Up: return "Up";
    case Hit::Down: return "Down";
    case Hit::Left: return "Left";
    case Hit::Right: return "Right";
    case Hit::Low: return "Low";
    case Hit::Medium: return "Medium";
    case Hit::High: return "High";
    case Hit::Wave: return "Wave";
    case Hit::Dance: return "Dance";
    case Hit::Spin: return "Spin";
    case Hit::Greet: return "Greeting";
    case Hit::Handshake: return "Handshake";
    case Hit::Home: return "Home";
    default: return "?";
    }
}

QueueHandle_t events, screens;
std::atomic<uint32_t> visible_view{pack_view(Page::Remote, Orientation::Landscape)};
std::atomic<uint32_t> published_view{pack_view(Page::Remote, Orientation::Landscape)};
std::atomic<bool> screen_ready{false};
std::atomic<bool> touch_active{false};
std::atomic<bool> power_off_requested{false};
std::atomic<bool> power_off_drawn{false};
std::atomic<LinkState> current_link{LinkState::Searching};
std::atomic<uint32_t> generation{1};
std::atomic<TickType_t> touch_updated{0};
std::atomic<Hit> pressed_direction{Hit::None};
uint32_t applied_generation = 1;
uint32_t voice_token = 0;
bool listening, pending_voice, speaking_action, voice_ready;
bool pending_orientation_toggle;
bool drive_acknowledged;
LinkState link = LinkState::Searching;
Screen screen;
uint16_t sequence, pending_sequence;
enum class Motion { Idle, Drive, Action, Stop } motion = Motion::Idle;
TickType_t expires, next_heartbeat;
Hit direction;
int left, right;

bool reached(TickType_t now, TickType_t deadline)
{
    return static_cast<int32_t>(now - deadline) >= 0;
}

void request_stop()
{
    pressed_direction.store(Hit::None);
    generation.fetch_add(1);
    voice_cancel();
}

void post(const Event &event)
{
    if (xQueueSend(events, &event, 0) != pdTRUE) request_stop();
}

void publish()
{
    static Screen previous;
    static bool published;
    if (published && previous.page == screen.page && previous.orientation == screen.orientation &&
        previous.power_off == screen.power_off && previous.speed == screen.speed &&
        previous.link == screen.link && previous.status == screen.status && previous.voice == screen.voice) return;
    published = true;
    previous = screen;
    published_view.store(pack_view(screen.page, screen.orientation));
    xQueueOverwrite(screens, &screen);
}

void render(void *)
{
    Canvas *canvas = sticky_display_canvas();
    Screen requested, last;
    bool first = true;
    bool has_request = false;
    const bool gauge_available = sticky_battery_init(board_sensor_i2c_bus()) == ESP_OK;
    int battery = -1;
    TickType_t battery_due = xTaskGetTickCount();
    for (;;) {
        if (xQueueReceive(screens, &requested, pdMS_TO_TICKS(15000)) == pdTRUE) has_request = true;
        if (!has_request) continue;
        const TickType_t now = xTaskGetTickCount();
        if (gauge_available && reached(now, battery_due)) {
            BatteryReading reading;
            battery = sticky_battery_read(reading) == ESP_OK ? reading.percent : -1;
            battery_due = now + pdMS_TO_TICKS(15000);
        }
        requested.battery = battery;
        const bool full = first || requested.power_off || last.page != requested.page ||
            last.orientation != requested.orientation;
        if (!full && last.battery == battery && last.speed == requested.speed &&
            last.link == requested.link && last.status == requested.status &&
            (requested.page != Page::Voice || last.voice == requested.voice)) continue;
        draw_robot_screen(*canvas, requested);
        const auto error = full ? sticky_display_refresh_monochrome() : sticky_display_refresh_partial();
        if (requested.power_off) {
            sticky_display_sleep();
            power_off_drawn.store(true);
            for (;;) vTaskDelay(portMAX_DELAY);
        }
        if (error == ESP_OK) {
            first = false;
            last = requested;
            visible_view.store(pack_view(requested.page, requested.orientation));
            screen_ready.store(true);
            if (full) {
                ESP_LOGI(Tag, "Visible view: page=%d orientation=%s",
                         static_cast<int>(requested.page),
                         requested.orientation == Orientation::Portrait ? "portrait" : "landscape");
            }
        } else {
            first = true;
            screen_ready.store(false);
            ESP_LOGW(Tag, "Display refresh: %s", esp_err_to_name(error));
        }
    }
}

uint16_t new_sequence()
{
    if (++sequence == 0) ++sequence;
    return sequence;
}

void send_stop()
{
    listening = pending_voice = speaking_action = false;
    if (link != LinkState::Connected) {
        motion = Motion::Idle;
        return;
    }
    pending_sequence = new_sequence();
    char frame[ROBOT_FRAME_SIZE];
    std::snprintf(frame, sizeof(frame), "S|%u", pending_sequence);
    motion = Motion::Stop;
    expires = xTaskGetTickCount() + pdMS_TO_TICKS(400);
    screen.status = "Stopping";
    screen.voice = voice_ready ? "Ready" : "Voice unavailable";
    if (!link_send(frame)) link_drop();
}

bool send_drive()
{
    char frame[ROBOT_FRAME_SIZE];
    std::snprintf(frame, sizeof(frame), "D|%u|%d|%d", pending_sequence, left, right);
    if (link_send(frame)) return true;
    link_drop();
    return false;
}

void drive(Hit hit)
{
    if (link != LinkState::Connected || motion != Motion::Idle ||
        pressed_direction.load() != hit) return;
    voice_cancel();
    listening = pending_voice = false;
    screen.voice = voice_ready ? "Ready" : "Voice unavailable";
    constexpr int straight_speeds[] = {70, 80, ROBOT_DRIVE_LIMIT};
    constexpr int turn_speeds[] = {68, 75, 82};
    const bool turning = hit == Hit::Left || hit == Hit::Right;
    const int speed = (turning ? turn_speeds : straight_speeds)[screen.speed];
    left = hit == Hit::Up || hit == Hit::Right ? speed : -speed;
    right = hit == Hit::Up || hit == Hit::Left ? speed : -speed;
    pending_sequence = new_sequence();
    direction = hit;
    const auto now = xTaskGetTickCount();
    motion = Motion::Drive;
    drive_acknowledged = false;
    screen.status = "Sending";
    expires = now + pdMS_TO_TICKS(350);
    next_heartbeat = now + pdMS_TO_TICKS(ROBOT_HEARTBEAT_MS);
    ESP_LOGI(Tag, "Drive %s seq=%u L=%d R=%d tier=%d", hit_name(hit), pending_sequence, left, right, screen.speed);
    send_drive();
}

void action(robot_action_t id, bool from_voice)
{
    if (link != LinkState::Connected || motion != Motion::Idle) return;
    if (!from_voice) {
        voice_cancel();
        listening = pending_voice = false;
        screen.voice = voice_ready ? "Ready" : "Voice unavailable";
    }
    pending_sequence = new_sequence();
    motion = Motion::Action;
    speaking_action = from_voice;
    screen.status = "Sending";
    if (from_voice) screen.voice = "Sending";
    expires = xTaskGetTickCount() + pdMS_TO_TICKS(robot_action_limit_ms(id) + 1200);
    char frame[ROBOT_FRAME_SIZE];
    std::snprintf(frame, sizeof(frame), "A|%u|%u", pending_sequence, static_cast<unsigned>(id));
    if (!link_send(frame)) link_drop();
}

void select(Page page)
{
    if (page == screen.page) return;
    if (motion == Motion::Drive) request_stop();
    screen.page = page;
}

void request_orientation_toggle()
{
    if (motion == Motion::Drive) request_stop();
    pending_orientation_toggle = true;
}

void on_hit(Hit hit)
{
    switch (hit) {
    case Hit::Up: case Hit::Down: case Hit::Left: case Hit::Right: drive(hit); break;
    case Hit::Remote: select(Page::Remote); break;
    case Hit::Actions: select(Page::Actions); break;
    case Hit::Voice: select(Page::Voice); break;
    case Hit::Rotate: request_orientation_toggle(); break;
    case Hit::Low: case Hit::Medium: case Hit::High:
        screen.speed = static_cast<int>(hit) - static_cast<int>(Hit::Low);
        ESP_LOGI(Tag, "Speed tier -> %d", screen.speed);
        break;
    case Hit::Wave: action(ROBOT_WAVE, false); break;
    case Hit::Dance: action(ROBOT_DANCE, false); break;
    case Hit::Spin: action(ROBOT_SPIN, false); break;
    case Hit::Greet: action(ROBOT_GREETING, false); break;
    case Hit::Handshake: action(ROBOT_HANDSHAKE, false); break;
    case Hit::Home: action(ROBOT_HOME, false); break;
    default: break;
    }
}

void reply(const char *message)
{
    char kind, extra;
    unsigned id, result;
    if (std::sscanf(message, "%c|%u|%u%c", &kind, &id, &result, &extra) == 3 &&
        (kind == 'F' || kind == 'E') && id == pending_sequence && motion != Motion::Idle) {
        ESP_LOGI(Tag, "Robot result %s", message);
        if (motion == Motion::Stop && kind != 'F') {
            link_drop();
            return;
        }
        screen.status = result == ROBOT_DONE ? (motion == Motion::Stop ? "Stopped" : "Completed") :
                        result == ROBOT_TIMED_OUT ? "Timed out" : result == ROBOT_BUSY ? "Robot busy" : "Action failed";
        if (speaking_action) screen.voice = screen.status;
        speaking_action = false;
        motion = Motion::Idle;
    } else if (std::sscanf(message, "%c|%u%c", &kind, &id, &extra) == 2 &&
               kind == 'K' && id == pending_sequence) {
        ESP_LOGI(Tag, "Robot accepted %s", message);
        if (motion == Motion::Drive) {
            drive_acknowledged = true;
            screen.status = "Driving";
        }
        if (motion == Motion::Action) {
            screen.status = "Executing";
            if (speaking_action) screen.voice = "Executing";
        }
    }
}

void handle_link(LinkState next)
{
    link = next;
    sequence = 0;
    motion = Motion::Idle;
    pending_voice = listening = speaking_action = false;
    voice_cancel();
    pressed_direction.store(Hit::None);
    applied_generation = generation.fetch_add(1) + 1;
    switch (link) {
    case LinkState::Searching: screen.link = "Searching"; break;
    case LinkState::Connecting: screen.link = "Connecting"; break;
    case LinkState::Connected: screen.link = "Connected"; break;
    case LinkState::UpdateRobot: screen.link = "Update robot"; break;
    }
    screen.status = link == LinkState::Connected ? "Ready" : "Disconnected";
    screen.voice = link != LinkState::Connected ? "Disconnected" : voice_ready ? "Ready" : "Voice unavailable";
}

void on_event(const Event &event)
{
    switch (event.type) {
    case EventType::Hit: on_hit(static_cast<Hit>(event.value)); break;
    case EventType::Page: select(static_cast<Page>((static_cast<int>(screen.page) + 3 + event.value) % 3)); break;
    case EventType::Ptt:
        if (!event.value) {
            voice_release();
            break;
        }
        select(Page::Voice);
        if (!voice_ready || link != LinkState::Connected || motion == Motion::Drive ||
            motion == Motion::Stop || listening || pending_voice) break;
        if (voice_start(++voice_token)) {
            listening = true;
            screen.voice = "Listening";
        }
        break;
    case EventType::Recognizing:
        if (listening && event.token == voice_token) {
            listening = false;
            pending_voice = true;
            screen.voice = "Recognizing";
        }
        break;
    case EventType::Recognized:
        if (event.token != voice_token || (!listening && !pending_voice)) break;
        listening = pending_voice = false;
        if (event.value == VoiceStop) request_stop();
        else if (event.value > 0 && event.value < ROBOT_ACTION_COUNT) {
            if (motion == Motion::Idle) action(static_cast<robot_action_t>(event.value), true);
            else screen.voice = "Robot busy";
        }
        else screen.voice = "Not recognized";
        break;
    case EventType::Reply: reply(event.reply); break;
    }
}

void control(void *)
{
    publish();
    for (;;) {
        Event event{};
        const bool received = xQueueReceive(events, &event, pdMS_TO_TICKS(15)) == pdTRUE;
        if (power_off_requested.load()) {
            ESP_LOGI(Tag, "Power off requested via DOWN 3s hold");
            if (link == LinkState::Connected) {
                send_stop();
                vTaskDelay(pdMS_TO_TICKS(150));
                link_drop();
            }
            sticky_touch_stop();
            sticky_buzzer_init();
            sticky_buzzer_beep();
            screen.power_off = true;
            screen.status = board_external_power_present() ? "Charging on USB" : "Goodbye";
            publish();
            const TickType_t wait_end = xTaskGetTickCount() + pdMS_TO_TICKS(6000);
            while (!power_off_drawn.load() && !reached(xTaskGetTickCount(), wait_end)) {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            board_power_off();
        }
        if (const auto update = current_link.load(); update != link) handle_link(update);
        if (const auto next = generation.load(); next != applied_generation) {
            applied_generation = next;
            send_stop();
        }
        if (received && event.generation == applied_generation) on_event(event);
        const TickType_t now = xTaskGetTickCount();
        if (motion == Motion::Drive) {
            if (pressed_direction.load() != direction || now - touch_updated.load() > pdMS_TO_TICKS(320) ||
                (!drive_acknowledged && reached(now, expires))) {
                request_stop();
            } else if (reached(now, next_heartbeat)) {
                next_heartbeat = now + pdMS_TO_TICKS(ROBOT_HEARTBEAT_MS);
                send_drive();
            }
        } else if (motion != Motion::Idle && reached(now, expires)) {
            link_drop();
        }
        if (pending_orientation_toggle && !touch_active.load() && motion != Motion::Drive) {
            pending_orientation_toggle = false;
            screen.orientation = screen.orientation == Orientation::Landscape
                ? Orientation::Portrait : Orientation::Landscape;
            ESP_LOGI(Tag, "Orientation -> %s",
                     screen.orientation == Orientation::Portrait ? "portrait" : "landscape");
        }
        publish();
    }
}
} // namespace

void controller_touch(bool down, int x, int y)
{
    if (power_off_requested.load()) return;
    static bool contact;
    const uint32_t current_view = visible_view.load();
    const uint32_t target_view = published_view.load();
    const Page page = unpack_page(current_view);
    const Orientation orientation = unpack_orientation(current_view);
    const Hit hit = robot_hit(page, orientation, x, y);
    if (!down) {
        contact = false;
        touch_active.store(false);
        if (pressed_direction.load() != Hit::None) request_stop();
        return;
    }
    touch_active.store(true);
    if (contact) {
        const Hit held = pressed_direction.load();
        if (held != Hit::None && held != hit) request_stop();
        else touch_updated.store(xTaskGetTickCount());
        return;
    }
    contact = true;
    const bool transitioning = current_view != target_view;
    if (hit == Hit::Stop ||
        (transitioning && robot_hit(unpack_page(target_view), unpack_orientation(target_view), x, y) == Hit::Stop)) {
        ESP_LOGI(Tag, "Touch STOP (%d,%d) view=%d/%s", x, y, static_cast<int>(page),
                 orientation == Orientation::Portrait ? "P" : "L");
        request_stop();
        return;
    }
    if (!screen_ready.load() || transitioning) return;
    ESP_LOGI(Tag, "Touch (%d,%d) view=%d/%s -> %s", x, y, static_cast<int>(page),
             orientation == Orientation::Portrait ? "P" : "L", hit_name(hit));
    if (hit >= Hit::Up && hit <= Hit::Right) {
        touch_updated.store(xTaskGetTickCount());
        pressed_direction.store(hit);
    }
    post({EventType::Hit, static_cast<int>(hit), generation.load()});
}

void controller_page(int delta) { if (!power_off_requested.load()) post({EventType::Page, delta, generation.load()}); }
void controller_ptt(bool down) { if (!power_off_requested.load()) post({EventType::Ptt, down, generation.load()}); }
void controller_power_off()
{
    if (power_off_requested.exchange(true)) return;
    request_stop();
}
void controller_link(LinkState state) { current_link.store(state); }

void controller_recognizing(uint32_t token)
{
    post({EventType::Recognizing, 0, generation.load(), token});
}

void controller_recognized(uint32_t token, int id)
{
    post({EventType::Recognized, id, generation.load(), token});
}

void controller_reply(const char *frame)
{
    Event event{EventType::Reply, 0, generation.load()};
    std::snprintf(event.reply, sizeof(event.reply), "%s", frame);
    post(event);
}

extern "C" void app_main()
{
    ESP_ERROR_CHECK(board_init());
    sticky_sht40_init(board_sensor_i2c_bus());
    ESP_ERROR_CHECK(sticky_display_init());
    events = xQueueCreate(24, sizeof(Event));
    screens = xQueueCreate(1, sizeof(Screen));
    configASSERT(events && screens);
    voice_ready = voice_init();
    screen.status = screen.voice = "Disconnected";
    configASSERT(xTaskCreate(render, "panel", 6144, nullptr, 3, nullptr) == pdPASS);
    configASSERT(xTaskCreate(control, "controls", 4096, nullptr, 7, nullptr) == pdPASS);
    ESP_ERROR_CHECK(sticky_buttons_init());
    ESP_ERROR_CHECK(sticky_touch_init());
    const esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_OK) ESP_ERROR_CHECK(link_init());
    else ESP_LOGE(Tag, "Cannot initialize BLE storage: %s", esp_err_to_name(nvs));
}
