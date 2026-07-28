/**
 * @file droid_audio.c
 * @brief Playback of all embedded Battle Droid WAV assets.
 */

#include "droid_audio.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"

#include "bsp_board.h"
#include "esp_board_init.h"
#include "esp_random.h"

#include "droid_led.h"

#define DROID_AUDIO_INITIAL_VOLUME 80
#define DROID_AUDIO_CHUNK_SIZE 1024
#define DROID_AUDIO_VOLUME_STEP 10

static int s_volume = DROID_AUDIO_INITIAL_VOLUME;
static volatile bool s_is_playing = false;

#define WAV_SYMBOLS(name)                         \
    extern const uint8_t _binary_##name##_start[]; \
    extern const uint8_t _binary_##name##_end[];

WAV_SYMBOLS(blast_em_101soundboards_wav)
WAV_SYMBOLS(charge_101soundboards_wav)
WAV_SYMBOLS(cut_chatter_101soundboards_wav)
WAV_SYMBOLS(dont_even_think_101soundboards_wav)
WAV_SYMBOLS(hold_it_101soundboards_wav)
WAV_SYMBOLS(huh_101soundboards_wav)
WAV_SYMBOLS(my_programming_101soundboards_wav)
WAV_SYMBOLS(no_101soundboards_wav)
WAV_SYMBOLS(oh_no_101soundboards_wav)
WAV_SYMBOLS(ouch_101soundboards_wav)
WAV_SYMBOLS(prepare_fire_101soundboards_wav)
WAV_SYMBOLS(problem_101soundboards_wav)
WAV_SYMBOLS(roger_roger_101soundboards_wav)
WAV_SYMBOLS(said_hold_it_101soundboards_wav)
WAV_SYMBOLS(scream_101soundboards_wav)
WAV_SYMBOLS(stupid_astro_droid_101soundboards_wav)
WAV_SYMBOLS(surrender_jedi_101soundboards_wav)
WAV_SYMBOLS(uh_oh_101soundboards_wav)
WAV_SYMBOLS(what_was_that_101soundboards_wav)
WAV_SYMBOLS(youre_welcome_101soundboards_wav)

typedef struct {
    const char *name;
    const uint8_t *start;
    const uint8_t *end;
} wav_asset_t;

static const wav_asset_t s_sounds[] = {
    {"blast-em", _binary_blast_em_101soundboards_wav_start, _binary_blast_em_101soundboards_wav_end},
    {"charge", _binary_charge_101soundboards_wav_start, _binary_charge_101soundboards_wav_end},
    {"cut-chatter", _binary_cut_chatter_101soundboards_wav_start, _binary_cut_chatter_101soundboards_wav_end},
    {"dont-even-think", _binary_dont_even_think_101soundboards_wav_start, _binary_dont_even_think_101soundboards_wav_end},
    {"hold-it", _binary_hold_it_101soundboards_wav_start, _binary_hold_it_101soundboards_wav_end},
    {"huh", _binary_huh_101soundboards_wav_start, _binary_huh_101soundboards_wav_end},
    {"my-programming", _binary_my_programming_101soundboards_wav_start, _binary_my_programming_101soundboards_wav_end},
    {"no", _binary_no_101soundboards_wav_start, _binary_no_101soundboards_wav_end},
    {"oh-no", _binary_oh_no_101soundboards_wav_start, _binary_oh_no_101soundboards_wav_end},
    {"ouch", _binary_ouch_101soundboards_wav_start, _binary_ouch_101soundboards_wav_end},
    {"prepare-fire", _binary_prepare_fire_101soundboards_wav_start, _binary_prepare_fire_101soundboards_wav_end},
    {"problem", _binary_problem_101soundboards_wav_start, _binary_problem_101soundboards_wav_end},
    {"roger-roger", _binary_roger_roger_101soundboards_wav_start, _binary_roger_roger_101soundboards_wav_end},
    {"said-hold-it", _binary_said_hold_it_101soundboards_wav_start, _binary_said_hold_it_101soundboards_wav_end},
    {"scream", _binary_scream_101soundboards_wav_start, _binary_scream_101soundboards_wav_end},
    {"stupid-astro-droid", _binary_stupid_astro_droid_101soundboards_wav_start, _binary_stupid_astro_droid_101soundboards_wav_end},
    {"surrender-jedi", _binary_surrender_jedi_101soundboards_wav_start, _binary_surrender_jedi_101soundboards_wav_end},
    {"uh-oh", _binary_uh_oh_101soundboards_wav_start, _binary_uh_oh_101soundboards_wav_end},
    {"what-was-that", _binary_what_was_that_101soundboards_wav_start, _binary_what_was_that_101soundboards_wav_end},
    {"youre-welcome", _binary_youre_welcome_101soundboards_wav_start, _binary_youre_welcome_101soundboards_wav_end}
};

static size_t get_sound_count(void)
{
    return sizeof(s_sounds) / sizeof(s_sounds[0]);
}

