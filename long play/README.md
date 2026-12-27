# long play

A two-sided record player for the **OP-1 field**. Record a live set, import a track from the album or put together a side from pieces of tape. Each side holds **25 minutes**. Your regular album stays separate.

[long play.pack](../long%20play.pack) · [User manual](manual.md) · [Build from source](../DEVELOPMENT.md)

![Side A playing Sun on Tape while the gold bracket picks North Pier](long-play.svg)

## Install

Version **143** · **40,367 bytes** · OP-1 field OS **1.7.3** · built and tested with [open-field 0.51](https://lap0573.github.io/open-field/) (base 77).

1. Back up your music. You'll need open-field and its `base.pack` installed first. The original firmware alone can't run packs.
2. Open [long play.pack](../long%20play.pack) and choose **Download raw file**. In USB disk mode, copy it into **packs**, next to **base.pack**. If you're updating, replace the old copy.
3. Eject the drive and restart the OP-1 field. Open **settings → packs → long play**, or hold **COM** on the album page.

## Make your first record

On a blank side, press **T4** and wait for **ready**. In **manual**, press **T3** and wait for the red **rec** clock. Play a few bars. Press **T1** to stop and keep them.

When the arm is home, press **play**. The platter spins up, the arm swings across and the music starts when the needle lands. Hold **help** for the knobs, or follow the [manual](manual.md) to cue by hand, catch the first note automatically and flip the record.

## Keep your music safe

Each track is a 44.1 kHz, 16-bit stereo WAV. In USB disk mode, copy the whole **long play** folder to your computer, including `album.txt`. Do this before updating or removing the pack.

**Don't add or rename WAVs in that folder.** Long play can delete WAVs missing from its index on startup. Hold **shift** and press **T2** at rest to import music from tape or the regular album.

To uninstall, remove only `long play.pack` from **packs** and restart. If the unit won't start normally, hold **help** while switching it on until the first screen appears. That skips packs for one boot so you can remove the file in disk mode.

## About

Long play is an independent project, not made, endorsed or supported by Teenage Engineering. Changing firmware is at your own risk. Packs can read and write files on your unit. Install only those you trust.

[MIT license](../LICENSE) · [Credits](../CREDITS.md) · [Release notes](changes.json) · [File size and SHA-256](../built.json)
