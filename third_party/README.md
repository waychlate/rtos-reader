# Reader dependencies

Sources are vendored so firmware/host builds work offline. Archive versions and
SHA-256 values are recorded in dependencies.json. Each upstream license is retained.
The test images in tests/assets are self-authored; bookerly.zip is the supplied font
asset, separate from these libraries.

- FreeType 2.13.3, from the official freetype/freetype VER-2-13-3 tag. License:
  vendor/freetype/docs/FTL.TXT (also see LICENSE.TXT). Only TrueType, SFNT, mono and
  grayscale raster modules and required base files compile. Configuration disables
  optional dependencies, font bytecode/GX/SVG and sets 4 KiB raster pools/8 modules.
  Faces use an SD-backed stream and a custom 96 KiB allocator. GCC 15 stack-pointer
  escape/type-limit diagnostics are suppressed only for vendor compilation; host
  sanitizers and explicit resource checks remain enabled.
- Miniz 3.0.2, from richgel999/miniz tag 3.0.2, MIT license. Only inflate/CRC compile.
  Mechanical local patch prefixes mz_/tinfl_/tdefl_ identifiers with reader_ and
  renames miniz.h to reader_miniz.h, avoiding the different ESP-ROM miniz ABI/header.
  Archive/deflate APIs are disabled. EPUB ZIP directory handling is project code.
- Pngle 1.1.0, kikuchan/pngle tag v1.1.0, MIT license. Compiles against the newer,
  namespaced miniz above instead of its bundled old miniz. A local fix casts PNG
  input bytes to uint32_t before high shifts; UBSan exposed the signed-shift bug.
  The bundled old miniz files are preserved as upstream source, not compiled.
- TJpgDec from Espressif esp_jpeg 1.3.1 (local component archive), with upstream
  copyright/permission in the source. Configuration is fixed/portable RGB888,
  512-byte input, no fast table decoder. Only tjpgd sources compile, not Espressif's
  full-frame wrapper. Unsupported JPEG variants become placeholders.

Waveshare protocol provenance and its permission notice are separate in
Waveshare-NOTICE.txt and docs/display-bringup.md. No crosspoint-reader code is used.
