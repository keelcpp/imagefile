#pragma once

#include "keel/array.h"
#include "keel/io.h"
#include "keel/result.h"

namespace keel::imagefile {

enum class ImageFormat : u8 {
    Unknown = 0,
    Png,
    Jpeg,
    Tiff,
    Bmp,
    Tga,
    Pnm,
    Gif,
    Webp,
    WebP = Webp,
};

enum class SampleType : u8 {
    U8 = 0,
    U16,
    U32,
    I8,
    I16,
    I32,
    F32,
    F64,
};

[[nodiscard]] constexpr usize sample_byte_size(SampleType t) noexcept {
    switch (t) {
        case SampleType::U8:
        case SampleType::I8:
            return 1;
        case SampleType::U16:
        case SampleType::I16:
            return 2;
        case SampleType::U32:
        case SampleType::I32:
        case SampleType::F32:
            return 4;
        case SampleType::F64:
            return 8;
    }
    return 1;
}

[[nodiscard]] constexpr u16 sample_bit_depth(SampleType t) noexcept {
    return as<u16>(sample_byte_size(t) * 8u);
}

struct ImageInfo {
    ImageFormat format = ImageFormat::Unknown;
    u32 width = 0;
    u32 height = 0;
    u16 channels = 0;
    u16 bits_per_sample = 0;
    SampleType sample_type = SampleType::U8;
    bool has_palette = false;
    u32 page_count = 1;
    u8 exif_orientation = 1; // EXIF / TIFF Orientation tag (1..8; 1 = normal top-left)
};

struct ImageDecodeOptions {
    u32 max_width = 65535;
    u32 max_height = 65535;
    usize max_pixels = 256ULL * 1024 * 1024;
    usize max_bytes = 512ULL * 1024 * 1024;
    u32 page = 0;                        // 0-based IFD/frame index for multi-page TIFF / GIF
    bool expand_indexed = false;         // If true, indexed PNG/TIFF/GIF images expand to RGB/RGBA
    bool apply_exif_orientation = false; // If true, physically transforms pixels for EXIF/TIFF orientation 2..8
};

struct ImageView {
    u32 width = 0;
    u32 height = 0;
    u16 channels = 0;
    SampleType sample_type = SampleType::U8;
    usize row_stride_bytes = 0; // 0 means tightly packed: width * channels * sample_byte_size(sample_type)
    ByteRef pixels{};

    [[nodiscard]] constexpr usize effective_row_stride() const noexcept {
        return (row_stride_bytes != 0)
                   ? row_stride_bytes
                   : (as<usize>(width) * as<usize>(channels) * sample_byte_size(sample_type));
    }

    [[nodiscard]] constexpr bool empty() const noexcept {
        return width == 0 || height == 0 || channels == 0 || pixels.empty();
    }
};

struct MutImageView {
    u32 width = 0;
    u32 height = 0;
    u16 channels = 0;
    SampleType sample_type = SampleType::U8;
    usize row_stride_bytes = 0; // 0 means tightly packed: width * channels * sample_byte_size(sample_type)
    MutByteRef pixels{};

    [[nodiscard]] constexpr usize effective_row_stride() const noexcept {
        return (row_stride_bytes != 0)
                   ? row_stride_bytes
                   : (as<usize>(width) * as<usize>(channels) * sample_byte_size(sample_type));
    }

    [[nodiscard]] constexpr bool empty() const noexcept {
        return width == 0 || height == 0 || channels == 0 || pixels.empty();
    }

    [[nodiscard]] constexpr ImageView as_const() const noexcept {
        return ImageView{
            .width = width,
            .height = height,
            .channels = channels,
            .sample_type = sample_type,
            .row_stride_bytes = row_stride_bytes,
            .pixels = ByteRef(pixels),
        };
    }

    [[nodiscard]] constexpr operator ImageView() const noexcept { return as_const(); }
};

// Owning row-major interleaved image buffer.
// Pixel (r, c) channel `ch` resides at sample index `(r * width + c) * channels + ch` in native endianness.
// For indexed PNG (`colorType == 3`), TIFF (`Photometric == 3`), and GIF images:
//   - `channels == 1` and `pixels` holds unpacked index values (`SampleType::U8` or `SampleType::U16`).
//   - `palette` holds `3 * N` interleaved RGB entries `[R0, G0, B0, R1, G1, B1, ...]`.
//   - `palette_bits` is `8` for `[0..255]` entries (PNG/GIF) or `16` for `[0..65535]` entries (TIFF).
struct Image {
    u32 width = 0;
    u32 height = 0;
    u16 channels = 0;
    SampleType sample_type = SampleType::U8;
    u8 palette_bits = 0;
    Array<u8> pixels{};
    Array<u16> palette{};

