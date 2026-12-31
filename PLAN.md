# MicChain — implementation plan (v1)

Real-time mic processor for macOS, inspired by Audio Hijack. The mic signal goes through a visual chain of nodes and comes out in BlackHole, which other apps see as a virtual mic.

## Decisions (from interview)

| # | Topic | Decision |
|---|-------|----------|
| 1 | Stack | C++20, JUCE 8, CMake, macOS 13+, Apple Silicon |
| 2 | Modularity | Built-in C++ nodes, plus hosting of AU/VST3 plugins |
| 3 | Graph | Linear chain shown as visual nodes: drag to reorder, bypass, click to edit |
| 4 | Device bridging | The app creates a **private CoreAudio aggregate device**: mic is clock master, the sink (BlackHole by default, user-selectable) has drift correction |
| 5 | Limiter | Zero latency by default (fast attack + soft clip); optional 0–3 ms lookahead |
| 6 | EQ | 6-band parametric (low cut, low shelf, 3× bell, high shelf); draggable curve; zero-latency biquads |
| 7 | App mode | Window + menu bar icon; audio keeps running when the window closes; optional launch at login |
| 8 | Metering | In/out meters on every node, gain-reduction meters on gate/comp/limiter/de-esser; optional headphone monitor |
| 9 | Persistence | Auto-save the current chain + named whole-chain presets (XML) |
| 10 | Format | Mono, 48 kHz, 64–128 sample buffer; output copied to the chosen sink channel pair (default BlackHole 1-2) |
| 11 | License | Personal / GPLv3, ad-hoc signing |

## Latency budget (target < 10 ms, mic in → BlackHole out)

| Stage | @48 kHz, 64 samples | @128 samples |
|-------|----------------------|--------------|
| Input buffer | 1.33 ms | 2.67 ms |
| Output buffer | 1.33 ms | 2.67 ms |
| Device latency + safety offsets (USB mic, typical) | ~1–3 ms | ~1–3 ms |
| Built-in nodes | 0 ms (limiter lookahead adds 0–3 ms if enabled, Pitch Shift adds 7 ms when used) | 0 ms |
| Hosted plugins | whatever each plugin reports | — |
| **Total** | **~4–6 ms** | **~6–9 ms** |

