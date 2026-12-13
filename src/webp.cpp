#include "image_internal.h"

#include "keel/algo.h"
#include "keel/math.h"

namespace keel::imagefile {

namespace {
namespace webp_impl {

// ============================================================================
// 1. Specification Constant Tables (VP8L Lossless & RFC 6386 VP8 Lossy Intra)
// ============================================================================

constexpr u8 kCodeLengthCodeOrder[19] = {
    17u, 18u, 0u, 1u, 2u, 3u, 4u, 5u, 16u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u,
};

// Packed as `(dy << 4) | (8 - dx)` where `dx = 8 - (v & 15)` in [-7..8] and `dy = v >> 4` in [0..7].
constexpr u8 kPlaneToCoordsPacked[120] = {
     24u,   7u,  23u,  25u,  40u,   6u,  39u,  41u,  22u,  26u,  38u,  42u,  56u,   5u,  55u,  57u,
     21u,  27u,  54u,  58u,  37u,  43u,  72u,   4u,  71u,  73u,  20u,  28u,  53u,  59u,  70u,  74u,
     36u,  44u,  88u,  69u,  75u,  52u,  60u,   3u,  87u,  89u,  19u,  29u,  86u,  90u,  35u,  45u,
     68u,  76u,  85u,  91u,  51u,  61u, 104u,   2u, 103u, 105u,  18u,  30u, 102u, 106u,  34u,  46u,
     84u,  92u,  67u,  77u, 101u, 107u,  50u,  62u, 120u,   1u, 119u, 121u,  83u,  93u,  17u,  31u,
    100u, 108u,  66u,  78u, 118u, 122u,  33u,  47u, 117u, 123u,  49u,  63u,  99u, 109u,  82u,  94u,
      0u, 116u, 124u,  65u,  79u,  16u,  32u,  98u, 110u,  48u, 115u, 125u,  81u,  95u,  64u, 114u,
    126u,  97u, 111u,  80u, 113u, 127u,  96u, 112u,
};

constexpr i16 kDcQLookup[128] = {
      4,   5,   6,   7,   8,   9,  10,  10,  11,  12,  13,  14,  15,  16,  17,  17,
     18,  19,  20,  20,  21,  21,  22,  22,  23,  23,  24,  25,  25,  26,  27,  28,
     29,  30,  31,  32,  33,  34,  35,  36,  37,  37,  38,  39,  40,  41,  42,  43,
     44,  45,  46,  46,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,  58,
     59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  74,
     75,  76,  76,  77,  78,  79,  80,  81,  82,  83,  84,  85,  86,  87,  88,  89,
     91,  93,  95,  96,  98, 100, 101, 102, 104, 106, 108, 110, 112, 114, 116, 118,
    122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 143, 145, 148, 151, 154, 157,
};

constexpr i16 kAcQLookup[128] = {
      4,   5,   6,   7,   8,   9,  10,  11,  12,  13,  14,  15,  16,  17,  18,  19,
     20,  21,  22,  23,  24,  25,  26,  27,  28,  29,  30,  31,  32,  33,  34,  35,
     36,  37,  38,  39,  40,  41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,
     52,  53,  54,  55,  56,  57,  58,  60,  62,  64,  66,  68,  70,  72,  74,  76,
     78,  80,  82,  84,  86,  88,  90,  92,  94,  96,  98, 100, 102, 104, 106, 108,
    110, 112, 114, 116, 119, 122, 125, 128, 131, 134, 137, 140, 143, 146, 149, 152,
    155, 158, 161, 164, 167, 170, 173, 177, 181, 185, 189, 193, 197, 201, 205, 209,
    213, 217, 221, 225, 229, 234, 239, 245, 249, 254, 259, 264, 269, 274, 279, 284,
};

// RFC 6386 Section 16.1: kf_bmode_prob[10][10][9]
constexpr u8 kKfBModeProbsFlat[900] = {
    231u, 120u,  48u,  89u, 115u, 113u, 120u, 152u, 112u, 152u, 179u,  64u, 126u, 170u, 118u,  46u,
     70u,  95u, 175u,  69u, 143u,  80u,  85u,  82u,  72u, 155u, 103u,  56u,  58u,  10u, 171u, 218u,
    189u,  17u,  13u, 152u, 114u,  26u,  17u, 163u,  44u, 195u,  21u,  10u, 173u, 121u,  24u,  80u,
    195u,  26u,  62u,  44u,  64u,  85u, 144u,  71u,  10u,  38u, 171u, 213u, 144u,  34u,  26u, 170u,
     46u,  55u,  19u, 136u, 160u,  33u, 206u,  71u,  63u,  20u,   8u, 114u, 114u, 208u,  12u,   9u,
    226u,  81u,  40u,  11u,  96u, 182u,  84u,  29u,  16u,  36u, 134u, 183u,  89u, 137u,  98u, 101u,
    106u, 165u, 148u,  72u, 187u, 100u, 130u, 157u, 111u,  32u,  75u,  80u,  66u, 102u, 167u,  99u,
     74u,  62u,  40u, 234u, 128u,  41u,  53u,   9u, 178u, 241u, 141u,  26u,   8u, 107u,  74u,  43u,
     26u, 146u,  73u, 166u,  49u,  23u, 157u,  65u,  38u, 105u, 160u,  51u,  52u,  31u, 115u, 128u,
    104u,  79u,  12u,  27u, 217u, 255u,  87u,  17u,   7u,  87u,  68u,  71u,  44u, 114u,  51u,  15u,
    186u,  23u,  47u,  41u,  14u, 110u, 182u, 183u,  21u,  17u, 194u,  66u,  45u,  25u, 102u, 197u,
    189u,  23u,  18u,  22u,  88u,  88u, 147u, 150u,  42u,  46u,  45u, 196u, 205u,  43u,  97u, 183u,
    117u,  85u,  38u,  35u, 179u,  61u,  39u,  53u, 200u,  87u,  26u,  21u,  43u, 232u, 171u,  56u,
     34u,  51u, 104u, 114u, 102u,  29u,  93u,  77u,  39u,  28u,  85u, 171u,  58u, 165u,  90u,  98u,
     64u,  34u,  22u, 116u, 206u,  23u,  34u,  43u, 166u,  73u, 107u,  54u,  32u,  26u,  51u,   1u,
     81u,  43u,  31u,  68u,  25u, 106u,  22u,  64u, 171u,  36u, 225u, 114u,  34u,  19u,  21u, 102u,
    132u, 188u,  16u,  76u, 124u,  62u,  18u,  78u,  95u,  85u,  57u,  50u,  48u,  51u, 193u, 101u,
     35u, 159u, 215u, 111u,  89u,  46u, 111u,  60u, 148u,  31u, 172u, 219u, 228u,  21u,  18u, 111u,
    112u, 113u,  77u,  85u, 179u, 255u,  38u, 120u, 114u,  40u,  42u,   1u, 196u, 245u, 209u,  10u,
     25u, 109u,  88u,  43u,  29u, 140u, 166u, 213u,  37u,  43u, 154u,  61u,  63u,  30u, 155u,  67u,
     45u,  68u,   1u, 209u, 100u,  80u,   8u,  43u, 154u,   1u,  51u,  26u,  71u, 142u,  78u,  78u,
     16u, 255u, 128u,  34u, 197u, 171u,  41u,  40u,   5u, 102u, 211u, 183u,   4u,   1u, 221u,  51u,
     50u,  17u, 168u, 209u, 192u,  23u,  25u,  82u, 138u,  31u,  36u, 171u,  27u, 166u,  38u,  44u,
    229u,  67u,  87u,  58u, 169u,  82u, 115u,  26u,  59u, 179u,  63u,  59u,  90u, 180u,  59u, 166u,
     93u,  73u, 154u,  40u,  40u,  21u, 116u, 143u, 209u,  34u,  39u, 175u,  47u,  15u,  16u, 183u,
     34u, 223u,  49u,  45u, 183u,  46u,  17u,  33u, 183u,   6u,  98u,  15u,  32u, 183u,  57u,  46u,
     22u,  24u, 128u,   1u,  54u,  17u,  37u,  65u,  32u,  73u, 115u,  28u, 128u,  23u, 128u, 205u,
     40u,   3u,   9u, 115u,  51u, 192u,  18u,   6u, 223u,  87u,  37u,   9u, 115u,  59u,  77u,  64u,
     21u,  47u, 104u,  55u,  44u, 218u,   9u,  54u,  53u, 130u, 226u,  64u,  90u,  70u, 205u,  40u,
     41u,  23u,  26u,  57u,  54u,  57u, 112u, 184u,   5u,  41u,  38u, 166u, 213u,  30u,  34u,  26u,
    133u, 152u, 116u,  10u,  32u, 134u,  39u,  19u,  53u, 221u,  26u, 114u,  32u,  73u, 255u,  31u,
      9u,  65u, 234u,   2u,  15u,   1u, 118u,  73u,  75u,  32u,  12u,  51u, 192u, 255u, 160u,  43u,
     51u,  88u,  31u,  35u,  67u, 102u,  85u,  55u, 186u,  85u,  56u,  21u,  23u, 111u,  59u, 205u,
     45u,  37u, 192u,  55u,  38u,  70u, 124u,  73u, 102u,   1u,  34u,  98u, 125u,  98u,  42u,  88u,
    104u,  85u, 117u, 175u,  82u,  95u,  84u,  53u,  89u, 128u, 100u, 113u, 101u,  45u,  75u,  79u,
    123u,  47u,  51u, 128u,  81u, 171u,   1u,  57u,  17u,   5u,  71u, 102u,  57u,  53u,  41u,  49u,
     38u,  33u,  13u, 121u,  57u,  73u,  26u,   1u,  85u,  41u,  10u,  67u, 138u,  77u, 110u,  90u,
     47u, 114u, 115u,  21u,   2u,  10u, 102u, 255u, 166u,  23u,   6u, 101u,  29u,  16u,  10u,  85u,
    128u, 101u, 196u,  26u,  57u,  18u,  10u, 102u, 102u, 213u,  34u,  20u,  43u, 117u,  20u,  15u,
     36u, 163u, 128u,  68u,   1u,  26u, 102u,  61u,  71u,  37u,  34u,  53u,  31u, 243u, 192u,  69u,
     60u,  71u,  38u,  73u, 119u,  28u, 222u,  37u,  68u,  45u, 128u,  34u,   1u,  47u,  11u, 245u,
    171u,  62u,  17u,  19u,  70u, 146u,  85u,  55u,  62u,  70u,  37u,  43u,  37u, 154u, 100u, 163u,
     85u, 160u,   1u,  63u,   9u,  92u, 136u,  28u,  64u,  32u, 201u,  85u,  75u,  15u,   9u,   9u,
     64u, 255u, 184u, 119u,  16u,  86u,   6u,  28u,   5u,  64u, 255u,  25u, 248u,   1u,  56u,   8u,
     17u, 132u, 137u, 255u,  55u, 116u, 128u,  58u,  15u,  20u,  82u, 135u,  57u,  26u, 121u,  40u,
    164u,  50u,  31u, 137u, 154u, 133u,  25u,  35u, 218u,  51u, 103u,  44u, 131u, 131u, 123u,  31u,
      6u, 158u,  86u,  40u,  64u, 135u, 148u, 224u,  45u, 183u, 128u,  22u,  26u,  17u, 131u, 240u,
    154u,  14u,   1u, 209u,  45u,  16u,  21u,  91u,  64u, 222u,   7u,   1u, 197u,  56u,  21u,  39u,
    155u,  60u, 138u,  23u, 102u, 213u,  83u,  12u,  13u,  54u, 192u, 255u,  68u,  47u,  28u,  85u,
     26u,  85u,  85u, 128u, 128u,  32u, 146u, 171u,  18u,  11u,   7u,  63u, 144u, 171u,   4u,   4u,
    246u,  35u,  27u,  10u, 146u, 174u, 171u,  12u,  26u, 128u, 190u,  80u,  35u,  99u, 180u,  80u,
    126u,  54u,  45u,  85u, 126u,  47u,  87u, 176u,  51u,  41u,  20u,  32u, 101u,  75u, 128u, 139u,
    118u, 146u, 116u, 128u,  85u,  56u,  41u,  15u, 176u, 236u,  85u,  37u,   9u,  62u,  71u,  30u,
     17u, 119u, 118u, 255u,  17u,  18u, 138u, 101u,  38u,  60u, 138u,  55u,  70u,  43u,  26u, 142u,
    146u,  36u,  19u,  30u, 171u, 255u,  97u,  27u,  20u, 138u,  45u,  61u,  62u, 219u,   1u,  81u,
    188u,  64u,  32u,  41u,  20u, 117u, 151u, 142u,  20u,  21u, 163u, 112u,  19u,  12u,  61u, 195u,
    128u,  48u,   4u,  24u,
};

// RFC 6386 Section 13.4: coeff_update_probs[4][8][3][11]
constexpr u8 kCoeffUpdateProbsFlat[1056] = {
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 176u, 246u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 223u, 241u, 252u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 249u, 253u, 253u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 244u, 252u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 234u, 254u, 254u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 246u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 239u, 253u,
    254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 255u, 254u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 248u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 251u,
    255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 253u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    251u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 255u, 254u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 253u, 255u, 254u, 255u, 255u, 255u, 255u, 255u,
    255u, 250u, 255u, 254u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 217u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 225u, 252u, 241u, 253u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 234u, 250u,
    241u, 250u, 253u, 255u, 253u, 254u, 255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 223u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 238u,
    253u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 248u, 254u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 249u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 253u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 247u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 253u, 254u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 252u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 254u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u,
    253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 250u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    186u, 251u, 250u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 234u, 251u, 244u, 254u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 251u, 251u, 243u, 253u, 254u, 255u, 254u, 255u, 255u, 255u,
    255u, 255u, 253u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 236u, 253u, 254u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 251u, 253u, 253u, 254u, 254u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 254u, 254u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 254u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 248u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 250u, 254u, 252u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 248u, 254u,
    249u, 253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 253u, 253u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 246u, 253u, 253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 252u,
    254u, 251u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 252u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 248u, 254u, 253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    253u, 255u, 254u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 251u, 254u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 245u, 251u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 253u, 253u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 251u, 253u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 252u, 253u, 254u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 252u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 249u, 255u, 254u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    253u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 250u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 254u, 255u, 255u, 255u, 255u, 255u,
    255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u, 255u,
};

// RFC 6386 Section 16.2: default_coeff_probs[4][8][3][11]
constexpr u8 kDefaultCoeffProbsFlat[1056] = {
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
    128u, 253u, 136u, 254u, 255u, 228u, 219u, 128u, 128u, 128u, 128u, 128u, 189u, 129u, 242u, 255u,
    227u, 213u, 255u, 219u, 128u, 128u, 128u, 106u, 126u, 227u, 252u, 214u, 209u, 255u, 255u, 128u,
    128u, 128u,   1u,  98u, 248u, 255u, 236u, 226u, 255u, 255u, 128u, 128u, 128u, 181u, 133u, 238u,
    254u, 221u, 234u, 255u, 154u, 128u, 128u, 128u,  78u, 134u, 202u, 247u, 198u, 180u, 255u, 219u,
    128u, 128u, 128u,   1u, 185u, 249u, 255u, 243u, 255u, 128u, 128u, 128u, 128u, 128u, 184u, 150u,
    247u, 255u, 236u, 224u, 128u, 128u, 128u, 128u, 128u,  77u, 110u, 216u, 255u, 236u, 230u, 128u,
    128u, 128u, 128u, 128u,   1u, 101u, 251u, 255u, 241u, 255u, 128u, 128u, 128u, 128u, 128u, 170u,
    139u, 241u, 252u, 236u, 209u, 255u, 255u, 128u, 128u, 128u,  37u, 116u, 196u, 243u, 228u, 255u,
    255u, 255u, 128u, 128u, 128u,   1u, 204u, 254u, 255u, 245u, 255u, 128u, 128u, 128u, 128u, 128u,
    207u, 160u, 250u, 255u, 238u, 128u, 128u, 128u, 128u, 128u, 128u, 102u, 103u, 231u, 255u, 211u,
    171u, 128u, 128u, 128u, 128u, 128u,   1u, 152u, 252u, 255u, 240u, 255u, 128u, 128u, 128u, 128u,
    128u, 177u, 135u, 243u, 255u, 234u, 225u, 128u, 128u, 128u, 128u, 128u,  80u, 129u, 211u, 255u,
    194u, 224u, 128u, 128u, 128u, 128u, 128u,   1u,   1u, 255u, 128u, 128u, 128u, 128u, 128u, 128u,
    128u, 128u, 246u,   1u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 255u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 198u,  35u, 237u, 223u, 193u, 187u, 162u, 160u,
    145u, 155u,  62u, 131u,  45u, 198u, 221u, 172u, 176u, 220u, 157u, 252u, 221u,   1u,  68u,  47u,
    146u, 208u, 149u, 167u, 221u, 162u, 255u, 223u, 128u,   1u, 149u, 241u, 255u, 221u, 224u, 255u,
    255u, 128u, 128u, 128u, 184u, 141u, 234u, 253u, 222u, 220u, 255u, 199u, 128u, 128u, 128u,  81u,
     99u, 181u, 242u, 176u, 190u, 249u, 202u, 255u, 255u, 128u,   1u, 129u, 232u, 253u, 214u, 197u,
    242u, 196u, 255u, 255u, 128u,  99u, 121u, 210u, 250u, 201u, 198u, 255u, 202u, 128u, 128u, 128u,
     23u,  91u, 163u, 242u, 170u, 187u, 247u, 210u, 255u, 255u, 128u,   1u, 200u, 246u, 255u, 234u,
    255u, 128u, 128u, 128u, 128u, 128u, 109u, 178u, 241u, 255u, 231u, 245u, 255u, 255u, 128u, 128u,
    128u,  44u, 130u, 201u, 253u, 205u, 192u, 255u, 255u, 128u, 128u, 128u,   1u, 132u, 239u, 251u,
    219u, 209u, 255u, 165u, 128u, 128u, 128u,  94u, 136u, 225u, 251u, 218u, 190u, 255u, 255u, 128u,
    128u, 128u,  22u, 100u, 174u, 245u, 186u, 161u, 255u, 199u, 128u, 128u, 128u,   1u, 182u, 249u,
    255u, 232u, 235u, 128u, 128u, 128u, 128u, 128u, 124u, 143u, 241u, 255u, 227u, 234u, 128u, 128u,
    128u, 128u, 128u,  35u,  77u, 181u, 251u, 193u, 211u, 255u, 205u, 128u, 128u, 128u,   1u, 157u,
    247u, 255u, 236u, 231u, 255u, 255u, 128u, 128u, 128u, 121u, 141u, 235u, 255u, 225u, 227u, 255u,
    255u, 128u, 128u, 128u,  45u,  99u, 188u, 251u, 195u, 217u, 255u, 224u, 128u, 128u, 128u,   1u,
      1u, 251u, 255u, 213u, 255u, 128u, 128u, 128u, 128u, 128u, 203u,   1u, 248u, 255u, 255u, 128u,
    128u, 128u, 128u, 128u, 128u, 137u,   1u, 177u, 255u, 224u, 255u, 128u, 128u, 128u, 128u, 128u,
    253u,   9u, 248u, 251u, 207u, 208u, 255u, 192u, 128u, 128u, 128u, 175u,  13u, 224u, 243u, 193u,
    185u, 249u, 198u, 255u, 255u, 128u,  73u,  17u, 171u, 221u, 161u, 179u, 236u, 167u, 255u, 234u,
    128u,   1u,  95u, 247u, 253u, 212u, 183u, 255u, 255u, 128u, 128u, 128u, 239u,  90u, 244u, 250u,
    211u, 209u, 255u, 255u, 128u, 128u, 128u, 155u,  77u, 195u, 248u, 188u, 195u, 255u, 255u, 128u,
    128u, 128u,   1u,  24u, 239u, 251u, 218u, 219u, 255u, 205u, 128u, 128u, 128u, 201u,  51u, 219u,
    255u, 196u, 186u, 128u, 128u, 128u, 128u, 128u,  69u,  46u, 190u, 239u, 201u, 218u, 255u, 228u,
    128u, 128u, 128u,   1u, 191u, 251u, 255u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 223u, 165u,
    249u, 255u, 213u, 255u, 128u, 128u, 128u, 128u, 128u, 141u, 124u, 248u, 255u, 255u, 128u, 128u,
    128u, 128u, 128u, 128u,   1u,  16u, 248u, 255u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 190u,
     36u, 230u, 255u, 236u, 255u, 128u, 128u, 128u, 128u, 128u, 149u,   1u, 255u, 128u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u,   1u, 226u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
    247u, 192u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 240u, 128u, 255u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u,   1u, 134u, 252u, 255u, 255u, 128u, 128u, 128u, 128u, 128u,
    128u, 213u,  62u, 250u, 255u, 255u, 128u, 128u, 128u, 128u, 128u, 128u,  55u,  93u, 255u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 202u,  24u, 213u, 235u, 186u, 191u, 220u, 160u,
    240u, 175u, 255u, 126u,  38u, 182u, 232u, 169u, 184u, 228u, 174u, 255u, 187u, 128u,  61u,  46u,
    138u, 219u, 151u, 178u, 240u, 170u, 255u, 216u, 128u,   1u, 112u, 230u, 250u, 199u, 191u, 247u,
    159u, 255u, 255u, 128u, 166u, 109u, 228u, 252u, 211u, 215u, 255u, 174u, 128u, 128u, 128u,  39u,
     77u, 162u, 232u, 172u, 180u, 245u, 178u, 255u, 255u, 128u,   1u,  52u, 220u, 246u, 198u, 199u,
    249u, 220u, 255u, 255u, 128u, 124u,  74u, 191u, 243u, 183u, 193u, 250u, 221u, 255u, 255u, 128u,
     24u,  71u, 130u, 219u, 154u, 170u, 243u, 182u, 255u, 255u, 128u,   1u, 182u, 225u, 249u, 219u,
    240u, 255u, 224u, 128u, 128u, 128u, 149u, 150u, 226u, 252u, 216u, 205u, 255u, 171u, 128u, 128u,
    128u,  28u, 108u, 170u, 242u, 183u, 194u, 254u, 223u, 255u, 255u, 128u,   1u,  81u, 230u, 252u,
    204u, 203u, 255u, 192u, 128u, 128u, 128u, 123u, 102u, 209u, 247u, 188u, 196u, 255u, 233u, 128u,
    128u, 128u,  20u,  95u, 153u, 243u, 164u, 173u, 255u, 203u, 128u, 128u, 128u,   1u, 222u, 248u,
    255u, 216u, 213u, 128u, 128u, 128u, 128u, 128u, 168u, 175u, 246u, 252u, 235u, 205u, 255u, 255u,
    128u, 128u, 128u,  47u, 116u, 215u, 255u, 211u, 212u, 255u, 255u, 128u, 128u, 128u,   1u, 121u,
    236u, 253u, 212u, 214u, 255u, 255u, 128u, 128u, 128u, 141u,  84u, 213u, 252u, 201u, 202u, 255u,
    219u, 128u, 128u, 128u,  42u,  80u, 160u, 240u, 162u, 185u, 255u, 205u, 128u, 128u, 128u,   1u,
      1u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 244u,   1u, 255u, 128u, 128u, 128u,
    128u, 128u, 128u, 128u, 128u, 238u,   1u, 255u, 128u, 128u, 128u, 128u, 128u, 128u, 128u, 128u,
};

[[nodiscard]] constexpr u8 clamp_u8(i32 v) noexcept {
    return (v < 0) ? u8{0} : ((v > 255) ? u8{255} : as<u8>(v));
}

[[nodiscard]] constexpr i8 clamp_i8(i32 v) noexcept {
    return (v < -128) ? i8{-128} : ((v > 127) ? i8{127} : as<i8>(v));
}

[[nodiscard]] constexpr u32 read_u24_le(const u8* p) noexcept {
    return as<u32>(p[0]) | (as<u32>(p[1]) << 8) | (as<u32>(p[2]) << 16);
}

// ============================================================================
// 2. VP8L Lossless Bitstream Decoder (Transforms, ColorCache, Meta-Huffman, LZ77)
// ============================================================================

class Vp8lBitReader {
public:
    Vp8lBitReader(const u8* data, usize len) noexcept : m_data(data), m_len(len) {}

