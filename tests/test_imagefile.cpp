#include "keel/imagefile.h"

#include "keel/arena.h"
#include "keel/compress.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/memory.h"

using namespace keel;
using namespace keel::imagefile;

#ifndef KEEL_IMAGEFILE_FIXTURES_DIR
#define KEEL_IMAGEFILE_FIXTURES_DIR "tests/fixtures"
#endif

namespace {

i32 g_tests_passed = 0;
i32 g_tests_failed = 0;

#define TEST_CHECK(cond)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            keel::eprintln("FAIL: {} ({}:{})", #cond, __FILE__, __LINE__);                                             \
            ++g_tests_failed;                                                                                          \
        } else {                                                                                                       \
            ++g_tests_passed;                                                                                          \
        }                                                                                                              \
    } while (0)

// Minimal CRC-32 & uncompressed ZLIB helpers for synthesizing raw PNG test vectors
// (Adam7 interlace, sub-byte bit depths, explicit filter bytes, CRC corruption).
u32 test_crc32(const u8* data, usize len) noexcept {
    u32 c = 0xFFFFFFFFu;
    for (usize i = 0; i < len; ++i) {
        c ^= data[i];
        for (i32 b = 0; b < 8; ++b) {
            c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return ~c;
}

u32 test_adler32(const u8* data, usize len) noexcept {
    u32 s1 = 1u;
    u32 s2 = 0u;
    for (usize i = 0; i < len; ++i) {
        s1 = (s1 + data[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

Array<u8> make_zlib_stored(ArrayRef<u8> raw) {
    Array<u8> z;
    z.push_back(0x78u);
    z.push_back(0x01u);
    usize pos = 0;
    do {
        const usize rem = raw.size() - pos;
        const u16 blk = keel::as<u16>((rem > 65535u) ? 65535u : rem);
        const bool last = (pos + blk == raw.size());
        z.push_back(last ? 0x01u : 0x00u);
        z.push_back(keel::as<u8>(blk & 0xFFu));
        z.push_back(keel::as<u8>((blk >> 8) & 0xFFu));
        const u16 nlen = keel::as<u16>(~blk);
        z.push_back(keel::as<u8>(nlen & 0xFFu));
        z.push_back(keel::as<u8>((nlen >> 8) & 0xFFu));
        if (blk > 0) {
            z.append(raw.slice(pos, blk));
        }
        pos += blk;
    } while (pos < raw.size());

    const u32 adler = test_adler32(raw.data(), raw.size());
    z.push_back(keel::as<u8>((adler >> 24) & 0xFFu));
    z.push_back(keel::as<u8>((adler >> 16) & 0xFFu));
    z.push_back(keel::as<u8>((adler >> 8) & 0xFFu));
    z.push_back(keel::as<u8>(adler & 0xFFu));
    return z;
}

void append_png_chunk(Array<u8>& png, const char type[4], ArrayRef<u8> payload) {
    const u32 len = keel::as<u32>(payload.size());
    png.push_back(keel::as<u8>((len >> 24) & 0xFFu));
    png.push_back(keel::as<u8>((len >> 16) & 0xFFu));
    png.push_back(keel::as<u8>((len >> 8) & 0xFFu));
    png.push_back(keel::as<u8>(len & 0xFFu));

    const usize type_start = png.size();
    for (i32 i = 0; i < 4; ++i) {
        png.push_back(keel::as<u8>(type[i]));
    }
    png.append(payload);

    const u32 crc = test_crc32(png.data() + type_start, 4u + payload.size());
    png.push_back(keel::as<u8>((crc >> 24) & 0xFFu));
    png.push_back(keel::as<u8>((crc >> 16) & 0xFFu));
    png.push_back(keel::as<u8>((crc >> 8) & 0xFFu));
    png.push_back(keel::as<u8>(crc & 0xFFu));
}

Array<u8> build_raw_png(u32 w, u32 h, u8 bit_depth, u8 color_type, u8 interlace, ArrayRef<u8> raw_scanlines,
                        ArrayRef<u8> plte_rgb = {}) {
    Array<u8> png;
    const u8 sig[8] = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au};
    png.append(ArrayRef<u8>(sig, 8));

    u8 ihdr[13] = {
        keel::as<u8>((w >> 24) & 0xFFu), keel::as<u8>((w >> 16) & 0xFFu),
        keel::as<u8>((w >> 8) & 0xFFu),  keel::as<u8>(w & 0xFFu),
        keel::as<u8>((h >> 24) & 0xFFu), keel::as<u8>((h >> 16) & 0xFFu),
        keel::as<u8>((h >> 8) & 0xFFu),  keel::as<u8>(h & 0xFFu),
        bit_depth,
        color_type,
        0u,
        0u,
        interlace,
    };
    append_png_chunk(png, "IHDR", ArrayRef<u8>(ihdr, 13));
    if (!plte_rgb.empty()) {
        append_png_chunk(png, "PLTE", plte_rgb);
    }
    Array<u8> idat = make_zlib_stored(raw_scanlines);
    append_png_chunk(png, "IDAT", idat);
    append_png_chunk(png, "IEND", ArrayRef<u8>{});
    return png;
}

Image make_test_imagefile(u32 w, u32 h, u16 ch, SampleType st) {
    Image img;
    img.width = w;
    img.height = h;
    img.channels = ch;
    img.sample_type = st;
    const usize n_samples = keel::as<usize>(w) * keel::as<usize>(h) * keel::as<usize>(ch);
    const usize bps = sample_byte_size(st);
    img.pixels = Array<u8>(n_samples * bps, u8{0});
    u8* p = img.pixels.data();

    u32 rng = 0x9E3779B9u ^ (w * 131u + h * 17u + ch * 7u + keel::as<u32>(st));
    for (usize i = 0; i < n_samples; ++i) {
        rng = rng * 1664525u + 1013904223u;
        switch (st) {
            case SampleType::U8: {
                p[i] = keel::as<u8>((i * 29u + (rng >> 24)) & 0xFFu);
                break;
            }
            case SampleType::U16: {
                const u16 v = keel::as<u16>((i * 257u + (rng >> 16)) & 0xFFFFu);
                keel::mem_copy(p + i * 2u, &v, 2);
                break;
            }
            case SampleType::U32: {
                const u32 v = rng ^ keel::as<u32>(i * 65537u);
                keel::mem_copy(p + i * 4u, &v, 4);
                break;
            }
            case SampleType::I8: {
                const i8 v = keel::as<i8>(keel::as<i32>((i * 19u + (rng >> 24)) & 0xFFu) - 128);
                keel::mem_copy(p + i, &v, 1);
                break;
            }
            case SampleType::I16: {
                const i16 v = keel::as<i16>(keel::as<i32>((i * 521u + (rng >> 16)) & 0xFFFFu) - 32768);
                keel::mem_copy(p + i * 2u, &v, 2);
                break;
            }
            case SampleType::I32: {
                const i32 v = keel::as<i32>(rng) - 1000000000;
                keel::mem_copy(p + i * 4u, &v, 4);
                break;
            }
            case SampleType::F32: {
                const f32 v = keel::as<f32>(keel::as<i32>(rng & 0xFFFFu) - 32768) * 0.03125f;
                keel::mem_copy(p + i * 4u, &v, 4);
                break;
            }
            case SampleType::F64: {
                const f64 v = keel::as<f64>(keel::as<i32>(rng & 0xFFFFFFu) - 8388608) * 0.0001220703125;
                keel::mem_copy(p + i * 8u, &v, 8);
                break;
            }
        }
    }
    return img;
}

// ============================================================================
// 1. PNG Tests
// ============================================================================

void test_png() {
    // Round-trip 8-bit and 16-bit across 1, 2 (Gray+Alpha), 3 (RGB), and 4 (RGBA) channels.
    for (SampleType st : {SampleType::U8, SampleType::U16}) {
        for (u16 ch : {u16{1}, u16{2}, u16{3}, u16{4}}) {
            Image src = make_test_imagefile(19, 13, ch, st);
            for (i32 lvl : {0, 6}) {
                auto enc = encode_png(src, PngEncodeOptions{.compression_level = lvl});
                TEST_CHECK(enc.is_ok());
                if (!enc) continue;

                TEST_CHECK(sniff_image_format(*enc) == ImageFormat::Png);
                auto info = peek_png(*enc);
                TEST_CHECK(info.is_ok());
                if (info) {
                    TEST_CHECK(info->format == ImageFormat::Png);
                    TEST_CHECK(info->width == 19u && info->height == 13u);
                    TEST_CHECK(info->channels == ch);
                    TEST_CHECK(info->bits_per_sample == sample_bit_depth(st));
                    TEST_CHECK(info->sample_type == st);
                    TEST_CHECK(!info->has_palette);
                }

                auto dec = decode_png(*enc);
                TEST_CHECK(dec.is_ok());
                if (dec) {
                    TEST_CHECK(dec->width == 19u && dec->height == 13u);
                    TEST_CHECK(dec->channels == ch);
                    TEST_CHECK(dec->sample_type == st);
                    TEST_CHECK(!dec->has_palette());
                    TEST_CHECK(dec->pixels == src.pixels);
                }
            }
        }
    }

    // Indexed PLTE PNG round-trip + expand_palette + opts.expand_indexed.
    {
        Image idx_img;
        idx_img.width = 6;
        idx_img.height = 4;
        idx_img.channels = 1;
        idx_img.sample_type = SampleType::U8;
        idx_img.palette_bits = 8;
        idx_img.pixels = Array<u8>(24, u8{0});
        for (usize i = 0; i < 24; ++i) {
            idx_img.pixels[i] = keel::as<u8>(i % 4u);
        }
        const u16 pal[12] = {
            10, 20, 30,    // 0
            250, 0, 15,    // 1
            0, 220, 40,    // 2
            100, 150, 255, // 3
        };
        idx_img.palette.append(ArrayRef<u16>(pal, 12));

        auto enc = encode_png(idx_img, PngEncodeOptions{.compression_level = 6, .palette = idx_img.palette});
        TEST_CHECK(enc.is_ok());
        if (enc) {
            auto info = peek_png(*enc);
            TEST_CHECK(info.is_ok() && info->has_palette && info->channels == 1u);

            auto dec = decode_png(*enc);
            TEST_CHECK(dec.is_ok());
            if (dec) {
                TEST_CHECK(dec->channels == 1u);
                TEST_CHECK(dec->sample_type == SampleType::U8);
                TEST_CHECK(dec->has_palette() && dec->palette_bits == 8u);
                TEST_CHECK(dec->palette_entry_count() == 4u);
                TEST_CHECK(dec->palette == idx_img.palette);
                TEST_CHECK(dec->pixels == idx_img.pixels);

                auto rgb = expand_palette(*dec);
                TEST_CHECK(rgb.is_ok());
                if (rgb) {
                    TEST_CHECK(rgb->channels == 3u && rgb->sample_type == SampleType::U8);
                    TEST_CHECK(!rgb->has_palette());
                    TEST_CHECK(rgb->pixels[0] == 10u && rgb->pixels[1] == 20u && rgb->pixels[2] == 30u);
                    TEST_CHECK(rgb->pixels[3] == 250u && rgb->pixels[4] == 0u && rgb->pixels[5] == 15u);

                    auto dec_exp = decode_png(*enc, ImageDecodeOptions{.expand_indexed = true});
                    TEST_CHECK(dec_exp.is_ok() && dec_exp->pixels == rgb->pixels);
                }
            }
        }
    }

    // All 5 PNG scanline filters (0=None, 1=Sub, 2=Up, 3=Average, 4=Paeth) on a 4x5 RGB image.
    {
        const u32 W = 4, H = 5;
        u8 expected[W * H * 3]{};
        for (usize i = 0; i < sizeof(expected); ++i) {
            expected[i] = keel::as<u8>((i * 37u + 11u) & 0xFFu);
        }
        const usize row_b = W * 3u;
        Array<u8> raw;
        auto paeth = [](i32 a, i32 b, i32 c) -> u8 {
            const i32 p = a + b - c;
            const i32 pa = (p >= a) ? (p - a) : (a - p);
            const i32 pb = (p >= b) ? (p - b) : (b - p);
            const i32 pc = (p >= c) ? (p - c) : (c - p);
            if (pa <= pb && pa <= pc) return keel::as<u8>(a);
            if (pb <= pc) return keel::as<u8>(b);
            return keel::as<u8>(c);
        };
        for (u32 r = 0; r < H; ++r) {
            const u8 ftype = keel::as<u8>(r % 5u);
            raw.push_back(ftype);
            const u8* cur = expected + r * row_b;
            const u8* prev = (r > 0) ? (expected + (r - 1u) * row_b) : nullptr;
            for (usize x = 0; x < row_b; ++x) {
                const u8 a = (x >= 3u) ? cur[x - 3u] : 0u;
                const u8 b = prev ? prev[x] : 0u;
                const u8 c = (prev && x >= 3u) ? prev[x - 3u] : 0u;
                u8 pred = 0;
                if (ftype == 1) pred = a;
                else if (ftype == 2) pred = b;
                else if (ftype == 3) pred = keel::as<u8>((keel::as<i32>(a) + keel::as<i32>(b)) >> 1);
                else if (ftype == 4) pred = paeth(a, b, c);
                raw.push_back(keel::as<u8>(cur[x] - pred));
            }
        }
        Array<u8> png = build_raw_png(W, H, 8, 2, 0, raw);
        auto dec = decode_png(png);
        TEST_CHECK(dec.is_ok() && dec->pixels == ArrayRef<u8>(expected, sizeof(expected)));
    }

    // Adam7 Interlaced PNG (5x5 8-bit grayscale, interlace=1).
    {
        const u32 W = 5, H = 5;
        u8 expected[25]{};
        for (u32 i = 0; i < 25; ++i) expected[i] = keel::as<u8>(i * 10u + 3u);

        const u32 x0[7] = {0, 4, 0, 2, 0, 1, 0};
        const u32 y0[7] = {0, 0, 4, 0, 2, 0, 1};
        const u32 dx[7] = {8, 8, 4, 4, 2, 2, 1};
        const u32 dy[7] = {8, 8, 8, 4, 4, 2, 2};

        Array<u8> raw;
        for (i32 p = 0; p < 7; ++p) {
            if (x0[p] >= W || y0[p] >= H) continue;
            for (u32 y = y0[p]; y < H; y += dy[p]) {
                raw.push_back(0u); // Filter = None
                for (u32 x = x0[p]; x < W; x += dx[p]) {
                    raw.push_back(expected[y * W + x]);
                }
            }
        }
        Array<u8> png = build_raw_png(W, H, 8, 0, 1, raw);
        auto dec = decode_png(png);
        TEST_CHECK(dec.is_ok() && dec->pixels == ArrayRef<u8>(expected, 25));
    }

    // 4-bit grayscale PNG scaling (0..15 -> 0..255 via * 17).
    {
        const u8 raw_4bit[3] = {0u, 0x0Fu, 0x5Au}; // row of 4 pixels: 0, 15, 5, 10
        Array<u8> png = build_raw_png(4, 1, 4, 0, 0, ArrayRef<u8>(raw_4bit, 3));
        auto dec = decode_png(png);
        TEST_CHECK(dec.is_ok());
        if (dec) {
            TEST_CHECK(dec->pixels[0] == 0u && dec->pixels[1] == 255u && dec->pixels[2] == 85u &&
                       dec->pixels[3] == 170u);
        }
    }

    // Non-zero row_stride_bytes sub-view encoding.
    {
        u8 padded[3 * 16]{};
        for (u32 r = 0; r < 3; ++r) {
            for (u32 c = 0; c < 10; ++c) {
                padded[r * 16u + c] = keel::as<u8>(r * 30u + c + 1u);
            }
        }
        ImageView sub_view{
            .width = 10,
            .height = 3,
            .channels = 1,
            .sample_type = SampleType::U8,
            .row_stride_bytes = 16,
            .pixels = ArrayRef<u8>(padded, sizeof(padded)),
        };
        auto enc = encode_png(sub_view);
        TEST_CHECK(enc.is_ok());
        if (enc) {
            auto dec = decode_png(*enc);
            TEST_CHECK(dec.is_ok() && dec->width == 10u && dec->height == 3u);
            if (dec) {
                for (u32 r = 0; r < 3; ++r) {
                    for (u32 c = 0; c < 10; ++c) {
                        TEST_CHECK(dec->pixels[r * 10u + c] == keel::as<u8>(r * 30u + c + 1u));
                    }
                }
            }
        }
    }
}

// ============================================================================
// 2. JPEG Tests
// ============================================================================

void test_jpeg() {
    // Smooth RGB gradient round-trip at quality 95 vs quality 25.
    {
        Image grad;
        grad.width = 32;
        grad.height = 24;
        grad.channels = 3;
        grad.sample_type = SampleType::U8;
        grad.pixels = Array<u8>(32 * 24 * 3, u8{0});
        for (u32 r = 0; r < 24; ++r) {
            for (u32 c = 0; c < 32; ++c) {
                const usize idx = (r * 32u + c) * 3u;
                grad.pixels[idx + 0] = keel::as<u8>(c * 7u + 10u);
                grad.pixels[idx + 1] = keel::as<u8>(r * 9u + 15u);
                grad.pixels[idx + 2] = keel::as<u8>(180u - c * 3u);
            }
        }

        auto hi = encode_jpeg(grad, JpegEncodeOptions{.quality = 95});
        auto lo = encode_jpeg(grad, JpegEncodeOptions{.quality = 20});
        TEST_CHECK(hi.is_ok() && lo.is_ok());
        if (hi && lo) {
            TEST_CHECK(hi->size() > lo->size());
            TEST_CHECK(sniff_image_format(*hi) == ImageFormat::Jpeg);
            auto info = peek_jpeg(*hi);
            TEST_CHECK(info.is_ok() && info->width == 32u && info->height == 24u && info->channels == 3u);

            auto dec_hi = decode_jpeg(*hi);
            auto dec_lo = decode_jpeg(*lo);
            TEST_CHECK(dec_hi.is_ok() && dec_lo.is_ok());
            if (dec_hi && dec_lo) {
                f64 err_hi = 0.0;
                f64 err_lo = 0.0;
                for (usize i = 0; i < grad.pixels.size(); ++i) {
                    err_hi += keel::abs(keel::as<f64>(grad.pixels[i]) - keel::as<f64>(dec_hi->pixels[i]));
                    err_lo += keel::abs(keel::as<f64>(grad.pixels[i]) - keel::as<f64>(dec_lo->pixels[i]));
                }
                err_hi /= keel::as<f64>(grad.pixels.size());
                err_lo /= keel::as<f64>(grad.pixels.size());
                TEST_CHECK(err_hi < 2.5);
                TEST_CHECK(err_hi < err_lo);
            }
        }
    }

    // Odd non-multiple-of-8 dimensions (1x1, 17x1, 1x19, 33x47) for both grayscale and RGB.
    const u32 odd_dims[4][2] = {{1, 1}, {17, 1}, {1, 19}, {33, 47}};
    for (const auto& wh : odd_dims) {
        for (u16 ch : {u16{1}, u16{3}}) {
            Image img;
            img.width = wh[0];
            img.height = wh[1];
            img.channels = ch;
            img.sample_type = SampleType::U8;
            img.pixels = Array<u8>(keel::as<usize>(wh[0]) * wh[1] * ch, u8{120});
            auto enc = encode_jpeg(img, JpegEncodeOptions{.quality = 92});
            TEST_CHECK(enc.is_ok());
            if (enc) {
                auto dec = decode_jpeg(*enc);
                TEST_CHECK(dec.is_ok() && dec->width == wh[0] && dec->height == wh[1] && dec->channels == ch);
                if (dec) {
                    for (usize i = 0; i < dec->pixels.size(); ++i) {
                        const i32 diff = keel::as<i32>(dec->pixels[i]) - 120;
                        TEST_CHECK(diff >= -3 && diff <= 3);
                    }
                }
            }
        }
    }

    // Synthetic JPEG with DRI (restart interval = 1 MCU) and RST0/RST1 markers + byte stuffing.
    {
        Image two_mcu;
        two_mcu.width = 16;
        two_mcu.height = 8;
        two_mcu.channels = 1;
        two_mcu.sample_type = SampleType::U8;
        two_mcu.pixels = Array<u8>(16 * 8, u8{0});
        for (u32 r = 0; r < 8; ++r) {
            for (u32 c = 0; c < 16; ++c) {
                two_mcu.pixels[r * 16u + c] = (c < 8u) ? u8{64} : u8{192};
            }
        }
        // Encode each 8x8 half independently so DC prediction starts from 0 in each, then splice with DRI=1 + RST0!
        Image left;
        left.width = 8;
        left.height = 8;
        left.channels = 1;
        left.sample_type = SampleType::U8;
        left.pixels = Array<u8>(64, u8{64});

        Image right;
        right.width = 8;
        right.height = 8;
        right.channels = 1;
        right.sample_type = SampleType::U8;
        right.pixels = Array<u8>(64, u8{192});
        auto j_left = encode_jpeg(left, JpegEncodeOptions{.quality = 95});
        auto j_right = encode_jpeg(right, JpegEncodeOptions{.quality = 95});
        TEST_CHECK(j_left.is_ok() && j_right.is_ok());
        if (j_left && j_right) {
            // Find SOS (FF DA) and EOI (FF D9) in both streams.
            auto find_sos_end = [](ArrayRef<u8> b) -> usize {
                for (usize i = 2; i + 4 < b.size(); ++i) {
                    if (b[i] == 0xFFu && b[i + 1] == 0xDAu) {
                        const usize slen = (keel::as<usize>(b[i + 2]) << 8) | b[i + 3];
                        return i + 2 + slen;
                    }
                }
                return 0;
            };
            const usize sos_end_l = find_sos_end(*j_left);
            const usize sos_end_r = find_sos_end(*j_right);
            TEST_CHECK(sos_end_l > 0 && sos_end_r > 0);

            // Patch SOF0 width from 8 -> 16 and insert DRI (FF DD 00 04 00 01) right before SOS.
            Array<u8> rst_jpeg;
            const usize sos_marker_pos = sos_end_l - 10u; // SOS for 1ch has segLen=8 + 2 marker bytes = 10
            rst_jpeg.append(j_left->slice(0, sos_marker_pos));
            // Patch width in SOF0
            for (usize i = 2; i + 9 < rst_jpeg.size(); ++i) {
                if (rst_jpeg[i] == 0xFFu && rst_jpeg[i + 1] == 0xC0u) {
                    rst_jpeg[i + 7] = 0x00u;
                    rst_jpeg[i + 8] = 16u;
                    break;
                }
            }
            const u8 dri_seg[6] = {0xFFu, 0xDDu, 0x00u, 0x04u, 0x00u, 0x01u};
            rst_jpeg.append(ArrayRef<u8>(dri_seg, 6));
            rst_jpeg.append(j_left->slice(sos_marker_pos, j_left->size() - 2u - sos_marker_pos));
            rst_jpeg.push_back(0xFFu);
            rst_jpeg.push_back(0xD0u); // RST0 between MCU 0 and MCU 1
            rst_jpeg.append(j_right->slice(sos_end_r)); // includes MCU 1 scan + FF D9

            auto dec_rst = decode_jpeg(rst_jpeg);
            TEST_CHECK(dec_rst.is_ok() && dec_rst->width == 16u && dec_rst->height == 8u);
            if (dec_rst) {
                TEST_CHECK(keel::abs(keel::as<i32>(dec_rst->pixels[0]) - 64) <= 2);
                TEST_CHECK(keel::abs(keel::as<i32>(dec_rst->pixels[15]) - 192) <= 2);
            }
        }
    }

    // Progressive SOF2 multi-scan JPEG (DC first Al=1 -> DC refine Al=0 -> AC first)
    {
        // Single 8x8 grayscale block with uniform Q=16, DC coeff = 3*2 + 1 = 7 ->
        // dequantized DC = 7*16 = 112 -> spatial = 112/8 + 128 = 142 across all 64 pixels.
        Array<u8> prog;
        auto push = [&](const u8* buf, usize n) { prog.append(ArrayRef<u8>(buf, n)); };
        const u8 soi[2] = {0xFFu, 0xD8u};
        push(soi, 2);
        // DQT table 0: all 16
        u8 dqt[69]{};
        dqt[0] = 0xFFu; dqt[1] = 0xDBu; dqt[2] = 0x00u; dqt[3] = 67u; dqt[4] = 0x00u;
        for (usize i = 0; i < 64; ++i) dqt[5 + i] = 16u;
        push(dqt, 69);
        // SOF2: 8x8, 1 component (id=1, 1x1, qt=0)
        const u8 sof2[13] = {
            0xFFu, 0xC2u, 0x00u, 11u, 8u,
            0x00u, 8u, 0x00u, 8u, 1u,
            1u, 0x11u, 0u
        };
        push(sof2, 13);
        // DHT DC table 0: 1-bit code 0 -> symbol 2 (category 2, values -3,-2,+2,+3)
        const u8 dht_dc[22] = {
            0xFFu, 0xC4u, 0x00u, 20u, 0x00u,
            1u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            2u
        };
        push(dht_dc, 22);
        // DHT AC table 0: 1-bit code 0 -> symbol 0x00 (EOB)
        const u8 dht_ac[22] = {
            0xFFu, 0xC4u, 0x00u, 20u, 0x10u,
            1u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0x00u
        };
        push(dht_ac, 22);
        // Scan 1: DC first (Ss=0, Se=0, Ah=0, Al=1). Code 0 (sym 2) + bits 11 (+3) -> 0b01100000 = 0x60
        const u8 sos1[11] = {0xFFu, 0xDAu, 0x00u, 8u, 1u, 1u, 0x00u, 0u, 0u, 0x01u, 0x60u};
        push(sos1, 11);
        // Scan 2: DC refine (Ss=0, Se=0, Ah=1, Al=0). Bit 1 -> 0b10000000 = 0x80 (DC becomes 6+1=7)
        const u8 sos2[11] = {0xFFu, 0xDAu, 0x00u, 8u, 1u, 1u, 0x00u, 0u, 0u, 0x10u, 0x80u};
        push(sos2, 11);
        // Scan 3: AC first (Ss=1, Se=63, Ah=0, Al=0). Code 0 (EOB) -> 0x00
        const u8 sos3[11] = {0xFFu, 0xDAu, 0x00u, 8u, 1u, 1u, 0x00u, 1u, 63u, 0x00u, 0x00u};
        push(sos3, 11);
        const u8 eoi[2] = {0xFFu, 0xD9u};
        push(eoi, 2);

        auto dec_prog = decode_jpeg(prog);
        TEST_CHECK(dec_prog.is_ok() && dec_prog->width == 8u && dec_prog->height == 8u && dec_prog->channels == 1u);
        if (dec_prog) {
            for (usize i = 0; i < 64u; ++i) {
                TEST_CHECK(keel::abs(keel::as<i32>(dec_prog->pixels[i]) - 142) <= 1);
            }
        }
    }
}

// ============================================================================
// 3. BMP Tests
// ============================================================================

void test_bmp() {
    for (u16 ch : {u16{1}, u16{3}, u16{4}}) {
        for (u32 w : {1u, 3u, 5u, 14u}) {
            Image src = make_test_imagefile(w, 7, ch, SampleType::U8);
            auto enc = encode_bmp(src);
            TEST_CHECK(enc.is_ok());
            if (!enc) continue;

            TEST_CHECK(sniff_image_format(*enc) == ImageFormat::Bmp);
            auto info = peek_bmp(*enc);
            TEST_CHECK(info.is_ok() && info->width == w && info->height == 7u && info->channels == ch);

            auto dec = decode_bmp(*enc);
            TEST_CHECK(dec.is_ok() && dec->pixels == src.pixels);
        }
    }

    // BI_RLE8 compressed 8-bit colormapped BMP (4x2).
    {
        Array<u8> bmp;
        bmp.resize(54 + 2 * 4, u8{0}); // Header (14) + InfoHeader (40) + 2 palette entries (8)
        bmp[0] = 'B';
        bmp[1] = 'M';
        bmp[14] = 40; // BITMAPINFOHEADER
        bmp[18] = 4;  // width = 4
        bmp[22] = 2;  // height = 2 (bottom-up)
        bmp[26] = 1;  // planes = 1
        bmp[28] = 8;  // bpp = 8
        bmp[30] = 1;  // compression = BI_RLE8
        bmp[46] = 2;  // clrUsed = 2
        // Palette entry 0: BGR = (10, 20, 30) -> RGB (30, 20, 10)
        bmp[54] = 10;
        bmp[55] = 20;
        bmp[56] = 30;
        // Palette entry 1: BGR = (200, 100, 50) -> RGB (50, 100, 200)
        bmp[58] = 200;
        bmp[59] = 100;
        bmp[60] = 50;

        const u32 data_off = keel::as<u32>(bmp.size());
        bmp[10] = keel::as<u8>(data_off);
        // Bottom row (r=1): run of 4 pixels of index 1, EOL (00 00)
        // Top row (r=0): absolute mode (00 04) [0, 1, 0, 1], EOB (00 01)
        const u8 rle_stream[] = {
            4, 1, 0, 0,             // row 1 (bottom)
            0, 4, 0, 1, 0, 1, 0, 1, // row 0 (top) + EOB
        };
        bmp.append(ArrayRef<u8>(rle_stream, sizeof(rle_stream)));
        const u32 file_sz = keel::as<u32>(bmp.size());
        keel::mem_copy(bmp.data() + 2, &file_sz, 4);

        auto dec = decode_bmp(bmp);
        TEST_CHECK(dec.is_ok() && dec->width == 4u && dec->height == 2u && dec->channels == 3u);
        if (dec) {
            // Top-left (0,0) is index 0 -> RGB(30, 20, 10); (0,1) is index 1 -> RGB(50, 100, 200)
            TEST_CHECK(dec->pixels[0] == 30u && dec->pixels[1] == 20u && dec->pixels[2] == 10u);
            TEST_CHECK(dec->pixels[3] == 50u && dec->pixels[4] == 100u && dec->pixels[5] == 200u);
            // Bottom-left (1,0) is index 1 -> RGB(50, 100, 200)
            TEST_CHECK(dec->pixels[12] == 50u && dec->pixels[13] == 100u && dec->pixels[14] == 200u);
        }
    }
}

// ============================================================================
// 4. TGA Tests
// ============================================================================

void test_tga() {
    for (u16 ch : {u16{1}, u16{3}, u16{4}}) {
        Image src = make_test_imagefile(11, 9, ch, SampleType::U8);
        auto enc = encode_tga(src);
        TEST_CHECK(enc.is_ok());
        if (!enc) continue;

        TEST_CHECK(sniff_image_format(*enc) == ImageFormat::Tga);
        auto info = peek_tga(*enc);
        TEST_CHECK(info.is_ok() && info->width == 11u && info->height == 9u && info->channels == ch);

        auto dec = decode_tga(*enc);
        TEST_CHECK(dec.is_ok() && dec->pixels == src.pixels);
    }

    // RLE TrueColor TGA (imageType = 10, 24-bit, top-left origin, 4x1).
    {
        Array<u8> tga(18, u8{0});
        tga[2] = 10;   // RLE TrueColor
        tga[12] = 4;   // width = 4
        tga[14] = 1;   // height = 1
        tga[16] = 24;  // 24 bpp
        tga[17] = 0x20; // top-left origin
        // Run packet of 3 pixels BGR=(1,2,3) -> 0x82, 1, 2, 3; Raw packet of 1 pixel BGR=(9,8,7) -> 0x00, 9, 8, 7
        const u8 pkt[] = {0x82u, 1u, 2u, 3u, 0x00u, 9u, 8u, 7u};
        tga.append(ArrayRef<u8>(pkt, sizeof(pkt)));

        auto dec = decode_tga(tga);
        TEST_CHECK(dec.is_ok() && dec->width == 4u && dec->height == 1u && dec->channels == 3u);
        if (dec) {
            TEST_CHECK(dec->pixels[0] == 3u && dec->pixels[1] == 2u && dec->pixels[2] == 1u);
            TEST_CHECK(dec->pixels[9] == 7u && dec->pixels[10] == 8u && dec->pixels[11] == 9u);
        }
    }

    // Colormapped TGA (imageType = 1, 8-bit indices into 24-bit BGR color map).
    {
        Array<u8> tga(18, u8{0});
        tga[1] = 1;    // colorMapType = 1
        tga[2] = 1;    // uncompressed color-mapped
        tga[5] = 2;    // cmap length = 2
        tga[7] = 24;   // cmap entry size = 24-bit
        tga[12] = 2;   // width = 2
        tga[14] = 1;   // height = 1
        tga[16] = 8;   // 8-bit index
        tga[17] = 0x20; // top-left
        const u8 cmap_and_idx[] = {
            30u, 20u, 10u,   // entry 0: BGR -> RGB(10, 20, 30)
            60u, 50u, 40u,   // entry 1: BGR -> RGB(40, 50, 60)
            1u,  0u,         // indices: [1, 0]
        };
        tga.append(ArrayRef<u8>(cmap_and_idx, sizeof(cmap_and_idx)));
        auto dec = decode_tga(tga);
        TEST_CHECK(dec.is_ok() && dec->channels == 3u);
        if (dec) {
            TEST_CHECK(dec->pixels[0] == 40u && dec->pixels[1] == 50u && dec->pixels[2] == 60u);
            TEST_CHECK(dec->pixels[3] == 10u && dec->pixels[4] == 20u && dec->pixels[5] == 30u);
        }
    }
}

// ============================================================================
// 5. PNM Tests (P1..P6)
// ============================================================================

void test_pnm() {
    // Binary PGM/PPM 8-bit and 16-bit round-trips.
    for (SampleType st : {SampleType::U8, SampleType::U16}) {
        for (u16 ch : {u16{1}, u16{3}}) {
            Image src = make_test_imagefile(15, 7, ch, st);
            auto enc = encode_pnm(src);
            TEST_CHECK(enc.is_ok());
            if (!enc) continue;

            TEST_CHECK(sniff_image_format(*enc) == ImageFormat::Pnm);
            auto info = peek_pnm(*enc);
            TEST_CHECK(info.is_ok() && info->width == 15u && info->height == 7u && info->channels == ch &&
                       info->sample_type == st);

            auto dec = decode_pnm(*enc);
            TEST_CHECK(dec.is_ok() && dec->pixels == src.pixels);
        }
    }

    // PBM (P4 binary) round-trip (width=11 exercises packed bit row padding).
    {
        Image bw;
        bw.width = 11;
        bw.height = 3;
        bw.channels = 1;
        bw.sample_type = SampleType::U8;
        bw.pixels = Array<u8>(33, u8{0});
        for (usize i = 0; i < 33; ++i) {
            bw.pixels[i] = ((i % 3u) == 0u) ? u8{255} : u8{0};
        }
        auto enc = encode_pnm(bw, PnmEncodeOptions{.subformat = PnmSubformat::Pbm});
        TEST_CHECK(enc.is_ok());
        if (enc) {
            auto dec = decode_pnm(*enc);
            TEST_CHECK(dec.is_ok() && dec->pixels == bw.pixels);
        }
    }

    // ASCII P1, P2 (with '#' comments), and P3.
    {
        const char* p1 = "P1\n# PBM comment\n3 2\n1 0 1\n0 1 0\n";
        auto d1 = decode_pnm(ArrayRef<u8>(reinterpret_cast<const u8*>(p1), StringRef(p1).size()));
        TEST_CHECK(d1.is_ok() && d1->width == 3u && d1->height == 2u);
        if (d1) {
            TEST_CHECK(d1->pixels[0] == 0u && d1->pixels[1] == 255u && d1->pixels[2] == 0u);
            TEST_CHECK(d1->pixels[3] == 255u && d1->pixels[4] == 0u && d1->pixels[5] == 255u);
        }

        const char* p2 = "P2\n# Comment 1\n2 # inline comment\n2\n10\n0 5\n10 2\n";
        auto d2 = decode_pnm(ArrayRef<u8>(reinterpret_cast<const u8*>(p2), StringRef(p2).size()));
        TEST_CHECK(d2.is_ok() && d2->width == 2u && d2->height == 2u);
        if (d2) {
            TEST_CHECK(d2->pixels[0] == 0u && d2->pixels[1] == 128u && d2->pixels[2] == 255u && d2->pixels[3] == 51u);
        }

        const char* p3 = "P3\n2 1\n255\n12 34 56  78 90 250\n";
        auto d3 = decode_pnm(ArrayRef<u8>(reinterpret_cast<const u8*>(p3), StringRef(p3).size()));
        TEST_CHECK(d3.is_ok() && d3->width == 2u && d3->height == 1u && d3->channels == 3u);
        if (d3) {
            TEST_CHECK(d3->pixels[0] == 12u && d3->pixels[2] == 56u && d3->pixels[3] == 78u && d3->pixels[5] == 250u);
        }
    }

    // Regression check: binary P5 whose first pixel byte is '#' (0x23) or ' ' (0x20) must NOT be eaten as whitespace!
    {
        const u8 p5_special[] = {'P', '5', '\n', '2', ' ', '1', '\n', '2', '5', '5', '\n', 0x20u, 0x23u};
        auto dec = decode_pnm(ArrayRef<u8>(p5_special, sizeof(p5_special)));
        TEST_CHECK(dec.is_ok() && dec->pixels.size() == 2u);
        if (dec) {
            TEST_CHECK(dec->pixels[0] == 0x20u && dec->pixels[1] == 0x23u);
        }
    }
}

// ============================================================================
// 6. GIF Tests (Sequential & 4-Pass Interlaced)
// ============================================================================

Array<u8> build_test_gif(u16 w, u16 h, bool interlaced, ArrayRef<u8> stream_indices) {
    Array<u8> gif;
    const u8 hdr[13] = {
        'G', 'I', 'F', '8', '9', 'a',
        keel::as<u8>(w & 0xFFu),
        keel::as<u8>((w >> 8) & 0xFFu),
        keel::as<u8>(h & 0xFFu),
        keel::as<u8>((h >> 8) & 0xFFu),
        0x81u, // GCT present, 2^(1+1) = 4 entries
        0u,
        0u,
    };
    gif.append(ArrayRef<u8>(hdr, 13));
    const u8 gct[12] = {
        0,   0,   0,   // 0: black
        255, 0,   0,   // 1: red
        0,   255, 0,   // 2: green
        0,   0,   255, // 3: blue
    };
    gif.append(ArrayRef<u8>(gct, 12));

    // Image Descriptor (0x2C)
    const u8 desc[10] = {
        0x2Cu, 0u, 0u, 0u, 0u,
        keel::as<u8>(w & 0xFFu),
        keel::as<u8>((w >> 8) & 0xFFu),
        keel::as<u8>(h & 0xFFu),
        keel::as<u8>((h >> 8) & 0xFFu),
        keel::as<u8>(interlaced ? 0x40u : 0x00u),
    };
    gif.append(ArrayRef<u8>(desc, 10));

    // LZW with minCodeSize = 2 -> ClearCode = 4, EoiCode = 5, initial codeSize = 3.
    // Emit ClearCode (4) before every literal pixel so codeSize stays 3 bits for arbitrary length!
    gif.push_back(2u); // minCodeSize = 2
    Array<u8> lzw_bytes;
    u32 bit_buf = 0;
    i32 bit_cnt = 0;
    auto put3 = [&](u32 code) {
        bit_buf |= (code & 7u) << bit_cnt;
        bit_cnt += 3;
        while (bit_cnt >= 8) {
            lzw_bytes.push_back(keel::as<u8>(bit_buf & 0xFFu));
            bit_buf >>= 8;
            bit_cnt -= 8;
        }
    };
    for (usize i = 0; i < stream_indices.size(); ++i) {
        put3(4u); // ClearCode resets nextCode=6, codeSize=3
        put3(stream_indices[i] & 3u);
    }
    put3(5u); // EOI
    if (bit_cnt > 0) {
        lzw_bytes.push_back(keel::as<u8>(bit_buf & 0xFFu));
    }

    usize pos = 0;
    while (pos < lzw_bytes.size()) {
        const usize chunk = (lzw_bytes.size() - pos > 255u) ? 255u : (lzw_bytes.size() - pos);
        gif.push_back(keel::as<u8>(chunk));
        gif.append(lzw_bytes.slice(pos, chunk));
        pos += chunk;
    }
    gif.push_back(0u);    // Block terminator
    gif.push_back(0x3Bu); // GIF Trailer
    return gif;
}

void test_gif() {
    // Sequential 4x3 GIF
    {
        u8 idx[12]{};
        for (u8 i = 0; i < 12; ++i) idx[i] = keel::as<u8>(i & 3u);
        Array<u8> gif = build_test_gif(4, 3, false, ArrayRef<u8>(idx, 12));

        TEST_CHECK(sniff_image_format(gif) == ImageFormat::Gif);
        auto info = peek_gif(gif);
        TEST_CHECK(info.is_ok() && info->width == 4u && info->height == 3u && info->has_palette);

        auto dec = decode_gif(gif);
        TEST_CHECK(dec.is_ok());
        if (dec) {
            TEST_CHECK(dec->channels == 1u && dec->palette_bits == 8u && dec->palette_entry_count() == 4u);
            TEST_CHECK(dec->pixels == ArrayRef<u8>(idx, 12));

            auto rgb = decode_gif(gif, ImageDecodeOptions{.expand_indexed = true});
            TEST_CHECK(rgb.is_ok() && rgb->channels == 3u);
            if (rgb) {
                // Pixel 1 has index 1 -> Red (255, 0, 0)
                TEST_CHECK(rgb->pixels[3] == 255u && rgb->pixels[4] == 0u && rgb->pixels[5] == 0u);
                // Pixel 2 has index 2 -> Green (0, 255, 0)
                TEST_CHECK(rgb->pixels[6] == 0u && rgb->pixels[7] == 255u && rgb->pixels[8] == 0u);
            }
        }
    }

    // 4-Pass Interlaced 2x9 GIF (rows 0..8 exercise all 4 GIF interlace passes: 0,8 | 4 | 2,6 | 1,3,5,7).
    {
        const u32 W = 2, H = 9;
        const u32 interlace_row_order[9] = {0, 8, 4, 2, 6, 1, 3, 5, 7};
        u8 stream[W * H]{};
        for (u32 s = 0; s < 9; ++s) {
            const u32 r = interlace_row_order[s];
            stream[s * 2u + 0] = keel::as<u8>(r & 3u);
            stream[s * 2u + 1] = keel::as<u8>((r + 1u) & 3u);
        }
        Array<u8> gif = build_test_gif(W, H, true, ArrayRef<u8>(stream, sizeof(stream)));
        auto dec = decode_gif(gif);
        TEST_CHECK(dec.is_ok() && dec->width == W && dec->height == H);
        if (dec) {
            for (u32 r = 0; r < H; ++r) {
                TEST_CHECK(dec->pixels[r * 2u + 0] == keel::as<u8>(r & 3u));
                TEST_CHECK(dec->pixels[r * 2u + 1] == keel::as<u8>((r + 1u) & 3u));
            }
        }
    }
}

// ============================================================================
// 7. TIFF Fixture & Comprehensive Codec Tests
// ============================================================================

Array<u8> load_fixture(const char* name) {
    String path = keel::format("{}/{}", KEEL_IMAGEFILE_FIXTURES_DIR, name);
    auto r = fs_read_file(path);
    TEST_CHECK(r.is_ok());
    return r.is_ok() ? keel::move(*r) : Array<u8>{};
}

void test_tiff_fixtures() {
    // 1. Gray8 baseline + BigTIFF + all compression variants
    Array<u8> g8_bytes = load_fixture("gray8.tif");
    auto g8 = decode_tiff(g8_bytes);
    TEST_CHECK(g8.is_ok());
    if (g8) {
        TEST_CHECK(g8->width == 4u && g8->height == 4u && g8->channels == 1u && g8->sample_type == SampleType::U8);
        TEST_CHECK(g8->pixels[0 * 4 + 0] == 1u);
        TEST_CHECK(g8->pixels[1 * 4 + 0] == 2u);
        TEST_CHECK(g8->pixels[0 * 4 + 1] == 5u);
        TEST_CHECK(g8->pixels[3 * 4 + 3] == 16u);

        Array<u8> big_g8_bytes = load_fixture("bigtiff_gray8.tif");
        auto big_g8_info = peek_tiff(big_g8_bytes);
        TEST_CHECK(big_g8_info.is_ok() && big_g8_info->width == 4u && big_g8_info->height == 4u &&
                   big_g8_info->channels == 1u);
        auto big_g8 = decode_tiff(big_g8_bytes);
        TEST_CHECK(big_g8.is_ok() && big_g8->pixels == g8->pixels);
    }

    Array<u8> g8_none_bytes = load_fixture("gray8_none.tif");
    auto g8_ref = decode_tiff(g8_none_bytes);
    TEST_CHECK(g8_ref.is_ok());
    if (g8_ref) {
        for (const char* name : {"gray8_packbits.tif", "gray8_lzw.tif", "gray8_deflate.tif"}) {
            Array<u8> fb = load_fixture(name);
            auto info = peek_tiff(fb);
            TEST_CHECK(info.is_ok() && info->width == g8_ref->width && info->height == g8_ref->height &&
                       info->channels == 1u);
            auto dec = decode_tiff(fb);
            TEST_CHECK(dec.is_ok() && dec->pixels == g8_ref->pixels);
        }
    }

    // 2. RGB8 baseline + BigTIFF + all compression variants
    Array<u8> rgb8_bytes = load_fixture("rgb8.tif");
    auto rgb8 = decode_tiff(rgb8_bytes);
    TEST_CHECK(rgb8.is_ok());
    if (rgb8) {
        TEST_CHECK(rgb8->width == 4u && rgb8->height == 4u && rgb8->channels == 3u &&
                   rgb8->sample_type == SampleType::U8);
        TEST_CHECK(rgb8->pixels[0] == 0u && rgb8->pixels[1] == 16u && rgb8->pixels[2] == 32u);
        TEST_CHECK(rgb8->pixels[15 * 3 + 0] == 15u && rgb8->pixels[15 * 3 + 1] == 31u &&
                   rgb8->pixels[15 * 3 + 2] == 47u);

        Array<u8> big_rgb8_bytes = load_fixture("bigtiff_rgb8.tif");
        auto big_rgb8_info = peek_tiff(big_rgb8_bytes);
        TEST_CHECK(big_rgb8_info.is_ok() && big_rgb8_info->width == 4u && big_rgb8_info->height == 4u &&
                   big_rgb8_info->channels == 3u);
        auto big_rgb8 = decode_tiff(big_rgb8_bytes);
        TEST_CHECK(big_rgb8.is_ok() && big_rgb8->pixels == rgb8->pixels);
    }

    Array<u8> rgb8_none_bytes = load_fixture("rgb8_none.tif");
    auto rgb8_ref = decode_tiff(rgb8_none_bytes);
    TEST_CHECK(rgb8_ref.is_ok());
    if (rgb8_ref) {
        for (const char* name : {"rgb8_packbits.tif", "rgb8_lzw.tif", "rgb8_deflate.tif"}) {
            Array<u8> fb = load_fixture(name);
            auto info = peek_tiff(fb);
            TEST_CHECK(info.is_ok() && info->width == rgb8_ref->width && info->height == rgb8_ref->height &&
                       info->channels == 3u);
            auto dec = decode_tiff(fb);
            TEST_CHECK(dec.is_ok() && dec->pixels == rgb8_ref->pixels);
        }
    }

    // 3. Gray16 baseline + all compression variants
    Array<u8> g16_bytes = load_fixture("gray16.tif");
    auto g16 = decode_tiff(g16_bytes);
    TEST_CHECK(g16.is_ok());
    if (g16) {
        TEST_CHECK(g16->width == 4u && g16->height == 4u && g16->channels == 1u && g16->sample_type == SampleType::U16);
        u16 p00 = 0, p33 = 0;
        keel::mem_copy(&p00, g16->pixels.data() + 0, 2);
        keel::mem_copy(&p33, g16->pixels.data() + 15 * 2, 2);
        TEST_CHECK(p00 == 1000u && p33 == 1015u);
    }

    Array<u8> g16_none_bytes = load_fixture("gray16_none.tif");
    auto g16_ref = decode_tiff(g16_none_bytes);
    TEST_CHECK(g16_ref.is_ok() && g16_ref->sample_type == SampleType::U16);
    if (g16_ref) {
        for (const char* name : {"gray16_packbits.tif", "gray16_lzw.tif", "gray16_deflate.tif"}) {
            Array<u8> fb = load_fixture(name);
            auto info = peek_tiff(fb);
            TEST_CHECK(info.is_ok() && info->bits_per_sample == 16u && info->sample_type == SampleType::U16);
            auto dec = decode_tiff(fb);
            TEST_CHECK(dec.is_ok() && dec->pixels == g16_ref->pixels);
        }
    }

    // 4. Multi-page TIFF (0-based pages 0, 1, 2; page 3 -> OutOfRange)
    {
        Array<u8> mp = load_fixture("multipage_gray8.tif");
        auto n_pages = tiff_page_count(mp);
        TEST_CHECK(n_pages.is_ok() && *n_pages == 3u);
        auto info = peek_tiff(mp);
        TEST_CHECK(info.is_ok() && info->page_count == 3u);

        auto p0 = decode_tiff(mp, ImageDecodeOptions{.page = 0});
        auto p1 = decode_tiff(mp, ImageDecodeOptions{.page = 1});
        auto p2 = decode_tiff(mp, ImageDecodeOptions{.page = 2});
        auto p3 = decode_tiff(mp, ImageDecodeOptions{.page = 3});
        TEST_CHECK(p0.is_ok() && p0->pixels[0] == 1u && p0->pixels[15] == 16u);
        TEST_CHECK(p1.is_ok() && p1->pixels[0] == 100u && p1->pixels[15] == 115u);
        TEST_CHECK(p2.is_ok() && p2->pixels[0] == 200u && p2->pixels[15] == 215u);
        TEST_CHECK(p3.is_err() && p3.error().code == ErrorCode::OutOfRange);
    }

    // 5. Palette-indexed TIFF (Photometric == 3, 16-bit ColorMap)
    {
        Array<u8> pal_tif = load_fixture("palette_indexed.tif");
        auto info = peek_tiff(pal_tif);
        TEST_CHECK(info.is_ok() && info->has_palette && info->channels == 1u);

        auto dec = decode_tiff(pal_tif);
        TEST_CHECK(dec.is_ok());
        if (dec) {
            TEST_CHECK(dec->channels == 1u && dec->sample_type == SampleType::U8);
            TEST_CHECK(dec->has_palette() && dec->palette_bits == 16u && dec->palette_entry_count() == 256u);
            // Entry 1 = Red (65535, 0, 0); Entry 2 = Green; Entry 3 = Blue; Entry 4 = White
            TEST_CHECK(dec->palette[1 * 3 + 0] == 65535u && dec->palette[1 * 3 + 1] == 0u);
            TEST_CHECK(dec->palette[2 * 3 + 1] == 65535u);
            TEST_CHECK(dec->palette[3 * 3 + 2] == 65535u);
            TEST_CHECK(dec->palette[4 * 3 + 0] == 65535u && dec->palette[4 * 3 + 2] == 65535u);

            auto exp = expand_palette(*dec);
            TEST_CHECK(exp.is_ok() && exp->channels == 3u && exp->sample_type == SampleType::U16);
            auto exp2 = decode_tiff(pal_tif, ImageDecodeOptions{.expand_indexed = true});
            TEST_CHECK(exp2.is_ok() && exp2->pixels == exp->pixels);
        }
    }
}

void test_tiff_roundtrips() {
    const SampleType all_types[8] = {
        SampleType::U8, SampleType::U16, SampleType::U32, SampleType::I8,
        SampleType::I16, SampleType::I32, SampleType::F32, SampleType::F64,
    };
    const TiffCompression all_comps[4] = {
        TiffCompression::None,
        TiffCompression::PackBits,
        TiffCompression::Lzw,
        TiffCompression::Deflate,
    };

    // Every SampleType x channels (1, 3, 4) x compression (None, PackBits, Lzw, Deflate) in Classic & BigTIFF.
    for (SampleType st : all_types) {
        for (u16 ch : {u16{1}, u16{3}, u16{4}}) {
            Image src = make_test_imagefile(9, 7, ch, st);
            for (TiffCompression comp : all_comps) {
                for (bool big : {false, true}) {
                    auto enc = encode_tiff(src, TiffEncodeOptions{.compression = comp, .bigtiff = big});
                    TEST_CHECK(enc.is_ok());
                    if (!enc) continue;

                    TEST_CHECK((*enc)[2] == (big ? 43u : 42u));
                    auto dec = decode_tiff(*enc);
                    TEST_CHECK(dec.is_ok());
                    if (dec) {
                        TEST_CHECK(dec->width == 9u && dec->height == 7u && dec->channels == ch);
                        TEST_CHECK(dec->sample_type == st);
                        TEST_CHECK(dec->pixels == src.pixels);
                    }
                }
            }
        }
    }

    // Large 128x128x3 LZW round-trip crossing the 4096-entry ClearCode table reset.
    {
        Image big_img = make_test_imagefile(128, 128, 3, SampleType::U8);
        auto enc = encode_tiff(big_img, TiffEncodeOptions{.compression = TiffCompression::Lzw});
        TEST_CHECK(enc.is_ok());
        if (enc) {
            auto dec = decode_tiff(*enc);
            TEST_CHECK(dec.is_ok() && dec->pixels == big_img.pixels);
        }
    }

    // Multi-page append: Page 0 Classic -> Page 1 Classic -> Page 2 upgraded to BigTIFF!
    {
        Image p0 = make_test_imagefile(6, 5, 1, SampleType::U8);
        Image p1 = make_test_imagefile(8, 4, 3, SampleType::U16);
        Image p2 = make_test_imagefile(5, 7, 4, SampleType::F32);

        auto t0 = encode_tiff(p0, TiffEncodeOptions{.compression = TiffCompression::None});
        TEST_CHECK(t0.is_ok() && (*t0)[2] == 42u);

        auto t1 = encode_tiff(p1, *t0, TiffEncodeOptions{.compression = TiffCompression::Lzw});
        TEST_CHECK(t1.is_ok() && (*t1)[2] == 42u);
        auto cnt2 = tiff_page_count(*t1);
        TEST_CHECK(cnt2.is_ok() && *cnt2 == 2u);

        // Append page 2 with bigtiff=true -> upgrades existing 2 Classic pages to BigTIFF seamlessly!
        auto t2 = encode_tiff(p2, *t1, TiffEncodeOptions{.compression = TiffCompression::Deflate, .bigtiff = true});
        TEST_CHECK(t2.is_ok() && (*t2)[2] == 43u);
        auto cnt3 = tiff_page_count(*t2);
        TEST_CHECK(cnt3.is_ok() && *cnt3 == 3u);

        auto d0 = decode_tiff(*t2, ImageDecodeOptions{.page = 0});
        auto d1 = decode_tiff(*t2, ImageDecodeOptions{.page = 1});
        auto d2 = decode_tiff(*t2, ImageDecodeOptions{.page = 2});
        TEST_CHECK(d0.is_ok() && d0->pixels == p0.pixels);
        TEST_CHECK(d1.is_ok() && d1->pixels == p1.pixels && d1->sample_type == SampleType::U16);
        TEST_CHECK(d2.is_ok() && d2->pixels == p2.pixels && d2->sample_type == SampleType::F32);
    }

    // Synthetic Big-Endian ("MM") TIFF with Photometric=0 (WhiteIsZero) 16-bit grayscale.
    {
        // Header (8): 'M','M', 0,42, 0,0,0,16 (IFD at offset 16)
        // Pixels at offset 8 (4 bytes = 2x1 U16 BE): [0x0000, 0xFFF5] -> inverted WhiteIsZero: [65535, 10]
        const u8 mm_tiff[] = {
            'M',  'M',  0x00, 0x2A, 0x00, 0x00, 0x00, 0x10, // Header
            0x00, 0x00, 0xFF, 0xF5, 0x00, 0x00, 0x00, 0x00, // Pixel strip (4B) + 4B pad
            0x00, 0x07,                                     // 7 IFD entries
            0x01, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, // 256 Width = 2
            0x01, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, // 257 Height = 1
            0x01, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x10, 0x00, 0x00, // 258 BitsPerSample = 16
            0x01, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, // 259 Compression = 1
            0x01, 0x06, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, // 262 Photometric = 0 (WhiteIsZero)
            0x01, 0x11, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, // 273 StripOffsets = 8
            0x01, 0x17, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04, // 279 StripByteCounts = 4
            0x00, 0x00, 0x00, 0x00,                                                 // next IFD = 0
        };
        auto dec = decode_tiff(ArrayRef<u8>(mm_tiff, sizeof(mm_tiff)));
        TEST_CHECK(dec.is_ok() && dec->sample_type == SampleType::U16);
        if (dec) {
            u16 v0 = 0, v1 = 0;
            keel::mem_copy(&v0, dec->pixels.data() + 0, 2);
            keel::mem_copy(&v1, dec->pixels.data() + 2, 2);
            TEST_CHECK(v0 == 65535u && v1 == 10u);
        }
    }

    // Synthetic Tiled + PlanarConfiguration=2 RGB TIFF (3x2 image in 2x2 tiles -> 2x1 tiles per plane = 6 tiles).
    {
        Array<u8> tiled;
        auto push16 = [&](u16 v) {
            tiled.push_back(keel::as<u8>(v & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 8) & 0xFFu));
        };
        auto push32 = [&](u32 v) {
            tiled.push_back(keel::as<u8>(v & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 8) & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 16) & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 24) & 0xFFu));
        };

        // Header: II, 42, IFD offset patched later
        tiled.push_back('I');
        tiled.push_back('I');
        push16(42u);
        push32(0u);

        // 6 tiles (each 2x2 = 4 bytes), starting at offset 8:
        // Plane 0 (R): tile(0,0) = [10, 11, 20, 21], tile(1,0) = [12, 99, 22, 99] (col 2 clipped at W=3)
        // Plane 1 (G): tile(0,0) = [30, 31, 40, 41], tile(1,0) = [32, 99, 42, 99]
        // Plane 2 (B): tile(0,0) = [50, 51, 60, 61], tile(1,0) = [52, 99, 62, 99]
        const u8 tile_payload[24] = {
            10, 11, 20, 21, 12, 99, 22, 99, // R
            30, 31, 40, 41, 32, 99, 42, 99, // G
            50, 51, 60, 61, 52, 99, 62, 99, // B
        };
        const u32 tiles_base = keel::as<u32>(tiled.size()); // 8
        tiled.append(ArrayRef<u8>(tile_payload, 24));

        const u32 bps_off = keel::as<u32>(tiled.size());
        push16(8u);
        push16(8u);
        push16(8u);

        const u32 toff_arr = keel::as<u32>(tiled.size());
        for (u32 i = 0; i < 6u; ++i) push32(tiles_base + i * 4u);

        const u32 tcnt_arr = keel::as<u32>(tiled.size());
        for (u32 i = 0; i < 6u; ++i) push32(4u);

        const u32 ifd_off = keel::as<u32>(tiled.size());
        keel::mem_copy(tiled.data() + 4, &ifd_off, 4);

        auto add_entry = [&](u16 tag, u16 type, u32 cnt, u32 val) {
            push16(tag);
            push16(type);
            push32(cnt);
            push32(val);
        };
        push16(11u);
        add_entry(256, 4, 1, 3);        // Width = 3
        add_entry(257, 4, 1, 2);        // Height = 2
        add_entry(258, 3, 3, bps_off);  // BitsPerSample = [8,8,8]
        add_entry(259, 3, 1, 1);        // Compression = None
        add_entry(262, 3, 1, 2);        // Photometric = RGB
        add_entry(277, 3, 1, 3);        // SamplesPerPixel = 3
        add_entry(284, 3, 1, 2);        // PlanarConfiguration = 2 (Planar)
        add_entry(322, 4, 1, 2);        // TileWidth = 2
        add_entry(323, 4, 1, 2);        // TileLength = 2
        add_entry(324, 4, 6, toff_arr); // TileOffsets
        add_entry(325, 4, 6, tcnt_arr); // TileByteCounts
        push32(0u);

        auto dec = decode_tiff(tiled);
        TEST_CHECK(dec.is_ok() && dec->width == 3u && dec->height == 2u && dec->channels == 3u);
        if (dec) {
            const u8 expected[18] = {
                10, 30, 50, 11, 31, 51, 12, 32, 52, // row 0
                20, 40, 60, 21, 41, 61, 22, 42, 62, // row 1
            };
            TEST_CHECK(dec->pixels == ArrayRef<u8>(expected, 18));
        }
    }
}

// ============================================================================
// 8. File I/O, Sniffing, Robustness & Custom Arena Allocator Routing
// ============================================================================

void test_file_io_and_robustness() {
    // Unified write_image / peek_image_file / read_image round-trips
    Image rgb = make_test_imagefile(12, 8, 3, SampleType::U8);
    const char* exts[] = {"png", "bmp", "tga", "ppm", "tif", "jpg"};
    const ImageFormat expected_fmts[] = {
        ImageFormat::Png, ImageFormat::Bmp,  ImageFormat::Tga,
        ImageFormat::Pnm, ImageFormat::Tiff, ImageFormat::Jpeg,
    };

    auto tmp_dir_res = fs_temp_dir();
    TEST_CHECK(tmp_dir_res.is_ok());
    const StringRef tmp_dir = tmp_dir_res.is_ok() ? StringRef(*tmp_dir_res) : StringRef(".");

    for (usize i = 0; i < 6; ++i) {
        String fname = keel::format("keel_img_fmt_test_{}.{}", i, exts[i]);
        String tmp_path = path_join(tmp_dir, fname);
        StringRef sp = tmp_path;

        auto wr = write_image(sp, rgb);
        TEST_CHECK(wr.is_ok());

        auto pf = peek_image_file(sp);
        TEST_CHECK(pf.is_ok() && pf->format == expected_fmts[i] && pf->width == 12u && pf->height == 8u);

        auto rd = read_image(sp);
        TEST_CHECK(rd.is_ok() && rd->width == 12u && rd->height == 8u && rd->channels == 3u);
        if (rd && expected_fmts[i] != ImageFormat::Jpeg) {
            TEST_CHECK(rd->pixels == rgb.pixels);
        }

        keel::discard(fs_remove(sp));
    }

    // Empty / garbage / truncated / corrupted inputs
    ArrayRef<u8> empty{};
    TEST_CHECK(sniff_image_format(empty) == ImageFormat::Unknown);
    TEST_CHECK(decode_image(empty).error().code == ErrorCode::EndOfFile);
    TEST_CHECK(peek_image(empty).error().code == ErrorCode::EndOfFile);

    const u8 garbage[32] = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4};
    TEST_CHECK(decode_image(ArrayRef<u8>(garbage, sizeof(garbage))).error().code == ErrorCode::InvalidData);

    // Corrupted PNG chunk CRC must fail with InvalidData
    auto valid_png = encode_png(rgb);
    TEST_CHECK(valid_png.is_ok());
    if (valid_png) {
        Array<u8> bad_crc = valid_png->clone();
        bad_crc[bad_crc.size() - 15u] ^= 0xFFu; // Flip byte inside IDAT payload/CRC
        TEST_CHECK(decode_png(bad_crc).is_err());

        // Truncated PNG -> EndOfFile
        TEST_CHECK(decode_png(valid_png->slice(0, 14)).error().code == ErrorCode::EndOfFile);
        TEST_CHECK(decode_png(valid_png->slice(0, valid_png->size() - 6u)).error().code == ErrorCode::EndOfFile);

        // Dimension & byte caps -> OutOfRange
        TEST_CHECK(decode_png(*valid_png, ImageDecodeOptions{.max_width = 8}).error().code == ErrorCode::OutOfRange);
        TEST_CHECK(decode_png(*valid_png, ImageDecodeOptions{.max_height = 4}).error().code == ErrorCode::OutOfRange);
        TEST_CHECK(decode_png(*valid_png, ImageDecodeOptions{.max_pixels = 50}).error().code == ErrorCode::OutOfRange);
        TEST_CHECK(decode_png(*valid_png, ImageDecodeOptions{.max_bytes = 100}).error().code == ErrorCode::OutOfRange);
    }

    // Cyclic TIFF IFD pointer protection -> InvalidData (no infinite loop!)
    {
        const u8 cyclic_tiff[24] = {
            'I', 'I', 42, 0, 8, 0, 0, 0, // first IFD = 8
            0,   0,                      // 0 entries
            8,   0,   0,  0,             // next IFD = 8 (self-cycle!)
        };
        TEST_CHECK(tiff_page_count(ArrayRef<u8>(cyclic_tiff, sizeof(cyclic_tiff))).error().code ==
                   ErrorCode::InvalidData);
        TEST_CHECK(decode_tiff(ArrayRef<u8>(cyclic_tiff, sizeof(cyclic_tiff)), ImageDecodeOptions{.page = 5})
                       .error()
                       .code == ErrorCode::InvalidData);
    }

    // Invalid ImageView & unsupported encode combinations
    TEST_CHECK(encode_png(ImageView{}).error().code == ErrorCode::InvalidArgument);
    TEST_CHECK(encode_image(rgb, ImageFormat::Gif).error().code == ErrorCode::NotSupported);
    TEST_CHECK(encode_image(rgb, ImageFormat::Unknown).error().code == ErrorCode::InvalidArgument);
    Image rgba16 = make_test_imagefile(4, 4, 4, SampleType::U16);
    TEST_CHECK(encode_jpeg(rgba16).error().code == ErrorCode::NotSupported);
    TEST_CHECK(encode_bmp(rgba16).error().code == ErrorCode::NotSupported);
    TEST_CHECK(encode_tga(rgba16).error().code == ErrorCode::NotSupported);

        // Custom Arena allocator routing (also verifies conflict-free get_scratch when caller passes Arena::allocator()!)
    {
        Arena arena(4 * 1024 * 1024);
        Allocator* a = arena.allocator();
        const usize used0 = arena.used();

        auto png_b = encode_png(rgb, {}, a);
        TEST_CHECK(png_b.is_ok() && png_b->allocator() == a);
        TEST_CHECK(arena.used() > used0);

        auto png_d = decode_png(*png_b, {}, a);
        TEST_CHECK(png_d.is_ok() && png_d->pixels.allocator() == a && png_d->pixels == rgb.pixels);

        auto tif_b = encode_tiff(rgb, TiffEncodeOptions{.compression = TiffCompression::Lzw}, a);
        TEST_CHECK(tif_b.is_ok() && tif_b->allocator() == a);
        auto tif_d = decode_tiff(*tif_b, {}, a);
        TEST_CHECK(tif_d.is_ok() && tif_d->pixels.allocator() == a && tif_d->pixels == rgb.pixels);

        auto jpg_b = encode_jpeg(rgb, JpegEncodeOptions{.quality = 90}, a);
        TEST_CHECK(jpg_b.is_ok() && jpg_b->allocator() == a);
        auto jpg_d = decode_jpeg(*jpg_b, {}, a);
        TEST_CHECK(jpg_d.is_ok() && jpg_d->pixels.allocator() == a);

        // MutImageView & ByteReader streaming peek/read & ImageWriteOptions
        Image mut_img = rgb.clone(a);
        MutImageView mv = mut_img.mut_view();
        TEST_CHECK(!mv.empty() && mv.effective_row_stride() == mut_img.row_stride_bytes());
        mv.pixels[0] = 42u;
        TEST_CHECK(mut_img.pixels[0] == 42u);
        ImageView cv = mv;
        TEST_CHECK(cv.pixels[0] == 42u);

        struct NonContigReader final : ByteReader {
            ByteRef src{};
            mutable usize total_read = 0u;
            [[nodiscard]] u64 size() const noexcept override { return as<u64>(src.size()); }
            [[nodiscard]] Result<usize> read_at(u64 offset, MutArrayRef<u8> buf) const noexcept override {
                if (buf.empty() || offset >= as<u64>(src.size())) return usize{0};
                const usize off = as<usize>(offset);
                const usize avail = src.size() - off;
                const usize n = (buf.size() < avail) ? buf.size() : avail;
                mem_copy(buf.data(), src.data() + off, n);
                total_read += n;
                return n;
            }
        };

        Image big_img = make_test_imagefile(256, 256, 3, SampleType::U8);
        auto big_png = encode_image(big_img, ImageFormat::Png,
                                    ImageWriteOptions{.png_compression_level = 0}, a);
        TEST_CHECK(big_png.is_ok() && big_png->size() > 100000u);
        if (big_png) {
            NonContigReader rdr;
            rdr.src = *big_png;
            auto pk = peek_image(rdr, ImageFormat::Unknown, a);
            TEST_CHECK(pk.is_ok() && pk->format == ImageFormat::Png && pk->width == 256u && pk->height == 256u);
            TEST_CHECK(rdr.total_read <= 65536u); // Prefix-only read!

            auto rd = read_image(rdr, {}, a);
            TEST_CHECK(rd.is_ok() && rd->pixels == big_img.pixels);
        }

        String opts_tif = path_join(tmp_dir, "keel_img_write_opts.tif");
        Error w_err = write_image(opts_tif, mut_img,
                                  ImageWriteOptions{.tiff_compression = TiffCompression::Deflate}, a);
        TEST_CHECK(w_err.is_ok());
        auto r_tif = read_image(opts_tif, {}, a);
        TEST_CHECK(r_tif.is_ok() && r_tif->pixels == mut_img.pixels);
        keel::discard(fs_remove(opts_tif));
    }
}

