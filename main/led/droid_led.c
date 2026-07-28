/**
 * @file droid_led.c
 * @brief WS2812B 24-LED ring driver for ESP32-S3.
 *
 * Ring characteristics:
 *
 * - 24 individually addressable RGB LEDs
 * - One-wire serial interface
 * - 800 kbit/s
 * - 5 V power supply
 *
 * Connection:
 *
 * Korvo-2 CLK / GPIO18 -> 470 ohm resistor -> ring DI
 * External 5 V         -> ring 5V
 * External GND         -> ring GND
 * External GND         -> Korvo-2 GND
 *
 * Ring DO is not used.
 */

#include "droid_led.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"

/**
 * @brief WS2812B data pin.
 *
 * The user connected the ring DI to CLK on the Korvo-2.
 */
#define DROID_LED_GPIO GPIO_NUM_18

/**
 * @brief Number of LEDs specified by the ring manual.
 */
#define DROID_LED_COUNT 24U

/**
 * @brief Each LED receives green, red and blue bytes.
 */
#define DROID_LED_BYTES_PER_PIXEL 3U

/**
 * @brief Complete frame size.
 *
 * 24 LEDs x 3 color bytes = 72 bytes.
 */
#define DROID_LED_BUFFER_SIZE \
    (DROID_LED_COUNT * DROID_LED_BYTES_PER_PIXEL)

/**
 * @brief RMT clock resolution.
 *
 * 10 MHz gives one tick every 100 ns.
 */
#define DROID_LED_RMT_RESOLUTION_HZ 10000000U

/**
 * The ring manual specifies 800 kbit/s.
 *
 * One bit therefore lasts:
 *
 * 1 / 800000 = 1.25 microseconds.
 *
 * With a 10 MHz RMT clock:
 *
 * 1.25 microseconds is approximately 12 or 13 ticks.
 *
 * Bit 0:
 * high for 0.4 us
 * low for 0.85 us
 *
 * Bit 1:
 * high for 0.8 us
 * low for 0.45 us
 */
#define DROID_LED_T0H_TICKS 4U
#define DROID_LED_T0L_TICKS 9U

#define DROID_LED_T1H_TICKS 8U
#define DROID_LED_T1L_TICKS 5U

/**
 * @brief Time kept low after sending a frame.
 */
#define DROID_LED_RESET_DELAY_MS 1U

static const char *TAG = "DROID_LED";

static rmt_channel_handle_t s_rmt_channel = NULL;
static rmt_encoder_handle_t s_rmt_encoder = NULL;

static SemaphoreHandle_t s_led_mutex = NULL;

static bool s_initialized = false;

/**
 * WS2812B commonly receives data in GRB order.
 *
 * Every LED uses:
 *
 * byte 0 = green
 * byte 1 = red
 * byte 2 = blue
 */
static uint8_t s_led_buffer[DROID_LED_BUFFER_SIZE];

/**
 * @brief Send the current LED buffer.
 *
 * @return ESP_OK on success.
 */
static esp_err_t droid_led_refresh(void)
{
    const rmt_transmit_config_t transmit_config = {
        .loop_count = 0,
        .flags = {
            .eot_level = 0,
            .queue_nonblocking = false
        }
    };

    ESP_RETURN_ON_ERROR(
        rmt_transmit(
            s_rmt_channel,
            s_rmt_encoder,
            s_led_buffer,
            sizeof(s_led_buffer),
            &transmit_config
        ),
        TAG,
        "Failed to transmit WS2812B frame"
    );

    ESP_RETURN_ON_ERROR(
        rmt_tx_wait_all_done(
            s_rmt_channel,
            pdMS_TO_TICKS(1000)
        ),
        TAG,
        "WS2812B transmission timeout"
    );

    /*
     * Keep the line low long enough for the LEDs
     * to latch the received frame.
     */
    vTaskDelay(
        pdMS_TO_TICKS(DROID_LED_RESET_DELAY_MS)
    );

    return ESP_OK;
}

/**
 * @brief Initialize the WS2812B ring.
 */
