# DQIX Enhanced on Android (test version)

The PC version compiles your ROM into a program on your PC. A phone can't do that, so this version runs the game's code
straight from the ROM with the project's interpreter (`runtime/interp.c`, `runtime/direct.h`). The app has nothing of
the game in it: you add your own ROM on the device.

**Needs** a 64-bit ARM device with Android 10 or newer and OpenGL ES 3.1. A controller (built in, like the Retroid's, or
connected) is assumed; the touch screen is the DS's.

1. Install the APK (the *Android* workflow's result on GitHub, or build it as below).
2. **Add a ROM**: your own USA or European Dragon Quest IX (`.nds`, or a `.zip` with it inside).
3. **Play**. Start + Select, or Back, opens the menu; **View > Single screen** shows one screen. While you name a character, the keyboard is shown whole in every layout: tap it, or use the D-pad.

The buttons go by their letters: A confirms, B goes back, as on the DS and the Retroid. For a controller with the Xbox
order, change them in **Game > Controls**.

Everything this version adds to the picture and the camera is in the menu under **Mods > McChinz Mods** (the name: `OUR_TAB` in
`runtime/menu_items.c`).

**Free camera**: the right stick takes the camera all the way round the hero, and up and down; it stays where you leave it.
Going round is the game's own camera with its limits lifted, so walking goes by it. Battles and scenes keep the game's view, and
it is off while playing with friends. On by default here.

**HD-2D look** (full by default here) lights the whole 3D picture: sun and shadows, textures in relief, glow round
bright things, richer colours, and a miniature's blur in front of and behind the hero (with a switch of its own). It is worked out
from the finished picture's depth, so everything the game draws in 3D gets it. Windows and text are left alone. It needs a 3D
resolution of 2x or more. The picture behind the menu changes as you switch. The light is the game's own hour: golden in
the morning, the sun from the top left by day, low and orange in the evening, the moon from the right at night. Indoors there
is no sun: only what comes through the windows it can find in the walls. Flames, lamps and (after dark) lit windows light what
is near them; dust, leaves, fireflies and embers float about; clouds' shadows drift over the ground. Water (level, blue, and see-through, moving or
outdoors) gets waves, reflections, glitter and foam; there is haze in the distance, low mist in the morning, at night and in caves,
and light in shafts; spells light up the battle. Each has a switch. If a place is taken for the wrong kind, say so in
the same menu (kept in `places.txt`). The log says what it had to work with ("3D look").

A place that is bright by itself (white stone, gold trim) gets less of the lamps, sun and glow, so it doesn't burn out.

**Keep it smooth** (on by default here) gives up detail wherever the graphics can't keep up: first fewer steps in the light and
the water, then a lower 3D resolution; it comes back when there is time to spare. **Show the speed** puts a line at the top:
pictures a second (60 is full speed), then the milliseconds for the game, its 2D, the 3D's drawing calls and the graphics chip,
and the 3D resolution (-1 to -4: how much was given up). Under 16.7 ms is in time. The log has the same figures ("speed:").

**See-through** cuts away what stands between the camera and the hero, except the ground. On by default here. It is only for the hero while he can walk: a scene is left
alone, people are never cut, and a wall with nothing behind it stays.

**Smooth models** (on here by default) rounds the characters' and monsters' angular outlines while the game
runs. It adds no detail the models don't have, and leaves boxes and unlit scenery alone. Turn it off if something looks
swollen or the game slows down.
Blades, spear tips, horns and anything else that ends in a sharp point or edge keep their own shape.

**Smooth scenery** does the same for trunks, pillars, rocks and towers. The ground stays flat, because characters are
placed on it, and so does a wall with a window or sign on it. **Scenery shading** adds soft shade in corners and under things.
Both are on here by default, and have switches of their own.

**Water's Edition** ([Water130](https://github.com/Water130/Dragon-Quest-IX-Waters-Edition)): add the unpatched European
ROM, download the mod's `.xdelta`, then **Apply a patch**. It becomes a second game in the list with a save of its own. The
runtime sees that it needs 8 MB of memory and gives it that. Enemy info, transmog, cheats and the character editor stay
off with it: they know the original game's tables only.

**Not there**: playing with friends far away, updates from inside the game, live code cheats, and controls on the screen
for devices without buttons.

**Problems**: *Export the log* on the first screen.

## Building

```
git clone --depth 1 -b release-2.32.10 https://github.com/libsdl-org/SDL android/SDL
gradle -p android assembleRelease        # JDK 17, Android SDK 34, NDK 26.3.11579264, Gradle 8.7
```

`app/test.keystore` signs every test build, so a new one installs over the old one and keeps the saves. It is public:
it proves nothing about who made an APK.

After changing `wrap.txt`, `hle.txt`, `tags.txt`, `patches.txt` or `config/`: `python3 tools/android/gen_direct.py`.
Tests, all without a ROM: `tests/semantics/run.py`, `tests/direct/run.py`, `tests/android/run.py`.

Licence: GPL-3.0-or-later, like the rest. SDL 2 is under the zlib licence.
