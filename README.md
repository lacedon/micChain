# MicChain

A real-time microphone processor for macOS. Your mic goes through a visual chain of effects (gate, EQ, compressor, limiter, AU/VST3 plugins) and comes out on a virtual audio device, **BlackHole** by default. Zoom, OBS, Teams, Discord and similar apps pick that device as their microphone.

Latency target: under 10 ms from mic in to virtual device out at a 64-sample buffer (the app shows the live figure and turns it red above 10 ms).

![MicChain main window: the chain in the sidebar, the selected Compressor's settings on the right](docs/screenshots/main-window.png)

## Features

- **Built-in nodes:** Gain (±24 dB, phase invert), Noise Gate, 6-band parametric EQ with a draggable curve editor, Compressor, Limiter (soft-clip ceiling, optional 0–3 ms lookahead), De-esser, Pitch Shift. Add the De-esser only if "s" sounds are harsh: start around 5–8 kHz and drag it above the Limiter. Range is the cut at the centre frequency, so a whole "s" gets softer by less than that. Pitch Shift lowers the voice by up to 3 semitones; start at -1 to -2. Keep Formant at 0 for a natural sound, or try -1. It is made for one voice at a time, roughly 70 to 400 Hz; higher singing or several voices at once can sound wrong. It adds 7 ms, so the latency readout may turn red. Put it after the Noise Gate and above the EQ.
- **Plugin hosting:** AU and VST3 effects. Plugin scanning runs in a separate helper process, so a crashing plugin can't take the app down.
- **Visual chain** in a sidebar: drag tiles by their handle to reorder, **+ Add Chain** to append a node, the trash icon to remove. Every tile has in/out meters, and gate/compressor/limiter/de-esser show gain reduction.
- **Per-node bypass.** A bypassed node also stops adding its latency.
- **A/B compare** with the raw mic: the **Processing is on** checkbox or the `R` key.
- **Listening mode:** *Off* releases the mic, *On* holds it, *Auto* opens the mic only while another app is reading the output device and releases it otherwise (no permanent orange mic indicator).
- **Selectable output device and channel pair** (default BlackHole 2ch, channels 1–2).
- **Headphone monitor** with its own level control.
- **Mute** from any app with a system-wide shortcut (Control-Shift-Command-M by default), from the menu bar menu, or with the checkbox at the bottom of the window. Other apps and the monitor get silence; audio keeps running and the microphone stays open, so the macOS microphone indicator stays on. Mute is remembered after a restart; if it cannot be saved, the window and the menu bar menu say so.
- **Presets** (whole chain, saved by name), with [import and export](#import-and-export) as a file, and **autosave** of the current chain and settings in `~/Library/Application Support/MicChain`.
- **Light and dark themes** (or follow macOS), and **launch at login**, both in the Settings menu. A status item (top right) keeps the presets close. The audio keeps running when the window is closed.
- **Device hot-plug and sleep/wake handling:** the audio path is rebuilt when devices change or the Mac wakes.
- **Updates from inside the app**, from this repository's GitHub releases.
- **Live latency and CPU readouts.**

## Requirements

- macOS 13 or newer
- **macOS only.** Windows and Linux are not supported: the app relies on CoreAudio aggregate devices, `NSStatusItem` and `SMAppService`, which exist only on macOS.
- Release binaries: `arm64` for Apple Silicon (M1+), `x86_64` for Intel Macs (it also runs natively on Apple Silicon). Built and tested on Apple Silicon (M1 Pro). The Intel code is built and its signature checked, but it is not run before a release.
- Intel build: `cmake -S . -B build-x86_64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" && cmake --build build-x86_64`.
- [BlackHole 2ch](https://existential.audio/blackhole/), or `brew install blackhole-2ch`

## Install

1. Install BlackHole 2ch.
2. Download the zip for your Mac: `arm64` for Apple Silicon (M1 or newer), `x86_64` for an Intel Mac. Unzip it and move `MicChain.app` to `/Applications`.
3. The app is ad-hoc signed, not notarized. On first launch, right-click → **Open**. Or run `xattr -dr com.apple.quarantine /Applications/MicChain.app`.
4. Allow microphone access when macOS asks.

### Quick start

1. Click the **Input** tile (top of the sidebar). **Default** uses your Mac's input and follows it when it changes; or choose a microphone by name.
2. Click the **Output** tile (bottom) and choose **BlackHole 2ch**.
3. In Zoom/Teams/OBS, set the microphone to **BlackHole 2ch**.
4. Click tiles to tweak nodes. Uncheck **Processing is on** (or press `R`) to hear the raw mic against the processed one.

## Usage

### Main window

The sidebar on the left holds the chain, top to bottom: **Input** (microphone and listen mode, with its level meter) → the **Processing is on** checkbox and **Presets** → the nodes → **+ Add Chain** → **Output** (device and level meter) → **Latency** and **CPU**. The panel on the right shows whatever is selected in the sidebar.

Hover the latency readout for the breakdown (buffers, device latency and safety offsets, chain latency).

### Chain

- Click a tile (or its sliders icon) to open its settings on the right. Hosted plugins open their own editor window.
- Drag a tile by its handle (the dots on the left) to reorder it. Release to drop it in the nearest slot.
- Without a mouse: **Cmd+Up** / **Cmd+Down** moves the focused or selected node. With VoiceOver, use `Move <name> up` / `Move <name> down` on the tile.
- **+ Add Chain** lists the built-in nodes and the scanned plugins (grouped by manufacturer). A click appends the node before Output.

![Add Chain](docs/screenshots/add-chain.png)

- The checkbox on each tile enables the node; unchecked means bypassed (the tile fades). The trash icon removes it. A missing plugin shows as a disabled **Missing: <name>** placeholder tile. The chain still loads and the state is kept.
- Meters on each tile: input, output, and gain reduction.

### Node settings

Selecting a built-in node shows its sliders. The EQ shows a draggable curve with six bands.

![Noise Gate inspector](docs/screenshots/gate-inspector.png)

Selecting the **Input** tile shows the microphone (**Default**, the Mac's input, unless you choose one by name) and **Listening Mode** (Off / On / Auto; Auto is greyed out if the chosen output has no input side that other apps could read). The **Output** tile shows the output device, channel pair, headphone monitor (**Testing output**, None by default) with its level, and the buffer size (64 or 128).

![Output panel](docs/screenshots/output-panel.png)

### Menu bar

Status (read-only), Mute Microphone (ticked while muted), Update to vX.Y.Z (when there is one), Presets (switch the current preset), Open MicChain, Quit. While muted, the icon is a crossed-out microphone.

### Import and export

The **Presets** menu in the window has:

- **Export...** saves the chain as it is now to a `.json` file, named after the current preset.
- **Import from file...** and **Import from link...** read such a file, list its plugins and the missing ones, and save it as a preset under the name you choose. The chain you are using does not change. Select the preset to use it.

A link must start with `https://` and lead straight to the file: the share page of a cloud service is a web page, not the file. The server has to send the file uncompressed, which MicChain asks for: a compressed answer can unpack to any size, so it is refused. While a link loads, the menu has **Cancel loading the link** in place of **Import from link...**.

A preset includes the settings of its plugins, which MicChain cannot look into. Import presets only from people you trust, and before you share one, remember that a plugin may keep a licence name or file paths in its settings. MicChain itself puts no devices into the file, and of the place where a plugin is installed only its file name or its place in the standard plug-in folders.

The file is JSON (UTF-8):

```json
{
  "format": "MicChain preset",
  "version": 1,
  "name": "Voice",
  "plugins": [ { "name": "Example EQ", "manufacturer": "Example", "format": "VST3", "version": "1.2" } ],
  "chain": { "type": "Chain", "properties": {}, "children": [
    { "type": "Node", "properties": { "typeId": "gate", "bypassed": "0" }, "children": [] }
  ] }
}
```

`chain` is the tree that `presets/<name>.xml` holds, with every value as a string; `plugins` is there for the reader, and an import goes by the chain. An import refuses a file that is over 64 MB, has more than 100 nodes, more than 20,000 commas (far above what 100 built-in nodes need) or more than 32 objects and arrays inside each other. In `chain` it also refuses more than 100 properties on one tree, a name or value over 16 KB, more than 1 MB of them in all, and `<!` anywhere (a plugin's base64 `state` counts for none of these three). Export says so if the chain is over one of these limits, and writes nothing.

### Settings

The settings are in the **Settings** menu in the menu bar (between the app menu and the system menus, like Terminal's Shell menu):

- **Theme**: Light, Dark, or Auto (match macOS). Auto follows the system appearance live. The choice is saved in `settings.xml` next to the presets.
- **Launch at Login**: ticked while MicChain is a login item. macOS owns this setting, so it also follows changes made in System Settings.
- **Mute Shortcut**: Off, Control-Shift-Command-M (default), Control-Shift-Command-0 or F13. It works while another app is in front and needs no Accessibility permission. Shortcuts follow key positions, not the letters of your keyboard layout. While MicChain holds a shortcut, the same one in another app may not work; choose Off to release it. The tick shows what is really registered. If another app already held the saved shortcut at launch, it is on Off and the menu bar menu says so; MicChain tries the saved one again at the next launch.

### Command line

`micchain <command>` in a terminal controls the running MicChain. The command is the app's own executable; to install it, make a link to it once:

```sh
sudo mkdir -p /usr/local/bin
sudo ln -sf /Applications/MicChain.app/Contents/MacOS/MicChain /usr/local/bin/micchain
```

The link stays valid after an update from inside the app. If MicChain is in another folder, change the path; after moving MicChain, make the link again.

| Command | Result | Output |
|---|---|---|
| `micchain preset` | Lists the presets | One per line: `*` (the current one) or `-`, a tab, the name |
| `micchain preset select NAME` | Selects a preset, like the **Presets** menu | |
| `micchain preset export NAME > FILE` | Writes a saved preset as a [preset file](#import-and-export) | The file's content |
| `micchain preset import [NAME] < FILE` | Saves a preset from a preset file, without selecting it. Without NAME, the name in the file is used. An existing preset is never replaced. The input must end within 120 seconds | The name, then any plugins that are missing |
| `micchain input` | Lists the microphones | One per line: `*` (the chosen one) or `-`, a tab, the name, a tab, the UID (`default` for **Default**) |
| `micchain input NAME`, `micchain output NAME` | Chooses the microphone or the output, like the lists in the window. The UID works too, and is needed if two devices have the same name. If the audio cannot start with it, the command returns 1, but the choice is kept, as in the window | A warning of the window, for example about feedback, goes to standard error; the exit code is then still 0 |
| `micchain output` | Lists the outputs | As for `input` |
| `micchain node` | Lists the nodes of the chain. The number is the position in the chain and can change with it: a script should list the nodes first | One per line: the number, a tab, `on`, `off` or `missing`, a tab, the name |
| `micchain node N on`, `micchain node N off` | Enables or disables node N | |
| `micchain node N` | Lists the settings of node N, not for plugins | One per line: the setting, a tab, the value, a tab, the allowed values |
| `micchain node N SETTING VALUE` | Changes a setting, for example `micchain node 2 threshold -45`. The value has no unit and must be one of the allowed ones | |
| `micchain latency` | Shows the latency, as in the window | For example `8.4ms` |
| `micchain login` | Shows whether MicChain launches at login. If macOS still waits for you to allow it, the command says so and returns 1 | `on` or `off` |
| `micchain login on`, `micchain login off` | Sets **Launch at Login** | |
| `micchain mute` | Shows whether the microphone is muted | `on` or `off` |
| `micchain mute on`, `micchain mute off` | Mutes or unmutes, like the shortcut and the checkbox in the window | |
| `micchain help` | Shows the version and the commands. `micchain` alone does so too, but returns 2 | |
| `micchain --version` | Shows the version | For example `MicChain v1.2.3` |

Put a name with spaces in quotes: `micchain preset select "My calls"`. `curl -fsSL URL | micchain preset import` imports a preset from a link. Results go to standard output, errors to standard error. The exit code says how it went:

| Exit code | Meaning |
|---|---|
| 0 | Done |
| 1 | Refused, failed or only partly done; the message says which |
| 2 | Wrong usage |
| 3 | No answer from a matching app: MicChain is not running or is still starting, did not answer within 60 seconds, or is another version than the command |

A command does not start MicChain and opens no window. If two MicChains run, the one that was started first answers.

Any program in your login session can send these commands, so it can also unmute the microphone this way; that may include programs you run as another user with `sudo`. Web pages and other computers cannot. From outside the session, for example over ssh or from cron, a command may say that MicChain is not running although it is.

### Updates

MicChain asks GitHub for the latest release at launch and once a day. Apart from **Import from link...**, which fetches the link you give it, this is the only network request it makes, and it sends no data about you beyond what any HTTPS request does. Turn it off with **Settings → Check Automatically**; **Settings → Check for Updates...** checks on demand.

When a newer release exists, an **update** link appears next to the version in the bottom-right corner of the window, and **Update to vX.Y.Z** appears in the Settings menu and in the status item menu. Clicking any of them downloads the release, checks its SHA-256, signature, version and architecture, and asks before restarting into it. If MicChain cannot replace itself (no write access, or macOS is running it from a read-only location), the zip is saved to Downloads for you to install by hand.

- Only stable releases are offered. Local builds never check automatically.
- The checksum catches a damaged download. It does not protect against a compromised GitHub account.
- macOS may ask for microphone access again after an update (see Troubleshooting).
- v0.2.1 and earlier cannot update to later releases by themselves: install the next release by hand. Turn off **Launch at Login** first, and turn it on again in the new version.

### Plugins

Press **Scan Plugins** once (in **+ Add Chain**). Found AU/VST3 effects appear under **Plugins** there. Plugin state is saved with the chain. Plugins that fail to scan are listed there by name. After fixing the cause (activate, update or reinstall the plugin), press **Rescan** to try them again.

## How it works

```
 mic ──┐   private aggregate device (CoreAudio)         ┌── BlackHole ch 1-2 → Zoom/OBS/…
       ├─▶ mic = clock master, sink (+ monitor)         │
       │   with drift compensation                      ├── headphone monitor (optional)
       └─▶ Engine audio callback ─▶ Chain[ Gain → Gate → EQ → Comp → Limiter | plugins ] ─┘
```

- **Aggregate device.** `AggregateDevice.mm` creates a *private* aggregate device (it disappears with the process). The mic is the clock master. The output sink and the optional monitor device are sub-devices with drift compensation. JUCE's `AudioDeviceManager` opens it by UID at 48 kHz mono.
- **Engine.** One audio callback runs the active `Chain` and copies the mono result to the chosen channel pair of the sink (and the monitor). It does not allocate, lock, log or touch the UI.
- **Chain.** A chain is a list of nodes. Each is a `juce::AudioProcessor`: built-ins derive from `NodeBase`, hosted plugins are wrapped in `PluginNode`. New built-ins register in `NodeRegistry`.
- **Structural changes.** Add/remove/reorder/load-preset builds a new `Chain` on the message thread, publishes it with an atomic pointer swap and crossfades for 5 ms. A new chain with latency is silent at first, so the old one plays on until that latency has passed. Retired chains go to a graveyard and are freed off the audio thread.
- **Parameters and meters** are atomics: parameters are smoothed in the nodes, and the UI polls meter atomics from a timer.
- **ChainController** is the message-thread model the UI and menu bar go through.
- **Persistence.** `current.xml` is autosaved about 1 s after the last change, or after 30 s if changes do not stop. It is loaded at launch before audio starts, so the chain can be edited without a device. A file that cannot be loaded completely is kept as `current.bad-<time>.xml`. Nothing is saved over it until that copy exists. If it cannot be read at all, it is left alone and changes are not saved until the next launch. Presets are `presets/<name>.xml`. Devices are stored by UID. Plugins store their description and state.
- **Plugin scanner.** `micchain_scanner`, bundled next to the app executable, scans in a child process.
- **Auto mode.** CoreAudio process objects (`kAudioHardwarePropertyProcessObjectList`) tell the app whether another process is running input on the output device.

### Latency budget (48 kHz)

| Stage | 64 samples | 128 samples |
|---|---|---|
| Input buffer | 1.33 ms | 2.67 ms |
| Output buffer | 1.33 ms | 2.67 ms |
| Device latency + safety offsets (typical USB mic) | ~1–3 ms | ~1–3 ms |
| Built-in nodes | 0 ms (Limiter lookahead adds 0–3 ms if enabled, Pitch Shift adds 7 ms when used) | same |
| Hosted plugins | whatever each reports | same |
| **Total** | **~4–6 ms** | **~6–9 ms** |

Latency inside the receiving app is outside MicChain's control.

## Build from source

Prerequisites: Xcode Command Line Tools, CMake ≥ 3.22, Ninja (`brew install cmake ninja`). JUCE 8.0.18-security and Catch2 are fetched by CMake.

```sh
scripts/build.sh Release     # configure + build into ./build
scripts/test.sh              # builds Debug and runs ctest (Catch2)
```

The version comes from `git describe --tags` (e.g. `0.0.1-5-gabc123-dirty`), or `0.0.0-dev` without git. Override it with `MICCHAIN_VERSION=v1.2.3 scripts/build.sh` or `-DMICCHAIN_VERSION=v1.2.3`; release builds pass the tag.

The app lands at `build/MicChain_artefacts/Release/MicChain.app` (Debug builds under `Debug/`). It is ad-hoc signed, with the scanner helper bundled.

Command-line tools (in `build/micchain_<name>_artefacts/`):

- `micchain_latency`: measures mic → Engine → BlackHole delay through a loopback and compares it with the computed figure. Needs mic permission and an audible click at the mic.
- `micchain_bench`: runs the default chain and reports CPU use as a percentage of one core (target < 2 %).

## Troubleshooting

- **Mute is not being saved:** MicChain may not start in the same mute state next time. Free some disk space, or unlock the files in the MicChain data folder and make them writable; the warning goes away once a save works.
- **The settings were reset:** `settings.xml` was damaged or could not be read, so theme, mute, the mute shortcut and the update check are back to their defaults, and the microphone is not muted. A damaged file is kept as `settings.bad-<time>.xml` in the MicChain data folder.
- **Changes are not being saved:** the warning in the window (and in the menu bar menu) means the chain will be lost on quit. If it asks you to check the free disk space and that the files are not locked or read-only, free some space, or unlock the files in the MicChain data folder and make them writable; the warning goes away once a save works. If the saved chain could not be read at launch, give yourself permission to read `current.xml`, then quit and reopen MicChain.
- **A node is missing after opening a preset, or after launch:** it was saved by a newer version of MicChain, and this version does not know the node, so it is left out. Update MicChain before saving over the preset, or the node is lost from it. For the saved chain, the original is kept as `current.bad-<time>.xml` in the MicChain data folder. A preset that cannot be opened at all leaves the chain as it was, and a saved chain that cannot be opened is replaced by the default chain.
- **No sound in Zoom/OBS:** the output in MicChain must be BlackHole 2ch, and the app's microphone must also be BlackHole 2ch. Check that Listening isn't Off, and **Processing is on** is checked (unchecked passes the raw mic).
- **"Error: microphone access is off":** macOS does not let MicChain use the microphone. Select the **Input** tile, click **Open Microphone Settings** (System Settings → Privacy & Security → Microphone) and allow MicChain; it starts by itself. If the error stays, quit and reopen MicChain.
- **Orange mic indicator all the time:** set Listening to **Off** or **Auto**.
- **Crackles or dropouts:** switch the buffer to 128. Heavy plugins also add latency and CPU.
- **A plugin is missing:** its tile becomes a "Missing: …" placeholder. On Apple Silicon, Intel-only plugins may not load (VST3 never does): get an Apple Silicon version from the maker. Reinstall the plugin and the node can be replaced. The chain still loads. A plugin that was loading when MicChain closed (for example, it crashed) is skipped from the next launch on; select its tile and click **Try again** to load it with its saved state. If it has no tile (it was being added), add it again from **+ Add Chain** first.
- **Mic permission asked again after reinstall/update:** the app is ad-hoc signed, not with an Apple Developer ID, so macOS may ask again. Allow it, or reset with `tccutil reset Microphone com.lacedon.micchain.app`.
- **Launch at login failed**, or **MicChain still opens at login with the option off:** an entry of an older version may be left. Remove MicChain in System Settings → General → Login Items, then set the option again.
- **Bluetooth devices** add their own latency; the picker marks them.

## License

MicChain is licensed under the GNU AGPL v3 — see [LICENSE](LICENSE). It uses JUCE (AGPLv3 / commercial dual-licensed), the VST3 SDK bundled with JUCE (MIT) and Catch2 (BSL-1.0, tests only).