esp_err_t droid_led_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    ESP_LOGI(
        TAG,
        "Initializing 24-LED WS2812B ring"
    );

    ESP_LOGI(
        TAG,
        "Data pin: GPIO%d",
        (int)DROID_LED_GPIO
    );

    ESP_LOGI(
        TAG,
        "Protocol speed: 800 kbit/s"
    );

    /*
     * Configure the pin as output and force it low
     * before connecting it to RMT.
     */
    const gpio_config_t gpio_output_config = {
        .pin_bit_mask = 1ULL << DROID_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    ESP_RETURN_ON_ERROR(
        gpio_config(&gpio_output_config),
        TAG,
        "Failed to configure LED GPIO"
    );

    ESP_RETURN_ON_ERROR(
        gpio_set_level(
            DROID_LED_GPIO,
            0
        ),
        TAG,
        "Failed to set LED GPIO low"
    );

    s_led_mutex = xSemaphoreCreateMutex();

    ESP_RETURN_ON_FALSE(
        s_led_mutex != NULL,
        ESP_ERR_NO_MEM,
        TAG,
        "Failed to create LED mutex"
    );

    const rmt_tx_channel_config_t channel_config = {
        .gpio_num = DROID_LED_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz =
            DROID_LED_RMT_RESOLUTION_HZ,
        .mem_block_symbols = 64,
        .trans_queue_depth = 4,
        .intr_priority = 0,
        .flags = {
            .invert_out = false,
            .with_dma = false,
            .io_loop_back = false,
            .io_od_mode = false
        }
    };

    ESP_RETURN_ON_ERROR(
        rmt_new_tx_channel(
            &channel_config,
            &s_rmt_channel
        ),
        TAG,
        "Failed to create RMT TX channel"
    );

    const rmt_bytes_encoder_config_t encoder_config = {
        .bit0 = {
            .level0 = 1,
            .duration0 = DROID_LED_T0H_TICKS,
            .level1 = 0,
            .duration1 = DROID_LED_T0L_TICKS
        },

        .bit1 = {
            .level0 = 1,
            .duration0 = DROID_LED_T1H_TICKS,
            .level1 = 0,
            .duration1 = DROID_LED_T1L_TICKS
        },

        .flags = {
            .msb_first = true
        }
    };

    ESP_RETURN_ON_ERROR(
        rmt_new_bytes_encoder(
            &encoder_config,
            &s_rmt_encoder
        ),
        TAG,
        "Failed to create WS2812B RMT encoder"
    );

    ESP_RETURN_ON_ERROR(
        rmt_enable(s_rmt_channel),
        TAG,
        "Failed to enable RMT channel"
    );

    memset(
        s_led_buffer,
        0,
        sizeof(s_led_buffer)
    );

    s_initialized = true;

    ESP_LOGI(
        TAG,
        "WS2812B driver initialized successfully"
    );

    return droid_led_off();
}

/**
 * @brief Set all LEDs to one color.
 */
esp_err_t droid_led_set_color(
    uint8_t red,
    uint8_t green,
    uint8_t blue)
{
    ESP_RETURN_ON_FALSE(
        s_initialized,
        ESP_ERR_INVALID_STATE,
        TAG,
        "LED driver is not initialized"
    );

    ESP_RETURN_ON_FALSE(
        xSemaphoreTake(
            s_led_mutex,
            pdMS_TO_TICKS(1000)
        ) == pdTRUE,
        ESP_ERR_TIMEOUT,
        TAG,
        "Timeout waiting for LED mutex"
    );

    for (
        size_t led_index = 0;
        led_index < DROID_LED_COUNT;
        led_index++
    ) {
        const size_t buffer_index =
            led_index * DROID_LED_BYTES_PER_PIXEL;

        /*
         * WS2812B color order:
         *
         * green, red, blue
         */
        s_led_buffer[buffer_index + 0U] = green;
        s_led_buffer[buffer_index + 1U] = red;
        s_led_buffer[buffer_index + 2U] = blue;
    }

    const esp_err_t result =
        droid_led_refresh();

    xSemaphoreGive(s_led_mutex);

    if (result == ESP_OK) {
        ESP_LOGI(
            TAG,
            "Sent color R=%u G=%u B=%u",
            (unsigned int)red,
            (unsigned int)green,
            (unsigned int)blue
        );
    } else {
        ESP_LOGE(
            TAG,
            "Failed to update ring: %s",
            esp_err_to_name(result)
        );
    }

    return result;
}

/**
 * @brief Turn off the complete ring.
 */
esp_err_t droid_led_off(void)
{
    return droid_led_set_color(
        0,
        0,
        0
    );
}