    [[nodiscard]] bool eos() const noexcept { return m_error; }

    [[nodiscard]] u32 read_bits(i32 n) noexcept {
        if (n <= 0) return 0u;
        refill();
        if (m_bit_count < n) {
            if (m_pos >= m_len) {
                m_error = true;
                return 0u;
            }
        }
        const u32 mask = (n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
        const u32 val = as<u32>(m_buf & mask);
        m_buf >>= n;
        m_bit_count -= n;
        return val;
    }

    [[nodiscard]] u32 read_bit() noexcept { return read_bits(1); }

    [[nodiscard]] u32 peek_bits(i32 n) noexcept {
        refill();
        const u32 mask = (1u << n) - 1u;
        return as<u32>(m_buf & mask);
    }

    void consume_bits(i32 n) noexcept {
        if (m_bit_count < n) {
            m_error = true;
            m_bit_count = 0;
            m_buf = 0;
            return;
        }
        m_buf >>= n;
        m_bit_count -= n;
    }

private:
    void refill() noexcept {
        while (m_bit_count <= 56 && m_pos < m_len) {
            m_buf |= as<u64>(m_data[m_pos++]) << m_bit_count;
            m_bit_count += 8;
        }
    }

    const u8* m_data = nullptr;
    usize m_len = 0;
    usize m_pos = 0;
    u64 m_buf = 0;
    i32 m_bit_count = 0;
    bool m_error = false;
};

struct Vp8lHuffTree {
    static constexpr i32 kMaxBits = 15;
    static constexpr i32 kFastBits = 9;
    static constexpr usize kFastSize = usize{1} << kFastBits;

    bool is_single = false;
    bool is_simple_two = false;
    u16 sym0 = 0;
    u16 sym1 = 0;
    // Fast 9-bit reversed-code LUT: `(len << 12) | sym` when len <= 9, or `0` when > 9 bits.
    u16 fast_lut[kFastSize]{};
    // Fallback canonical table for codes of length 10..15.
    u16 counts[kMaxBits + 1]{};
    u16 first_code[kMaxBits + 1]{};
    u16 first_index[kMaxBits + 1]{};
    ArenaArray<u16> sorted_syms;

    explicit Vp8lHuffTree(Arena& arena) noexcept : sorted_syms(arena) {}

    [[nodiscard]] static constexpr u32 reverse_bits(u32 v, i32 len) noexcept {
        u32 r = 0u;
        for (i32 i = 0; i < len; ++i) {
            r = (r << 1) | (v & 1u);
            v >>= 1;
        }
        return r;
    }

    [[nodiscard]] bool build(ArrayRef<u8> code_lengths, Arena& arena) {
        const usize n = code_lengths.size();
        for (i32 b = 0; b <= kMaxBits; ++b) {
            counts[b] = 0;
            first_code[b] = 0;
            first_index[b] = 0;
        }

        usize non_zero = 0;
        u16 last_nz_sym = 0;
        for (usize i = 0; i < n; ++i) {
            const u8 cl = code_lengths[i];
            if (cl > kMaxBits) return false;
            if (cl > 0) {
                ++counts[cl];
                ++non_zero;
                last_nz_sym = as<u16>(i);
            }
        }

        if (non_zero == 0) {
            return false;
        }
        if (non_zero == 1) {
            // In VP8L normal code-length mode, a single symbol with code_length == 1 consumes 0 or 1 bit?
            // Per VP8L spec, normal tree with 1 symbol must have code_length == 1 (consumes 1 bit == 0? No: Kraft sum!).
            // Wait: in VP8L, single-symbol normal Huffman tree has counts[1]==1 (incomplete) or counts==0; if counts[1]==1, check Kraft:
            if (counts[1] != 1) return false;
            is_single = false;
            is_simple_two = true;
            sym0 = last_nz_sym;
            sym1 = last_nz_sym;
            return true;
        }

        // Verify Kraft-McMillan completeness (`sum(counts[b] * 2^(15 - b)) == 2^15`).
        u32 kraft = 0;
        for (i32 b = 1; b <= kMaxBits; ++b) {
            kraft += as<u32>(counts[b]) << (kMaxBits - b);
        }
        if (kraft != (1u << kMaxBits)) {
            return false;
        }

        u16 code = 0;
        u16 idx = 0;
        u16 next_idx[kMaxBits + 1]{};
        for (i32 b = 1; b <= kMaxBits; ++b) {
            code = as<u16>((code + counts[b - 1]) << 1);
            first_code[b] = code;
            first_index[b] = idx;
            next_idx[b] = idx;
            idx = as<u16>(idx + counts[b]);
        }

        sorted_syms = ArenaArray<u16>(arena, non_zero);
        sorted_syms.resize(non_zero);
        for (usize k = 0; k < kFastSize; ++k) {
            fast_lut[k] = 0;
        }

        u16 next_code[kMaxBits + 1]{};
        for (i32 b = 1; b <= kMaxBits; ++b) {
            next_code[b] = first_code[b];
        }

        for (usize i = 0; i < n; ++i) {
            const u8 cl = code_lengths[i];
            if (cl == 0) continue;
            const u16 c = next_code[cl]++;
            sorted_syms[next_idx[cl]++] = as<u16>(i);
            if (cl <= kFastBits) {
                const u32 rev = reverse_bits(c, cl);
                const u16 entry = as<u16>((as<u16>(cl) << 12) | as<u16>(i));
                const u32 step = 1u << cl;
                for (u32 slot = rev; slot < kFastSize; slot += step) {
                    fast_lut[slot] = entry;
                }
            }
        }
        is_single = false;
        is_simple_two = false;
        return true;
    }

    [[nodiscard]] u16 decode(Vp8lBitReader& br) const noexcept {
        if (is_single) {
            return sym0;
        }
        if (is_simple_two) {
            return (br.read_bit() == 0u) ? sym0 : sym1;
        }
        const u32 peek = br.peek_bits(kMaxBits);
        const u16 fast = fast_lut[peek & (kFastSize - 1u)];
        if (fast != 0u) {
            const i32 cl = as<i32>(fast >> 12);
            br.consume_bits(cl);
            return as<u16>(fast & 0x0FFFu);
        }
        u32 code = 0;
        for (i32 b = 1; b <= kMaxBits; ++b) {
            code = (code << 1) | ((peek >> (b - 1)) & 1u);
            if (b > kFastBits) {
                const u32 fc = first_code[b];
                if (code >= fc && code - fc < counts[b]) {
                    br.consume_bits(b);
                    return sorted_syms[first_index[b] + (code - fc)];
                }
            }
        }
        keel::discard(br.read_bits(32)); // Force EOS on invalid codeword
        return 0;
    }
};

[[nodiscard]] bool read_vp8l_huff_tree(Vp8lBitReader& br, usize alphabet_size, Vp8lHuffTree& tree, Arena& arena) {
    const u32 is_simple = br.read_bit();
    if (br.eos()) return false;

    if (is_simple != 0u) {
        const u32 num_syms = br.read_bit() + 1u;
        const u32 first_8 = br.read_bit();
        const u16 s0 = as<u16>(br.read_bits((first_8 != 0u) ? 8 : 1));
        if (s0 >= alphabet_size) return false;
        if (num_syms == 1u) {
            tree.is_single = true;
            tree.is_simple_two = false;
            tree.sym0 = s0;
            return !br.eos();
        }
        const u16 s1 = as<u16>(br.read_bits(8));
        if (s1 >= alphabet_size) return false;
        tree.is_single = false;
        tree.is_simple_two = true;
        tree.sym0 = s0;
        tree.sym1 = s1;
        return !br.eos();
    }

    const u32 num_cl = br.read_bits(4) + 4u;
    u8 cl_lengths[19]{};
    for (u32 i = 0; i < num_cl; ++i) {
        cl_lengths[kCodeLengthCodeOrder[i]] = as<u8>(br.read_bits(3));
    }
    if (br.eos()) return false;

    Vp8lHuffTree cl_tree(arena);
    // Special case: a single non-zero code length in `cl_lengths` with value > 0?
    // In VP8L, `cl_tree` follows the exact same Kraft rule, except if only 1 symbol in `cl_lengths` is non-zero!
    usize cl_nz = 0;
    u16 cl_only = 0;
    for (usize i = 0; i < 19u; ++i) {
        if (cl_lengths[i] > 0) {
            ++cl_nz;
            cl_only = as<u16>(i);
        }
    }
    if (cl_nz == 1u) {
        cl_tree.is_single = true;
        cl_tree.sym0 = cl_only;
    } else if (!cl_tree.build(ArrayRef<u8>(cl_lengths, 19u), arena)) {
        return false;
    }

    usize max_symbol = alphabet_size;
    if (br.read_bit() != 0u) {
        const i32 length_nbits = 2 + 2 * as<i32>(br.read_bits(3));
        max_symbol = 2u + as<usize>(br.read_bits(length_nbits));
        if (max_symbol > alphabet_size) {
            return false;
        }
    }

    ArenaArray<u8> code_lengths(arena, alphabet_size);
    code_lengths.resize(alphabet_size);

    u8 prev_code_len = 8u;
    usize symbol = 0;
    while (symbol < alphabet_size && max_symbol > 0) {
        if (br.eos()) return false;
        --max_symbol;
        const u16 code_len = cl_tree.decode(br);
        if (code_len < 16u) {
            code_lengths[symbol++] = as<u8>(code_len);
            if (code_len != 0u) {
                prev_code_len = as<u8>(code_len);
            }
        } else {
            usize repeat = 0;
            u8 rep_val = 0;
            if (code_len == 16u) {
                repeat = 3u + as<usize>(br.read_bits(2));
                rep_val = prev_code_len;
            } else if (code_len == 17u) {
                repeat = 3u + as<usize>(br.read_bits(3));
            } else if (code_len == 18u) {
                repeat = 11u + as<usize>(br.read_bits(7));
            } else {
                return false;
            }
            if (symbol + repeat > alphabet_size) {
                return false;
            }
            for (usize k = 0; k < repeat; ++k) {
                code_lengths[symbol++] = rep_val;
            }
        }
    }
    if (br.eos()) return false;

    usize nz_count = 0;
    u16 only_sym = 0;
    for (usize i = 0; i < alphabet_size; ++i) {
        if (code_lengths[i] > 0) {
            ++nz_count;
            only_sym = as<u16>(i);
        }
    }
    if (nz_count == 1u) {
        tree.is_single = true;
        tree.is_simple_two = false;
        tree.sym0 = only_sym;
        return true;
    }
    return tree.build(code_lengths.as_ref(), arena);
}

struct Vp8lHuffGroup {
    Vp8lHuffTree trees[5];

