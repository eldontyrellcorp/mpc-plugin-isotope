// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Isotope's sound: a paraphonic, semi-modular analogue-style synthesizer, all original code.
//
//   OSC 1 ─┐ OSC MIX            ┌ ENV 2 (ENV DEPTH), LFO (MOD DEPTH), key track
//   OSC 2 ─┼─────────── VCF IN ─ 12 dB multimode filter ─ OD IN ─ overdrive ─ VCA IN ─ VCA ─ DELAY IN ─ delay ─ out
//   NOISE ─┘ (NOISE)            LP / BP / HP (VCF 1), its complement (VCF 2)              ▲ ENV 1 (VCA CV), VCA BIAS
//   LFO ─ ATT 2 ─ both oscillators' pulse widths; LFO ─ MOD DEPTH ─ the filter's frequency
//   sample & hold (noise, its own clock), slew limiter, two attenuators, mult, invert, two sums, MIDI gate, ASSIGN
//   the patch bay: eight cables from the 24 outputs to the 32 inputs, in volts; a cable into an input that has a
//   normal (a default connection) breaks it, as a jack does.
//
// The voice runs at twice the sample rate (a half-band filter brings it down before the delay):
//   - the oscillators morph from sine through triangle, saw and square to a "tone mod" wave (a saw less a pulse),
//     band-limited: every jump and every corner is smoothed at its exact time by a band-limited step or ramp, including
//     sync restarts, a pulse width moving across the phase and a switched shape;
//   - the LFO is the same oscillator with its own five waves, so at audio rate it is band-limited too;
//   - the filter is a zero-delay-feedback state-variable filter whose integrators saturate, so the resonance sings,
//     then self-oscillates in a sine bounded by the saturation;
//   - the overdrive is an asymmetric tanh with antiderivative anti-aliasing, then a tilt tone control;
//   - the delay is a bucket-brigade model: its bandwidth falls as its time grows, repeats darken, the time glides
//     (the pitch bends when TIME turns), and the feedback can go past one and keep building, softly clipped.
// After the delay: four effect slots (38 types each, fx.h), in series or side by side, in stereo.
#pragma once

#include "fx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace isotope {

constexpr float kPi = 3.14159265358979f;

// the patch bay: the outputs and inputs in the panel's order (rows of three outputs, rows of four inputs)
enum OutJack
{
    OOsc1 = 0, OOsc2, OOscMix, OVcf1, OVcf2, OOverdrive, OVca, OOutput, ONoise, OEnv1, OEnv2, OInvert,
    OLfo, OLfoUni, OSh, OMult1, OMult2, OMidiGate, OAtt1, OAtt2, OSlew, OSum1, OSum2, OAssign, kNumOut
};
enum InJack
{
    IOsc1 = 0, IOsc2, IOsc12, IInvert, IShape1, IShape2, IPw1, IPw2, IVcf, IFreqMod, IRes, IOd, IVcaIn, IVcaCv,
    IDelayIn, IDelayTime, IEGate1, IEGate2, IShIn, IShClock, ILfoRate, ILfoShape, ILfoTrig, IMult, IAtt1In, IAtt1Cv,
    IAtt2In, ISlewIn, ISum1A, ISum1B, ISum2A, ISum2B, kNumIn
};
static_assert(kNumIn == 32 && kNumOut == 24, "the patch bay has 32 inputs and 24 outputs");
constexpr int kCables = 8;
constexpr int kFx = 4;
enum FxRouting { Route1234 = 0, Route12p34, Route12x34, RouteAll, kNumRoutings };

enum VcfMode { ModeLP = 0, ModeBP, ModeHP };
enum Range { R32 = 0, R16, R8, RWide };
enum Priority { PrioLast = 0, PrioLow, PrioHigh };
enum ModSrc { MsOff = 0, MsVel, MsWheel, MsAft };
enum AssignSrc { AsOsc1 = 0, AsOsc2, AsVel, AsWheel, AsAft };

// the LFO's divisions when it follows the MPC's tempo: a cycle's length in bars
constexpr int kLfoDivs = 21;
constexpr double kLfoDivBars[kLfoDivs] = {4.0, 3.0, 2.0, 1.5, 1.0, 0.5, 0.375, 1.0 / 3, 0.25, 0.2, 0.1875, 1.0 / 6, 1.0 / 7,
                                          0.125, 0.09375, 1.0 / 12, 1.0 / 16, 1.0 / 24, 1.0 / 32, 1.0 / 48, 1.0 / 64};
// the delay's divisions when it follows the tempo: in quarter notes
constexpr int kDelayDivs = 13;
constexpr double kDelayDivQ[kDelayDivs] = {0.125, 1.0 / 6, 0.1875, 0.25, 1.0 / 3, 0.375, 0.5, 2.0 / 3, 0.75, 1.0, 4.0 / 3, 1.5, 2.0};

// ------------------------------------------------------------------------------------------------- the knobs' laws
inline float clamp01(float x) { return std::max(0.0f, std::min(1.0f, x)); }
inline float cutoffHz(float v) { return 20.0f * std::pow(1000.0f, clamp01(v)); }                 // 20 Hz .. 20 kHz
inline float attackTime(float v) { return 0.0005f * std::pow(20000.0f, clamp01(v)); }           // 0.5 ms .. 10 s
inline float decayTime(float v) { return 0.002f * std::pow(7500.0f, clamp01(v)); }              // 2 ms .. 15 s
inline float lfoHz(float v) { return 0.01f * std::pow(1.0e6f, clamp01(v)); }                    // 0.01 Hz .. 10 kHz
inline float shHz(float v) { return 0.05f * std::pow(10000.0f, clamp01(v)); }                   // 0.05 .. 500 Hz
inline float delaySec(float v) { return 0.024f * std::pow(640.0f / 24.0f, clamp01(v)); }        // 24 .. 640 ms
inline float portaTime(float v) { return v < 0.005f ? 0.0f : 0.002f * std::pow(2500.0f, clamp01(v)); }   // off, 2 ms .. 5 s
inline float slewTime(float v) { return v < 0.005f ? 0.0f : 0.001f * std::pow(5000.0f, clamp01(v)); }    // 5 V in 1 ms .. 5 s
inline float glideTime(float v) { return v < 0.005f ? 0.0f : 0.001f * std::pow(2000.0f, clamp01(v)); }   // off, 1 ms .. 2 s
inline float duty(float w) { return 0.5f - 0.47f * clamp01(w); }                                // WIDTH: 50 % .. 3 %
inline int zoneOf(float v, int n) { return std::max(0, std::min(n - 1, (int)(v * (float)n))); }
// a cable's LEVEL (-1..1) to its gain: an audio taper, so small amounts (a vibrato) are easy to set
inline float cableGain(float a) { return a * std::fabs(a); }

