#pragma once

#include <stdint.h>

#define DASHX_LAUNCH_MAGIC UINT32_C(0x31584C44)

typedef struct {
    uint32_t magic;
    char path[512];
} DashxLaunchRequest;
