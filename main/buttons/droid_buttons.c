/**
 * @file droid_buttons.c
 * @brief ADC button driver for ESP32-S3-Korvo-2.
 *
 * The six onboard buttons are connected to GPIO5 through a resistor
 * ladder. GPIO5 corresponds to ADC1 channel 4 on ESP32-S3.
 */

#include "droid_buttons.h"

#include <stdio.h>

#include "driver/adc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/**
 * ESP32-S3-Korvo-2 button resistor ladder:
 * GPIO5 -> ADC1 channel 4.
 */
#define BUTTON_ADC_CHANNEL ADC1_CHANNEL_4
#define BUTTON_ADC_SAMPLES 16
#define BUTTON_RELEASE_THRESHOLD 3900

/**
 * @brief Initialize the ADC used for the onboard buttons.
 */
void droid_buttons_init(void)
{
    adc1_config_width(ADC_WIDTH_BIT_12);

    /*
     * ADC_ATTEN_DB_12 is the current name in newer ESP-IDF releases.
     * It provides the widest ADC input range.
     */
    adc1_config_channel_atten(
        BUTTON_ADC_CHANNEL,
        ADC_ATTEN_DB_12
    );

    printf(
        "Buttons initialized on GPIO5 / ADC1_CH4.\n"
        "Press each button and observe the ADC values.\n"
    );
}

/**
 * @brief Read and average the button ADC.
 *
 * @return Average 12-bit ADC value.
 */
static int read_adc_average(void)
{
    int sum = 0;

    for (int sample = 0; sample < BUTTON_ADC_SAMPLES; sample++) {
        sum += adc1_get_raw(BUTTON_ADC_CHANNEL);
        vTaskDelay(pdMS_TO_TICKS(2));
    }

    return sum / BUTTON_ADC_SAMPLES;
}

/**
 * @brief Decode an ADC value into a button.
 *
 * These ranges are initial values and may need calibration using
 * the values printed by the application.
 *
 * @param adc Averaged ADC value.
 *
 * @return Corresponding button.
 */
static button_t decode_button(int adc)
{
    if (adc >= BUTTON_RELEASE_THRESHOLD) {
        return BTN_NONE;
    }

    /*
     * Initial ordered ranges for the GPIO5 resistor ladder.
     *
     * We will confirm the exact button/value relationship using
     * the serial log from the physical board.
     */
    if (adc < 500) {
        return BTN_VOL_UP;
    }

    if (adc < 1100) {
        return BTN_VOL_DOWN;
    }

    if (adc < 1700) {
        return BTN_SET;
    }

    if (adc < 2300) {
        return BTN_PLAY;
    }

    if (adc < 2900) {
        return BTN_MUTE;
    }

    if (adc < 3500) {
        return BTN_REC;
    }

    return BTN_NONE;
}

/**
 * @brief Read the current button.
 *
 * @return Detected button.
 */
button_t droid_buttons_read(void)
{
    const int adc = read_adc_average();
    const button_t button = decode_button(adc);

    /*
     * Print only valid button readings to avoid flooding the terminal
     * while no button is pressed.
     */
    if (button != BTN_NONE) {
        printf(
            "Button ADC=%d -> %s\n",
            adc,
            droid_button_name(button)
        );
    }

    return button;
}

/**
 * @brief Convert a button identifier into text.
 */
const char *droid_button_name(button_t button)
{
    switch (button) {
        case BTN_REC:
            return "REC";

        case BTN_MUTE:
            return "MUTE";

        case BTN_PLAY:
            return "PLAY";

        case BTN_SET:
            return "SET";

        case BTN_VOL_DOWN:
            return "VOL_DOWN";

        case BTN_VOL_UP:
            return "VOL_UP";

        case BTN_NONE:
        default:
            return "NONE";
    }
}