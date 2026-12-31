#pragma once

namespace netbell {

// Why a change was refused: the name of the field that does not fit, as clients know it, or one of
//   "id"       no alarm has this ID
//   "full"     there is no room for another alarm
//   "storage"  the value could not be stored
//   "sound"    there is no sound to play
//   "no_snooze"  the clock cannot start a snooze now
//   "busy"     a file is being uploaded
struct Refusal {
    const char *reason;
};

}  // namespace netbell