void test_hardening_regressions() {
    // 1. Packed P1 ASCII PBM without spaces between '0'/'1' bits.
    {
        const char* p1 = "P1\n# packed bits\n4 2\n1010\n0101\n";
        auto d = decode_pnm(ArrayRef<u8>(reinterpret_cast<const u8*>(p1), StringRef(p1).size()));
        TEST_CHECK(d.is_ok() && d->width == 4u && d->height == 2u && d->channels == 1u);
        if (d) {
            const u8 exp[8] = {0, 255, 0, 255, 255, 0, 255, 0};
            TEST_CHECK(d->pixels == ArrayRef<u8>(exp, 8));
        }
    }

    // 2. BI_BITFIELDS 16-bit RGB565 BMP (R=0xF800, G=0x07E0, B=0x001F).
    {
        Array<u8> bmp(70, u8{0}); // 14 + 40 + 12 (masks) + 4 (1 padded row of 2px = 4B)
        bmp[0] = 'B';
        bmp[1] = 'M';
        const u32 fsz = 70u;
        const u32 off = 66u;
        keel::mem_copy(bmp.data() + 2, &fsz, 4);
        keel::mem_copy(bmp.data() + 10, &off, 4);
        bmp[14] = 40u;
        bmp[18] = 2u;  // width = 2
        bmp[22] = 1u;  // height = 1
        bmp[26] = 1u;  // planes = 1
        bmp[28] = 16u; // 16 bpp
        bmp[30] = 3u;  // BI_BITFIELDS
        const u32 mr = 0x0000F800u;
        const u32 mg = 0x000007E0u;
        const u32 mb = 0x0000001Fu;
        keel::mem_copy(bmp.data() + 54, &mr, 4);
        keel::mem_copy(bmp.data() + 58, &mg, 4);
        keel::mem_copy(bmp.data() + 62, &mb, 4);
        // Pixel 0: pure green (0x07E0) -> RGB(0, 255, 0); Pixel 1: pure red (0xF800) -> RGB(255, 0, 0)
        const u16 px0 = 0x07E0u;
        const u16 px1 = 0xF800u;
        keel::mem_copy(bmp.data() + 66, &px0, 2);
        keel::mem_copy(bmp.data() + 68, &px1, 2);

        auto d = decode_bmp(bmp);
        TEST_CHECK(d.is_ok() && d->width == 2u && d->height == 1u && d->channels == 3u);
        if (d) {
            TEST_CHECK(d->pixels[0] == 0u && d->pixels[1] == 255u && d->pixels[2] == 0u);
            TEST_CHECK(d->pixels[3] == 255u && d->pixels[4] == 0u && d->pixels[5] == 0u);
        }
    }

    // 3. Tiled TIFF with Horizontal Predictor (Predictor = 2) resets at every tile boundary!
    {
        Array<u8> tiled;
        auto push16 = [&](u16 v) {
            tiled.push_back(keel::as<u8>(v & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 8) & 0xFFu));
        };
        auto push32 = [&](u32 v) {
            tiled.push_back(keel::as<u8>(v & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 8) & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 16) & 0xFFu));
            tiled.push_back(keel::as<u8>((v >> 24) & 0xFFu));
        };
        tiled.push_back('I');
        tiled.push_back('I');
        push16(42u);
        push32(0u);

        // 4x2 Gray8 image split into two 2x2 tiles with horizontal differencing:
        // Desired row 0: [10, 15 | 20, 25] -> tile0 diffs: [10, 5], tile1 diffs: [20, 5]
        // Desired row 1: [30, 40 | 50, 65] -> tile0 diffs: [30, 10], tile1 diffs: [50, 15]
        const u8 tile_data[8] = {10, 5, 30, 10, 20, 5, 50, 15};
        const u32 base = keel::as<u32>(tiled.size());
        tiled.append(ArrayRef<u8>(tile_data, 8));
        const u32 toff = keel::as<u32>(tiled.size());
        push32(base);
        push32(base + 4u);
        const u32 tcnt = keel::as<u32>(tiled.size());
        push32(4u);
        push32(4u);
        const u32 ifd = keel::as<u32>(tiled.size());
        keel::mem_copy(tiled.data() + 4, &ifd, 4);

        auto add_entry = [&](u16 tag, u16 type, u32 cnt, u32 val) {
            push16(tag);
            push16(type);
            push32(cnt);
            push32(val);
        };
        push16(11u);
        add_entry(256, 4, 1, 4);
        add_entry(257, 4, 1, 2);
        add_entry(258, 3, 1, 8);
        add_entry(259, 3, 1, 1);
        add_entry(262, 3, 1, 1);
        add_entry(277, 3, 1, 1);
        add_entry(317, 3, 1, 2); // Horizontal Predictor
        add_entry(322, 4, 1, 2);
        add_entry(323, 4, 1, 2);
        add_entry(324, 4, 2, toff);
        add_entry(325, 4, 2, tcnt);
        push32(0u);

        auto d = decode_tiff(tiled);
        TEST_CHECK(d.is_ok() && d->width == 4u && d->height == 2u);
        if (d) {
            const u8 exp[8] = {10, 15, 20, 25, 30, 40, 50, 65};
            TEST_CHECK(d->pixels == ArrayRef<u8>(exp, 8));
        }
    }

    // 4. Malformed grayscale TGA with pixel_depth=24 must be rejected (no heap buffer overflow!).
    {
        Array<u8> bad_tga(18 + 12, u8{0});
        bad_tga[2] = 3u;   // Grayscale
        bad_tga[12] = 2u;  // width = 2
        bad_tga[14] = 2u;  // height = 2
        bad_tga[16] = 24u; // Invalid for grayscale
        auto d = decode_tga(bad_tga);
        TEST_CHECK(d.is_err() && d.error().code == ErrorCode::InvalidData);
    }
}

