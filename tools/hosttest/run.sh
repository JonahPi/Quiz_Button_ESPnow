#!/bin/sh
# Host test of the light and game logic: no ESP32 needed. CXX = a C++ compiler (default g++).
cd "$(dirname "$0")" || exit 1
mkdir -p out
# LightEngine lives in common.h, which needs the ESP32 SDK: cut the class out.
{ echo '#pragma once'; sed -n '/^class LightEngine {/,/^};/p' ../../include/common.h; } > out/light_engine.h
${CXX:-g++} -std=gnu++17 -DNEO_PIXELS=16 -Istub -Iout -I../../include -I../../src test_light.cpp -o out/test_light && ./out/test_light