    Image() noexcept = default;
    explicit Image(Allocator* alloc) noexcept : pixels(alloc), palette(alloc) {}

    [[nodiscard]] bool empty() const noexcept { return width == 0 || height == 0 || pixels.empty(); }
    [[nodiscard]] bool has_palette() const noexcept { return palette_bits != 0 && !palette.empty(); }
    [[nodiscard]] usize palette_entry_count() const noexcept { return palette.size() / 3u; }
    [[nodiscard]] usize row_stride_bytes() const noexcept {
        return as<usize>(width) * as<usize>(channels) * sample_byte_size(sample_type);
    }

    [[nodiscard]] ImageView view() const noexcept KEEL_LIFETIMEBOUND {
        return ImageView{
            .width = width,
            .height = height,
            .channels = channels,
            .sample_type = sample_type,
            .row_stride_bytes = row_stride_bytes(),
            .pixels = pixels.as_ref(),
        };
    }

    [[nodiscard]] MutImageView mut_view() noexcept KEEL_LIFETIMEBOUND {
        return MutImageView{
            .width = width,
            .height = height,
            .channels = channels,
            .sample_type = sample_type,
            .row_stride_bytes = row_stride_bytes(),
            .pixels = MutByteRef(pixels.data(), pixels.size()),
        };
    }

    [[nodiscard]] operator ImageView() const noexcept KEEL_LIFETIMEBOUND { return view(); }
    [[nodiscard]] operator MutImageView() noexcept KEEL_LIFETIMEBOUND { return mut_view(); }

