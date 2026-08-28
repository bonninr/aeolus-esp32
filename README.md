# aeolus-esp32

A benchmark harness for [libaeolus](https://github.com/bonninr/libaeolus) on the
ESP32: **how many voices the engine sustains on real silicon, and how much
memory it costs**.

It is deliberately **not a synthesiser yet**. There is no I2S output. Before
investing in a full port there is an unanswered question — whether the CPU is
enough — and putting audio in the middle would only add variables to something
we do not yet know is viable.

```
libaeolus  ──►  aeolus-wasm  ──►  aeolus-web
    │            component         application
    └────────►  aeolus-esp32
                benchmark harness (this one)
```

## What it measures

At startup, over the serial port:

- Free internal memory and PSRAM, before and after creating the engine.
- How long `aeolus_create()` takes (it generates the wave for every pipe).
- A sweep from 1 to 12 notes: microseconds per 64-sample block and the
  **factor over realtime**, with a verdict per row.
- The cost of the convolution reverb, dry against wet.

The budget is fixed: a 64-sample block at 44.1 kHz lasts **1451 µs**. Anything
beyond that does not make it.

## Use

```bash
git -c protocol.file.allow=always submodule update --init --recursive
scripts/setup-idf.sh          # first time only: installs ESP-IDF 5.3
source ~/esp/esp-idf/export.sh
scripts/prepare.sh 4          # resource set with 4 ranks
idf.py set-target esp32s3
idf.py build flash monitor
```

If you already have ESP-IDF 5.3 with the esp32s3 toolchain, skip
`setup-idf.sh`. On Ubuntu 20.04 that script solves two things: `python3-venv`
is missing (install it with apt first), and ESP-IDF 5.3 ships an `esptool`
that demands `argcomplete>=3`, which in turn wants Python 3.9+ — it pins it
back to 4.7.0, which does not have that dependency.

`scripts/prepare.sh` does what the ESP-IDF build cannot: it compiles `binres`
natively (the generator runs on the build machine, not on the chip) and
assembles a reduced resource set. The argument is the number of ranks.

Needs ESP-IDF v5.3 or newer and Python 3.

## Why trimming is necessary

Numbers measured on the desktop with the real engine, before touching
anything:

| Configuration | RSS |
|---|---|
| 85 ranks, real IRs, 512 voices | **306 MB** |
| 5 ranks, real IRs, 512 voices | 219 MB |
| 5 ranks, minimal IRs, 512 voices | 190 MB |
| 1 rank, minimal IRs, 512 voices | 187 MB |
| 1 rank, minimal IRs, **64 voices** | **29 MB** |

The fixed cost **was not the reverb: it was the voice pool**. Every `Voice`
reserves a `DelayLine` a full second long (176 KB) and the pool is 512 of them
— roughly 158 MB spent merely existing, whatever stops are drawn.

And that delay exists so the attack *chiff* sounds ahead of the harmonic: it is
half a period of the fundamental, **at most ~1400 samples**. A whole second
overshoots by thirty times.

Hence the three levers this repository uses, all of them in libaeolus and all
defaulting to the original value (the core's golden test still passes):

| Lever | Here | Saving |
|---|---|---|
| `AEOLUS_MAX_VOICES` | 24 (from 512) | ~170 MB |
| `AEOLUS_VOICE_DELAY_SAMPLES` | 2756 (from 44100) | 4.3 MB at 24 voices |
| `AEOLUS_DATA_DIR` | `data-min/` | the models are 16 KB each |

With all three, the same configuration that goes to the chip measures
**13.5 MB natively**, of which some 3-4 MB is desktop process overhead. It
should fit in an ESP32-S3's 8 MB of PSRAM, but the bench is what would say so.

**Flash was never the problem.** The pipe models are 16 KB each; what took the
room was the 10 impulse responses, 6.6 of the 9.4 MB. Here they are replaced by
minimal impulses: `engine.cpp` references them by symbol and they cannot be
removed without touching the source, but shrinking them leaves the convolver at
its minimum.

## The honest expectation about the CPU

On this desktop, the chip's configuration runs at **27.7× realtime** (150 s of
audio in 5.41 s) with a five note chord.

An ESP32-S3 at 240 MHz is, conservatively, somewhere between 50× and 150×
slower than a modern desktop core at scalar floating point. That projects to
**0.18×–0.55× realtime**: most likely it does **not** keep up with five voices,
and manages one or two.

## Status: the bench has never run

The firmware builds and flashes, PSRAM comes up (8 MB, octal mode, memory test
OK), but the application panics before `app_main` is ever reached:

```
Guru Meditation Error: Core 0 panic'ed (LoadProhibited)
Backtrace: vTaskSwitchContext ← _frxt_dispatch ← xPortStartScheduler
```

It dies on the scheduler's **first context switch**, walking `pxReadyTasksLists`
and reading a `pxStack` that is null. What is known:

- The heap is intact at that moment — 373 KB free internal, 320 KB largest
  block, integrity check clean.
- Static constructors allocate nothing: probes bracketing them report identical
  numbers.
- It only needs libaeolus to be **linked**, not executed.

Ruled out: sdkconfig (a hello_world with the identical configuration runs),
stack sizes, stacks in PSRAM, cache line size, `.data`/`.rodata` size, and
symbol overrides.

The likely reading is that this is not a tuning problem. The linked binary
drags in `juce::DynamicObject` and `std::ctype_byname<wchar_t>` static
initialisers, from libaeolus's preset and orchestration layer — desktop C++
inside a microcontroller. The DSP core itself is clean, plain C++ with no JUCE;
the port that would work is one that cuts the preset layer and keeps
`rankwave`, `voice`, `stop`, `simd` and `dsp/`.

So the CPU question this repository exists to answer **is still open**. A
quad-core Cortex-A53/A55 board at around $15 runs the engine unmodified today,
which is where the effort went instead.

## Board

The target is not fixed here: it is chosen with `idf.py set-target`. But only
the **ESP32-S3 with PSRAM** has any room — the classic ESP32 has neither the
memory nor the FPU to try seriously.

## What it leaves out, and why

- **No I2S output**: it measures against a buffer. Audio arrives when there is
  known to be CPU to generate it.
- **No libMTSClient**: it loads external tuning with `dlopen`. The engine falls
  back to 12-TET on its own.
- **No threads**: `AEOLUS_NO_THREADS=1`, same as the WASM build. Convolution
  stays synchronous.
- **Optionally no convolver**: `AEOLUS_NO_CONVOLUTION` compiles it out and
  leaves the algorithmic reverb, taking the image from 535 KB to 449 KB.

## Licence

GPL-3.0, inherited from libaeolus.