    explicit Vp8lHuffGroup(Arena& arena) noexcept
        : trees{Vp8lHuffTree(arena), Vp8lHuffTree(arena), Vp8lHuffTree(arena), Vp8lHuffTree(arena), Vp8lHuffTree(arena)} {}
};

[[nodiscard]] constexpr u32 sub_sample_size(u32 size, i32 sampling_bits) noexcept {
    return (size + (1u << sampling_bits) - 1u) >> sampling_bits;
}

[[nodiscard]] constexpr u32 add_pixels_mod256(u32 a, u32 b) noexcept {
    const u32 alpha_and_green = (a & 0xFF00FF00u) + (b & 0xFF00FF00u);
    const u32 red_and_blue = (a & 0x00FF00FFu) + (b & 0x00FF00FFu);
    return (alpha_and_green & 0xFF00FF00u) | (red_and_blue & 0x00FF00FFu);
}

[[nodiscard]] constexpr u32 average2_pixels(u32 a, u32 b) noexcept {
    return (a & b) + (((a ^ b) & 0xFEFEFEFEu) >> 1);
}

[[nodiscard]] constexpr u32 clamp_add_sub_full(u32 a, u32 b, u32 c) noexcept {
    const u8 a0 = clamp_u8(as<i32>((a >> 24) & 0xFFu) + as<i32>((b >> 24) & 0xFFu) - as<i32>((c >> 24) & 0xFFu));
    const u8 r0 = clamp_u8(as<i32>((a >> 16) & 0xFFu) + as<i32>((b >> 16) & 0xFFu) - as<i32>((c >> 16) & 0xFFu));
    const u8 g0 = clamp_u8(as<i32>((a >> 8) & 0xFFu) + as<i32>((b >> 8) & 0xFFu) - as<i32>((c >> 8) & 0xFFu));
    const u8 b0 = clamp_u8(as<i32>(a & 0xFFu) + as<i32>(b & 0xFFu) - as<i32>(c & 0xFFu));
    return (as<u32>(a0) << 24) | (as<u32>(r0) << 16) | (as<u32>(g0) << 8) | as<u32>(b0);
}

[[nodiscard]] constexpr u32 clamp_add_sub_half(u32 a, u32 b) noexcept {
    auto ch = [](i32 x, i32 y) constexpr noexcept -> u8 { return clamp_u8(x + (x - y) / 2); };
    const u8 a0 = ch(as<i32>((a >> 24) & 0xFFu), as<i32>((b >> 24) & 0xFFu));
    const u8 r0 = ch(as<i32>((a >> 16) & 0xFFu), as<i32>((b >> 16) & 0xFFu));
    const u8 g0 = ch(as<i32>((a >> 8) & 0xFFu), as<i32>((b >> 8) & 0xFFu));
    const u8 b0 = ch(as<i32>(a & 0xFFu), as<i32>(b & 0xFFu));
    return (as<u32>(a0) << 24) | (as<u32>(r0) << 16) | (as<u32>(g0) << 8) | as<u32>(b0);
}

[[nodiscard]] inline u32 select_predictor(u32 l, u32 t, u32 tl) noexcept {
    auto sub3 = [](i32 a, i32 b, i32 c) noexcept -> i32 {
        const i32 pa = keel::abs(b - c);
        const i32 pb = keel::abs(a - c);
        return pa - pb;
    };
    const i32 diff =
        sub3(as<i32>((l >> 24) & 0xFFu), as<i32>((t >> 24) & 0xFFu), as<i32>((tl >> 24) & 0xFFu)) +
        sub3(as<i32>((l >> 16) & 0xFFu), as<i32>((t >> 16) & 0xFFu), as<i32>((tl >> 16) & 0xFFu)) +
        sub3(as<i32>((l >> 8) & 0xFFu), as<i32>((t >> 8) & 0xFFu), as<i32>((tl >> 8) & 0xFFu)) +
        sub3(as<i32>(l & 0xFFu), as<i32>(t & 0xFFu), as<i32>(tl & 0xFFu));
    return (diff < 0) ? l : t;
}

[[nodiscard]] inline u32 eval_vp8l_predictor(u8 mode, u32 left, const u32* top_ptr) noexcept {
    switch (mode) {
        case 0u:  return 0xFF000000u;
        case 1u:  return left;
        case 2u:  return top_ptr[0];
        case 3u:  return top_ptr[1];
        case 4u:  return top_ptr[-1];
        case 5u:  return average2_pixels(average2_pixels(left, top_ptr[1]), top_ptr[0]);
        case 6u:  return average2_pixels(left, top_ptr[-1]);
        case 7u:  return average2_pixels(left, top_ptr[0]);
        case 8u:  return average2_pixels(top_ptr[-1], top_ptr[0]);
        case 9u:  return average2_pixels(top_ptr[0], top_ptr[1]);
        case 10u: return average2_pixels(average2_pixels(left, top_ptr[-1]), average2_pixels(top_ptr[0], top_ptr[1]));
        case 11u: return select_predictor(left, top_ptr[0], top_ptr[-1]);
        case 12u: return clamp_add_sub_full(left, top_ptr[0], top_ptr[-1]);
        case 13u: return clamp_add_sub_half(average2_pixels(left, top_ptr[0]), top_ptr[-1]);
        default:  return 0xFF000000u;
    }
}

[[nodiscard]] inline u32 decode_lz77_prefix_val(u32 prefix_code, Vp8lBitReader& br) noexcept {
    if (prefix_code < 4u) {
        return prefix_code + 1u;
    }
    const i32 extra_bits = as<i32>((prefix_code - 2u) >> 1);
    const u32 offset = (2u + (prefix_code & 1u)) << extra_bits;
    return offset + br.read_bits(extra_bits) + 1u;
}

struct Vp8lTransform {
    u8 type = 0; // 0=Predictor, 1=Color, 2=SubtractGreen, 3=ColorIndexing
    i32 bits = 0;
    u32 orig_width = 0;
    u32 sub_w = 0;
    u32 sub_h = 0;
    Array<u32> data;
};

[[nodiscard]] Result<Array<u32>> decode_vp8l_entropy_image(
    Vp8lBitReader& br, u32 width, u32 height, bool allow_meta, Arena& arena, Allocator* out_alloc, i32 depth = 0) {
    if (depth > 3 || width == 0 || height == 0) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const usize num_pixels = as<usize>(width) * as<usize>(height);

    // 1. Optional Color Cache
    u32 cache_bits = 0;
    Array<u32> color_cache(arena.allocator());
    if (br.read_bit() != 0u) {
        cache_bits = br.read_bits(4);
        if (cache_bits < 1u || cache_bits > 11u) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        color_cache.resize(usize{1} << cache_bits, u32{0});
    }

    // 2. Optional Meta-Huffman prefix image
    u32 huff_bits = 0;
    u32 huff_xsize = 0;
    u32 num_groups = 1u;
    Array<u32> entropy_img(arena.allocator());
    if (allow_meta && br.read_bit() != 0u) {
        huff_bits = br.read_bits(3) + 2u;
        huff_xsize = sub_sample_size(width, as<i32>(huff_bits));
        const u32 huff_ysize = sub_sample_size(height, as<i32>(huff_bits));
        KEEL_TRY_ASSIGN(entropy_img,
                        decode_vp8l_entropy_image(br, huff_xsize, huff_ysize, false, arena, arena.allocator(), depth + 1));
        u32 max_grp = 0;
        for (usize i = 0; i < entropy_img.size(); ++i) {
            const u32 grp = (entropy_img[i] >> 8) & 0xFFFFu;
            entropy_img[i] = grp;
            if (grp > max_grp) max_grp = grp;
        }
        if (max_grp >= 65535u) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        num_groups = max_grp + 1u;
    }
    if (br.eos()) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    // 3. Read Huffman groups
    const usize green_alphabet = 256u + 24u + ((cache_bits > 0u) ? (usize{1} << cache_bits) : 0u);
    const usize alphas[5] = {green_alphabet, 256u, 256u, 256u, 40u};

    ArenaArray<Vp8lHuffGroup> groups(arena, num_groups);
    for (u32 g = 0; g < num_groups; ++g) {
        groups.push_back(Vp8lHuffGroup(arena));
        Vp8lHuffGroup& grp = groups[g];
        for (i32 t = 0; t < 5; ++t) {
            if (!read_vp8l_huff_tree(br, alphas[t], grp.trees[t], arena)) {
                return ErrorCode::InvalidData;
            }
        }
    }

    // 4. Decode ARGB pixels
    Array<u32> pixels(num_pixels, u32{0}, out_alloc);
    u32* dst = pixels.data();
    const u32 cache_shift = (cache_bits > 0u) ? (32u - cache_bits) : 0u;
    const bool has_meta = !entropy_img.empty();

    usize pos = 0;
    u32 x = 0;
    u32 y = 0;
    const Vp8lHuffGroup* cur_grp = &groups[0];
    if (has_meta) {
        cur_grp = &groups[entropy_img[0]];
    }

    while (pos < num_pixels) {
        if (has_meta) {
            const u32 gx = x >> huff_bits;
            const u32 gy = y >> huff_bits;
            cur_grp = &groups[entropy_img[as<usize>(gy) * as<usize>(huff_xsize) + as<usize>(gx)]];
        }

        const u16 code = cur_grp->trees[0].decode(br);
        if (br.eos()) [[unlikely]] {
            return ErrorCode::InvalidData;
        }

        if (code < 256u) {
            const u32 red = cur_grp->trees[1].decode(br);
            const u32 blue = cur_grp->trees[2].decode(br);
            const u32 alpha = cur_grp->trees[3].decode(br);
            if (br.eos()) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u32 argb = (alpha << 24) | (red << 16) | (as<u32>(code) << 8) | blue;
            dst[pos++] = argb;
            if (cache_bits > 0u) {
                color_cache[(0x1E35A7BDu * argb) >> cache_shift] = argb;
            }
            if (++x == width) {
                x = 0;
                ++y;
            }
        } else if (code < 280u) {
            const u32 length = decode_lz77_prefix_val(as<u32>(code) - 256u, br);
            const u16 dist_sym = cur_grp->trees[4].decode(br);
            const u32 plane_code = decode_lz77_prefix_val(dist_sym, br);
            if (br.eos()) [[unlikely]] {
                return ErrorCode::InvalidData;
            }

            isize dist = 1;
            if (plane_code > 120u) {
                dist = as<isize>(plane_code - 120u);
            } else {
                const u8 packed = kPlaneToCoordsPacked[plane_code - 1u];
                const isize dx = 8 - as<isize>(packed & 15u);
                const isize dy = as<isize>(packed >> 4);
                dist = dy * as<isize>(width) + dx;
                if (dist < 1) dist = 1;
            }

            if (as<usize>(dist) > pos || pos + as<usize>(length) > num_pixels) [[unlikely]] {
                return ErrorCode::InvalidData;
            }

            const usize d_off = as<usize>(dist);
            for (u32 k = 0; k < length; ++k) {
                const u32 argb = dst[pos - d_off];
                dst[pos++] = argb;
                if (cache_bits > 0u) {
                    color_cache[(0x1E35A7BDu * argb) >> cache_shift] = argb;
                }
                if (++x == width) {
                    x = 0;
                    ++y;
                }
            }
        } else {
            const usize idx = as<usize>(code) - 280u;
            if (idx >= color_cache.size()) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u32 argb = color_cache[idx];
            dst[pos++] = argb;
            // Note: Color cache is NOT updated on a cache hit (it already holds `argb` at `idx`!).
            if (++x == width) {
                x = 0;
                ++y;
            }
        }
    }

    return pixels;
}

void apply_inverse_transform(const Vp8lTransform& tr, Array<u32>& pixels, u32& cur_w, u32 cur_h, Allocator* alloc) {
    const usize w = cur_w;
    const usize h = cur_h;
    u32* p = pixels.data();

    if (tr.type == 2u) { // SubtractGreen
        const usize n = w * h;
        for (usize i = 0; i < n; ++i) {
            const u32 argb = p[i];
            const u32 g = (argb >> 8) & 0xFFu;
            const u32 r = ((argb >> 16) + g) & 0xFFu;
            const u32 b = (argb + g) & 0xFFu;
            p[i] = (argb & 0xFF00FF00u) | (r << 16) | b;
        }
    } else if (tr.type == 1u) { // CrossColorTransform
        const i32 bits = tr.bits;
        const usize bw = tr.sub_w;
        const u32* cmap = tr.data.data();
        for (usize y = 0; y < h; ++y) {
            const u32* crow = cmap + (y >> bits) * bw;
            u32* prow = p + y * w;
            for (usize x = 0; x < w; ++x) {
                const u32 ctrans = crow[x >> bits];
                const i32 g_to_r = as<i8>(ctrans & 0xFFu);
                const i32 g_to_b = as<i8>((ctrans >> 8) & 0xFFu);
                const i32 r_to_b = as<i8>((ctrans >> 16) & 0xFFu);

                const u32 argb = prow[x];
                const u8 g = as<u8>((argb >> 8) & 0xFFu);
                u8 r = as<u8>((argb >> 16) & 0xFFu);
                u8 b = as<u8>(argb & 0xFFu);

                r = as<u8>((as<i32>(r) + ((g_to_r * as<i32>(as<i8>(g))) >> 5)) & 0xFF);
                i32 tb = as<i32>(b) + ((g_to_b * as<i32>(as<i8>(g))) >> 5);
                tb += (r_to_b * as<i32>(as<i8>(r))) >> 5;
                b = as<u8>(tb & 0xFF);
                prow[x] = (argb & 0xFF00FF00u) | (as<u32>(r) << 16) | as<u32>(b);
            }
        }
    } else if (tr.type == 0u) { // PredictorTransform
        const i32 bits = tr.bits;
        const usize bw = tr.sub_w;
        const u32* mdata = tr.data.data();

        // Top-left (0, 0)
        p[0] = add_pixels_mod256(p[0], 0xFF000000u);
        // Top row (y == 0, x = 1..w-1)
        for (usize x = 1; x < w; ++x) {
            p[x] = add_pixels_mod256(p[x], p[x - 1]);
        }
        // Remaining rows (y = 1..h-1): note at `x == w - 1`, `top_ptr[1]` naturally reads `cur_row[0]`!
        for (usize y = 1; y < h; ++y) {
            u32* cur_row = p + y * w;
            const u32* prev_row = cur_row - w;
            const u32* mrow = mdata + (y >> bits) * bw;
            cur_row[0] = add_pixels_mod256(cur_row[0], prev_row[0]);
            for (usize x = 1; x < w; ++x) {
                const u8 mode = as<u8>((mrow[x >> bits] >> 8) & 0xFFu);
                const u32 pred = eval_vp8l_predictor(mode, cur_row[x - 1], prev_row + x);
                cur_row[x] = add_pixels_mod256(cur_row[x], pred);
            }
        }
    } else if (tr.type == 3u) { // ColorIndexingTransform (Palette)
        const u32 full_w = tr.orig_width;
        const usize pal_size = tr.data.size();
        const u32* pal = tr.data.data();
        const i32 width_bits = tr.bits;

        if (width_bits == 0) {
            const usize n = as<usize>(full_w) * h;
            for (usize i = 0; i < n; ++i) {
                const usize idx = (p[i] >> 8) & 0xFFu;
                p[i] = (idx < pal_size) ? pal[idx] : 0u;
            }
        } else {
            Array<u32> unpacked(as<usize>(full_w) * h, u32{0}, alloc);
            const i32 pixels_per_byte = 1 << width_bits;
            const i32 bits_per_index = 8 >> width_bits;
            const u32 idx_mask = (1u << bits_per_index) - 1u;

            for (usize y = 0; y < h; ++y) {
                const u32* srow = p + y * w;
                u32* drow = unpacked.data() + y * as<usize>(full_w);
                usize dx = 0;
                for (usize sx = 0; sx < w && dx < full_w; ++sx) {
                    u32 packed = (srow[sx] >> 8) & 0xFFu;
                    for (i32 k = 0; k < pixels_per_byte && dx < full_w; ++k) {
                        const usize idx = packed & idx_mask;
                        drow[dx++] = (idx < pal_size) ? pal[idx] : 0u;
                        packed >>= bits_per_index;
                    }
                }
            }
            pixels = keel::move(unpacked);
            cur_w = full_w;
        }
    }
}

[[nodiscard]] Result<Array<u32>> decode_vp8l_stream(
    const u8* data, usize len, u32 width, u32 height, Arena& arena, Allocator* out_alloc) {
    Vp8lBitReader br(data, len);

    u32 cur_w = width;
    const u32 cur_h = height;
    u8 seen_transforms = 0;
    Vp8lTransform transforms[4]{};
    i32 num_transforms = 0;

    while (br.read_bit() != 0u) {
        if (br.eos() || num_transforms >= 4) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        const u8 tr_type = as<u8>(br.read_bits(2));
        if ((seen_transforms & (1u << tr_type)) != 0u) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        seen_transforms = as<u8>(seen_transforms | (1u << tr_type));

        Vp8lTransform& tr = transforms[num_transforms++];
        tr.type = tr_type;
        tr.orig_width = cur_w;

        if (tr_type == 0u || tr_type == 1u) {
            tr.bits = as<i32>(br.read_bits(3)) + 2;
            tr.sub_w = sub_sample_size(cur_w, tr.bits);
            tr.sub_h = sub_sample_size(cur_h, tr.bits);
            KEEL_TRY_ASSIGN(tr.data,
                            decode_vp8l_entropy_image(br, tr.sub_w, tr.sub_h, false, arena, arena.allocator()));
        } else if (tr_type == 2u) {
            // SubtractGreen has no bitstream payload.
        } else if (tr_type == 3u) {
            const u32 pal_size = br.read_bits(8) + 1u;
            KEEL_TRY_ASSIGN(tr.data, decode_vp8l_entropy_image(br, pal_size, 1u, false, arena, arena.allocator()));
            for (u32 i = 1; i < pal_size; ++i) {
                tr.data[i] = add_pixels_mod256(tr.data[i], tr.data[i - 1]);
            }
            if (pal_size <= 2u) {
                tr.bits = 3;
            } else if (pal_size <= 4u) {
                tr.bits = 2;
            } else if (pal_size <= 16u) {
                tr.bits = 1;
            } else {
                tr.bits = 0;
            }
            cur_w = sub_sample_size(cur_w, tr.bits);
        }
    }
    if (br.eos()) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    KEEL_TRY_ASSIGN(Array<u32> pixels,
                    decode_vp8l_entropy_image(br, cur_w, cur_h, true, arena, out_alloc));

    for (i32 t = num_transforms - 1; t >= 0; --t) {
        apply_inverse_transform(transforms[t], pixels, cur_w, cur_h, out_alloc);
    }
    if (cur_w != width || pixels.size() != as<usize>(width) * as<usize>(height)) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    return pixels;
}

// ============================================================================
// 3. ALPH Chunk Decoder (Uncompressed & Lossless VP8L + Spatial Unfiltering)
// ============================================================================

[[nodiscard]] Result<Array<u8>> decode_alph_chunk(
    const u8* data, usize len, u32 width, u32 height, Arena& arena, Allocator* out_alloc) {
    if (len < 1u || width == 0 || height == 0) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const u8 hdr = data[0];
    if ((hdr & 0xC0u) != 0u) [[unlikely]] {
        return ErrorCode::InvalidData; // Reserved bits must be 0
    }
    const u8 compression = hdr & 0x03u;
    const u8 filtering = (hdr >> 2) & 0x03u;
    const usize npix = as<usize>(width) * as<usize>(height);

    Array<u8> alpha(npix, u8{255}, out_alloc);
    if (compression == 0u) {
        if (len - 1u < npix) [[unlikely]] {
            return ErrorCode::EndOfFile;
        }
        mem_copy(alpha.data(), data + 1u, npix);
    } else if (compression == 1u) {
        ArenaTemp tmp = arena.begin_temp();
        KEEL_TRY_ASSIGN(Array<u32> argb,
                        decode_vp8l_stream(data + 1u, len - 1u, width, height, arena, tmp.allocator()));
        u8* dst = alpha.data();
        for (usize i = 0; i < npix; ++i) {
            dst[i] = as<u8>((argb[i] >> 8) & 0xFFu);
        }
    } else {
        return ErrorCode::InvalidData;
    }

    u8* a = alpha.data();
    const usize w = width;
    const usize h = height;
    if (filtering == 1u) { // Horizontal
        for (usize x = 1; x < w; ++x) {
            a[x] = as<u8>(a[x] + a[x - 1]);
        }
        for (usize y = 1; y < h; ++y) {
            u8* row = a + y * w;
            row[0] = as<u8>(row[0] + row[-as<isize>(w)]);
            for (usize x = 1; x < w; ++x) {
                row[x] = as<u8>(row[x] + row[x - 1]);
            }
        }
    } else if (filtering == 2u) { // Vertical
        for (usize x = 1; x < w; ++x) {
            a[x] = as<u8>(a[x] + a[x - 1]);
        }
        for (usize y = 1; y < h; ++y) {
            u8* row = a + y * w;
            const u8* prev = row - w;
            for (usize x = 0; x < w; ++x) {
                row[x] = as<u8>(row[x] + prev[x]);
            }
        }
    } else if (filtering == 3u) { // Gradient
        for (usize x = 1; x < w; ++x) {
            a[x] = as<u8>(a[x] + a[x - 1]);
        }
        for (usize y = 1; y < h; ++y) {
            u8* row = a + y * w;
            const u8* prev = row - w;
            row[0] = as<u8>(row[0] + prev[0]);
            for (usize x = 1; x < w; ++x) {
                const i32 pred = clamp_u8(as<i32>(row[x - 1]) + as<i32>(prev[x]) - as<i32>(prev[x - 1]));
                row[x] = as<u8>(row[x] + pred);
            }
        }
    }

    return alpha;
}

// ============================================================================
// 4. RFC 6386 VP8 Lossy Keyframe Intra Decoder
// ============================================================================

class Vp8BoolDecoder {
public:
    Vp8BoolDecoder() noexcept = default;

    Vp8BoolDecoder(const u8* data, usize len) noexcept
        : m_data(data), m_len(len), m_pos(0), m_range(255u), m_value(0u), m_bits(8) {
        const u32 b0 = (m_pos < m_len) ? as<u32>(m_data[m_pos++]) : 0u;
        const u32 b1 = (m_pos < m_len) ? as<u32>(m_data[m_pos++]) : 0u;
        m_value = (b0 << 8) | b1;
    }

