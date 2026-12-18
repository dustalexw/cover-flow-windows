# Cover Flow for Windows

A Windows port of [Cover Flow](https://github.com/dustalexw/cover-flow), the macOS music
player built around browsing a record collection by its covers. It is written in C++ with
Qt 6 / QML, and uses FFmpeg for decoding and TagLib for tags, like the Mac app.

![Cover Flow](docs/screenshot-coverflow.png)

## Status

The core player and most of the Mac app's features are working; the rest are being
ported in rounds. See [docs/PORTING.md](docs/PORTING.md) for the full
parity checklist.

**Working now**
- Import files and folders (menu or drag and drop). Files stay where they are, or turn on
  Settings › Media and Demo › Keep media organized to copy or move them into
  `Music\Cover Flow` as Artist › Album › “01 Title”. Organize Existing Music does the same
  for what's already imported.
- The 3D Cover Flow (same geometry, spring and wheel/drag/touchpad rules as the Mac app)
  and a grid with marquee selection. Search and sort options.
- Album track panel coloured from the cover, Edit Album Info and Edit Track Info, Replace
  or Find Artwork Online. Edits and new covers can also be saved into the audio files'
  tags (Settings › General › Editing).
- Back covers and disc art: found beside your music (`Back.jpg`, `CD1.png`, Scans and
  Artwork folders) or embedded in the files, or chosen from a file. Turn a cover over in
  Cover Flow with F, Alt-click or Flip to see the back with its discs sliding out.
- Vinyl and cassette: show albums as CDs, records or cassettes (or pick by genre and
  year), with the record or tape sliding out to play, and analog sound (surface noise,
  clicks, rumble, wow and flutter, tape hiss by tape type, saturation) that fades with
  playback. Settings › Analog.
- More media and sound: 8-track cartridges, CD player effects (spin-up, seeks, skips,
  Mega Bass), the full vinyl and cassette engine with condition presets, record speeds and
  a pitch fader, and scratching a record or tape by dragging it.
- Jewel-case flip with booklets, online back cover, disc art and booklet search, and
  Cover Flow themes.
- Colors & Scene: a scene grown from the cover behind the album panel, with your own colours.
- A music visualizer with eight styles (Ctrl+3), plus MilkDrop presets through projectM.
- Karaoke (Ctrl+5): add a UVR MDX-Net vocal model (`.onnx`), prepare a track once, then
  play its instrumental, its vocals or your own mix of the two, with the lyrics.
- Last.fm scrobbling with an offline queue (Settings › Last.fm).
- A demo collection of five synthesized albums with drawn covers.
- Gapless playback of MP3, AAC/ALAC, FLAC, WAV, AIFF, Ogg, Opus, APE, WavPack, WMA, DSD
  and more through FFmpeg, with queue, shuffle, repeat, Play Next and Add to Queue. The
  queue and position are saved.
- Album View mini-player (Compact / Large / Immersive, keep on top, auto-hiding controls).
- Synced and plain lyrics: `.lrc` sidecars, imports, and LRCLIB search.
- Dark, light and system themes. Windows media controls: the volume flyout and lock
  screen show the playing track and cover, and the keyboard's media keys work from any app.

## Download

Every push builds a Windows package on GitHub Actions: open the latest run of the
**Build** workflow and download the `Cover-Flow-Windows-x64` artifact. Unzip it anywhere
and run `CoverFlow.exe`. Windows 10 or 11, 64-bit.

## Where data lives

`%APPDATA%\CoverFlow\CoverFlow` holds `Library.json`, `Playback.json`, `Artwork\`,
`Lyrics\`, `Karaoke\` (models and prepared stems) and `Demo\`, in the same formats as the Mac app; album and track fields that
only the Mac app knows about are kept when Windows saves the file. Last.fm credentials are
kept in Windows Credential Manager. Settings are in the registry under
`HKEY_CURRENT_USER\Software\CoverFlow\CoverFlow`. Set `COVERFLOW_DATA_DIR` to keep data
somewhere else (handy for a portable copy).

## Building

Requirements: Visual Studio 2022, CMake 3.21+, Ninja, Qt 6.8 (MSVC 2022 64-bit, with
Qt Multimedia), and [vcpkg](https://vcpkg.io).

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DPKG_CONFIG_EXECUTABLE="$PWD/build/vcpkg_installed/x64-windows/tools/pkgconf/pkgconf.exe"
cmake --build build
ctest --test-dir build --output-on-failure
```

vcpkg builds TagLib and FFmpeg from `vcpkg.json` on the first configure (FFmpeg takes a
while). On Linux, the system packages work too (`qt6-*-dev`, `libtag1-dev`, `libav*-dev`),
which is how the tests also run in CI.

The tests cover the LRC parser and lyric storage, tag reading and album grouping,
Library.json compatibility with the Mac app, tag and artwork writing, back cover and disc
art discovery, Last.fm signing and queueing, the analog effects, media folder
organizing, the demo collection, the LRCLIB/MusicBrainz client including
Retry-After handling, decoding and seeking, the queue rules, and real-time gapless
playback (skipped on machines without an audio device).