    [[nodiscard]] Image clone(Allocator* alloc = nullptr) const {
        Allocator* dst_alloc = alloc ? alloc : pixels.allocator();
        Image copy(dst_alloc);
        copy.width = width;
        copy.height = height;
        copy.channels = channels;
        copy.sample_type = sample_type;
        copy.palette_bits = palette_bits;
        copy.pixels = pixels.clone(dst_alloc);
        copy.palette = palette.clone(dst_alloc);
        return copy;
    }
};

// Expands an indexed 1-channel `Image` with a populated `palette` into a 3-channel RGB `Image`
// (`SampleType::U8` when `palette_bits == 8`, `SampleType::U16` when `palette_bits == 16`).
[[nodiscard]] Result<Image> expand_palette(const Image& indexed, Allocator* alloc = nullptr);

// Applies an EXIF / TIFF Orientation transform (`1..8`) to `img` (`1` returns a clone; `5..8` swap width & height).
[[nodiscard]] Result<Image> apply_exif_orientation(const Image& img, u8 orientation, Allocator* alloc = nullptr);

// Converts any valid `ImageView` (`1..4+` channels, any `SampleType`) into a tightly packed 4-channel `U8` RGBA `Image`:
//   - 1 channel:  (v, v, v, 255)
//   - 2 channels: (v, v, v, a)
//   - 3 channels: (r, g, b, 255)
//   - >=4 channels: (r, g, b, a)
[[nodiscard]] Result<Image> convert_to_rgba8(ImageView src, Allocator* alloc = nullptr);

// Format sniffing & header inspection without decoding pixel payloads.
[[nodiscard]] bool is_tiff_bytes(ByteRef bytes) noexcept;
[[nodiscard]] ImageFormat sniff_image_format(ByteRef bytes) noexcept;

[[nodiscard]] Result<ImageInfo> peek_image(
    ByteRef bytes, ImageFormat hint = ImageFormat::Unknown, Allocator* alloc = nullptr);
[[nodiscard]] Result<ImageInfo> peek_image(
    const ByteReader& reader, ImageFormat hint = ImageFormat::Unknown, Allocator* alloc = nullptr);
[[nodiscard]] Result<ImageInfo> peek_png(ByteRef bytes);
[[nodiscard]] Result<ImageInfo> peek_jpeg(ByteRef bytes);
[[nodiscard]] Result<ImageInfo> peek_tiff(ByteRef bytes, Allocator* alloc = nullptr);
[[nodiscard]] Result<ImageInfo> peek_bmp(ByteRef bytes);
[[nodiscard]] Result<ImageInfo> peek_tga(ByteRef bytes);
[[nodiscard]] Result<ImageInfo> peek_pnm(ByteRef bytes);
[[nodiscard]] Result<ImageInfo> peek_gif(ByteRef bytes, Allocator* alloc = nullptr);
[[nodiscard]] Result<ImageInfo> peek_webp(ByteRef bytes);
[[nodiscard]] Result<u32> tiff_page_count(ByteRef bytes);

// In-memory decoding.
[[nodiscard]] Result<Image> decode_image(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
// Decodes any supported format (with `expand_indexed = true`) into a tightly packed 4-channel `U8` RGBA `Image`,
// returning the decoded buffer zero-copy when it is already 4-channel `SampleType::U8`.
[[nodiscard]] Result<Image> decode_image_rgba8(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_png(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_jpeg(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_tiff(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_bmp(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_tga(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_pnm(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_gif(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> decode_webp(
    ByteRef bytes, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);

// Stream & file-based inspection & decoding.
[[nodiscard]] Result<ImageInfo> peek_image_file(StringRef path, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> read_image(
    const ByteReader& reader, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> read_image(
    StringRef path, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> read_image_rgba8(
    const ByteReader& reader, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Image> read_image_rgba8(
    StringRef path, const ImageDecodeOptions& opts = {}, Allocator* alloc = nullptr);

// Encoding options & format encoders.
enum class PnmSubformat : u8 {
    Auto = 0,
    Pbm,
    Pgm,
    Ppm,
};

enum class TiffCompression : u8 {
    None = 0,
    PackBits,
    Lzw,
    Deflate,
};

struct PngEncodeOptions {
    i32 compression_level = 6;
    ArrayRef<u16> palette{}; // Optional RGB palette [R0, G0, B0, ...] (0..255) for 1-channel U8 indexed PNG
};

struct JpegEncodeOptions {
    i32 quality = 90;
};

struct TiffEncodeOptions {
    TiffCompression compression = TiffCompression::None;
    bool bigtiff = false; // Force 64-bit BigTIFF container even when < 4 GiB
};

struct PnmEncodeOptions {
    PnmSubformat subformat = PnmSubformat::Auto;
};

struct WebpEncodeOptions {
    i32 effort = 4; // 0..9 lossless VP8L compression effort (0 = fast literal/RLE, >=1 = LZ77 + ColorCache + SubtractGreen)
};

struct ImageWriteOptions {
    i32 png_compression_level = 6;
    ArrayRef<u16> png_palette{};
    i32 jpeg_quality = 90;
    TiffCompression tiff_compression = TiffCompression::None;
    bool tiff_bigtiff = false;
    PnmSubformat pnm_subformat = PnmSubformat::Auto;
    i32 webp_effort = 4;
};

[[nodiscard]] Result<Array<u8>> encode_png(
    const ImageView& view, const PngEncodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_jpeg(
    const ImageView& view, const JpegEncodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_bmp(const ImageView& view, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_tga(const ImageView& view, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_pnm(
    const ImageView& view, const PnmEncodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_tiff(
    const ImageView& view, const TiffEncodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_tiff(
    const ImageView& view, ByteRef append_to_existing, const TiffEncodeOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] Result<Array<u8>> encode_webp(
    const ImageView& view, const WebpEncodeOptions& opts = {}, Allocator* alloc = nullptr);

[[nodiscard]] Result<Array<u8>> encode_image(
    const ImageView& view, ImageFormat fmt, const ImageWriteOptions& opts = {}, Allocator* alloc = nullptr);
[[nodiscard]] inline Result<Array<u8>> encode_image(const ImageView& view, ImageFormat fmt, Allocator* alloc) {
    return encode_image(view, fmt, ImageWriteOptions{}, alloc);
}

[[nodiscard]] Error write_image(
    StringRef path, const ImageView& view, const ImageWriteOptions& opts = {}, Allocator* alloc = nullptr);

} // namespace keel::imagefile
