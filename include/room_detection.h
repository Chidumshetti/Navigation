#pragma once

#include "room_config.h"

const RoomConfig *match_room(double measured_hz, double &out_error_pct);
