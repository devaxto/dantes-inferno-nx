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

## Still to attach

The Switch renderer draws with deko3d. The Quest needs the game's frame in Vulkan, then `dante_xr::present`.
The camera hook has to find Dante's view in the recompiled Title Update 2 code and call
`dante_vr::note_rendered_from_head` after `head_camera`. Until that hook runs, every frame stays on the
theater screen, including menus and movies.
