# Blackout

An OBS filter that fades a source or a whole scene to black and back, on its own hotkey. Made for
performing: one key per layer, a slow and smooth fade, and you can turn around halfway through.

## Getting started

1. Right-click the source (or scene) → **Filters** → **+** → **Blackout**.
2. Open **Settings → Hotkeys**, find the source by name, and set a key for
   **Toggle fade to black (Blackout)**.
3. Press the key: the picture fades to black. Press it again: it fades back.

Put a Blackout on a **scene** to take your whole output to black. Put one on each layer (feedback,
camera, overlays) to fade them independently, each on its own key. Several Blackout filters on one
source each get their own hotkey, labelled with the filter's name.

## How the fade behaves

- **Reversible**: pressing the key mid-fade turns the fade around from exactly where it is — no jump.
- **True black**: the picture darkens to black and keeps its shape; nothing underneath shows through.
  Tick **Fade to transparent instead of black** if you'd rather it fade out to the layers below.
- **Timed in seconds**: the fade follows real time, so it takes the same length at any frame rate.
- **Starts visible**: OBS always opens with every Blackout fully up, whatever state it was saved in.
- **Free when up**: while fully visible the filter passes the picture straight through.

## Settings

| Setting | What it does |
| --- | --- |
| Faded to black | Tick to fade out, untick to fade back. Follows the hotkey. |
| Fade out time | Seconds to reach black (0–60, default 3). 0 cuts. |
| Fade in time | Seconds to come back (0–60, default 1.5). 0 cuts. |
| Curve | **Smooth** eases in and out; **Linear** is even; **Slow tail** drops quickly then lingers near black. |
| Fade to transparent instead of black | Fades opacity as well, revealing what's underneath. |

## Driving it from other tools

The **Faded to black** setting is a normal filter setting, so anything that sets filter settings can
trigger a fade, e.g. obs-websocket:

```json
{ "requestType": "SetSourceFilterSettings",
  "requestData": { "sourceName": "Camera", "filterName": "Blackout", "filterSettings": { "faded": true } } }
```

Move's **Move Value** filter, Advanced Scene Switcher and Stream Deck plugins can set it the same way.

## Install

**macOS** (needs OBS in /Applications and the Xcode command line tools):

```sh
sh tools/install.sh
```

**Windows** (OBS 30+), from the latest release in an administrator PowerShell:

```powershell
gh release download -R om-i-god/obs-blackout -p blackout-windows-x64.zip
Expand-Archive blackout-windows-x64.zip -DestinationPath blackout-windows-x64
cd blackout-windows-x64
powershell -ExecutionPolicy Bypass -File install.ps1   # copies blackout\ into C:\ProgramData\obs-studio\plugins\
```

Restart OBS after installing.

## Building and testing

```sh
sh tools/fetch-deps.sh        # OBS headers into deps/
cmake -S . -B build && cmake --build build
ctest --test-dir build        # fade maths + the filter running inside real headless OBS
```

The host test renders a test pattern through the filter and checks the pixels: untouched when up,
black with transparency kept when faded, part-way mid-fade, the hotkey both ways, renames, a
scene-collection reload, and that a saved fade reopens visible. CI runs the same test on Windows
(Direct3D 11) and attaches `blackout-windows-x64.zip` to every `v*` tag's release.
