# GTA6-FM for VISE (PC)

A port of the PS5 GTA6-FM payload to a VISE plugin for GTA VI 1.0.2.1 on PC runners.
It plays internet radio (MP3 streams over http or https) or your own music
(mp3 / flac / wav / ogg) while you drive.

## Install

1. Copy `plugins/gta6-fm.asi` into the `plugins/` folder next to your runner `.exe`
   (the same folder that holds `vise-menu.asi`).
2. Start the game once. The plugin creates `plugins/gta6-fm/` with:
   - `radio.ini`: settings and key bindings
   - `stations.txt`: one `Name=URL` per line
   - `music/`: put your own music here (sub-folders are fine)
   - `radio.log`: what the plugin did (the same lines also appear in `vise.log`)
3. Restart the game after adding music or stations.

## Controls (defaults, change them in radio.ini)

| Action | Keyboard | Controller |
| :--- | :--- | :--- |
| Custom radio on / off (hotkey mode) | F8 | (unset) |
| Pause / play | Pause | RB + X |
| Next track | End | RB + A |
| Previous track (restarts the song if >3 s in) | Home | RB + B |
| Next station | Page Down | LB + D-Pad Up |
| Previous station | Page Up | LB + D-Pad Down |
| Volume up / down | `]` / `[` | |
| Radio wheel probe (writes to radio.log) | F7 | RB + Back |

On an internet station, next/previous track switches station instead.

The music plays only while you're in a vehicle. It pauses when you get out or when the
game window isn't focused.

## Modes

- `mode=wheel` (default): adds a **Custom** station to the radio wheel as its own, separate station.
  - It has its own name/logo record and its own text label (the game's text lookup is hooked for
    that one label only), so no other station's name, logo or text is changed. If a hidden station
    such as Thrillbilly Mud Club Radio unlocks later, it shows up normally next to Custom.
  - `station_name=` sets the name; `station_icon=` picks a logo (`0` = default, `1`-`22` = the logo of
    that wheel station, copied).
  - The other stations keep their order; Custom is inserted after the last wheel station.
- `mode=hotkey`: no wheel entry. Use the toggle; the car radio is muted while Custom is on.
- `mode=radio_off`: Custom plays whenever the radio wheel is set to OFF.

Pause / track buttons only act while Custom is playing, so they don't clash with the game's own
radio controls. After loading a save, the plugin tunes your car back to Custom if that was your last choice
(remembered in `plugins/gta6-fm/state.ini`, along with Custom's music source).

Custom pauses when you pause the game, get out of the vehicle, or alt-tab.

## How this differs from the PS5 version

The PS5 payload cloned a real station into the radio wheel using hard-coded PS5 eboot addresses.
PC runners run the Xbox build of 1.0.2.1, where those addresses don't match, so this port uses
VISE's verified natives instead. As a result there's no "Custom" entry with its own icon on the wheel
(use `mode=radio_off` for a wheel-driven setup), and the now-playing text goes to the log
instead of the radio wheel.

## Not yet confirmed in-game

- Whether `_SET_ENTITY_RADIO_VOLUME(vehicle, 0.0, true)` actually silences the car radio. Its
  result is logged. If the game radio still plays, use `mode=radio_off`.
- The radio OFF hash (`077E9145`). In `radio_off` mode every station change is logged with
  its hash, so check `radio.log` if OFF doesn't start Custom.
