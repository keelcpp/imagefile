# Changelog

All notable changes to `keelcpp/imagefile` are documented in this file.

## [1.2.0] - 2026-11-30

### Added
- **Full native pure-C++20 WebP codec (`keel/imagefile.h`, `src/webp.cpp`, `src/image.cpp`)**:
  - `ImageFormat::Webp` (with alias `ImageFormat::WebP`), `peek_webp`, `decode_webp`, `WebpEncodeOptions`, and `encode_webp`, wired into `sniff_image_format`, `peek_image`, `decode_image`, `decode_image_rgba8`, `read_image`, `read_image_rgba8`, `encode_image`, and `write_image` (`.webp`).
  - RIFF `WEBP` container parser supporting `VP8L`, `VP8 `, `VP8X`, `ALPH`, `EXIF`, and animated `ANIM`/`ANMF` multi-frame compositing (`opts.page`).
  - Complete **VP8L** lossless decoder (simple & canonical Huffman prefix groups, Meta-Huffman subimages, ColorCache `1..11` bits, LZ77 + 120 2D plane distance codes, and all 4 inverse transforms: 14-mode Predictor, CrossColor, SubtractGreen, and ColorIndexing 1/2/4/8-pixel palette bundling).
  - Complete **ALPH** alpha-plane decoder (uncompressed & lossless VP8L substream + Horizontal, Vertical, and Gradient spatial unfiltering).
  - Complete **RFC 6386 VP8** lossy intra keyframe decoder (boolean arithmetic coder, segmentation, `1/2/4/8` token partitions, quantizer tables & deltas, token probability updates, `16x16` + 10-mode `4x4` `B_PRED` intra prediction, `IWHT` + `IDCT`, normal & simple in-loop deblocking filters, and 9:3:3:1 triangle 4:2:0 chroma upsampling + BT.601 YUV-to-RGB/RGBA).
  - Native lossless **VP8L WebP encoder** (`encode_webp`, SubtractGreen decorrelation + LZ77 + ColorCache + canonical Huffman).
- **PNG `eXIf` chunk support (`src/png.cpp`)**:
  - `peek_png` and `decode_png` now parse PNG `eXIf` chunks (`"II"` & `"MM"` TIFF headers as well as `"Exif\0\0"`-prefixed payloads) and apply `opts.apply_exif_orientation`.

### Performance
- **In-place & cache-tiled EXIF orientation (`src/image.cpp`, `src/jpeg.cpp`, `src/png.cpp`, `src/tiff.cpp`, `src/webp.cpp`)**:
  - Orientations `2`, `3`, and `4` (horizontal mirror, 180° rotation, vertical mirror) now execute **in-place with zero extra pixel-buffer allocations**.
  - Orientations `5..8` (transpose, 90° CW, transverse, 270° CW) now use `32x32` L1-cache-friendly block tiling.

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
