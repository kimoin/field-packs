# guitar chords

A guitar sequencer for the **OP-1 field**. The white keys play chords. The first six black keys pick individual strings. Give each chord its own rhythm, from a single brush across the strings to a 32-step pattern. The sound comes from your synth.

[guitar chords.pack](../guitar%20chords.pack) · [User manual](manual.md) · [Build from source](../DEVELOPMENT.md)

![C major with a four-step picking pattern playing](manual/loop.png)

## Install

Beta **12** · **18,163 bytes** · OP-1 field OS **1.7.3** with [open-field](https://lap0573.github.io/open-field/).

1. Back up your music. Install open-field and its `base.pack` first. Stock firmware alone can't run packs.
2. Download the [pack file](../guitar%20chords.pack) with **Download raw file**. In USB disk mode, copy it into **packs** beside `base.pack`. Replace the old copy if you're updating.
3. Eject the drive and restart. Choose a synth sound. Hold **shift** and press **seq**, then choose **chords** with the blue knob. If you see **SEQ OFF**, press **seq**.

## Try it

Play the first white key for C major. Hold **shift** and turn the red knob to strum without recording. With **shift** still down, tap the second and fourth black keys in turn. Release **shift** and hold the first white key to repeat those two picks. Hold **help** for the controls and chord colours.

To change the fingering, hold **shift** and keep the **red knob pressed down**. Tap one of the first six black keys to select a string, then turn red to mute, open or fret it. Release both to keep the edit. Turn grey one click to restore the original grip.

**Chords and patterns are not saved across restarts.** Record the part to tape before switching off. Press **seq** on the sequencer page to bypass the pack without losing your work.

## Feedback and removal

[Report a problem](https://github.com/kimoin/field-packs/issues) with the pack version, the synth sound and the steps that led to it. To uninstall, remove `guitar chords.pack` from **packs** and restart. If the unit won't start normally, hold **help** while switching on to skip packs for one boot.

Guitar chords is an independent project, not made, endorsed or supported by Teenage Engineering. Changing firmware is at your own risk. Packs can read and write files on your unit. Install only packs you trust.

[MIT license](../LICENSE) · [Chord data and credits](../CREDITS.md) · [Release notes](changes.json) · [File size and SHA-256](../built.json)