    [[nodiscard]] i32 get_bit(u8 prob) noexcept {
        const u32 split = 1u + (((m_range - 1u) * as<u32>(prob)) >> 8);
        const u32 big_split = split << 8;
        i32 bit = 0;
        if (m_value >= big_split) {
            bit = 1;
            m_range -= split;
            m_value -= big_split;
        } else {
            m_range = split;
        }
        while (m_range < 128u) {
            m_value <<= 1;
            m_range <<= 1;
            if (--m_bits == 0) {
                const u32 next_b = (m_pos < m_len) ? as<u32>(m_data[m_pos++]) : 0u;
                m_value |= next_b;
                m_bits = 8;
            }
        }
        return bit;
    }

    [[nodiscard]] u32 get_uint(i32 num_bits) noexcept {
        u32 v = 0u;
        for (i32 i = num_bits - 1; i >= 0; --i) {
            v |= as<u32>(get_bit(128u)) << i;
        }
        return v;
    }

    [[nodiscard]] i32 get_signed(i32 num_bits) noexcept {
        const i32 mag = as<i32>(get_uint(num_bits));
        return (get_bit(128u) != 0) ? -mag : mag;
    }

    [[nodiscard]] i32 read_tree(const i8* tree, const u8* probs, i32 start_node = 0) noexcept {
        i32 i = start_node;
        for (;;) {
            const i32 next = tree[i + get_bit(probs[i >> 1])];
            if (next <= 0) {
                return -next;
            }
            i = next;
        }
    }

private:
    const u8* m_data = nullptr;
    usize m_len = 0;
    usize m_pos = 0;
    u32 m_range = 255u;
    u32 m_value = 0u;
    i32 m_bits = 8;
};

constexpr i32 kDcPred = 0;
constexpr i32 kVPred = 1;
constexpr i32 kHPred = 2;
constexpr i32 kTmPred = 3;
constexpr i32 kBPred = 4;

constexpr i32 kBDcPred = 0;
constexpr i32 kBTmPred = 1;
constexpr i32 kBVePred = 2;
constexpr i32 kBHePred = 3;
constexpr i32 kBRdPred = 4;
constexpr i32 kBVrPred = 5;
constexpr i32 kBLdPred = 6;
constexpr i32 kBVlPred = 7;
constexpr i32 kBHdPred = 8;
constexpr i32 kBHuPred = 9;

constexpr i8 kSegmentTree[6] = {2, 4, -0, -1, -2, -3};
constexpr i8 kKfYModeTree[8] = {-kBPred, 2, 4, 6, -kDcPred, -kVPred, -kHPred, -kTmPred};
constexpr u8 kKfYModeProbs[4] = {145u, 156u, 163u, 128u};
constexpr i8 kUvModeTree[6] = {-kDcPred, 2, -kVPred, 4, -kHPred, -kTmPred};
constexpr u8 kKfUvModeProbs[3] = {142u, 114u, 183u};

constexpr i8 kBModeTree[18] = {
    -kBDcPred, 2,  -kBTmPred, 4,  -kBVePred, 6,  8,         12, -kBHePred, 10,
    -kBRdPred, -kBVrPred, -kBLdPred, 14, -kBVlPred, 16, -kBHdPred, -kBHuPred,
};

constexpr i8 kCoeffTree[22] = {
    -0,  2,  -1,  4,  -2,  6,  8,  12, -3, 10, -4, -5,
    14, 16,  -6, -7,  18, 20, -8,  -9, -10, -11,
};

constexpr u8 kCoeffBands[16] = {0u, 1u, 2u, 3u, 6u, 4u, 5u, 6u, 6u, 6u, 6u, 6u, 6u, 6u, 6u, 7u};
constexpr u8 kVp8Zigzag[16] = {0u, 1u, 4u, 8u, 5u, 2u, 3u, 6u, 9u, 12u, 13u, 10u, 7u, 11u, 14u, 15u};

constexpr u8 kCat1Probs[] = {159u, 0u};
constexpr u8 kCat2Probs[] = {165u, 145u, 0u};
constexpr u8 kCat3Probs[] = {173u, 148u, 140u, 0u};
constexpr u8 kCat4Probs[] = {176u, 155u, 140u, 135u, 0u};
constexpr u8 kCat5Probs[] = {180u, 157u, 141u, 134u, 130u, 0u};
constexpr u8 kCat6Probs[] = {254u, 254u, 243u, 230u, 196u, 177u, 153u, 140u, 133u, 130u, 129u, 0u};

struct Vp8QuantSet {
    i16 y1_dc = 4;
    i16 y1_ac = 4;
    i16 y2_dc = 8;
    i16 y2_ac = 8;
    i16 uv_dc = 4;
    i16 uv_ac = 4;
};

[[nodiscard]] inline i32 clamp_q_index(i32 q) noexcept {
    return (q < 0) ? 0 : ((q > 127) ? 127 : q);
}

void vp8_iwht4x4(const i16 in[16], i16 out[16]) noexcept {
    i32 tmp[16];
    for (i32 i = 0; i < 4; ++i) {
        const i32 a1 = as<i32>(in[0 + i]) + as<i32>(in[12 + i]);
        const i32 b1 = as<i32>(in[4 + i]) + as<i32>(in[8 + i]);
        const i32 c1 = as<i32>(in[4 + i]) - as<i32>(in[8 + i]);
        const i32 d1 = as<i32>(in[0 + i]) - as<i32>(in[12 + i]);
        tmp[0 + i] = a1 + b1;
        tmp[4 + i] = c1 + d1;
        tmp[8 + i] = a1 - b1;
        tmp[12 + i] = d1 - c1;
    }
    for (i32 i = 0; i < 4; ++i) {
        const i32 a1 = tmp[i * 4 + 0] + tmp[i * 4 + 3];
        const i32 b1 = tmp[i * 4 + 1] + tmp[i * 4 + 2];
        const i32 c1 = tmp[i * 4 + 1] - tmp[i * 4 + 2];
        const i32 d1 = tmp[i * 4 + 0] - tmp[i * 4 + 3];
        out[i * 4 + 0] = as<i16>((a1 + b1 + 3) >> 3);
        out[i * 4 + 1] = as<i16>((c1 + d1 + 3) >> 3);
        out[i * 4 + 2] = as<i16>((a1 - b1 + 3) >> 3);
        out[i * 4 + 3] = as<i16>((d1 - c1 + 3) >> 3);
    }
}

void vp8_idct4x4_add(const i16 in[16], u8* dst, usize stride) noexcept {
    i32 tmp[16];
    for (i32 i = 0; i < 4; ++i) {
        const i32 a1 = as<i32>(in[0 + i]) + as<i32>(in[8 + i]);
        const i32 b1 = as<i32>(in[0 + i]) - as<i32>(in[8 + i]);
        const i32 t1 = (as<i32>(in[4 + i]) * 35468) >> 16;
        const i32 t2 = as<i32>(in[12 + i]) + ((as<i32>(in[12 + i]) * 20091) >> 16);
        const i32 c1 = t1 - t2;
        const i32 t3 = as<i32>(in[4 + i]) + ((as<i32>(in[4 + i]) * 20091) >> 16);
        const i32 t4 = (as<i32>(in[12 + i]) * 35468) >> 16;
        const i32 d1 = t3 + t4;
        tmp[0 + i] = a1 + d1;
        tmp[12 + i] = a1 - d1;
        tmp[4 + i] = b1 + c1;
        tmp[8 + i] = b1 - c1;
    }
    for (i32 i = 0; i < 4; ++i) {
        const i32 a1 = tmp[i * 4 + 0] + tmp[i * 4 + 2];
        const i32 b1 = tmp[i * 4 + 0] - tmp[i * 4 + 2];
        const i32 t1 = (tmp[i * 4 + 1] * 35468) >> 16;
        const i32 t2 = tmp[i * 4 + 3] + ((tmp[i * 4 + 3] * 20091) >> 16);
        const i32 c1 = t1 - t2;
        const i32 t3 = tmp[i * 4 + 1] + ((tmp[i * 4 + 1] * 20091) >> 16);
        const i32 t4 = (tmp[i * 4 + 3] * 35468) >> 16;
        const i32 d1 = t3 + t4;

        u8* row = dst + as<usize>(i) * stride;
        row[0] = clamp_u8(as<i32>(row[0]) + ((a1 + d1 + 4) >> 3));
        row[1] = clamp_u8(as<i32>(row[1]) + ((b1 + c1 + 4) >> 3));
        row[2] = clamp_u8(as<i32>(row[2]) + ((b1 - c1 + 4) >> 3));
        row[3] = clamp_u8(as<i32>(row[3]) + ((a1 - d1 + 4) >> 3));
    }
}

[[nodiscard]] bool decode_vp8_coeffs(
    Vp8BoolDecoder& bd,
    const u8 coeff_probs[1056],
    i32 plane_type,
    i32 first_coeff,
    i32 initial_ctx,
    i16 dc_q,
    i16 ac_q,
    i16 out[16]
) noexcept {
    i32 ctx = initial_ctx;
    bool skip_eob = false;
    bool has_nz = false;

    for (i32 i = first_coeff; i < 16; ++i) {
        const usize base = ((as<usize>(plane_type) * 8u + as<usize>(kCoeffBands[i])) * 3u + as<usize>(ctx)) * 11u;
        const u8* probs = coeff_probs + base;
        const i32 tok = bd.read_tree(kCoeffTree, probs, skip_eob ? 2 : 0);
        if (tok == 0) { // DCT_EOB
            break;
        }
        if (tok == 1) { // DCT_0
            ctx = 0;
            skip_eob = true;
            continue;
        }

        i32 v = 0;
        if (tok <= 5) {
            v = tok - 1; // DCT_1..DCT_4 -> 1..4
        } else {
            const u8* cat_p = nullptr;
            i32 cat_base = 0;
            switch (tok) {
                case 6:  cat_p = kCat1Probs; cat_base = 5;  break;
                case 7:  cat_p = kCat2Probs; cat_base = 7;  break;
                case 8:  cat_p = kCat3Probs; cat_base = 11; break;
                case 9:  cat_p = kCat4Probs; cat_base = 19; break;
                case 10: cat_p = kCat5Probs; cat_base = 35; break;
                default: cat_p = kCat6Probs; cat_base = 67; break;
            }
            i32 extra = 0;
            for (usize k = 0; cat_p[k] != 0u; ++k) {
                extra = (extra << 1) | bd.get_bit(cat_p[k]);
            }
            v = cat_base + extra;
        }

        ctx = (v == 1) ? 1 : 2;
        if (bd.get_bit(128u) != 0) {
            v = -v;
        }
        const i32 q = (i == 0) ? as<i32>(dc_q) : as<i32>(ac_q);
        out[kVp8Zigzag[i]] = as<i16>(v * q);
        has_nz = true;
        skip_eob = false;
    }
    return has_nz;
}

void predict_intra_block(u8* dst, usize stride, i32 size, i32 mode, bool has_top, bool has_left) noexcept {
    const u8* top = dst - stride;
    if (mode == kDcPred) {
        i32 sum = 0;
        i32 shift = 0;
        if (has_top && has_left) {
            for (i32 i = 0; i < size; ++i) {
                sum += as<i32>(top[i]) + as<i32>(dst[as<usize>(i) * stride - 1u]);
            }
            shift = (size == 16) ? 5 : 4;
        } else if (has_top) {
            for (i32 i = 0; i < size; ++i) sum += as<i32>(top[i]);
            shift = (size == 16) ? 4 : 3;
        } else if (has_left) {
            for (i32 i = 0; i < size; ++i) sum += as<i32>(dst[as<usize>(i) * stride - 1u]);
            shift = (size == 16) ? 4 : 3;
        } else {
            for (i32 r = 0; r < size; ++r) {
                mem_set(dst + as<usize>(r) * stride, 128u, as<usize>(size));
            }
            return;
        }
        const u8 dc = as<u8>((sum + (1 << (shift - 1))) >> shift);
        for (i32 r = 0; r < size; ++r) {
            mem_set(dst + as<usize>(r) * stride, dc, as<usize>(size));
        }
    } else if (mode == kVPred) {
        for (i32 r = 0; r < size; ++r) {
            mem_copy(dst + as<usize>(r) * stride, top, as<usize>(size));
        }
    } else if (mode == kHPred) {
        for (i32 r = 0; r < size; ++r) {
            u8* row = dst + as<usize>(r) * stride;
            mem_set(row, row[-1], as<usize>(size));
        }
    } else { // kTmPred
        const i32 p_tl = as<i32>(top[-1]);
        for (i32 r = 0; r < size; ++r) {
            u8* row = dst + as<usize>(r) * stride;
            const i32 l_minus_tl = as<i32>(row[-1]) - p_tl;
            for (i32 c = 0; c < size; ++c) {
                row[c] = clamp_u8(l_minus_tl + as<i32>(top[c]));
            }
        }
    }
}

[[nodiscard]] constexpr u8 avg3_vp8(u8 a, u8 b, u8 c) noexcept {
    return as<u8>((as<i32>(a) + 2 * as<i32>(b) + as<i32>(c) + 2) >> 2);
}

[[nodiscard]] constexpr u8 avg2_vp8(u8 a, u8 b) noexcept {
    return as<u8>((as<i32>(a) + as<i32>(b) + 1) >> 1);
}

void predict_intra_4x4(u8* dst, usize stride, i32 bmode, const u8 top_right_override[4], bool use_tr_override) noexcept {
    u8 A[8];
    const u8* top = dst - stride;
    const u8 P = top[-1];
    for (i32 i = 0; i < 4; ++i) A[i] = top[i];
    if (use_tr_override) {
        for (i32 i = 0; i < 4; ++i) A[4 + i] = top_right_override[i];
    } else {
        for (i32 i = 0; i < 4; ++i) A[4 + i] = top[4 + i];
    }
    const u8 L[4] = {
        dst[0u * stride - 1u],
        dst[1u * stride - 1u],
        dst[2u * stride - 1u],
        dst[3u * stride - 1u],
    };

    auto px = [&](i32 r, i32 c) -> u8& { return dst[as<usize>(r) * stride + as<usize>(c)]; };

    switch (bmode) {
        case kBDcPred: {
            const i32 sum = as<i32>(A[0]) + A[1] + A[2] + A[3] + L[0] + L[1] + L[2] + L[3];
            const u8 dc = as<u8>((sum + 4) >> 3);
            for (i32 r = 0; r < 4; ++r) mem_set(dst + as<usize>(r) * stride, dc, 4u);
            break;
        }
        case kBTmPred: {
            for (i32 r = 0; r < 4; ++r) {
                for (i32 c = 0; c < 4; ++c) {
                    px(r, c) = clamp_u8(as<i32>(L[r]) + as<i32>(A[c]) - as<i32>(P));
                }
            }
            break;
        }
        case kBVePred: {
            const u8 v[4] = {
                avg3_vp8(P, A[0], A[1]),
                avg3_vp8(A[0], A[1], A[2]),
                avg3_vp8(A[1], A[2], A[3]),
                avg3_vp8(A[2], A[3], A[4]),
            };
            for (i32 r = 0; r < 4; ++r) mem_copy(dst + as<usize>(r) * stride, v, 4u);
            break;
        }
        case kBHePred: {
            const u8 h[4] = {
                avg3_vp8(P, L[0], L[1]),
                avg3_vp8(L[0], L[1], L[2]),
                avg3_vp8(L[1], L[2], L[3]),
                avg3_vp8(L[2], L[3], L[3]),
            };
            for (i32 r = 0; r < 4; ++r) mem_set(dst + as<usize>(r) * stride, h[r], 4u);
            break;
        }
        case kBLdPred: {
            px(0, 0) = avg3_vp8(A[0], A[1], A[2]);
            px(0, 1) = px(1, 0) = avg3_vp8(A[1], A[2], A[3]);
            px(0, 2) = px(1, 1) = px(2, 0) = avg3_vp8(A[2], A[3], A[4]);
            px(0, 3) = px(1, 2) = px(2, 1) = px(3, 0) = avg3_vp8(A[3], A[4], A[5]);
            px(1, 3) = px(2, 2) = px(3, 1) = avg3_vp8(A[4], A[5], A[6]);
            px(2, 3) = px(3, 2) = avg3_vp8(A[5], A[6], A[7]);
            px(3, 3) = avg3_vp8(A[6], A[7], A[7]);
            break;
        }
        case kBRdPred: {
            const u8 X[9] = {L[3], L[2], L[1], L[0], P, A[0], A[1], A[2], A[3]};
            px(3, 0) = avg3_vp8(X[0], X[1], X[2]);
            px(3, 1) = px(2, 0) = avg3_vp8(X[1], X[2], X[3]);
            px(3, 2) = px(2, 1) = px(1, 0) = avg3_vp8(X[2], X[3], X[4]);
            px(3, 3) = px(2, 2) = px(1, 1) = px(0, 0) = avg3_vp8(X[3], X[4], X[5]);
            px(2, 3) = px(1, 2) = px(0, 1) = avg3_vp8(X[4], X[5], X[6]);
            px(1, 3) = px(0, 2) = avg3_vp8(X[5], X[6], X[7]);
            px(0, 3) = avg3_vp8(X[6], X[7], X[8]);
            break;
        }
        case kBVrPred: {
            px(0, 0) = px(2, 1) = avg2_vp8(P, A[0]);
            px(0, 1) = px(2, 2) = avg2_vp8(A[0], A[1]);
            px(0, 2) = px(2, 3) = avg2_vp8(A[1], A[2]);
            px(0, 3) = avg2_vp8(A[2], A[3]);
            px(1, 0) = px(3, 1) = avg3_vp8(L[0], P, A[0]);
            px(1, 1) = px(3, 2) = avg3_vp8(P, A[0], A[1]);
            px(1, 2) = px(3, 3) = avg3_vp8(A[0], A[1], A[2]);
            px(1, 3) = avg3_vp8(A[1], A[2], A[3]);
            px(2, 0) = avg3_vp8(P, L[0], L[1]);
            px(3, 0) = avg3_vp8(L[0], L[1], L[2]);
            break;
        }
        case kBVlPred: {
            px(0, 0) = avg2_vp8(A[0], A[1]);
            px(0, 1) = px(2, 0) = avg2_vp8(A[1], A[2]);
            px(0, 2) = px(2, 1) = avg2_vp8(A[2], A[3]);
            px(0, 3) = px(2, 2) = avg2_vp8(A[3], A[4]);
            px(1, 0) = avg3_vp8(A[0], A[1], A[2]);
            px(1, 1) = px(3, 0) = avg3_vp8(A[1], A[2], A[3]);
            px(1, 2) = px(3, 1) = avg3_vp8(A[2], A[3], A[4]);
            px(1, 3) = px(3, 2) = avg3_vp8(A[3], A[4], A[5]);
            px(2, 3) = avg3_vp8(A[4], A[5], A[6]);
            px(3, 3) = avg3_vp8(A[5], A[6], A[7]);
            break;
        }
        case kBHdPred: {
            px(0, 0) = px(1, 2) = avg2_vp8(P, L[0]);
            px(0, 1) = px(1, 3) = avg3_vp8(L[0], P, A[0]);
            px(0, 2) = avg3_vp8(P, A[0], A[1]);
            px(0, 3) = avg3_vp8(A[0], A[1], A[2]);
            px(1, 0) = px(2, 2) = avg2_vp8(L[0], L[1]);
            px(1, 1) = px(2, 3) = avg3_vp8(P, L[0], L[1]);
            px(2, 0) = px(3, 2) = avg2_vp8(L[1], L[2]);
            px(2, 1) = px(3, 3) = avg3_vp8(L[0], L[1], L[2]);
            px(3, 0) = avg2_vp8(L[2], L[3]);
            px(3, 1) = avg3_vp8(L[1], L[2], L[3]);
            break;
        }
        default: { // kBHuPred
            px(0, 0) = avg2_vp8(L[0], L[1]);
            px(0, 1) = avg3_vp8(L[0], L[1], L[2]);
            px(0, 2) = px(1, 0) = avg2_vp8(L[1], L[2]);
            px(0, 3) = px(1, 1) = avg3_vp8(L[1], L[2], L[3]);
            px(1, 2) = px(2, 0) = avg2_vp8(L[2], L[3]);
            px(1, 3) = px(2, 1) = avg3_vp8(L[2], L[3], L[3]);
            px(2, 2) = px(2, 3) = px(3, 0) = px(3, 1) = px(3, 2) = px(3, 3) = L[3];
            break;
        }
    }
}

// RFC 6386 Section 15: In-loop Deblocking Filter (Simple & Normal)
[[nodiscard]] inline bool filter_mask(i32 interior_limit, i32 edge_limit, u8 p3, u8 p2, u8 p1, u8 p0, u8 q0, u8 q1, u8 q2, u8 q3) noexcept {
    if (keel::abs(as<i32>(p0) - as<i32>(q0)) * 2 + (keel::abs(as<i32>(p1) - as<i32>(q1)) >> 1) > edge_limit) {
        return false;
    }
    return keel::abs(as<i32>(p3) - as<i32>(p2)) <= interior_limit &&
           keel::abs(as<i32>(p2) - as<i32>(p1)) <= interior_limit &&
           keel::abs(as<i32>(p1) - as<i32>(p0)) <= interior_limit &&
           keel::abs(as<i32>(q3) - as<i32>(q2)) <= interior_limit &&
           keel::abs(as<i32>(q2) - as<i32>(q1)) <= interior_limit &&
           keel::abs(as<i32>(q1) - as<i32>(q0)) <= interior_limit;
}

inline void simple_segment_filter(i32 edge_limit, u8& p1, u8& p0, u8& q0, u8& q1) noexcept {
    if (keel::abs(as<i32>(p0) - as<i32>(q0)) * 2 + (keel::abs(as<i32>(p1) - as<i32>(q1)) >> 1) <= edge_limit) {
        const i8 w = clamp_i8(clamp_i8(as<i32>(p1) - as<i32>(q1)) + 3 * (as<i32>(q0) - as<i32>(p0)));
        const i8 a0 = clamp_i8((as<i32>(w) + 4) >> 3);
        const i8 a1 = clamp_i8((as<i32>(w) + 3) >> 3);
        q0 = clamp_u8(as<i32>(q0) - as<i32>(a0));
        p0 = clamp_u8(as<i32>(p0) + as<i32>(a1));
    }
}

inline void subblock_filter(i32 hev_thresh, i32 interior_limit, i32 edge_limit,
                            u8& p3, u8& p2, u8& p1, u8& p0, u8& q0, u8& q1, u8& q2, u8& q3) noexcept {
    if (!filter_mask(interior_limit, edge_limit, p3, p2, p1, p0, q0, q1, q2, q3)) return;
    const bool hev = (keel::abs(as<i32>(p1) - as<i32>(p0)) > hev_thresh) ||
                     (keel::abs(as<i32>(q1) - as<i32>(q0)) > hev_thresh);
    const i8 c = hev ? clamp_i8(as<i32>(p1) - as<i32>(q1)) : i8{0};
    const i8 a = clamp_i8(3 * (as<i32>(q0) - as<i32>(p0)) + as<i32>(c));
    const i8 a1 = clamp_i8((as<i32>(a) + 4) >> 3);
    const i8 a2 = clamp_i8((as<i32>(a) + 3) >> 3);
    q0 = clamp_u8(as<i32>(q0) - as<i32>(a1));
    p0 = clamp_u8(as<i32>(p0) + as<i32>(a2));
    if (!hev) {
        const i32 a3 = (as<i32>(a1) + 1) >> 1;
        q1 = clamp_u8(as<i32>(q1) - a3);
        p1 = clamp_u8(as<i32>(p1) + a3);
    }
}

inline void mb_edge_filter(i32 hev_thresh, i32 interior_limit, i32 edge_limit,
                           u8& p3, u8& p2, u8& p1, u8& p0, u8& q0, u8& q1, u8& q2, u8& q3) noexcept {
    if (!filter_mask(interior_limit, edge_limit, p3, p2, p1, p0, q0, q1, q2, q3)) return;
    const bool hev = (keel::abs(as<i32>(p1) - as<i32>(p0)) > hev_thresh) ||
                     (keel::abs(as<i32>(q1) - as<i32>(q0)) > hev_thresh);
    if (!hev) {
        const i8 w = clamp_i8(clamp_i8(as<i32>(p1) - as<i32>(q1)) + 3 * (as<i32>(q0) - as<i32>(p0)));
        i32 a = (27 * as<i32>(w) + 63) >> 7;
        q0 = clamp_u8(as<i32>(q0) - a);
        p0 = clamp_u8(as<i32>(p0) + a);
        a = (18 * as<i32>(w) + 63) >> 7;
        q1 = clamp_u8(as<i32>(q1) - a);
        p1 = clamp_u8(as<i32>(p1) + a);
        a = (9 * as<i32>(w) + 63) >> 7;
        q2 = clamp_u8(as<i32>(q2) - a);
        p2 = clamp_u8(as<i32>(p2) + a);
    } else {
        subblock_filter(hev_thresh, interior_limit, edge_limit, p3, p2, p1, p0, q0, q1, q2, q3);
    }
}

void filter_v_edge(u8* p, usize stride, i32 count, bool is_mb, bool simple, i32 hev, i32 ilim, i32 elim) noexcept {
    for (i32 r = 0; r < count; ++r) {
        u8* row = p + as<usize>(r) * stride;
        if (simple) {
            simple_segment_filter(elim, row[-2], row[-1], row[0], row[1]);
        } else if (is_mb) {
            mb_edge_filter(hev, ilim, elim, row[-4], row[-3], row[-2], row[-1], row[0], row[1], row[2], row[3]);
        } else {
            subblock_filter(hev, ilim, elim, row[-4], row[-3], row[-2], row[-1], row[0], row[1], row[2], row[3]);
        }
    }
}

void filter_h_edge(u8* p, usize stride, i32 count, bool is_mb, bool simple, i32 hev, i32 ilim, i32 elim) noexcept {
    const isize s = as<isize>(stride);
    for (i32 c = 0; c < count; ++c) {
        u8* col = p + c;
        if (simple) {
            simple_segment_filter(elim, col[-2 * s], col[-s], col[0], col[s]);
        } else if (is_mb) {
            mb_edge_filter(hev, ilim, elim, col[-4 * s], col[-3 * s], col[-2 * s], col[-s], col[0], col[s], col[2 * s], col[3 * s]);
        } else {
            subblock_filter(hev, ilim, elim, col[-4 * s], col[-3 * s], col[-2 * s], col[-s], col[0], col[s], col[2 * s], col[3 * s]);
        }
    }
}

struct Vp8MbFilterInfo {
    u8 level = 0;
    bool filter_inner = false;
};

[[nodiscard]] Result<Image> decode_vp8_lossy(
    const u8* data, usize len, const u8* alpha_plane, u32 expected_w, u32 expected_h,
    const ImageDecodeOptions& opts, Arena& arena, Allocator* dst_alloc) {
    if (len < 10u) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    const u32 frame_tag = read_u24_le(data);
    if ((frame_tag & 1u) != 0u) [[unlikely]] {
        return ErrorCode::InvalidData; // Still WebP must be an intra keyframe
    }
    const usize first_part_size = as<usize>(frame_tag >> 5);
    if (data[3] != 0x9Du || data[4] != 0x01u || data[5] != 0x2Au) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const u32 width = as<u32>(detail::read_u16_le(data + 6u) & 0x3FFFu);
    const u32 height = as<u32>(detail::read_u16_le(data + 8u) & 0x3FFFu);
    if (width == 0 || height == 0) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    if ((expected_w != 0 && width != expected_w) || (expected_h != 0 && height != expected_h)) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    if (len - 10u < first_part_size) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    const u16 out_channels = (alpha_plane != nullptr) ? 4u : 3u;
    KEEL_TRY_ASSIGN(const usize out_bytes,
                    detail::validate_decode_allocation(width, height, out_channels, SampleType::U8, opts));

    Vp8BoolDecoder bd0(data + 10u, first_part_size);
    const i32 color_space = bd0.get_bit(128u);
    keel::discard(bd0.get_bit(128u)); // clamping_type
    if (color_space != 0) [[unlikely]] {
        return ErrorCode::NotSupported;
    }

    // Segmentation (RFC 6386 Section 9.3)
    const bool seg_enabled = (bd0.get_bit(128u) != 0);
    bool update_seg_map = false;
    bool seg_abs_mode = false;
    i32 seg_quant[4] = {0, 0, 0, 0};
    i32 seg_lf[4] = {0, 0, 0, 0};
    u8 seg_probs[3] = {255u, 255u, 255u};
    if (seg_enabled) {
        update_seg_map = (bd0.get_bit(128u) != 0);
        const bool update_seg_data = (bd0.get_bit(128u) != 0);
        if (update_seg_data) {
            seg_abs_mode = (bd0.get_bit(128u) != 0);
            for (i32 i = 0; i < 4; ++i) {
                if (bd0.get_bit(128u) != 0) seg_quant[i] = bd0.get_signed(7);
            }
            for (i32 i = 0; i < 4; ++i) {
                if (bd0.get_bit(128u) != 0) seg_lf[i] = bd0.get_signed(6);
            }
        }
        if (update_seg_map) {
            for (i32 i = 0; i < 3; ++i) {
                seg_probs[i] = (bd0.get_bit(128u) != 0) ? as<u8>(bd0.get_uint(8)) : u8{255};
            }
        }
    }

    // Loop filter header (RFC 6386 Section 9.4)
    const bool simple_filter = (bd0.get_bit(128u) != 0);
    const i32 base_lf_level = as<i32>(bd0.get_uint(6));
    const i32 sharpness_level = as<i32>(bd0.get_uint(3));
    const bool lf_adj_enabled = (bd0.get_bit(128u) != 0);
    i32 ref_lf_deltas[4] = {0, 0, 0, 0};
    i32 mode_lf_deltas[4] = {0, 0, 0, 0};
    if (lf_adj_enabled && bd0.get_bit(128u) != 0) {
        for (i32 i = 0; i < 4; ++i) {
            if (bd0.get_bit(128u) != 0) ref_lf_deltas[i] = bd0.get_signed(6);
        }
        for (i32 i = 0; i < 4; ++i) {
            if (bd0.get_bit(128u) != 0) mode_lf_deltas[i] = bd0.get_signed(6);
        }
    }

    // Token partitions (RFC 6386 Section 9.5)
    const usize num_parts = usize{1} << bd0.get_uint(2);
    const usize part_hdr_off = 10u + first_part_size;
    const usize part_hdr_bytes = (num_parts - 1u) * 3u;
    if (len - part_hdr_off < part_hdr_bytes) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }

