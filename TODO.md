# Linux port status

## Working now

- `BurnoutPC` builds and links natively with CMake/Clang on the `linux` branch.
- `B5Render=dxvk` selects native DXVK; `B5Render=native` retains the in-tree Vulkan fallback.
- DXVK creates the D3D9 device and renders real 3D game scenes, GUI, world geometry, and vehicle/prop submissions.
- Retail and official platform-4 assets are staged, including GUI Apt, FSM, shaders, vehicles, wheels, world textures, collision lists, and all `TRK_UNIT` zone bundles.
- Case-insensitive path lookup works for Win32 and FFmpeg movie paths.
- The bundled FFmpeg includes EA demuxing and VP6/XMA decoding; three-strip VP6 movies prepare successfully.
- `INTRO.VP6` is temporarily replaced with the short EA HD clip; the long clip is preserved as `INTRO_ORIGINAL.VP6`.
- EAThread layout assertions match across the library and game objects. Recursive mutex release and repeated thread-wrapper registration are corrected.
- `WORLDCOL.BIN` supplies all 396 collision lists. World streaming reaches thousands of mesh submissions.

## Current blockers

1. The default parallel dispatch path reads `DispatchThreadInputBuffer` without a read lock. Use `BRN_FRAME_PARALLEL=0` until synchronization is fixed.
2. Serial gameplay reaches car select and the intro finishes. The sound command-ring overflow is fixed: SDL audio is initialized, the DAC callback remains installed after opening, and 1024-frame SDL callbacks are split into 256-frame RWAC packets. The trace shows `device_open=1`, real consumer passes, and `cursor=0`.
3. Early loading/presentation can show a noisy framebuffer band and black fullscreen overlays. Later runs render real scenes and the car-select screen, but visual output is not yet consistently correct.
4. FFmpeg reports XMA spectral-RLE warnings during audio decoding. Movie audio now starts and the intro finishes, but those decoder warnings still need review.
5. Normal Linux exits bypass DXVK/MangoHud static teardown; assertion-triggered diagnostics still need separate cleanup.

## Next steps

1. Stabilize the full car-select-to-driving transition and check for later audio, resource, or rendering failures.
2. Fix dispatch input-buffer read/write locking and re-enable parallel frames only after serial gameplay is stable.
3. Review XMA decoder warnings and restore the original long intro after movie/audio transitions are reliable.
4. Compare stable gameplay frames for remaining artifacts and correct presentation/render-state issues.
5. Investigate clean DXVK teardown separately from in-game failures.
6. Update documentation and commit/push only after a fresh user request.

## Verification commands

```sh
cmake --build build-linux-pc --parallel 8 --target BurnoutPC
cd build-linux-pc
B5Render=dxvk BRN_FRAME_PARALLEL=0 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy ./BurnoutPC -skipvideos
```

The executable must run from `build-linux-pc` so it can find its converted data. `BrnGame.log` and native stderr backtraces remain the primary diagnostics. The current run is intentionally allowed to continue until its natural crash; no timeout is required.
