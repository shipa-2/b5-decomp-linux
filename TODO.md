# Linux port status

## Working now

- `BurnoutPC` builds and links natively with CMake/Clang on the `linux` branch.
- Native DXVK is the default renderer; `B5Render=native` explicitly selects the experimental in-tree Vulkan backend.
- DXVK creates the D3D9 device and renders real 3D game scenes, GUI, world geometry, and vehicle/prop submissions.
- The user-confirmed native Vulkan run displayed the Paradise City DMV artwork and text, streamed the world, created more than 100 pipelines, and exited normally. The menu was still absent and colors/composition were incorrect.
- Retail and official platform-4 assets are staged, including GUI Apt, FSM, shaders, vehicles, wheels, world textures, collision lists, and all `TRK_UNIT` zone bundles.
- Case-insensitive path lookup works for Win32 and FFmpeg movie paths.
- The bundled FFmpeg includes EA demuxing and VP6/XMA decoding; three-strip VP6 movies prepare successfully.
- `INTRO.VP6` is temporarily replaced with the short EA HD clip; the long clip is preserved as `INTRO_ORIGINAL.VP6`.
- EAThread layout assertions match across the library and game objects. Recursive mutex release and repeated thread-wrapper registration are corrected.
- `WORLDCOL.BIN` supplies all 396 collision lists. World streaming reaches thousands of mesh submissions.
- Fixed the Linux EAThread infinite barrier wait: `kTimeoutNone` now uses `pthread_cond_wait` instead of passing its invalid sentinel nanoseconds to `pthread_cond_timedwait`. The old path returned `EINVAL` immediately, so the dispatch worker free-ran, causing parallel-only slowdown, duplicate dispatches, buffer recycling, and profiling assertions. A native CPU regression blocked for the full 50 ms before release and passed 256 further cycles. The temporary read-lease and GPU-publication workarounds were removed; original frame ownership is restored.
- Rebuilt the four loading-screen DDS files with the new C++ `tools/decode_x360_dxt5.cpp`. The noise band was baked into `car.dds`: ARTIST addresses had been applied to a different USA executable. Correct USA VAs are arrow `0x828ADF00`, car `0x828B1F00`, English text `0x82AB1F00` (512x128 source placed at destination row 29 in a 512x512 texture), and box `0x82AC1F00`. Offline decoded-image checks passed, and the user confirmed the corrected city/loading artwork in-game. The text offset now matches the renderer's rows-29..86 sampling window.
- Checked the original BurnoutDecomp repository: `dev` has no new commits beyond our base. The local `x360` branch was fast-forwarded by 189 commits to upstream `e5095ecbd`; most of that work is X360 byte matching and cannot be merged wholesale into PC Linux. Ported the compatible prop-streaming reset fix from `648c38154`: `mbResetPropPosition` now clears the target zone list so stale loaded zones unload one per frame. The Linux build passes.
- The normal `build-linux-pc/BurnoutPC` is now compiled with `-O2 -g` and assertions retained. The previous unoptimized executable is preserved as `BurnoutPC-DebugO0`; `BurnoutPC-O2` is an older staged binary and is no longer the preferred test executable.
- A user DXVK run with `BRN_FRAME_PARALLEL=1` lasted 12 minutes 45 seconds through loading, free roam, races and map use. This validates the barrier fix in real gameplay, but is not yet the requested multi-hour soak.

## Stabilization after the 12-minute run

- The terminal crash was a failed RWAC sample-player allocation followed by a secondary segfault in `Allocator::SortedDump`. Resident memory had plateaued near 875 MiB, so this was the fixed sound heap, not host-memory exhaustion. The failing allocation reported 1,883,254 live user bytes.
- Bank 24 (`Rwac`) now has twice the host backing capacity because its console budget is sized for 32-bit plugin/voice objects. The original memory-map data remains unchanged. Both optimized builds pass; extended gameplay verification is pending.
- The SDL output now handles non-finite mixer samples like the Windows output: NaN/infinity becomes silence instead of being cast directly to full-scale 16-bit PCM. This is a confirmed Linux divergence and a plausible cause of the random loud screeches, but the audible result still needs a user run.
- Fixed `MapTransform::IsWithinViewport`: its old disjunction returned true for every coordinate and broke pending race-checkpoint icon selection. A native production-code smoke test passed centre, all corners, four outside directions, expanded margins and a world/device round trip. The reported map-versus-world offset is not yet explained; the map artwork and icons currently use the same transform, so capture a screenshot if it persists.
- Repetitive props, culling and Lion particle logs are now opt-in with `BRN_PROP_DIAG=1` and `BRN_LIONFX_DIAG=1`. Allocator OOM diagnostics remain unconditional. This removes the multi-hundred-thousand-line log spam seen in `fullrun_1` without hiding fatal diagnostics.

