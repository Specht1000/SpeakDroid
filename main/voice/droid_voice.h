#ifndef DROID_VOICE_H
#define DROID_VOICE_H

#include "esp_err.h"

/**
 * @brief Start one-time Hi ESP wake-word activation and persistent commands.
 *
 * A high-confidence command is accepted immediately. A low-confidence
 * command must be recognized three times while the orange LED is active.
 */
esp_err_t droid_voice_init(void);

#endif /* DROID_VOICE_H */
