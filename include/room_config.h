#pragma once

#include <cstddef>
#include <cstdint>
#include "room_audio.h"

struct RoomConfig {
    int id;
    int floor_id;
    const char *name;
    double target_hz;
    const uint8_t *audio_pcm;
    size_t audio_len;
};

enum class NavigationDirection {
    Straight,
    Left,
    Right,
    Arrive,
};

struct NavigationInstruction {
    NavigationDirection direction;
    const char *text;
};

struct NavigationRoute {
    int floor_id;
    int from_room_id;
    int to_room_id;
    size_t instruction_count;
    const NavigationInstruction *instructions;
};

struct FloorConfig {
    int id;
    const char *name;
};

static constexpr RoomConfig ROOMS[] = {
    {1, 1, "Room 1",  6800.0, ROOM1_PCM, ROOM1_PCM_LEN},
    {2, 1, "Room 2",  2400.0, ROOM2_PCM, ROOM2_PCM_LEN},
    {3, 1, "Room 3",  4800.0, ROOM3_PCM, ROOM3_PCM_LEN},
    {4, 1, "Room 4", 10000.0, ROOM4_PCM, ROOM4_PCM_LEN},
};

static constexpr FloorConfig FLOORS[] = {
    {1, "Ground Floor"},
};

// Change CURRENT_FLOOR_ID to customize navigation for another floor.
static constexpr int CURRENT_FLOOR_ID = 1;

static constexpr NavigationInstruction ROUTE_1_TO_2[] = {
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_2_TO_1[] = {
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_1_TO_3[] = {
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_3_TO_1[] = {
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_1_TO_4[] = {
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_4_TO_1[] = {
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_2_TO_3[] = {
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_3_TO_2[] = {
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_2_TO_4[] = {
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_4_TO_2[] = {
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_3_TO_4[] = {
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Right, "Turn right"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationInstruction ROUTE_4_TO_3[] = {
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationRoute NAVIGATION_ROUTES[] = {
    {1, 1, 2, 3, ROUTE_1_TO_2},
    {1, 2, 1, 3, ROUTE_2_TO_1},
    {1, 1, 3, 3, ROUTE_1_TO_3},
    {1, 3, 1, 3, ROUTE_3_TO_1},
    {1, 1, 4, 3, ROUTE_1_TO_4},
    {1, 4, 1, 3, ROUTE_4_TO_1},
    {1, 2, 3, 3, ROUTE_2_TO_3},
    {1, 3, 2, 3, ROUTE_3_TO_2},
    {1, 2, 4, 3, ROUTE_2_TO_4},
    {1, 4, 2, 3, ROUTE_4_TO_2},
    {1, 3, 4, 3, ROUTE_3_TO_4},
    {1, 4, 3, 3, ROUTE_4_TO_3},
};
