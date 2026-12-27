# long play

A two-sided record player for the **OP-1 field**. Record a live set, import a track from the album or put together a side from pieces of tape. Each side holds **25 minutes**. Your regular album stays separate.

[long play.pack](../long%20play.pack) · [User manual](manual.md) · [Build from source](../DEVELOPMENT.md)

![Side A playing Sun on Tape while the gold bracket picks North Pier](long-play.svg)

## Install

Version **144** · **42,271 bytes** · OP-1 field OS **1.7.3** with [open-field](https://lap0573.github.io/open-field/).

1. Back up your music. You'll need open-field and its `base.pack` installed first. The original firmware alone can't run packs.
2. Open [long play.pack](../long%20play.pack) and choose **Download raw file**. In USB disk mode, copy it into **packs**, next to **base.pack**. If you're updating, replace the old copy.
3. Eject the drive and restart the OP-1 field. Open **settings → packs → long play**, or hold **COM** on the album page.

## Make your first record

On a blank side, press **T4** and wait for **ready**. In **manual**, press **T3** and wait for the red **rec** clock. Play a few bars. Press **T1** to stop and keep them.

When the arm is home, press **play**. The platter spins up, the arm swings across and the music starts when the needle lands. Hold **help** for the knobs, or follow the [manual](manual.md) to cue by hand, catch the first note automatically and flip the record.

## Keep your music safe

Before updating or removing the pack, wait for the arm to park. In USB mode, copy the whole **long play** folder to your computer. Each track is a 44.1 kHz, 16-bit stereo WAV. `album.txt` stores the sides and playing order. `tracks.txt` is a readable copy of the list.

Long Play checks the folder when you eject from MTP or restart. Missing WAVs drop off the list and free up time on their side. An empty folder leaves both sides blank. Press **T1 (ok)** to dismiss the change notice.

Long Play can't load WAVs you add from a computer. They stay on disk but don't appear as tracks. **Import** (**shift + T2**) only copies from the tape clipboard or the regular album. Rename tracks on the unit, because a WAV renamed on the computer counts as missing.

**To restore a backup**, copy `album.txt` and its WAVs back together before ejecting. If the index is missing or unreadable, back up any remaining WAVs first. Long Play won't record over them while it waits for the index.

To uninstall, remove only `long play.pack` from **packs** and restart. If the unit won't start normally, hold **help** while switching it on until the first screen appears. That skips packs for one boot so you can remove the file in disk mode.

## About

Long play is an independent project, not made, endorsed or supported by Teenage Engineering. Changing firmware is at your own risk. Packs can read and write files on your unit. Install only those you trust.

[MIT license](../LICENSE) · [Credits](../CREDITS.md) · [Release notes](changes.json) · [File size and SHA-256](../built.json)
