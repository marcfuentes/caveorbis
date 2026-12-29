// SPDX-License-Identifier: GPL-3.0-only
// Part of CaveOrbis (2026), not of spelunkomp: added beside its blitter, which includes it.
//
// The blitter's pixels eight at a time (SSE4.1 or NEON). The colour arithmetic is the tables' of blitter.cpp, worked out
// instead of looked up: x * y / 31 rounded down is (x * y * 2115) >> 16 for every product a 5-bit channel can make here
// (x up to 31, y up to 63).
#pragma once

#include <cstdint>

#if defined(__SSE4_1__)
#include <smmintrin.h>
#define SPELUNK_BLIT_VECTOR 1
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#define SPELUNK_BLIT_VECTOR 1
#endif

#ifdef SPELUNK_BLIT_VECTOR
namespace spelunk::blitvec {

#if defined(__SSE4_1__)
using V = __m128i;
inline V Load(const uint16_t *p) { return _mm_loadu_si128(reinterpret_cast<const V *>(p)); }
inline void Store(uint16_t *p, V v) { _mm_storeu_si128(reinterpret_cast<V *>(p), v); }
inline V Set(uint16_t x) { return _mm_set1_epi16(static_cast<short>(x)); }
inline V Reverse(V v) { return _mm_shuffle_epi8(v, _mm_set_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14)); }
inline V And(V a, V b) { return _mm_and_si128(a, b); }
inline V Or(V a, V b) { return _mm_or_si128(a, b); }
inline V Add(V a, V b) { return _mm_add_epi16(a, b); }
inline V Sub(V a, V b) { return _mm_sub_epi16(a, b); }
inline V Min(V a, V b) { return _mm_min_epu16(a, b); }
template <int N> inline V Left(V a) { return _mm_slli_epi16(a, N); }
template <int N> inline V Right(V a) { return _mm_srli_epi16(a, N); }
inline V Div31(V a) { return _mm_mulhi_epu16(a, _mm_set1_epi16(2115)); }
inline V Mul(V a, V b) { return _mm_mullo_epi16(a, b); }
inline V TopBit(V a) { return _mm_srai_epi16(a, 15); } // (all ones where bit 15 is set)
inline V Pick(V mask, V yes, V no) { return _mm_blendv_epi8(no, yes, mask); }
inline bool None(V mask) { return _mm_testz_si128(mask, mask); }
#else
using V = uint16x8_t;
inline V Load(const uint16_t *p) { return vld1q_u16(p); }
inline void Store(uint16_t *p, V v) { vst1q_u16(p, v); }
inline V Set(uint16_t x) { return vdupq_n_u16(x); }
inline V Reverse(V v) {
    v = vrev64q_u16(v);
    return vextq_u16(v, v, 4);
}
inline V And(V a, V b) { return vandq_u16(a, b); }
inline V Or(V a, V b) { return vorrq_u16(a, b); }
inline V Add(V a, V b) { return vaddq_u16(a, b); }
inline V Sub(V a, V b) { return vsubq_u16(a, b); }
inline V Min(V a, V b) { return vminq_u16(a, b); }
template <int N> inline V Left(V a) { return vshlq_n_u16(a, N); }
template <int N> inline V Right(V a) { return vshrq_n_u16(a, N); }
inline V Div31(V a) {
    const uint16x4_t m = vdup_n_u16(2115);
    return vcombine_u16(vshrn_n_u32(vmull_u16(vget_low_u16(a), m), 16), vshrn_n_u32(vmull_u16(vget_high_u16(a), m), 16));
}
inline V Mul(V a, V b) { return vmulq_u16(a, b); }
inline V TopBit(V a) { return vreinterpretq_u16_s16(vshrq_n_s16(vreinterpretq_s16_u16(a), 15)); }
inline V Pick(V mask, V yes, V no) { return vbslq_u16(mask, yes, no); }
inline bool None(V mask) { return vmaxvq_u16(mask) == 0; }
#endif

// The source's and the destination's parts of a blend (SourceTerm and DestTerm of blitter.cpp)
template <int M>
inline V Term(V own, V s, V d, V alpha) {
    if constexpr ((M & 3) == 3) {
        return own;
    } else {
        V by = (M & 3) == 0 ? alpha : (M & 3) == 1 ? s : d;
        if constexpr (M & 4) {
            by = Sub(Set(31), by);
        }
        return Div31(Mul(by, own));
    }
}

// Draws as many whole eights of the row from `dst` up to `end` as there are, and moves `dst` and `src` past them. A row
// whose source it also writes over is left alone: there each pixel can depend on the one before
template <int MODE, bool TINT, bool TRANS>
inline void Row(uint16_t *&dst, const uint16_t *&src, const uint16_t *end, int stepX, uint8_t sAlpha, uint8_t dAlpha, const uint8_t *tint) {
    const std::intptr_t width = end - dst;
    if (width < 8) {
        return;
    }
    const uint16_t *const first = stepX > 0 ? src : src - (width - 1);
    if (first < end && dst < first + width) {
        return;
    }
    const V five = Set(0x1F), sa = Set(sAlpha), da = Set(dAlpha);
    const V tr = Set(tint[0]), tg = Set(tint[1]), tb = Set(tint[2]);
    for (; end - dst >= 8; dst += 8, src += 8 * stepX) {
        const V pen = stepX > 0 ? Load(src) : Reverse(Load(src - 7));
        const V opaque = TopBit(pen);
        if constexpr (TRANS) {
            if (None(opaque)) {
                continue;
            }
        }
        V out = pen;
        if constexpr (MODE != 64 || TINT) {
            V r = And(Right<10>(pen), five), g = And(Right<5>(pen), five), b = And(pen, five);
            if constexpr (TINT) {
                r = Min(Div31(Mul(r, tr)), five);
                g = Min(Div31(Mul(g, tg)), five);
                b = Min(Div31(Mul(b, tb)), five);
            }
            if constexpr (MODE != 64) {
                constexpr int SM = MODE & 7, DM = (MODE >> 3) & 7;
                const V under = Load(dst);
                const V dr = And(Right<10>(under), five), dg = And(Right<5>(under), five), db = And(under, five);
                r = Min(Add(Term<SM>(r, r, dr, sa), Term<DM>(dr, r, dr, da)), five);
                g = Min(Add(Term<SM>(g, g, dg, sa), Term<DM>(dg, g, dg, da)), five);
                b = Min(Add(Term<SM>(b, b, db, sa), Term<DM>(db, b, db, da)), five);
            }
            out = Or(And(pen, Set(0x8000)), Or(Left<10>(r), Or(Left<5>(g), b)));
        }
        if constexpr (TRANS) {
            out = Pick(opaque, out, Load(dst));
        }
        Store(dst, out);
    }
}

} // namespace spelunk::blitvec
#endif