// ============================================================================
// CLI Mode Helpers for Reference & Adversarial Differential Testing
// ============================================================================

const char* format_name(ImageFormat f) noexcept {
    switch (f) {
        case ImageFormat::Png: return "png";
        case ImageFormat::Jpeg: return "jpeg";
        case ImageFormat::Tiff: return "tiff";
        case ImageFormat::Bmp: return "bmp";
        case ImageFormat::Tga: return "tga";
        case ImageFormat::Pnm: return "pnm";
        case ImageFormat::Gif: return "gif";
        case ImageFormat::Webp: return "webp";
        case ImageFormat::Unknown: return "unknown";
    }
    return "unknown";
}

void test_spec_completeness() {
    // 1. PNG tRNS chunk (grayscale 8-bit & 16-bit, RGB 8-bit, indexed PLTE+tRNS, invalid tRNS rejection)
    {
        auto inject_trns_before_idat = [](ArrayRef<u8> png, const u8* payload, usize plen) -> Array<u8> {
            Array<u8> out;
            // Locate IDAT chunk offset (after 8-byte signature + IHDR [+ PLTE])
            usize pos = 8u;
            while (pos + 12u <= png.size()) {
                const u32 clen = (keel::as<u32>(png[pos]) << 24) | (keel::as<u32>(png[pos + 1u]) << 16) |
                                 (keel::as<u32>(png[pos + 2u]) << 8) | keel::as<u32>(png[pos + 3u]);
                if (png[pos + 4u] == 'I' && png[pos + 5u] == 'D' && png[pos + 6u] == 'A' && png[pos + 7u] == 'T') {
                    break;
                }
                pos += 12u + keel::as<usize>(clen);
            }
            out.append(ArrayRef<u8>(png.data(), pos));
            // Write tRNS chunk
            const u32 p32 = keel::as<u32>(plen);
            out.push_back(keel::as<u8>((p32 >> 24) & 0xFFu));
            out.push_back(keel::as<u8>((p32 >> 16) & 0xFFu));
            out.push_back(keel::as<u8>((p32 >> 8) & 0xFFu));
            out.push_back(keel::as<u8>(p32 & 0xFFu));
            const usize tpos = out.size();
            out.push_back('t');
            out.push_back('R');
            out.push_back('N');
            out.push_back('S');
            if (plen > 0) out.append(ArrayRef<u8>(payload, plen));
            const u32 crc = keel::compress::crc32(out.slice(tpos, 4u + plen));
            out.push_back(keel::as<u8>((crc >> 24) & 0xFFu));
            out.push_back(keel::as<u8>((crc >> 16) & 0xFFu));
            out.push_back(keel::as<u8>((crc >> 8) & 0xFFu));
            out.push_back(keel::as<u8>(crc & 0xFFu));
            out.append(ArrayRef<u8>(png.data() + pos, png.size() - pos));
            return out;
        };

        // 1a. Grayscale 8-bit + tRNS key=42 -> 2-ch GA
        const u8 g8[4] = {10u, 42u, 200u, 42u};
        auto base_g8 = encode_png(ImageView{2, 2, 1, SampleType::U8, 0, ArrayRef<u8>(g8, 4)});
        TEST_CHECK(base_g8.is_ok());
        if (base_g8) {
            const u8 trns[2] = {0u, 42u};
            Array<u8> png_trns = inject_trns_before_idat(*base_g8, trns, 2u);
            auto info = peek_png(png_trns);
            TEST_CHECK(info.is_ok() && info->channels == 2u);
            auto dec = decode_png(png_trns);
            TEST_CHECK(dec.is_ok() && dec->channels == 2u && dec->sample_type == SampleType::U8);
            if (dec) {
                TEST_CHECK(dec->pixels[0] == 10u && dec->pixels[1] == 255u);
                TEST_CHECK(dec->pixels[2] == 42u && dec->pixels[3] == 0u);
                TEST_CHECK(dec->pixels[4] == 200u && dec->pixels[5] == 255u);
                TEST_CHECK(dec->pixels[6] == 42u && dec->pixels[7] == 0u);
            }
            // Wrong tRNS length for grayscale (3 bytes) must fail
            const u8 bad_trns[3] = {0u, 42u, 0u};
            Array<u8> bad_png = inject_trns_before_idat(*base_g8, bad_trns, 3u);
            TEST_CHECK(decode_png(bad_png).is_err());
        }

        // 1b. Grayscale 16-bit + tRNS key=0x1234 -> 2-ch U16 GA
        const u16 g16[2] = {0x1234u, 0xABCDu};
        auto base_g16 =
            encode_png(ImageView{2, 1, 1, SampleType::U16, 0, ArrayRef<u8>(reinterpret_cast<const u8*>(g16), 4)});
        TEST_CHECK(base_g16.is_ok());
        if (base_g16) {
            const u8 trns16[2] = {0x12u, 0x34u};
            Array<u8> png_trns = inject_trns_before_idat(*base_g16, trns16, 2u);
            auto dec = decode_png(png_trns);
            TEST_CHECK(dec.is_ok() && dec->channels == 2u && dec->sample_type == SampleType::U16);
            if (dec) {
                const u16* out16 = reinterpret_cast<const u16*>(dec->pixels.data());
                TEST_CHECK(out16[0] == 0x1234u && out16[1] == 0u);
                TEST_CHECK(out16[2] == 0xABCDu && out16[3] == 65535u);
            }
        }

        // 1c. RGB 8-bit + tRNS key=(10,20,30) -> 4-ch RGBA
        const u8 rgb8[6] = {10u, 20u, 30u, 10u, 20u, 31u};
        auto base_rgb = encode_png(ImageView{2, 1, 3, SampleType::U8, 0, ArrayRef<u8>(rgb8, 6)});
        TEST_CHECK(base_rgb.is_ok());
        if (base_rgb) {
            const u8 trns_rgb[6] = {0u, 10u, 0u, 20u, 0u, 30u};
            Array<u8> png_trns = inject_trns_before_idat(*base_rgb, trns_rgb, 6u);
            auto info = peek_png(png_trns);
            TEST_CHECK(info.is_ok() && info->channels == 4u);
            auto dec = decode_png(png_trns);
            TEST_CHECK(dec.is_ok() && dec->channels == 4u);
            if (dec) {
                TEST_CHECK(dec->pixels[0] == 10u && dec->pixels[1] == 20u && dec->pixels[2] == 30u &&
                           dec->pixels[3] == 0u);
                TEST_CHECK(dec->pixels[4] == 10u && dec->pixels[5] == 20u && dec->pixels[6] == 31u &&
                           dec->pixels[7] == 255u);
            }
        }

        // 1d. Indexed PLTE + tRNS -> 4-ch RGBA when expand_indexed=true
        const u8 idx[3] = {0u, 1u, 2u};
        const u16 pal[9] = {255u, 0u, 0u, 0u, 255u, 0u, 0u, 0u, 255u};
        auto base_pal = encode_png(ImageView{3, 1, 1, SampleType::U8, 0, ArrayRef<u8>(idx, 3)},
                                   PngEncodeOptions{.palette = ArrayRef<u16>(pal, 9)});
        TEST_CHECK(base_pal.is_ok());
        if (base_pal) {
            const u8 trns_pal[2] = {0u, 128u}; // index 2 defaults to 255
            Array<u8> png_trns = inject_trns_before_idat(*base_pal, trns_pal, 2u);
            auto dec = decode_png(png_trns, ImageDecodeOptions{.expand_indexed = true});
            TEST_CHECK(dec.is_ok() && dec->channels == 4u);
            if (dec) {
                TEST_CHECK(dec->pixels[0] == 255u && dec->pixels[3] == 0u);
                TEST_CHECK(dec->pixels[5] == 255u && dec->pixels[7] == 128u);
                TEST_CHECK(dec->pixels[10] == 255u && dec->pixels[11] == 255u);
            }
        }

        // 1e. tRNS on RGBA (color_type=6) must be rejected per PNG spec
        const u8 rgba8[4] = {1u, 2u, 3u, 4u};
        auto base_rgba = encode_png(ImageView{1, 1, 4, SampleType::U8, 0, ArrayRef<u8>(rgba8, 4)});
        if (base_rgba) {
            const u8 trns1[1] = {0u};
            Array<u8> bad = inject_trns_before_idat(*base_rgba, trns1, 1u);
            TEST_CHECK(decode_png(bad).is_err());
        }
    }

    // 2. BMP BI_RLE4 (compression == 2, bit_count == 4): encoded runs, odd/even absolute runs, EOL, delta, EOB
    {
        Array<u8> rle;
        // Bottom row (y=0 in BMP -> row 1 in top-down output): encoded run 4 of (hi=1, lo=2) -> [1,2,1,2], absolute 3 -> [3,4,5] + pad? byte_count=2 (even -> NO pad), EOL
        rle.push_back(4u); rle.push_back(0x12u); // 4 pixels: 1,2,1,2
        rle.push_back(0u); rle.push_back(3u);    // absolute 3 pixels -> 2 bytes (even, no pad)
        rle.push_back(0x34u); rle.push_back(0x50u);
        rle.push_back(0u); rle.push_back(0u);    // EOL
        // Top row (y=1 in BMP -> row 0 in output): delta (+1, +0), absolute 5 pixels -> 3 bytes (odd -> +1 pad byte!), encoded 1 of (6,0), EOB
        rle.push_back(0u); rle.push_back(2u); rle.push_back(1u); rle.push_back(0u); // delta dx=1, dy=0 -> x=0 stays 0
        rle.push_back(0u); rle.push_back(5u); // absolute 5 pixels: 1,2,3,4,5 (3 bytes + 1 pad)
        rle.push_back(0x12u); rle.push_back(0x34u); rle.push_back(0x50u); rle.push_back(0x00u);
        rle.push_back(1u); rle.push_back(0x60u); // 1 pixel: 6
        rle.push_back(0u); rle.push_back(1u);    // EOB

        const u32 pal_entries = 16u;
        const u32 off_bits = 14u + 40u + pal_entries * 4u;
        const u32 file_size = off_bits + keel::as<u32>(rle.size());
        Array<u8> bmp;
        auto push16 = [&](u16 v) { bmp.push_back(keel::as<u8>(v & 0xFFu)); bmp.push_back(keel::as<u8>((v >> 8) & 0xFFu)); };
        auto push32 = [&](u32 v) {
            bmp.push_back(keel::as<u8>(v & 0xFFu));
            bmp.push_back(keel::as<u8>((v >> 8) & 0xFFu));
            bmp.push_back(keel::as<u8>((v >> 16) & 0xFFu));
            bmp.push_back(keel::as<u8>((v >> 24) & 0xFFu));
        };
        bmp.push_back('B'); bmp.push_back('M');
        push32(file_size); push16(0u); push16(0u); push32(off_bits);
        push32(40u); push32(7u); push32(2u); push16(1u); push16(4u);
        push32(2u); // BI_RLE4
        push32(keel::as<u32>(rle.size())); push32(2835u); push32(2835u); push32(pal_entries); push32(0u);
        for (u32 i = 0; i < pal_entries; ++i) {
            bmp.push_back(keel::as<u8>(i * 10u));       // B
            bmp.push_back(keel::as<u8>(i * 15u));       // G
            bmp.push_back(keel::as<u8>(i * 17u));       // R
            bmp.push_back(0u);
        }
        bmp.append(rle);

        auto dec = decode_bmp(bmp);
        TEST_CHECK(dec.is_ok() && dec->width == 7u && dec->height == 2u && dec->channels == 3u);
        if (dec) {
            const u8 exp_row0[7] = {0u, 1u, 2u, 3u, 4u, 5u, 6u};
            const u8 exp_row1[7] = {1u, 2u, 1u, 2u, 3u, 4u, 5u};
            for (usize c = 0; c < 7u; ++c) {
                TEST_CHECK(dec->pixels[c * 3u + 0u] == keel::as<u8>(exp_row0[c] * 17u));
                TEST_CHECK(dec->pixels[(7u + c) * 3u + 0u] == keel::as<u8>(exp_row1[c] * 17u));
            }
        }
    }

    // 3. TIFF Predictor == 3 (Floating-Point Predictor) for F32 & F64
    {
        auto build_fp_pred3_tiff = [](u32 w, u32 h, u16 spp, u16 bps, const u8* host_bytes) -> Array<u8> {
            const usize num_s = keel::as<usize>(w) * keel::as<usize>(spp);
            const usize row_bytes = num_s * keel::as<usize>(bps);
            Array<u8> encoded_rows;
            encoded_rows.reserve(keel::as<usize>(h) * row_bytes);
            Array<u8> plane_row(row_bytes, u8{0});
            for (u32 r = 0; r < h; ++r) {
                const u8* srow = host_bytes + keel::as<usize>(r) * row_bytes;
                // Little-endian host -> MSB-first byte planes
                for (usize s = 0; s < num_s; ++s) {
                    for (usize b = 0; b < bps; ++b) {
                        plane_row[b * num_s + s] = srow[s * bps + (bps - 1u - b)];
                    }
                }
                // Horizontal differencing with stride spp
                for (usize i = row_bytes; i-- > spp;) {
                    plane_row[i] = keel::as<u8>(plane_row[i] - plane_row[i - spp]);
                }
                encoded_rows.append(plane_row);
            }
            Array<u8> comp = keel::compress::zlib_compress(encoded_rows, 6);
            Array<u8> out;
            auto push16 = [&](u16 v) { out.push_back(keel::as<u8>(v & 0xFFu)); out.push_back(keel::as<u8>((v >> 8) & 0xFFu)); };
            auto push32 = [&](u32 v) {
                out.push_back(keel::as<u8>(v & 0xFFu));
                out.push_back(keel::as<u8>((v >> 8) & 0xFFu));
                out.push_back(keel::as<u8>((v >> 16) & 0xFFu));
                out.push_back(keel::as<u8>((v >> 24) & 0xFFu));
            };
            out.push_back('I'); out.push_back('I'); push16(42u); push32(8u);
            const u16 num_tags = 11u;
            const u32 bps_off = 8u + 2u + keel::as<u32>(num_tags) * 12u + 4u;
            const u32 extra_bps_bytes = (spp > 2u) ? (keel::as<u32>(spp) * 2u) : 0u;
            const u32 strip_off = bps_off + extra_bps_bytes;
            push16(num_tags);
            auto tag = [&](u16 id, u16 ty, u32 cnt, u32 val) { push16(id); push16(ty); push32(cnt); push32(val); };
            tag(256u, 4u, 1u, w);
            tag(257u, 4u, 1u, h);
            if (spp == 1u) {
                tag(258u, 3u, 1u, keel::as<u32>(bps) * 8u);
            } else {
                tag(258u, 3u, spp, bps_off);
            }
            tag(259u, 3u, 1u, 8u); // Deflate
            tag(262u, 3u, 1u, (spp == 3u) ? 2u : 1u);
            tag(273u, 4u, 1u, strip_off);
            tag(277u, 3u, 1u, spp);
            tag(278u, 4u, 1u, h);
            tag(279u, 4u, 1u, keel::as<u32>(comp.size()));
            tag(317u, 3u, 1u, 3u); // Predictor == 3
            tag(339u, 3u, 1u, 3u); // SampleFormat == IEEEFP
            push32(0u);
            if (spp > 2u) {
                for (u16 s = 0; s < spp; ++s) push16(keel::as<u16>(bps * 8u));
            }
            out.append(comp);
            return out;
        };

        const f32 f32_src[12] = {1.25f, -3.5f, 0.0f, 42.125f, -0.0625f, 100.5f,
                                 3.14159f, -2.71828f, 1e-4f, -1e4f, 65536.0f, -0.5f};
        Array<u8> tif32 = build_fp_pred3_tiff(2u, 2u, 3u, 4u, reinterpret_cast<const u8*>(f32_src));
        auto dec32 = decode_tiff(tif32);
        TEST_CHECK(dec32.is_ok() && dec32->sample_type == SampleType::F32 && dec32->channels == 3u);
        if (dec32) {
            const f32* got = reinterpret_cast<const f32*>(dec32->pixels.data());
            for (usize i = 0; i < 12u; ++i) {
                TEST_CHECK(got[i] == f32_src[i]);
            }
        }

        const f64 f64_src[6] = {1.234567890123, -987654.3210987, 0.0, 1e-100, -1e100, 3.141592653589793};
        Array<u8> tif64 = build_fp_pred3_tiff(3u, 2u, 1u, 8u, reinterpret_cast<const u8*>(f64_src));
        auto dec64 = decode_tiff(tif64);
        TEST_CHECK(dec64.is_ok() && dec64->sample_type == SampleType::F64 && dec64->channels == 1u);
        if (dec64) {
            const f64* got = reinterpret_cast<const f64*>(dec64->pixels.data());
            for (usize i = 0; i < 6u; ++i) {
                TEST_CHECK(got[i] == f64_src[i]);
            }
        }
    }

    // 4. Multi-frame GIF with GCE transparency & disposal methods (1=keep, 2=bg, 3=prev)
    {
        // Build a 3-frame 2x2 animated GIF89a:
        // Palette: 0=(0,0,0), 1=(255,0,0), 2=(0,255,0), 3=(0,0,255)
        // Frame 0 (full 2x2, disposal=1 keep): [1,1; 1,1] (solid red)
        // Frame 1 (1x1 at (1,0), disposal=2 restore-bg, trans=0): [2] (green at (1,0)) -> after frame 1, (1,0) becomes transparent!
        // Frame 2 (1x1 at (0,1), disposal=1, trans=0): [3] (blue at (0,1)) -> (0,0)=red, (1,0)=transparent(0,0,0,0), (0,1)=blue, (1,1)=red!
        Array<u8> gif;
        gif.append(ArrayRef<u8>(reinterpret_cast<const u8*>("GIF89a"), 6));
        gif.push_back(2u); gif.push_back(0u); // canvas_w = 2
        gif.push_back(2u); gif.push_back(0u); // canvas_h = 2
        gif.push_back(0x91u);                 // GCT flag, 4 colors
        gif.push_back(0u); gif.push_back(0u);
        const u8 gct[12] = {0u, 0u, 0u, 255u, 0u, 0u, 0u, 255u, 0u, 0u, 0u, 255u};
        gif.append(ArrayRef<u8>(gct, 12));

        auto append_frame = [&](u16 l, u16 t, u16 w, u16 h, u8 disposal, bool has_trans, u8 trans_idx,
                                ArrayRef<u8> px) {
            // GCE
            gif.push_back(0x21u); gif.push_back(0xF9u); gif.push_back(4u);
            gif.push_back(keel::as<u8>((disposal << 2) | (has_trans ? 1u : 0u)));
            gif.push_back(0u); gif.push_back(0u);
            gif.push_back(trans_idx);
            gif.push_back(0u);
            // Image descriptor
            gif.push_back(0x2Cu);
            gif.push_back(keel::as<u8>(l & 0xFFu)); gif.push_back(keel::as<u8>((l >> 8) & 0xFFu));
            gif.push_back(keel::as<u8>(t & 0xFFu)); gif.push_back(keel::as<u8>((t >> 8) & 0xFFu));
            gif.push_back(keel::as<u8>(w & 0xFFu)); gif.push_back(keel::as<u8>((w >> 8) & 0xFFu));
            gif.push_back(keel::as<u8>(h & 0xFFu)); gif.push_back(keel::as<u8>((h >> 8) & 0xFFu));
            gif.push_back(0u);
            // Uncompressed LZW (min_code_size=2, 3-bit codes: Clear=4, px..., End=5)
            gif.push_back(2u);
            Array<u8> lzw_bytes;
            u32 bit_buf = 0;
            i32 bit_cnt = 0;
            auto push_code = [&](u32 code) {
                bit_buf |= (code << bit_cnt);
                bit_cnt += 3;
                while (bit_cnt >= 8) {
                    lzw_bytes.push_back(keel::as<u8>(bit_buf & 0xFFu));
                    bit_buf >>= 8;
                    bit_cnt -= 8;
                }
            };
            push_code(4u);
            for (usize i = 0; i < px.size(); ++i) {
                push_code(px[i]);
                push_code(4u); // reset keeps code_size at 3
            }
            push_code(5u);
            if (bit_cnt > 0) lzw_bytes.push_back(keel::as<u8>(bit_buf & 0xFFu));
            gif.push_back(keel::as<u8>(lzw_bytes.size()));
            gif.append(lzw_bytes);
            gif.push_back(0u);
        };

        const u8 f0[4] = {1u, 1u, 1u, 1u};
        const u8 f1[1] = {2u};
        const u8 f2[1] = {3u};
        append_frame(0u, 0u, 2u, 2u, 1u, false, 0u, ArrayRef<u8>(f0, 4));
        append_frame(1u, 0u, 1u, 1u, 2u, true, 0u, ArrayRef<u8>(f1, 1));
        append_frame(0u, 1u, 1u, 1u, 1u, true, 0u, ArrayRef<u8>(f2, 1));
        gif.push_back(0x3Bu);

        auto info = peek_gif(gif);
        TEST_CHECK(info.is_ok() && info->page_count == 3u && info->width == 2u && info->height == 2u);

        auto d1 = decode_gif(gif, ImageDecodeOptions{.page = 1u});
        TEST_CHECK(d1.is_ok() && d1->channels == 4u);
        if (d1) {
            // (0,0)=red, (1,0)=green, (0,1)=red, (1,1)=red
            TEST_CHECK(d1->pixels[0] == 255u && d1->pixels[3] == 255u);
            TEST_CHECK(d1->pixels[5] == 255u && d1->pixels[7] == 255u);
        }
        auto d2 = decode_gif(gif, ImageDecodeOptions{.page = 2u});
        TEST_CHECK(d2.is_ok() && d2->channels == 4u);
        if (d2) {
            // (0,0)=red, (1,0)=cleared to transparent(0,0,0,0), (0,1)=blue, (1,1)=red
            TEST_CHECK(d2->pixels[0] == 255u && d2->pixels[3] == 255u);
            TEST_CHECK(d2->pixels[4] == 0u && d2->pixels[5] == 0u && d2->pixels[6] == 0u && d2->pixels[7] == 0u);
            TEST_CHECK(d2->pixels[10] == 255u && d2->pixels[11] == 255u);
            TEST_CHECK(d2->pixels[12] == 255u && d2->pixels[15] == 255u);
        }
        TEST_CHECK(decode_gif(gif, ImageDecodeOptions{.page = 3u}).is_err());
    }

    // 5. K-04: convert_to_rgba8 across all 8 SampleTypes, 1..5 channels, padded row_stride_bytes, and decode_image_rgba8 zero-copy
    {
        // 1-ch U8 with custom row_stride_bytes (width=2, height=2, stride=4)
        const u8 g8_pad[8] = {10u, 200u, 99u, 99u, 30u, 40u, 88u, 88u};
        auto c_g8 = convert_to_rgba8(ImageView{2u, 2u, 1u, SampleType::U8, 4u, ArrayRef<u8>(g8_pad, 8)});
        TEST_CHECK(c_g8.is_ok() && c_g8->width == 2u && c_g8->height == 2u && c_g8->channels == 4u);
        if (c_g8) {
            const u8 exp[16] = {10u, 10u, 10u, 255u, 200u, 200u, 200u, 255u,
                                30u, 30u, 30u, 255u, 40u,  40u,  40u,  255u};
            TEST_CHECK(c_g8->pixels == ArrayRef<u8>(exp, 16));
        }

        // 2-ch U16 (gray + alpha)
        const u16 ga16[4] = {0u, 65535u, 65535u, 32768u};
        auto c_ga16 = convert_to_rgba8(
            ImageView{2u, 1u, 2u, SampleType::U16, 0u, ArrayRef<u8>(reinterpret_cast<const u8*>(ga16), sizeof(ga16))});
        TEST_CHECK(c_ga16.is_ok());
        if (c_ga16) {
            TEST_CHECK(c_ga16->pixels[0] == 0u && c_ga16->pixels[3] == 255u);
            TEST_CHECK(c_ga16->pixels[4] == 255u && c_ga16->pixels[7] == 128u);
        }

        // 3-ch U32, 1-ch I8, 1-ch I16, 1-ch I32, 3-ch F32, 4-ch F64, 5-ch U8
        const u32 rgb32[3] = {0u, 2147483648u, 4294967295u};
        auto c_u32 = convert_to_rgba8(
            ImageView{1u, 1u, 3u, SampleType::U32, 0u, ArrayRef<u8>(reinterpret_cast<const u8*>(rgb32), sizeof(rgb32))});
        TEST_CHECK(c_u32.is_ok() && c_u32->pixels[0] == 0u && c_u32->pixels[1] == 128u &&
                   c_u32->pixels[2] == 255u && c_u32->pixels[3] == 255u);

        const i8 s_i8[2] = {i8{-128}, i8{127}};
        auto c_i8 = convert_to_rgba8(
            ImageView{2u, 1u, 1u, SampleType::I8, 0u, ArrayRef<u8>(reinterpret_cast<const u8*>(s_i8), sizeof(s_i8))});
        TEST_CHECK(c_i8.is_ok() && c_i8->pixels[0] == 0u && c_i8->pixels[4] == 255u);

        const i16 s_i16[2] = {i16{-32768}, i16{32767}};
        auto c_i16 = convert_to_rgba8(ImageView{2u, 1u, 1u, SampleType::I16, 0u,
                                                ArrayRef<u8>(reinterpret_cast<const u8*>(s_i16), sizeof(s_i16))});
        TEST_CHECK(c_i16.is_ok() && c_i16->pixels[0] == 0u && c_i16->pixels[4] == 255u);

        const i32 s_i32[2] = {Limits<i32>::kMin, Limits<i32>::kMax};
        auto c_i32 = convert_to_rgba8(ImageView{2u, 1u, 1u, SampleType::I32, 0u,
                                                ArrayRef<u8>(reinterpret_cast<const u8*>(s_i32), sizeof(s_i32))});
        TEST_CHECK(c_i32.is_ok() && c_i32->pixels[0] == 0u && c_i32->pixels[4] == 255u);

        const f32 s_f32[3] = {-0.5f, 0.5f, 1.5f};
        auto c_f32 = convert_to_rgba8(ImageView{1u, 1u, 3u, SampleType::F32, 0u,
                                                ArrayRef<u8>(reinterpret_cast<const u8*>(s_f32), sizeof(s_f32))});
        TEST_CHECK(c_f32.is_ok() && c_f32->pixels[0] == 0u && c_f32->pixels[1] == 128u &&
                   c_f32->pixels[2] == 255u && c_f32->pixels[3] == 255u);

        const f64 s_f64[4] = {0.0, 0.25, 1.0, 0.5};
        auto c_f64 = convert_to_rgba8(ImageView{1u, 1u, 4u, SampleType::F64, 0u,
                                                ArrayRef<u8>(reinterpret_cast<const u8*>(s_f64), sizeof(s_f64))});
        TEST_CHECK(c_f64.is_ok() && c_f64->pixels[0] == 0u && c_f64->pixels[1] == 64u &&
                   c_f64->pixels[2] == 255u && c_f64->pixels[3] == 128u);

        const u8 ch5[5] = {11u, 22u, 33u, 44u, 99u};
        auto c_ch5 = convert_to_rgba8(ImageView{1u, 1u, 5u, SampleType::U8, 0u, ArrayRef<u8>(ch5, 5)});
        TEST_CHECK(c_ch5.is_ok() && c_ch5->pixels[0] == 11u && c_ch5->pixels[1] == 22u &&
                   c_ch5->pixels[2] == 33u && c_ch5->pixels[3] == 44u);

        // Zero-copy decode_image_rgba8 on RGBA8 PNG + indexed PNG expansion
        const u8 rgba_src[8] = {10u, 20u, 30u, 40u, 50u, 60u, 70u, 80u};
        auto enc_rgba = encode_png(ImageView{2u, 1u, 4u, SampleType::U8, 0u, ArrayRef<u8>(rgba_src, 8)});
        TEST_CHECK(enc_rgba.is_ok());
        if (enc_rgba) {
            usize alloc_count = 0;
            Allocator ca{
                .alloc = [](void* ctx, usize sz, usize al) noexcept -> void* {
                    ++(*static_cast<usize*>(ctx));
                    return default_allocator()->try_alloc_bytes(sz, al);
                },
                .realloc = [](void* ctx, void* p, usize osz, usize nsz, usize al) noexcept -> void* {
                    ++(*static_cast<usize*>(ctx));
                    return default_allocator()->try_realloc_bytes(p, osz, nsz, al);
                },
                .free = [](void*, void* p, usize sz, usize al) noexcept {
                    default_allocator()->free_bytes(p, sz, al);
                },
                .ctx = &alloc_count,
            };
            auto dec_rgba = decode_image_rgba8(*enc_rgba, {}, &ca);
            TEST_CHECK(dec_rgba.is_ok() && dec_rgba->channels == 4u &&
                       dec_rgba->pixels == ArrayRef<u8>(rgba_src, 8));
            // Only the single output pixel buffer allocation on `ca` (no extra conversion copy!)
            TEST_CHECK(alloc_count == 1u);
        }

        const u8 idx_src[2] = {0u, 1u};
        const u16 pal_src[6] = {12u, 34u, 56u, 78u, 90u, 123u};
        auto enc_idx = encode_png(ImageView{2u, 1u, 1u, SampleType::U8, 0u, ArrayRef<u8>(idx_src, 2)},
                                  PngEncodeOptions{.palette = ArrayRef<u16>(pal_src, 6)});
        TEST_CHECK(enc_idx.is_ok());
        if (enc_idx) {
            auto dec_idx = decode_image_rgba8(*enc_idx);
            TEST_CHECK(dec_idx.is_ok() && dec_idx->channels == 4u);
            if (dec_idx) {
                const u8 exp_idx[8] = {12u, 34u, 56u, 255u, 78u, 90u, 123u, 255u};
                TEST_CHECK(dec_idx->pixels == ArrayRef<u8>(exp_idx, 8));
            }
        }
    }

    // 6. K-09: EXIF / TIFF Orientation (1..8) transforms, JPEG APP1 Exif ("II" & "MM"), and TIFF tag 274
    {
        // 3x2 1-channel image:
        // row 0: [1, 2, 3]
        // row 1: [4, 5, 6]
        Image base;
        base.width = 3u;
        base.height = 2u;
        base.channels = 1u;
        base.sample_type = SampleType::U8;
        const u8 px6[6] = {1u, 2u, 3u, 4u, 5u, 6u};
        base.pixels = Array<u8>(ArrayRef<u8>(px6, 6));

        auto o1 = apply_exif_orientation(base, 1u);
        auto o2 = apply_exif_orientation(base, 2u);
        auto o3 = apply_exif_orientation(base, 3u);
        auto o4 = apply_exif_orientation(base, 4u);
        auto o5 = apply_exif_orientation(base, 5u);
        auto o6 = apply_exif_orientation(base, 6u);
        auto o7 = apply_exif_orientation(base, 7u);
        auto o8 = apply_exif_orientation(base, 8u);
        TEST_CHECK(apply_exif_orientation(base, 0u).is_err());
        TEST_CHECK(apply_exif_orientation(base, 9u).is_err());

        const u8 e2[6] = {3u, 2u, 1u, 6u, 5u, 4u};
        const u8 e3[6] = {6u, 5u, 4u, 3u, 2u, 1u};
        const u8 e4[6] = {4u, 5u, 6u, 1u, 2u, 3u};
        const u8 e5[6] = {1u, 4u, 2u, 5u, 3u, 6u}; // 2x3
        const u8 e6[6] = {4u, 1u, 5u, 2u, 6u, 3u}; // 2x3 (90 CW)
        const u8 e7[6] = {6u, 3u, 5u, 2u, 4u, 1u}; // 2x3
        const u8 e8[6] = {3u, 6u, 2u, 5u, 1u, 4u}; // 2x3 (270 CW)
        TEST_CHECK(o1.is_ok() && o1->width == 3u && o1->height == 2u && o1->pixels == ArrayRef<u8>(px6, 6));
        TEST_CHECK(o2.is_ok() && o2->width == 3u && o2->height == 2u && o2->pixels == ArrayRef<u8>(e2, 6));
        TEST_CHECK(o3.is_ok() && o3->width == 3u && o3->height == 2u && o3->pixels == ArrayRef<u8>(e3, 6));
        TEST_CHECK(o4.is_ok() && o4->width == 3u && o4->height == 2u && o4->pixels == ArrayRef<u8>(e4, 6));
        TEST_CHECK(o5.is_ok() && o5->width == 2u && o5->height == 3u && o5->pixels == ArrayRef<u8>(e5, 6));
        TEST_CHECK(o6.is_ok() && o6->width == 2u && o6->height == 3u && o6->pixels == ArrayRef<u8>(e6, 6));
        TEST_CHECK(o7.is_ok() && o7->width == 2u && o7->height == 3u && o7->pixels == ArrayRef<u8>(e7, 6));
        TEST_CHECK(o8.is_ok() && o8->width == 2u && o8->height == 3u && o8->pixels == ArrayRef<u8>(e8, 6));

        // Inject APP1 Exif ("MM" big-endian, orientation=6) right after SOI in a JPEG
        Array<u8> gray_16x8(16u * 8u, u8{0});
        for (u32 r = 0; r < 8u; ++r) {
            for (u32 c = 0; c < 16u; ++c) {
                gray_16x8[r * 16u + c] = (c < 8u) ? u8{20} : u8{230};
            }
        }
        auto jpg_base = encode_jpeg(ImageView{16u, 8u, 1u, SampleType::U8, 0u, gray_16x8}, JpegEncodeOptions{.quality = 98});
        TEST_CHECK(jpg_base.is_ok());
        if (jpg_base) {
            // APP1 payload: "Exif\0\0" (6) + "MM\0\x2A\0\0\0\x08" (8) + count=1 (2) + entry(0x0112, 3, 1, 6) (12) + next=0 (4) = 32 bytes
            const u8 app1_seg[36] = {
                0xFFu, 0xE1u, 0x00u, 34u,
                'E', 'x', 'i', 'f', 0u, 0u,
                'M', 'M', 0u, 42u, 0u, 0u, 0u, 8u,
                0u, 1u,
                0x01u, 0x12u, 0x00u, 0x03u, 0x00u, 0x00u, 0x00u, 0x01u, 0x00u, 0x06u, 0x00u, 0x00u,
                0u, 0u, 0u, 0u
            };
            Array<u8> jpg_exif;
            jpg_exif.append(ArrayRef<u8>(jpg_base->data(), 2u));
            jpg_exif.append(ArrayRef<u8>(app1_seg, sizeof(app1_seg)));
            jpg_exif.append(ArrayRef<u8>(jpg_base->data() + 2u, jpg_base->size() - 2u));

            auto jinfo = peek_jpeg(jpg_exif);
            TEST_CHECK(jinfo.is_ok() && jinfo->width == 16u && jinfo->height == 8u && jinfo->exif_orientation == 6u);

            auto jraw = decode_jpeg(jpg_exif, ImageDecodeOptions{.apply_exif_orientation = false});
            TEST_CHECK(jraw.is_ok() && jraw->width == 16u && jraw->height == 8u);

            auto jrot = decode_image_rgba8(jpg_exif, ImageDecodeOptions{.apply_exif_orientation = true});
            TEST_CHECK(jrot.is_ok() && jrot->width == 8u && jrot->height == 16u && jrot->channels == 4u);
            if (jrot) {
                // Top rows (dr=0..7) came from sc=0..7 (value ~20); bottom rows (dr=8..15) came from sc=8..15 (value ~230)
                TEST_CHECK(jrot->pixels[0] < 50u);
                TEST_CHECK(jrot->pixels[(15u * 8u + 4u) * 4u] > 200u);
            }
        }
    }

    // 7. Native WebP (VP8L lossless roundtrip 1..4 ch, effort 0 & 4, odd dimensions, VP8X+EXIF, ANMF, PNG eXIf, zero-alloc in-place EXIF)
    {
        // 7a. Lossless WebP roundtrips across 1, 2, 3, 4 channels and effort 0 / 4
        const u32 dims[3][2] = {{1u, 1u}, {37u, 23u}, {129u, 65u}};
        for (usize di = 0; di < 3u; ++di) {
            const u32 w = dims[di][0];
            const u32 h = dims[di][1];
            const usize npix = keel::as<usize>(w) * keel::as<usize>(h);

            // 4-ch RGBA with repeating runs + gradients + semi-transparent alpha
            Array<u8> rgba(npix * 4u, u8{0});
            for (usize i = 0; i < npix; ++i) {
                if ((i % 11u) < 4u && i >= 4u) {
                    rgba[i * 4u + 0u] = rgba[(i - 1u) * 4u + 0u];
                    rgba[i * 4u + 1u] = rgba[(i - 1u) * 4u + 1u];
                    rgba[i * 4u + 2u] = rgba[(i - 1u) * 4u + 2u];
                    rgba[i * 4u + 3u] = rgba[(i - 1u) * 4u + 3u];
                } else {
                    rgba[i * 4u + 0u] = keel::as<u8>((i * 37u + 13u) & 0xFFu);
                    rgba[i * 4u + 1u] = keel::as<u8>((i * 73u + 51u) & 0xFFu);
                    rgba[i * 4u + 2u] = keel::as<u8>((i * 19u + 200u) & 0xFFu);
                    rgba[i * 4u + 3u] = keel::as<u8>((i % 3u == 0u) ? 128u : 255u);
                }
            }
            for (i32 eff : {0, 4}) {
                auto wp = encode_webp(ImageView{w, h, 4u, SampleType::U8, 0u, rgba}, WebpEncodeOptions{.effort = eff});
                TEST_CHECK(wp.is_ok());
                if (wp) {
                    TEST_CHECK(sniff_image_format(*wp) == ImageFormat::Webp);
                    TEST_CHECK(sniff_image_format(*wp) == ImageFormat::WebP);
                    auto info = peek_image(*wp);
                    TEST_CHECK(info.is_ok() && info->format == ImageFormat::Webp && info->width == w &&
                               info->height == h && info->channels == 4u && info->page_count == 1u);
                    auto dec = decode_image_rgba8(*wp);
                    TEST_CHECK(dec.is_ok() && dec->width == w && dec->height == h && dec->channels == 4u &&
                               dec->pixels == rgba);
                }
            }

            // 3-ch RGB opaque -> decodes as 3-ch RGB via decode_webp and 4-ch RGBA via decode_image_rgba8
            Array<u8> rgb(npix * 3u, u8{0});
            for (usize i = 0; i < npix * 3u; ++i) {
                rgb[i] = keel::as<u8>((i * 29u + 7u) & 0xFFu);
            }
            auto wp_rgb = encode_image(ImageView{w, h, 3u, SampleType::U8, 0u, rgb}, ImageFormat::Webp);
            TEST_CHECK(wp_rgb.is_ok());
            if (wp_rgb) {
                auto info = peek_webp(*wp_rgb);
                TEST_CHECK(info.is_ok() && info->channels == 3u);
                auto dec3 = decode_webp(*wp_rgb);
                TEST_CHECK(dec3.is_ok() && dec3->channels == 3u && dec3->pixels == rgb);
            }
        }

        // 7b. PNG eXIf chunk (little-endian "II" TIFF payload, orientation = 8 -> 270 CW)
        Array<u8> png_px(6u * 4u * 3u, u8{0});
        for (u32 r = 0; r < 4u; ++r) {
            for (u32 c = 0; c < 6u; ++c) {
                const usize idx = (keel::as<usize>(r) * 6u + keel::as<usize>(c)) * 3u;
                png_px[idx + 0u] = keel::as<u8>(r * 40u + c);
                png_px[idx + 1u] = keel::as<u8>(100u + c);
                png_px[idx + 2u] = keel::as<u8>(200u + r);
            }
        }
        auto base_png = encode_png(ImageView{6u, 4u, 3u, SampleType::U8, 0u, png_px});
        TEST_CHECK(base_png.is_ok());
        if (base_png) {
            // Raw TIFF payload for PNG eXIf: "II\x2A\0\x08\0\0\0" + count=1 + tag(0x0112, SHORT=3, 1, 8) + next=0 = 26 bytes
            const u8 exif_ii[26] = {
                'I', 'I', 42u, 0u, 8u, 0u, 0u, 0u,
                1u, 0u,
                0x12u, 0x01u, 0x03u, 0x00u, 1u, 0u, 0u, 0u, 8u, 0u, 0u, 0u,
                0u, 0u, 0u, 0u
            };
            // Insert eXIf chunk right after 8-byte sig + 25-byte IHDR chunk (offset 33)
            Array<u8> png_exif;
            png_exif.append(ArrayRef<u8>(base_png->data(), 33u));
            png_exif.push_back(0u); png_exif.push_back(0u); png_exif.push_back(0u); png_exif.push_back(26u);
            const usize cpos = png_exif.size();
            png_exif.push_back('e'); png_exif.push_back('X'); png_exif.push_back('I'); png_exif.push_back('f');
            png_exif.append(ArrayRef<u8>(exif_ii, 26u));
            const u32 crc = keel::compress::crc32(png_exif.slice(cpos, 30u));
            png_exif.push_back(keel::as<u8>((crc >> 24) & 0xFFu));
            png_exif.push_back(keel::as<u8>((crc >> 16) & 0xFFu));
            png_exif.push_back(keel::as<u8>((crc >> 8) & 0xFFu));
            png_exif.push_back(keel::as<u8>(crc & 0xFFu));
            png_exif.append(ArrayRef<u8>(base_png->data() + 33u, base_png->size() - 33u));

            auto pinfo = peek_png(png_exif);
            TEST_CHECK(pinfo.is_ok() && pinfo->exif_orientation == 8u);
            auto prot = decode_png(png_exif, ImageDecodeOptions{.apply_exif_orientation = true});
            auto exp8 = apply_exif_orientation(
                *decode_png(png_exif, ImageDecodeOptions{.apply_exif_orientation = false}), 8u);
            TEST_CHECK(prot.is_ok() && exp8.is_ok() && prot->width == 4u && prot->height == 6u &&
                       prot->pixels == exp8->pixels);

            // Zero extra pixel allocation check for orientation 3 (180 deg in-place) on PNG eXIf!
            Array<u8> png_exif3(png_exif.as_ref());
            png_exif3[33u + 8u + 18u] = 3u; // change orientation 8 -> 3 and recompute CRC
            const u32 crc3 = keel::compress::crc32(png_exif3.slice(37u, 30u));
            png_exif3[67u] = keel::as<u8>((crc3 >> 24) & 0xFFu);
            png_exif3[68u] = keel::as<u8>((crc3 >> 16) & 0xFFu);
            png_exif3[69u] = keel::as<u8>((crc3 >> 8) & 0xFFu);
            png_exif3[70u] = keel::as<u8>(crc3 & 0xFFu);

            usize allocs_o3 = 0;
            Allocator count_alloc{
                .alloc = [](void* ctx, usize sz, usize al) noexcept -> void* {
                    ++(*static_cast<usize*>(ctx));
                    return default_allocator()->try_alloc_bytes(sz, al);
                },
                .realloc = [](void* ctx, void* p, usize osz, usize nsz, usize al) noexcept -> void* {
                    ++(*static_cast<usize*>(ctx));
                    return default_allocator()->try_realloc_bytes(p, osz, nsz, al);
                },
                .free = [](void*, void* p, usize sz, usize al) noexcept {
                    default_allocator()->free_bytes(p, sz, al);
                },
                .ctx = &allocs_o3,
            };
            auto p3 = decode_png(png_exif3, ImageDecodeOptions{.apply_exif_orientation = true}, &count_alloc);
            TEST_CHECK(p3.is_ok() && allocs_o3 == 1u); // Strictly 1 pixel buffer allocation (zero-alloc in-place flip!)
        }

        // 7c. Multi-tile (> 32x32) EXIF orientations 2..8 exact equivalence check on 73x51 RGBA image
        Image big;
        big.width = 73u;
        big.height = 51u;
        big.channels = 4u;
        big.sample_type = SampleType::U8;
        big.pixels.resize(73u * 51u * 4u, u8{0});
        for (u32 r = 0; r < 51u; ++r) {
            for (u32 c = 0; c < 73u; ++c) {
                const usize p = (keel::as<usize>(r) * 73u + keel::as<usize>(c)) * 4u;
                big.pixels[p + 0u] = keel::as<u8>(r);
                big.pixels[p + 1u] = keel::as<u8>(c);
                big.pixels[p + 2u] = keel::as<u8>((r * 3u + c * 7u) & 0xFFu);
                big.pixels[p + 3u] = 255u;
            }
        }
        // Verify applying each orientation twice (involution for 2,3,4,5,7; 6 followed by 8 == identity!) recovers `big`
        for (u8 inv_ori : {u8{2}, u8{3}, u8{4}, u8{5}, u8{7}}) {
            auto a = apply_exif_orientation(big, inv_ori);
            TEST_CHECK(a.is_ok());
            if (a) {
                auto b = apply_exif_orientation(*a, inv_ori);
                TEST_CHECK(b.is_ok() && b->width == 73u && b->height == 51u && b->pixels == big.pixels);
            }
        }
        auto r90 = apply_exif_orientation(big, 6u);
        TEST_CHECK(r90.is_ok() && r90->width == 51u && r90->height == 73u);
        if (r90) {
            auto r360 = apply_exif_orientation(*r90, 8u);
            TEST_CHECK(r360.is_ok() && r360->width == 73u && r360->height == 51u && r360->pixels == big.pixels);
        }

        // 7d. Malformed / truncated WebP rejection
        const u8 bad_riff[16] = {'R', 'I', 'F', 'F', 8u, 0u, 0u, 0u, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'L'};
        TEST_CHECK(decode_webp(ArrayRef<u8>(bad_riff, sizeof(bad_riff))).is_err());
    }
}

