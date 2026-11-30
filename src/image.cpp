#include "image_internal.h"

#include "keel/fs.h"

namespace keel::imagefile {

namespace {
namespace image_impl {

[[nodiscard]] constexpr bool is_pnm_delim(u8 c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == '#';
}

[[nodiscard]] inline u8 sample_to_u8(const u8* p, SampleType st) noexcept {
    switch (st) {
        case SampleType::U8:
            return p[0];
        case SampleType::U16: {
            const u16 v = detail::read_u16_native(p);
            return as<u8>((as<u32>(v) * 255u + 32767u) / 65535u);
        }
        case SampleType::U32: {
            const u32 v = detail::read_u32_native(p);
            return as<u8>((as<u64>(v) * 255ULL + 2147483647ULL) / 4294967295ULL);
        }
        case SampleType::I8: {
            const i8 v = as<i8>(p[0]);
            return as<u8>(as<i32>(v) + 128);
        }
        case SampleType::I16: {
            i16 v = 0;
            mem_copy(&v, p, 2);
            const u32 u = as<u32>(as<i32>(v) + 32768);
            return as<u8>((u * 255u + 32767u) / 65535u);
        }
        case SampleType::I32: {
            i32 v = 0;
            mem_copy(&v, p, 4);
            const u64 u = as<u64>(as<i64>(v) + 2147483648LL);
            return as<u8>((u * 255ULL + 2147483647ULL) / 4294967295ULL);
        }
        case SampleType::F32: {
            f32 v = 0.0f;
            mem_copy(&v, p, 4);
            if (!(v > 0.0f)) return 0u;
            if (v >= 1.0f) return 255u;
            return as<u8>(v * 255.0f + 0.5f);
        }
        case SampleType::F64: {
            f64 v = 0.0;
            mem_copy(&v, p, 8);
            if (!(v > 0.0)) return 0u;
            if (v >= 1.0) return 255u;
            return as<u8>(v * 255.0 + 0.5);
        }
    }
    return 0u;
}

[[nodiscard]] ImageFormat format_from_extension(StringRef ext) noexcept {
    if (ext.starts_with('.')) {
        ext.remove_prefix(1);
    }
    if (ext.equals_ignore_ascii_case("png")) return ImageFormat::Png;
    if (ext.equals_ignore_ascii_case("jpg") || ext.equals_ignore_ascii_case("jpeg")) return ImageFormat::Jpeg;
    if (ext.equals_ignore_ascii_case("tif") || ext.equals_ignore_ascii_case("tiff")) return ImageFormat::Tiff;
    if (ext.equals_ignore_ascii_case("bmp") || ext.equals_ignore_ascii_case("dib")) return ImageFormat::Bmp;
    if (ext.equals_ignore_ascii_case("tga")) return ImageFormat::Tga;
    if (ext.equals_ignore_ascii_case("pnm") || ext.equals_ignore_ascii_case("pbm") ||
        ext.equals_ignore_ascii_case("pgm") || ext.equals_ignore_ascii_case("ppm")) {
        return ImageFormat::Pnm;
    }
    if (ext.equals_ignore_ascii_case("gif")) return ImageFormat::Gif;
    if (ext.equals_ignore_ascii_case("webp")) return ImageFormat::Webp;
    return ImageFormat::Unknown;
}

} // namespace image_impl
} // namespace

ImageFormat sniff_image_format(ByteRef bytes) noexcept {
    const usize n = bytes.size();
    if (n < 2) return ImageFormat::Unknown;
    const u8* hdr = bytes.data();

    // PNG: 89 50 4E 47 0D 0A 1A 0A
    if (n >= 8 && hdr[0] == 0x89u && hdr[1] == 'P' && hdr[2] == 'N' && hdr[3] == 'G' && hdr[4] == 0x0Du &&
        hdr[5] == 0x0Au && hdr[6] == 0x1Au && hdr[7] == 0x0Au) {
        return ImageFormat::Png;
    }

    // TIFF / BigTIFF
    if (is_tiff_bytes(bytes)) {
        return ImageFormat::Tiff;
    }

    // JPEG: FF D8 FF
    if (n >= 3 && hdr[0] == 0xFFu && hdr[1] == 0xD8u && hdr[2] == 0xFFu) {
        return ImageFormat::Jpeg;
    }

    // BMP: 'BM'
    if (hdr[0] == 'B' && hdr[1] == 'M') {
        return ImageFormat::Bmp;
    }

    // GIF: 'GIF87a' or 'GIF89a'
    if (n >= 6 && hdr[0] == 'G' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == '8' &&
        (hdr[4] == '7' || hdr[4] == '9') && hdr[5] == 'a') {
        return ImageFormat::Gif;
    }

    // WebP: 'RIFF' <4-byte size> 'WEBP'
    if (n >= 12 && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F' &&
        hdr[8] == 'W' && hdr[9] == 'E' && hdr[10] == 'B' && hdr[11] == 'P') {
        return ImageFormat::Webp;
    }

    // PNM: 'P1' .. 'P6' followed by whitespace or comment
    if (n >= 3 && hdr[0] == 'P' && hdr[1] >= '1' && hdr[1] <= '6' && image_impl::is_pnm_delim(hdr[2])) {
        return ImageFormat::Pnm;
    }

    // TGA: 18-byte header with valid colorMapType, imageType, dimensions, and pixelDepth
    if (n >= 18) {
        const u8 cmap_type = hdr[1];
        const u8 img_type = hdr[2];
        const u16 w = detail::read_u16_le(hdr + 12);
        const u16 h = detail::read_u16_le(hdr + 14);
        const u8 depth = hdr[16];
        const bool valid_type =
            (img_type == 1 || img_type == 2 || img_type == 3 || img_type == 9 || img_type == 10 || img_type == 11);
        const bool valid_depth = (depth == 8 || depth == 16 || depth == 24 || depth == 32);
        if ((cmap_type == 0 || cmap_type == 1) && valid_type && valid_depth && w > 0 && h > 0) {
            return ImageFormat::Tga;
        }
    }

    return ImageFormat::Unknown;
}

Result<Image> expand_palette(const Image& indexed, Allocator* alloc) {
    if (indexed.width == 0 || indexed.height == 0 || indexed.channels != 1 || !indexed.has_palette()) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }
    if (indexed.palette.size() % 3u != 0u || indexed.palette.empty()) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    if (indexed.sample_type != SampleType::U8 && indexed.sample_type != SampleType::U16) [[unlikely]] {
        return ErrorCode::NotSupported;
    }
    if (indexed.palette_bits != 8 && indexed.palette_bits != 16) [[unlikely]] {
        return ErrorCode::NotSupported;
    }

