/* The digital voice modes: the SHARC's part, the rates (armlink.h). */

#include "armlink.h"
#include "filt.h"

#define PI 3.14159265f
/* radians a sample to OpenDMR's units, 5 a Hz (dvfront.c's) */
#define K_DISC (48000.0f / (2.0f * PI) * 5.0f)

/* The filters: windowed sincs (linear phase: an IIR's group delay would
   smear the 4FSK symbols, dvfront.c), cut at 0.45 of the low rate.
   - Decimating: D_TAPS a step of k, 48 taps for 8 kHz, as dvfront.c's.
   - Interpolating: I_TAPS a step: the images start at the low rate less
     the signal's top (M17 at 24 kHz: 20 kHz, its RRC to 3.6); 32 taps at
     k 2. Run a phase at a time: I_TAPS products a sample. */
#define K_MAX 6
#define D_TAPS 8
#define I_TAPS 16
#define CUT 0.45f

struct dec {
  int k, n;                     /* the factor (0: off), the taps */
  int pos, cnt;                 /* where the next input goes; inputs since the last output */
  float h[D_TAPS * K_MAX];
  float x[D_TAPS * K_MAX];
};

static int k_rx = 2, k_mic = 6, k_tx = 2;     /* M17's, till the ARM says */
static struct dec d_rx, d_mic;
static int k_audio;             /* the remote audio's factor, 0 off */
static struct dec d_audio, d_audio_r;
#define AQ 8                    /* the remote audio's queue, a power of 2 */
static int aq[AQ];
static int aq_in, aq_out;
static float h_tx[I_TAPS * K_MAX];
static float x_tx[I_TAPS];      /* the ARM's last samples, [0] the newest */
static int ph_tx;               /* 48 kHz frames since x_tx[0] came */
static float y_tx;              /* this frame's frequency, the sample's units */

static struct lp lp_i, lp_q;    /* the receiver's channel */
static float pa, pb, pwr;

static void zero(float *x, int n)
{
  int i;

  for (i = 0; i < n; i++)
    x[i] = 0.0f;
}

static float wrap(float x)
{
  while (x > PI)
    x -= 2.0f * PI;
  while (x < -PI)
    x += 2.0f * PI;
  return x;
}

/* n taps of a low-pass at fc (a fraction of 48 kHz): sinc times a
   Blackman window, their sum @gain */
static void design(float *h, int n, float fc, float gain)
{
  float sum = 0.0f;
  int i;

  for (i = 0; i < n; i++) {
    float t = (float)i - 0.5f * (float)(n - 1);
    float w = 2.0f * PI * (float)i / (float)(n - 1);
    float s = t == 0.0f ? 2.0f * fc : sin_(wrap(2.0f * PI * fc * t)) / (PI * t);

    h[i] = s * (0.42f - 0.5f * cos_(wrap(w)) + 0.08f * cos_(wrap(2.0f * w)));
    sum += h[i];
  }
  for (i = 0; i < n; i++)
    h[i] *= gain / sum;
}

static void dec_set(struct dec *d, int k)
{
  d->k = k;
  d->n = D_TAPS * k;
  d->pos = d->cnt = 0;
  zero(d->x, D_TAPS * K_MAX);
  if (k > 1)
    design(d->h, d->n, CUT / (float)k, 1.0f);
}

/* one 48 kHz sample in; 1 with the low rate's in *out */
static int dec_put(struct dec *d, float v, float *out)
{
  int i, j;
  float y;

  if (d->k <= 1) {
    *out = v;
    return d->k;
  }
  d->x[d->pos] = v;
  if (++d->pos == d->n)
    d->pos = 0;
  if (++d->cnt < d->k)
    return 0;
  d->cnt = 0;
  y = 0.0f;                     /* d->x[d->pos] the oldest */
  for (i = 0, j = d->pos; i < d->n; i++) {
    y += d->x[j] * d->h[d->n - 1 - i];
    if (++j == d->n)
      j = 0;
  }
  *out = y;
  return 1;
}

static int sample_word(int tag, float v)
{
  int s = v > 32767.0f ? 32767 : v < -32767.0f ? -32767 : (int)v;

  return tag << 24 | (s & 0xFFFF) << 8;
}

static int factor(int x)
{
  return x < 0 || x > K_MAX ? 0 : x;
}

void link_audio_word(int w)
{
  int k = factor(w & 0xFF);

  if (k != k_audio) {
    k_audio = k;
    if (k) {
      dec_set(&d_audio, k);
      dec_set(&d_audio_r, k);
    }
    aq_in = aq_out = 0;
  }
}

static void queue(int w)
{
  if (aq_in - aq_out < AQ)      /* full: dropped (it should not be) */
    aq[aq_in++ & (AQ - 1)] = w;
}