## Current blockers

1. The RWAC capacity, SDL non-finite-sample and race-icon viewport fixes need a fresh user gameplay run. Multi-hour stability remains unverified.
2. If the map still appears spatially offset from race points or the player, capture the full map/minimap and the corresponding world location. The log alone does not establish an artwork offset versus an icon-coordinate error.
3. FFmpeg reports XMA spectral-RLE warnings during audio decoding. Movie audio now starts and the intro finishes, but those decoder warnings still need review.
4. Normal Linux exits bypass DXVK/MangoHud static teardown; assertion-triggered diagnostics still need separate cleanup.
5. Publishing the synchronized `x360` branch to the fork was rejected because its history updates `.github/workflows/publish-objdiff.yml` and the current GitHub credential lacks the `workflow` scope. The local branch is fully updated; no permission bypass was attempted.

## Performance bring-up

- Current display settings are 1920x1080, `VSync=1`, and decoupled 60 Hz simulation. VSync intentionally targets the display cadence; it is not an uncapped performance measurement.
- `build-linux-pc` and `build-linux-pc-o2` both use `-O2 -g` while retaining assertions. Use the normal `build-linux-pc/BurnoutPC` for regular runs; `BurnoutPC-DebugO0` preserves the previous unoptimized executable for diagnostics.
- User profile captures confirm a large O2 improvement at the same VSync-capped 60 FPS: update 8.725 -> 2.488 ms, mesh preparation 2.624 -> 0.359 ms, world rendering 3.482 -> 0.833 ms, and environment maps 1.861 -> 0.479 ms. Frames over 20 ms fell from 64/7001 (0.914%) to 2/3945 (0.051%); p99 interval improved from 19.876 to 17.723 ms. Mean present wait grew from 7.048 to 13.977 ms because the optimized build finishes work earlier and waits for VSync.
- The two O2 frames over 20 ms were isolated: one 25.422 ms composite stall and one 25.817 ms simulation stall. Their cause is not yet established; average FPS is no longer the limiting metric.
- Making optimized linking reliable required real out-of-line Linux `RtlInitializeCriticalSection`, `RtlEnterCriticalSection`, and `RtlLeaveCriticalSection` definitions. The Debug link previously depended on incidental weak inline emissions.
- General occlusion culling is disabled by default. Its blocking query path is not the explanation for the current default frame times.
- `BRN_FRAME_PROFILE=1 BRN_FRAME_COARSE=1` writes `BurnoutPC.frames.csv` on orderly shutdown. Compare active frame work against total intervals and inspect update, dispatch, resource, render, and present columns before optimizing a suspected subsystem. The new C++ `tools/frame_time_stats.cpp` summarizes mean FPS, p95/p99 intervals, subsystem costs, and the slowest frames; its synthetic CSV check passes.

## Native Vulkan migration plan

Native DXVK remains the reference and default renderer. The in-tree Vulkan backend is experimental; use it for targeted bring-up rather than duplicating DXVK feature work. The D3D9 layer retains constants, render states, declarations, textures, vertex/index buffers, and SPIR-V translated via `libvkd3d-shader`.

