# ESP-IDF project: the libaeolus benchmark.
#
# The target is chosen with `idf.py set-target`; nothing here is tied to a
# board. Only the ESP32-S3 with PSRAM has room for the full engine.

cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(aeolus-bench)
