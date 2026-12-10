# Card writer (fork esp32-watch): a tiny app that writes files on the watch's microSD over the
# USB cable, without taking the card out. See README.md. Only ESP-IDF components.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(sdwriter)