    const usize num_pixels = as<usize>(indexed.width) * as<usize>(indexed.height);
    const usize idx_bps = sample_byte_size(indexed.sample_type);
    if (indexed.pixels.size() < num_pixels * idx_bps) [[unlikely]] {
        return ErrorCode::InvalidData;
    }

    Allocator* dst_alloc = alloc ? alloc : indexed.pixels.allocator();
    const SampleType out_type = (indexed.palette_bits == 16) ? SampleType::U16 : SampleType::U8;
    const usize out_bps = sample_byte_size(out_type);
    if (num_pixels > Limits<usize>::kMax / (3u * out_bps)) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    Image out;
    out.width = indexed.width;
    out.height = indexed.height;
    out.channels = 3;
    out.sample_type = out_type;
    out.palette_bits = 0;
    out.pixels = Array<u8>(num_pixels * 3u * out_bps, u8{0}, dst_alloc);
    out.palette = Array<u16>(dst_alloc);

    const usize num_entries = indexed.palette.size() / 3u;
    const u16* pal = indexed.palette.data();
    const u8* src = indexed.pixels.data();
    u8* dst = out.pixels.data();

    for (usize i = 0; i < num_pixels; ++i) {
        const usize idx =
            (indexed.sample_type == SampleType::U8) ? as<usize>(src[i]) : detail::read_u16_native(src + i * 2u);
        u16 r = 0;
        u16 g = 0;
        u16 b = 0;
        if (idx < num_entries) {
            r = pal[idx * 3u + 0u];
            g = pal[idx * 3u + 1u];
            b = pal[idx * 3u + 2u];
        }
        if (out_type == SampleType::U8) {
            dst[i * 3u + 0u] = as<u8>(r & 0xFFu);
            dst[i * 3u + 1u] = as<u8>(g & 0xFFu);
            dst[i * 3u + 2u] = as<u8>(b & 0xFFu);
        } else {
            detail::write_u16_native(dst + (i * 3u + 0u) * 2u, r);
            detail::write_u16_native(dst + (i * 3u + 1u) * 2u, g);
            detail::write_u16_native(dst + (i * 3u + 2u) * 2u, b);
        }
    }

