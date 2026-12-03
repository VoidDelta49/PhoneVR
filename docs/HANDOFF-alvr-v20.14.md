# Handoff: ALVR v20.14.1 port and improvement plans

Written at the end of a Claude Code session on 2026-12-03 for whoever picks this up next
(human or a new session).

## Branch: keep using `ccr-4dd03306-sqigko`

**All work lives on branch `ccr-4dd03306-sqigko`** in both repositories:

- `voiddelta49/PhoneVR`: this repository; all changes so far.
- `voiddelta49/PhoneVR-ALVR`: still empty apart from a `LICENSE` (see below). If it gets
  used, use the same branch name there too.

A new session should check out `ccr-4dd03306-sqigko`, commit on it and push to it
(`git push -u origin ccr-4dd03306-sqigko`). Do not push to `master` and do not open a pull
request unless the owner asks for one.

Commits on the branch, newest first:

| Commit | What |
|---|---|
| `c294bfc` | **feat!: update ALVR client to upstream v20.14.1** (this session) |
| `7753151` | build: clean up Gradle build and CI workflows |
| `568572c` | refactor!: remove legacy GVR app variant and Windows PhoneVR server |
| `5480225` | fix(security): remove hardcoded webhook, require crash-report consent, drop analytics |
| `e61864e`, `ac34e60` | fix(alvr-native): use-after-free, thread races, logging; docs: README AI-assisted section |

## Findings

### Repository layout

- `voiddelta49/PhoneVR` is a fork of `PhoneVR-Developers/PhoneVR`. `alvr-org/PhoneVR` exists
  but is identical to upstream `master` (last commit Nov 2024), so it is no help.
- `voiddelta49/PhoneVR-ALVR` is **empty** (one "Initial commit" with a `LICENSE`, April 2026).
  The app does not use it.
- The ALVR client comes from the git submodule `code/mobile/android/PhoneVR/ALVR`.

### ALVR version situation (before this session)

- The submodule pointed at `PhoneVR-Developers/ALVR-phonevr` commit `1d121fa`, which is
  **exactly upstream ALVR v20.8.0** (May 2024) with **no PhoneVR-specific patches**.
- Upstream stable is **v20.14.1** (July 2025). Upstream `main` is ~455 commits further on
  (Nov 2026), but it is unreleased and its protocol differs from released streamers, so it
  was not used.
- ALVR requires the phone and PC versions to match, so v20.8.0 users were stuck on a
  1.5-year-old streamer.
- The original devs had started a port in December 2024 on the unmerged branch
  `dependabot/submodules/code/mobile/android/PhoneVR/ALVR-bff1789` ("wip" commits). It
  depended on alvr-org PR #2567 (`938ccba`, "Fix rendering C API"), which **was never
  merged**, not in v20.14.1 and not in `main`.

### The key technical problem: separate EGL contexts

- Since ~v20.9 ALVR's client renders with **wgpu** (v24 in v20.14.1). `alvr_initialize_opengl()`
  creates **its own EGL context** (with a 16x16 pbuffer), **not shared** with the app's
  context. wgpu-hal 24 creates it with `share_context = None` (`wgpu-hal/src/gles/egl.rs`).
- wgpu also **unbinds the current context** (`eglMakeCurrent(NO_CONTEXT)`) after each locked
  GL operation.
- So with a straight API port, PhoneVR's textures (GLSurfaceView context) aren't visible to
  ALVR, and PhoneVR's own GL calls (Cardboard distortion) run with no or the wrong context:
  a black screen. That is what blocked the original devs.
- ALVR's own raw GL paths (`staging.rs`) call `make_current()` on its context themselves, so
  ALVR copes; only the app side needed fixing.

### Other C API changes between v20.8.0 and v20.14.1

- `alvr_initialize_logging()` added: call it, or Rust-side logs and panics are lost.
- `AlvrClientCapabilities`: `external_decoder` removed; `prefer_10bit`, `prefer_full_range`,
  `preferred_encoding_gamma`, `prefer_hdr` added.
- **The app creates the decoder now:** on `ALVR_EVENT_DECODER_CONFIG` call
  `alvr_create_decoder(AlvrDecoderConfig)` (codec, settings, mediacodec options and
  `alvr_get_decoder_config()` buffer). Later DecoderConfig events are ignored until
  reconnection.
