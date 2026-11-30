#pragma once

#include "keel/core.h"

namespace keel::imagefile::detail {

void jpeg_idct8x8(const f32 in[64], f32 out[64]) noexcept;

void jpeg_ycbcr_to_rgb_f32_row(const f32* y_row, const f32* cb_row, const f32* cr_row,
                               u8* rgb_out, u32 width) noexcept;

void jpeg_ycbcr_to_rgb_u8_row(const u8* y_row, const u8* cb_row, const u8* cr_row,
                              u8* rgb_out, u32 width) noexcept;

} // namespace keel::imagefile::detail
