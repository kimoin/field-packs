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

`guitar_chords.cpp` handles the synth sequencer, chart and controls. Each of the 14 white keys has its own grip and up to 32 steps. A step holds a six-string mask, a stroke type and up to five timing offsets for a hand sweep. An empty pick is a rest. `chords.svg` supplies the screen labels. The catalog picture and manual screenshots are separate from the pack.

The build uses the checked-in `shapes.h` with 740 grips. Only when updating the [chord data](CREDITS.md), run `python3 -I "guitar chords/pack_shapes.py" /path/to/lib/guitar.json`. The generator checks that every grip decodes to the original fret and finger positions.

Both READMEs use [guitar-chords.svg](guitar%20chords/guitar-chords.svg). The beta and stable catalog tiles use the same transparent PNG, rendered from [picture.svg](guitar%20chords/picture.svg). The [keyboard map](guitar%20chords/manual/keyboard.svg) is manual artwork. None of these illustrations goes into the pack.

```sh
rsvg-convert "guitar chords/picture.svg" -o "guitar chords/picture.png"
rsvg-convert "guitar chords/manual/keyboard.svg" -o "guitar chords/manual/keyboard.png"
```

### Guitar Chords checks before release

Test the root pack with `base.pack` on an isolated emulator disk, then repeat on the OP-1 field. Record the pack's SHA-256 from [built.json](built.json), OS, synth sound and tempo with the results. Start with a short-release sound, **HOLD** off and a fresh key.

- Follow the [quick start](guitar%20chords/manual.md). Black keys 7–10 play down, up, slow down and slow up. With a six-string grip, check for 3 ticks between strings on 7–8 and 9 ticks on 9–10. Uninterrupted live strokes release together 48 or 96 ticks after the first string. Preview adds no steps. Shift + 7, 8, 9, 10 adds four.
- Tap black keys 2, 4, 2 within one beat. The second bass pick must end the first and start its own beat (96 ticks), without shortening the G. Try a Shift + red sweep live and in a pattern followed by five eighth-note rests. Each string should release 96 ticks after its own attack. Muting a string or changing grip should release the old notes immediately.
- Press grey with and without Shift, stopped and playing. The four steps must remain. Turn grey with Shift to switch END/NOW and back. Shift + left removes one step. Check that the grey press cells on HELP are blank.
- Loop the four strokes on a six-string grip at 1/8. The first stroke starts on key-down. Later normal strokes run from 8 ticks before the beat to 7 ticks after it; slow strokes run from 23 ticks before to 22 ticks after. Repeat with swing at 75, a short step, a hand sweep and a shorter grip. Strokes should tighten to fit, keeping the midpoint on the beat. Release early in END and check that no extra loop starts.
- In END, play a Cm7 picking pattern and queue F starting with a strum. Listen for F replacing Cm7 one string at a time, with the middle of the strum on the boundary and no second attack. Release F before the first attack to cancel, then release during the strum to confirm F plays through. Try a late press, a partial hand sweep and HOLD. Outgoing strings omitted by the new strum should stop at the boundary.
- Tap the white key, then try holding it. In END, releasing mid-loop should finish the pass. Hold a second key through the boundary to switch chords. In NOW, changes and releases should be immediate. Turn HOLD on and tap Shift + red: playback should stop without adding a step or clearing HOLD.
- Hold Shift and turn red well past the last string in one continuous sweep. Expect one step and one pass over the playable strings. Pause half a second, turn the same way again, then reverse. Expect three steps. Press Shift + left once and check that two remain. Repeat with fast and slow turns and different grips. Press red down with Shift held, select a muted string and turn to open it. The step count must not change. Repeat in STRICT.
- Hold Shift and red for 600 ms without turning. Check that EDIT pulses slowly and RED EXITS stays readable. Release both in either order. Turn grey to POS 5, select a string and turn red. Editing should leave playback running. Preview with any white key: the pattern stops, the current chord sounds until release and the selected key stays the same. Press red to exit without changing HOLD or the step count.
- In EDIT, tap black keys 1–6 in FITTED and STRICT. Check the current frets, open strings, silent X marks and octave. Hold two keys and release them separately. Changing a fret or exiting must release the audition without cutting a later pattern note on the same string. Keys 7–10 stay silent. No steps are added, even with Shift held.
- At POS 1 check the separate X/O strip, ivory nut and frets 1–4. At POS 5 the top row accepts X, open or fret 5; the bottom row plays fret 9. Check the fret number and scale rings follow the rows. Play the manual's E minor shape (X 7 9 0 5 7) and verify the open G stays at G when sliding.
- With a fifth-row note, grey must stop at POS 2 and POS 20 (frets 20–24). Move that note to row four and slide back to POS 1. Check the key recalls its shape and only exact built-in fingerings show numbers. Turn blue or ochre to return to GRIP.
- On a fresh C key, record black key 1 with Shift. Play it back: expect a bass note in FITTED and silence in STRICT. Try Shift + right for a rest and Shift + left to undo. Check the 32-step limit and listen for even loop boundaries with swing on.
- Try a sampled instrument. Check both octave limits, then return to zero. Check for stuck notes when changing octave mid-pattern. Tap blue with Shift to toggle the lock; hold it with Shift to toggle the scale rings without changing the lock.
- Press seq for SEQ OFF during playback. Check that the pattern stops and the keyboard plays ordinary synth notes. Re-enable and check the pattern is still there. Restart and check that the chords, patterns and settings are still there.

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

Use an [isolated emulator disk](https://github.com/LaP0573/open-field/blob/main/emulator/docs/emulator.md) with the matching `base.pack` and the new `long play.pack` in `user/pk/`. Use disposable recordings.

- Capture frames with `--frames 5` when opening from Settings, holding COM and tapping COM to return. Also check LP → synth → COM → hold COM: the hold must land on the stock album, not the synth. With the arm at rest and short titles, the first Long Play frame should match the settled page pixel for pixel. No controls should appear on the previous screen.
- Browse while playing. The triangle stays with the playing song. Only the selected title should scroll, once, if it exceeds 134 pixels. Move away and back to replay it. Check that the bracket, triangle and duration stay clear of the text.
- Switch songs, cancel a drop with Stop, cue by hand and leave the page during playback.
- Play two consecutive cuts. Listen for a silent one-second gap with the needle down. Check the runout and that a flip waits for the platter to stop. Check frame timing during travel.
- Record manually, pause, resume and play on another page. Try auto with a sharp first note. Inspect the saved stereo WAV for its attack, duration and sample rate.
- Copy from the tape clipboard and both album sides. Rename, cancel a deletion, then confirm one. Restart to check persistence. Verify the 48-cut limit and a full side.
- Open MTP with Shift + COM, then T4. Remove one WAV from the test folder, eject with T4 and check both sides, remaining time and `tracks.txt`. Repeat with all WAVs gone and with an empty folder. Restart to confirm the tracks stay gone.
- Leave the change notice up for five seconds, switch to synth and return. The notice should still be there. Press T1 once to clear it without flipping sides, then again to flip.
- Remove or damage `album.txt` with WAVs still present. Check the restore prompt, try recording and verify the files haven't changed. Restore the whole backup over MTP and play a track without restarting. Unlisted WAVs must survive startup, import, recording and rename.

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