1. **Stabilize the current path:** rerun DXVK with parallel frames after the RWAC/audio fixes and extend the successful 12-minute session into a multi-hour soak.
2. **Milestone 1 — clears and immediate-mode draws:** render directly into the swapchain via a Vulkan render pass (no CPU back-buffer blit). Implement `Clear`, `DrawPrimitiveUP`, and `DrawIndexedPrimitiveUP`; D3D9 viewport/scissor (with Y-flip) and `D3DVERTEXELEMENT9` conversion; a pipeline cache keyed by VS/PS SPIR-V, vertex layout, and blend/depth/raster state; and constant-register uniform buffers. Checkpoint: clean loading screen with no noise band, plus immediate-mode GUI quads.
3. **Milestone 2 — world geometry and textures:** back vertex/index buffers and textures with `VkBuffer`/`VkImage` and upload on `Unlock()` (with a dynamic ring path for `D3DUSAGE_DYNAMIC`). Implement `DrawPrimitive`/`DrawIndexedPrimitive`, `SetStreamSource`, `SetIndices`, texture descriptors, and sampler states. Add DXT1/3/5 compressed texture upload. Checkpoint: car-select screen and world flyby with roads, cars, and terrain.
4. **Milestone 3 — render targets, depth, and post-processing:** implement `SetRenderTarget`, `SetDepthStencilSurface`, depth-compare states, MSAA + resolve, `StretchRect`/`ColorFill`, and the post-processing chain (scene target -> resolve -> color grading/LUT volume textures -> back buffer). Checkpoint: driving with shadows, car-paint/environment cube reflections, and post-FX matching DXVK.
5. **Feature max-out and cleanup:** instancing via `SetStreamSourceFreq` (traffic, props, particles), frame pacing/FPS limit, window-resize swapchain recreation, clean shutdown (remove the `std::_Exit` workaround once teardown is safe), XMA decoder warning review, and restoring the original long intro video.

## Native Vulkan progress

- `VulkanBackend.cpp` now creates a swapchain render pass/framebuffers and renders directly to the swapchain image when native draws occur (falling back to the CPU back-buffer copy only when a frame has no native draws).
- Added a graphics pipeline cache keyed by VS/PS SPIR-V, vertex layout/stride, topology, and blend/cull/depth states. Descriptor sets and constant-buffer bindings are reflected from the compiled SPIR-V, with Y-flipped viewports, dynamic scissor, and a 1x1 white fallback texture/sampler.
- Implemented `Clear`, `DrawPrimitiveUP`, and `DrawIndexedPrimitiveUP` (CPU-expanded indices), plus FVF-to-declaration conversion in `D3D9Listener.cpp`.
- Hardened `D3D9CopyShaderBytecode` with a 64K-token bound and zero-length comment guard; previously an unbounded token walk could pass malformed data into `vkd3d_shader_compile` (which segfaulted on the bloom downsample pixel shader).
- The first native offscreen color render-target path is implemented: non-back-buffer surfaces receive Vulkan images, clear/load render passes, and framebuffers; texture sampling reuses the rendered image, and render-pass identity is part of the pipeline key. Ordinary sampled images now include color-attachment usage so they can later become render targets. This is build-verified only. Depth attachments, MSAA, mip chains, and real cube/volume textures remain unimplemented.
- The frame-240/300/360 traces confirm that the title screen submits its opaque clear, border, textured background, and text geometry; this is not an empty frame or a boot stall. No real SM3 pipeline is used by those GUI draws.
- Fixed a native command-recording aliasing bug: every UP draw previously copied vertices to offset zero of one host buffer, and every draw using a pipeline overwrote the same constant buffer before submission. UP vertices now use per-frame chunked allocations with a distinct offset per draw; SM3 constants use per-draw dynamic UBO offsets, while fixed-function parameters are push constants. Framebuffers/render areas now use the actual swapchain extent. Build-verified; the user run then reached a white placeholder quad but hit a RADV instruction-fetch GPUVM fault at present 37.
- The frame-37 `SQC (inst)` GPUVM fault was preceded by real API violations. SPIR-V reflection incorrectly used decoration numbers 9/10 instead of `Binding=33` / `DescriptorSet=34`, so the fixed-function fragment sampler was omitted from set 1 and every affected pipeline layout was invalid. Corrected the reflection IDs. Also enabled and checked `VK_KHR_maintenance1` for negative viewport heights, and added a device-loss/submission-failure latch to prevent recording more commands into a completed command buffer. The next user run had no GPUVM fault, reached frame 300 (`drawRecorded=12620`, `pipelineFailures=0`), and continued into world loading.
- Descriptor sets must not be updated after they have been bound in a recording command buffer without `UPDATE_AFTER_BIND`; doing so invalidated every later command. The backend now allocates fresh per-draw sets from a per-frame reset pool. UP vertices use per-frame chunked allocations, SM3 constants use per-draw dynamic UBO offsets, and fixed-function parameters are push constants.
- Added fixed-function VS variants for color+UV, UV-only, color-only, and position-only declarations; the previous single shader illegally required Location 2 on UV-only draws. All variants pass `spirv-val`.
- Reproduced the fatal `spirv_compiler_find_resource` assertion offline with a minimal SM3 textured pixel shader. `vkd3d-shader` was silently skipping every supplied mapping because their flags were zero: SRV/combined-sampler mappings require `VKD3D_SHADER_BINDING_FLAG_IMAGE`, and constant-buffer mappings require `VKD3D_SHADER_BINDING_FLAG_BUFFER`. Added those flags plus separate sampler-state bindings. The reproducer now compiles and its SPIR-V passes `spirv-val`.
- Implemented level-0 2D texture uploads for A8R8G8B8/X8R8G8B8 and DXT1/3/5. Uploads use a per-frame transfer arena and run outside the draw render pass; a compatible LOAD render pass resumes rendering. Texture destruction is deferred until prior submissions complete. D3D9 surfaces now use compressed block pitches/sizes, and texture revisions advance on `UnlockRect`/`AddDirtyRect`. The user run uploaded real GUI/world textures, reached 900 frames, compiled more than 80 real pipelines, streamed the world and vehicles, and exited normally. Mip chains, real cube/volume textures, and most sampler states are still pending.
- Added SM3 VS/PS semantic linking: shader creation scans input/output signatures, and pipeline creation rebuilds the VS with `vkd3d_shader_build_varying_map` against the bound PS input signature. An offline mismatched-register test confirmed `o2` was remapped to the PS's Location 0 and both modules passed `spirv-val`. Pipeline keys now include shader-content hashes.
- Enabled `VK_KHR_maintenance4`, changed `UBYTE4`/short declaration types to floating-point scaled Vulkan formats, added fallback `gl_PointSize`, and reflected SPIR-V image dimensions so unbound 3D/cube samplers receive dimension-correct white fallback views.
- Following the DMV run, corrected the instance API version to Vulkan 1.1, added cube-compatible fallback creation, fixed SPIR-V `OpTypeImage` parsing, paired fixed-function fallbacks when either real shader stage fails, assigned fixed-function attributes by D3D usage, and honored color-write masks and separate alpha blend state. These fixes and the color render-target routing compile successfully but still require a user GPU/validation run.

