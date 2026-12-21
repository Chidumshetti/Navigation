#pragma once

#include <cstddef>
#include <cstdint>
#include "room_config.h"

void init_speaker_output();
void speaker_announce_room(const RoomConfig &room);
void speaker_announce_direction(NavigationDirection direction, const char *text);
void speaker_announce_proximity(int32_t raw_avg);
void speaker_announce_destination_reached();
