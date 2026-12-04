# Blackout: performance fade-to-black OBS filter (design)

## Intent
A filter you add to any source or scene. It fades that picture to true black and back, triggered live on stage. The fade has to be dependable while performing: one key per source, smooth timing, and reversible mid-fade.

## Goals
- A video filter that works on any source and on whole scenes (OBS allows filters on scenes).
- Its own **toggle hotkey for each filter instance**, so the feedback layer and the camera can each have their own key.
- Pressing the key mid-fade reverses the fade from its current level, with no jump.
- Separate **fade-out** and **fade-in** durations (default 3 s out, 1.5 s in), plus an **ease curve**: linear, smooth (smoothstep, the default) or slow-tail (power curve).
- A "Faded to black" checkbox in the filter properties. Ticking it starts a fade, which also makes it work from websocket and Move Value.
- **Starts visible** every time OBS loads, whatever state was saved.

## Non-goals and anti-goals
- It does not hook the eye icon. A hidden source doesn't render its filters, and OBS's Show/Hide transitions already cover that.
- It must never fade to transparent. The picture goes to black, not to whatever is underneath.
- It must not stutter or step. The fade is driven by frame time (`video_tick` seconds) rather than frame count.

## Constraints
- Native C, the same build and CI pattern as obs-corner-pin: CMake, deps fetched, GitHub Actions D3D11 Windows build, and a `v*` tag attaching the windows-x64 zip and install.ps1.
- No device names or personal paths in the repo. The README says what it does (house rules).

## Approaches considered
1. **Native C filter, own repo.** Chosen: it is the only option with per-filter hotkeys, and it matches the existing OBS plugin pipeline.
2. Lua script (like Mirror). Rejected: hotkeys are per-script, not per-filter.
3. A mode inside Recur. Rejected: Recur is a source, so it can't sit on a camera or a scene.

## Calls I made (correct any)
- Name **Blackout**, repo `om-i-god/obs-blackout` (private, like corner-pin), filter id `om_blackout_filter`. The id must never change after release.
- Rendering: a tiny effect that multiplies RGB by `1 - level` and **keeps alpha**. On a scene this gives a black output, and on a layered source the layer goes dark rather than see-through. Optional "Fade alpha too" checkbox, off by default.
- At level 0 the filter skips rendering entirely (zero cost when not in use).
- Hotkey is registered on the filter's own source, so it appears in Settings → Hotkeys. The builder must check where OBS lists filter hotkeys. If they are not listed usefully, register through the frontend with the parent source name plus the filter name in the label.
- Pure fade math (level stepping, reversal, curves) lives in a core C file with unit tests, as Corner Pin does.

## Left to the builder
- Effect file details, the properties layout and locale strings.
- Later, not v1: gamepad button (borrow Recur's SDL3 code) and a "flash" (momentary) mode.
