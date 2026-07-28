/**
 * @file droid_voice.c
 * @brief One-time WakeNet activation plus persistent MultiNet commands.
 *
 * Flow:
 * 1. Say "Hi ESP" once.
 * 2. The Droid plays a wake sound and lights the ring green.
 * 3. WakeNet is disabled and command mode stays active.
 * 4. High-confidence commands run immediately.
 * 5. Low-confidence commands must be heard three times.
 * 6. The first low-confidence detection turns the ring orange.
 */

#include "droid_voice.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_board_init.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"

#include "droid_audio.h"
#include "droid_led.h"

#define DROID_VOICE_HIGH_CONFIDENCE 0.55f
#define DROID_VOICE_LOW_CONFIDENCE  0.14f
#define DROID_VOICE_CONFIRMATION_COUNT 3
#define DROID_VOICE_CONFIRMATION_TIMEOUT_MS 18000
#define DROID_VOICE_COMMAND_TIMEOUT_MS 6000
#define DROID_VOICE_RESPONSE_DELAY_MS 700
#define DROID_VOICE_TASK_STACK_SIZE (8 * 1024)
#define DROID_VOICE_TASK_PRIORITY 5
#define DROID_VOICE_COMMAND_QUEUE_LENGTH 4

#define DROID_CONFIRM_LED_RED   60
#define DROID_CONFIRM_LED_GREEN 20
#define DROID_CONFIRM_LED_BLUE  0

static const char *TAG = "DROID_VOICE";

static const esp_afe_sr_iface_t *s_afe_handle = NULL;
static esp_afe_sr_data_t *s_afe_data = NULL;
static srmodel_list_t *s_models = NULL;
static QueueHandle_t s_command_queue = NULL;

static volatile bool s_running = false;
static volatile bool s_command_mode_active = false;
static volatile bool s_response_in_progress = false;

static int s_pending_command_id = 0;
static int s_pending_command_count = 0;
static TickType_t s_pending_command_tick = 0;
static bool s_confirmation_led_active = false;

typedef enum {
    DROID_VOICE_COMMAND_WAKE_ACK = 100,
    DROID_VOICE_COMMAND_HI_DROID = 1,
    DROID_VOICE_COMMAND_ATTACK,
    DROID_VOICE_COMMAND_STOP,
    DROID_VOICE_COMMAND_STATUS,
    DROID_VOICE_COMMAND_WHAT_WAS_THAT,
    DROID_VOICE_COMMAND_OH_NO,
    DROID_VOICE_COMMAND_OUCH,
    DROID_VOICE_COMMAND_ROGER_ROGER,
    DROID_VOICE_COMMAND_NO,
    DROID_VOICE_COMMAND_ASTRO_DROID,
    DROID_VOICE_COMMAND_RANDOM
} droid_voice_command_t;

static const char *droid_voice_command_name(int command_id)
{
    switch ((droid_voice_command_t)command_id) {
        case DROID_VOICE_COMMAND_HI_DROID:
            return "HI DROID";
        case DROID_VOICE_COMMAND_ATTACK:
            return "ATTACK";
        case DROID_VOICE_COMMAND_STOP:
            return "STOP";
        case DROID_VOICE_COMMAND_STATUS:
            return "STATUS";
        case DROID_VOICE_COMMAND_WHAT_WAS_THAT:
            return "WHAT WAS THAT";
        case DROID_VOICE_COMMAND_OH_NO:
            return "OH NO";
        case DROID_VOICE_COMMAND_OUCH:
            return "OUCH";
        case DROID_VOICE_COMMAND_ROGER_ROGER:
            return "ROGER ROGER";
        case DROID_VOICE_COMMAND_NO:
            return "NO";
        case DROID_VOICE_COMMAND_ASTRO_DROID:
            return "ASTRO DROID";
        case DROID_VOICE_COMMAND_RANDOM:
            return "RANDOM SOUND";
        case DROID_VOICE_COMMAND_WAKE_ACK:
            return "WAKE ACK";
        default:
            return "UNKNOWN";
    }
}

static bool droid_voice_is_valid_command(int command_id)
{
    return command_id >= DROID_VOICE_COMMAND_HI_DROID &&
           command_id <= DROID_VOICE_COMMAND_RANDOM;
}

