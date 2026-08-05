/*
 *  aeolus_bench.c - libaeolus benchmark harness for the ESP32.
 *
 *  Answers the one question a desktop cannot: how many voices the engine
 *  sustains on real silicon, and how much RAM it costs.
 *
 *  There is deliberately no audio output. It renders into a buffer and times
 *  it; adding I2S would only introduce another variable into something we do
 *  not yet know is viable.
 *
 *  Copyright (C) 2026 aeolus-core contributors
 *  Licensed under GPL-3.0
 */

#include "aeolus_c_api.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include <stdio.h>
#include <string.h>

static const char* TAG = "aeolus-bench";

/* The engine works internally at 44100 Hz and resamples on output. Measuring
   at its own rate keeps the interpolator's cost out of the numbers. */
#define SAMPLE_RATE   44100
#define BLOCK_FRAMES  64        /* the engine's SUB_FRAME_LENGTH */
#define WARMUP_BLOCKS 32

/* A wide chord: spreading voices across the compass is closer to real use
   than stacking them on one note. */
static const int kChordNotes[] = { 36, 43, 48, 55, 60, 64, 67, 72, 76, 79, 84, 88 };
#define MAX_CHORD (sizeof(kChordNotes) / sizeof(kChordNotes[0]))

static size_t free_spiram(void)
{
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
}

static size_t free_internal(void)
{
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
}

static void report_memory(const char* stage)
{
    ESP_LOGI(TAG, "%-22s  free internal: %7u B   free PSRAM: %8u B",
             stage, (unsigned) free_internal(), (unsigned) free_spiram());
}

/* Renders `blocks` blocks and returns the microseconds spent. */
static int64_t render_us(AeolusContext* ctx, float* left, float* right, int blocks)
{
    const int64_t t0 = esp_timer_get_time();

    for (int i = 0; i < blocks; ++i)
        aeolus_process(ctx, left, right, BLOCK_FRAMES);

    return esp_timer_get_time() - t0;
}

void app_main(void)
{
    ESP_LOGI(TAG, "libaeolus benchmark - %s", aeolus_version());
    ESP_LOGI(TAG, "target %s, CPU %d MHz", CONFIG_IDF_TARGET, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);

    report_memory("at startup");

    /* --- engine creation: this is where every pipe waveform is generated --- */

    const int64_t t_create = esp_timer_get_time();
    AeolusContext* ctx = aeolus_create(SAMPLE_RATE, BLOCK_FRAMES);
    const int64_t create_us = esp_timer_get_time() - t_create;

    if (ctx == NULL) {
        ESP_LOGE(TAG, "aeolus_create failed: not enough memory");
        return;
    }

    ESP_LOGI(TAG, "aeolus_create: %lld ms", create_us / 1000);
    report_memory("after engine create");

    const int divisions = aeolus_get_division_count(ctx);
    ESP_LOGI(TAG, "divisions: %d, ranks loaded: %d, IRs: %d",
             divisions, aeolus_get_stop_count(ctx), aeolus_get_reverb_ir_count());

    /* A single stop drawn: we want the per-voice cost, not the cost of a full
       registration. */
    aeolus_enable_all_stops(ctx, 0);
    aeolus_enable_stop(ctx, 0, 0, 1);
    aeolus_set_volume(ctx, 0.5f);
    aeolus_enable_limiter(ctx, 1);
    aeolus_set_reverb_wet(ctx, 0.0f);   /* convolution is measured separately */

    float* left  = heap_caps_malloc(BLOCK_FRAMES * sizeof(float), MALLOC_CAP_DEFAULT);
    float* right = heap_caps_malloc(BLOCK_FRAMES * sizeof(float), MALLOC_CAP_DEFAULT);

    if (left == NULL || right == NULL) {
        ESP_LOGE(TAG, "no memory for the output buffers");
        return;
    }

    /* Warm up: the first pass carries cache misses and the volume ramp. */
    render_us(ctx, left, right, WARMUP_BLOCKS);

    /* --- sweep: how many voices it holds --- */

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "notes  voices   us/block   x realtime   verdict");
    ESP_LOGI(TAG, "-----  ------  ---------  -----------  ---------");

    /* How long a 64-sample block lasts at 44100 Hz. */
    const double block_budget_us = 1.0e6 * BLOCK_FRAMES / SAMPLE_RATE;

    for (size_t n = 1; n <= MAX_CHORD; ++n) {
        aeolus_all_notes_off(ctx);
        render_us(ctx, left, right, 16);          /* let them die away */

        for (size_t i = 0; i < n; ++i)
            aeolus_note_on(ctx, kChordNotes[i], 1);

        render_us(ctx, left, right, 8);           /* let the attacks start */

        const int blocks = 512;
        const int64_t us = render_us(ctx, left, right, blocks);
        const double per_block = (double) us / blocks;
        const double realtime = block_budget_us / per_block;
        const int voices = aeolus_get_voice_count(ctx);

        ESP_LOGI(TAG, "%5u  %6d  %9.1f  %11.2f  %s",
                 (unsigned) n, voices, per_block, realtime,
                 realtime >= 2.0 ? "comfortable" : (realtime >= 1.0 ? "tight" : "TOO SLOW"));

        vTaskDelay(pdMS_TO_TICKS(10));            /* keep the watchdog happy */
    }

    /* --- cost of the convolution reverb --- */

    aeolus_all_notes_off(ctx);
    render_us(ctx, left, right, 16);
    aeolus_note_on(ctx, 60, 1);
    render_us(ctx, left, right, 8);

    const int64_t dry_us = render_us(ctx, left, right, 256);
    aeolus_set_reverb_wet(ctx, 0.5f);
    render_us(ctx, left, right, 32);
    const int64_t wet_us = render_us(ctx, left, right, 256);

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "convolution reverb: dry %.1f us/block, wet %.1f us/block (x%.1f)",
             (double) dry_us / 256, (double) wet_us / 256,
             (double) wet_us / (double) dry_us);

    report_memory("at exit");

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "per-block budget at %d Hz: %.1f us", SAMPLE_RATE, block_budget_us);
    ESP_LOGI(TAG, "benchmark finished");

    aeolus_all_notes_off(ctx);
    aeolus_destroy(ctx);
    free(left);
    free(right);
}
