# Building field packs

For installation and controls, see [Long Play](long%20play/README.md) or [Guitar Chords](guitar%20chords/README.md). Both are level-6 open-field cards. Neither patches firmware sites.

## Reproduce the packs

You'll need Git, Python 3 and a checkout of [open-field](https://github.com/LaP0573/open-field) next to this repository. Follow its [build instructions](https://github.com/LaP0573/open-field/blob/main/docs/build.md) to install open-xy and the Blackfin toolchain in `../open-field/open-xy/`. Version 141 used open-xy `f10f6bdc`. No firmware image is needed to build.

From the root of this repository:

```sh
git -C ../open-field pull --ff-only
python3 -I build.py --open-field ../open-field --out out/verify
```

Use a new or empty directory under `out/` for each run. That folder is gitignored. The finished pack stays at the repository root. For another toolchain location, add `--open-xy /path/to/open-xy`. The script extracts the tools, linker scripts and headers at the commit in [open-field.json](open-field.json) from Git history. If the commit is missing, fetch it in the open-field checkout.

The build checks the generated files and compares each pack with [built.json](built.json) and its `.pack` file at the repository root. Exit status 0 means an exact match, 1 a different pack and 2 a build error.

## Source layout

Each directory in [open-field.json](open-field.json) holds the pack source, manual, release notes and artwork. Edit `recipe.json` for the card and `profile.json` for the OS target. The `.s` files are generated. The [firmware interface reference](firmware-interfaces.md) is generated from the source bindings and [their descriptions](firmware-interfaces.json).

## Guitar Chords

`guitar_chords.cpp` handles the synth sequencer, chart and controls. Each of the 14 white keys has its own grip and up to 32 steps. Each step is a six-string mask; zero means a rest. `chords.svg` supplies the screen labels. The catalog picture and manual screenshots are separate from the pack.

The build uses the checked-in `shapes.h` with 740 grips. Only when updating the [chord data](CREDITS.md), run `python3 -I "guitar chords/pack_shapes.py" /path/to/lib/guitar.json`. The generator checks that every grip decodes to the original fret and finger positions.

To test, put `base.pack` and `guitar chords.pack` on an isolated emulator disk. Follow the [manual](guitar%20chords/manual.md). Check that a muted pick moves to a playable string in FITTED and stays silent in STRICT. Strumming and editing must leave the step count unchanged. Check HOLD, a queued chord change, and SEQ OFF.

## Long Play

Long Play has its own page, one `master_out` stage and one memory request.

### Display

`long-play.svg.make` contains the original 480 × 224 artwork. `display.h` binds each part once. The spindle is at (97, 105); both sides share the same 150 px arm pivoting at (207, 37). A rotating print over a fixed blue or green label gives a visible revolution every 1,800 ms. The highlights stay still. The lever follows hand cueing, not the automatic changer.

The SVG orders the layers, including the blank area, recording band, contact ring and cartridge. Circle transforms replace direct pixel writes. Seven separator nodes sample the side's cut boundaries independently of list scrolling. The usable radius is 54 px for 1,500 seconds, so very short cuts share pixels. Audio position is always stored in sample frames; the clock is more precise than the drawing.

Six firmware title placeholders serve both sides. The right-hand clock, row lengths, bracket, play triangle and four key captions use the base's paint helpers. `key_map()` supplies both the main-page captions and the T-key actions. The Shift shortcuts, delete confirmation, naming, level and import panels have separate input handling.

### Transport

`turntable.h` advances the motor and arm from elapsed milliseconds. One revolution is 4,096 angle units; the remainder is kept between frames. `pick` is a side-relative selection, `play_index` is an absolute track index, and `cue_at` is measured from the start of the side. Browsing does not seek.

From rest, the motor takes one second to reach speed. An automatic seek lifts for 600 ms, travels for 800–2,400 ms according to the chord between arm positions, hovers for 400 ms and lowers for 1,200 ms. The next file starts at contact. Stop can reverse a pending drop. With the arm already up, a manual drop goes straight to lowering.