static void droid_voice_confirmation_led_on(void)
{
    const esp_err_t result = droid_led_set_color(
        DROID_CONFIRM_LED_RED,
        DROID_CONFIRM_LED_GREEN,
        DROID_CONFIRM_LED_BLUE
    );

    if (result != ESP_OK) {
        ESP_LOGW(TAG, "Failed to turn orange LED on: %s", esp_err_to_name(result));
        return;
    }

    s_confirmation_led_active = true;
    ESP_LOGI(TAG, "Orange LED active: repeat the same command");
}

static void droid_voice_confirmation_led_off(void)
{
    if (!s_confirmation_led_active) {
        return;
    }

    const esp_err_t result = droid_led_off();

    if (result != ESP_OK) {
        ESP_LOGW(TAG, "Failed to turn orange LED off: %s", esp_err_to_name(result));
    }

    s_confirmation_led_active = false;
}

static void droid_voice_reset_pending_command(bool turn_led_off)
{
    s_pending_command_id = 0;
    s_pending_command_count = 0;
    s_pending_command_tick = 0;

    if (turn_led_off) {
        droid_voice_confirmation_led_off();
    }
}

static bool droid_voice_pending_expired(void)
{
    if (s_pending_command_id == 0 || s_pending_command_tick == 0) {
        return false;
    }

    const TickType_t elapsed = xTaskGetTickCount() - s_pending_command_tick;
    const uint32_t elapsed_ms = (uint32_t)(elapsed * portTICK_PERIOD_MS);

    return elapsed_ms > DROID_VOICE_CONFIRMATION_TIMEOUT_MS;
}

static void droid_voice_process_command(int command_id)
{
    switch ((droid_voice_command_t)command_id) {
        case DROID_VOICE_COMMAND_WAKE_ACK:
            ESP_LOGI(TAG, "Playing wake acknowledgement");
            droid_audio_play_wake();
            break;

        case DROID_VOICE_COMMAND_HI_DROID:
            ESP_LOGI(TAG, "Command received: HI DROID");
            droid_audio_play_hi_droid();
            break;

        case DROID_VOICE_COMMAND_ATTACK:
            ESP_LOGI(TAG, "Command received: ATTACK");
            droid_audio_play_attack();
            break;

        case DROID_VOICE_COMMAND_STOP:
            ESP_LOGI(TAG, "Command received: STOP");
            droid_audio_play_stop();
            break;

        case DROID_VOICE_COMMAND_STATUS:
            ESP_LOGI(TAG, "Command received: STATUS");
            droid_audio_play_status();
            break;

        case DROID_VOICE_COMMAND_WHAT_WAS_THAT:
            ESP_LOGI(TAG, "Command received: WHAT WAS THAT");
            droid_audio_play_what_was_that();
            break;

        case DROID_VOICE_COMMAND_OH_NO:
            ESP_LOGI(TAG, "Command received: OH NO");
            droid_audio_play_oh_no();
            break;

        case DROID_VOICE_COMMAND_OUCH:
            ESP_LOGI(TAG, "Command received: OUCH");
            droid_audio_play_ouch();
            break;

        case DROID_VOICE_COMMAND_ROGER_ROGER:
            ESP_LOGI(TAG, "Command received: ROGER ROGER");
            droid_audio_play_roger_roger();
            break;

        case DROID_VOICE_COMMAND_NO:
            ESP_LOGI(TAG, "Command received: NO");
            droid_audio_play_no();
            break;

        case DROID_VOICE_COMMAND_ASTRO_DROID:
            ESP_LOGI(TAG, "Command received: ASTRO DROID");
            droid_audio_play_astro_droid();
            break;

        case DROID_VOICE_COMMAND_RANDOM:
            ESP_LOGI(TAG, "Command received: RANDOM SOUND");
            droid_audio_play_random();
            break;

        default:
            ESP_LOGW(TAG, "Unknown command ID: %d", command_id);
            break;
    }
}

static esp_err_t droid_voice_add_phrase(int command_id, const char *phrase)
{
    const esp_err_t result = esp_mn_commands_add(command_id, phrase);

    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add phrase '%s' for command %d", phrase, command_id);
    }

    return result;
}

