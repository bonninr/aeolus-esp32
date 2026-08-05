# Proyecto ESP-IDF: banco de medida de libaeolus.
#
# El target se fija con `idf.py set-target`; no se ata aqui a ninguna placa.
# Solo el ESP32-S3 con PSRAM tiene margen para el motor completo.

cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(aeolus-bench)
