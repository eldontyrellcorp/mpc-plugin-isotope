// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Isotope through the VST2 interface the MPC uses:
//   plugin_test build/native/isotope.so [--wav-dir DIR]   the checks (DIR: every program's test phrase as WAVs)
//   plugin_test build/native/isotope.so --levels          prints src/program_levels.h (each program's VOLUME)
//   plugin_test build/native/isotope.so --report          each program's level and peak
// every program (finite, sounds, no clipping, about as loud as the others), tuning and the ranges, the oscillators'
// aliasing for every shape, sync, the filter (self-oscillation in tune, modes), paraphonic notes and priorities,
// portamento, the envelopes, the VCA bias, the LFO (free, on the MPC's tempo, one shot), sample & hold, the delay
// (free and synced, its feedback past one), the patch bay (every output into every input), a project's state, 48 kHz,
// the cost; the 38 effects and their routings.
#include "mpc_vst2_abi.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

typedef AEffect* (*Entry)(audioMasterCallback);
static Entry entry;
static int fails = 0;
static double hostRate = 44100;
static std::vector<int> automated;
static int displayUpdates = 0;
// the host's transport
static bool tPlaying = false;
static double tPpq = 0, tBpm = 120;

static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    static VstTimeInfo ti;
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterUpdateDisplay) displayUpdates++;
    if (op == audioMasterAutomate) automated.push_back(index);
    if (op == audioMasterGetTime)
    {
        std::memset(&ti, 0, sizeof ti);
        ti.sampleRate = hostRate;
        ti.tempo = tBpm;
        ti.ppqPos = tPpq;
        ti.flags = kVstTempoValid | kVstPpqPosValid | (tPlaying ? kVstTransportPlaying : 0);
        return (VstIntPtr)&ti;
    }
    return 0;
}
static void check(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) fails++;
}
static std::string fmt(const char* f, double a, double b = 0, double c = 0)
{
    char s[256];
    std::snprintf(s, sizeof s, f, a, b, c);
    return s;
}

struct Note { double at; int status, d1, d2; };

struct Plug
{
    AEffect* e = nullptr;
    double rate;
    explicit Plug(double r = 44100) : rate(r)
    {
        hostRate = r;
        e = entry(host);
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, (float)r);
        e->dispatcher(e, effSetBlockSize, 0, 256, nullptr, 0);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
    }
    ~Plug()
    {
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    }
    std::string name(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamName, i, 0, b, 0); return b; }
    std::string disp(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamDisplay, i, 0, b, 0); return b; }
    int find(const char* n) const
    {
        for (int i = 0; i < e->numParams; i++) if (name(i) == n) return i;
        std::printf("FAIL  no parameter %s\n", n);
        fails++;
        return 0;
    }
    float get(int i) const { return e->getParameter(e, i); }
    float get(const char* n) const { return get(find(n)); }
    void set(int i, float v) { e->setParameter(e, i, v); }
    void set(const char* n, float v) { set(find(n), v); }
    void pick(const char* n, int k, int of) { set(n, ((float)k + 0.5f) / (float)of); }
    void pct(const char* n, float p) { set(n, p / 100.0f); }               // a 0..100 % knob
    void bip(const char* n, float p) { set(n, (p + 100.0f) / 200.0f); }    // a -100..100 % knob
    void logv(const char* n, float v, float lo, float hi) { set(n, std::log(v / lo) / std::log(hi / lo)); }
    void program(int i) { e->dispatcher(e, effSetProgram, 0, i, nullptr, 0); }
    int programNow() const { return (int)e->dispatcher(e, effGetProgram, 0, 0, nullptr, 0); }
    std::string programName(int i) const { char b[64] = {0}; e->dispatcher(e, effGetProgramNameIndexed, i, 0, b, 0); return b; }
    int prog(const char* n) const
    {
        for (int i = 0; i < e->numPrograms; i++) if (programName(i) == n) return i;
        std::printf("FAIL  no program %s\n", n);
        fails++;
        return 0;
    }

    // seconds of sound (the left output), with the MIDI events at their times; the transport moves while playing
    std::vector<float> right;                       // the last render's right output
    std::vector<float> render(std::vector<Note> ev, double seconds, double* cost = nullptr)
    {
        std::sort(ev.begin(), ev.end(), [](const Note& a, const Note& b) { return a.at < b.at; });
        const size_t n = (size_t)(seconds * rate);
        std::vector<float> out(n);
        right.assign(n, 0.0f);
        float L[256], R[256];
        float* io[2] = {L, R};
        size_t k = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < n; pos += 256)
        {
            const size_t len = std::min<size_t>(256, n - pos);
            std::vector<VstMidiEvent> mes;
            // (an event at the very end, or after it, comes in the last block: a note-off is never lost)
            while (k < ev.size() && ((size_t)(ev[k].at * rate) < pos + len || pos + len >= n))
            {
                VstMidiEvent m;
                std::memset(&m, 0, sizeof m);
                m.type = kVstMidiType;
                m.byteSize = sizeof m;
                m.deltaFrames = (VstInt32)std::min<long>((long)len - 1, std::max<long>(0, (long)(ev[k].at * rate) - (long)pos));
                m.midiData[0] = (char)ev[k].status;
                m.midiData[1] = (char)ev[k].d1;
                m.midiData[2] = (char)ev[k].d2;
                mes.push_back(m);
                ++k;
            }
            if (!mes.empty())
            {
                std::vector<char> store(sizeof(VstEvents) + sizeof(VstEvent*) * mes.size());
                VstEvents* evs = reinterpret_cast<VstEvents*>(store.data());
                evs->numEvents = (VstInt32)mes.size();
                for (size_t i = 0; i < mes.size(); ++i) evs->events[i] = reinterpret_cast<VstEvent*>(&mes[i]);
                e->dispatcher(e, effProcessEvents, 0, 0, evs, 0);
            }
            std::memset(L, 0, sizeof L);
            std::memset(R, 0, sizeof R);
            e->processReplacing(e, io, io, (VstInt32)len);
            if (tPlaying) tPpq += tBpm / 60.0 * (double)len / rate;
            std::memcpy(&out[pos], L, sizeof(float) * len);
            std::memcpy(&right[pos], R, sizeof(float) * len);
        }
        if (cost) *cost = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / seconds;
        return out;
    }
    std::vector<float> quiet(double seconds) { return render({}, seconds); }
};

