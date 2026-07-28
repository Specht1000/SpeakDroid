/**
 * @file droid_commands.c
 * @brief Serial command interface for SpeakDroid.
 */

#include "droid_commands.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "droid_audio.h"

#define DROID_SERIAL_LINE_SIZE 96

static void to_lowercase(char *text)
{
    while (*text != '\0') {
        *text = (char)tolower((unsigned char)*text);
        text++;
    }
}

static void trim_spaces(char *text)
{
    size_t length;
    char *start = text;

    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }

    if (start != text) {
        memmove(text, start, strlen(start) + 1);
    }

    length = strlen(text);
    while (length > 0 && isspace((unsigned char)text[length - 1])) {
        text[--length] = '\0';
    }
}

static void print_help(void)
{
    printf("\nSerial commands:\n");
    printf("  hi droid | attack | stop | status | what was that\n");
    printf("  oh no | ouch | roger roger | no droid | astro droid\n");
    printf("  random sound | sounds | play <asset-name> | help\n");
    printf("  volume up | volume down\n\n");
}

static void handle_command(const char *command)
{
    if (strcmp(command, "hi droid") == 0) {
        droid_audio_play_hi_droid();
    } else if (strcmp(command, "attack") == 0) {
        droid_audio_play_attack();
    } else if (strcmp(command, "stop") == 0) {
        droid_audio_play_stop();
    } else if (strcmp(command, "status") == 0) {
        droid_audio_play_status();
    } else if (strcmp(command, "what was that") == 0) {
        droid_audio_play_what_was_that();
    } else if (strcmp(command, "oh no") == 0) {
        droid_audio_play_oh_no();
    } else if (strcmp(command, "ouch") == 0) {
        droid_audio_play_ouch();
    } else if (strcmp(command, "roger roger") == 0) {
        droid_audio_play_roger_roger();
    } else if (strcmp(command, "no droid") == 0) {
        droid_audio_play_no();
    } else if (strcmp(command, "astro droid") == 0) {
        droid_audio_play_astro_droid();
    } else if (strcmp(command, "random sound") == 0 || strcmp(command, "random") == 0) {
        droid_audio_play_random();
    } else if (strcmp(command, "sounds") == 0) {
        droid_audio_print_sounds();
    } else if (strncmp(command, "play ", 5) == 0) {
        if (!droid_audio_play_sound(command + 5)) {
            printf("Use 'sounds' to list valid asset names.\n");
        }
    } else if (strcmp(command, "volume up") == 0) {
        droid_audio_volume_up();
    } else if (strcmp(command, "volume down") == 0) {
        droid_audio_volume_down();
    } else if (strcmp(command, "help") == 0) {
        print_help();
    } else {
        printf("Unknown command: %s\n", command);
        printf("Type 'help' for the command list.\n");
    }
}

void droid_commands_init(void)
{
    printf("Serial command interface ready.\n");
    print_help();
}

void droid_commands_task(void *arg)
{
    (void)arg;

    char line[DROID_SERIAL_LINE_SIZE];
    size_t position = 0;

    printf("> ");

    while (1) {
        const int character = getchar();

        if (character == EOF) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (character == '\r' || character == '\n') {
            line[position] = '\0';

            if (position > 0) {
                printf("\n");
                to_lowercase(line);
                trim_spaces(line);
                handle_command(line);
                position = 0;
                printf("> ");
            }
            continue;
        }

        if (position < sizeof(line) - 1) {
            line[position++] = (char)character;
            putchar(character);
        }
    }
}