- `alvr_get_frame(&ts, &buffer)` now returns `bool`.
- **Prediction moved into ALVR:** `alvr_get_head_prediction_offset_ns()` is gone;
  `alvr_send_tracking(poll_timestamp_ns, motions, …)` no longer takes view params; ALVR
  predicts the head pose from `angular_velocity`.
- `alvr_send_view_params()` (head-relative eye poses + FoV) replaces view configs. It is
  only transmitted while connected and **not re-sent on connect**, so send it on
  StreamingStarted.
- `alvr_report_compositor_start(ts, out_view_params[2])` returns the frame's global view
  poses (for reprojection).
- `alvr_render_lobby_opengl(AlvrLobbyViewParams*, render_background)`,
  `alvr_render_stream_opengl(buffer, AlvrStreamViewParams*)` with `reprojection_rotation`.
  A null buffer re-renders the previous frame.
- `alvr_resume_opengl` lost its sRGB bool. `AlvrStreamConfig` gained upscaling (SGSR) fields.
- Swapchain format is `GL_RGBA8` (`SDR_FORMAT_GL`).
- `alvr_rotation_delta(a, b)` = `a⁻¹ · b`.

### Build tooling changes

- `cargo xtask build-client-lib` builds **only arm64-v8a** unless `--all-targets` is passed
  (v20.8 built all four ABIs).
- **cargo-ndk 4.x breaks the build:** `-p` now means "package" (xtask passes `-p 26` for the
  platform level). Use cargo-ndk **3.x** (3.5.4 tested).
- ALVR v20.14.1 has a nested submodule (`openvr`), needed by `alvr_session`'s build script,
  so submodules must be checked out **recursively**.
- ALVR's `prepare-deps --platform android` also builds cargo-apk and downloads OpenXR
  loaders, which PhoneVR doesn't need.

## What was done (commit `c294bfc`)

- `.gitmodules`: ALVR submodule URL → `https://github.com/alvr-org/ALVR`, pinned to
  **v20.14.1** (`a9f6542fa507a841f40ab4f3fcb531427cd02550`).
- `app/src/main/cpp/alvr_main.cpp`, ported to the v20.14.1 C API:
  - **Shared EGL context:** in `surfaceCreatedNative`, call `alvr_initialize_opengl()`, take
    ALVR's context (left current), then create PhoneVR's own context with
    `share_context = ALVR's`, using GLSurfaceView's config, bound to GLSurfaceView's window
    surface. Every ALVR GL call is wrapped in `ALVR_GL(...)`, which makes our context current
    again afterwards. On recreation the old renderers, graphics context and our context are
    destroyed first.
  - The decoder is created from server settings, including parsing
    `video.mediacodec_extra_options`.
  - Tracking thread: poll timestamp plus head pose at `(0, FLOOR_HEIGHT, 0)` and an angular
    velocity estimated from two Cardboard poses 10 ms apart.
  - `sendViewParams()` (eye at `-eyeOffsets[eye]`, identity rotation, Cardboard FoV) on viewer
    change and on StreamingStarted.
  - Stream: `report_compositor_start` gives the frame head orientation, and
    `reprojection_rotation = rotation_delta(frameHead, displayHead)`. With no new frame, the
    previous one is re-rendered reprojected. `report_submit(ts, VSYNC_QUEUE_INTERVAL_NS)`.
  - Textures use `glTexStorage2D(GL_RGBA8)`. The stream renderer is recreated on GL context
    recreation; on StreamingStopped the stream renderer and decoder are released.
- `app/build.gradle`: `build-client-lib --all-targets --no-stdcpp`.
- `prepare-alvr-deps.sh`: removed `cargo update` and `prepare-deps`; installs
  `cargo-ndk --version "^3"` and `cbindgen` (`--locked`).
- `.github/workflows/{build,release}.yml`: `submodules: 'recursive'`.
- `README.md`: users must run the **ALVR v20.14.1** streamer.

## Verification status

Done:
- `alvr_main.cpp` compiles cleanly (`-Wall`, NDK r25c, aarch64) against the v20.14.1
  `alvr_client_core.h` and passes `clang-format --dry-run --Werror` (clang-format 18).
- `cargo xtask build-client-lib --no-stdcpp --release` (arm64-v8a) succeeds with NDK r25c and
  cargo-ndk 3.5.4. The library exports all 29 `alvr_*` functions the app calls, and the
  generated header is identical to the one compiled against.

