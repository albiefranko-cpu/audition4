# AUDITION 4 — for PS Vita

A rhythm-dance game for PS Vita, built on an optimized offline engine, with a new kinetic
("Persona-5"-inspired) red/ink UI, your Audition 2 avatar and dance moves, and the real AU2 sounds.

## What's new vs the old A2O build
- **Rebranded to Audition 4** (title screen, LiveArea, in-game).
- **New kinetic UI** — animated red/ink menus (title, song select) and a matching in-game HUD,
  with drifting diagonals, halftone and shards instead of the old Frutiger-Aero look.
- **Mobile touch buttons removed** on Vita — it uses the hardware buttons/stick.
- **Added track:** "It's Going Down Now" (ATLUS / Lotus Juice), 112 BPM.
- **New mode — FLASH BEAT:** arrows flash up then hide ("MEMORIZE" -> "RECALL!"); hit the sequence
  from memory. Cycle to it with the mode button on song select.
- **Modern avatar rendering:** glossy toon specular, brighter anime rim light, soft ambient
  occlusion — done with multiplies only (no `powf`), so it's *lighter* than the old lighting, no lag.
- Engine fixes: resilient text rendering (no more dropped glyphs on big headings), lighter menus.

## Build it on GitHub (no toolchain on your PC)
1. Create a new empty GitHub repo.
2. Put **everything in this folder** at the repo root (including the hidden `.github/` and
   `.gitignore`) and push.
3. Open **Actions** → the `build-vita` job runs automatically → download the **Audition4**
   artifact → unzip for `Audition4.vpk`.

### Local build (optional)
Needs [VitaSDK](https://vitasdk.org) + `vitaGL vitashark math-neon sdl2` via `vdpm`.
```
export VITASDK=/usr/local/vitasdk
cd vita && mkdir build && cd build && cmake .. && make -j   # -> Audition4.vpk
```

## Install on the Vita
1. Install `Audition4.vpk` with VitaShell.
2. Put your game data in `ux0:data/A2V/`:
   - `songs/` (your `.ogg` tracks) + `songs.txt`, `stages/` + `stages.txt`,
     `avatar_power/`, `hud/`, `sfx/` — the layout exported from your Audition 2 install.
   - **Add the new track:** copy `data/songs/going_down.ogg` into `ux0:data/A2V/songs/`,
     and append the single line in `data/songs_add.txt` to your `ux0:data/A2V/songs.txt`
     (it's one tab-separated row).

## Settings (no rebuild needed)
`ux0:data/A2V/settings.txt` is written on first run; edit any time:
```
cel 1       # toon shading  (1 on / 0 off)
outline 1   # toon outline  (1 on / 0 off)
```
The in-game Options screen also toggles these (Square = toon, X = outline).

## Notes / honest status
- The kinetic UI is a **2D parallax homage** to the Persona-5 look (animated skewed panels,
  halftone, shards) running in the engine's lightweight GL subset — not a literal 3D-rendered menu.
- The in-game stage (e.g. "Neon Grid") is separate from the UI theme and can be changed in select.
- Results screen still uses the previous layout; the title/select/HUD are the restyled ones.