    return out;
}

namespace detail {

namespace {
inline void swap_bytes_small(u8* a, u8* b, usize n) noexcept {
    u8 tmp[64];
    usize off = 0;
    while (off < n) {
        const usize chunk = ((n - off) < sizeof(tmp)) ? (n - off) : sizeof(tmp);
        mem_copy(tmp, a + off, chunk);
        mem_copy(a + off, b + off, chunk);
        mem_copy(b + off, tmp, chunk);
        off += chunk;
    }
}

void transpose_orient_tiled(const u8* src, u8* dst, usize w, usize h, usize px_bytes, u8 orientation) noexcept {
    constexpr usize kTile = 32u;
    const usize src_stride = w * px_bytes;
    const usize out_stride = h * px_bytes; // out_w == h for orientations 5..8

    for (usize sr0 = 0; sr0 < h; sr0 += kTile) {
        const usize sr_end = ((sr0 + kTile) < h) ? (sr0 + kTile) : h;
        for (usize sc0 = 0; sc0 < w; sc0 += kTile) {
            const usize sc_end = ((sc0 + kTile) < w) ? (sc0 + kTile) : w;
            for (usize sr = sr0; sr < sr_end; ++sr) {
                const u8* srow = src + sr * src_stride;
                for (usize sc = sc0; sc < sc_end; ++sc) {
                    usize dr = sc;
                    usize dc = sr;
                    if (orientation == 6u) {
                        dr = sc;
                        dc = h - 1u - sr;
                    } else if (orientation == 7u) {
                        dr = w - 1u - sc;
                        dc = h - 1u - sr;
                    } else if (orientation == 8u) {
                        dr = w - 1u - sc;
                        dc = sr;
                    }
                    mem_copy(dst + dr * out_stride + dc * px_bytes, srow + sc * px_bytes, px_bytes);
                }
            }
        }
    }
}
} // namespace

Error orient_image_in_place(Image& img, u8 orientation, Allocator* alloc) {
    if (img.width == 0 || img.height == 0 || img.channels == 0 || img.pixels.empty()) [[unlikely]] {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    if (orientation < 1u || orientation > 8u) [[unlikely]] {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    if (orientation == 1u) {
        return Error::ok();
    }

    const usize w = img.width;
    const usize h = img.height;
    const usize bps = sample_byte_size(img.sample_type);
    const usize px_bytes = as<usize>(img.channels) * bps;
    if (px_bytes == 0 || w > Limits<usize>::kMax / h || (w * h) > Limits<usize>::kMax / px_bytes) [[unlikely]] {
        return Error{ErrorCode::OutOfRange, 0};
    }
    const usize total_bytes = w * h * px_bytes;
    if (img.pixels.size() < total_bytes) [[unlikely]] {
        return Error{ErrorCode::InvalidData, 0};
    }

    u8* data = img.pixels.data();
    const usize row_bytes = w * px_bytes;

    // Orientations 2, 3, 4 preserve (width, height) and execute strictly in-place with zero allocations!
    if (orientation == 2u) {
        const usize half_w = w / 2u;
        for (usize r = 0; r < h; ++r) {
            u8* row = data + r * row_bytes;
            for (usize c = 0; c < half_w; ++c) {
                swap_bytes_small(row + c * px_bytes, row + (w - 1u - c) * px_bytes, px_bytes);
            }
        }
        return Error::ok();
    }
    if (orientation == 3u) {
        const usize num_px = w * h;
        const usize half_px = num_px / 2u;
        for (usize i = 0; i < half_px; ++i) {
            swap_bytes_small(data + i * px_bytes, data + (num_px - 1u - i) * px_bytes, px_bytes);
        }
        return Error::ok();
    }
    if (orientation == 4u) {
        u8 row_chunk[256];
        const usize half_h = h / 2u;
        for (usize r = 0; r < half_h; ++r) {
            u8* top = data + r * row_bytes;
            u8* bot = data + (h - 1u - r) * row_bytes;
            usize off = 0;
            while (off < row_bytes) {
                const usize chunk = ((row_bytes - off) < sizeof(row_chunk)) ? (row_bytes - off) : sizeof(row_chunk);
                mem_copy(row_chunk, top + off, chunk);
                mem_copy(top + off, bot + off, chunk);
                mem_copy(bot + off, row_chunk, chunk);
                off += chunk;
            }
        }
        return Error::ok();
    }

    // Orientations 5..8 swap width & height using L1-cache-friendly 32x32 tiles.
    Allocator* dst_alloc = alloc ? alloc : img.pixels.allocator();
    Array<u8> rotated(total_bytes, u8{0}, dst_alloc);
    transpose_orient_tiled(data, rotated.data(), w, h, px_bytes, orientation);
    img.pixels = keel::move(rotated);
    const u32 old_w = img.width;
    img.width = img.height;
    img.height = old_w;
    return Error::ok();
}

} // namespace detail

Result<Image> apply_exif_orientation(const Image& img, u8 orientation, Allocator* alloc) {
    if (img.width == 0 || img.height == 0 || img.channels == 0 || img.pixels.empty()) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }
    if (orientation < 1u || orientation > 8u) [[unlikely]] {
        return ErrorCode::InvalidArgument;
    }
    Allocator* dst_alloc = alloc ? alloc : img.pixels.allocator();
    if (orientation <= 4u) {
        Image copy = img.clone(dst_alloc);
        KEEL_TRY(detail::orient_image_in_place(copy, orientation, dst_alloc));
        return copy;
    }

    const usize w = img.width;
    const usize h = img.height;
    const usize bps = sample_byte_size(img.sample_type);
    const usize px_bytes = as<usize>(img.channels) * bps;
    if (px_bytes == 0 || w > Limits<usize>::kMax / h || (w * h) > Limits<usize>::kMax / px_bytes) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize total_bytes = w * h * px_bytes;
    if (img.pixels.size() < total_bytes) [[unlikely]] {
        return ErrorCode::InvalidData;
    }

    Image out(dst_alloc);
    out.width = img.height;
    out.height = img.width;
    out.channels = img.channels;
    out.sample_type = img.sample_type;
    out.palette_bits = img.palette_bits;
    out.pixels = Array<u8>(total_bytes, u8{0}, dst_alloc);
    out.palette = img.palette.clone(dst_alloc);
    detail::transpose_orient_tiled(img.pixels.data(), out.pixels.data(), w, h, px_bytes, orientation);
    return out;
}

Result<Image> convert_to_rgba8(ImageView src, Allocator* alloc) {
    KEEL_TRY_ASSIGN(const detail::ValidatedView vv, detail::validate_image_view(src));

    const usize w = src.width;
    const usize h = src.height;
    if (w > Limits<usize>::kMax / h) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize num_pixels = w * h;
    if (num_pixels > Limits<usize>::kMax / 4u) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize out_bytes = num_pixels * 4u;

    Allocator* dst_alloc = alloc ? alloc : default_allocator();
    Image out(dst_alloc);
    out.width = src.width;
    out.height = src.height;
    out.channels = 4u;
    out.sample_type = SampleType::U8;
    out.palette_bits = 0u;
    out.pixels = Array<u8>(out_bytes, u8{0}, dst_alloc);

    const u8* sbase = src.pixels.data();
    u8* dbase = out.pixels.data();
    const usize s_stride = vv.stride_bytes;
    const usize d_stride = w * 4u;
    const u16 ch = src.channels;

    if (src.sample_type == SampleType::U8) {
        if (ch == 4u && s_stride == d_stride) {
            mem_copy(dbase, sbase, out_bytes);
            return out;
        }
        for (usize r = 0; r < h; ++r) {
            const u8* sp = sbase + r * s_stride;
            u8* dp = dbase + r * d_stride;
            if (ch == 1u) {
                for (usize c = 0; c < w; ++c) {
                    const u8 v = sp[c];
                    dp[c * 4u + 0u] = v;
                    dp[c * 4u + 1u] = v;
                    dp[c * 4u + 2u] = v;
                    dp[c * 4u + 3u] = 255u;
                }
            } else if (ch == 2u) {
                for (usize c = 0; c < w; ++c) {
                    const u8 v = sp[c * 2u + 0u];
                    dp[c * 4u + 0u] = v;
                    dp[c * 4u + 1u] = v;
                    dp[c * 4u + 2u] = v;
                    dp[c * 4u + 3u] = sp[c * 2u + 1u];
                }
            } else if (ch == 3u) {
                for (usize c = 0; c < w; ++c) {
                    dp[c * 4u + 0u] = sp[c * 3u + 0u];
                    dp[c * 4u + 1u] = sp[c * 3u + 1u];
                    dp[c * 4u + 2u] = sp[c * 3u + 2u];
                    dp[c * 4u + 3u] = 255u;
                }
            } else if (ch == 4u) {
                mem_copy(dp, sp, d_stride);
            } else {
                for (usize c = 0; c < w; ++c) {
                    const u8* px = sp + c * ch;
                    dp[c * 4u + 0u] = px[0];
                    dp[c * 4u + 1u] = px[1];
                    dp[c * 4u + 2u] = px[2];
                    dp[c * 4u + 3u] = px[3];
                }
            }
        }
        return out;
    }

    const usize bps = sample_byte_size(src.sample_type);
    const usize px_stride = as<usize>(ch) * bps;
    const SampleType st = src.sample_type;

    for (usize r = 0; r < h; ++r) {
        const u8* sp = sbase + r * s_stride;
        u8* dp = dbase + r * d_stride;
        for (usize c = 0; c < w; ++c) {
            const u8* px = sp + c * px_stride;
            if (ch == 1u) {
                const u8 v = image_impl::sample_to_u8(px, st);
                dp[c * 4u + 0u] = v;
                dp[c * 4u + 1u] = v;
                dp[c * 4u + 2u] = v;
                dp[c * 4u + 3u] = 255u;
            } else if (ch == 2u) {
                const u8 v = image_impl::sample_to_u8(px, st);
                dp[c * 4u + 0u] = v;
                dp[c * 4u + 1u] = v;
                dp[c * 4u + 2u] = v;
                dp[c * 4u + 3u] = image_impl::sample_to_u8(px + bps, st);
            } else if (ch == 3u) {
                dp[c * 4u + 0u] = image_impl::sample_to_u8(px, st);
                dp[c * 4u + 1u] = image_impl::sample_to_u8(px + bps, st);
                dp[c * 4u + 2u] = image_impl::sample_to_u8(px + 2u * bps, st);
                dp[c * 4u + 3u] = 255u;
            } else {
                dp[c * 4u + 0u] = image_impl::sample_to_u8(px, st);
                dp[c * 4u + 1u] = image_impl::sample_to_u8(px + bps, st);
                dp[c * 4u + 2u] = image_impl::sample_to_u8(px + 2u * bps, st);
                dp[c * 4u + 3u] = image_impl::sample_to_u8(px + 3u * bps, st);
            }
        }
    }

    return out;
}

Result<ImageInfo> peek_image(ByteRef bytes, ImageFormat hint, Allocator* alloc) {
    if (bytes.empty()) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    ImageFormat fmt = sniff_image_format(bytes);
    if (fmt == ImageFormat::Unknown) {
        fmt = hint;
    }

    switch (fmt) {
        case ImageFormat::Png:
            return peek_png(bytes);
        case ImageFormat::Jpeg:
            return peek_jpeg(bytes);
        case ImageFormat::Tiff:
            return peek_tiff(bytes, alloc);
        case ImageFormat::Bmp:
            return peek_bmp(bytes);
        case ImageFormat::Tga:
            return peek_tga(bytes);
        case ImageFormat::Pnm:
            return peek_pnm(bytes);
        case ImageFormat::Gif:
            return peek_gif(bytes, alloc);
        case ImageFormat::Webp:
            return peek_webp(bytes);
        case ImageFormat::Unknown:
            break;
    }

    if (auto r = peek_png(bytes); r.is_ok()) return r;
    if (auto r = peek_bmp(bytes); r.is_ok()) return r;
    if (auto r = peek_jpeg(bytes); r.is_ok()) return r;
    if (auto r = peek_tga(bytes); r.is_ok()) return r;

    return (bytes.size() < 4) ? ErrorCode::EndOfFile : ErrorCode::InvalidData;
}

Result<ImageInfo> peek_image(const ByteReader& reader, ImageFormat hint, Allocator* alloc) {
    const u64 total_size = reader.size();
    if (total_size == 0) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    if (ByteRef contig = reader.contiguous_view(); !contig.empty()) {
        return peek_image(contig, hint, alloc);
    }

    constexpr u64 kPeekPrefixCap = 65536ULL;
    const usize prefix_cap = as<usize>((total_size < kPeekPrefixCap) ? total_size : kPeekPrefixCap);

    ArenaTemp scratch = get_scratch(alloc);
    Array<u8> prefix_buf(prefix_cap, u8{0}, scratch.allocator());
    KEEL_TRY_ASSIGN(const usize got, reader.read_at(0, MutByteRef(prefix_buf.data(), prefix_cap)));
    if (got == 0) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    const ByteRef prefix = prefix_buf.slice(0, got);
    if (as<u64>(got) == total_size) {
        return peek_image(prefix, hint, alloc);
    }

    ImageFormat fmt = sniff_image_format(prefix);
    if (fmt == ImageFormat::Unknown) {
        fmt = hint;
    }

    // Non-TIFF headers fit in the initial prefix unless JPEG APPn metadata exceeds 64 KiB.
    if (fmt != ImageFormat::Tiff) {
        auto res = peek_image(prefix, hint, alloc);
        if (res.is_ok() || res.error().code != ErrorCode::EndOfFile) {
            return res;
        }
    }

    if (total_size > as<u64>(Limits<usize>::kMax)) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }
    const usize full_len = as<usize>(total_size);
    Array<u8> full(full_len, u8{0}, scratch.allocator());
    mem_copy(full.data(), prefix.data(), got);
    KEEL_TRY(reader.read_exact(as<u64>(got), MutByteRef(full.data() + got, full_len - got)));
    return peek_image(full, hint, alloc);
}

