/**
 * @file main.c
 * @brief SpeakDroid application for ESP32-S3-Korvo-2.
 */

#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_log.h"

#include "droid_audio.h"
#include "droid_buttons.h"
#include "droid_commands.h"
#include "droid_led.h"
#include "droid_voice.h"

static const char *TAG = "SPEAKDROID_MAIN";

void app_main(void)
{
    printf("\n");
    printf("====================================\n");
    printf(" SpeakDroid - ESP32-S3-Korvo-2\n");
    printf(" Voice + speaker + WS2812B ring\n");
    printf(" LED data: J18 CLK / GPIO18\n");
    printf("====================================\n");

    /*
     * Configure the audio hardware first because GPIO18
     * is normally the I2C clock used during codec setup.
     */
    ESP_LOGI(TAG, "Initializing audio");
    droid_audio_init();

    /*
     * After the codec setup, GPIO18 is assigned to the
     * WS2812B RMT transmitter.
     */
    ESP_LOGI(TAG, "Initializing WS2812B ring");

    const esp_err_t led_result = droid_led_init();

    if (led_result != ESP_OK) {
        ESP_LOGE(
            TAG,
            "LED initialization failed: %s",
            esp_err_to_name(led_result)
        );
    } else {
        ESP_LOGI(
            TAG,
            "LED initialized on J18 CLK / GPIO18"
        );

        /*
         * Startup test:
         * red, green, blue and white.
         */
        ESP_LOGI(TAG, "LED startup test: red");
        droid_led_set_color(40, 0, 0);
        vTaskDelay(pdMS_TO_TICKS(700));

        ESP_LOGI(TAG, "LED startup test: green");
        droid_led_set_color(0, 40, 0);
        vTaskDelay(pdMS_TO_TICKS(700));

        ESP_LOGI(TAG, "LED startup test: blue");
        droid_led_set_color(0, 0, 40);
        vTaskDelay(pdMS_TO_TICKS(700));

        ESP_LOGI(TAG, "LED startup test: white");
        droid_led_set_color(25, 25, 25);
        vTaskDelay(pdMS_TO_TICKS(700));

        droid_led_off();
    }

    droid_buttons_init();
    droid_commands_init();

    const BaseType_t serial_task_result = xTaskCreate(
        droid_commands_task,
        "droid_commands",
        4096,
        NULL,
        4,
        NULL
    );

    if (serial_task_result != pdPASS) {
        ESP_LOGE(
            TAG,
            "Failed to create serial command task"
        );
    }

    ESP_ERROR_CHECK(droid_voice_init());

    printf("\nSpeakDroid ready.\n");
    printf(
        "Say: hi droid, attack, stop, status, what was that, "
        "oh no, ouch, roger roger, no droid, astro droid or random sound.\n"
    );
    printf(
        "Serial commands and onboard buttons "
        "remain available.\n\n"
    );

    button_t previous_button = BTN_NONE;

    while (1) {
        const button_t current_button =
            droid_buttons_read();

        if (
            current_button != BTN_NONE &&
            previous_button == BTN_NONE
        ) {
            switch (current_button) {
                case BTN_PLAY:
                    droid_audio_play_random();
                    break;

                case BTN_VOL_UP:
                    droid_audio_volume_up();
                    break;

                case BTN_VOL_DOWN:
                    droid_audio_volume_down();
                    break;

                case BTN_MUTE:
                    ESP_LOGI(
                        TAG,
                        "MUTE button reserved"
                    );
                    break;

                case BTN_SET:
                    ESP_LOGI(
                        TAG,
                        "SET button reserved"
                    );
                    break;

                case BTN_REC:
                    ESP_LOGI(
                        TAG,
                        "REC button reserved"
                    );
                    break;

                case BTN_NONE:
                default:
                    break;
            }
        }

        previous_button = current_button;

        vTaskDelay(
            pdMS_TO_TICKS(60)
        );
    }
}