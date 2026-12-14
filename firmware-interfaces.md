# The firmware's functions our code uses

Made by open-field's `tools/interfaces.py` from the sources and from `firmware-interfaces.json`; change those, not this page.

This page lists the functions of the firmware that `long play` calls, for OS 1.7.3. For each it says where the function stands, what the caller hands over, what comes back and which thread our code calls it on. It says nothing of how a function works inside: that is not needed to call it, and it is not written down in this repository ([CONTRIBUTING.md](https://github.com/LaP0573/open-field/blob/main/CONTRIBUTING.md), "Writing about the firmware").

**Every address belongs to one firmware file**, OS 1.7.3. On another version each one has to be found again ([methods](https://github.com/LaP0573/open-field/blob/main/docs/methods.md), "Moving the work to another firmware version").

There are 12 functions bound in the sources. 12 are described below, by subject.

## Files on the unit's disk

A track is longer than the base's own file helper can write in one piece, so the audio is read and written with the firmware's file calls, from the frame callback only. The list of tracks stays a small file and uses the base's helper. One file is either read with the first family or written with the second, never both at once. A path is counted from the top of the disk.

| Address | The call | What the caller hands over and gets back | Called from |
| --- | --- | --- | --- |
| `0x8fc8a9d8` | `int file_open(const char* path, const char* mode)` | Opens a file for reading. The mode is the firmware's own read-mode text. Answers a descriptor, which may be 0, or a negative number when the open failed. | The display thread. Not the audio thread. |
| `0x8fc8a9a8` | `int file_read(void* buffer, int size, int count, int descriptor)` | Reads `count` items of `size` bytes into `buffer` from a file opened with `file_open`. The descriptor is the fourth argument. Answers how many items were read. | The display thread. Not the audio thread. |
| `0x8fc8a994` | `int file_close(int descriptor)` | Closes a file opened with `file_open`. | The display thread. Not the audio thread. |
| `0x8c0a3630` | `int file_seek(int descriptor, unsigned offset_low, unsigned offset_high, int from)` | Moves to a place in a file opened with `file_open`. The place is 64 bits, the low word then the high word. `from` 0 counts from the start of the file. Answers the low word of the new place. | The display thread. Not the audio thread. |
| `0x8fcba988` | `int file_make(const char* path, const char* mode)` | Opens a file with the file class. The mode text `w+b` makes the file anew. Answers a handle, or -1 when the open failed. | The display thread. Not the audio thread. |
| `0x8fcba8c0` | `int file_write(const void* data, unsigned size, unsigned count, int handle)` | Writes `count` items of `size` bytes into a file opened with `file_make`. The handle is the fourth argument. Answers how many items were written, or 0 when the write failed. | The display thread. Not the audio thread. |
| `0x8fcba8ac` | `void file_shut(int handle)` | Closes a file opened with `file_make`. | The display thread. Not the audio thread. |
| `0x8c0a4730` | `long long free_space(const char* path)` | The free bytes of the file system the path names, as one 64-bit number, or -1 when it cannot say. The path is `/yaffs2`, the text the firmware's own callers hand over. | The display thread. Not the audio thread. |
| `0x8c051f88` | `int rename(const char* from, const char* to)` | Gives a file another path. Both paths are counted from the top of the disk. Answers 1 when the rename was made, and 0 when it was not. Naming a song uses it so the WAV in the pack folder carries the song's name. | The display thread. Not the audio thread. |

## Reading the tape clipboard and album

The add page reads the source audio in blocks and writes a new WAV in the pack's folder. The source is opened only for reading. The clipboard or album metadata gives the length in frames.

| Address | The call | What the caller hands over and gets back | Called from |
| --- | --- | --- | --- |
| `0x8d501008` | `int part_open(const char* name)` | Opens a named audio partition. The caller passes the name of an album side or a clipboard track and treats a negative handle as a failed open. | The display thread. Not the audio thread. |
| `0x8d500688` | `int part_read(int handle, unsigned offset, unsigned bytes, void* buffer)` | Reads into `buffer` at a byte `offset` from the start of the open partition. The caller rounds `bytes` up to a multiple of 512, keeps only the requested frames and stops the copy on a negative result. | The display thread. Not the audio thread. |
| `0x8d500438` | `int part_shut(int handle)` | Closes the handle returned by `part_open`, including when a copy is interrupted. The caller does not use the result. | The display thread. Not the audio thread. |
