#ifndef DROID_BUTTONS_H
#define DROID_BUTTONS_H

/**
 * @brief Buttons available on the ESP32-S3-Korvo-2.
 */
typedef enum {
    BTN_NONE = 0,
    BTN_REC,
    BTN_MUTE,
    BTN_PLAY,
    BTN_SET,
    BTN_VOL_DOWN,
    BTN_VOL_UP
} button_t;

/**
 * @brief Initialize the ADC interface used by the button resistor ladder.
 */
void droid_buttons_init(void);

/**
 * @brief Read the currently pressed button.
 *
 * @return Detected button, or BTN_NONE when no button is pressed.
 */
button_t droid_buttons_read(void);

/**
 * @brief Return a readable button name.
 *
 * @param button Button identifier.
 *
 * @return Constant button name.
 */
const char *droid_button_name(button_t button);

#endif