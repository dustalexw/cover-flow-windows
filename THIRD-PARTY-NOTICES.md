# Third-party notices

Cover Flow for Windows is built with the following components. Each is used as a
separately linked shared library (DLL), so it can be replaced with a compatible build.

| Component | Use | License |
|---|---|---|
| [Qt 6](https://www.qt.io) (Core, Gui, Network, Multimedia, Qml, Quick, Quick Controls 2) | Application framework, audio output | LGPL 3.0 |
| [FFmpeg](https://ffmpeg.org) (libavformat, libavcodec, libswresample, libavutil) | Audio decoding and resampling, embedded artwork | LGPL 2.1 or later (built without GPL components) |
| [TagLib](https://taglib.org) | Reading tags | LGPL 2.1 / MPL 1.1 |
| [projectM 4](https://github.com/projectM-visualizer/projectm) and [GLEW](https://glew.sourceforge.net) | MilkDrop visualizer | LGPL 2.1 / Modified BSD |
| [ONNX Runtime](https://onnxruntime.ai) | Running karaoke (vocal separation) models | MIT |

Compiled into the program: [pocketfft](https://github.com/mreineck/pocketfft) (karaoke spectra,
BSD 3-Clause, notice kept in `third_party/pocketfft`). The karaoke model settings catalog
comes from Ultimate Vocal Remover's [application data](https://github.com/TRvlvr/application_data)
(two-stem MDX entries). Karaoke models themselves are not included: you add your own.

Online lookups use [LRCLIB](https://lrclib.net) (lyrics), [MusicBrainz](https://musicbrainz.org)
(album search) and the [Cover Art Archive](https://coverartarchive.org) (covers). Only the
title and artist you search for are sent; audio never leaves your computer.

The source for these libraries is available from their project sites; the exact versions
are pinned by `vcpkg.json` (FFmpeg, TagLib) and `.github/workflows/build.yml` (Qt).