const char* sample_type_name(SampleType st) noexcept {
    switch (st) {
        case SampleType::U8: return "u8";
        case SampleType::U16: return "u16";
        case SampleType::U32: return "u32";
        case SampleType::I8: return "i8";
        case SampleType::I16: return "i16";
        case SampleType::I32: return "i32";
        case SampleType::F32: return "f32";
        case SampleType::F64: return "f64";
    }
    return "unknown";
}

bool parse_u32_arg(StringRef s, u32& out) noexcept {
    if (s.empty()) return false;
    u64 v = 0;
    for (usize i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c < '0' || c > '9') return false;
        v = v * 10u + keel::as<u64>(c - '0');
        if (v > 0xFFFFFFFFULL) return false;
    }
    out = keel::as<u32>(v);
    return true;
}

bool parse_sample_type_arg(StringRef s, SampleType& out) noexcept {
    if (s == "u8") { out = SampleType::U8; return true; }
    if (s == "u16") { out = SampleType::U16; return true; }
    if (s == "u32") { out = SampleType::U32; return true; }
    if (s == "i8") { out = SampleType::I8; return true; }
    if (s == "i16") { out = SampleType::I16; return true; }
    if (s == "i32") { out = SampleType::I32; return true; }
    if (s == "f32") { out = SampleType::F32; return true; }
    if (s == "f64") { out = SampleType::F64; return true; }
    return false;
}