    Vp8BoolDecoder token_bds[8];
    usize cur_part_off = part_hdr_off + part_hdr_bytes;
    for (usize p = 0; p < num_parts; ++p) {
        usize p_size = 0;
        if (p + 1u < num_parts) {
            p_size = as<usize>(read_u24_le(data + part_hdr_off + p * 3u));
            if (len - cur_part_off < p_size) [[unlikely]] {
                return ErrorCode::EndOfFile;
            }
        } else {
            p_size = len - cur_part_off;
        }
        token_bds[p] = Vp8BoolDecoder(data + cur_part_off, p_size);
        cur_part_off += p_size;
    }

    // Quantizer indices (RFC 6386 Section 9.6)
    const i32 base_qi = as<i32>(bd0.get_uint(7));
    auto read_q_delta = [&]() noexcept -> i32 {
        return (bd0.get_bit(128u) != 0) ? bd0.get_signed(4) : 0;
    };
    const i32 y1_dc_delta = read_q_delta();
    const i32 y2_dc_delta = read_q_delta();
    const i32 y2_ac_delta = read_q_delta();
    const i32 uv_dc_delta = read_q_delta();
    const i32 uv_ac_delta = read_q_delta();

    Vp8QuantSet quants[4];
    for (i32 s = 0; s < 4; ++s) {
        i32 qi = base_qi;
        if (seg_enabled) {
            qi = seg_abs_mode ? seg_quant[s] : (qi + seg_quant[s]);
        }
        qi = clamp_q_index(qi);
        quants[s].y1_dc = kDcQLookup[clamp_q_index(qi + y1_dc_delta)];
        quants[s].y1_ac = kAcQLookup[qi];
        quants[s].y2_dc = as<i16>(kDcQLookup[clamp_q_index(qi + y2_dc_delta)] * 2);
        const i32 y2_ac_raw = (as<i32>(kAcQLookup[clamp_q_index(qi + y2_ac_delta)]) * 155) / 100;
        quants[s].y2_ac = as<i16>((y2_ac_raw < 8) ? 8 : y2_ac_raw);
        const i16 uv_dc_raw = kDcQLookup[clamp_q_index(qi + uv_dc_delta)];
        quants[s].uv_dc = (uv_dc_raw > 132) ? i16{132} : uv_dc_raw;
        quants[s].uv_ac = kAcQLookup[clamp_q_index(qi + uv_ac_delta)];
    }

    keel::discard(bd0.get_bit(128u)); // refresh_entropy_probs

    // Token probability updates (RFC 6386 Section 9.9)
    u8 coeff_probs[1056];
    mem_copy(coeff_probs, kDefaultCoeffProbsFlat, sizeof(coeff_probs));
    for (usize i = 0; i < 1056u; ++i) {
        if (bd0.get_bit(kCoeffUpdateProbsFlat[i]) != 0) {
            coeff_probs[i] = as<u8>(bd0.get_uint(8));
        }
    }

    const bool mb_no_skip_coeff = (bd0.get_bit(128u) != 0);
    const u8 prob_skip_false = mb_no_skip_coeff ? as<u8>(bd0.get_uint(8)) : u8{0};

    // Allocate padded YUV420 planes (`16` border top/left/right for 4-px loop filter & intra top-right!)
    const usize mb_w = (as<usize>(width) + 15u) >> 4;
    const usize mb_h = (as<usize>(height) + 15u) >> 4;
    const usize y_stride = mb_w * 16u + 16u;
    const usize uv_stride = mb_w * 8u + 16u;
    const usize y_off = 4u * y_stride + 8u;
    const usize uv_off = 4u * uv_stride + 8u;
    const usize y_alloc_bytes = y_off + (mb_h * 16u + 4u) * y_stride;
    const usize uv_alloc_bytes = uv_off + (mb_h * 8u + 4u) * uv_stride;

    Allocator* plane_alloc = (y_alloc_bytes + 2u * uv_alloc_bytes <= 16ULL * 1024 * 1024)
                                 ? arena.allocator()
                                 : default_allocator();
    Array<u8> y_buf(y_alloc_bytes, u8{129}, plane_alloc);
    Array<u8> u_buf(uv_alloc_bytes, u8{129}, plane_alloc);
    Array<u8> v_buf(uv_alloc_bytes, u8{129}, plane_alloc);

    u8* y_plane = y_buf.data() + y_off;
    u8* u_plane = u_buf.data() + uv_off;
    u8* v_plane = v_buf.data() + uv_off;

    // Row -1 (including x = -1) must be 127; column -1 for y >= 0 is already 129!
    mem_set(y_plane - y_stride - 1u, 127u, mb_w * 16u + 9u);
    mem_set(u_plane - uv_stride - 1u, 127u, mb_w * 8u + 9u);
    mem_set(v_plane - uv_stride - 1u, 127u, mb_w * 8u + 9u);

    ArenaArray<u8> top_bmodes(arena, mb_w * 4u);
    top_bmodes.resize(mb_w * 4u); // kBDcPred == 0
    ArenaArray<u8> top_nz(arena, mb_w * 9u); // per MB: 4 Y + 2 U + 2 V + 1 Y2
    top_nz.resize(mb_w * 9u);
    ArenaArray<Vp8MbFilterInfo> lf_info(arena, mb_w * mb_h);
    lf_info.resize(mb_w * mb_h);