Result<Image> decode_image(ByteRef bytes, const ImageDecodeOptions& opts, Allocator* alloc) {
    if (bytes.empty()) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    const ImageFormat fmt = sniff_image_format(bytes);
    switch (fmt) {
        case ImageFormat::Png:
            return decode_png(bytes, opts, alloc);
        case ImageFormat::Tiff:
            return decode_tiff(bytes, opts, alloc);
        case ImageFormat::Jpeg:
            return decode_jpeg(bytes, opts, alloc);
        case ImageFormat::Bmp:
            return decode_bmp(bytes, opts, alloc);
        case ImageFormat::Gif:
            return decode_gif(bytes, opts, alloc);
        case ImageFormat::Webp:
            return decode_webp(bytes, opts, alloc);
        case ImageFormat::Pnm:
            return decode_pnm(bytes, opts, alloc);
        case ImageFormat::Tga:
            return decode_tga(bytes, opts, alloc);
        case ImageFormat::Unknown:
            break;
    }

    // Fallback probe matching PNG -> BMP -> JPEG -> TGA
    if (auto r = decode_png(bytes, opts, alloc); r.is_ok() || r.error().code == ErrorCode::OutOfRange) return r;
    if (auto r = decode_bmp(bytes, opts, alloc); r.is_ok() || r.error().code == ErrorCode::OutOfRange) return r;
    if (auto r = decode_jpeg(bytes, opts, alloc); r.is_ok() || r.error().code == ErrorCode::OutOfRange) return r;
    if (auto r = decode_tga(bytes, opts, alloc); r.is_ok() || r.error().code == ErrorCode::OutOfRange) return r;

    return (bytes.size() < 4) ? ErrorCode::EndOfFile : ErrorCode::InvalidData;
}

