# Clock faces

The clock can have any number of faces, like a smartwatch. The user picks one in the settings. Two
come with the first version:

| ID | Face |
|---|---|
| `analog` (default) | Hands for hours, minutes and seconds on a classic dial |
| `digital` | Large digits, with weekday and date |

Both also show the next alarm, the end of a snooze, and when the slide switch is off.

## Who draws what

- **A face draws only the clock.** It gets everything it shows as plain data, and never talks to
  Wi-Fi, the settings or the hardware.
- **The firmware draws everything else** on a layer above the face: warnings, the name of an active
  alarm, setup mode and update progress. It also shows `--:--` instead of the face while the time is
  unknown. Every face therefore gets these for free and always has a valid time. The texts of this
  layer appear 90 to 185 pixels from the top, so keep the texts of a face out of that area.

## Interface

Drawing uses LVGL 9. The names below are a guide, the split of duties is what matters.

```cpp
struct FaceData {                          // read-only for faces
    std::tm now;                           // local time, always valid
    std::optional<NextAlarm> next_alarm;   // time and name
    std::optional<std::tm> snooze_until;
    bool ringing;
    bool switch_on;
};

class ClockFace {
public:
    virtual ~ClockFace() = default;                // frees timers and styles, not the widgets
    virtual void create(lv_obj_t *parent) = 0;     // builds the widgets once
    virtual void update(const FaceData &data) = 0; // every second and on any change
};

struct FaceEntry {
    const char *id;                        // saved in the settings, never changes
    const char *name;                      // shown to the user
    std::unique_ptr<ClockFace> (*make)();
};
```

- All faces are listed in one table of `FaceEntry`.
  **Adding a face means one new source file and one line in that table.** The LAN page and BLE build
  their list of choices from it.
- Only the selected face exists in memory. Changing the face takes effect at once, without a
  restart. The firmware deletes the widgets under `parent` first, then the face object.
- All calls come from the LVGL task, so a face needs no locks.
- If the saved ID is not in the table, for example after an update removed a face, use the first
  entry.
- `parent` is 480×480 pixels, but only the circle inside it is visible.
- Faces are part of the firmware image, so their pictures and fonts count towards its size.