At EOF, wait for the audio ring to empty. The stylus stays down during the one-second inter-cut gap. The last cut leads to a three-second runout, a one-second dwell, lift, 2.4-second return, one second at the cradle and a gentle lowering. The motor then coasts for three seconds. A pending side change waits for rest and any recording flush.

### Audio and storage

`long_play.cpp` handles input, file I/O and the audio callback. A side holds 66,150,000 frames at 44,100 Hz, or 264,600,000 bytes of stereo PCM before headers. Both sides share 48 slots. Recording stops at the side limit or the disk limit with a 1 MiB reserve.

The audio callback moves samples through a 65,536-frame ring (262,144 bytes of working memory, not part of the pack file). Playback replaces the master output. Recording copies the master without muting it. Manual recording starts on contact. Auto mode captures from the triggering block so the mechanical drop cannot lose the attack. Level preview meters without triggering.

Only the display thread opens and streams WAV files. Takes and imports append to the open side. `user/pf/long play/album.txt` is the index; `tracks.txt` is a readable listing. A take with no frames is discarded. Disk mode defers finalization until the disk is available.

### Testing a change

Use an [isolated emulator disk](https://github.com/LaP0573/open-field/blob/main/emulator/docs/emulator.md) with the matching `base.pack` and the new `long play.pack` in `user/pk/`. Use disposable recordings. Startup can remove WAVs not in the index.

- Capture frames with `--frames 5` when opening from Settings, holding COM and tapping COM to return. Also check LP → synth → COM → hold COM: the hold must land on the stock album, not the synth. With the arm at rest and short titles, the first Long Play frame should match the settled page pixel for pixel. No controls should appear on the previous screen.
- Browse while playing. The triangle stays with the playing song. Only the selected title should scroll, once, if it exceeds 134 pixels. Move away and back to replay it. Check that the bracket, triangle and duration stay clear of the text.
- Switch songs, cancel a drop with Stop, cue by hand and leave the page during playback.
- Play two consecutive cuts. Listen for a silent one-second gap with the needle down. Check the runout and that a flip waits for the platter to stop. Check frame timing during travel.
- Record manually, pause, resume and play on another page. Try auto with a sharp first note. Inspect the saved stereo WAV for its attack, duration and sample rate.
- Copy from the tape clipboard and both album sides. Rename, cancel a deletion, then confirm one. Restart to check persistence. Verify the 48-cut limit and a full side.

## Preparing a release

When releasing an update on `main`, increase the pack's version in `recipe.json` and the startup log by one over the existing public version. Update its `changes.json` with the player-facing changes and check the manual against the [open-field manual format](https://github.com/LaP0573/open-field/blob/main/docs/catalog.md#a-manual). Pull open-field before each build and stop if the pull fails.

```sh
python3 -I build.py --open-field ../open-field --make --out out/generate
python3 -I build.py --open-field ../open-field --update --out out/release
python3 -I build.py --open-field ../open-field --out out/check
```

`--make` refreshes generated sources and documentation. `--update` replaces the root pack and manifest, refusing a different binary with the same or a lower version. Skip `--update` for documentation-only changes.

Before committing, configure the [publication hook](hooks/commit_check.py) with `git config core.hooksPath hooks` and the local paths listed in its header. It runs open-field's [strict publication check](https://github.com/LaP0573/open-field/blob/main/docs/checking.md) against the staged tree. The check needs your own OS and bootloader records and display folder. Keep them, device logs and emulator disks outside this repository.

For an open-field catalog entry, point the repository at this one. Use `<name>.pack` at the root, plus `<name>/manual.md`, `<name>/picture.png` and `<name>/changes.json`. See the [catalog guide](https://github.com/LaP0573/open-field/blob/main/docs/catalog.md) for the listing process.