Result<ImageInfo> peek_image_file(StringRef path, Allocator* alloc) {
    KEEL_TRY_ASSIGN(FileReader fr, FileReader::open(path));
    const ImageFormat hint = image_impl::format_from_extension(path_extension(path));
    return peek_image(fr, hint, alloc);
}

Result<Image> read_image(const ByteReader& reader, const ImageDecodeOptions& opts, Allocator* alloc) {
    const u64 total_size = reader.size();
    if (total_size == 0) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    if (ByteRef contig = reader.contiguous_view(); !contig.empty()) {
        return decode_image(contig, opts, alloc);
    }
    if (total_size > as<u64>(Limits<usize>::kMax)) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    ArenaTemp scratch = get_scratch(alloc);
    const usize full_len = as<usize>(total_size);
    Array<u8> bytes(full_len, u8{0}, scratch.allocator());
    KEEL_TRY(reader.read_exact(0, MutByteRef(bytes.data(), full_len)));
    return decode_image(bytes, opts, alloc);
}

Result<Image> read_image(StringRef path, const ImageDecodeOptions& opts, Allocator* alloc) {
    ArenaTemp scratch = get_scratch(alloc);
    KEEL_TRY_ASSIGN(Array<u8> bytes, fs_read_file(path, scratch.allocator()));
    return decode_image(bytes, opts, alloc);
}

