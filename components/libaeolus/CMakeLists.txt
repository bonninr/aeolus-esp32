# ----------------------------------------------------------------------------
#
#  libaeolus as an ESP-IDF component.
#
#  libaeolus's own CMakeLists cannot be reused directly: ESP-IDF imposes its
#  component system (idf_component_register) and will not take an
#  add_subdirectory of ordinary targets. So the same sources are listed here.
#
#  Everything else comes from include/aeolus_config.h, which detects
#  ESP_PLATFORM and selects the embedded profile on its own: no threads, MTS
#  stubbed out, a trimmed voice pool and a shortened per-voice delay. Override
#  an individual knob below only to deviate from that profile.
#
#  BinaryData has to be generated beforehand by scripts/prepare.sh using a
#  native binres: the generator runs on the build machine, not on the ESP32.
#
#  Copyright (C) 2026 aeolus-core contributors
#  Licensed under GPL-3.0
# ----------------------------------------------------------------------------

set(UPSTREAM "${CMAKE_CURRENT_LIST_DIR}/upstream")
set(GENERATED "${CMAKE_CURRENT_LIST_DIR}/generated")

if(NOT EXISTS "${UPSTREAM}/CMakeLists.txt")
    message(FATAL_ERROR
        "Missing submodule components/libaeolus/upstream.\n"
        "Run: git -c protocol.file.allow=always submodule update --init --recursive")
endif()

if(NOT EXISTS "${GENERATED}/BinaryData.cpp")
    message(FATAL_ERROR
        "Missing ${GENERATED}/BinaryData.cpp.\n"
        "Generate it first with: scripts/prepare.sh")
endif()

file(GLOB AEOLUS_SOURCES
    "${UPSTREAM}/lib/aeolus/*.cpp"
    "${UPSTREAM}/lib/aeolus/dsp/*.cpp"
)

# No convolution reverb on the chip. It is a partitioned-FFT engine whose cost
# is a spike inside the audio callback rather than an average, and the impulse
# responses are the bulk of the data. SimpleReverb - eight combs and four
# allpasses per channel - costs a fixed handful of operations per sample.
# Dropping the sources as well as the calls is what actually removes them:
# guarding the call sites alone still compiles and links the whole convolver.
list(REMOVE_ITEM AEOLUS_SOURCES
    "${UPSTREAM}/lib/aeolus/dsp/convolver.cpp"
    "${UPSTREAM}/lib/aeolus/dsp/fft.cpp"
)

idf_component_register(
    SRCS
        ${AEOLUS_SOURCES}
        # The stub, not libMTSClient.cpp: the real client reaches the tuning
        # master through dlopen. Both define the same symbols, so exactly one
        # of them may be in the build.
        "${UPSTREAM}/lib/aeolus/mts/libMTSClient_stub.cpp"
        "${UPSTREAM}/lib/juce_slim/juce_slim.cpp"
        "${UPSTREAM}/src/aeolus_c_api.cpp"
        "${GENERATED}/BinaryData.cpp"
    INCLUDE_DIRS
        "${UPSTREAM}/include"
        "${UPSTREAM}/lib"
        "${GENERATED}"
    REQUIRES
        esp_timer
)

target_compile_definitions(${COMPONENT_LIB} PUBLIC
    AEOLUS_MULTIBUS_OUTPUT=0
    AEOLUS_NO_CONVOLUTION=1
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    # ESP-IDF builds with -Werror=all. The DSP sources are kept byte-identical
    # to the original plugin, so warnings in them are not ours to fix and must
    # not fail the build. They have to be listed one by one: a bare -Wno-error
    # does not undo a -Werror=<warning>, which is what -Werror=all expands to.
    -Wno-error=reorder                  # engine.h member init order
    -Wno-error=narrowing                # IR table: BinaryData's const int -> size_t
    -Wno-error=maybe-uninitialized
    -Wno-error=sign-compare
    -Wno-error=class-memaccess
    -Wno-error=parentheses
    -Wno-error=misleading-indentation
    -Wno-narrowing
    -Wno-unused-variable
    -Wno-unused-but-set-variable
)
