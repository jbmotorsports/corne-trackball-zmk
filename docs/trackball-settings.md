# Trackball settings

The Trackball Settings layer is layer 5. Hold the left-middle thumb (physical
position 37, Lower) and right-middle thumb (physical position 40, Raise)
together to activate it. The combo uses momentary layer activation and remains
active until both thumbs are released. Pressing either thumb alone retains its
existing Lower or Raise action; those individual actions may be delayed by the
50 ms combo window.

On layer 5, the top-row right-hand keys adjust the persistent settings:

| Key | Action |
| --- | --- |
| Y | Decrease scroll sensitivity: 25%, 15%, 10%, 5% |
| U | Increase scroll sensitivity: 5%, 10%, 15%, 25% |
| I | Rotate trackball orientation 90 degrees counterclockwise |
| O | Rotate trackball orientation 90 degrees clockwise |

Defaults are 25% scroll sensitivity and 0-degree orientation. Settings are
stored by Zephyr Settings and restored during startup. Sensitivity scales only
trackball movement used for scrolling; orientation affects both cursor and
scroll movement. In Scroll mode, the orientation transform runs before the
XY-to-wheel mapper, then sensitivity scaling runs on wheel events. Values are
written only when a key changes the selected setting. Sensitivity uses
fractional remainder accumulation at all presets.

If ZMK Studio has saved keymap edits on the keyboard, they can override the
compiled layer 5 bindings. Check the layer after flashing and reassign the
settings keys in Studio if necessary. Restoring stock settings also clears
other saved Studio keymap customizations.
