# Dante's Inferno on Meta Quest 3 and 3S

Native VR target for the same game as the Switch port. The headset build reuses the Quest shape already
working in [SplatQuest](https://github.com/cpstest-tech/SplatQuest): OpenXR, a frame thread at the display
rate, theater mode on a virtual screen, and first person once the camera is the head.

Nothing from the game is in this folder. A playable build still needs your own Xbox 360 copy and Title
Update 2, the same files as the Switch NRO. The recompiled code is generated on your computer and is not
committed.

## What is here

| Piece | Role |
| --- | --- |
| `src/quest_xr.cpp` | OpenXR session, Vulkan created by the runtime, theater quad, first-person projection |
| `src/vr_view.cpp` | First person only while a camera hook marks the frame as rendered from the head; otherwise the theater screen |
| `src/vr_math.h` | Head pose to eye position, theater screen placement |
| `src/quest_pad.h` | Touch controllers to the Xbox pad. Right stick stays the dodge |
| `src/quest_probe.cpp` | Headset probe with no game data: a frame in first person, or on the theater screen |

Both eyes currently receive the same image. SplatQuest is in the same state: stereo depth is still open there.

`DANTE_VR_VIEW=theater` forces the screen. The default asks for first person.

## Probe

The probe needs no game files. It opens an immersive session on Quest 3 or 3S and logs `XR_FRAME_READY`.

```sh
quest/tools/build_probe.sh
adb install -r quest/out/dante-quest-probe.apk
adb logcat -s DanteQuest:V
```

Host checks, no headset:

```sh
cmake -S quest -B quest/out/host -DDANTE_QUEST_HOST_TESTS=ON
cmake --build quest/out/host
./quest/out/host/quest_vr_tests
```

## Game

The Quest runtime is Hell's Gate 0.8.8, the revision that already builds for Android arm64 with Vulkan.
That tree has no license file, so the build fetches it and does not copy it into this repository.
`quest/tools/patch_runtime.py` then hooks the fetched ReXGlue presenter: each 1280x720 guest frame is
copied into the OpenXR swapchain. Touch controllers are attached as an Xbox pad. The right stick stays
the dodge.

The APK pack step needs Android build-tools 35. The d8 in build-tools 34 crashes on the SDL classes.

```sh
quest/tools/build_game.sh
quest/tools/build_game.sh /path/to/game
adb install -r quest/out/dante-quest.apk
```

Without the game folder the same command builds the status APK. On the headset it shows the copy path
and opens the OpenXR session.

Put `default.xex`, `default.xexp` and the disc files in
`Android/data/com.devaxto.dantequest/files/game/` on the headset.

Until a camera hook calls `dante_vr::note_rendered_from_head`, every frame stays on the theater screen,
including menus and movies. Both eyes receive the same image.
