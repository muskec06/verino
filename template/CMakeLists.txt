# ESP-IDF project file (ESP32 only; delete it for STM32). Rename the project to yours.
cmake_minimum_required(VERSION 3.16.0)
# Without PROJECT_VER, ESP-IDF runs `git describe`, which fails in a new repository with no commits.
set(PROJECT_VER "0.1.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(verino-app)
