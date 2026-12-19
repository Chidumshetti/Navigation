#include "room_detection.h"

#include <cmath>
#include "project_config.h"

const RoomConfig *match_room(double measured_hz, double &out_error_pct)
{
    const RoomConfig *best = nullptr;
    double best_abs_err = 1e9;

    for (const auto &room : ROOMS) {
        const double rel_err = (measured_hz - room.target_hz) / room.target_hz;
        const double abs_err = std::fabs(rel_err);
        if (abs_err <= MAX_FREQ_ERROR_RATIO && abs_err < best_abs_err) {
            best_abs_err = abs_err;
            best = &room;
            out_error_pct = rel_err * 100.0;
        }
    }
    return best;
}