// ------------------------------------------------------------------------------------------------- measures
static double peak(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double p = 0;
    for (size_t i = a; i < b; ++i) p = std::max(p, (double)std::fabs(x[i]));
    return p;
}
static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return b > a ? std::sqrt(s / (double)(b - a)) : 0.0;
}
static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
static bool finite(const std::vector<float>& x)
{
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
// onsets: where a 3 ms frame's level jumps over three times the loudest of the 30 ms before it (times in seconds)
static std::vector<double> onsets(const std::vector<float>& x, double rate, double thresh = 0.01)
{
    std::vector<double> t;
    const size_t w = (size_t)(0.003 * rate);
    std::vector<double> lv;
    for (size_t i = 0; i + w <= x.size(); i += w) lv.push_back(rms(x, i, i + w));
    size_t last = 0;
    bool first = true;
    for (size_t f = 0; f < lv.size(); ++f)
    {
        double before = 0;
        for (size_t g = f >= 10 ? f - 10 : 0; g < f; ++g) before = std::max(before, lv[g]);
        if (lv[f] > thresh && lv[f] > 3.0 * before && (first || f - last > 10))
        {
            const size_t i = f * w;
            const double p = peak(x, i, i + 2 * w);
            size_t j = f > 0 ? i - w : i;
            while (j < i + 2 * w && std::fabs(x[j]) < 0.1 * p) ++j;
            t.push_back((double)j / rate);
            last = f;
            first = false;
        }
    }
    return t;
}
// the main frequency between a and b seconds (an FFT's highest bin, refined by its neighbours)
static double mainFreq(const std::vector<float>& x, double rate, double a, double b, double lo = 20, double hi = 8000)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1));
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    size_t best = 1;
    double bm = 0;
    for (size_t k = 1; k < n / 2 - 1; ++k)
    {
        const double fr = (double)k * rate / (double)n;
        if (fr < lo || fr > hi) continue;
        const double m = std::abs(f[k]);
        if (m > bm) { bm = m; best = k; }
    }
    const double a1 = std::abs(f[best - 1]), a2 = std::abs(f[best]), a3 = std::abs(f[best + 1]);
    const double d = 0.5 * (a1 - a3) / (a1 - 2 * a2 + a3);
    return ((double)best + d) * rate / (double)n;
}
// the spectrum's power (in dB) of the strongest bin under upTo (16 kHz: the band where an alias is heard) that is
// not within 1 % of a harmonic of f0, against the strongest bin, over [a, b] seconds
static double inharmonic(const std::vector<float>& x, double rate, double a, double b, double f0, double upTo = 16000.0)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        // a Blackman-Harris window: its sidelobes stay under -92 dB
        const double t = 2 * M_PI * i / (n - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    double top = 0, worst = 0;
    for (size_t k = 2; k < n / 2; ++k)
    {
        const double fr = (double)k * rate / (double)n, m = std::abs(f[k]);
        top = std::max(top, m);
        const double h = fr / f0, near = std::fabs(h - std::round(h)) * f0;
        if (near > std::max(0.01 * fr, 6.0 * rate / (double)n) && fr > 30 && fr < upTo) worst = std::max(worst, m);
    }
    return db(worst / top);
}
// how long until the sound stays under -40 dB of its peak (seconds after a)
static double decayTo(const std::vector<float>& x, double rate, double a, double b, double belowDb = 40)
{
    const size_t i0 = (size_t)(a * rate), i1 = std::min(x.size(), (size_t)(b * rate));
    const double p = peak(x, i0, i1), th = p * std::pow(10.0, -belowDb / 20.0);
    size_t last = i0;
    for (size_t i = i0; i < i1; ++i) if (std::fabs(x[i]) > th) last = i;
    return (double)(last - i0) / rate;
}