    // Decode all macroblocks (modes from bd0, coefficients from token_bds[mb_y & (num_parts - 1)])
    for (usize mb_y = 0; mb_y < mb_h; ++mb_y) {
        u8 left_bmodes[4] = {kBDcPred, kBDcPred, kBDcPred, kBDcPred};
        u8 left_nz[9]{}; // 0..3 Y, 4..5 U, 6..7 V, 8 Y2
        Vp8BoolDecoder& tbd = token_bds[mb_y & (num_parts - 1u)];

        for (usize mb_x = 0; mb_x < mb_w; ++mb_x) {
            const i32 seg_id = (seg_enabled && update_seg_map) ? bd0.read_tree(kSegmentTree, seg_probs) : 0;
            const bool skip_coeff = mb_no_skip_coeff ? (bd0.get_bit(prob_skip_false) != 0) : false;
            const i32 y_mode = bd0.read_tree(kKfYModeTree, kKfYModeProbs);

            u8 sub_bmodes[16];
            if (y_mode == kBPred) {
                for (i32 sy = 0; sy < 4; ++sy) {
                    u8 l_bm = left_bmodes[sy];
                    for (i32 sx = 0; sx < 4; ++sx) {
                        const u8 a_bm = (sy == 0) ? top_bmodes[mb_x * 4u + as<usize>(sx)] : sub_bmodes[(sy - 1) * 4 + sx];
                        const u8* bm_probs = kKfBModeProbsFlat + (as<usize>(a_bm) * 10u + as<usize>(l_bm)) * 9u;
                        const u8 bm = as<u8>(bd0.read_tree(kBModeTree, bm_probs));
                        sub_bmodes[sy * 4 + sx] = bm;
                        l_bm = bm;
                    }
                    left_bmodes[sy] = l_bm;
                }
                for (usize sx = 0; sx < 4u; ++sx) {
                    top_bmodes[mb_x * 4u + sx] = sub_bmodes[12u + sx];
                }
            } else {
                u8 mapped = kBDcPred;
                if (y_mode == kVPred) mapped = kBVePred;
                else if (y_mode == kHPred) mapped = kBHePred;
                else if (y_mode == kTmPred) mapped = kBTmPred;
                for (i32 k = 0; k < 16; ++k) sub_bmodes[k] = mapped;
                for (usize sx = 0; sx < 4u; ++sx) {
                    top_bmodes[mb_x * 4u + sx] = mapped;
                    left_bmodes[sx] = mapped;
                }
            }

            const i32 uv_mode = bd0.read_tree(kUvModeTree, kKfUvModeProbs);
            const Vp8QuantSet& q = quants[seg_id];
            u8* tn = top_nz.data() + mb_x * 9u;

            i16 y_blocks[16][16]{};
            i16 u_blocks[4][16]{};
            i16 v_blocks[4][16]{};
            bool any_coeff = false;

            if (!skip_coeff) {
                if (y_mode != kBPred) {
                    i16 y2_raw[16]{};
                    i16 y2_wht[16]{};
                    const i32 ctx_y2 = as<i32>(tn[8]) + as<i32>(left_nz[8]);
                    const bool nz_y2 = decode_vp8_coeffs(tbd, coeff_probs, 1, 0, ctx_y2, q.y2_dc, q.y2_ac, y2_raw);
                    tn[8] = left_nz[8] = nz_y2 ? u8{1} : u8{0};
                    if (nz_y2) any_coeff = true;
                    vp8_iwht4x4(y2_raw, y2_wht);
                    for (i32 k = 0; k < 16; ++k) {
                        y_blocks[k][0] = y2_wht[k];
                    }
                }

                const i32 y_plane_type = (y_mode == kBPred) ? 3 : 0;
                const i32 y_first = (y_mode == kBPred) ? 0 : 1;
                for (i32 sy = 0; sy < 4; ++sy) {
                    for (i32 sx = 0; sx < 4; ++sx) {
                        const i32 ctx = as<i32>(tn[sx]) + as<i32>(left_nz[sy]);
                        const bool nz = decode_vp8_coeffs(tbd, coeff_probs, y_plane_type, y_first, ctx, q.y1_dc, q.y1_ac,
                                                          y_blocks[sy * 4 + sx]);
                        tn[sx] = left_nz[sy] = nz ? u8{1} : u8{0};
                        if (nz) any_coeff = true;
                    }
                }
                for (i32 sy = 0; sy < 2; ++sy) {
                    for (i32 sx = 0; sx < 2; ++sx) {
                        const i32 ctx = as<i32>(tn[4 + sx]) + as<i32>(left_nz[4 + sy]);
                        const bool nz = decode_vp8_coeffs(tbd, coeff_probs, 2, 0, ctx, q.uv_dc, q.uv_ac,
                                                          u_blocks[sy * 2 + sx]);
                        tn[4 + sx] = left_nz[4 + sy] = nz ? u8{1} : u8{0};
                        if (nz) any_coeff = true;
                    }
                }
                for (i32 sy = 0; sy < 2; ++sy) {
                    for (i32 sx = 0; sx < 2; ++sx) {
                        const i32 ctx = as<i32>(tn[6 + sx]) + as<i32>(left_nz[6 + sy]);
                        const bool nz = decode_vp8_coeffs(tbd, coeff_probs, 2, 0, ctx, q.uv_dc, q.uv_ac,
                                                          v_blocks[sy * 2 + sx]);
                        tn[6 + sx] = left_nz[6 + sy] = nz ? u8{1} : u8{0};
                        if (nz) any_coeff = true;
                    }
                }
            } else {
                for (i32 k = 0; k < 8; ++k) {
                    tn[k] = 0u;
                    left_nz[k] = 0u;
                }
                if (y_mode != kBPred) {
                    tn[8] = 0u;
                    left_nz[8] = 0u;
                }
            }

            // Reconstruct Y macroblock
            u8* y_mb = y_plane + mb_y * 16u * y_stride + mb_x * 16u;
            const bool has_top = (mb_y > 0u);
            const bool has_left = (mb_x > 0u);

            // Replicate top-right border for rightmost MB when mb_y > 0 (RFC 6386 Section 12.3)
            if (mb_y > 0u && mb_x + 1u == mb_w) {
                const u8 tr_last = y_mb[-as<isize>(y_stride) + 15];
                mem_set(y_mb - y_stride + 16u, tr_last, 4u);
            }
            const u8 mb_top_right[4] = {
                y_mb[-as<isize>(y_stride) + 16],
                y_mb[-as<isize>(y_stride) + 17],
                y_mb[-as<isize>(y_stride) + 18],
                y_mb[-as<isize>(y_stride) + 19],
            };

            if (y_mode != kBPred) {
                predict_intra_block(y_mb, y_stride, 16, y_mode, has_top, has_left);
                if (!skip_coeff) {
                    for (i32 sy = 0; sy < 4; ++sy) {
                        for (i32 sx = 0; sx < 4; ++sx) {
                            vp8_idct4x4_add(y_blocks[sy * 4 + sx],
                                            y_mb + as<usize>(sy * 4) * y_stride + as<usize>(sx * 4), y_stride);
                        }
                    }
                }
            } else {
                for (i32 sy = 0; sy < 4; ++sy) {
                    for (i32 sx = 0; sx < 4; ++sx) {
                        u8* sb = y_mb + as<usize>(sy * 4) * y_stride + as<usize>(sx * 4);
                        const bool use_tr = (sx == 3 && sy > 0);
                        predict_intra_4x4(sb, y_stride, sub_bmodes[sy * 4 + sx], mb_top_right, use_tr);
                        if (!skip_coeff) {
                            vp8_idct4x4_add(y_blocks[sy * 4 + sx], sb, y_stride);
                        }
                    }
                }
            }

            // Reconstruct U & V macroblocks (8x8)
            u8* u_mb = u_plane + mb_y * 8u * uv_stride + mb_x * 8u;
            u8* v_mb = v_plane + mb_y * 8u * uv_stride + mb_x * 8u;
            predict_intra_block(u_mb, uv_stride, 8, uv_mode, has_top, has_left);
            predict_intra_block(v_mb, uv_stride, 8, uv_mode, has_top, has_left);
            if (!skip_coeff) {
                for (i32 sy = 0; sy < 2; ++sy) {
                    for (i32 sx = 0; sx < 2; ++sx) {
                        vp8_idct4x4_add(u_blocks[sy * 2 + sx],
                                        u_mb + as<usize>(sy * 4) * uv_stride + as<usize>(sx * 4), uv_stride);
                        vp8_idct4x4_add(v_blocks[sy * 2 + sx],
                                        v_mb + as<usize>(sy * 4) * uv_stride + as<usize>(sx * 4), uv_stride);
                    }
                }
            }

            // Compute per-macroblock loop filter parameters (RFC 6386 Section 15.1)
            i32 lf_lvl = base_lf_level;
            if (seg_enabled) {
                lf_lvl = seg_abs_mode ? seg_lf[seg_id] : (lf_lvl + seg_lf[seg_id]);
            }
            if (lf_adj_enabled) {
                lf_lvl += ref_lf_deltas[0]; // INTRA_FRAME == 0
                if (y_mode == kBPred) {
                    lf_lvl += mode_lf_deltas[0];
                }
            }
            if (lf_lvl < 0) lf_lvl = 0;
            if (lf_lvl > 63) lf_lvl = 63;

            lf_info[mb_y * mb_w + mb_x] = Vp8MbFilterInfo{
                .level = as<u8>(lf_lvl),
                .filter_inner = (y_mode == kBPred) || (!skip_coeff && any_coeff),
            };
        }
    }