Result<Image> decode_image_rgba8(ByteRef bytes, const ImageDecodeOptions& opts, Allocator* alloc) {
    Allocator* dst_alloc = alloc ? alloc : default_allocator();
    ImageDecodeOptions eff_opts = opts;
    eff_opts.expand_indexed = true;

    KEEL_TRY_ASSIGN(Image img, decode_image(bytes, eff_opts, dst_alloc));
    KEEL_TRY(detail::validate_decode_allocation(img.width, img.height, 4u, SampleType::U8, eff_opts));

    if (img.channels == 4u && img.sample_type == SampleType::U8 && !img.has_palette()) {
        return img;
    }
    return convert_to_rgba8(img.view(), dst_alloc);
}

Result<Image> read_image_rgba8(const ByteReader& reader, const ImageDecodeOptions& opts, Allocator* alloc) {
    const u64 total_size = reader.size();
    if (total_size == 0) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    if (ByteRef contig = reader.contiguous_view(); !contig.empty()) {
        return decode_image_rgba8(contig, opts, alloc);
    }
    if (total_size > as<u64>(Limits<usize>::kMax)) [[unlikely]] {
        return ErrorCode::OutOfRange;
    }

    ArenaTemp scratch = get_scratch(alloc);
    const usize full_len = as<usize>(total_size);
    Array<u8> bytes(full_len, u8{0}, scratch.allocator());
    KEEL_TRY(reader.read_exact(0, MutByteRef(bytes.data(), full_len)));
    return decode_image_rgba8(bytes, opts, alloc);
}

