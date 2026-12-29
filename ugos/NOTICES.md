# Orange Encoder for UGOS Pro 0.1.9.0001

## Application source and build

Orange Encoder © ChocoOrange27, GPL-3.0-only. The package includes the license in `LICENSE`.
The [release](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/ugos-v0.1.9.0001)
and [application source](https://github.com/ChocoOrange27/Orange-Encoder/tree/ugos-v0.1.9.0001/ugos)
use the tag `ugos-v0.1.9.0001`.

The [staging script](https://github.com/ChocoOrange27/Orange-Encoder/blob/ugos-v0.1.9.0001/ugos/tools/stage.py)
requires Python 3.11 or newer. It verifies both upstream archives by SHA-256 and
builds the service with Go 1.26.12 for Linux amd64, with cgo disabled. The render
build requests access to the render group on UGOS Pro 1.20 or newer.
Use [UGREEN ugcli](https://developer.ugnas.com/cn/doc/tools/ugcli) 1.1.0.31
on Linux x86-64. From the repository root, run

```sh
python3 ugos/tools/stage.py .work/ugos/render --build 1 --render --download
cd .work/ugos/render
ugcli check
ugcli pack --arch amd64 --product-series nasync --build 1
```

The upload package contains the compiled Go runtime and standard library.
See `LICENSE-Go` for the BSD terms and [Go 1.26.12](https://github.com/golang/go/tree/go1.26.12)
for [source](https://go.dev/dl/go1.26.12.src.tar.gz) and
[toolchain build instructions](https://go.dev/doc/install/source).

## FFmpeg and ffprobe

Orange Encoder launches two unmodified executables from the
[FFmpeg-Builds Linux x86-64 static GPL archive](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-12-28-13-27/ffmpeg-n8.1.4-54-gc9f829d653-linux64-gpl-8.1.tar.xz).
The package includes the original GNU GPL version 3 text at `licenses/ffmpeg/LICENSE.txt`.
See the [upstream licensing notes](https://github.com/FFmpeg/FFmpeg/blob/c9f829d6537c35a5754b54464cc884e3ad4b69ac/LICENSE.md)
for component terms. The build enables GPL and version 3 code and disables
libfdk-aac. The app uses FFmpeg's native AAC encoder. Run `bin/ffmpeg -buildconf`
for the full configuration and `bin/ffmpeg -L` for the program's license notice.

- Archive SHA-256 `36c52e9476011fc7488035ac39f7586d8214e2a33df3d25737075cad9927f339`
- Local cache name `.tools/ugos/ffmpeg-n8.1.4-54.tar.xz`
- [FFmpeg n8.1.4-54-gc9f829d653 source](https://github.com/FFmpeg/FFmpeg/tree/c9f829d6537c35a5754b54464cc884e3ad4b69ac)
  and [source archive](https://github.com/FFmpeg/FFmpeg/archive/c9f829d6537c35a5754b54464cc884e3ad4b69ac.tar.gz)
- [FFmpeg-Builds build scripts and configuration](https://github.com/FFmpeg-Builds/FFmpeg-Builds/tree/a6222845551dbde93de4ada2df6b9e3b0057830a)
  and [recipe archive](https://github.com/FFmpeg-Builds/FFmpeg-Builds/archive/a6222845551dbde93de4ada2df6b9e3b0057830a.tar.gz)
  from [autobuild-2026-12-28-13-27](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-12-28-13-27).
  The [build scripts](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/LICENSE)
  are © 2020–2026 BtbN, MIT.

### Dependency sources and rebuilding

The [dependency recipes](https://github.com/FFmpeg-Builds/FFmpeg-Builds/tree/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d)
identify upstream repositories, revisions, source downloads and build commands.
For example, the selected recipes include
[x264](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d/50-x264.sh),
[x265](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d/50-x265.sh),
[SVT-AV1](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d/50-svtav1.sh),
[libvpx](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d/50-libvpx.sh)
and [Opus](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/scripts.d/50-libopus.sh).
Follow each recipe's `SCRIPT_REPO` and `SCRIPT_COMMIT` or archive URL to
retrieve the library's source. The recipe archive contains build instructions.
Library source trees are fetched separately.

Use Bash and Docker in the pinned FFmpeg-Builds checkout.
[generate.sh](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/generate.sh)
assembles the dependency configuration for the
[linux64-gpl variant](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/variants/linux64-gpl.sh).
The [8.1 add-in](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/addins/8.1.sh)
selects the moving `release/8.1` branch. To use the exact release source, insert
`git checkout --detach c9f829d6537c35a5754b54464cc884e3ad4b69ac` immediately after
`cd ffmpeg` in the generated build commands inside
[build.sh](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/build.sh).
Then run `./makeimage.sh linux64 gpl 8.1` followed by `./build.sh linux64 gpl 8.1`.
The build embeds the current date. A fresh compilation can differ in bytes.

The [upstream retention policy](https://github.com/FFmpeg-Builds/FFmpeg-Builds/blob/a6222845551dbde93de4ada2df6b9e3b0057830a/README.md#release-retention-policy)
keeps the latest 14 daily builds and the last build of each month for two years.
The dated binary URL may expire. Keep the verified archive in the local cache
for identical staging inputs. The [Orange Encoder release](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/ugos-v0.1.9.0001)
also provides the FFmpeg source and FFmpeg-Builds recipe archives.

## UGOS Core SDK 1.8.2

The [published npm package](https://www.npmjs.com/package/@ugreen-nas/core/v/1.8.2)
provides the ES module sources used in this application.
The exact [SDK archive](https://registry.npmjs.org/@ugreen-nas/core/-/core-1.8.2.tgz)
has SHA-256 `eb994745b4725cc4d2ab0240e96ce1dc475340a7f164443efaa6ca7c5608311f`
and is cached as `.tools/ugos/core.tgz`. The publisher's package manifest specifies
`tsdown` for its build. The application staging script copies the distributed
`ugos-core`, `cloudWindow` and shared modules, changes module suffixes and imports
from `.mjs` to `.js`, and replaces `process.env.NODE_ENV` with `"production"`.

MIT License

Copyright (c) 深圳市绿联科技股份有限公司

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
