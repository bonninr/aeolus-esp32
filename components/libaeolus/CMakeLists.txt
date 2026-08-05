# ----------------------------------------------------------------------------
#
#  libaeolus como componente de ESP-IDF.
#
#  No se puede usar el CMakeLists de libaeolus tal cual: ESP-IDF impone su
#  propio sistema de componentes (idf_component_register) y no admite un
#  add_subdirectory con targets normales. Asi que aqui se listan las mismas
#  fuentes y se replican las definiciones que necesita el motor.
#
#  BinaryData tiene que generarlo antes scripts/prepare.sh con un binres
#  nativo: el generador corre en la maquina de compilacion, no en el ESP32.
#
#  Copyright (C) 2026 aeolus-core contributors
#  Licensed under GPL-3.0
# ----------------------------------------------------------------------------

set(UPSTREAM "${CMAKE_CURRENT_LIST_DIR}/upstream")
set(GENERATED "${CMAKE_CURRENT_LIST_DIR}/generated")

if(NOT EXISTS "${UPSTREAM}/CMakeLists.txt")
    message(FATAL_ERROR
        "Falta el submodulo components/libaeolus/upstream.\n"
        "Ejecuta: git -c protocol.file.allow=always submodule update --init --recursive")
endif()

if(NOT EXISTS "${GENERATED}/BinaryData.cpp")
    message(FATAL_ERROR
        "Falta ${GENERATED}/BinaryData.cpp.\n"
        "Generalo antes con: scripts/prepare.sh")
endif()

file(GLOB AEOLUS_SOURCES
    "${UPSTREAM}/lib/aeolus/*.cpp"
    "${UPSTREAM}/lib/aeolus/dsp/*.cpp"
)

# libMTSClient se queda fuera: carga el master de afinacion con dlopen, que en
# un microcontrolador no tiene sentido. El motor cae solo a 12-TET.

idf_component_register(
    SRCS
        ${AEOLUS_SOURCES}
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
    # Sin pthreads utiles aqui: Worker ejecuta sus jobs en linea y la
    # convolucion se queda sincrona, igual que en la build WASM.
    AEOLUS_NO_THREADS=1
    # Sin libMTSClient no hay afinacion externa.
    AEOLUS_NO_MTS=1
    # El pool por defecto (512 voces) pide ~158 MB solo en existir, porque cada
    # Voice reserva un segundo entero de DelayLine. 24 voces son ~8 MB, que es
    # lo que cabe en la PSRAM de un S3 dejando sitio para las ondas.
    AEOLUS_MAX_VOICES=24
    # El retardo real es medio periodo del fundamental (~1400 muestras como
    # mucho); el segundo entero que reserva el original sobra 30 veces.
    AEOLUS_VOICE_DELAY_SAMPLES=2756
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    # La tabla de IRs inicializa miembros size_t desde los `const int` de
    # BinaryData. GCC solo avisa, pero ESP-IDF compila con -Werror en algunas
    # configuraciones.
    -Wno-narrowing
    -Wno-unused-variable
    -Wno-unused-but-set-variable
)