    // Apply RFC 6386 Section 15 Loop Filter across macroblock rows
    if (base_lf_level > 0 || seg_enabled || lf_adj_enabled) {
        for (usize mb_y = 0; mb_y < mb_h; ++mb_y) {
            for (usize mb_x = 0; mb_x < mb_w; ++mb_x) {
                const Vp8MbFilterInfo info = lf_info[mb_y * mb_w + mb_x];
                const i32 fl = info.level;
                if (fl == 0) continue;

                i32 ilim = fl;
                if (sharpness_level > 0) {
                    ilim >>= (sharpness_level > 4) ? 2 : 1;
                    const i32 cap = 9 - sharpness_level;
                    if (ilim > cap) ilim = cap;
                }
                if (ilim < 1) ilim = 1;
                const i32 hev = (fl >= 40) ? 2 : ((fl >= 15) ? 1 : 0);
                const i32 mblim = (fl + 2) * 2 + ilim;
                const i32 sublim = fl * 2 + ilim;

                u8* y_mb = y_plane + mb_y * 16u * y_stride + mb_x * 16u;
                u8* u_mb = u_plane + mb_y * 8u * uv_stride + mb_x * 8u;
                u8* v_mb = v_plane + mb_y * 8u * uv_stride + mb_x * 8u;

                if (mb_x > 0u) {
                    filter_v_edge(y_mb, y_stride, 16, true, simple_filter, hev, ilim, mblim);
                    if (!simple_filter) {
                        filter_v_edge(u_mb, uv_stride, 8, true, false, hev, ilim, mblim);
                        filter_v_edge(v_mb, uv_stride, 8, true, false, hev, ilim, mblim);
                    }
                }
                if (info.filter_inner) {
                    filter_v_edge(y_mb + 4u, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    filter_v_edge(y_mb + 8u, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    filter_v_edge(y_mb + 12u, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    if (!simple_filter) {
                        filter_v_edge(u_mb + 4u, uv_stride, 8, false, false, hev, ilim, sublim);
                        filter_v_edge(v_mb + 4u, uv_stride, 8, false, false, hev, ilim, sublim);
                    }
                }
                if (mb_y > 0u) {
                    filter_h_edge(y_mb, y_stride, 16, true, simple_filter, hev, ilim, mblim);
                    if (!simple_filter) {
                        filter_h_edge(u_mb, uv_stride, 8, true, false, hev, ilim, mblim);
                        filter_h_edge(v_mb, uv_stride, 8, true, false, hev, ilim, mblim);
                    }
                }
                if (info.filter_inner) {
                    filter_h_edge(y_mb + 4u * y_stride, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    filter_h_edge(y_mb + 8u * y_stride, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    filter_h_edge(y_mb + 12u * y_stride, y_stride, 16, false, simple_filter, hev, ilim, sublim);
                    if (!simple_filter) {
                        filter_h_edge(u_mb + 4u * uv_stride, uv_stride, 8, false, false, hev, ilim, sublim);
                        filter_h_edge(v_mb + 4u * uv_stride, uv_stride, 8, false, false, hev, ilim, sublim);
                    }
                }
            }
        }
    }

    // Fancy 4:2:0 chroma upsampling (9:3:3:1 triangle filter) + ITU-R BT.601 YUV -> RGB/RGBA conversion
    Image out(dst_alloc);
    out.width = width;
    out.height = height;
    out.channels = out_channels;
    out.sample_type = SampleType::U8;
    out.pixels = Array<u8>(out_bytes, u8{0}, dst_alloc);

    const u32 cw = (width + 1u) >> 1;
    const u32 ch = (height + 1u) >> 1;
    u8* dst = out.pixels.data();
    const usize out_px_bytes = out_channels;

    auto upsample_uv = [&](const u8* plane, u32 x, u32 y) noexcept -> i32 {
        const u32 cx = x >> 1;
        const u32 cy = y >> 1;
        const u32 cx_far = ((x & 1u) == 0u) ? ((cx > 0u) ? (cx - 1u) : 0u) : ((cx + 1u < cw) ? (cx + 1u) : cx);
        const u32 cy_far = ((y & 1u) == 0u) ? ((cy > 0u) ? (cy - 1u) : 0u) : ((cy + 1u < ch) ? (cy + 1u) : cy);
        const u8* r0 = plane + as<usize>(cy) * uv_stride;
        const u8* r1 = plane + as<usize>(cy_far) * uv_stride;
        return (9 * as<i32>(r0[cx]) + 3 * as<i32>(r0[cx_far]) + 3 * as<i32>(r1[cx]) + as<i32>(r1[cx_far]) + 8) >> 4;
    };

    // Match libwebp YUV -> RGB fixed-point formulas (16-bit precision, ITU-R BT.601 limited range)
    for (u32 y = 0; y < height; ++y) {
        const u8* y_row = y_plane + as<usize>(y) * y_stride;
        u8* d_row = dst + as<usize>(y) * as<usize>(width) * out_px_bytes;
        const u8* a_row = alpha_plane ? (alpha_plane + as<usize>(y) * as<usize>(width)) : nullptr;

        for (u32 x = 0; x < width; ++x) {
            const i32 yv = as<i32>(y_row[x]);
            const i32 uv = upsample_uv(u_plane, x, y);
            const i32 vv = upsample_uv(v_plane, x, y);

            const i32 y1 = (19077 * yv) >> 8;
            const i32 r = (y1 + ((26149 * vv) >> 8) - 14234) >> 6;
            const i32 g = (y1 - ((6419 * uv) >> 8) - ((13320 * vv) >> 8) + 8708) >> 6;
            const i32 b = (y1 + ((33050 * uv) >> 8) - 17685) >> 6;

            u8* px = d_row + as<usize>(x) * out_px_bytes;
            px[0] = clamp_u8(r);
            px[1] = clamp_u8(g);
            px[2] = clamp_u8(b);
            if (a_row) {
                px[3] = a_row[x];
            }
        }
    }

    return out;
}

// ============================================================================
// 5. RIFF WEBP Container Inspector & Frame Compositor (`VP8 `, `VP8L`, `VP8X`, `ANMF`)
// ============================================================================

[[nodiscard]] Result<Image> decode_single_webp_bitstream(
    const u8* vp8_ptr, usize vp8_len, bool is_lossless,
    const u8* alph_ptr, usize alph_len,
    u32 expected_w, u32 expected_h, bool force_rgba,
    const ImageDecodeOptions& opts, Arena& arena, Allocator* dst_alloc) {
    if (is_lossless) {
        if (vp8_len < 5u || vp8_ptr[0] != 0x2Fu) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        const u32 hdr = detail::read_u32_le(vp8_ptr + 1u);
        const u32 w = (hdr & 0x3FFFu) + 1u;
        const u32 h = ((hdr >> 14) & 0x3FFFu) + 1u;
        const bool alpha_used = ((hdr >> 28) & 1u) != 0u;
        const u32 ver = (hdr >> 29) & 7u;
        if (ver != 0u) [[unlikely]] {
            return ErrorCode::NotSupported;
        }
        if ((expected_w != 0 && w != expected_w) || (expected_h != 0 && h != expected_h)) [[unlikely]] {
            return ErrorCode::InvalidData;
        }

        const u16 out_ch = (alpha_used || force_rgba) ? 4u : 3u;
        KEEL_TRY_ASSIGN(const usize out_bytes,
                        detail::validate_decode_allocation(w, h, out_ch, SampleType::U8, opts));

        const usize npix = as<usize>(w) * as<usize>(h);
        Allocator* argb_alloc = (npix * sizeof(u32) <= 16ULL * 1024 * 1024) ? arena.allocator() : default_allocator();
        KEEL_TRY_ASSIGN(Array<u32> argb, decode_vp8l_stream(vp8_ptr + 5u, vp8_len - 5u, w, h, arena, argb_alloc));

        Image out(dst_alloc);
        out.width = w;
        out.height = h;
        out.channels = out_ch;
        out.sample_type = SampleType::U8;
        out.pixels = Array<u8>(out_bytes, u8{0}, dst_alloc);

        const u32* sp = argb.data();
        u8* dp = out.pixels.data();
        if (out_ch == 4u) {
            for (usize i = 0; i < npix; ++i) {
                const u32 px = sp[i];
                dp[i * 4u + 0u] = as<u8>((px >> 16) & 0xFFu);
                dp[i * 4u + 1u] = as<u8>((px >> 8) & 0xFFu);
                dp[i * 4u + 2u] = as<u8>(px & 0xFFu);
                dp[i * 4u + 3u] = as<u8>((px >> 24) & 0xFFu);
            }
        } else {
            for (usize i = 0; i < npix; ++i) {
                const u32 px = sp[i];
                dp[i * 3u + 0u] = as<u8>((px >> 16) & 0xFFu);
                dp[i * 3u + 1u] = as<u8>((px >> 8) & 0xFFu);
                dp[i * 3u + 2u] = as<u8>(px & 0xFFu);
            }
        }
        return out;
    }

    // Lossy VP8 (+ optional ALPH chunk)
    Array<u8> alpha_buf(arena.allocator());
    if (alph_ptr != nullptr) {
        if (vp8_len < 10u) [[unlikely]] {
            return ErrorCode::EndOfFile;
        }
        const u32 w = as<u32>(detail::read_u16_le(vp8_ptr + 6u) & 0x3FFFu);
        const u32 h = as<u32>(detail::read_u16_le(vp8_ptr + 8u) & 0x3FFFu);
        KEEL_TRY(detail::validate_decode_allocation(w, h, 4u, SampleType::U8, opts));
        Allocator* a_alloc = (as<usize>(w) * as<usize>(h) <= 16ULL * 1024 * 1024) ? arena.allocator() : default_allocator();
        KEEL_TRY_ASSIGN(alpha_buf, decode_alph_chunk(alph_ptr, alph_len, w, h, arena, a_alloc));
    } else if (force_rgba) {
        if (vp8_len < 10u) [[unlikely]] {
            return ErrorCode::EndOfFile;
        }
        const u32 w = as<u32>(detail::read_u16_le(vp8_ptr + 6u) & 0x3FFFu);
        const u32 h = as<u32>(detail::read_u16_le(vp8_ptr + 8u) & 0x3FFFu);
        KEEL_TRY(detail::validate_decode_allocation(w, h, 4u, SampleType::U8, opts));
        Allocator* a_alloc = (as<usize>(w) * as<usize>(h) <= 16ULL * 1024 * 1024) ? arena.allocator() : default_allocator();
        alpha_buf = Array<u8>(as<usize>(w) * as<usize>(h), u8{255}, a_alloc);
    }

    return decode_vp8_lossy(vp8_ptr, vp8_len, alpha_buf.empty() ? nullptr : alpha_buf.data(),
                            expected_w, expected_h, opts, arena, dst_alloc);
}

// ============================================================================
// 6. Native Lossless VP8L WebP Encoder (`encode_webp`)
// ============================================================================

class Vp8lBitWriter {
public:
    explicit Vp8lBitWriter(Allocator* alloc) noexcept : m_bytes(alloc) {}

    void put_bits(u32 val, i32 n) {
        if (n <= 0) return;
        const u64 mask = (n == 32) ? 0xFFFFFFFFULL : ((1ULL << n) - 1ULL);
        m_buf |= (as<u64>(val) & mask) << m_bits;
        m_bits += n;
        while (m_bits >= 8) {
            m_bytes.push_back(as<u8>(m_buf & 0xFFu));
            m_buf >>= 8;
            m_bits -= 8;
        }
    }

    void flush() {
        if (m_bits > 0) {
            m_bytes.push_back(as<u8>(m_buf & 0xFFu));
            m_buf = 0;
            m_bits = 0;
        }
    }

    [[nodiscard]] const Array<u8>& bytes() const noexcept { return m_bytes; }

private:
    Array<u8> m_bytes;
    u64 m_buf = 0;
    i32 m_bits = 0;
};

struct SymFreq {
    u32 freq = 0;
    u16 sym = 0;
};

void build_limited_code_lengths(const u32* freqs, usize n, i32 max_bits, u8* out_lengths, Arena& arena) {
    for (usize i = 0; i < n; ++i) out_lengths[i] = 0u;

    ArenaTemp tmp = arena.begin_temp();
    ArenaArray<SymFreq> active(arena, n);
    for (usize i = 0; i < n; ++i) {
        if (freqs[i] > 0u) {
            active.push_back(SymFreq{.freq = freqs[i], .sym = as<u16>(i)});
        }
    }
    const usize m = active.size();
    if (m == 0u) return;
    if (m == 1u) {
        out_lengths[active[0].sym] = 1u;
        return;
    }

    // Sort active symbols by descending frequency (ties broken by ascending symbol)
    keel::sort(MutArrayRef<SymFreq>(active.data(), m), [](const SymFreq& a, const SymFreq& b) noexcept {
        return (a.freq != b.freq) ? (a.freq > b.freq) : (a.sym < b.sym);
    });

    // Build standard Huffman depths via two-queue O(m) algorithm, clamping to `max_bits` via Kraft adjustment.
    struct Node {
        u64 weight = 0;
        i32 parent = -1;
    };
    ArenaArray<Node> nodes(arena, 2u * m);
    for (usize i = 0; i < m; ++i) {
        nodes.push_back(Node{.weight = active[m - 1u - i].freq, .parent = -1});
    }
    usize leaf_i = 0;
    usize int_i = m;
    for (usize step = 0; step + 1u < m; ++step) {
        auto pick_min = [&]() noexcept -> usize {
            if (leaf_i < m && (int_i >= nodes.size() || nodes[leaf_i].weight <= nodes[int_i].weight)) {
                return leaf_i++;
            }
            return int_i++;
        };
        const usize a = pick_min();
        const usize b = pick_min();
        const i32 p_idx = as<i32>(nodes.size());
        nodes[a].parent = p_idx;
        nodes[b].parent = p_idx;
        nodes.push_back(Node{.weight = nodes[a].weight + nodes[b].weight, .parent = -1});
    }

    ArenaArray<i32> depths(arena, m);
    depths.resize(m);
    const u32 target_kraft = 1u << max_bits;
    u32 kraft = 0;
    for (usize i = 0; i < m; ++i) {
        i32 d = 0;
        for (i32 cur = nodes[m - 1u - i].parent; cur >= 0; cur = nodes[cur].parent) {
            ++d;
        }
        if (d > max_bits) d = max_bits;
        if (d < 1) d = 1;
        depths[i] = d;
        kraft += 1u << (max_bits - d);
    }

    // If clamping to `max_bits` caused `kraft > target_kraft`, lengthen codes of least-frequent symbols first
    while (kraft > target_kraft) {
        for (usize idx = m; idx-- > 0u;) {
            if (depths[idx] < max_bits) {
                kraft -= 1u << (max_bits - depths[idx]);
                ++depths[idx];
                kraft += 1u << (max_bits - depths[idx]);
                if (kraft <= target_kraft) break;
            }
        }
    }
    // If `kraft < target_kraft`, shorten codes of most-frequent symbols where `diff >= delta`
    while (kraft < target_kraft) {
        const u32 deficit = target_kraft - kraft;
        bool changed = false;
        for (usize i = 0; i < m; ++i) {
            if (depths[i] > 1) {
                const u32 gain = 1u << (max_bits - depths[i]); // shortening d -> d-1 adds 2^(max_bits - d)
                if (gain <= deficit) {
                    --depths[i];
                    kraft += gain;
                    changed = true;
                    break;
                }
            }
        }
        if (!changed) break;
    }

    for (usize i = 0; i < m; ++i) {
        out_lengths[active[i].sym] = as<u8>(depths[i]);
    }
}

void build_canonical_reversed_codes(const u8* lengths, usize n, u16* out_codes) noexcept {
    u16 counts[16]{};
    for (usize i = 0; i < n; ++i) {
        if (lengths[i] > 0) ++counts[lengths[i]];
    }
    u16 next_code[16]{};
    u16 code = 0;
    for (i32 b = 1; b <= 15; ++b) {
        code = as<u16>((code + counts[b - 1]) << 1);
        next_code[b] = code;
    }
    for (usize i = 0; i < n; ++i) {
        const u8 cl = lengths[i];
        if (cl > 0) {
            out_codes[i] = as<u16>(Vp8lHuffTree::reverse_bits(next_code[cl]++, cl));
        } else {
            out_codes[i] = 0;
        }
    }
}

void write_vp8l_huff_tree(Vp8lBitWriter& bw, const u32* freqs, usize n, u8* out_lengths, u16* out_codes, Arena& arena) {
    usize nz = 0;
    u16 s0 = 0;
    u16 s1 = 0;
    for (usize i = 0; i < n; ++i) {
        out_lengths[i] = 0;
        out_codes[i] = 0;
        if (freqs[i] > 0u) {
            if (nz == 0u) s0 = as<u16>(i);
            else if (nz == 1u) s1 = as<u16>(i);
            ++nz;
        }
    }

    if (nz == 0u) {
        bw.put_bits(1u, 1); // simple
        bw.put_bits(0u, 1); // 1 symbol
        bw.put_bits(0u, 1); // 1-bit sym0 = 0
        bw.put_bits(0u, 1);
        return;
    }
    if (nz == 1u && s0 < 256u) {
        bw.put_bits(1u, 1); // simple
        bw.put_bits(0u, 1); // 1 symbol
        if (s0 <= 1u) {
            bw.put_bits(0u, 1);
            bw.put_bits(s0, 1);
        } else {
            bw.put_bits(1u, 1);
            bw.put_bits(s0, 8);
        }
        return; // 0 bits per symbol!
    }
    if (nz == 2u && s0 < 256u && s1 < 256u) {
        bw.put_bits(1u, 1); // simple
        bw.put_bits(1u, 1); // 2 symbols
        if (s0 <= 1u) {
            bw.put_bits(0u, 1);
            bw.put_bits(s0, 1);
        } else {
            bw.put_bits(1u, 1);
            bw.put_bits(s0, 8);
        }
        bw.put_bits(s1, 8);
        out_lengths[s0] = 1u;
        out_codes[s0] = 0u;
        out_lengths[s1] = 1u;
        out_codes[s1] = 1u;
        return;
    }

    build_limited_code_lengths(freqs, n, 15, out_lengths, arena);
    build_canonical_reversed_codes(out_lengths, n, out_codes);

    // RLE-encode `out_lengths` using symbols 0..15, 17 (3..10 zeros), 18 (11..138 zeros)
    ArenaTemp tmp = arena.begin_temp();
    struct ClTok {
        u8 sym = 0;
        u8 extra_bits = 0;
        u8 extra_val = 0;
    };
    usize trim_n = n;
    while (trim_n > 2u && out_lengths[trim_n - 1u] == 0u) {
        --trim_n;
    }

    ArenaArray<ClTok> cl_toks(arena, trim_n);
    u32 cl_freqs[19]{};
    usize i = 0;
    while (i < n) {
        if (out_lengths[i] == 0u) {
            usize run = 1u;
            while (i + run < n && out_lengths[i + run] == 0u && run < 138u) {
                ++run;
            }
            if (run >= 11u) {
                cl_toks.push_back(ClTok{18u, 7u, as<u8>(run - 11u)});
                ++cl_freqs[18];
                i += run;
                continue;
            }
            if (run >= 3u) {
                cl_toks.push_back(ClTok{17u, 3u, as<u8>(run - 3u)});
                ++cl_freqs[17];
                i += run;
                continue;
            }
        }
        const u8 cl = out_lengths[i++];
        cl_toks.push_back(ClTok{cl, 0u, 0u});
        ++cl_freqs[cl];
    }

    u8 cl_lens[19]{};
    u16 cl_codes[19]{};
    usize cl_nz = 0;
    u16 cl_only = 0;
    for (usize k = 0; k < 19u; ++k) {
        if (cl_freqs[k] > 0u) {
            ++cl_nz;
            cl_only = as<u16>(k);
        }
    }
    if (cl_nz == 1u) {
        cl_lens[cl_only] = 1u;
        cl_codes[cl_only] = 0u;
    } else {
        build_limited_code_lengths(cl_freqs, 19u, 7, cl_lens, arena);
        build_canonical_reversed_codes(cl_lens, 19u, cl_codes);
    }

    u32 num_cl_out = 4u;
    for (u32 k = 18u; k >= 4u; --k) {
        if (cl_lens[kCodeLengthCodeOrder[k]] != 0u) {
            num_cl_out = k + 1u;
            break;
        }
    }

    bw.put_bits(0u, 1); // normal code
    bw.put_bits(num_cl_out - 4u, 4);
    for (u32 k = 0; k < num_cl_out; ++k) {
        bw.put_bits(cl_lens[kCodeLengthCodeOrder[k]], 3);
    }
    bw.put_bits(0u, 1); // max_symbol == alphabet_size

    for (usize t = 0; t < cl_toks.size(); ++t) {
        const ClTok tok = cl_toks[t];
        if (cl_nz > 1u) {
            bw.put_bits(cl_codes[tok.sym], cl_lens[tok.sym]);
        }
        if (tok.extra_bits > 0u) {
            bw.put_bits(tok.extra_val, tok.extra_bits);
        }
    }
}

inline void encode_lz77_prefix(u32 val, u16& out_sym, i32& out_ebits, u32& out_eval) noexcept {
    const u32 v = val - 1u;
    if (v < 4u) {
        out_sym = as<u16>(v);
        out_ebits = 0;
        out_eval = 0;
        return;
    }
    i32 msb = 0;
    u32 tmp = v;
    while (tmp > 1u) {
        tmp >>= 1;
        ++msb;
    }
    out_ebits = msb - 1;
    const u32 second = (v >> out_ebits) & 1u;
    out_sym = as<u16>(2 * msb + as<i32>(second));
    out_eval = v & ((1u << out_ebits) - 1u);
}

} // namespace webp_impl
} // namespace

// ============================================================================
// Public Entry Points (`peek_webp`, `decode_webp`, `encode_webp`)
// ============================================================================

Result<ImageInfo> peek_webp(ByteRef bytes) {
    const usize len = bytes.size();
    if (len < 12u) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    const u8* d = bytes.data();
    if (d[0] != 'R' || d[1] != 'I' || d[2] != 'F' || d[3] != 'F' ||
        d[8] != 'W' || d[9] != 'E' || d[10] != 'B' || d[11] != 'P') [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const u32 riff_size = detail::read_u32_le(d + 4u);
    if (riff_size < 4u) [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const usize limit = ((usize{8} + as<usize>(riff_size)) < len) ? (usize{8} + as<usize>(riff_size)) : len;

    ImageInfo info{};
    info.format = ImageFormat::Webp;
    info.bits_per_sample = 8u;
    info.sample_type = SampleType::U8;
    info.has_palette = false;
    info.page_count = 1u;
    info.exif_orientation = 1u;

    bool saw_header = false;
    bool has_anim = false;
    u32 anmf_count = 0;
    usize off = 12u;

    while (off + 8u <= limit) {
        const u8* fcc = d + off;
        const u32 csize = detail::read_u32_le(d + off + 4u);
        const usize payload_off = off + 8u;
        if (csize > limit - payload_off) {
            if (!saw_header) return ErrorCode::EndOfFile;
            break;
        }
        const u8* payload = d + payload_off;

        if (!saw_header && mem_eq(fcc, "VP8X", 4)) {
            if (csize != 10u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u8 flags = payload[0];
            if ((flags & 0xC1u) != 0u || payload[1] != 0u || payload[2] != 0u || payload[3] != 0u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u32 cw = webp_impl::read_u24_le(payload + 4u) + 1u;
            const u32 ch = webp_impl::read_u24_le(payload + 7u) + 1u;
            if (as<u64>(cw) * as<u64>(ch) >= (1ULL << 32)) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            info.width = cw;
            info.height = ch;
            info.channels = ((flags & 0x10u) != 0u) ? 4u : 3u;
            has_anim = ((flags & 0x02u) != 0u);
            saw_header = true;
        } else if (!saw_header && mem_eq(fcc, "VP8L", 4)) {
            if (csize < 5u || payload[0] != 0x2Fu) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u32 hdr = detail::read_u32_le(payload + 1u);
            if (((hdr >> 29) & 7u) != 0u) [[unlikely]] {
                return ErrorCode::NotSupported;
            }
            info.width = (hdr & 0x3FFFu) + 1u;
            info.height = ((hdr >> 14) & 0x3FFFu) + 1u;
            info.channels = (((hdr >> 28) & 1u) != 0u) ? 4u : 3u;
            saw_header = true;
            break;
        } else if (!saw_header && mem_eq(fcc, "VP8 ", 4)) {
            if (csize < 10u) [[unlikely]] {
                return ErrorCode::EndOfFile;
            }
            const u32 tag = webp_impl::read_u24_le(payload);
            if ((tag & 1u) != 0u || payload[3] != 0x9Du || payload[4] != 0x01u || payload[5] != 0x2Au) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            info.width = as<u32>(detail::read_u16_le(payload + 6u) & 0x3FFFu);
            info.height = as<u32>(detail::read_u16_le(payload + 8u) & 0x3FFFu);
            if (info.width == 0 || info.height == 0) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            info.channels = 3u;
            saw_header = true;
            break;
        } else if (mem_eq(fcc, "EXIF", 4)) {
            const u8 ori = detail::parse_exif_orientation_flexible(payload, csize);
            if (ori != 0u) info.exif_orientation = ori;
        } else if (has_anim && mem_eq(fcc, "ANMF", 4)) {
            ++anmf_count;
        }

        const usize padded = as<usize>(csize) + (as<usize>(csize) & 1u);
        if (padded > limit - payload_off) break;
        off = payload_off + padded;
    }

    if (!saw_header) [[unlikely]] {
        return (len < 20u) ? ErrorCode::EndOfFile : ErrorCode::InvalidData;
    }
    if (has_anim && anmf_count > 0u) {
        info.page_count = anmf_count;
    }
    return info;
}

Result<Image> decode_webp(ByteRef bytes, const ImageDecodeOptions& opts, Allocator* alloc) {
    const usize len = bytes.size();
    if (len < 12u) [[unlikely]] {
        return ErrorCode::EndOfFile;
    }
    const u8* d = bytes.data();
    if (d[0] != 'R' || d[1] != 'I' || d[2] != 'F' || d[3] != 'F' ||
        d[8] != 'W' || d[9] != 'E' || d[10] != 'B' || d[11] != 'P') [[unlikely]] {
        return ErrorCode::InvalidData;
    }
    const u32 riff_size = detail::read_u32_le(d + 4u);
    if (riff_size < 4u || usize{8} + as<usize>(riff_size) > len) [[unlikely]] {
        return (usize{8} + as<usize>(riff_size) > len) ? ErrorCode::EndOfFile : ErrorCode::InvalidData;
    }
    const usize limit = usize{8} + as<usize>(riff_size);

    Allocator* dst_alloc = alloc ? alloc : default_allocator();
    ArenaTemp scratch = get_scratch(dst_alloc);

    bool is_vp8x = false;
    bool has_anim = false;
    bool vp8x_alpha = false;
    u32 canvas_w = 0;
    u32 canvas_h = 0;
    u32 anim_bg_argb = 0;
    u8 exif_orientation = 1u;

    const u8* alph_ptr = nullptr;
    usize alph_len = 0;
    const u8* vp8_ptr = nullptr;
    usize vp8_len = 0;
    bool is_lossless = false;

    struct AnmfChunk {
        const u8* ptr = nullptr;
        usize len = 0;
    };
    ArenaArray<AnmfChunk> anmf_frames(scratch.arena(), 8u);

    usize off = 12u;
    bool first_chunk = true;
    while (off + 8u <= limit) {
        const u8* fcc = d + off;
        const u32 csize = detail::read_u32_le(d + off + 4u);
        const usize payload_off = off + 8u;
        if (csize > limit - payload_off) [[unlikely]] {
            return ErrorCode::EndOfFile;
        }
        const u8* payload = d + payload_off;

        if (first_chunk && mem_eq(fcc, "VP8X", 4)) {
            if (csize != 10u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            const u8 flags = payload[0];
            if ((flags & 0xC1u) != 0u || payload[1] != 0u || payload[2] != 0u || payload[3] != 0u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            canvas_w = webp_impl::read_u24_le(payload + 4u) + 1u;
            canvas_h = webp_impl::read_u24_le(payload + 7u) + 1u;
            if (as<u64>(canvas_w) * as<u64>(canvas_h) >= (1ULL << 32)) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            is_vp8x = true;
            has_anim = ((flags & 0x02u) != 0u);
            vp8x_alpha = ((flags & 0x10u) != 0u);
        } else if (mem_eq(fcc, "ANIM", 4)) {
            if (csize < 6u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            // ANIM background color is stored in [B, G, R, A] byte order
            anim_bg_argb = (as<u32>(payload[3]) << 24) | (as<u32>(payload[2]) << 16) |
                           (as<u32>(payload[1]) << 8) | as<u32>(payload[0]);
        } else if (has_anim && mem_eq(fcc, "ANMF", 4)) {
            if (csize < 16u) [[unlikely]] {
                return ErrorCode::InvalidData;
            }
            anmf_frames.push_back(AnmfChunk{.ptr = payload, .len = csize});
        } else if (!has_anim && mem_eq(fcc, "ALPH", 4)) {
            alph_ptr = payload;
            alph_len = csize;
        } else if (!has_anim && vp8_ptr == nullptr && mem_eq(fcc, "VP8L", 4)) {
            vp8_ptr = payload;
            vp8_len = csize;
            is_lossless = true;
            if (!is_vp8x) break;
        } else if (!has_anim && vp8_ptr == nullptr && mem_eq(fcc, "VP8 ", 4)) {
            vp8_ptr = payload;
            vp8_len = csize;
            is_lossless = false;
            if (!is_vp8x) break;
        } else if (mem_eq(fcc, "EXIF", 4)) {
            const u8 ori = detail::parse_exif_orientation_flexible(payload, csize);
            if (ori != 0u) exif_orientation = ori;
        }

        first_chunk = false;
        const usize padded = as<usize>(csize) + (as<usize>(csize) & 1u);
        if (padded > limit - payload_off) {
            off = limit;
            break;
        }
        off = payload_off + padded;
    }

    Image img(dst_alloc);
    if (has_anim) {
        if (anmf_frames.empty()) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        if (opts.page >= anmf_frames.size()) [[unlikely]] {
            return ErrorCode::OutOfRange;
        }
        const u16 out_ch = vp8x_alpha ? 4u : 3u;
        KEEL_TRY_ASSIGN(const usize canvas_bytes,
                        detail::validate_decode_allocation(canvas_w, canvas_h, 4u, SampleType::U8, opts));
        Array<u8> canvas(canvas_bytes, u8{0}, (out_ch == 4u) ? dst_alloc : scratch.allocator());

        const u8 bg_r = as<u8>((anim_bg_argb >> 16) & 0xFFu);
        const u8 bg_g = as<u8>((anim_bg_argb >> 8) & 0xFFu);
        const u8 bg_b = as<u8>(anim_bg_argb & 0xFFu);
        const u8 bg_a = vp8x_alpha ? as<u8>((anim_bg_argb >> 24) & 0xFFu) : u8{255};
        for (usize i = 0; i < as<usize>(canvas_w) * as<usize>(canvas_h); ++i) {
            canvas[i * 4u + 0u] = bg_r;
            canvas[i * 4u + 1u] = bg_g;
            canvas[i * 4u + 2u] = bg_b;
            canvas[i * 4u + 3u] = bg_a;
        }

        for (u32 f = 0; f <= opts.page; ++f) {
            const AnmfChunk& fc = anmf_frames[f];
            const u32 fx = webp_impl::read_u24_le(fc.ptr + 0u) * 2u;
            const u32 fy = webp_impl::read_u24_le(fc.ptr + 3u) * 2u;
            const u32 fw = webp_impl::read_u24_le(fc.ptr + 6u) + 1u;
            const u32 fh = webp_impl::read_u24_le(fc.ptr + 9u) + 1u;
            const u8 f_flags = fc.ptr[15];
            const bool no_blend = ((f_flags & 0x02u) != 0u);
            const bool dispose_bg = ((f_flags & 0x01u) != 0u);
            if (fx + fw > canvas_w || fy + fh > canvas_h) [[unlikely]] {
                return ErrorCode::InvalidData;
            }

            const u8* f_alph = nullptr;
            usize f_alph_len = 0;
            const u8* f_vp8 = nullptr;
            usize f_vp8_len = 0;
            bool f_lossless = false;

            usize sub_off = 16u;
            while (sub_off + 8u <= fc.len) {
                const u8* sfcc = fc.ptr + sub_off;
                const u32 scsize = detail::read_u32_le(fc.ptr + sub_off + 4u);
                const usize sp_off = sub_off + 8u;
                if (scsize > fc.len - sp_off) [[unlikely]] {
                    return ErrorCode::EndOfFile;
                }
                if (mem_eq(sfcc, "ALPH", 4)) {
                    f_alph = fc.ptr + sp_off;
                    f_alph_len = scsize;
                } else if (mem_eq(sfcc, "VP8L", 4)) {
                    f_vp8 = fc.ptr + sp_off;
                    f_vp8_len = scsize;
                    f_lossless = true;
                } else if (mem_eq(sfcc, "VP8 ", 4)) {
                    f_vp8 = fc.ptr + sp_off;
                    f_vp8_len = scsize;
                    f_lossless = false;
                }
                const usize spadded = as<usize>(scsize) + (as<usize>(scsize) & 1u);
                if (spadded > fc.len - sp_off) break;
                sub_off = sp_off + spadded;
            }
            if (f_vp8 == nullptr) [[unlikely]] {
                return ErrorCode::InvalidData;
            }

            ArenaTemp frame_tmp = scratch.arena().begin_temp();
            KEEL_TRY_ASSIGN(Image sub_img,
                            webp_impl::decode_single_webp_bitstream(
                                f_vp8, f_vp8_len, f_lossless, f_alph, f_alph_len,
                                fw, fh, true, opts, scratch.arena(), frame_tmp.allocator()));

            for (u32 r = 0; r < fh; ++r) {
                const u8* srow = sub_img.pixels.data() + as<usize>(r) * as<usize>(fw) * 4u;
                u8* drow = canvas.data() + (as<usize>(fy + r) * as<usize>(canvas_w) + as<usize>(fx)) * 4u;
                for (u32 c = 0; c < fw; ++c) {
                    const u8* sp = srow + as<usize>(c) * 4u;
                    u8* dp = drow + as<usize>(c) * 4u;
                    if (no_blend || sp[3] == 255u) {
                        mem_copy(dp, sp, 4u);
                    } else if (sp[3] > 0u) {
                        const u32 sa = sp[3];
                        const u32 da = dp[3];
                        const u32 inv_sa = 255u - sa;
                        const u32 out_a255 = sa * 255u + da * inv_sa;
                        const u8 out_a = as<u8>((out_a255 + 127u) / 255u);
                        if (out_a > 0u) {
                            for (usize k = 0; k < 3u; ++k) {
                                const u32 num = as<u32>(sp[k]) * sa * 255u + as<u32>(dp[k]) * da * inv_sa;
                                dp[k] = as<u8>((num + out_a255 / 2u) / out_a255);
                            }
                        }
                        dp[3] = out_a;
                    }
                }
            }

            if (dispose_bg && f < opts.page) {
                for (u32 r = 0; r < fh; ++r) {
                    u8* drow = canvas.data() + (as<usize>(fy + r) * as<usize>(canvas_w) + as<usize>(fx)) * 4u;
                    for (u32 c = 0; c < fw; ++c) {
                        drow[c * 4u + 0u] = bg_r;
                        drow[c * 4u + 1u] = bg_g;
                        drow[c * 4u + 2u] = bg_b;
                        drow[c * 4u + 3u] = bg_a;
                    }
                }
            }
        }

        img.width = canvas_w;
        img.height = canvas_h;
        img.channels = out_ch;
        img.sample_type = SampleType::U8;
        if (out_ch == 4u) {
            img.pixels = keel::move(canvas);
        } else {
            const usize npix = as<usize>(canvas_w) * as<usize>(canvas_h);
            img.pixels = Array<u8>(npix * 3u, u8{0}, dst_alloc);
            for (usize i = 0; i < npix; ++i) {
                img.pixels[i * 3u + 0u] = canvas[i * 4u + 0u];
                img.pixels[i * 3u + 1u] = canvas[i * 4u + 1u];
                img.pixels[i * 3u + 2u] = canvas[i * 4u + 2u];
            }
        }
    } else {
        if (opts.page > 0u) [[unlikely]] {
            return ErrorCode::OutOfRange;
        }
        if (vp8_ptr == nullptr) [[unlikely]] {
            return ErrorCode::InvalidData;
        }
        KEEL_TRY_ASSIGN(img,
                        webp_impl::decode_single_webp_bitstream(
                            vp8_ptr, vp8_len, is_lossless, alph_ptr, alph_len,
                            is_vp8x ? canvas_w : 0u, is_vp8x ? canvas_h : 0u,
                            is_vp8x && vp8x_alpha, opts, scratch.arena(), dst_alloc));
    }

    if (opts.apply_exif_orientation && exif_orientation >= 2u && exif_orientation <= 8u) {
        if (exif_orientation >= 5u) {
            KEEL_TRY(detail::validate_decode_allocation(img.height, img.width, img.channels, img.sample_type, opts));
        }
        KEEL_TRY(detail::orient_image_in_place(img, exif_orientation, dst_alloc));
    }
    return img;
}

Result<Array<u8>> encode_webp(const ImageView& view, const WebpEncodeOptions& opts, Allocator* alloc) {
    KEEL_TRY_ASSIGN(const detail::ValidatedView vv, detail::validate_image_view(view));
    if (view.width > 16383u || view.height > 16383u) [[unlikely]] {
        return ErrorCode::OutOfRange; // VP8L simple header stores 14-bit width-1 & height-1 (max 16384; libwebp caps at 16383)
    }
    if (view.sample_type != SampleType::U8) [[unlikely]] {
        return ErrorCode::NotSupported;
    }
    if (view.channels < 1u || view.channels > 4u) [[unlikely]] {
        return ErrorCode::NotSupported;
    }

    Allocator* dst_alloc = alloc ? alloc : default_allocator();
    ArenaTemp scratch = get_scratch(dst_alloc);
    Arena& arena = scratch.arena();

    const u32 w = view.width;
    const u32 h = view.height;
    const usize npix = as<usize>(w) * as<usize>(h);

    // Pack source pixels into ARGB32 and detect whether any pixel has alpha < 255
    Allocator* work_alloc = (npix * sizeof(u32) <= 16ULL * 1024 * 1024) ? arena.allocator() : default_allocator();
    Array<u32> argb(npix, u32{0}, work_alloc);
    bool alpha_used = false;
    for (u32 r = 0; r < h; ++r) {
        const u8* srow = view.pixels.data() + as<usize>(r) * vv.stride_bytes;
        u32* drow = argb.data() + as<usize>(r) * as<usize>(w);
        if (view.channels == 1u) {
            for (u32 c = 0; c < w; ++c) {
                const u32 g = srow[c];
                drow[c] = 0xFF000000u | (g << 16) | (g << 8) | g;
            }
        } else if (view.channels == 2u) {
            for (u32 c = 0; c < w; ++c) {
                const u32 g = srow[c * 2u + 0u];
                const u32 a = srow[c * 2u + 1u];
                if (a != 255u) alpha_used = true;
                drow[c] = (a << 24) | (g << 16) | (g << 8) | g;
            }
        } else if (view.channels == 3u) {
            for (u32 c = 0; c < w; ++c) {
                drow[c] = 0xFF000000u | (as<u32>(srow[c * 3u + 0u]) << 16) |
                          (as<u32>(srow[c * 3u + 1u]) << 8) | as<u32>(srow[c * 3u + 2u]);
            }
        } else {
            for (u32 c = 0; c < w; ++c) {
                const u32 a = srow[c * 4u + 3u];
                if (a != 255u) alpha_used = true;
                drow[c] = (a << 24) | (as<u32>(srow[c * 4u + 0u]) << 16) |
                          (as<u32>(srow[c * 4u + 1u]) << 8) | as<u32>(srow[c * 4u + 2u]);
            }
        }
    }

    const bool use_lz77 = (opts.effort > 0);
    // Apply SubtractGreen forward transform (`R -= G`, `B -= G`) for RGB/RGBA decorrelation
    const bool use_sub_green = (view.channels >= 3u);
    if (use_sub_green) {
        u32* p = argb.data();
        for (usize i = 0; i < npix; ++i) {
            const u32 px = p[i];
            const u32 g = (px >> 8) & 0xFFu;
            const u32 r = ((px >> 16) - g) & 0xFFu;
            const u32 b = (px - g) & 0xFFu;
            p[i] = (px & 0xFF00FF00u) | (r << 16) | b;
        }
    }

    constexpr u32 kCacheBits = 7u;
    constexpr usize kCacheSize = usize{1} << kCacheBits;
    constexpr u32 kCacheShift = 32u - kCacheBits;
    const usize green_alpha = 256u + 24u + (use_lz77 ? kCacheSize : 0u);

    struct EncToken {
        u16 g_sym = 0;
        u8 r = 0;
        u8 b = 0;
        u8 a = 0;
        u8 d_sym = 0;
        i8 len_ebits = 0;
        i8 dist_ebits = 0;
        u16 len_eval = 0;
        u32 dist_eval = 0;
    };

    Array<EncToken> tokens(work_alloc);
    tokens.reserve(npix);

    u32 freqs_g[280 + kCacheSize]{};
    u32 freqs_r[256]{};
    u32 freqs_b[256]{};
    u32 freqs_a[256]{};
    u32 freqs_d[40]{};

    u32 color_cache[kCacheSize]{};
    bool cache_valid[kCacheSize]{};

    constexpr usize kHashBits = 14u;
    constexpr usize kHashSize = usize{1} << kHashBits;
    ArenaArray<i32> hash_head(arena, use_lz77 ? kHashSize : 1u);
    if (use_lz77) {
        hash_head.resize(kHashSize);
        for (usize i = 0; i < kHashSize; ++i) {
            hash_head[i] = -1;
        }
    }

    const u32* src = argb.data();
    usize pos = 0;
    while (pos < npix) {
        const u32 px = src[pos];
        if (use_lz77) {
            // 1. Check 1-pixel RLE / LZ77 match via hash table + immediate left neighbor (`dist == 1`)
            usize best_len = 0;
            usize best_dist = 1;

            auto try_cand = [&](usize cand_pos) noexcept {
                const usize dist = pos - cand_pos;
                if (dist == 0 || dist > (1u << 20)) return;
                const usize max_len = ((npix - pos) < 4096u) ? (npix - pos) : 4096u;
                usize l = 0;
                while (l < max_len && src[cand_pos + l] == src[pos + l]) {
                    ++l;
                }
                if (l > best_len) {
                    best_len = l;
                    best_dist = dist;
                }
            };

            if (pos > 0 && src[pos - 1u] == px) {
                try_cand(pos - 1u);
            }
            if (pos >= w && src[pos - w] == px) {
                try_cand(pos - w);
            }
            const u32 h_idx = (0x1E35A7BDu * px) >> (32u - kHashBits);
            const i32 prev_pos = hash_head[h_idx];
            if (prev_pos >= 0 && src[as<usize>(prev_pos)] == px) {
                try_cand(as<usize>(prev_pos));
            }
            hash_head[h_idx] = as<i32>(pos);

            if (best_len >= 2u) {
                u16 l_sym = 0;
                i32 l_ebits = 0;
                u32 l_eval = 0;
                webp_impl::encode_lz77_prefix(as<u32>(best_len), l_sym, l_ebits, l_eval);

                // Map `best_dist` to VP8L `plane_code`: `1` for `dist == w`, `2` for `dist == 1`, else `dist + 120`
                u32 plane_code = as<u32>(best_dist) + 120u;
                if (best_dist == w) {
                    plane_code = 1u;
                } else if (best_dist == 1u) {
                    plane_code = 2u;
                }
                u16 d_sym = 0;
                i32 d_ebits = 0;
                u32 d_eval = 0;
                webp_impl::encode_lz77_prefix(plane_code, d_sym, d_ebits, d_eval);

                tokens.push_back(EncToken{
                    .g_sym = as<u16>(256u + l_sym),
                    .d_sym = as<u8>(d_sym),
                    .len_ebits = as<i8>(l_ebits),
                    .dist_ebits = as<i8>(d_ebits),
                    .len_eval = as<u16>(l_eval),
                    .dist_eval = d_eval,
                });
                ++freqs_g[256u + l_sym];
                ++freqs_d[d_sym];

                for (usize k = 0; k < best_len; ++k) {
                    const u32 cpx = src[pos + k];
                    const u32 cidx = (0x1E35A7BDu * cpx) >> kCacheShift;
                    color_cache[cidx] = cpx;
                    cache_valid[cidx] = true;
                    hash_head[(0x1E35A7BDu * cpx) >> (32u - kHashBits)] = as<i32>(pos + k);
                }
                pos += best_len;
                continue;
            }

            // 2. Check Color Cache hit
            const u32 cidx = (0x1E35A7BDu * px) >> kCacheShift;
            if (cache_valid[cidx] && color_cache[cidx] == px) {
                const u16 sym = as<u16>(280u + cidx);
                tokens.push_back(EncToken{.g_sym = sym});
                ++freqs_g[sym];
                ++pos;
                continue;
            }
            color_cache[cidx] = px;
            cache_valid[cidx] = true;
        }

        // 3. Literal ARGB token
        const u8 a = as<u8>((px >> 24) & 0xFFu);
        const u8 r = as<u8>((px >> 16) & 0xFFu);
        const u8 g = as<u8>((px >> 8) & 0xFFu);
        const u8 b = as<u8>(px & 0xFFu);
        tokens.push_back(EncToken{.g_sym = g, .r = r, .b = b, .a = a});
        ++freqs_g[g];
        ++freqs_r[r];
        ++freqs_b[b];
        ++freqs_a[a];
        ++pos;
    }

    // Ensure distance tree has at least 1 symbol so header stays valid even if 0 LZ77 matches occurred
    if (freqs_d[0] == 0u) {
        bool any_d = false;
        for (usize i = 0; i < 40u; ++i) {
            if (freqs_d[i] > 0u) {
                any_d = true;
                break;
            }
        }
        if (!any_d) freqs_d[0] = 1u;
    }

    webp_impl::Vp8lBitWriter bw(default_allocator());
    // Transform header
    if (use_sub_green) {
        bw.put_bits(1u, 1); // transform present
        bw.put_bits(2u, 2); // SUBTRACT_GREEN
    }
    bw.put_bits(0u, 1); // no more transforms

    // Color cache header
    if (use_lz77) {
        bw.put_bits(1u, 1);
        bw.put_bits(kCacheBits, 4);
    } else {
        bw.put_bits(0u, 1);
    }

    // No meta-Huffman
    bw.put_bits(0u, 1);

    u8 len_g[280 + kCacheSize]{};
    u16 cod_g[280 + kCacheSize]{};
    u8 len_r[256]{}, len_b[256]{}, len_a[256]{}, len_d[40]{};
    u16 cod_r[256]{}, cod_b[256]{}, cod_a[256]{}, cod_d[40]{};

    webp_impl::write_vp8l_huff_tree(bw, freqs_g, green_alpha, len_g, cod_g, arena);
    webp_impl::write_vp8l_huff_tree(bw, freqs_r, 256u, len_r, cod_r, arena);
    webp_impl::write_vp8l_huff_tree(bw, freqs_b, 256u, len_b, cod_b, arena);
    webp_impl::write_vp8l_huff_tree(bw, freqs_a, 256u, len_a, cod_a, arena);
    webp_impl::write_vp8l_huff_tree(bw, freqs_d, 40u, len_d, cod_d, arena);

    for (usize i = 0; i < tokens.size(); ++i) {
        const EncToken& t = tokens[i];
        bw.put_bits(cod_g[t.g_sym], len_g[t.g_sym]);
        if (t.g_sym < 256u) {
            bw.put_bits(cod_r[t.r], len_r[t.r]);
            bw.put_bits(cod_b[t.b], len_b[t.b]);
            bw.put_bits(cod_a[t.a], len_a[t.a]);
        } else if (t.g_sym < 280u) {
            if (t.len_ebits > 0) bw.put_bits(t.len_eval, t.len_ebits);
            bw.put_bits(cod_d[t.d_sym], len_d[t.d_sym]);
            if (t.dist_ebits > 0) bw.put_bits(t.dist_eval, t.dist_ebits);
        }
    }
    bw.flush();

    const Array<u8>& stream = bw.bytes();
    const u32 vp8l_size = 5u + as<u32>(stream.size());
    const u32 pad = vp8l_size & 1u;
    const u32 riff_size = 4u + 8u + vp8l_size + pad;

    Array<u8> out(dst_alloc);
    out.reserve(8u + riff_size);
    out.push_back('R'); out.push_back('I'); out.push_back('F'); out.push_back('F');
    detail::push_u32_le(out, riff_size);
    out.push_back('W'); out.push_back('E'); out.push_back('B'); out.push_back('P');
    out.push_back('V'); out.push_back('P'); out.push_back('8'); out.push_back('L');
    detail::push_u32_le(out, vp8l_size);
    out.push_back(0x2Fu);
    const u32 hdr = ((w - 1u) & 0x3FFFu) | (((h - 1u) & 0x3FFFu) << 14) | (alpha_used ? (1u << 28) : 0u);
    detail::push_u32_le(out, hdr);
    out.append(stream);
    if (pad != 0u) {
        out.push_back(0u);
    }

    return out;
}

} // namespace keel::imagefile