static esp_err_t droid_voice_configure_commands(
    const esp_mn_iface_t *multinet,
    model_iface_data_t *model_data)
{
    ESP_RETURN_ON_ERROR(
        esp_mn_commands_alloc(multinet, model_data),
        TAG,
        "Failed to allocate MultiNet command list"
    );

    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_HI_DROID, "hi droid"), TAG, "HI DROID");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_ATTACK, "attack"), TAG, "ATTACK");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_STOP, "stop"), TAG, "STOP");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_STATUS, "status"), TAG, "STATUS");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_WHAT_WAS_THAT, "what was that"), TAG, "WHAT WAS THAT");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_OH_NO, "oh no"), TAG, "OH NO");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_OUCH, "ouch"), TAG, "OUCH");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_ROGER_ROGER, "roger roger"), TAG, "ROGER ROGER");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_NO, "no droid"), TAG, "NO DROID");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_ASTRO_DROID, "astro droid"), TAG, "ASTRO DROID");
    ESP_RETURN_ON_ERROR(droid_voice_add_phrase(DROID_VOICE_COMMAND_RANDOM, "random sound"), TAG, "RANDOM SOUND");

    esp_mn_error_t *errors = esp_mn_commands_update();

    if (errors != NULL) {
        ESP_LOGE(TAG, "MultiNet rejected one or more command phrases");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Active speech commands:");
    multinet->print_active_speech_commands(model_data);

    return ESP_OK;
}

static void droid_voice_reset_multinet(
    const esp_mn_iface_t *multinet,
    model_iface_data_t *model_data)
{
    if (multinet != NULL && model_data != NULL) {
        multinet->clean(model_data);
    }
}

static bool droid_voice_queue_command(int command_id)
{
    if (xQueueSend(s_command_queue, &command_id, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Response queue full; command discarded");
        return false;
    }

    return true;
}

static bool droid_voice_confirm_command(int command_id, float probability)
{
    if (!droid_voice_is_valid_command(command_id)) {
        ESP_LOGW(TAG, "Command rejected: invalid ID %d", command_id);
        droid_voice_reset_pending_command(true);
        return false;
    }

    if (probability >= DROID_VOICE_HIGH_CONFIDENCE) {
        ESP_LOGI(
            TAG,
            "Command accepted immediately: %s confidence=%.3f",
            droid_voice_command_name(command_id),
            probability
        );

        droid_voice_reset_pending_command(true);
        return true;
    }

    if (probability < DROID_VOICE_LOW_CONFIDENCE) {
        ESP_LOGW(
            TAG,
            "Command rejected: confidence %.3f is below %.2f",
            probability,
            DROID_VOICE_LOW_CONFIDENCE
        );

        return false;
    }

    const TickType_t now = xTaskGetTickCount();
    const bool expired = droid_voice_pending_expired();

    if (expired) {
        ESP_LOGW(TAG, "Previous low-confidence confirmation expired");
        droid_voice_reset_pending_command(true);
    }

    if (s_pending_command_id == 0 || s_pending_command_id != command_id) {
        if (s_pending_command_id != 0 && s_pending_command_id != command_id) {
            ESP_LOGW(
                TAG,
                "Candidate changed from %s to %s",
                droid_voice_command_name(s_pending_command_id),
                droid_voice_command_name(command_id)
            );
        }

        s_pending_command_id = command_id;
        s_pending_command_count = 1;
        s_pending_command_tick = now;
        droid_voice_confirmation_led_on();

        ESP_LOGI(
            TAG,
            "Low-confidence candidate: %s count=1/%d confidence=%.3f",
            droid_voice_command_name(command_id),
            DROID_VOICE_CONFIRMATION_COUNT,
            probability
        );

        return false;
    }

    s_pending_command_count++;
    s_pending_command_tick = now;

    ESP_LOGI(
        TAG,
        "Low-confidence confirmation: %s count=%d/%d confidence=%.3f",
        droid_voice_command_name(command_id),
        s_pending_command_count,
        DROID_VOICE_CONFIRMATION_COUNT,
        probability
    );

    if (s_pending_command_count >= DROID_VOICE_CONFIRMATION_COUNT) {
        ESP_LOGI(TAG, "Low-confidence command confirmed three times: %s", droid_voice_command_name(command_id));
        droid_voice_reset_pending_command(true);
        return true;
    }

    return false;
}

static void droid_voice_activate_command_mode(
    esp_afe_sr_data_t *afe_data,
    const esp_mn_iface_t *multinet,
    model_iface_data_t *model_data)
{
    if (s_command_mode_active) {
        return;
    }

    s_command_mode_active = true;
    droid_voice_reset_pending_command(true);
    droid_voice_reset_multinet(multinet, model_data);
    s_afe_handle->disable_wakenet(afe_data);

    ESP_LOGI(TAG, "================================");
    ESP_LOGI(TAG, "WAKE WORD DETECTED: HI ESP");
    ESP_LOGI(TAG, "PERMANENT COMMAND MODE ACTIVATED");
    ESP_LOGI(TAG, "================================");

    droid_voice_queue_command(DROID_VOICE_COMMAND_WAKE_ACK);
}

static void droid_voice_feed_task(void *arg)
{
    esp_afe_sr_data_t *afe_data = (esp_afe_sr_data_t *)arg;
    const int chunk_size = s_afe_handle->get_feed_chunksize(afe_data);
    const int afe_channels = s_afe_handle->get_feed_channel_num(afe_data);
    const int board_channels = esp_get_feed_channel();

    assert(afe_channels == board_channels);

    const size_t sample_count = (size_t)chunk_size * (size_t)board_channels;
    int16_t *buffer = malloc(sample_count * sizeof(int16_t));

    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate microphone buffer");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(
        TAG,
        "Feed task started: chunk=%d channels=%d format=%s",
        chunk_size,
        board_channels,
        esp_get_input_format()
    );

    while (s_running) {
        const int requested_bytes = (int)(sample_count * sizeof(int16_t));
        esp_get_feed_data(true, buffer, requested_bytes);
        s_afe_handle->feed(afe_data, buffer);
    }

    free(buffer);
    vTaskDelete(NULL);
}

