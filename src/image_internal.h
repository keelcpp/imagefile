#pragma once

#include "keel/imagefile.h"

#include "keel/arena.h"
#include "keel/bits.h"

namespace keel::imagefile::detail {

[[nodiscard]] inline bool is_host_big_endian() noexcept {
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return true;
#else
    return false;
#endif
}

[[nodiscard]] constexpr u16 read_u16_le(const u8* p) noexcept {
    return as<u16>(as<u16>(p[0]) | (as<u16>(p[1]) << 8));
}

[[nodiscard]] constexpr u16 read_u16_be(const u8* p) noexcept {
    return as<u16>((as<u16>(p[0]) << 8) | as<u16>(p[1]));
}

[[nodiscard]] constexpr u32 read_u32_le(const u8* p) noexcept {
    return as<u32>(p[0]) | (as<u32>(p[1]) << 8) | (as<u32>(p[2]) << 16) |
           (as<u32>(p[3]) << 24);
}

[[nodiscard]] constexpr u32 read_u32_be(const u8* p) noexcept {
    return (as<u32>(p[0]) << 24) | (as<u32>(p[1]) << 16) | (as<u32>(p[2]) << 8) |
           as<u32>(p[3]);
}

[[nodiscard]] constexpr u64 read_u64_le(const u8* p) noexcept {
    return as<u64>(read_u32_le(p)) | (as<u64>(read_u32_le(p + 4)) << 32);
}

[[nodiscard]] constexpr u64 read_u64_be(const u8* p) noexcept {
    return (as<u64>(read_u32_be(p)) << 32) | as<u64>(read_u32_be(p + 4));
}

inline void push_u16_le(Array<u8>& buf, u16 v) {
    buf.push_back(as<u8>(v & 0xFFu));
    buf.push_back(as<u8>((v >> 8) & 0xFFu));
}

inline void push_u16_be(Array<u8>& buf, u16 v) {
    buf.push_back(as<u8>((v >> 8) & 0xFFu));
    buf.push_back(as<u8>(v & 0xFFu));
}

inline void push_u32_le(Array<u8>& buf, u32 v) {
    buf.push_back(as<u8>(v & 0xFFu));
    buf.push_back(as<u8>((v >> 8) & 0xFFu));
    buf.push_back(as<u8>((v >> 16) & 0xFFu));
    buf.push_back(as<u8>((v >> 24) & 0xFFu));
}

inline void push_u32_be(Array<u8>& buf, u32 v) {
    buf.push_back(as<u8>((v >> 24) & 0xFFu));
    buf.push_back(as<u8>((v >> 16) & 0xFFu));
    buf.push_back(as<u8>((v >> 8) & 0xFFu));
    buf.push_back(as<u8>(v & 0xFFu));
}

inline void push_u64_le(Array<u8>& buf, u64 v) {
    push_u32_le(buf, as<u32>(v & 0xFFFFFFFFULL));
    push_u32_le(buf, as<u32>((v >> 32) & 0xFFFFFFFFULL));
}

inline void write_u16_native(u8* dst, u16 v) noexcept { mem_copy(dst, &v, 2); }
inline u16 read_u16_native(const u8* src) noexcept {
    u16 v = 0;
    mem_copy(&v, src, 2);
    return v;
}

inline void write_u32_native(u8* dst, u32 v) noexcept { mem_copy(dst, &v, 4); }
inline u32 read_u32_native(const u8* src) noexcept {
    u32 v = 0;
    mem_copy(&v, src, 4);
    return v;
}

inline void write_u64_native(u8* dst, u64 v) noexcept { mem_copy(dst, &v, 8); }
inline u64 read_u64_native(const u8* src) noexcept {
    u64 v = 0;
    mem_copy(&v, src, 8);
    return v;
}

[[nodiscard]] inline Result<usize> validate_decode_allocation(
    u32 width, u32 height, u16 channels, SampleType sample_type, const ImageDecodeOptions& opts) noexcept {
    if (width == 0 || height == 0 || channels == 0) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    if ((opts.max_width > 0 && width > opts.max_width) || (opts.max_height > 0 && height > opts.max_height))
        [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    const usize w = as<usize>(width);
    const usize h = as<usize>(height);
    if (w > Limits<usize>::kMax / h) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize num_pixels = w * h;
    if (opts.max_pixels > 0 && num_pixels > opts.max_pixels) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    const usize bps = sample_byte_size(sample_type);
    const usize pixel_bytes = as<usize>(channels) * bps;
    if (pixel_bytes == 0 || num_pixels > Limits<usize>::kMax / pixel_bytes) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize total_bytes = num_pixels * pixel_bytes;
    if (opts.max_bytes > 0 && total_bytes > opts.max_bytes) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    return total_bytes;
}

struct ValidatedView {
    usize tight_row_bytes = 0;
    usize stride_bytes = 0;
};

[[nodiscard]] inline Result<ValidatedView> validate_image_view(const ImageView& view) noexcept {
    if (view.width == 0 || view.height == 0 || view.channels == 0 || view.pixels.data() == nullptr) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }
    const usize bps = sample_byte_size(view.sample_type);
    const usize pixel_bytes = as<usize>(view.channels) * bps;
    if (pixel_bytes == 0 || as<usize>(view.width) > Limits<usize>::kMax / pixel_bytes) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize tight_row = as<usize>(view.width) * pixel_bytes;
    const usize stride = (view.row_stride_bytes != 0) ? view.row_stride_bytes : tight_row;
    if (stride < tight_row) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }

