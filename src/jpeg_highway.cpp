#include "jpeg_kernels.h"

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "jpeg_highway.cpp"
#include <hwy/foreach_target.h>
#include <hwy/highway.h>

HWY_BEFORE_NAMESPACE();
namespace keel::imagefile::detail {
namespace HWY_NAMESPACE {

namespace hn = hwy::HWY_NAMESPACE;

constexpr f32 kC0 = 0.35355339059327376220f; // 0.5 / sqrt(2)
constexpr f32 kC1 = 0.49039264020161522456f; // 0.5 * cos(1 * pi / 16)
constexpr f32 kC2 = 0.46193976625564337807f; // 0.5 * cos(2 * pi / 16)
constexpr f32 kC3 = 0.41573480615127261854f; // 0.5 * cos(3 * pi / 16)
constexpr f32 kC5 = 0.27778511650980111237f; // 0.5 * cos(5 * pi / 16)
constexpr f32 kC6 = 0.19134171618254488586f; // 0.5 * cos(6 * pi / 16)
constexpr f32 kC7 = 0.09754516100806413392f; // 0.5 * cos(7 * pi / 16)

void idct_1d_scalar(const f32 v0, const f32 v1, const f32 v2, const f32 v3,
                    const f32 v4, const f32 v5, const f32 v6, const f32 v7,
                    f32& o0, f32& o1, f32& o2, f32& o3,
                    f32& o4, f32& o5, f32& o6, f32& o7) noexcept {
    const f32 t0 = kC0 * (v0 + v4);
    const f32 t1 = kC0 * (v0 - v4);
    const f32 u0 = kC2 * v2 + kC6 * v6;
    const f32 u1 = kC6 * v2 - kC2 * v6;
    const f32 e0 = t0 + u0;
    const f32 e3 = t0 - u0;
    const f32 e1 = t1 + u1;
    const f32 e2 = t1 - u1;

    const f32 d0 = kC1 * v1 + kC3 * v3 + kC5 * v5 + kC7 * v7;
    const f32 d1 = kC3 * v1 - kC7 * v3 - kC1 * v5 - kC5 * v7;
    const f32 d2 = kC5 * v1 - kC1 * v3 + kC7 * v5 + kC3 * v7;
    const f32 d3 = kC7 * v1 - kC5 * v3 + kC3 * v5 - kC1 * v7;

    o0 = e0 + d0;
    o7 = e0 - d0;
    o1 = e1 + d1;
    o6 = e1 - d1;
    o2 = e2 + d2;
    o5 = e2 - d2;
    o3 = e3 + d3;
    o4 = e3 - d3;
}

template <class D>
void idct_1d_8lanes(D d,
                    const hn::Vec<D>& v0, const hn::Vec<D>& v1,
                    const hn::Vec<D>& v2, const hn::Vec<D>& v3,
                    const hn::Vec<D>& v4, const hn::Vec<D>& v5,
                    const hn::Vec<D>& v6, const hn::Vec<D>& v7,
                    hn::Vec<D>& o0, hn::Vec<D>& o1, hn::Vec<D>& o2, hn::Vec<D>& o3,
                    hn::Vec<D>& o4, hn::Vec<D>& o5, hn::Vec<D>& o6, hn::Vec<D>& o7) noexcept {
    const auto c0 = hn::Set(d, kC0);
    const auto c1 = hn::Set(d, kC1);
    const auto c2 = hn::Set(d, kC2);
    const auto c3 = hn::Set(d, kC3);
    const auto c5 = hn::Set(d, kC5);
    const auto c6 = hn::Set(d, kC6);
    const auto c7 = hn::Set(d, kC7);

    const auto t0 = hn::Mul(c0, hn::Add(v0, v4));
    const auto t1 = hn::Mul(c0, hn::Sub(v0, v4));
    const auto u0 = hn::MulAdd(c2, v2, hn::Mul(c6, v6));
    const auto u1 = hn::NegMulAdd(c2, v6, hn::Mul(c6, v2));

    const auto e0 = hn::Add(t0, u0);
    const auto e3 = hn::Sub(t0, u0);
    const auto e1 = hn::Add(t1, u1);
    const auto e2 = hn::Sub(t1, u1);

    const auto d0 = hn::MulAdd(c7, v7, hn::MulAdd(c5, v5, hn::MulAdd(c3, v3, hn::Mul(c1, v1))));
    const auto d1 = hn::NegMulAdd(c5, v7, hn::NegMulAdd(c1, v5, hn::NegMulAdd(c7, v3, hn::Mul(c3, v1))));
    const auto d2 = hn::MulAdd(c3, v7, hn::MulAdd(c7, v5, hn::NegMulAdd(c1, v3, hn::Mul(c5, v1))));
    const auto d3 = hn::NegMulAdd(c1, v7, hn::MulAdd(c3, v5, hn::NegMulAdd(c5, v3, hn::Mul(c7, v1))));

    o0 = hn::Add(e0, d0);
    o7 = hn::Sub(e0, d0);
    o1 = hn::Add(e1, d1);
    o6 = hn::Sub(e1, d1);
    o2 = hn::Add(e2, d2);
    o5 = hn::Sub(e2, d2);
    o3 = hn::Add(e3, d3);
    o4 = hn::Sub(e3, d3);
}

template <class D4>
void transpose_4x4(D4 d4,
                   hn::Vec<D4>& a0, hn::Vec<D4>& a1,
                   hn::Vec<D4>& a2, hn::Vec<D4>& a3) noexcept {
    const auto p0 = hn::InterleaveLower(d4, a0, a1);
    const auto p1 = hn::InterleaveUpper(d4, a0, a1);
    const auto p2 = hn::InterleaveLower(d4, a2, a3);
    const auto p3 = hn::InterleaveUpper(d4, a2, a3);
    a0 = hn::ConcatLowerLower(d4, p2, p0);
    a1 = hn::ConcatUpperUpper(d4, p2, p0);
    a2 = hn::ConcatLowerLower(d4, p3, p1);
    a3 = hn::ConcatUpperUpper(d4, p3, p1);
}

template <class D>
void idct8x8_dispatch(D d, const f32 in[64], f32 out[64]) noexcept {
    if constexpr (hn::MaxLanes(d) == 8) {
        const auto i0 = hn::LoadU(d, in + 0);
        const auto i1 = hn::LoadU(d, in + 8);
        const auto i2 = hn::LoadU(d, in + 16);
        const auto i3 = hn::LoadU(d, in + 24);
        const auto i4 = hn::LoadU(d, in + 32);
        const auto i5 = hn::LoadU(d, in + 40);
        const auto i6 = hn::LoadU(d, in + 48);
        const auto i7 = hn::LoadU(d, in + 56);

        hn::Vec<D> c0, c1, c2, c3, c4, c5, c6, c7;
        idct_1d_8lanes(d, i0, i1, i2, i3, i4, i5, i6, i7, c0, c1, c2, c3, c4, c5, c6, c7);

        const hn::Half<D> d4;
        auto tl0 = hn::LowerHalf(d4, c0), tl1 = hn::LowerHalf(d4, c1);
        auto tl2 = hn::LowerHalf(d4, c2), tl3 = hn::LowerHalf(d4, c3);
        auto bl0 = hn::LowerHalf(d4, c4), bl1 = hn::LowerHalf(d4, c5);
        auto bl2 = hn::LowerHalf(d4, c6), bl3 = hn::LowerHalf(d4, c7);
        auto tr0 = hn::UpperHalf(d4, c0), tr1 = hn::UpperHalf(d4, c1);
        auto tr2 = hn::UpperHalf(d4, c2), tr3 = hn::UpperHalf(d4, c3);
        auto br0 = hn::UpperHalf(d4, c4), br1 = hn::UpperHalf(d4, c5);
        auto br2 = hn::UpperHalf(d4, c6), br3 = hn::UpperHalf(d4, c7);

        transpose_4x4(d4, tl0, tl1, tl2, tl3);
        transpose_4x4(d4, bl0, bl1, bl2, bl3);
        transpose_4x4(d4, tr0, tr1, tr2, tr3);
        transpose_4x4(d4, br0, br1, br2, br3);

        const auto t0 = hn::Combine(d, bl0, tl0);
        const auto t1 = hn::Combine(d, bl1, tl1);
        const auto t2 = hn::Combine(d, bl2, tl2);
        const auto t3 = hn::Combine(d, bl3, tl3);
        const auto t4 = hn::Combine(d, br0, tr0);
        const auto t5 = hn::Combine(d, br1, tr1);
        const auto t6 = hn::Combine(d, br2, tr2);
        const auto t7 = hn::Combine(d, br3, tr3);

        hn::Vec<D> r0, r1, r2, r3, r4, r5, r6, r7;
        idct_1d_8lanes(d, t0, t1, t2, t3, t4, t5, t6, t7, r0, r1, r2, r3, r4, r5, r6, r7);

        auto otl0 = hn::LowerHalf(d4, r0), otl1 = hn::LowerHalf(d4, r1);
        auto otl2 = hn::LowerHalf(d4, r2), otl3 = hn::LowerHalf(d4, r3);
        auto obl0 = hn::LowerHalf(d4, r4), obl1 = hn::LowerHalf(d4, r5);
        auto obl2 = hn::LowerHalf(d4, r6), obl3 = hn::LowerHalf(d4, r7);
        auto otr0 = hn::UpperHalf(d4, r0), otr1 = hn::UpperHalf(d4, r1);
        auto otr2 = hn::UpperHalf(d4, r2), otr3 = hn::UpperHalf(d4, r3);
        auto obr0 = hn::UpperHalf(d4, r4), obr1 = hn::UpperHalf(d4, r5);
        auto obr2 = hn::UpperHalf(d4, r6), obr3 = hn::UpperHalf(d4, r7);

        transpose_4x4(d4, otl0, otl1, otl2, otl3);
        transpose_4x4(d4, obl0, obl1, obl2, obl3);
        transpose_4x4(d4, otr0, otr1, otr2, otr3);
        transpose_4x4(d4, obr0, obr1, obr2, obr3);

        hn::StoreU(hn::Combine(d, obl0, otl0), d, out + 0);
        hn::StoreU(hn::Combine(d, obl1, otl1), d, out + 8);
        hn::StoreU(hn::Combine(d, obl2, otl2), d, out + 16);
        hn::StoreU(hn::Combine(d, obl3, otl3), d, out + 24);
        hn::StoreU(hn::Combine(d, obr0, otr0), d, out + 32);
        hn::StoreU(hn::Combine(d, obr1, otr1), d, out + 40);
        hn::StoreU(hn::Combine(d, obr2, otr2), d, out + 48);
        hn::StoreU(hn::Combine(d, obr3, otr3), d, out + 56);
    } else {
        f32 tmp[64];
        for (usize y = 0; y < 8; ++y) {
            const f32* row = in + y * 8;
            f32* dst = tmp + y * 8;
            idct_1d_scalar(row[0], row[1], row[2], row[3], row[4], row[5], row[6], row[7],
                           dst[0], dst[1], dst[2], dst[3], dst[4], dst[5], dst[6], dst[7]);
        }
        for (usize x = 0; x < 8; ++x) {
            idct_1d_scalar(tmp[0 + x], tmp[8 + x], tmp[16 + x], tmp[24 + x],
                           tmp[32 + x], tmp[40 + x], tmp[48 + x], tmp[56 + x],
                           out[0 + x], out[8 + x], out[16 + x], out[24 + x],
                           out[32 + x], out[40 + x], out[48 + x], out[56 + x]);
        }
    }
}

void JpegIdct8x8(const f32 in[64], f32 out[64]) {
    const hn::CappedTag<f32, 8> d;
    idct8x8_dispatch(d, in, out);
}

void JpegYcbcrToRgbF32Row(const f32* y_row, const f32* cb_row, const f32* cr_row,
                           u8* rgb_out, u32 width) {
    const hn::ScalableTag<f32> df;
    const hn::Rebind<i32, decltype(df)> di;
    const hn::Rebind<u8, decltype(df)> du8;
    const usize lanes = hn::Lanes(df);
    const usize w = as<usize>(width);

    const auto c_128 = hn::Set(df, 128.0f);
    const auto c_half = hn::Set(df, 0.5f);
    const auto c_zero = hn::Zero(df);
    const auto c_255 = hn::Set(df, 255.0f);
    const auto k_1402 = hn::Set(df, 1.402f);
    const auto k_0344 = hn::Set(df, 0.344136f);
    const auto k_0714 = hn::Set(df, 0.714136f);
    const auto k_1772 = hn::Set(df, 1.772f);

    usize x = 0;
    for (; x + lanes <= w; x += lanes) {
        const auto yv = hn::Add(hn::LoadU(df, y_row + x), c_128);
        const auto cb = hn::LoadU(df, cb_row + x);
        const auto cr = hn::LoadU(df, cr_row + x);

        auto rf = hn::MulAdd(k_1402, cr, yv);
        auto gf = hn::NegMulAdd(k_0714, cr, hn::NegMulAdd(k_0344, cb, yv));
        auto bf = hn::MulAdd(k_1772, cb, yv);

        rf = hn::Clamp(hn::Add(rf, c_half), c_zero, c_255);
        gf = hn::Clamp(hn::Add(gf, c_half), c_zero, c_255);
        bf = hn::Clamp(hn::Add(bf, c_half), c_zero, c_255);

        const auto ru = hn::DemoteTo(du8, hn::ConvertTo(di, rf));
        const auto gu = hn::DemoteTo(du8, hn::ConvertTo(di, gf));
        const auto bu = hn::DemoteTo(du8, hn::ConvertTo(di, bf));
        hn::StoreInterleaved3(ru, gu, bu, du8, rgb_out + x * 3u);
    }

    for (; x < w; ++x) {
        const f32 yv = y_row[x] + 128.0f;
        const f32 cb = cb_row[x];
        const f32 cr = cr_row[x];
        const f32 rf = yv + 1.402f * cr;
        const f32 gf = yv - 0.344136f * cb - 0.714136f * cr;
        const f32 bf = yv + 1.772f * cb;
        auto clamp_u8 = [](f32 v) noexcept -> u8 {
            if (!(v > 0.0f)) return u8{0};
            if (v >= 255.0f) return u8{255};
            return as<u8>(v + 0.5f);
        };
        rgb_out[x * 3u + 0u] = clamp_u8(rf);
        rgb_out[x * 3u + 1u] = clamp_u8(gf);
        rgb_out[x * 3u + 2u] = clamp_u8(bf);
    }
}

void JpegYcbcrToRgbU8Row(const u8* y_row, const u8* cb_row, const u8* cr_row,
                          u8* rgb_out, u32 width) {
    const hn::ScalableTag<f32> df;
    const hn::Rebind<i32, decltype(df)> di;
    const hn::Rebind<u8, decltype(df)> du8;
    const usize lanes = hn::Lanes(df);
    const usize w = as<usize>(width);

    const auto c_128 = hn::Set(df, 128.0f);
    const auto c_half = hn::Set(df, 0.5f);
    const auto c_zero = hn::Zero(df);
    const auto c_255 = hn::Set(df, 255.0f);
    const auto k_1402 = hn::Set(df, 1.402f);
    const auto k_0344 = hn::Set(df, 0.344136f);
    const auto k_0714 = hn::Set(df, 0.714136f);
    const auto k_1772 = hn::Set(df, 1.772f);

    usize x = 0;
    for (; x + lanes <= w; x += lanes) {
        const auto yv = hn::ConvertTo(df, hn::PromoteTo(di, hn::LoadU(du8, y_row + x)));
        const auto cb = hn::Sub(hn::ConvertTo(df, hn::PromoteTo(di, hn::LoadU(du8, cb_row + x))), c_128);
        const auto cr = hn::Sub(hn::ConvertTo(df, hn::PromoteTo(di, hn::LoadU(du8, cr_row + x))), c_128);

        auto rf = hn::MulAdd(k_1402, cr, yv);
        auto gf = hn::NegMulAdd(k_0714, cr, hn::NegMulAdd(k_0344, cb, yv));
        auto bf = hn::MulAdd(k_1772, cb, yv);

        rf = hn::Clamp(hn::Add(rf, c_half), c_zero, c_255);
        gf = hn::Clamp(hn::Add(gf, c_half), c_zero, c_255);
        bf = hn::Clamp(hn::Add(bf, c_half), c_zero, c_255);

        const auto ru = hn::DemoteTo(du8, hn::ConvertTo(di, rf));
        const auto gu = hn::DemoteTo(du8, hn::ConvertTo(di, gf));
        const auto bu = hn::DemoteTo(du8, hn::ConvertTo(di, bf));
        hn::StoreInterleaved3(ru, gu, bu, du8, rgb_out + x * 3u);
    }

    for (; x < w; ++x) {
        const f32 yv = as<f32>(y_row[x]);
        const f32 cb = as<f32>(cb_row[x]) - 128.0f;
        const f32 cr = as<f32>(cr_row[x]) - 128.0f;
        const f32 rf = yv + 1.402f * cr;
        const f32 gf = yv - 0.344136f * cb - 0.714136f * cr;
        const f32 bf = yv + 1.772f * cb;
        auto clamp_u8 = [](f32 v) noexcept -> u8 {
            if (!(v > 0.0f)) return u8{0};
            if (v >= 255.0f) return u8{255};
            return as<u8>(v + 0.5f);
        };
        rgb_out[x * 3u + 0u] = clamp_u8(rf);
        rgb_out[x * 3u + 1u] = clamp_u8(gf);
        rgb_out[x * 3u + 2u] = clamp_u8(bf);
    }
}

} // namespace HWY_NAMESPACE
} // namespace keel::imagefile::detail
HWY_AFTER_NAMESPACE();

#if HWY_ONCE

namespace keel::imagefile::detail {

HWY_EXPORT(JpegIdct8x8);
HWY_EXPORT(JpegYcbcrToRgbF32Row);
HWY_EXPORT(JpegYcbcrToRgbU8Row);

void jpeg_idct8x8(const f32 in[64], f32 out[64]) noexcept {
    HWY_DYNAMIC_DISPATCH(JpegIdct8x8)(in, out);
}

void jpeg_ycbcr_to_rgb_f32_row(const f32* y_row, const f32* cb_row, const f32* cr_row,
                               u8* rgb_out, u32 width) noexcept {
    HWY_DYNAMIC_DISPATCH(JpegYcbcrToRgbF32Row)(y_row, cb_row, cr_row, rgb_out, width);
}

void jpeg_ycbcr_to_rgb_u8_row(const u8* y_row, const u8* cb_row, const u8* cr_row,
                              u8* rgb_out, u32 width) noexcept {
    HWY_DYNAMIC_DISPATCH(JpegYcbcrToRgbU8Row)(y_row, cb_row, cr_row, rgb_out, width);
}

} // namespace keel::imagefile::detail

#endif // HWY_ONCE
