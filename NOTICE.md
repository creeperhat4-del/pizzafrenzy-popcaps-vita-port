# Notice

The port's own code is under the MIT license (see [LICENSE](LICENSE)). The VPK also contains the projects below, built from
your VitaSDK. Their full license texts are in [licenses/LICENSES.txt](licenses/LICENSES.txt), which is also in the VPK as
`LICENSES.txt`.

| Project | Used for | License |
|---|---|---|
| [vita2d](https://github.com/xerpi/libvita2d) | drawing | MIT |
| [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) | compiling the drawing shaders on the Vita | LGPL-3.0 |
| [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) | extensions for the shader compiler | LGPL-2.1 |
| [Pthreads-embedded](https://github.com/vitasdk/pthread-embedded) | threads (VitaSDK's pthread library) | LGPL-2.1 |
| [mpg123](https://www.mpg123.de) | MP3 decoder (through libopenmpt) | LGPL-2.1 |
| [SDL 2](https://libsdl.org) | sound output and input | zlib |
| [libopenmpt](https://lib.openmpt.org) | music modules | BSD-3-Clause |
| [libvorbis and libogg](https://xiph.org) | Ogg Vorbis decoder | BSD-3-Clause |
| [libjpeg-turbo](https://libjpeg-turbo.org) | JPEG decoder | IJG, BSD-3-Clause and zlib |
| [OpenJPEG](https://www.openjpeg.org) | JPEG 2000 decoder | BSD-2-Clause |
| [zlib](https://zlib.net) | compression | zlib |
| [minimp3](https://github.com/lieff/minimp3) | MP3 decoder | CC0 |
| [taiHEN](https://github.com/yifanlu/taiHEN) | import stub only | MIT |
| [VitaSDK](https://vitasdk.org) with newlib and the GCC run-time libraries | toolchain | MIT; newlib: BSD-style; GCC libraries: GPL-3.0 with the GCC Runtime Library Exception |

**LGPL libraries.** All of the port's source is in this repository and `build.sh` builds the same program as the released VPK.
To use your own version of an LGPL library above, install it into your VitaSDK and run `build.sh` again.

Used only on your PC while building, not contained in the VPK: [Capstone](https://www.capstone-engine.org) (BSD-3-Clause),
the disassembler the translator uses, and [Pillow](https://python-pillow.org) (MIT-CMU), for the LiveArea pictures.

Not included, to be installed by the player: `libshacccg.suprx` (Sony), and optionally
[NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm) for trophies.

Pizza Frenzy, its program and its art belong to their owners. None of it is in this repository.