The app sums this from CoreAudio properties (`kAudioDevicePropertyLatency`, `SafetyOffset`, buffer size, and each node's `getLatencySamples()`) and shows it in the UI. It turns the readout red when the total goes over 10 ms. Latency inside the receiving app (Zoom, OBS, …) is outside our control.

## Architecture

```
┌──────────── UI / message thread ─────────────┐      ┌──────── Audio thread (RT) ────────┐
│ ChainModel (juce::ValueTree)                  │      │ Engine::audioDeviceIOCallback     │
│  ├─ NodeCanvas (visual chain, drag/bypass)    │ swap │  ScopedNoDenormals                │
│  ├─ Inspector / plugin editor windows         │ ───▶ │  chain = atomic<Chain*>.load()    │
│  ├─ Meters (30 Hz timer reads atomics)        │ ◀─── │  for node: node->process(buf)     │
│  ├─ Persistence (autosave, presets)           │ meters│  write meters (atomic floats)    │
│  └─ MenuBar (SystemTrayIconComponent)         │      │  copy mono → BlackHole L/R (+mon) │
└───────────────────────────────────────────────┘      └───────────────────────────────────┘
                     │
          AggregateDevice (CoreAudio C API): mic (master) + BlackHole + [headphones]
```

### Real-time rules (enforced in review and tests)
The audio callback never allocates, locks, logs, does I/O or touches the UI.
- **Parameters:** `std::atomic<float>` (via `AudioProcessorValueTreeState`). Each node smooths them with `juce::SmoothedValue`.
- **Structural changes (add/remove/reorder/load preset):** build a new `Chain` on the message thread and call `prepareToPlay` on it. Then publish it with an atomic pointer swap. The old chain goes onto a lock-free "graveyard" queue and the message thread frees it. Do a short crossfade (~5 ms) on swap to avoid clicks. The old chain plays on for the latency of the new one first, because the new one is silent until then.
- **Meters:** each node writes peak/RMS/gain reduction into `std::atomic<float>`; the UI polls them.

### Node interface
Every node is a `juce::AudioProcessor`, so built-in nodes and hosted plugins are handled the same way.
- Built-in nodes come from `NodeBase : juce::AudioProcessor`. It provides the APVTS, meter atomics, bypass and the latency report. To add a new handler, write one class and add one line to `NodeRegistry` (`id → factory`).
- Hosted plugins: `juce::AudioPluginFormatManager` (AU + VST3) + `KnownPluginList`. Plugin scans run **out of process** so a crashing plugin can't kill the app. Each hosted plugin is wrapped in a `PluginNode` that adds metering and bypass.

### Aggregate device (`platform/mac/AggregateDevice.mm`)
- Create it with `AudioHardwareCreateAggregateDevice`: `kAudioAggregateDeviceIsPrivateKey = 1` (it dies with the process), mic as master sub-device, BlackHole (+ headphones when monitoring is on) with drift compensation.
- JUCE opens it through `AudioDeviceManager` by its UID. Request 48 kHz and the chosen buffer size.
- Listen to `kAudioHardwarePropertyDevices` and the sub-devices' `IsAlive`. Rebuild the aggregate on hot-plug or sleep/wake, and show the state in the menu bar.
- Sink: selectable output device + channel pair, saved as `sinkDeviceUid`/`sinkChannel`. A missing/unusable sink falls back to BlackHole without rewriting the preference. Real outputs (no input channels) get a feedback warning, Bluetooth sinks a latency warning.
- Auto listen follows the active sink and is available only if the sink has input channels (per device) so other apps can read it; otherwise it behaves as On (saved mode kept) and the Auto items are greyed.
- Monitor output: a separate monitor level, muted by default. Bluetooth headphones only add latency to the monitor path, not the BlackHole path. Warn the user if they pick Bluetooth headphones.

## Built-in DSP nodes

| Node | Parameters | Notes |
|------|-----------|-------|
| Gain | gain dB (−24…+24), phase invert | smoothed |
| Noise gate | threshold, range (dB of attenuation), attack, hold, release, hysteresis | detector uses a sidechain HPF (~80 Hz) so rumble doesn't open it; GR meter |
| EQ | 6 bands: type, freq, gain, Q, on/off | TPT SVF or RBJ biquads, coefficients recalculated when a parameter changes, with a 20 ms crossfade to the new filter; UI computes the curve from the same coefficient code |
| Compressor | threshold, ratio, knee, attack, release, makeup, peak/RMS | feed-forward, log-domain gain computer; GR meter |
| Limiter | ceiling, release, lookahead 0–3 ms (default 0) | output is guaranteed ≤ ceiling thanks to a final soft clip; a changed ceiling is reached over 20 ms; reports latency when lookahead > 0 |
| De-esser | frequency 4–10 kHz, threshold, range (most the band is cut) | one band-pass (Q 2) is both detector and cut, 4:1, zero latency; only if "s" sounds are harsh; GR meter |
| Pitch Shift | pitch and formant, each −3…0 semitones | own pitch-synchronous overlap-add for one voice (70–400 Hz); formants move only with Formant; 7 ms latency |

Default chain: Gain → Gate → EQ → Compressor → Limiter.

## UI
- **NodeCanvas:** custom `juce::Component`, a horizontal chain of node tiles plus source/sink tiles (Mic, Output = the selected sink, named after its device, Monitor). Each tile shows a mini in/out meter and a GR bar. Drag a tile to reorder; click it to open the inspector (built-in) or the plugin's editor window (hosted); there's a bypass toggle per tile; use the "+" button between tiles to insert a node from the registry or the scanned plugin list.
- **Inspector panel:** sliders and knobs bound to the APVTS. The EQ uses a draggable-handle curve editor.
- **Header:** device pickers, buffer size, total latency readout, CPU load, preset menu.
- **Menu bar:** on/off, preset switch, open window, quit. Launch at login via `SMAppService`.

## Persistence
- `~/Library/Application Support/MicChain/current.xml` (debounced autosave ~1 s after a change) and `presets/<name>.xml`.
- Format: ValueTree XML that stores node type IDs and parameter values. For hosted plugins it also stores the plugin descriptor and base64 `getStateInformation`. If a plugin is missing on load, its node becomes a disabled placeholder, so the chain still loads.
- Store device UIDs, not names, and fall back to the default input if the mic is missing. No saved input UID means **Default**: follow the macOS input, and never use the output as the mic.

## Project layout
```
CMakeLists.txt            (JUCE via FetchContent / submodule)
src/app/                  Main, MainWindow, MenuBar
src/engine/               Engine, Chain, NodeBase, NodeRegistry, PluginNode, Meter
src/nodes/                Gain, Gate, Eq, Compressor, Limiter, DeEsser, Pitch
src/ui/                   NodeCanvas, NodeTile, Inspector, EqCurveEditor, Meters
src/persistence/          ChainSerializer, PresetStore
src/platform/mac/         AggregateDevice.mm, DeviceWatcher.mm, LoginItem.mm
tests/                    Catch2 or juce::UnitTest
```
Info.plist: `NSMicrophoneUsageDescription`. Entitlements: audio-input. If hardened runtime is turned on later, it needs `disable-library-validation` for AU/VST hosting.

## Testing
- **DSP unit tests:** unity gain with bypass and flat settings (null test); the gate closes and opens at the threshold, including hysteresis; the compressor's static curve matches its formula; limiter output stays ≤ ceiling under +20 dB peaks; EQ magnitude response matches at the band centers.
- **RT safety test:** swap in a global `operator new` / `malloc` hook that fails the test if it is called inside `process()` after `prepareToPlay`.
- **Chain swap test:** reorder or replace nodes while the engine runs on a fake device; no crash, no gaps, and the old chain is freed off the audio thread.
- **Latency measurement:** a small CLI tool sends an impulse from a known output to BlackHole and records it back through a loopback. The measured round trip is compared with the computed figure.
- **CPU benchmark:** default chain at 64 samples; target < 2% of one core.

## Milestones
1. **Skeleton:** CMake + JUCE app that opens a private aggregate device (mic → BlackHole) and passes audio through. Measure latency. *This step proves the 10 ms target before anything else is built.*
2. **Engine:** NodeBase, Registry, atomic chain swap, meters, RT-safety test.
3. **DSP nodes:** Gain, Gate, Compressor, Limiter, EQ, with unit tests.
4. **Node canvas UI:** tiles, reorder, bypass, inspector, meters; EQ curve editor.
5. **Persistence:** autosave and presets.
6. **Menu bar + background mode:** launch at login, device hot-plug handling.
7. **Plugin hosting:** out-of-process scan, PluginNode, editor windows, state save.
8. **Monitor output** + latency/CPU readouts, polish.

## Out of scope for v1
Branching graphs, mixing several sources, per-node presets, stereo or other sample rates, capturing audio from apps, scripting, runtime-loaded SDK modules, Windows/Linux.