## Next steps

1. Run the normal optimized `BurnoutPC` with default DXVK and `BRN_FRAME_PARALLEL=1`. Verify that the RWAC crash no longer occurs after 13 minutes, listen for screeches, and check race checkpoint icons on both map views.
2. For the experimental native backend, run `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation B5Render=native BRN_FRAME_PARALLEL=0 SDL_VIDEODRIVER=x11 ./BurnoutPC -skipvideos` from `build-linux-pc`. Confirm whether the DMV/menu composition improves and whether the earlier `OpEntryPoint-08743`, `maintenance4-06817`, `Input-08733`, point-size, and `viewType-07752` diagnostics are resolved. This run has not yet been performed.
3. Complete Milestone 3 with depth/stencil attachments, depth clears and compares, MSAA resolves, and the post-processing chain. Format 77 (`D24X8`) is the shadow depth surface, not an ordinary color texture.
4. Add full mip-level storage/upload and sampler-state conversion, then real cube/volume textures.
5. Instrument the next composite hitch (including tint blending and lazy program/pipeline creation) and the rare simulation-only hitch; do not optimize based on average FPS while VSync is the cap.

## Verification commands

```sh
cmake --build build-linux-pc --parallel 8 --target BurnoutPC
cd build-linux-pc
B5Render=dxvk BRN_FRAME_PARALLEL=1 SDL_VIDEODRIVER=x11 ./BurnoutPC -skipvideos > soak-console.log 2>&1
```

The executable must run from `build-linux-pc` so it can find its converted data. `BrnGame.log` and native stderr backtraces remain the primary diagnostics. The current run is intentionally allowed to continue until its natural crash; no timeout is required.