void link_audio(float l, float r, int stereo)
{
  float v, u;
  int got;

  if (!k_audio)
    return;
  got = dec_put(&d_audio, l * 32768.0f, &v);
  dec_put(&d_audio_r, r * 32768.0f, &u);    /* in step, so it is ready */
  if (got) {
    queue(sample_word(LINK_TAG_AUDIO, v));
    if (stereo)
      queue(sample_word(LINK_TAG_AUDIO_R, u));
  }
}

int link_audio_take(void)
{
  return aq_in != aq_out ? aq[aq_out++ & (AQ - 1)] : 0;
}

static int rates_seen;

/* the 73 word, when it changed */
static void rates(void)
{
  int w = link_rate_word;

  int r = factor((w >> 16) & 0xFF), m = factor((w >> 8) & 0xFF), t = factor(w & 0xFF);

  if (w == rates_seen)
    return;
  rates_seen = w;

  if (r != k_rx)
    dec_set(&d_rx, k_rx = r);
  if (m != k_mic)
    dec_set(&d_mic, k_mic = m);
  if (t != k_tx) {
    k_tx = t;
    if (t > 1)                  /* gain k: one sample in k is not 0 */
      design(h_tx, I_TAPS * t, CUT / (float)t, (float)t);
    link_tx_start();
  }
}

/* the receive machine (rx.h): the channel 12.5 kHz wide, NXDN48's 6.25 */
static void link_rx_reset(const struct rx_setup *s)
{
  float channel_hz = s->mode == RX_NXDN48 ? 6250.0f : 12500.0f;

  rates();
  if (d_rx.n != D_TAPS * k_rx)
    dec_set(&d_rx, k_rx);       /* the first time */
  lp_design(&lp_i, 0.5f * channel_hz);
  lp_copy(&lp_q, &lp_i);
  pa = pb = pwr = 0.0f;
}

static float link_rx(const struct rx_frame *f)
{
  float x, y, a, b, v;

  rates();
  rx_iq(f, &x, &y);
  a = lp_run(&lp_i, x);
  b = lp_run(&lp_q, y);
  pwr = a * a + b * b;
  /* the frequency: the angle of (a + jb)(pa - j pb) */
  v = atan2_(b * pa - a * pb, a * pa + b * pb) * K_DISC;
  pa = a;
  pb = b;
  if (dec_put(&d_rx, v, &v))
    link_out = sample_word(LINK_TAG_RX, v);
  return 0.0f;                  /* the sound: the ARM's (main.c play_take()) */
}

static float link_rx_power(void)
{
  return pwr;
}

const struct rx_machine rx_link = { "link", link_rx_reset, link_rx, link_rx_power };

/* FreeDV: ssb.c's receiver on the upper sideband, its audio to the ARM */
static void fdv_reset(const struct rx_setup *s)
{
  struct rx_setup u = *s;

  rates();
  if (d_rx.n != D_TAPS * k_rx)
    dec_set(&d_rx, k_rx);       /* the first time */
  u.mode = RX_USB;
  rx_ssb.reset(&u);
}

static float fdv_rx(const struct rx_frame *f)
{
  float v;

  rates();
  if (dec_put(&d_rx, rx_ssb.frame(f) * 32768.0f, &v))
    link_out = sample_word(LINK_TAG_RX, v);
  return 0.0f;                  /* the sound: the ARM's */
}

static float fdv_power(void)
{
  return rx_ssb.power();
}

const struct rx_machine rx_fdv = { "FreeDV", fdv_reset, fdv_rx, fdv_power };

static void al_start(void);

void link_tx_start(void)
{
  rates();
  if (d_mic.n != D_TAPS * k_mic)
    dec_set(&d_mic, k_mic);
  al_start();
  if (k_tx > 1 && h_tx[I_TAPS * k_tx / 2] == 0.0f)
    design(h_tx, I_TAPS * k_tx, CUT / (float)k_tx, (float)k_tx);
  zero(x_tx, I_TAPS);
  ph_tx = 0;
  y_tx = 0.0f;
}

static void play(int w);

/* The microphone's level to the vocoders: -12 dB against FM's. FM takes
   the same audio through its pre-emphasis (about 0.3 at 300 Hz) and
   clips it at full deviation (tx.c); the vocoders pass their input's
   level on as it is and only D-STAR's has a ceiling (about -16 dBFS rms
   out). Speech that just reaches FM's full deviation (codec2's ve9qrp
   and hts1a, simulated) is at -14 dBFS rms with peaks at +7 to +11 dBFS,
   0.6 % of it clipped: as was sent in DMR, NXDN, YSF and P25 [a user's
   report, 0.6.0: "much too sensitive" there, D-STAR "not bad", FM
   "great"]. With 0.25 it is at -26 dBFS rms, peaks -3 dBFS: the speech
   level of codec2's own samples. One MIC GAIN then suits all modes. */