Result<Image> read_image_rgba8(StringRef path, const ImageDecodeOptions& opts, Allocator* alloc) {
    ArenaTemp scratch = get_scratch(alloc);
    KEEL_TRY_ASSIGN(Array<u8> bytes, fs_read_file(path, scratch.allocator()));
    return decode_image_rgba8(bytes, opts, alloc);
}

Result<Array<u8>> encode_image(
    const ImageView& view, ImageFormat fmt, const ImageWriteOptions& opts, Allocator* alloc) {
    switch (fmt) {
        case ImageFormat::Png:
            return encode_png(view, PngEncodeOptions{
                                        .compression_level = opts.png_compression_level,
                                        .palette = opts.png_palette,
                                    },
                              alloc);
        case ImageFormat::Jpeg:
            return encode_jpeg(view, JpegEncodeOptions{
                                         .quality = opts.jpeg_quality,
                                     },
                               alloc);
        case ImageFormat::Tiff:
            return encode_tiff(view, TiffEncodeOptions{
                                         .compression = opts.tiff_compression,
                                         .bigtiff = opts.tiff_bigtiff,
                                     },
                               alloc);
        case ImageFormat::Bmp:
            return encode_bmp(view, alloc);
        case ImageFormat::Tga:
            return encode_tga(view, alloc);
        case ImageFormat::Pnm:
            return encode_pnm(view, PnmEncodeOptions{
                                        .subformat = opts.pnm_subformat,
                                    },
                              alloc);
        case ImageFormat::Webp:
            return encode_webp(view, WebpEncodeOptions{
                                         .effort = opts.webp_effort,
                                     },
                               alloc);
        case ImageFormat::Gif:
            return ErrorCode::NotSupported;
        case ImageFormat::Unknown:
            return ErrorCode::InvalidArgument;
    }
    return ErrorCode::InvalidArgument;
}