i32 cli_decode(StringRef in_path, StringRef out_raw_path, u32 page, bool expand_indexed, bool apply_exif = false) {
    auto bytes_res = fs_read_file(in_path);
    if (!bytes_res) {
        keel::eprintln("read error");
        return 2;
    }
    const ImageFormat fmt = sniff_image_format(*bytes_res);
    auto info_res = peek_image(*bytes_res);
    const u32 pages = info_res ? info_res->page_count : 1u;
    const u8 exif_ori = info_res ? info_res->exif_orientation : 1u;

    ImageDecodeOptions opts;
    opts.page = page;
    opts.expand_indexed = expand_indexed;
    opts.apply_exif_orientation = apply_exif;
    opts.max_bytes = 64ULL * 1024 * 1024;

    auto dec = decode_image(*bytes_res, opts);
    if (!dec) {
        keel::eprintln("decode error: {}", keel::as<i32>(dec.error().code));
        return 3;
    }

    auto wr = fs_write_file(out_raw_path, dec->pixels);
    if (!wr) {
        keel::eprintln("write error");
        return 4;
    }
    if (dec->has_palette()) {
        String pal_path = keel::format("{}.pal", out_raw_path);
        const u8* pbytes = reinterpret_cast<const u8*>(dec->palette.data());
        keel::discard(fs_write_file(pal_path, ArrayRef<u8>(pbytes, dec->palette.size() * sizeof(u16))));
    }

    keel::println(
        "{{\"format\":\"{}\",\"width\":{},\"height\":{},\"channels\":{},\"sample_type\":\"{}\",\"has_palette\":{},\"palette_bits\":{},\"palette_entries\":{},\"page_count\":{},\"exif_orientation\":{}}}",
        format_name(fmt), dec->width, dec->height, dec->channels, sample_type_name(dec->sample_type),
        dec->has_palette() ? "true" : "false", dec->palette_bits, dec->palette_entry_count(), pages, exif_ori);
    return 0;
}