    const usize h_minus_1 = as<usize>(view.height) - 1u;
    if (h_minus_1 > 0 && stride > (Limits<usize>::kMax - tight_row) / h_minus_1) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize required = h_minus_1 * stride + tight_row;
    if (view.pixels.size() < required) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }

    return ValidatedView{.tight_row_bytes = tight_row, .stride_bytes = stride};
}

// Parses a raw TIFF/Exif block (`"II\x2A\0"` or `"MM\0\x2A"` + IFD0) for tag 0x0112 (Orientation).
// Returns 1..8 if present and valid, or 0 if not a valid TIFF header or Orientation tag is absent.
[[nodiscard]] inline u8 parse_tiff_exif_orientation(const u8* tiff, usize tiff_len) noexcept {
    if (tiff_len < 8u) return 0u;
    bool be = false;
    if (tiff[0] == 'I' && tiff[1] == 'I' && tiff[2] == 42u && tiff[3] == 0u) {
        be = false;
    } else if (tiff[0] == 'M' && tiff[1] == 'M' && tiff[2] == 0u && tiff[3] == 42u) {
        be = true;
    } else {
        return 0u;
    }
    const u32 ifd0_off = be ? read_u32_be(tiff + 4u) : read_u32_le(tiff + 4u);
    if (ifd0_off < 8u || as<usize>(ifd0_off) + 2u > tiff_len) {
        return 0u;
    }
    const u16 num_entries = be ? read_u16_be(tiff + ifd0_off) : read_u16_le(tiff + ifd0_off);
    for (u16 i = 0; i < num_entries; ++i) {
        const usize e = as<usize>(ifd0_off) + 2u + as<usize>(i) * 12u;
        if (e + 12u > tiff_len) break;
        const u16 tag = be ? read_u16_be(tiff + e) : read_u16_le(tiff + e);
        if (tag == 0x0112u) {
            const u16 type = be ? read_u16_be(tiff + e + 2u) : read_u16_le(tiff + e + 2u);
            const u32 count = be ? read_u32_be(tiff + e + 4u) : read_u32_le(tiff + e + 4u);
            u32 val = 0;
            if (type == 3u && count >= 1u) {
                val = be ? read_u16_be(tiff + e + 8u) : read_u16_le(tiff + e + 8u);
            } else if (type == 4u && count >= 1u) {
                val = be ? read_u32_be(tiff + e + 8u) : read_u32_le(tiff + e + 8u);
            } else if (type == 1u && count >= 1u) {
                val = tiff[e + 8u];
            }
            return (val >= 1u && val <= 8u) ? as<u8>(val) : u8{0};
        }
    }
    return 0u;
}

// Parses a JPEG APP1 Exif payload (`"Exif\0\0"` + embedded TIFF IFD0) for tag 0x0112 (Orientation).
[[nodiscard]] inline u8 parse_jpeg_exif_orientation(const u8* seg, usize payload_len) noexcept {
    if (payload_len < 14u) return 0u;
    if (seg[0] != 'E' || seg[1] != 'x' || seg[2] != 'i' || seg[3] != 'f' || seg[4] != 0u || seg[5] != 0u) {
        return 0u;
    }
    return parse_tiff_exif_orientation(seg + 6u, payload_len - 6u);
}

// Parses an Exif payload that may start either directly with a TIFF header (`PNG eXIf` / `WebP EXIF`)
// or with a 6-byte `"Exif\0\0"` prefix (emitted by some cameras/tools in WebP `EXIF` chunks).
[[nodiscard]] inline u8 parse_exif_orientation_flexible(const u8* payload, usize len) noexcept {
    if (len >= 14u && payload[0] == 'E' && payload[1] == 'x' && payload[2] == 'i' && payload[3] == 'f' &&
        payload[4] == 0u && payload[5] == 0u) {
        return parse_tiff_exif_orientation(payload + 6u, len - 6u);
    }
    return parse_tiff_exif_orientation(payload, len);
}

// Applies EXIF orientation `1..8` to `img` in-place when dimensions do not swap (`1..4`: zero allocations!)
// and via 32x32 cache-tiled transpose/rotation when `width` and `height` swap (`5..8`).
[[nodiscard]] Error orient_image_in_place(Image& img, u8 orientation, Allocator* alloc = nullptr);

} // namespace keel::imagefile::detail
