# Voice recorder

Desktop analyzer workstation built on [`pm-audio-lib`](../../packages/audio.cpp). Capture
from a microphone or system loopback, play back recordings or arbitrary WAV files, or
inspect a take from the built-in library—all at **48 kHz mono** through the same
real-time pipeline: levels, dual-band FFT (low-frequency decimated path plus full
bandwidth), optional peak hold, acoustic RPM, waterfall and RPM history, pattern
**Tracking**, and **filtered headphone monitor** (`PcmListenSink` in the library).

The UI is CUI (immediate-mode C). Audio and analysis live behind a thin C API in
`session.h`; only `session.cpp` / `analysis_session.cpp` touch C++.

**Not in this app:** noise-removal filters, transcripts, phone notification, or
analysis sidecar export. Those can follow on this stack.

## Architecture

```
main.c / analysis_view.c (CUI)
        │  session.h
        ▼
session.cpp ── capture, WAV record, wav_playback, monitor outputs
analysis_session.cpp ── Analyzer, PatternTracker, limits bridge
        │
        ▼
pm-audio-lib (PM_AUDIO_ANALYSIS): spectrum, decimator, listen, limits
```

- One **analysis worker** ingests PCM from live capture or file playback. Recording and
  monitor listen on the same stream; `Record` additionally writes a WAV on stop.
- **Display ranges** (spectrum/waterfall zoom, dB scale, smoothing, peak hold) are UI
  state in `vr_plot_state`. **Analysis limits** (`vr_analysis_limits`) gate which
  carriers and repetition rates count for tracking—they are independent and sync to the
  session via `vr_analysis_set_limits`.
- Settings persist in `voice-recorder-settings.json` next to the cwd (language, source,
  devices **by name**, view, plot ranges, limits, loop points, monitor mode, window
  geometry). Input/output names are resolved on startup; missing hardware falls back to
  the default device.

## Features

### Sources and transport

| Source | Behavior |
| --- | --- |
| Microphone | 48 kHz mono capture |
| Loopback | Desktop mix at 48 kHz mono |
| Recording | Pick a take from `recordings/` |
| Open WAV… | Any file miniaudio can read; resampled to 48 kHz mono for analysis |

- **Monitor** starts capture without writing a file. **Record** writes
  `recordings/take-YYYYMMDD-HHMMSS.wav` on stop.
- **Playback** transport: play/pause, seek, speed presets, optional **loop** region on the
  timeline (file sources). Stop ends capture or playback.
- File playback can be **audible on speakers** (dry) separately from the analysis monitor.

### Analysis views

- **Waveform** — scaled time domain with level history.
- **Spectrum** — LF or full band; optional peak hold; temporal smoothing; harmonic cursor
  and reference RPM; plot range can follow analysis limits or stay manual.
- **Waterfall** — scrolling spectrogram over the current frequency span.
- **RPM** — estimate history and confidence from the acoustic path.
- **Tracking** — tones, impulse trains, and modulation from `PatternTracker`; select vs
  pin patterns; shaft order when RPM is valid.

### Analysis limits

Right-docked **limits** panel (scrollable): frequency and level/SNR gates, repetition and
duration rules, jitter/drift/presence, frequency exclusions, presets (full, mechanical,
whistle, impacts), and advanced threshold mode (absolute / adaptive / combined). Limits
apply to pattern detection and can optionally drive plot axes and monitor band edges.

### Headphone monitor

Filtered listen path to a chosen output device: **raw**, **bandpass**, **notch**, **track**
(follow a pattern carrier), **envelope** sonification. Gain, limiter, mute, A/B raw vs
filtered, optional **follow analysis limits**, and persistence of output device name.

### Localization and chrome

- `src/i18n.c` — English, German, French, Spanish, Italian, Chinese, Arabic.
- `apps/native/chrome.c` — shared title bar; light/dark theme; Windows 11 translucency
  when available.

## Build and run

Self-contained npm scripts under `scripts/` (`cmake.mjs`, `vs-env.mjs` on Windows). From
this directory:

```sh
npm run configure
npm run build
npm run run
```

- `npm run build` links `voice-recorder` and stages
  `dist/voice-recorder-<version>-<arch>.exe` (or extensionless binary on other OSes).
- `npm run configure:debug` — Debug CMake preset.
- From the repo root: `npm run build:voice-recorder` (if wired in the root `package.json`).

Built binary: `build/voice-recorder` (`voice-recorder.exe` on Windows).

Renderer: CUI picks OpenGL or the software rasterizer. Force software with
`CUI_RENDERER=software`.

**CMake options** (see `CMakeLists.txt`): CUI examples off; `PM_AUDIO_ANALYSIS` on;
speech clients, sound trigger, and file filters off; `miniaudio_impl.cpp` compiled into
the executable (one TU defines miniaudio).

## What the next native app copies

`CMakeLists.txt` is the skeleton: CUI without examples, `pm-audio-lib` with only the
options you need, and `miniaudio_impl.cpp` in the app target.

| File | Role |
| --- | --- |
| `session.cpp` | Device I/O, record buffer, playback, monitor — includes audio headers |
| `analysis_session.cpp` | Analyzer + patterns + limits |
| `analysis_view.c` | Plots, limits panel, tracking UI, timeline |
| `analysis_limits.c` | Limit presets, nyquist clamp, session push |
| `app_settings.c` | JSON load/save and device name resolution |
| `wav_playback.cpp` | File decode → PCM ring → analyzer |
| `main.c` | App loop, source/monitor/record controls |

The window stays plain C and talks to the session only through `session.h`.

## See also

- [pm-audio analysis and listen](../../packages/audio.cpp/README.md#real-time-analysis-pm_audio_analysis)
- [Ridge sound trigger (not enabled here)](../../packages/audio.cpp/docs/audio-patterns.md)