// tanh's Padé approximant, exact at +-3 and flat beyond
inline float sat(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// linear up to T, then bending softly towards L (a circuit's headroom: clean at ordinary levels)
inline float knee(float x, float T, float L)
{
    const float a = std::fabs(x);
    if (a <= T) return x;
    const float y = T + (L - T) * sat((a - T) / (L - T));
    return x < 0.0f ? -y : y;
}

// tanh with first-order antiderivative anti-aliasing: the mean of tanh between two samples
struct TanhAdaa
{
    double x1 = 0, f1 = 0;
    static double logcosh(double x)
    {
        const double a = std::fabs(x);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
    }
    float tick(float xf)
    {
        const double x = xf, f = logcosh(x), d = x - x1;
        const double y = std::fabs(d) < 1e-5 ? std::tanh(0.5 * (x + x1)) : (f - f1) / d;
        x1 = x;
        f1 = f;
        return (float)y;
    }
};

// ------------------------------------------------------------------------------------------------- the settings
struct Settings
{
    float tune[2] = {0, 0};                    // TUNE: -1..1
    float shape[2] = {0.5f, 0.5f}, width[2] = {0, 0};
    int range[2] = {R8, R8};
    float oscMix = 0.5f;
    bool sync = false, para = false;
    int vcfMode = ModeLP;
    float freq = 0.6f, reso = 0.2f;
    bool keyTrk = false;
    float modDepth = 0, envDepth = 0.4f;       // -1..1
    float noise = 0, vcaBias = 0;
    float lfoRate = 0.45f, lfoShape = 0;
    bool lfoKeySync = false;
    float dTime = 0.5f, dRepeats = 0.3f, dMix = 0;
    float drive = 0, tone = 0.5f, odLevel = 0.5f, volume = 0.7f;
    float shRate = 0.5f, shGlide = 0, slew = 0, porta = 0, att1 = 0, att2 = 0;
    float env[2][4] = {{0.05f, 0.4f, 0.8f, 0.3f}, {0.05f, 0.4f, 0.3f, 0.3f}};
    int cableSrc[kCables] = {}, cableDst[kCables] = {};          // 0: none, else 1 + the jack
    float cableAmt[kCables] = {};                                // -1..1
    int priority = PrioLast;
    bool tuneSnap = false;
    bool shapeSwitch[3] = {false, false, false};                 // OSC 1, OSC 2, LFO: switched (else blended)
    bool lfoSync = false, lfoOneShot = false;
    bool retrig = true;
    int vcfModSrc = MsOff;
    float vcfModAmt = 0.5f;
    int assign = AsWheel;
    int bendRange = 2;
    bool delaySync = false;
    float vcaVel = 0;
    int fxType[kFx] = {};
    float fxMix[kFx] = {}, fxP1[kFx] = {}, fxP2[kFx] = {};
    int fxRouting = Route1234;
};

struct Transport
{
    bool playing = false, ppqValid = false;
    double ppq = 0, ppqPerSample = 0, bpm = 120;
};

// ------------------------------------------------------------------------------------------------- band-limited steps
// the band-limited step and ramp (a Kaiser-windowed sinc of Z samples either side, cut at 0.36 of the oversampled
// rate: flat to 20 kHz, -80 dB where an alias would come back into the audible band). Stored whole: the naive step
// and ramp are taken away where they are used (their kink at 0 would spoil the interpolation).
struct BlepTable
{
    static constexpr int Z = 8, R = 128, N = 2 * Z * R + 1;
    float step[N + 1], ramp[N + 1];
    BlepTable()
    {
        const double fc = 0.36, beta = 8.0, pi = 3.14159265358979323846;
        auto i0 = [](double v) {
            double s = 1, t = 1;
            for (int k = 1; k < 40; ++k) { t *= (v / (2.0 * k)) * (v / (2.0 * k)); s += t; }
            return s;
        };
        std::vector<double> h((size_t)N);
        for (int i = 0; i < N; ++i)
        {
            const double t = (double)(i - Z * R) / R;
            const double x = 2.0 * fc * t;
            const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
            const double r = t / Z;
            h[(size_t)i] = 2.0 * fc * sinc * i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
        }
        double acc = 0;
        std::vector<double> st((size_t)N);
        for (int i = 1; i < N; ++i) { acc += 0.5 * (h[(size_t)i - 1] + h[(size_t)i]) / R; st[(size_t)i] = acc; }
        double ra = 0;
        for (int i = 0; i < N; ++i)
        {
            st[(size_t)i] /= acc;
            if (i) ra += 0.5 * (st[(size_t)i - 1] + st[(size_t)i]) / R;
            step[i] = (float)st[(size_t)i];
            ramp[i] = (float)ra;
        }
        const double endErr = ra - Z;
        for (int i = 0; i < N; ++i) ramp[i] = (float)(ramp[i] - endErr * (double)i / (N - 1));
        step[N] = step[N - 1];
        ramp[N] = ramp[N - 1];
    }
    static const BlepTable& get() { static const BlepTable t; return t; }
};

// A morphing oscillator: five waves from one phase, blended (two neighbours mixed) or switched. Its output is Z - 1
// samples late, so an edge between two samples is smoothed on both sides of it.
//   oscillator waves: sine, triangle, saw, square (its duty from WIDTH), tone mod (a saw less a pulse: a saw with a
//   step at the pulse's edge, which WIDTH moves)
//   LFO waves: sine, triangle, saw, square, reverse saw
struct MorphOsc
{
    static constexpr int Z = BlepTable::Z, L = 64, M = L - 1;
    double p = 0;
    float naive[L] = {}, corr[L] = {};
    int n = 0;
    bool lfo = false;
    float w[5] = {0, 0, 1, 0, 0};
    float pw = 0.5f;
    static_assert((L & M) == 0, "the ring's size is a power of two");

    float value(double ph) const
    {
        float v = 0.0f;
        const float f = (float)ph;
        if (w[0] != 0.0f) v += w[0] * std::sin(2.0f * kPi * f);
        if (w[1] != 0.0f) v += w[1] * (f < 0.5f ? 4.0f * f - 1.0f : 3.0f - 4.0f * f);
        if (w[2] != 0.0f) v += w[2] * (2.0f * f - 1.0f);
        if (lfo)
        {
            if (w[3] != 0.0f) v += w[3] * (f < 0.5f ? 1.0f : -1.0f);
            if (w[4] != 0.0f) v += w[4] * (1.0f - 2.0f * f);
        }
        else
        {
            const float sq = ph < pw ? 1.0f : -1.0f;
            if (w[3] != 0.0f) v += w[3] * sq;
            if (w[4] != 0.0f) v += w[4] * 0.5f * ((2.0f * f - 1.0f) - sq);
        }
        return v;
    }
    // the slope per unit of phase
    float slope(double ph) const
    {
        const float f = (float)ph;
        float s = 0.0f;
        if (w[0] != 0.0f) s += w[0] * 2.0f * kPi * std::cos(2.0f * kPi * f);
        s += w[1] * (f < 0.5f ? 4.0f : -4.0f) + w[2] * 2.0f + w[4] * (lfo ? -2.0f : 1.0f);
        return s;
    }

    // an edge d samples before this sample (0 <= d < 1): a jump J and a change of slope D (per sample)
    void event(float d, float J, float D)
    {
        if (J == 0.0f && D == 0.0f) return;
        const BlepTable& T = BlepTable::get();
        d = std::max(0.0f, std::min(0.999999f, d));
        for (int k = -Z + 1; k < Z; ++k)
        {
            const float t = (float)k + d;
            const float u = (t + (float)Z) * (float)BlepTable::R;
            const int i = (int)u;
            if (i < 0 || i >= BlepTable::N - 1) continue;
            const float fr = u - (float)i;
            const float st = T.step[i] + (T.step[i + 1] - T.step[i]) * fr - (t >= 0.0f ? 1.0f : 0.0f);
            const float rp = T.ramp[i] + (T.ramp[i + 1] - T.ramp[i]) * fr - std::max(0.0f, t);
            corr[(n + k) & M] += J * st + D * rp;
        }
    }
    // the waves' changes at the phase's wrap, at a half and at the pulse's edge (a jump and a change of slope per
    // unit of phase)
    float wrapJump() const { return w[2] * -2.0f + w[3] * 2.0f + w[4] * (lfo ? 2.0f : -2.0f); }
    float wrapSlope() const { return w[1] * 8.0f; }
    float halfJump() const { return lfo ? w[3] * -2.0f : 0.0f; }
    float halfSlope() const { return w[1] * -8.0f; }
    float edgeJump() const { return lfo ? 0.0f : w[3] * -2.0f + w[4] * 1.0f; }

    // advance the phase by inc (dt per sample), the segment ending `end` samples before this sample
    void segment(double inc, float dt, float end)
    {
        const double a = p, b = p + inc;
        const double q2 = lfo ? 2.0 : (double)pw;               // the pulse's edge (none for the LFO)
        auto cross = [&](double q, float J, float Dph) { event((float)((b - q) / dt) + end, J, Dph * dt); };
        const float hj = halfJump(), hs = halfSlope(), ej = edgeJump();
        if (b < 1.0)
        {
            if (a < 0.5 && b >= 0.5) cross(0.5, hj, hs);
            if (a < q2 && b >= q2) cross(q2, ej, 0.0f);
            p = b;
            return;
        }
        if (a < 0.5) cross(0.5, hj, hs);
        if (a < q2) cross(q2, ej, 0.0f);
        cross(1.0, wrapJump(), wrapSlope());
        const double c = b - 1.0;
        p = c;
        if (c >= 0.5) cross(1.5, hj, hs);
        if (c >= q2) cross(1.0 + q2, ej, 0.0f);
    }
    // a new shape or width: the wave changes under the phase (a jump where it has to)
    void setWave(const float nw[5], float npw, float dt)
    {
        bool same = std::fabs(npw - pw) < 1e-9f;
        for (int k = 0; k < 5 && same; ++k) same = nw[k] == w[k];
        if (same) return;
        const float v0 = value(p), s0 = slope(p);
        for (int k = 0; k < 5; ++k) w[k] = nw[k];
        pw = npw;
        event(0.0f, value(p) - v0, (slope(p) - s0) * dt);
    }
    // restart at phase q, d samples before this sample (a sync, a key sync, a reset)
    void jump(double q, float d, float dt)
    {
        const float v0 = value(p), s0 = slope(p);
        event(d, value(q) - v0, (slope(q) - s0) * dt);
        p = q;
    }
    float tick(float dt, bool& wrapped, float& wrapAgo)
    {
        const double before = p;
        segment(dt, dt, 0.0f);
        wrapped = p < before;
        wrapAgo = wrapped ? (float)(p / dt) : 0.0f;
        return finish();
    }
    // a slave's sample: the master restarted it wrapAgo samples before this sample
    float tickSynced(float dt, bool sync, float wrapAgo)
    {
        if (!sync) { segment(dt, dt, 0.0f); return finish(); }
        const float pre = std::max(0.0f, 1.0f - wrapAgo);
        segment((double)dt * pre, dt, wrapAgo);
        jump(0.0, wrapAgo, dt);
        segment((double)dt * wrapAgo, dt, 0.0f);
        return finish();
    }
    float hold() { return finish(); }                         // a sample without moving (a one-shot LFO that ended)
    float finish()
    {
        naive[n & M] = value(p);
        const int o = (n - Z + 1) & M;
        const float out = naive[o] + corr[o];
        corr[o] = 0.0f;
        ++n;
        return out;
    }
    // the five waves' weights for a SHAPE (0..1): two neighbours blended, or the nearest one
    static void weights(float shape, bool switched, float out[5])
    {
        for (int k = 0; k < 5; ++k) out[k] = 0.0f;
        const float x = clamp01(shape) * 4.0f;
        if (switched) { out[std::max(0, std::min(4, (int)std::lround(x)))] = 1.0f; return; }
        const int i = std::min(3, (int)x);
        const float f = x - (float)i;
        out[i] = 1.0f - f;
        out[i + 1] = f;
    }
};

// the state-variable filter (zero-delay feedback, Zavalishin's / Simper's form). Its damping grows with the
// band-pass state's square (kNl, from the resonance): past the point where it self-oscillates, the sine settles at a
// steady level, in tune. The integrators have headroom, then bend (a knee) when driven hard.
struct Svf
{
    float ic1 = 0, ic2 = 0;
    void tick(float x, float g, float kq, float kNl, float& lp, float& bp, float& hp)
    {
        const float k = std::max(-0.5f, kq + kNl * ic1 * ic1);
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        // the OTAs' limits: the resonance sings, then self-oscillates, bounded
        ic1 = knee(ic1, 2.0f, 3.0f);
        k_ = k;
        ic2 = knee(ic2, 2.5f, 4.0f);
        if (std::fabs(ic1) < 1e-20f) ic1 = 0.0f;
        if (std::fabs(ic2) < 1e-20f) ic2 = 0.0f;
        lp = v2;
        bp = v1;
        hp = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0.0f; }
    float k_ = 2.0f;                             // the damping last used (HP's output takes it)
};

// an analogue-style ADSR: the attack aims past the top (so it reaches it in a curve that ends steep), decay and
// release fall exponentially
struct Adsr
{
    enum { Idle, Attack, Decay, Release };
    int stage = Idle;
    float y = 0;
    void gate(bool on, bool retrigger)
    {
        if (on && (stage == Idle || stage == Release || retrigger)) stage = Attack;
        else if (!on && stage != Idle) stage = Release;
    }
    float tick(float ca, float cd, float s, float cr)
    {
        switch (stage)
        {
            case Attack:
                y += (1.3f - y) * ca;
                if (y >= 1.0f) { y = 1.0f; stage = Decay; }
                break;
            case Decay: y += (s - y) * cd; break;
            case Release:
                y -= y * cr;
                if (y < 1e-5f) { y = 0.0f; stage = Idle; }
                break;
            default: break;
        }
        return y;
    }
};

// the half-band low-pass that brings the voice from twice the rate down (a Kaiser-windowed sinc)
struct HalfBand
{
    static constexpr int kTaps = 95;
    float h[kTaps];
    float x[2 * kTaps] = {};
    int pos = 0;
    HalfBand()
    {
        const double beta = 7.5;
        auto i0 = [](double v) {
            double s = 1, t = 1;
            for (int k = 1; k < 30; ++k) { t *= (v / (2.0 * k)) * (v / (2.0 * k)); s += t; }
            return s;
        };
        const int M = kTaps - 1;
        double sum = 0;
        for (int n = 0; n < kTaps; ++n)
        {
            const double m = n - M / 2.0;
            const double sinc = m == 0 ? 0.5 : std::sin(3.14159265358979323846 * 0.5 * m) / (3.14159265358979323846 * m);
            const double r = 2.0 * n / M - 1.0;
            const double wv = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
            h[n] = (float)(sinc * wv);
            sum += h[n];
        }
        for (float& v : h) v = (float)(v / sum);
    }
    void push(float v)
    {
        x[pos] = x[pos + kTaps] = v;
        if (++pos == kTaps) pos = 0;
    }
    float out() const
    {
        const float* wv = x + pos;
        float acc = h[kTaps / 2] * wv[kTaps / 2];
        for (int n = (kTaps / 2) % 2 == 1 ? 0 : 1; n < kTaps / 2; n += 2) acc += h[n] * (wv[n] + wv[kTaps - 1 - n]);
        return acc;
    }
    void reset() { std::memset(x, 0, sizeof x); pos = 0; }
};

// The bucket-brigade delay (8192 stages): its clock is 4096 / T, so its bandwidth falls as the time grows; each repeat
// goes through the input filter again (darker each time); TIME glides (the pitch bends); the feedback clips softly.
struct Bbd
{
    std::vector<float> buf;
    int w = 0, mask = 0;
    float sr = 44100.0f, tSm = 0.3f, tCoef = 0.001f;
    float pre1 = 0, pre2 = 0, post = 0, hpX = 0, hpY = 0, last = 0;
    void prepare(float rate)
    {
        sr = rate;
        int size = 1;
        while (size < (int)(2.2f * rate)) size <<= 1;
        buf.assign((size_t)size, 0.0f);
        mask = size - 1;
        tCoef = 1.0f - std::exp(-1.0f / (0.06f * rate));
        reset();
    }
    void reset()
    {
        std::fill(buf.begin(), buf.end(), 0.0f);
        w = 0;
        pre1 = pre2 = post = hpX = hpY = last = 0.0f;
    }
    void snapTime(float T) { tSm = T; }
    float read(float d) const
    {
        const float pos = (float)w - d;
        const int i = (int)std::floor(pos);
        const float f = pos - (float)i;
        const float y0 = buf[(size_t)((i - 1) & mask)], y1 = buf[(size_t)(i & mask)], y2 = buf[(size_t)((i + 1) & mask)],
                    y3 = buf[(size_t)((i + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    // x: the input; T: seconds; fb: 0 .. 1.15; returns the delayed (wet) signal
    float tick(float x, float T, float fb, float hiss)
    {
        tSm += (T - tSm) * tCoef;
        const float d = std::max(4.0f, std::min((float)mask - 4.0f, tSm * sr));
        const float bw = std::min(15000.0f, 1640.0f / std::max(0.02f, tSm));
        const float c = 1.0f - std::exp(-2.0f * kPi * std::min(bw, 0.45f * sr) / sr);
        const float r = read(d);
        post += (r - post) * c;
        // the feedback: a DC-free, softly clipped repeat
        float f = r * fb;
        hpY = 0.9965f * (hpY + f - hpX);
        hpX = f;
        f = 1.4f * sat(hpY / 1.4f);
        const float in = x + f + hiss;
        pre1 += (in - pre1) * c;
        pre2 += (pre1 - pre2) * c;
        buf[(size_t)w] = pre2;
        w = (w + 1) & mask;
        return post;
    }
};

// ------------------------------------------------------------------------------------------------- the synthesizer
class Engine
{
public:
    void prepare(double sampleRate)
    {
        sr_ = (float)sampleRate;
        fs_ = 2.0f * sr_;
        bbd_.prepare(sr_);
        for (auto& f : fx_) f.prepare(sr_);
        reset();
    }
    void reset()
    {
        for (MorphOsc* o : {&osc_[0], &osc_[1], &lfo_}) *o = MorphOsc();
        lfo_.lfo = true;
        osc_[1].p = 0.31;
        svf_.reset();
        od_ = TanhAdaa();
        env_[0] = env_[1] = Adsr();
        dec_.reset();
        bbd_.reset();
        for (auto& f : fx_) f.reset();
        held_.clear();
        std::fill(std::begin(out_), std::end(out_), 0.0f);
        std::fill(std::begin(in_), std::end(in_), 0.0f);
        gateHigh_[0] = gateHigh_[1] = shClkHigh_ = lfoTrigHigh_ = false;
        lfoDone_ = false;
        shHeld_ = shOut_ = slewOut_ = 0.0f;
        shPhase_ = 0.0;
        tiltLp_ = 0.0f;
        dcX_ = dcY_ = 0.0f;
        smoothed_ = false;
        pitchInit_ = false;
        gate_ = false;
        lastOut_ = 0.0f;
    }

    // ---- MIDI (between blocks or at their events)
    void noteOn(int note, float vel)
    {
        for (size_t i = 0; i < held_.size(); ++i)
            if (held_[i].note == note) { held_.erase(held_.begin() + (long)i); break; }
        if (held_.size() >= 16) held_.erase(held_.begin());
        held_.push_back({note, true});
        vel_ = std::max(0.0f, std::min(1.0f, vel));
        newNote_ = true;
        assignNotes();
    }
    void noteOff(int note)
    {
        for (size_t i = 0; i < held_.size(); ++i)
            if (held_[i].note == note)
            {
                if (sustain_) held_[i].down = false;
                else held_.erase(held_.begin() + (long)i);
                break;
            }
        assignNotes();
    }
    void setSustain(bool on)
    {
        sustain_ = on;
        if (!on)
        {
            held_.erase(std::remove_if(held_.begin(), held_.end(), [](const Held& h) { return !h.down; }), held_.end());
            assignNotes();
        }
    }
    void allNotesOff()
    {
        held_.clear();
        sustain_ = false;
        assignNotes();
    }
    void setBend(float v) { bend_ = std::max(-1.0f, std::min(1.0f, v)); }
    void setWheel(float v) { wheel_ = clamp01(v); }
    void setAftertouch(float v) { aft_ = clamp01(v); }

    // what the panel's lights show
    bool lfoLight() const { return out_[OLfo] > 0.0f; }
    bool shLight() const { return shBlink_ > 0; }
    bool gateOn() const { return gate_; }
    float envLevel(int k) const { return env_[k].y; }
    int noteOf(int osc) const { return oscNote_[osc]; }

    // ---- the effects' settings, once a block (n: the block's length)
    void setupFx(const Settings& s, double bpm, int n)
    {
        for (int k = 0; k < kFx; ++k) fx_[k].setup(s.fxType[k], s.fxMix[k], s.fxP1[k], s.fxP2[k], bpm, n);
    }

    // ---- the sound: n samples into outL and outR
    void render(const Settings& s, const Transport& t, float* outL, float* outR, int n)
    {
        prepareBlock(s, t);
        for (int i = 0; i < n; ++i)
        {
            const double ppq = t.ppq + t.ppqPerSample * i;
            dec_.push(voice(s, t, ppq));
            dec_.push(voice(s, t, ppq + 0.5 * t.ppqPerSample));
            const float x = dec_.out();
            // the delay at the base rate
            float T;
            if (s.delaySync)
                T = (float)(kDelayDivQ[zoneOf(s.dTime, kDelayDivs)] * 60.0 / std::max(20.0, t.bpm));
            else
                T = delaySec(s.dTime + delayCv_ * 0.2f);
            if (s.delaySync && (patched_ & (1u << IDelayTime))) T *= std::exp2(-delayCv_ * 0.2f);
            T = std::max(0.02f, std::min(1.5f, T));
            const float fb = 1.15f * std::pow(sm_[kSmRepeats], 0.8f);
            const float hiss = 2e-5f * rnd();
            const float wet = bbd_.tick(x, T, fb, hiss);
            const float mix = sm_[kSmDMix];
            const float dryG = std::min(1.0f, 2.0f * (1.0f - mix)), wetG = std::min(1.0f, 2.0f * mix);
            float y = x * dryG + wet * wetG;
            lastOut_ = y;
            // a DC block, the effects (at a tenth of the level: their own drives and thresholds expect it), VOLUME,
            // a soft knee from 0.7 to the full scale
            dcY_ = y - dcX_ + dcR_ * dcY_;
            dcX_ = y;
            float L = dcY_ * kFxIn, R = L;
            effects(s.fxRouting, L, R);
            const float vol = 0.8f / kFxIn * sm_[kSmVolume] * sm_[kSmVolume];
            outL[i] = knee07(L * vol);
            outR[i] = knee07(R * vol);
        }
        if (shBlink_ > 0) shBlink_ = std::max(0, shBlink_ - n);
    }

private:
    struct Held { int note; bool down; };
    static constexpr float kFxIn = 0.3f;

    static float knee07(float y)
    {
        const float a = std::fabs(y);
        if (a <= 0.7f) return y;
        return (y > 0 ? 1.0f : -1.0f) * (0.7f + 0.3f * sat((a - 0.7f) / 0.3f));
    }

    // the four slots: in series, or side by side (a parallel pair gives its two results less the dry sound once)
    void effects(int routing, float& L, float& R)
    {
        auto chain = [this](int a, int b, float l, float r, float& ol, float& or_) {
            for (int k = a; k <= b; ++k) fx_[k].process(l, r);
            ol = l;
            or_ = r;
        };
        float l1, r1, l2, r2;
        switch (routing)
        {
            case Route12p34:                                  // 1 and 2 side by side, then 3, then 4
                chain(0, 0, L, R, l1, r1);
                chain(1, 1, L, R, l2, r2);
                L = l1 + l2 - L;
                R = r1 + r2 - R;
                chain(2, 3, L, R, L, R);
                break;
            case Route12x34:                                  // 1 then 2, beside 3 then 4
                chain(0, 1, L, R, l1, r1);
                chain(2, 3, L, R, l2, r2);
                L = l1 + l2 - L;
                R = r1 + r2 - R;
                break;
            case RouteAll:                                    // all four side by side
            {
                float sl = 0.0f, sr = 0.0f;
                for (int k = 0; k < kFx; ++k) { float a = L, b = R; fx_[k].process(a, b); sl += a - L; sr += b - R; }
                L += sl;
                R += sr;
                break;
            }
            default: chain(0, 3, L, R, L, R); break;
        }
    }

    enum
    {
        kSmTune1 = 0, kSmTune2, kSmShape1, kSmShape2, kSmWidth1, kSmWidth2, kSmMix, kSmFreq, kSmReso, kSmModDepth,
        kSmEnvDepth, kSmNoise, kSmBias, kSmLfoShape, kSmDrive, kSmTone, kSmOdLevel, kSmVolume, kSmAtt1, kSmAtt2,
        kSmRepeats, kSmDMix, kSmLfoRate, kSmModAmt, kSmooth
    };
    // (kSmMix: the oscillators' OSC MIX; kSmDMix: the delay's MIX)

    float rnd()
    {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return (float)(int32_t)rng_ * (1.0f / 2147483648.0f);
    }

    // which held notes the two oscillators play
    void assignNotes()
    {
        const bool was = gate_;
        gate_ = !held_.empty();
        if (!gate_) { if (was) gateChanged_ = true; return; }
        std::vector<int> order;
        order.reserve(held_.size());
        if (prio_ == PrioLast)
            for (size_t i = held_.size(); i-- > 0;) order.push_back(held_[i].note);
        else
        {
            for (const Held& h : held_) order.push_back(h.note);
            if (prio_ == PrioLow) std::sort(order.begin(), order.end());
            else std::sort(order.begin(), order.end(), [](int a, int b) { return a > b; });
        }
        oscNote_[0] = order[0];
        oscNote_[1] = (para_ && order.size() > 1) ? order[1] : order[0];
        if (!was) gateChanged_ = true;
    }

    void prepareBlock(const Settings& s, const Transport& t)
    {
        if (prio_ != s.priority || para_ != s.para) { prio_ = s.priority; para_ = s.para; assignNotes(); }
        patched_ = 0;
        for (int c = 0; c < kCables; ++c)
            if (s.cableSrc[c] > 0 && s.cableSrc[c] <= kNumOut && s.cableDst[c] > 0 && s.cableDst[c] <= kNumIn)
                patched_ |= 1u << (s.cableDst[c] - 1);
        // the knobs glide to their targets (no zipper noise)
        auto tune = [&](int k) {
            if (s.range[k] == RWide) return s.tune[k] * 10.0f;
            float st = s.tune[k] * 12.0f;
            if (s.tuneSnap) st = std::round(st);
            return st / 12.0f;
        };
        tgt_[kSmTune1] = tune(0); tgt_[kSmTune2] = tune(1);
        tgt_[kSmShape1] = s.shape[0]; tgt_[kSmShape2] = s.shape[1];
        tgt_[kSmWidth1] = s.width[0]; tgt_[kSmWidth2] = s.width[1];
        tgt_[kSmMix] = s.oscMix;
        tgt_[kSmFreq] = std::log2(cutoffHz(s.freq)); tgt_[kSmReso] = s.reso;
        tgt_[kSmModDepth] = s.modDepth; tgt_[kSmEnvDepth] = s.envDepth;
        tgt_[kSmNoise] = s.noise; tgt_[kSmBias] = s.vcaBias; tgt_[kSmLfoShape] = s.lfoShape;
        tgt_[kSmDrive] = s.drive; tgt_[kSmTone] = s.tone; tgt_[kSmOdLevel] = s.odLevel; tgt_[kSmVolume] = s.volume;
        tgt_[kSmAtt1] = s.att1; tgt_[kSmAtt2] = s.att2; tgt_[kSmRepeats] = s.dRepeats; tgt_[kSmDMix] = s.dMix;
        // the LFO's rate in octaves (free) or the tempo's division
        float lfoOct;
        if (s.lfoSync)
            lfoOct = (float)std::log2(t.bpm / 60.0 / (4.0 * kLfoDivBars[zoneOf(s.lfoRate, kLfoDivs)]));
        else
            lfoOct = std::log2(lfoHz(s.lfoRate));
        tgt_[kSmLfoRate] = lfoOct;
        float modSrc = 0.0f;
        if (s.vcfModSrc == MsVel) modSrc = vel_;
        else if (s.vcfModSrc == MsWheel) modSrc = wheel_;
        else if (s.vcfModSrc == MsAft) modSrc = aft_;
        tgt_[kSmModAmt] = modSrc * s.vcfModAmt;
        if (!smoothed_) { for (int k = 0; k < kSmooth; ++k) sm_[k] = tgt_[k]; smoothed_ = true; bbd_.snapTime(delaySec(s.dTime)); }
        smCoef_ = 1.0f - std::exp(-1.0f / (0.005f * fs_));
        driftCoef_ = 1.0f - std::exp(-2.0f * kPi * 0.3f / fs_);
        lfoSmCoef_ = s.lfoSync ? 1.0f : smCoef_;
        dcR_ = std::exp(-2.0f * kPi * 6.0f / sr_);
        // the envelopes' coefficients (the attack reaches the top in its time, decay and release fall 40 dB in theirs)
        for (int e = 0; e < 2; ++e)
        {
            ca_[e] = 1.0f - std::exp(-1.4663f / std::max(1.0f, attackTime(s.env[e][0]) * fs_));
            cd_[e] = 1.0f - std::exp(-4.6f / std::max(1.0f, decayTime(s.env[e][1]) * fs_));
            sus_[e] = clamp01(s.env[e][2]);
            cr_[e] = 1.0f - std::exp(-4.6f / std::max(1.0f, decayTime(s.env[e][3]) * fs_));
        }
        const float pt = portaTime(s.porta);
        portaCoef_ = pt <= 0.0f ? 1.0f : 1.0f - std::exp(-1.0f / (pt * 0.3f * fs_));
        const float gt = glideTime(s.shGlide);
        shGlideCoef_ = gt <= 0.0f ? 1.0f : 1.0f - std::exp(-1.0f / (gt * 0.3f * fs_));
        const float st = slewTime(s.slew);
        slewStep_ = st <= 0.0f ? 1e9f : 5.0f / (st * fs_);
        shInc_ = shHz(s.shRate) / fs_;
        // the LFO in step with the MPC's bars while it plays (its key sync is then the song's)
        lfoLocked_ = false;
        if (s.lfoSync && t.playing && t.ppqValid)
        {
            const double bars = kLfoDivBars[zoneOf(s.lfoRate, kLfoDivs)];
            double ph = t.ppq / (4.0 * bars);
            ph -= std::floor(ph);
            double diff = ph - lfo_.p;
            diff -= std::round(diff);
            if (std::fabs(diff) > 0.002) lfo_.jump(ph, 0.0f, (float)(std::exp2(sm_[kSmLfoRate]) / fs_));
            lfoLocked_ = true;
            lfoDone_ = false;
        }
        (void)t;
    }

    // the cables' voltages into the inputs (from the outputs of the sample before)
    void patch(const Settings& s)
    {
        std::fill(std::begin(in_), std::end(in_), 0.0f);
        if (!patched_) return;
        for (int c = 0; c < kCables; ++c)
        {
            const int a = s.cableSrc[c], b = s.cableDst[c];
            if (a > 0 && a <= kNumOut && b > 0 && b <= kNumIn) in_[b - 1] += out_[a - 1] * cableGain(s.cableAmt[c]);
        }
    }
    bool has(int jack) const { return (patched_ >> jack) & 1u; }
    // a gate input: high over 2.5 V, low again under 1 V
    static bool edge(float v, bool& high)
    {
        if (!high && v > 2.5f) { high = true; return true; }
        if (high && v < 1.0f) high = false;
        return false;
    }

    float voice(const Settings& s, const Transport& t, double ppq)
    {
        (void)t; (void)ppq;
        for (int k = 0; k < kSmooth; ++k) sm_[k] += (tgt_[k] - sm_[k]) * (k == kSmLfoRate ? lfoSmCoef_ : smCoef_);
        patch(s);

        // ---- the notes: the gate, the envelopes' triggers, the LFO's key sync
        bool trig = false;
        if (newNote_)
        {
            newNote_ = false;
            trig = true;
            if (s.lfoKeySync && !lfoLocked_)
            {
                lfo_.jump(0.0, 0.0f, (float)(std::exp2(sm_[kSmLfoRate]) / fs_));
                lfoDone_ = false;
            }
        }
        const bool gateEdge = gateChanged_;
        gateChanged_ = false;
        for (int e = 0; e < 2; ++e)
        {
            const int jack = e == 0 ? IEGate1 : IEGate2;
            if (has(jack))
            {
                const bool rose = edge(in_[jack], gateHigh_[e]);
                if (rose) env_[e].gate(true, true);
                else if (!gateHigh_[e] && (env_[e].stage == Adsr::Attack || env_[e].stage == Adsr::Decay)) env_[e].gate(false, false);
            }
            else if (gateEdge || trig)
            {
                if (gate_) env_[e].gate(true, trig && s.retrig);
                else env_[e].gate(false, false);
            }
        }
        const float e1 = env_[0].tick(ca_[0], cd_[0], sus_[0], cr_[0]);
        const float e2 = env_[1].tick(ca_[1], cd_[1], sus_[1], cr_[1]);
        out_[OEnv1] = 5.0f * e1;
        out_[OEnv2] = 5.0f * e2;
        out_[OMidiGate] = gate_ ? 5.0f : 0.0f;

        // ---- the LFO
        if (has(ILfoTrig) && edge(in_[ILfoTrig], lfoTrigHigh_))
        {
            lfo_.jump(0.0, 0.0f, (float)(std::exp2(sm_[kSmLfoRate]) / fs_));
            lfoDone_ = false;
        }
        {
            float wv[5];
            MorphOsc::weights(sm_[kSmLfoShape] + (has(ILfoShape) ? in_[ILfoShape] * 0.2f : 0.0f), s.shapeSwitch[2], wv);
            float oct = sm_[kSmLfoRate];
            if (has(ILfoRate)) oct += in_[ILfoRate];
            const float dt = std::min(0.45f, std::exp2(std::max(-20.0f, std::min(15.0f, oct))) / fs_);
            lfo_.setWave(wv, 0.5f, dt);
            // one shot: a key-synced LFO stops at the end of its first cycle (it holds its last value)
            if (!lfoDone_ && s.lfoOneShot && s.lfoKeySync && !lfoLocked_ && lfo_.p + dt >= 1.0) lfoDone_ = true;
            float v;
            if (lfoDone_) v = lfo_.hold();
            else
            {
                bool wrapped = false;
                float ago = 0.0f;
                v = lfo_.tick(dt, wrapped, ago);
            }
            out_[OLfo] = 5.0f * v;
            out_[OLfoUni] = 2.5f * (v + 1.0f);
        }

        // ---- noise, sample & hold, slew, the utilities
        const float nz = rnd();
        out_[ONoise] = 5.0f * nz;
        {
            bool clk;
            if (has(IShClock)) clk = edge(in_[IShClock], shClkHigh_);
            else
            {
                shPhase_ += shInc_;
                clk = shPhase_ >= 1.0;
                if (clk) shPhase_ -= std::floor(shPhase_);
            }
            if (clk)
            {
                shHeld_ = has(IShIn) ? in_[IShIn] : 5.0f * nz;
                shBlink_ = (int)(0.04f * sr_);
            }
            shOut_ += (shHeld_ - shOut_) * shGlideCoef_;
            out_[OSh] = shOut_;
        }
        {
            const float x = in_[ISlewIn];
            slewOut_ += std::max(-slewStep_, std::min(slewStep_, x - slewOut_));
            out_[OSlew] = slewOut_;
        }
        out_[OInvert] = -in_[IInvert];
        out_[OMult1] = out_[OMult2] = in_[IMult];
        out_[OSum1] = in_[ISum1A] + in_[ISum1B];
        out_[OSum2] = in_[ISum2A] + in_[ISum2B];
        {
            const float src = has(IAtt1In) ? in_[IAtt1In] : 5.0f;                // nothing in: +5 V (an offset)
            const float cv = has(IAtt1Cv) ? clamp01(in_[IAtt1Cv] * 0.2f) : 1.0f;
            out_[OAtt1] = src * sm_[kSmAtt1] * cv;
            out_[OAtt2] = (has(IAtt2In) ? in_[IAtt2In] : out_[OLfo]) * sm_[kSmAtt2];
        }

        // ---- the oscillators' pitches (portamento glides each one)
        for (int k = 0; k < 2; ++k)
        {
            const float target = (float)oscNote_[k];
            if (!pitchInit_) pitch_[k] = target;
            pitch_[k] += (target - pitch_[k]) * portaCoef_;
        }
        pitchInit_ = true;
        const float bendSt = bend_ * (float)s.bendRange;
        out_[OAssign] = assignOut(s);
        // drift: each oscillator wanders slowly (noise through two low-passes at 0.3 Hz), about a cent
        for (int d = 0; d < 2; ++d)
        {
            driftV_[d] += (0.6f * rnd() - driftV_[d]) * driftCoef_;
            drift_[d] += (driftV_[d] - drift_[d]) * driftCoef_;
        }
        static const float kRangeOct[4] = {-2.0f, -1.0f, 0.0f, 0.0f};
        float dt[2];
        for (int k = 0; k < 2; ++k)
        {
            float oct = (pitch_[k] + bendSt - 69.0f) / 12.0f + kRangeOct[s.range[k]] + sm_[k == 0 ? kSmTune1 : kSmTune2] + drift_[k];
            oct += in_[k == 0 ? IOsc1 : IOsc2] + in_[IOsc12];
            dt[k] = std::min(0.45f, 440.0f * std::exp2(std::max(-14.0f, std::min(7.0f, oct))) / fs_);
            float wv[5];
            const float shp = sm_[k == 0 ? kSmShape1 : kSmShape2] + in_[k == 0 ? IShape1 : IShape2] * 0.2f;
            MorphOsc::weights(shp, s.shapeSwitch[k], wv);
            // the pulse width: WIDTH and the PW input (ATT 2 when nothing is plugged in)
            const int pwJack = k == 0 ? IPw1 : IPw2;
            const float pwCv = has(pwJack) ? in_[pwJack] : out_[OAtt2];
            osc_[k].setWave(wv, duty(sm_[k == 0 ? kSmWidth1 : kSmWidth2] + pwCv * 0.2f), dt[k]);
        }
        bool wrapped = false;
        float ago = 0.0f;
        const float o1 = osc_[0].tick(dt[0], wrapped, ago);
        const float o2 = osc_[1].tickSynced(dt[1], s.sync && wrapped, ago);
        const float m = clamp01(sm_[kSmMix]);
        const float mix = o1 * std::sqrt(1.0f - m) + o2 * std::sqrt(m);
        out_[OOsc1] = 5.0f * o1;
        out_[OOsc2] = 5.0f * o2;
        out_[OOscMix] = 5.0f * mix;

        // ---- the filter
        const float nl = sm_[kSmNoise];
        const float vin = has(IVcf) ? in_[IVcf] * 0.2f : mix + 0.9f * nl * nl * nz;
        float fOct = sm_[kSmFreq];
        if (s.keyTrk) fOct += (pitch_[0] + bendSt - 60.0f) / 12.0f;
        const float ed = sm_[kSmEnvDepth];
        fOct += 7.5f * ed * std::fabs(ed) * e2;
        const float fm = has(IFreqMod) ? in_[IFreqMod] : out_[OLfo];
        const float md = sm_[kSmModDepth];
        fOct += 0.9f * md * std::fabs(md) * fm;
        fOct += 4.0f * sm_[kSmModAmt];
        const float fc = std::min(0.45f * fs_, std::exp2(std::max(3.0f, std::min(15.5f, fOct))));
        const float g = std::tan(kPi * std::min(0.49f, fc / fs_));
        const float res = clamp01(sm_[kSmReso] + (has(IRes) ? in_[IRes] * 0.2f : 0.0f));
        const float r8 = res * res * res * res * res * res * res * res;
        const float kq = 1.7f - 1.76f * std::pow(res, 0.75f) - 0.15f * r8;  // self-oscillates over about 92 %
        float lp, bp, hp;
        svf_.tick(knee(vin, 1.4f, 2.6f) + 1e-7f * nz, g, kq, 0.6f * r8, lp, bp, hp);
        // the level falls a little as the resonance rises (as the hardware's does)
        const float comp = 1.0f - 0.25f * res;
        float v1, v2;
        switch (s.vcfMode)
        {
            case ModeHP: v1 = hp; v2 = lp; break;
            case ModeBP: v1 = bp * (0.6f + 0.4f * std::max(0.0f, kq)); v2 = lp; break;
            default: v1 = lp; v2 = hp; break;
        }
        v1 *= comp;
        v2 *= comp;
        out_[OVcf1] = 5.0f * v1;
        out_[OVcf2] = 5.0f * v2;

        // ---- the overdrive: DRIVE into an asymmetric tanh (anti-aliased), the tilt TONE, LEVEL
        {
            const float x = has(IOd) ? in_[IOd] * 0.2f : v1;
            // (DRIVE at 0 is all but clean: a gain of 0.25 into the curve, back up after it; at the top a gain of
            // 30, the peaks held at the same height, so the sound grows denser rather than louder)
            const float dr = sm_[kSmDrive];
            const float gd = 0.05f + 30.0f * dr * dr;
            const float bias = 0.15f * dr;
            float y = (od_.tick(gd * x + bias) - std::tanh(bias)) / std::tanh(gd);
            tiltLp_ += (y - tiltLp_) * tiltCoef();
            const float tn = sm_[kSmTone];
            y = tiltLp_ * (1.6f - 1.2f * tn) + (y - tiltLp_) * (0.4f + 1.2f * tn);
            y *= 2.0f * sm_[kSmOdLevel];
            out_[OOverdrive] = 5.0f * y;
        }

        // ---- the VCA: ENV 1 (or the VCA CV input), VCA BIAS, velocity
        float vca;
        {
            const float x = has(IVcaIn) ? in_[IVcaIn] * 0.2f : out_[OOverdrive] * 0.2f;
            const float cv = has(IVcaCv) ? in_[IVcaCv] : out_[OEnv1];
            const float velG = 1.0f - s.vcaVel * (1.0f - vel_);
            const float gain = std::max(0.0f, std::min(1.5f, cv * 0.2f * velG + sm_[kSmBias]));
            vca = x * gain;
            out_[OVca] = 5.0f * vca;
        }
        out_[OOutput] = 5.0f * lastOut_;
        delayCv_ = in_[IDelayTime];
        return has(IDelayIn) ? in_[IDelayIn] * 0.2f : vca;
    }

    float tiltCoef() const { return 1.0f - std::exp(-2.0f * kPi * 700.0f / fs_); }

    float assignOut(const Settings& s) const
    {
        switch (s.assign)
        {
            case AsOsc1: return (pitch_[0] - 60.0f) / 12.0f;
            case AsOsc2: return (pitch_[1] - 60.0f) / 12.0f;
            case AsVel: return 5.0f * vel_;
            case AsAft: return 5.0f * aft_;
            default: return 5.0f * wheel_;
        }
    }

    float sr_ = 44100.0f, fs_ = 88200.0f;
    MorphOsc osc_[2], lfo_;
    Svf svf_;
    TanhAdaa od_;
    Adsr env_[2];
    HalfBand dec_;
    Bbd bbd_;
    isofx::FxSlot fx_[kFx];
    std::vector<Held> held_;
    int oscNote_[2] = {60, 60};
    float pitch_[2] = {60, 60};
    bool pitchInit_ = false;
    bool gate_ = false, gateChanged_ = false, newNote_ = false, sustain_ = false, para_ = false;
    int prio_ = PrioLast;
    float vel_ = 0.8f, bend_ = 0, wheel_ = 0, aft_ = 0;
    float out_[kNumOut] = {}, in_[kNumIn] = {};
    uint32_t patched_ = 0;
    bool gateHigh_[2] = {false, false}, shClkHigh_ = false, lfoTrigHigh_ = false, lfoDone_ = false, lfoLocked_ = false;
    float shHeld_ = 0, shOut_ = 0, slewOut_ = 0, tiltLp_ = 0;
    double shPhase_ = 0;
    float shInc_ = 0, shGlideCoef_ = 1, slewStep_ = 1e9f, portaCoef_ = 1;
    int shBlink_ = 0;
    float ca_[2] = {}, cd_[2] = {}, sus_[2] = {}, cr_[2] = {};
    float tgt_[kSmooth] = {}, sm_[kSmooth] = {}, smCoef_ = 0.01f, lfoSmCoef_ = 0.01f;
    bool smoothed_ = false;
    float drift_[2] = {0, 0}, driftV_[2] = {0, 0}, driftCoef_ = 2e-5f;
    float delayCv_ = 0, lastOut_ = 0;
    float dcX_ = 0, dcY_ = 0, dcR_ = 0.999f;
    uint32_t rng_ = 0x2468ace1u;
};

}  // namespace isotope