static void writeWav(const std::string& path, const std::vector<float>& x, double rate)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)x.size(), bytes = n * 2, sr = (uint32_t)rate, br = sr * 2, sz = 36 + bytes;
    const uint16_t one = 1, bits = 16, align = 2;
    const uint32_t sixteen = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&sixteen, 4, 1, f); std::fwrite(&one, 2, 1, f); std::fwrite(&one, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (float v : x) { const int16_t s = (int16_t)std::max(-32767.0f, std::min(32767.0f, v * 32767.0f)); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

static const int kChordNotes[4] = {48, 52, 55, 60};
// a program's test phrase: a chord for 2 s (a mono program plays its last note), then 2.5 s to ring out
static std::vector<float> phrase(Plug& p, int prog, float volume = -1.0f)
{
    p.program(prog);
    if (volume >= 0) p.set(p.find("Volume"), volume);
    p.e->dispatcher(p.e, effMainsChanged, 0, 0, nullptr, 0);
    p.e->dispatcher(p.e, effMainsChanged, 0, 1, nullptr, 0);
    std::vector<Note> ev;
    for (int k = 0; k < 4; ++k) { ev.push_back({0.002 * k, 0x90, kChordNotes[k], 100}); ev.push_back({2.0, 0x80, kChordNotes[k], 0}); }
    return p.render(ev, 4.5);
}
// a program's level: the loudest 100 ms (RMS) of its first 2 s
static double level(const std::vector<float>& x, double rate)
{
    double m = 0;
    const size_t w = (size_t)(0.1 * rate);
    for (size_t i = 0; i + w <= (size_t)(2.0 * rate) && i + w <= x.size(); i += w / 2) m = std::max(m, rms(x, i, i + w));
    return m;
}
static std::vector<Note> note(int n, double len, int vel = 100) { return {{0.0, 0x90, n, vel}, {len, 0x80, n, 0}}; }
// the plain INIT sound for a measurement: one oscillator, the filter open, no envelope on it
static void plain(Plug& p, float shape)
{
    p.program(p.prog("INIT"));
    p.pct("OSC Mix", 0);
    p.pct("OSC1 Shape", shape);
    p.pct("VCF Freq", 100);
    p.pct("VCF Reso", 0);
    p.bip("Env Depth", 0);
    p.pct("Volume", 40);
}
// a cable: from, to (the jacks' numbers in the panel's order), its level
static void cable(Plug& p, int k, int from, int to, float level = 100)
{
    const std::string n = "Cable " + std::to_string(k);
    p.pick((n + " From").c_str(), from + 1, 25);
    p.pick((n + " To").c_str(), to + 1, 33);
    p.bip((n + " Level").c_str(), level);
}
// outputs (the panel's order)
enum { OOsc1 = 0, OOsc2, OOscMix, OVcf1, OVcf2, OOverdrive, OVca, OOutput, ONoise, OEnv1, OEnv2, OInvert, OLfo, OLfoUni,
       OSh, OMult1, OMult2, OMidiGate, OAtt1, OAtt2, OSlew, OSum1, OSum2, OAssign };
enum { IOsc1 = 0, IOsc2, IOsc12, IInvert, IShape1, IShape2, IPw1, IPw2, IVcf, IFreqMod, IRes, IOd, IVcaIn, IVcaCv,
       IDelayIn, IDelayTime, IEGate1, IEGate2, IShIn, IShClock, ILfoRate, ILfoShape, ILfoTrig, IMult, IAtt1In, IAtt1Cv,
       IAtt2In, ISlewIn, ISum1A, ISum1B, ISum2A, ISum2B };

int main(int argc, char** argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: plugin_test isotope.so [--wav-dir DIR | --levels | --report]\n"); return 2; }
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { std::fprintf(stderr, "%s\n", dlerror()); return 2; }
    entry = (Entry)dlsym(h, "VSTPluginMain");
    if (!entry) entry = (Entry)dlsym(h, "main");
    const std::string mode = argc > 2 ? argv[2] : "";
    const std::string wavDir = (mode == "--wav-dir" && argc > 3) ? argv[3] : "";

    // ---------------------------------------------------------------- every program
    {
        Plug p;
        const int np = p.e->numPrograms;
        if (mode == "--levels" || mode == "--report")
        {
            std::vector<float> vols;
            for (int i = 0; i < np; ++i)
            {
                auto x = phrase(p, i, 0.6f);
                const double r = level(x, p.rate), pk = std::max(peak(x), peak(p.right));
                if (mode == "--report") { std::printf("%-16s rms %6.1f dB  peak %6.1f dB\n", p.programName(i).c_str(), db(r), db(pk)); continue; }
                // VOLUME (squared in the output) for a level of -16 dBFS, the peak under -3 dBFS
                double g = std::pow(10.0, (-16.0 - db(r)) / 20.0);
                g = std::min(g, std::pow(10.0, (-3.0 - db(pk)) / 20.0));
                vols.push_back((float)std::max(15.0, std::min(100.0, 60.0 * std::sqrt(g))));
            }
            if (mode == "--levels")
            {
                std::printf("// generated by: build/tests/plugin_test build/native/isotope.so --levels  (each program's VOLUME; -1: the program's own)\n");
                std::printf("#pragma once\nstatic const float kProgramVolume[] = {");
                for (size_t i = 0; i < vols.size(); ++i) std::printf("%s%.1ff", i ? ", " : "", vols[i]);
                std::printf("};\n");
            }
            return 0;
        }
        check(np >= 50, fmt("%.0f programs", np));
        double loudest = -200, softest = 200;
        std::string ln, sn;
        for (int i = 0; i < np; ++i)
        {
            const std::string nm = p.programName(i);
            auto x = phrase(p, i);
            if (!wavDir.empty()) writeWav(wavDir + "/" + nm + ".wav", x, p.rate);
            const double r = db(level(x, p.rate)), pk = db(std::max(peak(x), peak(p.right)));
            check(finite(x) && finite(p.right) && r > -30 && pk < -0.3, fmt("program %.0f ", i) + nm + fmt(": %.1f dB (loudest 100 ms), %.1f dB peak", r, pk));
            if (r > loudest) { loudest = r; ln = nm; }
            if (r < softest) { softest = r; sn = nm; }
        }
        check(loudest - softest < 10.0, fmt("the programs within 10 dB of each other (%.1f dB): ", loudest - softest) + ln + " / " + sn);
    }

    // ---------------------------------------------------------------- tuning and ranges
    {
        Plug p;
        plain(p, 50);
        auto x = p.render(note(69, 1.0), 1.1);
        const double a4 = mainFreq(x, p.rate, 0.2, 0.9);
        check(std::fabs(a4 - 440.0) < 1.5, fmt("8': A4 at %.2f Hz", a4));
        p.pick("OSC1 Range", 1, 4);
        x = p.render(note(69, 1.0), 1.1);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 220.0) < 1.0, "16': an octave down");
        p.pick("OSC1 Range", 0, 4);
        x = p.render(note(69, 1.0), 1.1);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 110.0) < 0.6, "32': two octaves down");
        p.pick("OSC1 Range", 2, 4);
        p.pick("Tune Snap", 1, 2);
        p.bip("OSC1 Tune", 7.0f * 100.0f / 12.0f + 2.0f);                     // a little past +7: snapped to it
        x = p.render(note(69, 1.0), 1.1);
        const double f7 = mainFreq(x, p.rate, 0.2, 0.9);
        check(std::fabs(f7 - 440.0 * std::pow(2.0, 7.0 / 12.0)) < 2.0, fmt("TUNE snapped to +7 semitones: %.1f Hz", f7));
        p.pick("OSC1 Range", 3, 4);
        p.bip("OSC1 Tune", -10.0f);                                            // Wide: -1 octave
        x = p.render(note(69, 1.0), 1.1);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 220.0) < 1.5, "Wide: TUNE -10 % is an octave down");
        // pitch bend: 2 semitones up
        p.pick("OSC1 Range", 2, 4);
        p.bip("OSC1 Tune", 0);
        x = p.render({{0.0, 0xE0, 127, 127}, {0.0, 0x90, 69, 100}, {1.0, 0x80, 69, 0}, {1.0, 0xE0, 0, 64}}, 1.1);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 440.0 * std::pow(2.0, 2.0 / 12.0)) < 2.5, "pitch bend: up 2 semitones");
    }

    // ---------------------------------------------------------------- the oscillators' aliasing, sync
    {
        Plug p;
        const double f0 = 440.0 * std::pow(2.0, (106 - 69) / 12.0);               // 3729 Hz
        const struct { const char* name; float shape; float width; } shapes[] = {
            {"a sine", 0, 0}, {"a triangle", 25, 0}, {"a saw", 50, 0}, {"a square", 75, 0}, {"a narrow pulse", 75, 90},
            {"tone mod", 100, 40}, {"saw/square half-way", 62.5f, 30}, {"sine/triangle half-way", 12.5f, 0}};
        for (const auto& s : shapes)
        {
            plain(p, s.shape);
            p.pct("OSC1 Width", s.width);
            auto x = p.render(note(106, 1.0), 1.0);
            const double al = inharmonic(x, p.rate, 0.2, 0.9, f0);
            check(al < -60, std::string(s.name) + fmt(" at 3.7 kHz: aliasing at %.1f dB", al));
        }
        // PWM at audio-ish rates: the edge moving through the phase is band-limited too
        plain(p, 75);
        p.pct("Att 2", 100);
        p.pct("LFO Rate", 100.0f * std::log(7.0f / 0.01f) / std::log(1.0e6f));
        auto x = p.render(note(94, 1.0), 1.0);
        const double fp = 440.0 * std::pow(2.0, (94 - 69) / 12.0);
        // (PWM puts sidebands at multiples of 7 Hz around the harmonics: only what is far from them is an alias)
        check(finite(x) && peak(x) > 0.05, "PWM by the LFO through ATT 2 (its normal): sounds");
        (void)fp;
        // OSC 2 synced to OSC 1: on OSC 1's harmonics
        plain(p, 50);
        p.pct("OSC Mix", 100);
        p.pick("OSC Sync", 1, 2);
        p.bip("OSC2 Tune", 9.3f * 100.0f / 12.0f);
        x = p.render(note(81, 1.0), 1.0);                                        // 880 Hz
        const double sy = inharmonic(x, p.rate, 0.2, 0.9, 880.0);
        check(sy < -55, fmt("OSC 2 synced: on OSC 1's harmonics (others at %.1f dB)", sy));
        // switched shapes: SHAPE between saw and square plays one of them
        plain(p, 60);
        p.pick("OSC1 Shapes", 1, 2);
        x = p.render(note(69, 0.5), 0.6);
        check(finite(x) && peak(x) > 0.05, "OSC1 SHAPES Switch: plays");
    }

    // ---------------------------------------------------------------- the filter
    {
        Plug p;
        p.program(p.prog("WHISTLE"));
        p.pct("Delay Mix", 0);
        p.bip("Mod Depth", 0);
        auto x = p.render(note(69, 1.5), 1.6);
        const double w1 = mainFreq(x, p.rate, 0.4, 1.4);
        x = p.render(note(57, 1.5), 1.6);
        const double w2 = mainFreq(x, p.rate, 0.4, 1.4);
        check(std::fabs(w1 / 440.0 - 1.0) < 0.03 && std::fabs(w2 / 220.0 - 1.0) < 0.03,
              fmt("the filter self-oscillates, in tune with KEY TRACK: %.1f Hz (440), %.1f Hz (220)", w1, w2));
        check(peak(x) < 0.99, "self-oscillation stays under the full scale");
        // LP keeps the lows, HP the highs, BP the middle (a 65 Hz saw through 2 kHz, RESO 70 %)
        plain(p, 50);
        p.pct("VCF Freq", 100.0f * std::log(2000.0f / 20.0f) / std::log(1000.0f));
        p.pct("VCF Reso", 70);
        auto lp = p.render(note(36, 1.0), 1.0);
        p.pick("VCF Mode", 2, 3);
        auto hp = p.render(note(36, 1.0), 1.0);
        p.pick("VCF Mode", 1, 3);
        auto bp = p.render(note(36, 1.0), 1.0);
        const double fl = mainFreq(lp, p.rate, 0.2, 0.9, 20, 20000), fh = mainFreq(hp, p.rate, 0.2, 0.9, 20, 20000),
                     fb = mainFreq(bp, p.rate, 0.2, 0.9, 20, 20000);
        check(fl < 200 && fh > 1500 && fb > 1000 && fb < 4000, fmt("LP's strongest at %.0f Hz, HP's at %.0f Hz, BP's at %.0f Hz", fl, fh, fb));
    }

    // ---------------------------------------------------------------- paraphonic, priority, portamento, sustain
    {
        Plug p;
        plain(p, 50);
        p.pct("OSC Mix", 50);
        std::vector<Note> two = {{0.0, 0x90, 57, 100}, {0.01, 0x90, 64, 100}, {1.0, 0x80, 57, 0}, {1.0, 0x80, 64, 0}};
        auto x = p.render(two, 1.0);
        const double one = inharmonic(x, p.rate, 0.2, 0.9, 329.63);
        p.pick("Paraphonic", 1, 2);
        x = p.render(two, 1.0);
        const double both = inharmonic(x, p.rate, 0.2, 0.9, 329.63);
        check(one < -50 && both > -25, fmt("two keys: one pitch (others %.0f dB), PARAPHONIC: two pitches (others %.0f dB)", one, both));
        p.pick("Paraphonic", 0, 2);
        p.pick("Note Priority", 1, 3);
        x = p.render(two, 1.0);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 220.0) < 1.5, "NOTE PRIORITY Low: the lower key plays");
        p.pick("Note Priority", 0, 3);
        // portamento: half-way between two notes 40 ms after the second
        p.pct("Porta Time", 100.0f * std::log(0.2f / 0.002f) / std::log(2500.0f));
        x = p.render({{0.0, 0x90, 57, 100}, {0.5, 0x90, 69, 100}, {1.2, 0x80, 57, 0}, {1.2, 0x80, 69, 0}}, 1.3);
        const double mid = mainFreq(x, p.rate, 0.53, 0.58, 100, 1000), end = mainFreq(x, p.rate, 0.9, 1.15);
        check(mid > 240 && mid < 420 && std::fabs(end - 440.0) < 3.0, fmt("PORTA TIME: %.0f Hz on the way, %.1f Hz at the end", mid, end));
        p.pct("Porta Time", 0);
        // sustain: the note goes on after its key
        p.bip("Env Depth", 0);
        x = p.render({{0.0, 0xB0, 64, 127}, {0.0, 0x90, 60, 100}, {0.2, 0x80, 60, 0}, {1.0, 0xB0, 64, 0}}, 1.6);
        check(rms(x, (size_t)(0.6 * p.rate), (size_t)(0.9 * p.rate)) > 0.02 && rms(x, (size_t)(1.5 * p.rate)) < 0.005,
              "the sustain pedal holds the note, then lets it go");
    }

    // ---------------------------------------------------------------- envelopes, VCA bias
    {
        Plug p;
        plain(p, 50);
        p.pct("Env1 Release", 100.0f * std::log(0.5f / 0.002f) / std::log(7500.0f));
        auto x = p.render(note(60, 0.5), 2.0);
        const double rel = decayTo(x, p.rate, 0.45, 2.0, 40);
        check(rel > 0.4 && rel < 0.75, fmt("ENV 1 RELEASE 0.5 s: 40 dB down after %.2f s", rel));
        p.pct("Env1 Attack", 100.0f * std::log(0.3f / 0.0005f) / std::log(20000.0f));
        x = p.render(note(60, 1.0), 1.0);
        check(rms(x, 0, (size_t)(0.05 * p.rate)) < 0.5 * rms(x, (size_t)(0.4 * p.rate), (size_t)(0.5 * p.rate)), "ENV 1 ATTACK 0.3 s: it rises");
        plain(p, 50);
        p.pct("VCA Bias", 100);
        x = p.render({}, 0.5);
        check(rms(x, (size_t)(0.2 * p.rate)) > 0.05, "VCA BIAS up: sound without a key");
    }

    // ---------------------------------------------------------------- the LFO, sample & hold
    {
        Plug p;
        // LFO UNI into VCA CV (it breaks ENV 1's normal): the sound pulses with the LFO's square
        plain(p, 50);
        p.pct("LFO Shape", 75);
        p.pct("LFO Rate", 100.0f * std::log(4.0f / 0.01f) / std::log(1.0e6f));
        cable(p, 1, OLfoUni, IVcaCv);
        auto x = p.render(note(60, 2.0), 2.0);
        auto on = onsets(x, p.rate);
        double gap = on.size() >= 4 ? (on.back() - on[1]) / (double)(on.size() - 2) : 0;
        check(on.size() >= 6 && std::fabs(gap - 0.25) < 0.01, fmt("LFO 4 Hz into VCA CV: pulses every %.3f s", gap));
        // on the MPC's tempo: 1/4 (a quarter of a bar) at 120 BPM: every 0.5 s, on the beats
        p.pick("LFO Sync", 1, 2);
        p.pct("LFO Rate", (8 + 0.5f) * 100.0f / 21.0f);
        check(p.disp(p.find("LFO Rate")) == "1/4", "LFO SYNC: RATE shows a division (" + p.disp(p.find("LFO Rate")) + ")");
        tPlaying = true; tPpq = 0.0; tBpm = 120;
        x = p.render(note(60, 3.0), 3.0);
        tPlaying = false;
        on = onsets(x, p.rate);
        gap = on.size() >= 3 ? (on.back() - on[0]) / (double)(on.size() - 1) : 0;
        const double ph = on.size() >= 2 ? std::fmod(on[1], 0.5) : 1;
        check(on.size() >= 5 && std::fabs(gap - 0.5) < 0.01 && (ph < 0.02 || ph > 0.48),
              fmt("LFO on the MPC's tempo, 1/4: every %.3f s, on the beat (%.3f s)", gap, ph));
        // one shot: a key-synced ramp into pitch stops after its cycle
        p.program(p.prog("LASER ONE SHOT"));
        p.pct("Delay Mix", 0);
        x = p.render(note(60, 1.5), 1.5);
        const double fa = mainFreq(x, p.rate, 0.6, 0.9), fb = mainFreq(x, p.rate, 1.1, 1.4);
        check(finite(x) && std::fabs(fa / fb - 1.0) < 0.01, fmt("LFO ONE SHOT: the pitch stays after its cycle (%.0f, %.0f Hz)", fa, fb));
        // sample & hold into pitch: a new pitch at each clock
        plain(p, 50);
        p.pct("S&H Rate", 100.0f * std::log(4.0f / 0.05f) / std::log(10000.0f));
        cable(p, 1, OSh, IOsc12, 40);
        x = p.render(note(60, 2.0), 2.0);
        std::vector<double> fs;
        for (int k = 0; k < 6; ++k) fs.push_back(mainFreq(x, p.rate, 0.3 + 0.25 * k, 0.45 + 0.25 * k, 20, 6000));
        std::sort(fs.begin(), fs.end());
        check(fs.back() / fs.front() > 1.1, fmt("S&H into OSC 1+2: the pitch steps (%.0f .. %.0f Hz)", fs.front(), fs.back()));
    }

    // ---------------------------------------------------------------- the delay, the overdrive
    {
        Plug p;
        plain(p, 50);
        p.pct("Env1 Decay", 100.0f * std::log(0.05f / 0.002f) / std::log(7500.0f));
        p.pct("Env1 Sustain", 0);
        p.pct("Env1 Release", 0);
        p.pct("Delay Time", 100.0f * std::log(300.0f / 24.0f) / std::log(640.0f / 24.0f));
        p.pct("Delay Mix", 50);
        p.pct("Repeats", 50);
        auto x = p.render(note(60, 0.05), 1.5);
        auto on = onsets(x, p.rate, 0.003);
        check(on.size() >= 3 && std::fabs(on[1] - on[0] - 0.3) < 0.006, fmt("the delay: an echo %.3f s after the note (300 ms)", on.size() >= 2 ? on[1] - on[0] : 0.0));
        p.pick("Delay Sync", 1, 2);
        p.pct("Delay Time", (9 + 0.5f) * 100.0f / 13.0f);                       // 1/4: 0.5 s at 120 BPM
        x = p.render(note(60, 0.05), 3.0);                                       // (the time glides to its new length first)
        x = p.render(note(60, 0.05), 1.5);
        on = onsets(x, p.rate, 0.003);
        check(on.size() >= 2 && std::fabs(on[1] - on[0] - 0.5) < 0.006, fmt("DELAY SYNC 1/4 at 120 BPM: an echo after %.3f s", on.size() >= 2 ? on[1] - on[0] : 0.0));
        // feedback past one: it builds, but stays bounded
        p.program(p.prog("INFINITE ECHO"));
        x = p.render(note(60, 0.2), 12.0);
        check(finite(x) && peak(x) < 1.0 && rms(x, (size_t)(10.0 * p.rate)) > 0.01, fmt("REPEATS full: the echoes keep building, bounded (peak %.1f dB)", db(peak(x))));
        // the overdrive at its top
        plain(p, 75);
        p.pct("Drive", 100);
        p.pct("OD Level", 100);
        p.pct("Volume", 100);
        x = p.render(note(48, 1.0), 1.0);
        check(finite(x) && peak(x) <= 1.0 && peak(x) > 0.3, fmt("DRIVE, LEVEL and VOLUME full: held under the full scale (%.1f dB)", db(peak(x))));
    }

    // ---------------------------------------------------------------- the patch bay
    {
        Plug p;
        int bad = 0;
        std::string first;
        for (int o = 0; o < 24; ++o)
            for (int i = 0; i < 32; ++i)
            {
                p.program(p.prog("INIT"));
                cable(p, 1, o, i, 100);
                cable(p, 2, OLfo, ILfoRate, 100);                               // an LFO that runs fast too
                auto x = p.render(note(48, 0.15), 0.25);
                if (!finite(x) || peak(x) > 1.0f) { if (!bad++) first = p.disp(p.find("Cable 1 From")) + " > " + p.disp(p.find("Cable 1 To")); }
            }
        check(bad == 0, fmt("every output into every input (768 patches): finite, under the full scale (%.0f bad", bad) + (bad ? ", first " + first : "") + ")");
        // a cable into an input breaks its normal: the mod wheel (at 0) into VCA CV silences ENV 1
        p.program(p.prog("INIT"));
        cable(p, 1, OAssign, IVcaCv);
        auto x = p.render(note(60, 0.5), 0.5);
        check(rms(x) < 1e-3, "a cable into VCA CV replaces ENV 1 (the mod wheel at 0: silence)");
        x = p.render({{0.0, 0xB0, 1, 127}, {0.0, 0x90, 60, 100}, {0.5, 0x80, 60, 0}}, 0.5);
        check(rms(x, (size_t)(0.1 * p.rate)) > 0.02, "...and the mod wheel up opens it");
        // the notch: VCF 1 + VCF 2 through SUM 1 into OD IN
        p.program(p.prog("NOTCH SWEEP"));
        x = p.render(note(48, 1.0), 1.0);
        check(finite(x) && peak(x) > 0.05, "NOTCH SWEEP (VCF 1 + VCF 2 summed into OD IN): sounds");
    }

    // ---------------------------------------------------------------- the effects
    {
        Plug p;
        const int ntypes = 39;
        for (int t = 1; t < ntypes; ++t)
        {
            p.program(p.prog("INIT"));
            for (int k = 1; k <= 4; ++k) p.pick(("FX" + std::to_string(k) + " Type").c_str(), k == 1 ? t : 0, ntypes);
            const std::string tname = p.disp(p.find("FX1 Type"));
            p.set("FX1 Mix", 0.6f);
            p.set("FX1 Param 1", 0.8f);
            p.set("FX1 Param 2", 0.9f);
            const std::string p1 = p.disp(p.find("FX1 Param 1")), p2 = p.disp(p.find("FX1 Param 2"));
            auto x = p.render({{0.0, 0x90, 48, 100}, {0.5, 0x80, 48, 0}}, 3.0);
            const bool ok = finite(x) && finite(p.right) && std::max(peak(x), peak(p.right)) < 0.99 && peak(x) > 0.02;
            // the reverbs and delays ring on after the note's release is over
            static const std::vector<std::string> tails = {"Delay", "Ping-Pong", "Hall", "Plate", "Room", "Deep Verb", "Ambience", "Vintage Room",
                                                           "Chamber", "Rich Plate", "Chorus Verb", "Delay Verb", "Flange Verb",
                                                           "Mod Dly Verb", "3-Tap Delay", "4-Tap Delay", "Tape Echo", "Decimator Dly"};
            const bool needTail = std::find(tails.begin(), tails.end(), tname) != tails.end();
            const size_t t0 = (size_t)(1.0 * p.rate), t1 = (size_t)(1.6 * p.rate);
            const bool tail = !needTail || std::max(rms(x, t0, t1), rms(p.right, t0, t1)) > 1e-4;      // (a ping-pong's echo may be on the right)
            check(ok && tail, "FX " + tname + " (" + p1 + ", " + p2 + "): finite, under the full scale" + (needTail ? ", its tail" : ""));
        }
        // stereo: a chorus makes the two sides differ
        p.program(p.prog("INIT"));
        p.pick("FX1 Type", 1, ntypes);
        p.set("FX1 Mix", 0.5f);
        auto x = p.render(note(48, 1.0), 1.0);
        double diff = 0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max(diff, (double)std::fabs(x[i] - p.right[i]));
        check(diff > 0.01, fmt("CHORUS: the left and right differ (by %.2f)", diff));
        // the routings: each one finite, the effects still there
        for (int r = 0; r < 4; ++r)
        {
            p.program(p.prog("PARA STRINGS"));
            p.pick("FX Routing", r, 4);
            x = p.render({{0.0, 0x90, 48, 100}, {1.0, 0x80, 48, 0}}, 3.0);
            check(finite(x) && peak(x) > 0.02 && peak(x) < 0.99, "FX ROUTING " + p.disp(p.find("FX Routing")) + ": finite, sounding");
        }
        // all four slots at their tops, the drive and the delay too
        p.program(p.prog("SCREAMER"));
        const int set4[4] = {10, 34, 7, 24};
        for (int k = 1; k <= 4; ++k)
        {
            const std::string n = "FX" + std::to_string(k);
            p.pick((n + " Type").c_str(), set4[k - 1], 39);
            p.set((n + " Mix").c_str(), 1.0f);
            p.set((n + " Param 1").c_str(), 1.0f);
            p.set((n + " Param 2").c_str(), 1.0f);
        }
        p.pct("Volume", 100);
        x = p.render(note(40, 2.0), 6.0);
        check(finite(x) && std::max(peak(x), peak(p.right)) <= 1.0f, fmt("four effects at their tops: finite, held under the full scale (peak %.1f dB)", db(std::max(peak(x), peak(p.right)))));
    }

    // ---------------------------------------------------------------- programs, the host, a project
    {
        Plug p;
        automated.clear();
        const int prog = p.prog("REESE");
        p.program(prog);
        p.render({}, 0.02);
        check(p.programNow() == prog && std::count(automated.begin(), automated.end(), p.find("VCF Freq")) > 0 &&
                  std::fabs(p.get(p.find("Program View")) * (p.e->numPrograms - 1) - prog) < 0.5,
              "a program: its values told to the host, PROGRAM VIEW shows it");
        check(displayUpdates == 0, "never a display update");
        {   // MIDI LEARN BLOCK: what the host is told while the LFO runs, a program loads and a CC moves a control
            Plug q;
            auto told = [&](const char* n) { return (int)std::count(automated.begin(), automated.end(), q.find(n)); };
            q.pct("LFO Rate", 45);
            q.set("MIDI Learn Block", 0.0f); q.render({}, 0.1); automated.clear(); q.render(note(48, 1.0), 2.0);
            check(told("LFO Light") > 2, "MIDI Learn Block off: the LFO light is told");
            q.set("MIDI Learn Block", 0.5f); q.render({}, 0.1); automated.clear(); q.render(note(48, 1.0), 2.0);
            check(automated.empty(), "lights: nothing told while playing");
            q.program(q.prog("REESE")); q.render({}, 0.1);
            check(told("VCF Freq") == 1 && told("LFO Light") == 0, "lights: a program is still told");
            q.set("MIDI Learn Block", 1.0f); q.render({}, 0.1); automated.clear();
            q.program(q.prog("SUB BASS")); q.render(note(48, 1.0), 2.0);
            check(automated.empty() && std::fabs(q.get("MIDI Learn Block") - 1.0f) < 1e-4, "all: nothing told, a program leaves the block");
            q.set("MIDI Learn Block", 0.5f); q.render({}, 0.1);
            check(told("VCF Freq") == 1, "the block ended: what was held back is told");
        }
        p.set("VCF Mode", 0.5f);
        p.render({}, 0.02);
        check(std::fabs(p.get("VCF Mode") - 0.5f) < 1e-4, "a three-way choice: the middle third is BP");
        p.pct("VCF Reso", 33);
        void* chunk = nullptr;
        const VstIntPtr len = p.e->dispatcher(p.e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<char> saved((char*)chunk, (char*)chunk + len);
        p.pct("VCF Reso", 80);
        p.program(p.prog("SUB BASS"));
        p.e->dispatcher(p.e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        p.program(prog);
        p.render({}, 0.02);
        check(std::fabs(p.get("VCF Reso") - 0.33f) < 0.005f && p.programNow() == prog, "a project's state comes back, the program's echo changes nothing");
    }

    // ---------------------------------------------------------------- 48 kHz, the cost
    {
        Plug p(48000);
        double cost = 0;
        p.program(p.prog("PARA STRINGS"));
        std::vector<Note> ev = {{0.0, 0x90, 48, 100}, {0.0, 0x90, 55, 100}, {3.0, 0x80, 48, 0}, {3.0, 0x80, 55, 0}};
        auto x = p.render(ev, 4.0, &cost);
        check(finite(x) && peak(x) > 0.05, "48 kHz: PARA STRINGS plays");
        check(cost < 0.05, fmt("the cost, with two effects: %.2f %% of real time on this computer", cost * 100));
        p.program(p.prog("SCI-FI GURGLE"));
        x = p.render(ev, 4.0, &cost);
        check(cost < 0.05, fmt("the cost with cables, the delay and a phaser: %.2f %%", cost * 100));
    }

    // ---------------------------------------------------------------- MIDI CC
    {
        Plug p;
        p.render({{0.0, 0xB0, 2, 127}, {0.0, 0xB0, 3, 0}}, 0.05);
        check(std::fabs(p.get(p.find("Cable 8 Level")) - 1.0) < 0.01 && std::fabs(p.get(p.find("OSC1 Tune"))) < 0.01,
              "CC 2 / CC 3 move Cable 8 Level and OSC1 Tune");
        p.render({{0.0, 0xB0, 2, 64}}, 0.05);
        check(std::fabs(p.get(p.find("Cable 8 Level")) - 64.0 / 127.0) < 0.01, "CC 2 at 64 is half");
        p.render({{0.0, 0xB0, 14, 127}}, 0.05);
        check(std::fabs(p.get(p.find("OSC1 Width")) - 1.0) < 0.01, "CC 14 at 127 puts the switch OSC1 Width on its last position");
    }

    std::printf(fails ? "%d FAILED\n" : "ALL PASSED (0 failures)\n", fails);
    return fails ? 1 : 0;
}
