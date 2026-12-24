# guitar chords

A guitar sequencer for the **OP-1 field**. The white keys play chords. The first six black keys pick strings. The last four strum down or up at two speeds. Give each chord its own pattern of up to 32 steps. The sound comes from your synth.

[guitar chords.pack](../guitar%20chords.pack) · [User manual](manual.md) · [Build from source](../DEVELOPMENT.md)

![Open C major on a six-string fretboard with a blue pick and a four-step pattern playing](guitar-chords.svg)

## Install

Beta **16** · **25,353 bytes** · OP-1 field OS **1.7.3** with [open-field](https://lap0573.github.io/open-field/).

1. Back up your music. Install open-field and its `base.pack` first. Stock firmware alone can't run packs.
2. Download the [pack file](../guitar%20chords.pack) with **Download raw file**. In USB disk mode, copy it into **packs** beside `base.pack`. Replace the old copy if you're updating.
3. Eject the drive and restart. Choose a synth sound. Hold **shift** and press **seq**, then choose **gtrchords** with the blue knob. If you see **SEQ OFF**, press **seq**.

## Try it

1. Tap the first white key for C major. Look for **KEY 1** and **0 STEPS**.
2. Try the last four black keys: **down, up, slow down, slow up**. Hold **shift** and tap **7, 8, 9, 10** to record those four steps.
3. Release **shift**. Tap the white key for one pass or hold it to loop. Press **shift + left** to remove the last step.

![White keys play chords. Black keys 1–6 pick strings. Keys 7 and 8 strum down and up. Keys 9 and 10 strum slowly down and up.](manual/keyboard.png)

Slow strums leave three times as much space between strings and ring longer. During playback, each strum crosses the beat at its midpoint. Turn red to **1/4** to give the strokes more room.

Hold **help** for the knobs and chord colours. Use the arrows to shift all chords up or down by up to three octaves. Press **lift** to copy the selected key's chord and pattern, then **drop** to paste them onto another key.

To record your own strum, hold **shift** and turn red **without pressing it**. This records only while playback is stopped.

Lock a scale and play the pattern, hold the white key, or leave **HOLD** ringing a chord. Tap a black string key to step that string through the scale notes on the visible neck. A pattern keeps the tap silent and shows the new note. A pick that lands on that string plays the note now shown. A chord that **HOLD** is still ringing moves that string to the new note. Hold **shift** and tap red while the new fingering is showing to save it. When playback stops, the chord comes back. Save first if you want to keep the alteration.

## Build your own chord

Hold **shift** and press **red** until **EDIT** pulses, then **release both**. Turn grey to choose the first fret. **POS 1** shows frets 1–4 below the nut. Higher positions give you five rows: **POS 5** shows frets 5–9.

Tap one of the first six black keys to select and hear a string. Turn red to change it, then tap again to listen. In the top row at **POS 5**, an **X** is silent, a **ring** plays the open string and a **filled dot** plays fret 5. Play any white key to preview the whole chord. Press red to exit.

![A custom E minor chord at POS 5 with open G and notes at frets 5 and 9](manual/positions.png)

When the screen says **POS**, grey slides your shape one fret at a time. Open and muted strings stay put. A shape using the fifth row stops at **POS 2** on the way down. Turning blue or ochre replaces the edit and returns grey to **GRIP**.

Chords, patterns, the scale and the other settings are kept when you switch off. **HOLD** starts off. A fingering you are still trying with the black keys is kept after you save it. Press **seq** on the sequencer page to bypass the pack without losing your work.

## Feedback and removal

[Report a problem](https://github.com/kimoin/field-packs/issues) with the pack version, the synth sound and the steps that led to it. To uninstall, remove `guitar chords.pack` from **packs** and restart. If the unit won't start normally, hold **help** while switching on to skip packs for one boot.

Guitar chords is an independent project, not made, endorsed or supported by Teenage Engineering. Changing firmware is at your own risk. Packs can read and write files on your unit. Install only packs you trust.

[MIT license](../LICENSE) · [Chord data and credits](../CREDITS.md) · [Release notes](changes.json) · [File size and SHA-256](../built.json)
