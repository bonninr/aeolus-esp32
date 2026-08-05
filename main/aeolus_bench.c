/*
 *  aeolus_bench.c - banco de medida de libaeolus sobre ESP32.
 *
 *  Responde la unica pregunta que no se puede contestar desde el escritorio:
 *  cuantas voces sostiene el motor en el silicio real, y cuanta RAM gasta.
 *
 *  No hay salida de audio a proposito. Renderiza a un buffer y cronometra;
 *  meter I2S por medio solo anadiria una variable mas a algo que todavia no
 *  sabemos si es viable.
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

/* El motor trabaja internamente a 44100 Hz y reamostrea a la salida. Medimos a
   su propia frecuencia para no mezclar el coste del interpolador. */
#define SAMPLE_RATE   44100
#define BLOCK_FRAMES  64        /* SUB_FRAME_LENGTH del motor */
#define WARMUP_BLOCKS 32

/* Notas de un acorde ancho: repartir voces por el teclado se acerca mas al uso
   real que apilarlas en la misma nota. */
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

static void report_memory(const char* etapa)
{
    ESP_LOGI(TAG, "%-22s  interna libre: %7u B   PSRAM libre: %8u B",
             etapa, (unsigned) free_internal(), (unsigned) free_spiram());
}

/* Renderiza `blocks` bloques y devuelve los microsegundos consumidos. */
static int64_t render_us(AeolusContext* ctx, float* left, float* right, int blocks)
{
    const int64_t t0 = esp_timer_get_time();

    for (int i = 0; i < blocks; ++i)
        aeolus_process(ctx, left, right, BLOCK_FRAMES);

    return esp_timer_get_time() - t0;
}

void app_main(void)
{
    ESP_LOGI(TAG, "banco de medida de libaeolus - %s", aeolus_version());
    ESP_LOGI(TAG, "target %s, CPU %d MHz", CONFIG_IDF_TARGET, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);

    report_memory("al arrancar");

    /* --- creacion del motor: aqui se generan las ondas de todos los tubos --- */

    const int64_t t_create = esp_timer_get_time();
    AeolusContext* ctx = aeolus_create(SAMPLE_RATE, BLOCK_FRAMES);
    const int64_t create_us = esp_timer_get_time() - t_create;

    if (ctx == NULL) {
        ESP_LOGE(TAG, "aeolus_create fallo: sin memoria suficiente");
        return;
    }

    ESP_LOGI(TAG, "aeolus_create: %lld ms", create_us / 1000);
    report_memory("tras crear el motor");

    const int divisions = aeolus_get_division_count(ctx);
    ESP_LOGI(TAG, "divisiones: %d, rangos cargados: %d, IRs: %d",
             divisions, aeolus_get_stop_count(ctx), aeolus_get_reverb_ir_count());

    /* Un solo registro tirado: queremos medir el coste por voz, no el de una
       registracion completa. */
    aeolus_enable_all_stops(ctx, 0);
    aeolus_enable_stop(ctx, 0, 0, 1);
    aeolus_set_volume(ctx, 0.5f);
    aeolus_enable_limiter(ctx, 1);
    aeolus_set_reverb_wet(ctx, 0.0f);   /* la convolucion se mide aparte */

    float* left  = heap_caps_malloc(BLOCK_FRAMES * sizeof(float), MALLOC_CAP_DEFAULT);
    float* right = heap_caps_malloc(BLOCK_FRAMES * sizeof(float), MALLOC_CAP_DEFAULT);

    if (left == NULL || right == NULL) {
        ESP_LOGE(TAG, "sin memoria para los buffers de salida");
        return;
    }

    /* Calentar: la primera pasada arrastra fallos de cache y el rampeo de volumen. */
    render_us(ctx, left, right, WARMUP_BLOCKS);

    /* --- barrido: cuantas voces aguanta --- */

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "notas  voces   us/bloque   x tiempo real   veredicto");
    ESP_LOGI(TAG, "-----  -----  ----------  --------------  ---------");

    /* Un bloque de 64 muestras a 44100 Hz dura este tiempo. */
    const double block_budget_us = 1.0e6 * BLOCK_FRAMES / SAMPLE_RATE;

    for (size_t n = 1; n <= MAX_CHORD; ++n) {
        aeolus_all_notes_off(ctx);
        render_us(ctx, left, right, 16);          /* dejar que se apaguen */

        for (size_t i = 0; i < n; ++i)
            aeolus_note_on(ctx, kChordNotes[i], 1);

        render_us(ctx, left, right, 8);           /* que arranquen los ataques */

        const int blocks = 512;
        const int64_t us = render_us(ctx, left, right, blocks);
        const double per_block = (double) us / blocks;
        const double realtime = block_budget_us / per_block;
        const int voices = aeolus_get_voice_count(ctx);

        ESP_LOGI(TAG, "%5u  %5d  %10.1f  %14.2f  %s",
                 (unsigned) n, voices, per_block, realtime,
                 realtime >= 2.0 ? "holgado" : (realtime >= 1.0 ? "justo" : "NO LLEGA"));

        vTaskDelay(pdMS_TO_TICKS(10));            /* no matar al watchdog */
    }

    /* --- coste de la reverb por convolucion --- */

    aeolus_all_notes_off(ctx);
    render_us(ctx, left, right, 16);
    aeolus_note_on(ctx, 60, 1);
    render_us(ctx, left, right, 8);

    const int64_t dry_us = render_us(ctx, left, right, 256);
    aeolus_set_reverb_wet(ctx, 0.5f);
    render_us(ctx, left, right, 32);
    const int64_t wet_us = render_us(ctx, left, right, 256);

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "reverb por convolucion: seca %.1f us/bloque, humeda %.1f us/bloque (x%.1f)",
             (double) dry_us / 256, (double) wet_us / 256,
             (double) wet_us / (double) dry_us);

    report_memory("al terminar");

    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "presupuesto por bloque a %d Hz: %.1f us", SAMPLE_RATE, block_budget_us);
    ESP_LOGI(TAG, "banco terminado");

    aeolus_all_notes_off(ctx);
    aeolus_destroy(ctx);
    free(left);
    free(right);
}