**Not** done:
- 32-bit ARM and x86 library builds; full Gradle `assemble`; CI run.
- **No on-device test.** Nothing has run on a phone or against a streamer.

Local build recipe (Linux):
```sh
git submodule update --init --recursive
export ANDROID_NDK_HOME=/path/to/android-ndk-r25c
rustup target add aarch64-linux-android armv7-linux-androideabi x86_64-linux-android i686-linux-android
cargo install --locked cargo-ndk --version "^3"; cargo install --locked cbindgen
cd code/mobile/android/PhoneVR/ALVR && cargo xtask build-client-lib --all-targets --no-stdcpp --release
```

## Follow-up fixes (session of 2026-12-03, branch `ccr-e4d60ebd-hyw5l5`)

- `minSdk` 24 → 26: the ALVR client core is built for API 26.
- ALVR's rendering into the shared textures is fenced before Cardboard samples them.
- Pause/resume ordering: `glView.onPause()` before `pauseNative()`, `resumeNative()` before
  `glView.onResume()`; the tracking thread stops on pause (restarted on StreamingStarted).
- `GL()` only aborts in debug builds.
- Settings parsing on StreamingStarted no longer throws; invalid values fall back to defaults.
  The full settings JSON is logged in chunks.

Still compile-checked only (NDK r25c, arm64 and armv7, debug and release defines); no device test.

## Known risks, most likely first

1. **Shared context on real devices.** This assumes ALVR's EGL display equals GLSurfaceView's
   (logged as an error if not). ALVR's rendering is now fenced (`waitForAlvrRendering()`: a
   `glFenceSync` in ALVR's context, `glWaitSync` in ours) instead of relying on the implicit flush
   on context switch. If you see a black or stale image, look here first.
2. **GLSurfaceView teardown** calls `eglTerminate` on pause. The code relies on Android's
   reference-counted EGL display so wgpu's context survives. Test pause and resume.
3. **Heuristics:** the 50 ms `VSYNC_QUEUE_INTERVAL_NS` is used for the display pose and is
   reported to ALVR's stats (affects prediction); `FLOOR_HEIGHT` is 1.5 m. Tune on device.
4. **CI emulator test** (`ALVRActivityTest`, x86_64 AVD) now exercises wgpu GL on the
   emulator's GPU.
5. `destroyNative` runs on the UI thread, so it can't destroy thread-local GL state. This
   was already the case before the port.

## Improvement plans discussed

Suggested order:
1. **Device test** of the v20.14.1 port (shared context, pause/resume, stream start/stop).
2. **Quick wins:** forward `ALVR_EVENT_HAPTICS` to the vibrator (currently ignored);
   advertise all display refresh rates; expose the SGSR upscaling toggle (`AlvrStreamConfig`
   upscaling fields, currently off).
3. **Bluetooth gamepads as controllers** via `alvr_send_button` and the interaction-profile
   APIs.
4. **ARCore, optional, for 6DoF position:** position from ARCore, rotation kept on the
   Cardboard gyro, which is faster than ARCore's ~30 Hz. Also gives a real floor height and
   playspace (`alvr_send_playspace`) and possible lobby passthrough. Downsides: most viewers
   cover the camera; heat and battery; another GL texture/context; only certified devices.
5. **Hand tracking** (e.g. MediaPipe → `alvr_send_tracking` hand skeletons): only once camera
   use has proven workable.

**Android XR:** not a fit. It targets headsets and glasses (Samsung Galaxy XR), not phones in
Cardboard viewers.

**OpenXR/Monado experiment (worth a time-boxed spike):** Collabora added Cardboard support to
Monado (late 2025). Running ALVR's *official* OpenXR client on a phone through Monado could
replace PhoneVR's custom C API client, so upstream would maintain it. Unknowns: Monado's
maturity and latency on Android, installing it as the OpenXR runtime, and whether ALVR's
OpenXR client needs a generic/Monado profile. Not yet checked: Monado's current Cardboard
status, and whether any ALVR work targets it.

## References

- ALVR v20.14.1: https://github.com/alvr-org/ALVR/releases/tag/v20.14.1
- Unmerged C API fix: alvr-org/ALVR PR #2567 (`938ccba`)
- Monado Cardboard support: https://www.collabora.com/news-and-blog/blog/2025/10/31/expanding-access-to-xr-bringing-google-cardboard-support-to-monado/
