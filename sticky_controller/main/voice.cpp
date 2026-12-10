#include "voice.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>

#include "controller_input.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "model_path.h"
#include "robot_protocol.h"
#include "sticky_buzzer.h"
#include "sticky_microphone.h"

namespace {
constexpr char Tag[] = "sticky_voice";
constexpr size_t MaxSamples = 16000 * 3;
constexpr size_t TailSamples = 6400;
constexpr size_t MaxChunk = 1024;
constexpr size_t MinimumSamples = 4000;
const struct { int id; const char *phrase; } commands[] = {
    {ROBOT_STEP_FORWARD, "qian jin"}, {ROBOT_STEP_BACKWARD, "hou tui"},
    {ROBOT_STEP_LEFT, "zuo zhuan"}, {ROBOT_STEP_RIGHT, "you zhuan"},
    {VoiceStop, "ting zhi"}, {ROBOT_WAVE, "hui shou"},
    {ROBOT_DANCE, "tiao wu"}, {ROBOT_HOME, "fu wei"},
    {ROBOT_GREETING, "da zhao hu"}, {ROBOT_HANDSHAKE, "wo shou"},
};

TaskHandle_t worker;
std::atomic<uint32_t> active_token{0};
std::atomic<bool> holding{false};
const esp_mn_iface_t *multinet;
model_iface_data_t *model;
int16_t *recording;
size_t chunk;

int recognize(size_t count, uint32_t token)
{
    if (count < MinimumSamples) return 0;
    int64_t sum = 0;
    for (size_t i = 0; i < count; ++i) sum += recording[i];
    const int mean = sum / static_cast<int64_t>(count);
    int64_t energy = 0;
    for (size_t i = 0; i < count; ++i) {
        int sample = static_cast<int>(recording[i]) - mean;
        energy += int64_t(sample) * sample;
        recording[i] = std::clamp(sample, -32768, 32767);
    }
    if (energy < static_cast<int64_t>(count) * 60 * 60) return 0;
    const size_t padded = ((count + TailSamples + chunk - 1) / chunk) * chunk;
    std::fill(recording + count, recording + padded, 0);
    multinet->clean(model);
    for (size_t i = 0; i < padded && active_token.load() == token; i += chunk) {
        const esp_mn_state_t state = multinet->detect(model, recording + i);
        if (state == ESP_MN_STATE_DETECTED) {
            const auto *result = multinet->get_results(model);
            if (result && result->num) {
                const int id = result->command_id[0];
                ESP_LOGI(Tag, "Detected command %d (score %.2f)", id, double(result->prob[0]));
                for (const auto &command : commands) if (command.id == id) return id;
            }
            return 0;
        }
        if (state == ESP_MN_STATE_TIMEOUT) break;
        vTaskDelay(1);
    }
    return 0;
}

void capture(void *)
{
    for (;;) {
        uint32_t token = 0;
        xTaskNotifyWait(0, UINT32_MAX, &token, portMAX_DELAY);
        if (active_token.load() != token) continue;
        sticky_buzzer_beep();
        size_t count = 0;
        if (holding.load() && active_token.load() == token && sticky_microphone_start() == ESP_OK) {
            while (count < MaxSamples && holding.load() && active_token.load() == token) {
                size_t read = 0;
                const auto error = sticky_microphone_read(recording + count, std::min(chunk, MaxSamples - count), read);
                if (error != ESP_OK || read == 0) break;
                count += read;
            }
            sticky_microphone_stop();
        }
        while (holding.load() && active_token.load() == token) vTaskDelay(pdMS_TO_TICKS(20));
        if (active_token.load() != token) continue;
        controller_recognizing(token);
        const int action = recognize(count, token);
        if (active_token.compare_exchange_strong(token, 0)) {
            controller_recognized(token, action);
        }
    }
}
} // namespace

bool voice_init()
{
    if (sticky_microphone_init() != ESP_OK) return false;
    sticky_buzzer_init();
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) return false;
    char *name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_CHINESE);
    if (!name) return false;
    multinet = esp_mn_handle_from_name(name);
    if (!multinet) return false;
    model = multinet->create(name, 4500);
    if (!model) return false;
    chunk = multinet->get_samp_chunksize(model);
    if (chunk == 0 || chunk > MaxChunk || multinet->get_samp_rate(model) != 16000) return false;
    if (esp_mn_commands_alloc(multinet, model) != ESP_OK) return false;
    for (const auto &command : commands) {
        if (esp_mn_commands_add(command.id, command.phrase) != ESP_OK) return false;
    }
    const auto *errors = esp_mn_commands_update();
    if (errors && errors->num) {
        ESP_LOGE(Tag, "MultiNet rejected %d phrases", errors->num);
        return false;
    }
    recording = static_cast<int16_t *>(heap_caps_malloc((MaxSamples + TailSamples + MaxChunk) * sizeof(int16_t),
                                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!recording) return false;
    ESP_LOGI(Tag, "Offline voice available: %s, frame %u, PSRAM free %u", name, unsigned(chunk),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    return xTaskCreatePinnedToCore(capture, "ptt", 8192, nullptr, 4, &worker, 1) == pdPASS;
}

bool voice_start(uint32_t token)
{
    if (!worker || active_token.load()) return false;
    holding.store(true);
    active_token.store(token);
    xTaskNotify(worker, token, eSetValueWithOverwrite);
    return true;
}

void voice_release() { holding.store(false); }

void voice_cancel()
{
    active_token.store(0);
    holding.store(false);
}
