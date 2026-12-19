#pragma once

#include <cstddef>
#include <cstdint>
#include "room_audio.h"

struct RoomConfig {
    int id;
    const char *name;
    double target_hz;
    const uint8_t *audio_pcm;
    size_t audio_len;
};

static constexpr RoomConfig ROOMS[] = {
    {1, "Room 1",  6800.0, ROOM1_PCM, ROOM1_PCM_LEN},
    {2, "Room 2",  2400.0, ROOM2_PCM, ROOM2_PCM_LEN},
    {3, "Room 3",  4800.0, ROOM3_PCM, ROOM3_PCM_LEN},
    {4, "Room 4", 10000.0, ROOM4_PCM, ROOM4_PCM_LEN},
};
