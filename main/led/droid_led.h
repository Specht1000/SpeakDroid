#ifndef DROID_LED_H
#define DROID_LED_H

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the external WS2812B 24-LED ring.
 *
 * Data pin:
 * Korvo-2 CLK / GPIO18.
 *
 * @return ESP_OK on success.
 */
esp_err_t droid_led_init(void);

/**
 * @brief Set all 24 LEDs to the same color.
 *
 * @param red Red intensity from 0 to 255.
 * @param green Green intensity from 0 to 255.
 * @param blue Blue intensity from 0 to 255.
 *
 * @return ESP_OK on success.
 */
esp_err_t droid_led_set_color(
    uint8_t red,
    uint8_t green,
    uint8_t blue
);

/**
 * @brief Turn off all LEDs.
 *
 * @return ESP_OK on success.
 */
esp_err_t droid_led_off(void);

#ifdef __cplusplus
}
#endif

#endif