Error write_image(StringRef path, const ImageView& view, const ImageWriteOptions& opts, Allocator* scratch_alloc) {
    StringRef ext = path_extension(path);
    if (ext.starts_with('.')) {
        ext.remove_prefix(1);
    }
    if (ext.empty()) [[unlikely]] {
        return Error{ErrorCode::InvalidArgument, 0};
    }

    ArenaTemp scratch = get_scratch(scratch_alloc);
    ImageWriteOptions local_opts = opts;

    ImageFormat fmt = image_impl::format_from_extension(ext);
    if (ext.equals_ignore_ascii_case("pbm") && local_opts.pnm_subformat == PnmSubformat::Auto) {
        local_opts.pnm_subformat = PnmSubformat::Pbm;
    } else if (ext.equals_ignore_ascii_case("pgm") && local_opts.pnm_subformat == PnmSubformat::Auto) {
        local_opts.pnm_subformat = PnmSubformat::Pgm;
    } else if (ext.equals_ignore_ascii_case("ppm") && local_opts.pnm_subformat == PnmSubformat::Auto) {
        local_opts.pnm_subformat = PnmSubformat::Ppm;
    }

    if (fmt == ImageFormat::Unknown || fmt == ImageFormat::Gif) [[unlikely]] {
        return Error{ErrorCode::NotSupported, 0};
    }

    auto encoded = encode_image(view, fmt, local_opts, scratch.allocator());
    if (encoded.is_err()) [[unlikely]] {
        return encoded.error();
    }
    return fs_write_file(path, *encoded);
}

} // namespace keel::imagefile