i32 cli_encode(StringRef fmt, u32 w, u32 h, u16 ch, SampleType st, StringRef in_raw_path, StringRef out_img_path,
               StringRef extra) {
    auto raw_res = fs_read_file(in_raw_path);
    if (!raw_res) {
        keel::eprintln("read raw error");
        return 2;
    }
    ImageView view{
        .width = w,
        .height = h,
        .channels = ch,
        .sample_type = st,
        .row_stride_bytes = 0,
        .pixels = *raw_res,
    };

    Result<Array<u8>> enc = ErrorCode::InvalidArgument;
    if (fmt == "png") {
        enc = encode_png(view, PngEncodeOptions{.compression_level = 6});
    } else if (fmt == "webp") {
        u32 eff = 4;
        if (!extra.empty()) keel::discard(parse_u32_arg(extra, eff));
        enc = encode_webp(view, WebpEncodeOptions{.effort = keel::as<i32>(eff)});
    } else if (fmt == "jpeg") {
        u32 q = 92;
        if (!extra.empty()) keel::discard(parse_u32_arg(extra, q));
        enc = encode_jpeg(view, JpegEncodeOptions{.quality = keel::as<i32>(q)});
    } else if (fmt == "bmp") {
        enc = encode_bmp(view);
    } else if (fmt == "tga") {
        enc = encode_tga(view);
    } else if (fmt == "pnm" || fmt == "pgm" || fmt == "ppm" || fmt == "pbm") {
        PnmSubformat sf = PnmSubformat::Auto;
        if (fmt == "pbm") sf = PnmSubformat::Pbm;
        else if (fmt == "pgm") sf = PnmSubformat::Pgm;
        else if (fmt == "ppm") sf = PnmSubformat::Ppm;
        enc = encode_pnm(view, PnmEncodeOptions{.subformat = sf});
    } else if (fmt.starts_with("tiff")) {
        TiffEncodeOptions topts;
        if (fmt == "tiff_packbits") topts.compression = TiffCompression::PackBits;
        else if (fmt == "tiff_lzw") topts.compression = TiffCompression::Lzw;
        else if (fmt == "tiff_deflate") topts.compression = TiffCompression::Deflate;
        else if (fmt == "tiff_big") topts.bigtiff = true;
        else if (fmt == "tiff_big_lzw") {
            topts.compression = TiffCompression::Lzw;
            topts.bigtiff = true;
        }
        Array<u8> existing;
        if (extra == "append") {
            auto ex = fs_read_file(out_img_path);
            if (ex) existing = keel::move(*ex);
        }
        enc = existing.empty() ? encode_tiff(view, topts) : encode_tiff(view, existing, topts);
    }

    if (!enc) {
        keel::eprintln("encode error: {}", keel::as<i32>(enc.error().code));
        return 3;
    }
    auto wr = fs_write_file(out_img_path, *enc);
    if (!wr) {
        keel::eprintln("write error");
        return 4;
    }
    return 0;
}

