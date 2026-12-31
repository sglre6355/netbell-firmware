# Alarms

The clock holds up to 50 alarms. The LAN editor shows how many slots are in use. Editing a disabled
alarm leaves it disabled unless you check the box to enable it. The editor sends only fields you
changed. To make another alarm with similar settings, choose 複製, edit the copy and save it.
Cancelling a copy leaves the original alone. For a weekly schedule, 毎日 selects all seven days,
平日 selects Monday to Friday and 週末 selects Saturday and Sunday. You can then adjust individual
days. The list refreshes when another browser or a BLE client makes changes. A refresh leaves an
open editor alone. If the alarm was deleted in the meantime, the editor cannot change or delete
another alarm that took its place.

## Alarm fields

| Field | Values | Default |
|---|---|---|
| Enabled | on, off | on |
| Name | free text, up to 32 characters | empty |
| Time | hour and minute, local time | none, must be set |
| Schedule | once, on one date, or on any set of weekdays | once |
| Paused until | a date, or empty (weekday alarms only) | empty |
| Ring length | 1 to 30 seconds | 30 seconds |
| Pause between rings | 5 to 60 seconds | 30 seconds |
| Number of rings | 1 to 20 | 5 |
| Snooze | on, off | on |
| Snooze time | 1 to 30 minutes | 5 minutes |
| Snoozes allowed | 1 to 10 | 3 |

- "Once" means the next time the clock shows that hour and minute. Work out the date when the alarm
  is set or switched on, and store it. Editing just the name or ring options keeps that date.
- An alarm set for once or for one date turns itself off after it was due. A simultaneous edit
  applies after the alarm goes off, so renaming it leaves it off.
- A paused alarm skips every day before the given date, then carries on by itself.
- At startup the clock skips alarms with invalid saved fields. Other alarms still work, and fields
  added by a newer firmware are ignored after a rollback.

## While an alarm is active

An alarm is active from its first ring until its last ring or snooze is over. With the defaults it
rings for 30 seconds, rests for 30 seconds, and gives up after five rings.

| Action | Effect |
|---|---|
| Press the button, while it rings or rests | The bell stops at once, and the snooze starts. Without a snooze, or with none left, the alarm ends. |
| Press the button during a snooze | The snooze goes on. |
| Choose スヌーズ on the LAN page or send `snooze` over BLE | Start a snooze if one is available. Otherwise leave the alarm and bell alone. |
| Hold the button for 3 seconds, at any of these times | The alarm ends. |
| Turn the slide switch off, or send `stop` | The alarm ends. |

After a snooze the alarm starts again with its full number of rings. The display shows when the
snooze ends. The LAN page offers the configured number of minutes only while another snooze is
available. The button and the network commands share the same allowance.

## Rules

- Only one alarm is active at a time. When another falls due, it replaces the active one and its
  snooze. If several alarms are due at the same instant, the clock shows and rings the one with the
  highest ID. The others skip that occurrence.
- After a backward clock correction, a weekday alarm skips occurrences it has already handled, even
  after a restart. If the last occurrence it remembers is more than 3 days ahead of the corrected
  time, the clock forgets it. An alarm may then ring twice, but a clock that was far ahead cannot
  silence it for weeks. Changing its time or weekdays starts a fresh schedule.
- **A restart or a short power cut does not lose an alarm.** Once the clock knows the time again, an
  active alarm or snooze carries on, and a ring that was due in the last 5 minutes is made up for. A
  ring that was cut off counts as done, so a clock that crashes while ringing does not repeat it
  forever.
- Other missed alarms do not go off later. That covers alarms due more than 5 minutes ago, or while
  the slide switch was off.
- A ring command during an active alarm rings as usual. It neither ends the alarm nor moves its next
  ring.
- A firmware update never restarts the clock during a ring or an active alarm, or in the 10 minutes
  before an alarm. An automatic one also waits until setup mode is over.