#define DV_MIC 0.25f

/* The automatic level: stock's D-STAR has one (it has no menu item: MIC
   GAIN is the only setting), so ours has one too, for every digital
   voice mode, always on. Measured on stock [HW, 2026-12-31, its D-STAR
   decoded on the PC]: noise stepped by 34 dB came out 8 dB apart, both
   edges settled in 80-100 ms (four or five vocoder frames), no overshoot
   on the way up and no slow recovery after the drop: a fast compressor
   about 4:1, not a slow AGC. Speech 30 dB apart came out 12 dB apart.

   Ours, on the vocoders' samples (8 kHz):
   - the power followed, 5 ms up and 20 ms down (AL_UP, AL_DOWN; 50 ms
     left a 15-20 dB hole for 150 ms after a loud sound stopped, which
     stock does not have);
   - the gain G0 (Ref / rms)^(3/4), so 4 dB in moves the output 1 dB
     (Ref -26 dBFS rms; the follower, quicker up than down, reads speech
     a few dB over its rms, so the output sits under the formula's);
   - at most AL_MAX: quieter than that the gain stays, so the noise
     between words is not pulled up further;
   - peaks over AL_KNEE bent softly under full scale (al_clip).
   G0 and AL_MAX were set against stock [HW, 2026-12-31, D-STAR, USB
   audio at MIC GAIN 50 %]. With 3/4 = 1/4 + 1/8 the gain is two square
   roots of (Ref^2 / power) and a third of the first: no log or exp. */
#define AL_REF2 0.002512f       /* Ref^2: (10^(-26/20))^2 */
#define AL_G0 1.884f            /* +5.5 dB at Ref */
#define AL_MAX 5.012f           /* +14 dB */
#define AL_UP 0.005f            /* s */
#define AL_DOWN 0.02f           /* s */
#define AL_KNEE 0.5f            /* -6 dBFS */
static float al_pwr = AL_REF2;  /* the power, full scale 1 */
static float al_up, al_down;    /* its steps, from the rate */

static void al_start(void)
{
  float fs = 48000.0f / (float)(k_mic > 1 ? k_mic : 1);

  al_up = 1.0f / (fs * AL_UP);
  al_down = 1.0f / (fs * AL_DOWN);
  al_pwr = AL_REF2;             /* as for speech at Ref: no jump at the start */
}

/* x over AL_KNEE goes towards 1 but never past it */
static float al_clip(float x)
{
  float m = x < 0.0f ? -x : x, over;

  if (m <= AL_KNEE)
    return x;
  over = m - AL_KNEE;
  m = AL_KNEE + over / (1.0f + over * (1.0f / (1.0f - AL_KNEE)));
  return x < 0.0f ? -m : m;
}

/* one vocoder sample, full scale 1, in and out */
static float al_run(float x)
{
  float p = x * x, u, q, g;

  al_pwr += (p > al_pwr ? al_up : al_down) * (p - al_pwr);
  u = AL_REF2 / (al_pwr + 1e-12f);
  q = sqrt_(sqrt_(u));          /* u^(1/4) */
  g = AL_G0 * q * sqrt_(q);     /* x u^(1/8): u^(3/8) = (Ref / rms)^(3/4) */
  if (g > AL_MAX)
    g = AL_MAX;
  return al_clip(x * g);
}

float link_tx(float mic)
{
  float v;

  rates();
  play(link_play_word);
  if (dec_put(&d_mic, mic * (DV_MIC * 32768.0f), &v))
    link_out = sample_word(LINK_TAG_MIC, 32768.0f * al_run(v * (1.0f / 32768.0f)));
  return y_tx * (LINK_DEV_FULL / 32768.0f);
}

float link_tx_audio(float mic)
{
  return link_tx(mic) * (1.0f / LINK_DEV_FULL);
}

/* The interpolator: the ARM's samples come one every k_tx frames; frame
   ph after one, the output is sum_j x[j] h[ph + j k] (the zeros between
   the samples left out). A sample missing: a 0 in its place; one early
   or late: taken where it comes. */
static void play(int w)
{
  int j, newest = ((w >> 8) & 0xFF) == LINK_PLAY_TX;
  const float *h;
  float y;

  if (k_tx == 0) {
    y_tx = 0.0f;
    return;
  }
  if (!newest && ++ph_tx < k_tx)
    goto run;
  for (j = I_TAPS - 1; j > 0; j--)
    x_tx[j] = x_tx[j - 1];
  x_tx[0] = newest ? (float)(w >> 16) : 0.0f;
  ph_tx = 0;
run:
  if (k_tx == 1) {
    y_tx = x_tx[0];
    return;
  }
  h = h_tx + ph_tx;
  y = 0.0f;
  for (j = 0; j < I_TAPS; j++)
    y += x_tx[j] * h[j * k_tx];
  y_tx = y;
}
