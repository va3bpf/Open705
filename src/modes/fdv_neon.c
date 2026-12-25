/* codec2's dot products (its codec2_math.h) on the Cortex-A9's NEON, for
 * codec2 built with __EMBEDDED__ (src/Makefile): its own are Arm's
 * CMSIS-DSP, which the program does not have.
 *
 * The 700D and 700E receivers spend nearly all their time out of sync in
 * these: the OFDM timing search correlates every offset with the pilots.
 * Built for the PC, codec2 does it with GCC's vector types, which here
 * came out as scalar loads through the stack (-mno-unaligned-access): 65
 * ms a 160 ms block. Four products a step here, as the sum's order
 * changes the last bits only. */
#include <arm_neon.h>
#include <stddef.h>
#include "codec2_math.h"

static float lanes(float32x4_t v)
{
    float32x2_t s = vadd_f32(vget_low_f32(v), vget_high_f32(v));

    return vget_lane_f32(vpadd_f32(s, s), 0);
}

/* sum of l[i] r[i] */
void codec2_dot_product_f32(float *l, float *r, size_t n, float *result)
{
    float32x4_t acc = vdupq_n_f32(0.0f);
    size_t k = 0;
    float sum;

    for (; k + 4 <= n; k += 4)
        acc = vmlaq_f32(acc, vld1q_f32(l + k), vld1q_f32(r + k));
    sum = lanes(acc);
    for (; k < n; k++)
        sum += l[k] * r[k];
    *result = sum;
}

/* sum of l[i] r[i], complex (neither conjugated) */
void codec2_complex_dot_product_f32(COMP *l, COMP *r, size_t n, float *re, float *im)
{
    float32x4_t rr = vdupq_n_f32(0.0f), ii = rr, ri = rr, ir = rr;
    size_t k = 0;
    float sr, si;

    for (; k + 4 <= n; k += 4) {
        float32x4x2_t a = vld2q_f32(&l[k].real);  /* val[0] the real parts, val[1] the imaginary */
        float32x4x2_t b = vld2q_f32(&r[k].real);

        rr = vmlaq_f32(rr, a.val[0], b.val[0]);
        ii = vmlaq_f32(ii, a.val[1], b.val[1]);
        ri = vmlaq_f32(ri, a.val[0], b.val[1]);
        ir = vmlaq_f32(ir, a.val[1], b.val[0]);
    }
    sr = lanes(vsubq_f32(rr, ii));
    si = lanes(vaddq_f32(ri, ir));
    for (; k < n; k++) {
        sr += l[k].real * r[k].real - l[k].imag * r[k].imag;
        si += l[k].real * r[k].imag + l[k].imag * r[k].real;
    }
    *re = sr;
    *im = si;
}
