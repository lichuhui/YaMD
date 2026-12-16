# Third-party image codecs and libraries

All image decoders are vendored under `third_party/` so the build does not
download code at configure or compile time. Each one is built as its own
static library target with warnings disabled for that target; YaMD's strict
warning policy (`yamd_set_warnings`: `/W4 /WX` on MSVC, `-Wall ... -Werror` on
GCC/Clang) applies only to YaMD's own sources.

| Component | Version | Upstream | License | Vendored path | Build target |
|---|---|---|---|---|---|
| libwebp | 1.6.0 | <https://github.com/webmproject/libwebp> | BSD-3-Clause (`COPYING`, `PATENTS`) | `third_party/libwebp/` (`src/`, `sharpyuv/`, `cmake/`, build files) | `webpdecoder` → `yamd_webp` |
| libavif | 1.4.2 | <https://github.com/AOMediaCodec/libavif> | BSD-2-Clause (`LICENSE`); bundled `third_party/libyuv` is BSD-3-Clause | `third_party/libavif/` (`include/`, `src/`, `cmake/`, `third_party/libyuv/`, build files) | `yamd_avif` |
| dav1d | 1.5.5 | <https://code.videolan.org/videolan/dav1d> | BSD-2-Clause (`COPYING`) | `third_party/dav1d/` (`include/`, `src/`, `COPYING`, upstream Meson files for reference) | `yamd_dav1d` |
| libjpeg-turbo | 3.2.1 | <https://github.com/libjpeg-turbo/libjpeg-turbo> | IJG License + Modified BSD-3-Clause (`LICENSE.md`, `README.ijg`); bundled zlib/spng under their subsumed licenses | `third_party/libjpeg-turbo/` (`src/`, `simd/`, `cmakescripts/`, `release/`, `win/`, docs/build files) | ExternalProject `yamd_libjpeg_build` → `yamd_jpeg_lib` → `yamd_jpeg` |
| Wuffs | 0.3.6 (release `wuffs-v0.3.c`, `WUFFS_VERSION 0.3.6+3407.20261020`) | <https://github.com/google/wuffs> | Apache-2.0 (`LICENSE`) | `third_party/wuffs/wuffs-v0.3.c` | `yamd_wuffs` |
| resvg | 0.51.0 | <https://github.com/linebender/resvg> | Apache-2.0 OR MIT (`LICENSE-APACHE`, `LICENSE-MIT`, `AUTHORS`) | `third_party/resvg/` (crates `resvg`, `usvg`, `svgtypes`); Rust dependencies in `third_party/resvg-capi/vendor/` | Cargo staticlib → `yamd_resvg` → `yamd_svg` |
| stb_image | 2.30 | <https://github.com/nothings/stb> | Public domain / MIT (header text) | `third_party/stb/stb_image.h` | `yamd_stb_image` (GIF/BMP/TGA only) |
| CUI | vendored copy | in-tree library, no external fetch | see `third_party/cui/LICENSE`, `third_party/cui/THIRD_PARTY.md` | `third_party/cui/` | `cui::cui` |

Notes on modifications and build details:

- **libwebp** is built with all tools, mux/demux helpers, extras and JS targets
  off; only the decoder archive is consumed. SIMD remains enabled where the
  compiler accepts it. `HAVE_MATH_LIBRARY` is forced true on Windows because
  MSVC does not need (and does not have) `m.lib`.
- **dav1d** is built C-only: upstream assembly directories (`src/arm`,
  `src/x86`, `src/ppc`, `src/riscv`, `src/loongarch`) are omitted, `HAVE_ASM`
  is 0, and `src/win32/thread.c` is compiled on Windows. `config.h` and
  `vcs_version.h` are generated into the build tree by `third_party/CMakeLists.txt`
  (the values mirror upstream Meson with assembly, tools, examples and tests off).
  The templated decoder sources are compiled twice, with `BITDEPTH=8` and
  `BITDEPTH=16`. No NASM or Meson is required.
- **libavif** is configured without shared libraries, apps, tests, examples,
  zlib/png, JPEG, libyuv, libsharpyuv or any encoder codec. Its
  `src/codec_dav1d.c` is attached to `avif_obj` manually with
  `AVIF_CODEC_DAV1D=1`, linking the `yamd_dav1d` target above instead of
  letting libavif fetch its own dav1d copy.
- **libjpeg-turbo** explicitly rejects `add_subdirectory()`; it is built with
  `ExternalProject_Add` into `build/third_party/libjpeg-turbo/` with shared
  libraries, SIMD, tools, tests, JNA and fuzz targets off and TurboJPEG on.
  Only `turbojpeg-static` and its headers are installed into the build tree.
  The build directory is self-contained; no system JPEG library is used.
- **Wuffs** is the upstream single-file release `wuffs-v0.3.c`. The static
  library compiles it with `WUFFS_IMPLEMENTATION`; `src/core/png.c` includes
  the same file only for declarations/inline helpers and keeps the public
  error enum mapping in YaMD code.
- **resvg** is vendored as the `resvg`, `usvg` and `svgtypes` crates from the
  upstream workspace. `third_party/resvg-capi/` is YaMD-authored glue (not
  upstream) that exposes two C functions, `yamd_resvg_size` and
  `yamd_resvg_render`, and builds a `staticlib` with `default-features = false`
  plus `svgz` only. Text shaping, system font enumeration and embedded raster
  image decoding are therefore not linked; crates.io dependencies for exactly
  that feature set are vendored in `third_party/resvg-capi/vendor/` (each
  vendored crate keeps its own license files). Building requires Cargo/Rust
  1.89 or newer; the CMake custom command runs `cargo build --release --offline
  --locked` with `CARGO_TARGET_DIR` inside the CMake build tree. The wrapper
  rejects an SVG whose root has neither `viewBox` nor both `width` and
  `height`, and un-premultiplies tiny-skia's RGBA output before returning it.
- **stb_image** is kept only for GIF (first frame), BMP and TGA. Its JPEG branch
  is not compiled; JPEG goes through libjpeg-turbo's TurboJPEG API.
- **CUI** is kept as a vendored copy with four YaMD local patches on top of
  the pinned release: Win32 clipboard line-ending/retry handling, a public
  `cui_set_text_input_rect()` that lets a self-drawn canvas tell the platform
  where the IME candidate window belongs (CUI's own text fields still call the
  same platform hook themselves), public overlay support for the
  narrow-window sidebar covering the canvas (docs/03 §3.2): `cui_overlay_begin/end()`
  (an absolutely positioned container above the flow) and the `first_hit_opaque`
  option on `cui_split` (its first pane catches clicks in its rectangle, so the
  sidebar pane can overlay the canvas while clicks beside it reach the canvas),
  and two file-picker options on `cui_file_picker` (`cui_file_picker_opts`):
  `all_files_toggle` (an "All files" checkbox in the open dialog's footer that
  drops the filter, FR-FILE-021) and `confirm_overwrite` (saving over an
  existing file needs a second press, the button reading Replace, so Save As
  never silently replaces a file). Both default to false, leaving other callers
  unchanged.
- **nanosvg** (used in the previous round) was removed together with
  `src/service/image_wic.c`; Windows Imaging Component is no longer linked or
  used by YaMD.