i32 cli_fuzz_dir(StringRef dir_path) {
    usize total = 0;
    usize ok_count = 0;
    usize err_count = 0;
    ImageDecodeOptions opts;
    opts.max_width = 4096;
    opts.max_height = 4096;
    opts.max_pixels = 4ULL * 1024 * 1024;
    opts.max_bytes = 16ULL * 1024 * 1024;

    Error err = fs_read_dir(dir_path, [&](const DirEntry& ent) -> bool {
        if (!ent.is_file) return true;
        auto bytes_res = fs_read_file(ent.full_path);
        if (!bytes_res) return true;
        ++total;
        keel::discard(sniff_image_format(*bytes_res));
        keel::discard(peek_image(*bytes_res));
        auto dec = decode_image(*bytes_res, opts);
        if (dec.is_ok()) {
            ++ok_count;
        } else {
            ++err_count;
        }
        return true;
    });
    if (err.is_err()) {
        keel::eprintln("read_dir error");
        return 2;
    }
    keel::println("Fuzzed {} image files (ok={}, rejected={}, crashes=0)", total, ok_count, err_count);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 4 && StringRef(argv[1]) == "--decode") {
        u32 page = 0;
        bool expand = false;
        bool apply_exif = false;
        if (argc >= 5) keel::discard(parse_u32_arg(StringRef(argv[4]), page));
        if (argc >= 6 && StringRef(argv[5]) == "1") expand = true;
        if (argc >= 7 && StringRef(argv[6]) == "1") apply_exif = true;
        return cli_decode(StringRef(argv[2]), StringRef(argv[3]), page, expand, apply_exif);
    }
    if (argc >= 9 && StringRef(argv[1]) == "--encode") {
        u32 w = 0, h = 0, ch = 0;
        SampleType st = SampleType::U8;
        if (!parse_u32_arg(StringRef(argv[3]), w) || !parse_u32_arg(StringRef(argv[4]), h) ||
            !parse_u32_arg(StringRef(argv[5]), ch) || !parse_sample_type_arg(StringRef(argv[6]), st)) {
            keel::eprintln("bad encode args");
            return 2;
        }
        StringRef extra = (argc >= 10) ? StringRef(argv[9]) : StringRef{};
        return cli_encode(StringRef(argv[2]), w, h, keel::as<u16>(ch), st, StringRef(argv[7]), StringRef(argv[8]),
                          extra);
    }
    if (argc == 3 && StringRef(argv[1]) == "--fuzz") {
        return cli_fuzz_dir(StringRef(argv[2]));
    }

    test_png();
    test_jpeg();
    test_bmp();
    test_tga();
    test_pnm();
    test_gif();
    test_tiff_fixtures();
    test_tiff_roundtrips();
    test_file_io_and_robustness();
    test_hardening_regressions();
    test_spec_completeness();

    if (g_tests_failed != 0) {
        keel::eprintln("{} test check(s) FAILED ({} passed)", g_tests_failed, g_tests_passed);
        return 1;
    }
    keel::println("All {} keel::imagefile test checks passed.", g_tests_passed);
    return 0;
}
