#pragma once

#include <cstddef>

// Camera values are shared by memory readers and geometry computations.
struct GameCamera { float matrix[16]; float position[3]; };

// The isolated scene fixture stores this record directly in test-camera.bin.
static_assert(sizeof(GameCamera) == 76, "camera record size");
static_assert(offsetof(GameCamera, position) == 64, "camera position offset");
