#pragma once

namespace netbell {

// Why a change was refused: the name of the field that does not fit, as clients know it, or one of
//   "id"       no alarm has this ID
//   "full"     there is no room for another alarm
//   "storage"  the value could not be stored
struct Refusal {
    const char *reason;
};

}  // namespace netbell
