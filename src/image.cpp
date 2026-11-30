#include "image_internal.h"

#include "keel/fs.h"

namespace keel::imagefile {

namespace {
namespace image_impl {

[[nodiscard]] constexpr bool is_pnm_delim(u8 c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == '#';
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