static void droid_voice_response_task(void *arg)
{
    (void)arg;
    int command_id = 0;

    ESP_LOGI(TAG, "Response task started");

    while (s_running) {
        if (xQueueReceive(s_command_queue, &command_id, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        s_response_in_progress = true;
        droid_voice_reset_pending_command(true);
        droid_voice_process_command(command_id);
        vTaskDelay(pdMS_TO_TICKS(DROID_VOICE_RESPONSE_DELAY_MS));
        s_response_in_progress = false;

        ESP_LOGI(TAG, "Ready for the next command");
    }

    vTaskDelete(NULL);
}

static void droid_voice_detect_task(void *arg)
{
    esp_afe_sr_data_t *afe_data = (esp_afe_sr_data_t *)arg;
    const int afe_chunk_size = s_afe_handle->get_fetch_chunksize(afe_data);

    char *model_name = esp_srmodel_filter(
        s_models,
        ESP_MN_PREFIX,
        ESP_MN_ENGLISH
    );

    if (model_name == NULL) {
        ESP_LOGE(TAG, "No English MultiNet model found");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "MultiNet model selected: %s", model_name);

    esp_mn_iface_t *multinet = esp_mn_handle_from_name(model_name);

    if (multinet == NULL) {
        ESP_LOGE(TAG, "Failed to obtain MultiNet interface");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    model_iface_data_t *model_data = multinet->create(
        model_name,
        DROID_VOICE_COMMAND_TIMEOUT_MS
    );

    if (model_data == NULL) {
        ESP_LOGE(TAG, "Failed to create MultiNet model");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    if (multinet->get_samp_chunksize(model_data) != afe_chunk_size) {
        ESP_LOGE(TAG, "AFE and MultiNet chunk sizes do not match");
        multinet->destroy(model_data);
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    if (droid_voice_configure_commands(multinet, model_data) != ESP_OK) {
        esp_mn_commands_free();
        multinet->destroy(model_data);
        s_running = false;
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Voice recognition started");
    ESP_LOGI(TAG, "Say Hi ESP once to activate command mode");
    ESP_LOGI(TAG, "Waiting for wake word: Hi ESP");

    while (s_running) {
        afe_fetch_result_t *afe_result = s_afe_handle->fetch(afe_data);

        if (afe_result == NULL || afe_result->ret_value == ESP_FAIL) {
            ESP_LOGE(TAG, "AFE fetch failed");
            break;
        }

        if (!s_command_mode_active) {
            if (
                afe_result->raw_data_channels == 1 &&
                afe_result->wakeup_state == WAKENET_DETECTED
            ) {
                droid_voice_activate_command_mode(afe_data, multinet, model_data);
                continue;
            }

            if (
                afe_result->raw_data_channels > 1 &&
                afe_result->wakeup_state == WAKENET_CHANNEL_VERIFIED
            ) {
                ESP_LOGI(TAG, "Wake channel verified: %d", afe_result->trigger_channel_id);
                droid_voice_activate_command_mode(afe_data, multinet, model_data);
                continue;
            }

            continue;
        }

        if (s_response_in_progress || droid_audio_is_playing()) {
            droid_voice_reset_multinet(multinet, model_data);
            continue;
        }

        if (droid_voice_pending_expired()) {
            ESP_LOGW(TAG, "Low-confidence confirmation expired");
            droid_voice_reset_pending_command(true);
        }

        const esp_mn_state_t state = multinet->detect(model_data, afe_result->data);

        if (state == ESP_MN_STATE_DETECTING) {
            continue;
        }

        if (state == ESP_MN_STATE_DETECTED) {
            esp_mn_results_t *results = multinet->get_results(model_data);

            if (results != NULL && results->num > 0) {
                const int command_id = results->command_id[0];
                const float probability = results->prob[0];

                ESP_LOGI(
                    TAG,
                    "Candidate: id=%d text=%s probability=%.3f",
                    command_id,
                    results->string != NULL ? results->string : "unknown",
                    probability
                );

                if (droid_voice_confirm_command(command_id, probability)) {
                    droid_voice_queue_command(command_id);
                }
            }

            droid_voice_reset_multinet(multinet, model_data);
            continue;
        }

        if (state == ESP_MN_STATE_TIMEOUT) {
            droid_voice_reset_multinet(multinet, model_data);
            ESP_LOGI(TAG, "Still active. Listening for a command");
        }
    }

    droid_voice_reset_pending_command(true);
    esp_mn_commands_free();
    multinet->destroy(model_data);
    vTaskDelete(NULL);
}

esp_err_t droid_voice_init(void)
{
    if (s_running) {
        ESP_LOGW(TAG, "Voice recognition is already running");
        return ESP_OK;
    }

    s_models = esp_srmodel_init("model");

    if (s_models == NULL) {
        ESP_LOGE(TAG, "Failed to load ESP-SR models");
        return ESP_FAIL;
    }

    afe_config_t *afe_config = afe_config_init(
        esp_get_input_format(),
        s_models,
        AFE_TYPE_SR,
        AFE_MODE_LOW_COST
    );

    if (afe_config == NULL) {
        ESP_LOGE(TAG, "Failed to allocate AFE configuration");
        return ESP_ERR_NO_MEM;
    }

    afe_config->wakenet_init = true;
    s_afe_handle = esp_afe_handle_from_config(afe_config);

    if (s_afe_handle == NULL) {
        afe_config_free(afe_config);
        ESP_LOGE(TAG, "Failed to obtain AFE interface");
        return ESP_FAIL;
    }

    s_afe_data = s_afe_handle->create_from_config(afe_config);
    afe_config_free(afe_config);

    if (s_afe_data == NULL) {
        ESP_LOGE(TAG, "Failed to create AFE instance");
        return ESP_FAIL;
    }

    s_command_queue = xQueueCreate(
        DROID_VOICE_COMMAND_QUEUE_LENGTH,
        sizeof(int)
    );

    if (s_command_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create command queue");
        return ESP_ERR_NO_MEM;
    }

    s_running = true;
    s_command_mode_active = false;
    s_response_in_progress = false;
    s_confirmation_led_active = false;
    droid_voice_reset_pending_command(false);

    if (xTaskCreatePinnedToCore(
            droid_voice_response_task,
            "droid_voice_response",
            DROID_VOICE_TASK_STACK_SIZE,
            NULL,
            DROID_VOICE_TASK_PRIORITY,
            NULL,
            1
        ) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreatePinnedToCore(
            droid_voice_detect_task,
            "droid_voice_detect",
            DROID_VOICE_TASK_STACK_SIZE,
            s_afe_data,
            DROID_VOICE_TASK_PRIORITY,
            NULL,
            1
        ) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreatePinnedToCore(
            droid_voice_feed_task,
            "droid_voice_feed",
            DROID_VOICE_TASK_STACK_SIZE,
            s_afe_data,
            DROID_VOICE_TASK_PRIORITY,
            NULL,
            0
        ) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "WakeNet, MultiNet and response tasks created successfully");
    return ESP_OK;
}