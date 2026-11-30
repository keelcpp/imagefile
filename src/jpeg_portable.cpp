#include "jpeg_kernels.h"

namespace keel::imagefile::detail {

namespace {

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

[[nodiscard]] constexpr u8 clamp_u8(f32 v) noexcept {
    if (!(v > 0.0f)) return u8{0};
    if (v >= 255.0f) return u8{255};
    return as<u8>(v + 0.5f);
}

} // namespace

void jpeg_idct8x8(const f32 in[64], f32 out[64]) noexcept {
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

void jpeg_ycbcr_to_rgb_f32_row(const f32* y_row, const f32* cb_row, const f32* cr_row,
                               u8* rgb_out, u32 width) noexcept {
    const usize w = as<usize>(width);
    for (usize x = 0; x < w; ++x) {
        const f32 yv = y_row[x] + 128.0f;
        const f32 cb = cb_row[x];
        const f32 cr = cr_row[x];
        rgb_out[x * 3u + 0u] = clamp_u8(yv + 1.402f * cr);
        rgb_out[x * 3u + 1u] = clamp_u8(yv - 0.344136f * cb - 0.714136f * cr);
        rgb_out[x * 3u + 2u] = clamp_u8(yv + 1.772f * cb);
    }
}

void jpeg_ycbcr_to_rgb_u8_row(const u8* y_row, const u8* cb_row, const u8* cr_row,
                              u8* rgb_out, u32 width) noexcept {
    const usize w = as<usize>(width);
    for (usize x = 0; x < w; ++x) {
        const f32 yv = as<f32>(y_row[x]);
        const f32 cb = as<f32>(cb_row[x]) - 128.0f;
        const f32 cr = as<f32>(cr_row[x]) - 128.0f;
        rgb_out[x * 3u + 0u] = clamp_u8(yv + 1.402f * cr);
        rgb_out[x * 3u + 1u] = clamp_u8(yv - 0.344136f * cb - 0.714136f * cr);
        rgb_out[x * 3u + 2u] = clamp_u8(yv + 1.772f * cb);
    }
}

} // namespace keel::imagefile::detail