static uint32_t read_u32_le(const uint8_t *data)
{
    return ((uint32_t)data[0]) |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

static const uint8_t *find_wav_pcm(
    const uint8_t *start,
    const uint8_t *end,
    size_t *data_len)
{
    if (start == NULL || end == NULL || data_len == NULL || end <= start) {
        return NULL;
    }

    const size_t total_len = (size_t)(end - start);

    if (total_len < 12) {
        *data_len = 0;
        return NULL;
    }

    for (size_t index = 0; index + 8 <= total_len; index++) {
        if (memcmp(&start[index], "data", 4) != 0) {
            continue;
        }

        const uint32_t declared_length = read_u32_le(&start[index + 4]);
        const size_t pcm_offset = index + 8;
        const size_t available_length = total_len - pcm_offset;

        *data_len = ((size_t)declared_length <= available_length)
                        ? (size_t)declared_length
                        : available_length;

        return &start[pcm_offset];
    }

    *data_len = 0;
    return NULL;
}

static void play_wav(const wav_asset_t *wav)
{
    if (wav == NULL) {
        return;
    }

    size_t data_len = 0;
    const uint8_t *pcm = find_wav_pcm(wav->start, wav->end, &data_len);

    if (pcm == NULL || data_len == 0) {
        printf("Invalid WAV: %s\n", wav->name);
        return;
    }

    printf("Playing: %s (%u PCM bytes)\n", wav->name, (unsigned int)data_len);
    s_is_playing = true;

    for (size_t offset = 0; offset < data_len;) {
        size_t bytes_to_play = data_len - offset;

        if (bytes_to_play > DROID_AUDIO_CHUNK_SIZE) {
            bytes_to_play = DROID_AUDIO_CHUNK_SIZE;
        }

        bsp_audio_play(
            (const int16_t *)(pcm + offset),
            (int)bytes_to_play,
            portMAX_DELAY
        );

        offset += bytes_to_play;
    }

    s_is_playing = false;
    printf("Playback finished: %s\n", wav->name);
}

static const wav_asset_t *find_sound(const char *name)
{
    if (name == NULL) {
        return NULL;
    }

    for (size_t index = 0; index < get_sound_count(); index++) {
        if (strcmp(s_sounds[index].name, name) == 0) {
            return &s_sounds[index];
        }
    }

    return NULL;
}

static bool play_by_name(const char *name)
{
    const wav_asset_t *sound = find_sound(name);

    if (sound == NULL) {
        printf("Sound not found: %s\n", name != NULL ? name : "NULL");
        return false;
    }

    play_wav(sound);
    return true;
}

static void play_random_from_list(const char *const list[], size_t count)
{
    if (list == NULL || count == 0) {
        return;
    }

    play_by_name(list[esp_random() % count]);
}

static void play_colored_list(
    uint8_t red,
    uint8_t green,
    uint8_t blue,
    const char *const list[],
    size_t count)
{
    droid_led_set_color(red, green, blue);
    play_random_from_list(list, count);
    droid_led_off();
}


bool droid_audio_play_sound(const char *name)
{
    return play_by_name(name);
}

void droid_audio_print_sounds(void)
{
    printf("Available embedded sounds (%u):\n", (unsigned int)get_sound_count());

    for (size_t index = 0; index < get_sound_count(); index++) {
        printf("  %s\n", s_sounds[index].name);
    }
}

void droid_audio_init(void)
{
    esp_board_init(16000, 1, 16);
    bsp_audio_set_play_vol(s_volume);
    s_is_playing = false;
    printf("Droid audio ready. Volume=%d\n", s_volume);
}

void droid_audio_play_wake(void)
{
    droid_led_set_color(0, 60, 0);
    play_by_name("roger-roger");
    droid_led_off();
}

void droid_audio_play_hi_droid(void)
{
    static const char *const list[] = {
        "roger-roger",
        "huh",
        "youre-welcome"
    };

    play_colored_list(0, 50, 0, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_attack(void)
{
    static const char *const list[] = {
        "charge",
        "blast-em",
        "surrender-jedi",
        "prepare-fire"
    };

    play_colored_list(60, 0, 0, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_stop(void)
{
    static const char *const list[] = {
        "hold-it",
        "said-hold-it",
        "cut-chatter",
        "dont-even-think"
    };

    play_colored_list(35, 35, 35, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_status(void)
{
    static const char *const list[] = {
        "my-programming",
        "problem"
    };

    play_colored_list(0, 0, 55, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_what_was_that(void)
{
    static const char *const list[] = {
        "what-was-that",
        "huh"
    };

    play_colored_list(45, 30, 0, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_oh_no(void)
{
    static const char *const list[] = {
        "oh-no",
        "uh-oh",
        "scream"
    };

    play_colored_list(50, 0, 35, list, sizeof(list) / sizeof(list[0]));
}

void droid_audio_play_ouch(void)
{
    static const char *const list[] = {"ouch"};
    play_colored_list(55, 12, 0, list, 1);
}

void droid_audio_play_roger_roger(void)
{
    static const char *const list[] = {"roger-roger"};
    play_colored_list(0, 45, 45, list, 1);
}

void droid_audio_play_no(void)
{
    static const char *const list[] = {"no"};
    play_colored_list(55, 0, 0, list, 1);
}

void droid_audio_play_astro_droid(void)
{
    static const char *const list[] = {"stupid-astro-droid"};
    play_colored_list(40, 0, 55, list, 1);
}

void droid_audio_play_random(void)
{
    const size_t count = get_sound_count();

    if (count == 0) {
        return;
    }

    droid_led_set_color(0, 35, 45);
    play_wav(&s_sounds[esp_random() % count]);
    droid_led_off();
}

bool droid_audio_is_playing(void)
{
    return s_is_playing;
}

void droid_audio_volume_up(void)
{
    s_volume += DROID_AUDIO_VOLUME_STEP;

    if (s_volume > 100) {
        s_volume = 100;
    }

    bsp_audio_set_play_vol(s_volume);
    printf("Volume=%d\n", s_volume);
}

void droid_audio_volume_down(void)
{
    s_volume -= DROID_AUDIO_VOLUME_STEP;

    if (s_volume < 0) {
        s_volume = 0;
    }

    bsp_audio_set_play_vol(s_volume);
    printf("Volume=%d\n", s_volume);
}