# Changelog

All notable changes to `keelcpp/imagefile` are documented in this file.

## [1.1.0] - 2026-11-30

### Added
- **RGBA8 conversion & convenience decoding (`keel/imagefile.h`, `src/image.cpp`)**:
  - `convert_to_rgba8(ImageView src, Allocator* alloc = nullptr)` converting any valid `1..4+` channel `ImageView` across all 8 `SampleType`s (`U8`, `U16`, `U32`, `I8`, `I16`, `I32`, `F32`, `F64`) and arbitrary row strides into tightly packed 4-channel `U8` RGBA.
  - `decode_image_rgba8` and `read_image_rgba8` (with `expand_indexed = true` and a zero-copy fast path when the decoded image is already 4-channel `SampleType::U8`).
- **EXIF / TIFF Orientation support (`keel/imagefile.h`, `src/jpeg.cpp`, `src/tiff.cpp`)**:
  - `ImageInfo::exif_orientation` (`1..8`, parsed from JPEG `APP1` Exif `0x0112` in both `"II"` and `"MM"` byte orders and TIFF tag `274`).
  - `ImageDecodeOptions::apply_exif_orientation` (default `false`) and standalone `apply_exif_orientation(const Image&, u8, Allocator*)`.

### CMake
- Switched `keel_imagefileConfigVersion.cmake` compatibility policy from `SameMinorVersion` to `SameMajorVersion`.
