// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Isotope - a paraphonic, semi-modular analogue-style synthesizer for the MPC: two morphing oscillators, a 12 dB
// multimode filter, overdrive, two envelopes, a morphing LFO, a bucket-brigade delay, sample & hold, slew, two
// attenuators and a patch bay of eight cables (engine.h has the sound). Every control of its front panel is a
// parameter here, and the hardware's hidden settings are on the SETUP page. After the delay, four effect slots
// (38 types, fx.h, as Noema's).
//
// Host patterns (as Felis, Terrarium, Anvil and Noema): a choice is an equal part of a Q-Link's turn (zone()); the
// plugin's answers to the host (a program's values, the lights) are told from process(); never a display update.

#include "mpc_plugin.h"

#include "engine.h"
#include "program_levels.h"
#include "trace.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace isotope;

// ------------------------------------------------------------------------------------- parameters
// The order is permanent (projects keep parameter numbers): new parameters go at the end.
enum P
{
    kO1Tune = 0, kO1Shape, kO1Width, kO1Range,
    kO2Tune, kO2Shape, kO2Width, kO2Range,
    kOscMix, kSync, kPara,
    kVcfMode, kVcfFreq, kVcfReso, kKeyTrk, kModDepth, kEnvDepth,
    kNoise, kVcaBias,
    kLfoRate, kLfoShape, kLfoKeySync,
    kDTime, kDRepeats, kDMix,
    kDrive, kTone, kOdLevel, kVolume,
    kShRate, kShGlide, kSlew, kPorta, kAtt1, kAtt2,
    kEnv1 = 35, kEnv2 = kEnv1 + 4,
    kCable1 = kEnv2 + 4,                         // each cable: its source, its destination, its level
    kPriority = kCable1 + 3 * kCables, kTuneSnap, kO1Switch, kO2Switch, kLfoSwitch, kLfoSync, kLfoOneShot, kRetrig,
    kVcfModSrc, kVcfModAmt, kAssign, kBendRange, kDelaySync, kVcaVel,
    kLfoLight, kShLight,
    kProgram, kProgramView,
    kFxBase,                                     // four effect slots: type, mix, two parameters
    kFxRouting = kFxBase + 4 * kFx,              // how the four slots are connected
    kLearnBlock,                                 // what the MPC is not told (its MIDI Learn takes what is told)
    kNumParams
};
static_assert(kEnv1 == 35 && kCable1 == 43 && kPriority == 67 && kProgram == 83 && kFxBase == 85 && kFxRouting == 101 && kNumParams == 103,
              "the parameters' numbers are permanent");

const char* const kOutNames[kNumOut] = {"OSC 1", "OSC 2", "OSC Mix", "VCF 1", "VCF 2", "Overdrive", "VCA", "Output",
                                        "Noise", "Env 1", "Env 2", "Invert", "LFO", "LFO Uni", "S&H", "Mult 1",
                                        "Mult 2", "MIDI Gate", "Att 1", "Att 2", "Slew", "Sum 1", "Sum 2", "Assign"};
const char* const kInNames[kNumIn] = {"OSC 1", "OSC 2", "OSC 1+2", "Invert In", "Shape 1", "Shape 2", "PW 1", "PW 2",
                                      "VCF In", "Freq Mod", "Res", "OD In", "VCA In", "VCA CV", "Delay In",
                                      "Delay Time", "E.Gate 1", "E.Gate 2", "S&H In", "S&H Clock", "LFO Rate",
                                      "LFO Shape", "LFO Trig", "Mult", "Att 1 In", "Att 1 CV", "Att 2 In", "Slew In",
                                      "Sum 1 A", "Sum 1 B", "Sum 2 A", "Sum 2 B"};
const char* const kLfoDivNames[kLfoDivs] = {"4/1", "3/1", "2/1", "3/2", "1/1", "1/2", "3/8", "1/3", "1/4", "1/5", "3/16",
                                            "1/6", "1/7", "1/8", "3/32", "1/12", "1/16", "1/24", "1/32", "1/48", "1/64"};
const char* const kDelayDivNames[kDelayDivs] = {"1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D",
                                                "1/4", "1/2T", "1/4D", "1/2"};

// for the programs: a knob's position for a time, a frequency or a rate
inline float kn(float v, float lo, float hi) { return 100.0f * std::log(v / lo) / std::log(hi / lo); }
inline float CUT(float hz) { return kn(hz, 20.0f, 20000.0f); }
inline float AT(float s) { return kn(s, 0.0005f, 10.0f); }
inline float DT(float s) { return kn(s, 0.002f, 15.0f); }
inline float LR(float hz) { return kn(hz, 0.01f, 10000.0f); }
inline float SHR(float hz) { return kn(hz, 0.05f, 500.0f); }
inline float DLT(float ms) { return kn(ms, 24.0f, 640.0f); }
inline float PT(float s) { return kn(s, 0.002f, 5.0f); }
inline float GT(float s) { return kn(s, 0.001f, 2.0f); }
inline float SLT(float s) { return kn(s, 0.001f, 5.0f); }

// the shapes' positions: sine, triangle, saw, square, tone mod (the LFO: reverse saw)
constexpr float SIN = 0, TRI = 25, SAW = 50, SQR = 75, TMOD = 100, RAMP = 100;
// the patch bay's jacks as cable choices
constexpr int src(int out) { return 1 + out; }
constexpr int dst(int in) { return 1 + in; }

// ------------------------------------------------------------------------------------- factory programs
struct Set { int p; float v; };
struct ProgramDef { const char* name; std::vector<Set> sets; };

#define O1(shape, width, range, st) {kO1Shape, shape}, {kO1Width, width}, {kO1Range, range}, {kO1Tune, (st) * 100.0f / 12.0f}
#define O2(shape, width, range, st) {kO2Shape, shape}, {kO2Width, width}, {kO2Range, range}, {kO2Tune, (st) * 100.0f / 12.0f}
#define VCF(mode, hz, reso, env, mod) {kVcfMode, mode}, {kVcfFreq, CUT(hz)}, {kVcfReso, reso}, {kEnvDepth, env}, {kModDepth, mod}
#define E1(a, d, s, r) {kEnv1, AT(a)}, {kEnv1 + 1, DT(d)}, {kEnv1 + 2, s}, {kEnv1 + 3, DT(r)}
#define E2(a, d, s, r) {kEnv2, AT(a)}, {kEnv2 + 1, DT(d)}, {kEnv2 + 2, s}, {kEnv2 + 3, DT(r)}
#define LFO(hz, shape) {kLfoRate, LR(hz)}, {kLfoShape, shape}
#define LFOSYNC(k, shape) {kLfoSync, 1}, {kLfoRate, ((k) + 0.5f) * 100.0f / kLfoDivs}, {kLfoShape, shape}
#define DLY(ms, rep, mix) {kDTime, DLT(ms)}, {kDRepeats, rep}, {kDMix, mix}
#define DSYNC(k, rep, mix) {kDelaySync, 1}, {kDTime, ((k) + 0.5f) * 100.0f / kDelayDivs}, {kDRepeats, rep}, {kDMix, mix}
#define OD(drive, tone, level) {kDrive, drive}, {kTone, tone}, {kOdLevel, level}
#define CABLE(k, s, d, a) {kCable1 + 3 * (k), (float)(s)}, {kCable1 + 3 * (k) + 1, (float)(d)}, {kCable1 + 3 * (k) + 2, a}
#define FX(k, type, mix, p1, p2) {kFxBase + 4 * (k), (float)(isofx::type)}, {kFxBase + 4 * (k) + 1, mix}, {kFxBase + 4 * (k) + 2, p1}, {kFxBase + 4 * (k) + 3, p2}
#define SH(hz, glide) {kShRate, SHR(hz)}, {kShGlide, (glide) <= 0.0f ? 0.0f : GT(glide)}

const std::vector<ProgramDef>& factoryPrograms()
{
    static const std::vector<ProgramDef> progs = {
        // ---- basses
        {"ISOTOPE BASS", {O1(SAW, 0, R16, 0), O2(SQR, 20, R16, 0.08f), {kOscMix, 45}, VCF(ModeLP, 180, 35, 55, 0),
                          E1(0.001f, 0.5f, 70, 0.08f), E2(0.001f, 0.35f, 10, 0.1f), OD(25, 40, 50), {kVcaVel, 30}}},
        {"SUB BASS", {O1(SIN, 0, R32, 0), O2(TRI, 0, R16, 0), {kOscMix, 30}, VCF(ModeLP, 400, 10, 10, 0),
                      E1(0.002f, 0.3f, 90, 0.12f), {kVcaVel, 20}}},
        {"ACID LINE", {O1(SAW, 0, R16, 0), O2(SAW, 0, R16, 0), {kOscMix, 0}, VCF(ModeLP, 240, 84, 62, 0),
                       E1(0.001f, 0.3f, 85, 0.05f), E2(0.001f, 0.22f, 0, 0.1f), {kPorta, PT(0.06f)}, {kRetrig, 0},
                       OD(45, 60, 45), {kVcaVel, 40}, DSYNC(8, 35, 18)}},
        {"DETUNE SAWS", {FX(0, FxChorus, 35, 40, 60), O1(SAW, 0, R16, 0), O2(SAW, 0, R16, 0.12f), VCF(ModeLP, 700, 25, 35, 0), E1(0.003f, 0.6f, 80, 0.2f),
                         E2(0.002f, 0.5f, 20, 0.3f)}},
        {"SYNC BASS", {O1(SAW, 0, R16, 0), O2(SAW, 0, R16, 5), {kSync, 1}, {kOscMix, 70}, VCF(ModeLP, 900, 20, 30, 0),
                       E1(0.001f, 0.5f, 70, 0.1f), E2(0.001f, 0.3f, 0, 0.2f), CABLE(0, src(OEnv2), dst(IOsc2), 55)}},
        {"REESE", {FX(0, FxEnsemble, 40, 40, 60), O1(TMOD, 30, R16, 0), O2(SAW, 0, R16, -0.15f), {kAtt2, 35}, LFO(0.3f, SIN), VCF(ModeLP, 500, 30, 15, 15),
                   E1(0.005f, 1.0f, 90, 0.2f), OD(30, 30, 50)}},
        {"RUBBER BASS", {O1(TRI, 0, R16, 0), O2(SQR, 0, R32, 0), {kOscMix, 35}, VCF(ModeLP, 220, 60, 50, 0),
                         E1(0.001f, 0.4f, 60, 0.08f), E2(0.001f, 0.25f, 5, 0.1f), {kVcaVel, 30}}},
        {"DIRTY SQUARE", {FX(0, FxMultiDist, 35, 50, 50), FX(1, FxRoom, 15, 30, 50), O1(SQR, 25, R16, 0), O2(SQR, 60, R8, 0), {kOscMix, 40}, VCF(ModeLP, 600, 30, 40, 0),
                          OD(80, 65, 35), E1(0.001f, 0.4f, 75, 0.1f), E2(0.001f, 0.3f, 20, 0.1f)}},
        {"PLUCK BASS", {O1(TMOD, 50, R16, 0), O2(SAW, 0, R32, 0), {kOscMix, 40}, VCF(ModeLP, 150, 45, 70, 0),
                        E1(0.001f, 0.35f, 0, 0.25f), E2(0.001f, 0.15f, 0, 0.12f), {kVcaVel, 40}}},
        {"WOBBLE BASS", {O1(SAW, 0, R16, 0), O2(SQR, 0, R32, 0), {kOscMix, 40}, VCF(ModeLP, 250, 55, 10, 70),
                         LFOSYNC(13, TRI), E1(0.002f, 0.4f, 100, 0.1f), OD(35, 45, 45)}},
        // ---- leads
        {"SOLO SAW", {FX(0, FxPlate, 22, 45, 50), O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 0.07f), VCF(ModeLP, 1500, 30, 35, 0), {kPorta, PT(0.06f)},
                      E1(0.004f, 0.5f, 85, 0.25f), E2(0.003f, 0.6f, 40, 0.3f), DLY(380, 35, 22)}},
        {"SYNC LEAD", {FX(0, FxChorus, 25, 35, 50), FX(1, FxPlate, 18, 45, 50), O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 7), {kSync, 1}, {kOscMix, 75}, VCF(ModeLP, 3000, 15, 20, 0),
                       E1(0.002f, 0.6f, 85, 0.3f), E2(0.001f, 0.6f, 30, 0.4f), CABLE(0, src(OEnv2), dst(IOsc2), 45),
                       DLY(300, 30, 18)}},
        {"SCREAMER", {FX(0, FxAmp, 45, 55, 50), FX(1, FxHall, 20, 50, 50), O1(SQR, 30, R8, 0), O2(SAW, 0, R8, 0.1f), VCF(ModeLP, 900, 80, 35, 0), OD(75, 70, 35),
                      {kPorta, PT(0.04f)}, E1(0.002f, 0.5f, 90, 0.25f), E2(0.002f, 0.4f, 40, 0.3f), DLY(420, 40, 25)}},
        {"FIFTH LEAD", {O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 7), {kTuneSnap, 1}, {kOscMix, 45}, VCF(ModeLP, 1800, 25, 30, 0),
                        E1(0.003f, 0.5f, 85, 0.3f), E2(0.002f, 0.5f, 30, 0.3f), DLY(330, 30, 20)}},
        {"WHISTLE", {FX(0, FxHall, 35, 60, 50), VCF(ModeLP, 261.6f, 100, 0, 6), {kKeyTrk, 1}, CABLE(0, src(ONoise), dst(IVcf), 12), LFO(5.2f, SIN),
                     E1(0.08f, 0.5f, 90, 0.4f), DLY(360, 40, 30), {kPorta, PT(0.03f)}}},
        {"TONE MOD LEAD", {O1(TMOD, 40, R8, 0), O2(TMOD, 60, R8, 0.05f), {kAtt2, 40}, LFO(1.2f, TRI),
                           VCF(ModeLP, 2000, 25, 25, 0), E1(0.01f, 0.6f, 85, 0.3f), DLY(280, 30, 20)}},
        {"WHEEL VIBRATO", {O1(SQR, 10, R8, 0), O2(SAW, 0, R8, 0), VCF(ModeLP, 1800, 20, 30, 0), LFO(5.5f, SIN),
                           {kAtt1, 100}, {kAssign, AsWheel}, E1(0.004f, 0.5f, 90, 0.3f),
                           CABLE(0, src(OLfo), dst(IAtt1In), 100), CABLE(1, src(OAssign), dst(IAtt1Cv), 100),
                           CABLE(2, src(OAtt1), dst(IOsc12), 9)}},
        {"GLIDE SQUARE", {FX(0, FxTapeEcho, 25, 40, 40), O1(SQR, 0, R8, 0), O2(SQR, 0, R16, 0), {kPorta, PT(0.25f)}, {kRetrig, 0},
                          VCF(ModeLP, 1200, 35, 30, 0), E1(0.003f, 0.5f, 90, 0.2f)}},
        {"THIN PULSE", {O1(SQR, 85, R8, 0), O2(SQR, 70, R8, 0.06f), {kAtt2, 25}, LFO(0.7f, TRI), VCF(ModeLP, 3500, 10, 10, 0),
                        E1(0.003f, 0.5f, 85, 0.3f), DLY(250, 25, 20)}},
        // ---- paraphonic and keys
        {"PARA STRINGS", {FX(0, FxEnsemble, 50, 40, 70), FX(1, FxHall, 35, 65, 50), {kPara, 1}, O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 0.05f), VCF(ModeLP, 1400, 15, 25, 0),
                          E1(0.35f, 1.0f, 85, 0.8f), E2(0.4f, 1.5f, 60, 0.8f), LFO(0.6f, TRI), DLY(30, 10, 45),
                          CABLE(0, src(OLfo), dst(IDelayTime), 30)}},
        {"PARA ORGAN", {FX(0, FxRotary, 60, 0, 40), FX(1, FxRoom, 20, 40, 50), {kPara, 1}, O1(12, 0, R8, 0), O2(70, 0, R16, 0), VCF(ModeLP, 3000, 10, 0, 0),
                        E1(0.002f, 0.1f, 100, 0.05f), DLY(60, 20, 20)}},
        {"DUO PLUCK", {{kPara, 1}, O1(TMOD, 30, R8, 0), O2(SAW, 0, R8, 0), VCF(ModeLP, 500, 40, 60, 0),
                       E1(0.001f, 0.6f, 0, 0.5f), E2(0.001f, 0.25f, 0, 0.3f), DLY(330, 40, 25), {kVcaVel, 40}}},
        {"BBD CHORUS PAD", {FX(0, FxRichPlate, 35, 60, 50), {kPara, 1}, O1(SAW, 0, R8, 0), O2(TMOD, 50, R8, 0), VCF(ModeLP, 900, 20, 30, 0),
                            E1(0.6f, 2.0f, 80, 1.5f), E2(0.8f, 2.0f, 50, 1.5f), LFO(0.4f, SIN), DLY(18, 0, 50),
                            CABLE(0, src(OLfo), dst(IDelayTime), 35)}},
        {"ELECTRIC KEYS", {FX(0, FxPhaser, 45, 30, 40), FX(1, FxRoom, 18, 40, 50), {kPara, 1}, O1(SIN, 0, R8, 0), O2(TRI, 0, R8, 12), {kTuneSnap, 1}, {kOscMix, 25},
                           VCF(ModeLP, 2500, 10, 20, 0), E1(0.001f, 1.2f, 20, 0.4f), E2(0.001f, 0.6f, 10, 0.4f),
                           OD(30, 40, 50), {kVcaVel, 60}}},
        {"SYNTH BRASS", {FX(0, FxChorus, 30, 30, 50), FX(1, FxHall, 22, 50, 50), O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 0.1f), VCF(ModeLP, 400, 20, 50, 0), E1(0.03f, 0.5f, 85, 0.3f),
                         E2(0.06f, 0.5f, 50, 0.3f), {kVcaVel, 30}}},
        {"HOLLOW BAND", {FX(0, FxDimension, 50, 50, 70), O1(SQR, 40, R8, 0), O2(TMOD, 50, R8, 0.06f), VCF(ModeBP, 900, 50, 20, 30), LFO(0.25f, SIN),
                         E1(0.2f, 1.0f, 80, 0.8f), E2(0.3f, 1.0f, 40, 0.8f), DLY(400, 35, 25)}},
        // ---- percussion
        {"ANALOG KICK", {O1(SIN, 0, R16, 0), {kOscMix, 0}, VCF(ModeLP, 4000, 0, 0, 0), E1(0.0005f, 0.35f, 0, 0.3f),
                         E2(0.0005f, 0.06f, 0, 0.06f), CABLE(0, src(OEnv2), dst(IOsc12), 70), OD(35, 30, 55),
                         {kVcaVel, 50}}},
        {"SNARE", {FX(0, FxRoom, 25, 30, 50), O1(TRI, 0, R8, 0), {kOscMix, 0}, {kNoise, 100}, VCF(ModeLP, 6500, 15, 20, 0), OD(30, 60, 90), E1(0.0005f, 0.18f, 0, 0.15f),
                   E2(0.0005f, 0.08f, 0, 0.08f), CABLE(0, src(OEnv2), dst(IOsc12), 40), {kVcaVel, 50}}},
        {"HI-HAT", {VCF(ModeHP, 6000, 30, 0, 0), OD(20, 70, 100), CABLE(0, src(ONoise), dst(IVcf), 100), E1(0.0005f, 0.06f, 0, 0.05f),
                    {kVcaVel, 50}}},
        {"ANALOG TOM", {FX(0, FxRoom, 25, 35, 50), O1(SIN, 0, R16, 0), {kOscMix, 0}, {kNoise, 10}, VCF(ModeLP, 3000, 10, 10, 0),
                        E1(0.0005f, 0.5f, 0, 0.4f), E2(0.0005f, 0.15f, 0, 0.1f), CABLE(0, src(OEnv2), dst(IOsc12), 45),
                        {kVcaVel, 50}}},
        {"ZAP", {O1(SQR, 0, R8, 0), O2(SAW, 0, R8, 0), VCF(ModeLP, 5000, 40, 0, 0), E1(0.0005f, 0.25f, 0, 0.2f),
                 E2(0.0005f, 0.12f, 0, 0.12f), CABLE(0, src(OEnv2), dst(IOsc12), 90)}},
        {"COWBELL", {O1(SQR, 0, R8, 12), O2(SQR, 0, RWide, 16.1f * 12.0f / 100.0f), {kOscMix, 50},
                     VCF(ModeBP, 900, 40, 0, 0), E1(0.0005f, 0.3f, 0, 0.25f), {kVcaVel, 50}}},
        // ---- the patch bay and the modulation
        {"S&H BUBBLES", {O1(SAW, 0, R8, 0), O2(SQR, 0, R16, 0), VCF(ModeLP, 900, 75, 0, 70), SH(8, 0),
                         E1(0.003f, 0.5f, 90, 0.3f), DLY(270, 45, 30), CABLE(0, src(OSh), dst(IFreqMod), 100)}},
        {"S&H MELODY", {O1(TRI, 0, R8, 0), O2(SQR, 30, R8, 12), {kTuneSnap, 1}, {kOscMix, 30}, VCF(ModeLP, 2000, 30, 20, 0),
                        SH(6, 0), E1(0.003f, 0.5f, 90, 0.3f), DSYNC(8, 40, 25), CABLE(0, src(OSh), dst(IOsc12), 30)}},
        {"FM BELL", {FX(0, FxHall, 30, 55, 60), O1(SIN, 0, R8, 0), {kOscMix, 0}, VCF(ModeLP, 5000, 10, 20, 0), LFO(523.0f, SIN),
                     E1(0.001f, 1.5f, 0, 1.0f), CABLE(0, src(OLfo), dst(IOsc1), 40), DLY(350, 30, 20)}},
        {"RING TONES", {O1(SAW, 0, R8, 0), O2(TRI, 0, R8, 0), VCF(ModeLP, 4000, 15, 0, 0), LFO(330.0f, SIN), {kAtt1, 100},
                        E1(0.002f, 0.8f, 60, 0.5f), CABLE(0, src(OOscMix), dst(IAtt1In), 100),
                        CABLE(1, src(OLfoUni), dst(IAtt1Cv), 100), CABLE(2, src(OAtt1), dst(IVcf), 100)}},
        {"SLEW STEPS", {O1(SQR, 20, R8, 0), O2(SAW, 0, R8, 0.07f), VCF(ModeLP, 1600, 35, 20, 0), SH(4, 0),
                        {kSlew, SLT(0.2f)}, E1(0.003f, 0.5f, 90, 0.3f), CABLE(0, src(OSh), dst(ISlewIn), 100),
                        CABLE(1, src(OSlew), dst(IOsc12), 35), DLY(300, 35, 25)}},
        {"SHAPE MORPH", {FX(0, FxFlangeVerb, 35, 50, 50), O1(SIN, 0, R8, 0), O2(SIN, 0, R16, 0), VCF(ModeLP, 4000, 10, 0, 0), E1(0.01f, 1.0f, 80, 0.8f),
                         E2(0.3f, 1.5f, 20, 1.0f), CABLE(0, src(OEnv2), dst(IShape1), 100),
                         CABLE(1, src(OEnv2), dst(IShape2), 80)}},
        {"PWM DREAM", {FX(0, FxDeepVerb, 35, 50, 50), O1(SQR, 30, R8, 0), O2(SQR, 30, R16, 0.08f), {kAtt2, 60}, LFO(0.35f, TRI),
                       VCF(ModeLP, 2200, 15, 15, 0), E1(0.25f, 1.0f, 85, 1.0f), DLY(450, 45, 30)}},
        {"NOTCH SWEEP", {O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 0.1f), {kNoise, 20}, VCF(ModeLP, 800, 20, 0, 70),
                         LFO(0.2f, TRI), E1(0.01f, 1.0f, 90, 0.6f), CABLE(0, src(OVcf1), dst(ISum1A), 100),
                         CABLE(1, src(OVcf2), dst(ISum1B), 100), CABLE(2, src(OSum1), dst(IOd), 100)}},
        {"TRANCE GATE", {FX(0, FxWidth, 100, 75, 30), FX(1, FxPlate, 20, 40, 50), {kPara, 1}, O1(SAW, 0, R8, 0), O2(SAW, 0, R8, 0.08f), VCF(ModeLP, 2400, 25, 0, 0),
                         LFOSYNC(16, SQR), {kAtt1, 100}, E1(0.01f, 1.0f, 100, 0.3f), DSYNC(8, 40, 25),
                         CABLE(0, src(OLfoUni), dst(IAtt1In), 100), CABLE(1, src(OEnv1), dst(IAtt1Cv), 100),
                         CABLE(2, src(OAtt1), dst(IVcaCv), 100)}},
        {"LASER ONE SHOT", {O1(SQR, 0, R8, 0), O2(SAW, 0, R8, 0), VCF(ModeLP, 4000, 30, 0, 0), LFO(6.0f, RAMP),
                            {kLfoKeySync, 1}, {kLfoOneShot, 1}, E1(0.001f, 0.4f, 70, 0.3f),
                            CABLE(0, src(OLfo), dst(IOsc12), 60), DLY(220, 40, 25)}},
        {"VELO FILTER", {O1(SAW, 0, R8, 0), O2(SQR, 30, R16, 0), VCF(ModeLP, 300, 45, 20, 0), {kVcfModSrc, MsVel},
                         {kVcfModAmt, 80}, E1(0.002f, 0.6f, 60, 0.3f), E2(0.002f, 0.4f, 20, 0.3f), {kVcaVel, 40}}},
        {"WHEEL WAH", {O1(TMOD, 50, R8, 0), O2(SAW, 0, R8, 0.08f), VCF(ModeBP, 400, 65, 0, 0), {kVcfModSrc, MsWheel},
                       {kVcfModAmt, 70}, E1(0.003f, 0.6f, 90, 0.3f), OD(40, 55, 45)}},
        // ---- effects and atmospheres
        {"DUB ECHO", {O1(SQR, 20, R8, 0), O2(TRI, 0, R16, 0), VCF(ModeLP, 1500, 30, 40, 0), E1(0.001f, 0.3f, 0, 0.3f),
                      E2(0.001f, 0.2f, 0, 0.2f), DLY(480, 75, 45), OD(20, 40, 50)}},
        {"INFINITE ECHO", {O1(TRI, 0, R8, 0), O2(SQR, 50, R8, 12), {kTuneSnap, 1}, {kOscMix, 30},
                           VCF(ModeLP, 2500, 20, 30, 0), E1(0.001f, 0.25f, 0, 0.2f), DLY(350, 100, 50)}},
        {"BBD WARBLE", {O1(SAW, 0, R8, 0), O2(TRI, 0, R16, 0), VCF(ModeLP, 1800, 20, 20, 0), LFO(0.8f, SIN),
                        E1(0.01f, 0.8f, 70, 0.6f), DLY(200, 40, 50), CABLE(0, src(OLfo), dst(IDelayTime), 45)}},
        {"DRONE", {FX(0, FxDualPitch, 30, 100, 55), FX(1, FxDeepVerb, 45, 70, 50), O1(SAW, 0, RWide, -0.1f), O2(TMOD, 40, R16, 0.03f), {kVcaBias, 70}, {kAtt2, 50}, LFO(0.08f, TRI),
                   VCF(ModeLP, 600, 50, 10, 30), E1(1.5f, 2.0f, 100, 3.0f), DLY(600, 60, 40)}},
        {"SIREN", {FX(0, FxRotary, 50, 100, 30), O1(SQR, 0, R8, 0), O2(SQR, 0, R8, 0.1f), VCF(ModeLP, 3000, 20, 0, 0), LFO(0.5f, TRI),
                   E1(0.01f, 0.5f, 100, 0.4f), CABLE(0, src(OLfo), dst(IOsc12), 55)}},
        {"WIND", {FX(0, FxHall, 40, 70, 40), VCF(ModeBP, 800, 85, 0, 60), CABLE(0, src(ONoise), dst(IVcf), 100), LFO(0.15f, SIN),
                  E1(0.5f, 1.0f, 100, 1.5f), DLY(500, 40, 30)}},
        {"SCI-FI GURGLE", {FX(0, FxPhaser, 50, 40, 60), O1(SAW, 0, R8, 0), O2(SQR, 40, R8, 0), VCF(ModeLP, 1200, 70, 0, 50), SH(25, 0.02f),
                           E1(0.003f, 0.5f, 100, 0.5f), CABLE(0, src(OSh), dst(IOsc12), 55),
                           CABLE(1, src(OSh), dst(IFreqMod), 100), DLY(240, 45, 30)}},
        {"TALKING BP", {FX(0, FxAutoPan, 50, 40, 70), O1(SAW, 0, R8, 0), O2(SQR, 30, R16, 0), VCF(ModeBP, 700, 72, 0, 45), LFO(3.5f, TRI),
                        E1(0.003f, 0.5f, 90, 0.3f), OD(35, 50, 45)}},
        // ---- the MPC's tempo
        {"STEP FILTER", {O1(SAW, 0, R8, 0), O2(SQR, 20, R16, 0), VCF(ModeLP, 700, 60, 0, 70), LFOSYNC(16, SQR),
                         E1(0.003f, 0.5f, 100, 0.3f), CABLE(0, src(OLfo), dst(IShClock), 100),
                         CABLE(1, src(OSh), dst(IFreqMod), 100), DSYNC(8, 35, 20)}},
        {"DOTTED PLUCK", {O1(TMOD, 35, R8, 0), O2(SAW, 0, R8, 0.06f), VCF(ModeLP, 700, 35, 55, 0),
                          E1(0.001f, 0.4f, 0, 0.3f), E2(0.001f, 0.18f, 0, 0.15f), DSYNC(8, 50, 35), {kVcaVel, 40}}},
        {"TRIPLET WOBBLE", {O1(SQR, 20, R8, 0), O2(SAW, 0, R8, 0.07f), {kAtt2, 45}, VCF(ModeLP, 600, 50, 0, 60),
                            LFOSYNC(15, TRI), E1(0.003f, 0.5f, 100, 0.2f), OD(30, 50, 45)}},
        {"SLOW SWEEP PAD", {FX(0, FxHall, 40, 70, 50), {kPara, 1}, O1(SAW, 0, R8, 0), O2(TMOD, 45, R8, 0.06f), VCF(ModeLP, 500, 45, 10, 75),
                            LFOSYNC(2, TRI), E1(0.8f, 2.0f, 90, 1.8f), DLY(520, 50, 35)}},
        {"INIT", {}},
    };
    return progs;
}
#undef O1
#undef O2
#undef VCF
#undef E1
#undef E2
#undef LFO
#undef LFOSYNC
#undef DLY
#undef DSYNC
#undef OD
#undef CABLE
#undef SH
#undef FX

const int kNumPrograms = 57;

// MIDI LEARN BLOCK: nothing held back; the LFO and S&H lights off; nothing told to the MPC at all
enum { BlockOff = 0, BlockLights, BlockAll };

class Isotope : public mpc::Plugin
{
public:
    Isotope() : mpc::Plugin(makeInfo())
    {
        std::vector<std::string> programs;
        for (const ProgramDef& p : factoryPrograms()) programs.push_back(p.name);
        if ((int)programs.size() != kNumPrograms) std::fprintf(stderr, "Isotope: %d programs, not %d\n", (int)programs.size(), kNumPrograms);

        auto add = [this](mpc::Param p, int expect) {
            units_[(size_t)expect] = p.unit;
            p.unit.clear();
            const int i = addParam(p);
            if (i != expect) std::fprintf(stderr, "Isotope: parameter %s at %d, not %d\n", p.id.c_str(), i, expect);
        };
        auto pct = [&](const char* id, const char* name, float def, int expect) {
            add(mpc::floatParam(id, name, 0.0f, 100.0f, def, "%", 0), expect);
        };
        auto bip = [&](const char* id, const char* name, float def, int expect) {
            add(mpc::floatParam(id, name, -100.0f, 100.0f, def, "%", 0), expect);
        };
        auto choice = [&](const char* id, const char* name, std::vector<std::string> c, int def, int expect) {
            add(mpc::choiceParam(id, name, std::move(c), def), expect);
        };
        auto plugOnly = [](mpc::Param p) { p.automatable = false; return p; };
        const std::vector<std::string> offOn = {"Off", "On"};
        const std::vector<std::string> ranges = {"32'", "16'", "8'", "Wide"};

        for (int o = 0; o < 2; ++o)
        {
            const std::string n = std::to_string(o + 1), id = "osc" + n;
            const int b = o == 0 ? kO1Tune : kO2Tune;
            bip((id + "_tune").c_str(), ("OSC" + n + " Tune").c_str(), 0, b);
            pct((id + "_shape").c_str(), ("OSC" + n + " Shape").c_str(), SAW, b + 1);
            pct((id + "_width").c_str(), ("OSC" + n + " Width").c_str(), 0, b + 2);
            choice((id + "_range").c_str(), ("OSC" + n + " Range").c_str(), ranges, R8, b + 3);
        }
        pct("osc_mix", "OSC Mix", 50, kOscMix);
        choice("osc_sync", "OSC Sync", offOn, 0, kSync);
        choice("paraphonic", "Paraphonic", offOn, 0, kPara);
        choice("vcf_mode", "VCF Mode", {"LP", "BP", "HP"}, ModeLP, kVcfMode);
        pct("vcf_freq", "VCF Freq", 60, kVcfFreq);
        pct("vcf_reso", "VCF Reso", 20, kVcfReso);
        choice("key_track", "Key Track", offOn, 0, kKeyTrk);
        bip("mod_depth", "Mod Depth", 0, kModDepth);
        bip("env_depth", "Env Depth", 40, kEnvDepth);
        pct("noise", "Noise", 0, kNoise);
        pct("vca_bias", "VCA Bias", 0, kVcaBias);
        pct("lfo_rate", "LFO Rate", 45, kLfoRate);
        pct("lfo_shape", "LFO Shape", 0, kLfoShape);
        choice("lfo_key_sync", "LFO Key Sync", offOn, 0, kLfoKeySync);
        pct("delay_time", "Delay Time", 50, kDTime);
        pct("delay_repeats", "Repeats", 30, kDRepeats);
        pct("delay_mix", "Delay Mix", 0, kDMix);
        pct("od_drive", "Drive", 0, kDrive);
        pct("od_tone", "Tone", 50, kTone);
        pct("od_level", "OD Level", 50, kOdLevel);
        pct("volume", "Volume", 70, kVolume);
        pct("sh_rate", "S&H Rate", 50, kShRate);
        pct("sh_glide", "S&H Glide", 0, kShGlide);
        pct("slew", "Slew", 0, kSlew);
        pct("porta_time", "Porta Time", 0, kPorta);
        pct("att1", "Att 1", 50, kAtt1);
        pct("att2", "Att 2", 0, kAtt2);
        const char* adsr[4] = {"Attack", "Decay", "Sustain", "Release"};
        const char* adsrId[4] = {"a", "d", "s", "r"};
        const float envDef[2][4] = {{10, 40, 80, 30}, {10, 45, 30, 35}};
        for (int e = 0; e < 2; ++e)
            for (int k = 0; k < 4; ++k)
            {
                const std::string id = "env" + std::to_string(e + 1) + "_" + adsrId[k], nm = "Env" + std::to_string(e + 1) + " " + adsr[k];
                pct(id.c_str(), nm.c_str(), envDef[e][k], (e == 0 ? kEnv1 : kEnv2) + k);
            }
        std::vector<std::string> srcs = {"None"}, dsts = {"None"};
        for (const char* s : kOutNames) srcs.push_back(s);
        for (const char* s : kInNames) dsts.push_back(s);
        for (int c = 0; c < kCables; ++c)
        {
            const std::string n = std::to_string(c + 1);
            choice(("cable" + n + "_from").c_str(), ("Cable " + n + " From").c_str(), srcs, 0, kCable1 + 3 * c);
            choice(("cable" + n + "_to").c_str(), ("Cable " + n + " To").c_str(), dsts, 0, kCable1 + 3 * c + 1);
            add(mpc::floatParam(("cable" + n + "_level").c_str(), ("Cable " + n + " Level").c_str(), -100.0f, 100.0f, 100.0f, "%", 0),
                kCable1 + 3 * c + 2);
        }
        choice("note_priority", "Note Priority", {"Last", "Low", "High"}, PrioLast, kPriority);
        choice("tune_snap", "Tune Snap", {"Off", "Semitones"}, 0, kTuneSnap);
        choice("osc1_shapes", "OSC1 Shapes", {"Blend", "Switch"}, 0, kO1Switch);
        choice("osc2_shapes", "OSC2 Shapes", {"Blend", "Switch"}, 0, kO2Switch);
        choice("lfo_shapes", "LFO Shapes", {"Blend", "Switch"}, 0, kLfoSwitch);
        choice("lfo_sync", "LFO Sync", {"Free", "MPC"}, 0, kLfoSync);
        choice("lfo_one_shot", "LFO One Shot", offOn, 0, kLfoOneShot);
        choice("env_retrigger", "Env Retrigger", {"Legato", "Retrigger"}, 1, kRetrig);
        choice("vcf_mod_source", "VCF Mod Source", {"Off", "Velocity", "Mod Wheel", "Aftertouch"}, MsOff, kVcfModSrc);
        pct("vcf_mod_amount", "VCF Mod Amount", 50, kVcfModAmt);
        choice("assign_out", "Assign Out", {"OSC1 CV", "OSC2 CV", "Velocity", "Mod Wheel", "Aftertouch"}, AsWheel, kAssign);
        std::vector<std::string> bends;
        for (int k = 0; k <= 24; ++k) bends.push_back(std::to_string(k));
        choice("bend_range", "Bend Range", bends, 2, kBendRange);
        choice("delay_sync", "Delay Sync", {"Free", "MPC"}, 0, kDelaySync);
        pct("vca_velocity", "VCA Velocity", 0, kVcaVel);
        add(plugOnly(mpc::boolParam("lfo_light", "LFO Light", false)), kLfoLight);
        add(plugOnly(mpc::boolParam("sh_light", "S&H Light", false)), kShLight);
        add(mpc::choiceParam("program", "Program", programs, 0), kProgram);
        add(plugOnly(mpc::choiceParam("program_view", "Program View", programs, 0)), kProgramView);
        std::vector<std::string> fxNames;
        for (int t = 0; t < isofx::kNumFx; ++t) fxNames.push_back(isofx::fxNames()[t]);
        for (int k = 0; k < kFx; ++k)
        {
            const std::string n = std::to_string(k + 1);
            choice(("fx" + n + "_type").c_str(), ("FX" + n + " Type").c_str(), fxNames, 0, kFxBase + 4 * k);
            pct(("fx" + n + "_mix").c_str(), ("FX" + n + " Mix").c_str(), 30, kFxBase + 4 * k + 1);
            pct(("fx" + n + "_p1").c_str(), ("FX" + n + " Param 1").c_str(), 50, kFxBase + 4 * k + 2);
            pct(("fx" + n + "_p2").c_str(), ("FX" + n + " Param 2").c_str(), 50, kFxBase + 4 * k + 3);
        }
        choice("fx_routing", "FX Routing", {"1>2>3>4", "1+2>3>4", "1>2 + 3>4", "1+2+3+4"}, Route1234, kFxRouting);
        choice("learn_block", "MIDI Learn Block", {"Off", "Lights", "All"}, BlockLights, kLearnBlock);

        for (int i = 0; i < kNumParams; ++i) defaults_[(size_t)i] = param(i).def;
        int k = 0;
        for (const ProgramDef& d : factoryPrograms())
        {
            std::array<float, kNumParams> v = defaults_;
            for (const Set& s : d.sets) v[(size_t)s.p] = s.v;
            if (k < (int)(sizeof(kProgramVolume) / sizeof(kProgramVolume[0])) && kProgramVolume[k] >= 0.0f) v[kVolume] = kProgramVolume[k];
            v[kProgram] = (float)k;
            programValues_.push_back(v);
            addProgram(d.name, {});
            ++k;
        }
        for (int i = 0; i < kNumParams; ++i)
            if (i != kProgramView) setNormalised(i, param(i).toNormalised(programValues_[0][(size_t)i]));
        buildCcMap();
        built_ = true;
        trace_.start([this](int i) { return i >= 0 && i < numParams() ? param(i).name : std::string(); });
    }
    ~Isotope() override { trace_.stop(); }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        sr_ = sampleRate;
        scratch_.assign((size_t)std::max(maxBlockSize, 4096), 0.0f);
        engine_.prepare(sampleRate);
    }

    void reset() override { engine_.reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        inAudio_ = true;
        tellHost();
        const int n = ctx.numFrames;
        if (ctx.numOutputs < 1 || ctx.outputs[0] == nullptr) { inAudio_ = false; return; }
        Settings st = settings();
        Transport t = transport(ctx);
        engine_.setupFx(st, t.bpm, n);
        mirroring_.fetch_add(1, std::memory_order_relaxed);

        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const double ppq0 = t.ppq;
        int pos = 0;
        for (int e = 0; e <= ctx.numMidiEvents; ++e)
        {
            const int at = e < ctx.numMidiEvents ? mpc::clamp(ctx.midi[e].sampleOffset, pos, n) : n;
            if (ccMoved_) { ccMoved_ = false; st = settings(); }   // (a CC moved a control)
            if (at > pos)
            {
                t.ppq = ppq0 + t.ppqPerSample * pos;
                engine_.render(st, t, outL + pos, (outR ? outR : scratch_.data()) + pos, at - pos);
            }
            pos = at;
            if (e < ctx.numMidiEvents) midi(ctx.midi[e]);
        }
        for (int i = 0; i < n; ++i)
            if (!std::isfinite(outL[i]) || (outR && !std::isfinite(outR[i])))
            {
                engine_.reset();
                std::memset(outL, 0, sizeof(float) * (size_t)n);
                if (outR) std::memset(outR, 0, sizeof(float) * (size_t)n);
                break;
            }

        // the panel's lights (at most every 30 ms)
        sinceLight_ += n;
        if (sinceLight_ >= (int)(0.03 * sr_))
        {
            sinceLight_ = 0;
            const bool lights = getInt(kLearnBlock) == BlockOff;     // blocked: put out once, then silent
            mirror(kLfoLight, lights && engine_.lfoLight() ? 1.0f : 0.0f, true);
            mirror(kShLight, lights && engine_.shLight() ? 1.0f : 0.0f, true);
        }
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        tellHost();
        inAudio_ = false;
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char b[40];
        auto hz = [&](float f) {
            if (f >= 1000.0f) std::snprintf(b, sizeof b, "%.2f kHz", f / 1000.0f);
            else if (f >= 100.0f) std::snprintf(b, sizeof b, "%.0f Hz", f);
            else if (f >= 10.0f) std::snprintf(b, sizeof b, "%.1f Hz", f);
            else if (f >= 1.0f) std::snprintf(b, sizeof b, "%.2f Hz", f);
            else std::snprintf(b, sizeof b, "%.3f Hz", f);
            out = b;
        };
        auto time = [&](float s) {
            if (s <= 0.0f) out = "Off";
            else if (s < 0.01f) { std::snprintf(b, sizeof b, "%.1f ms", s * 1000.0f); out = b; }
            else if (s < 1.0f) { std::snprintf(b, sizeof b, "%.0f ms", s * 1000.0f); out = b; }
            else { std::snprintf(b, sizeof b, "%.2f s", s); out = b; }
        };
        const float v = plain * 0.01f;
        if (index >= kFxBase && index < kFxBase + 4 * kFx && (index - kFxBase) % 4 >= 2)
        {
            const int slot = (index - kFxBase) / 4, which = (index - kFxBase) % 4 - 2;
            isofx::fxParamText(getInt(kFxBase + 4 * slot), which, v, b, sizeof b);
            out = b;
            return true;
        }
        if (index >= kEnv1 && index < kEnv2 + 4)
        {
            const int k = (index - kEnv1) % 4;
            if (k == 2) return false;
            time(k == 0 ? attackTime(v) : decayTime(v));
            return true;
        }
        switch (index)
        {
            case kO1Tune: case kO2Tune:
            {
                const int range = getInt(index == kO1Tune ? kO1Range : kO2Range);
                if (range == RWide) std::snprintf(b, sizeof b, "%+.2f oct", v * 10.0f);
                else if (getInt(kTuneSnap) == 1) std::snprintf(b, sizeof b, "%+.0f st", std::round(v * 12.0f));
                else std::snprintf(b, sizeof b, "%+.2f st", v * 12.0f);
                out = b;
                return true;
            }
            case kO1Width: case kO2Width:
                std::snprintf(b, sizeof b, "%.0f%% duty", 100.0f * duty(v));
                out = b;
                return true;
            case kO1Shape: case kO2Shape: case kLfoShape:
            {
                static const char* osc[5] = {"Sine", "Tri", "Saw", "Square", "Tone Mod"};
                static const char* lfo[5] = {"Sine", "Tri", "Saw", "Square", "Rev Saw"};
                const char* const* nm = index == kLfoShape ? lfo : osc;
                const float x = clamp01(v) * 4.0f;
                const int i = (int)std::lround(x);
                if (std::fabs(x - (float)i) < 0.06f) out = nm[i];
                else { const int a = std::min(3, (int)x); std::snprintf(b, sizeof b, "%s>%s", nm[a], nm[a + 1]); out = b; }
                return true;
            }
            case kVcfFreq: hz(cutoffHz(v)); return true;
            case kLfoRate:
                if (getInt(kLfoSync) == 1) { out = kLfoDivNames[zoneOf(v, kLfoDivs)]; return true; }
                hz(lfoHz(v));
                return true;
            case kDTime:
                if (getInt(kDelaySync) == 1) { out = kDelayDivNames[zoneOf(v, kDelayDivs)]; return true; }
                time(delaySec(v));
                return true;
            case kShRate: hz(shHz(v)); return true;
            case kShGlide: time(glideTime(v)); return true;
            case kSlew: time(slewTime(v)); return true;
            case kPorta: time(portaTime(v)); return true;
            default: break;
        }
        const mpc::Param& p = param(index);
        const std::string& u = units_[(size_t)index];
        if (u.empty() || p.kind == mpc::Param::Kind::Choice || p.kind == mpc::Param::Kind::Bool) return false;
        out = p.display(plain) + (u == "%" ? "%" : " " + u);
        return true;
    }

    // What the host changes, the plugin answers: a choice to its part of the knob's turn; a program loads.
    void parameterChanged(int index, float /*plain*/) override
    {
        if (!built_ || index < 0 || index >= kNumParams || index == kProgramView || index == kLfoLight || index == kShLight) return;
        const bool own = mirroring_.load(std::memory_order_relaxed) > 0 && !ccSet_;
        trace_.add(own ? mttrace::OwnSet : mttrace::HostSet, index, getNormalised(index), inAudio_);
        if (own) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        const int steps = stepsOf(index);
        int k = -1;
        if (steps >= 2)
        {
            k = zone(getNormalised(index), steps);
            mirror(index, (float)k / (float)(steps - 1), false);
        }
        if (index == kProgram) applyProgram(k);
        // the values that read differently after these
        if (index == kO1Range || index == kTuneSnap) notify(kO1Tune);
        if (index == kO2Range || index == kTuneSnap) notify(kO2Tune);
        if (index == kLfoSync) notify(kLfoRate);
        if (index == kDelaySync) notify(kDTime);
        if (index >= kFxBase && index < kFxBase + 4 * kFx && (index - kFxBase) % 4 == 0)
        {
            notify(index + 2);                                             // a new type: its parameters read anew
            notify(index + 3);
        }
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
    }

    // ------------------------------------------------------------------ used by the dispatcher below
    void selectProgram(int i)
    {
        if (i < 0 || i >= kNumPrograms) return;
        const bool skip = skipSameProgram_ && i == programIndex();
        skipSameProgram_ = false;
        if (skip) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        mirror(kProgram, (float)i / (float)(kNumPrograms - 1), true);
        applyProgram(i);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        trace_.add(mttrace::Program, -1, (float)i, inAudio_);
    }
    int programIndex() const { return mpc::clamp(getInt(kProgram), 0, kNumPrograms - 1); }
    const char* programNameOf(int i) const
    {
        const auto& p = factoryPrograms();
        return (i >= 0 && i < (int)p.size()) ? p[(size_t)i].name : "";
    }
    void beginLoad() { mirroring_.fetch_add(1, std::memory_order_relaxed); }
    void endLoad()
    {
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        skipSameProgram_ = true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Isotope";
        info.vendor = "Stephane Schmitz";                  // = plugin.json "manufacturer"
        info.uniqueId = MPC_FOURCC('S', 'k', 'I', 'S');    // = plugin.json "uid"
        info.version = 1100;
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        info.tailSamples = 44100 * 10;                     // the longest release and echoes
        return info;
    }

    static int zone(float v, int n) { return mpc::clamp((int)(v * (float)n), 0, n - 1); }

    int stepsOf(int t) const
    {
        const mpc::Param& p = param(t);
        if (p.kind == mpc::Param::Kind::Choice) return (int)p.choices.size();
        if (p.kind == mpc::Param::Kind::Bool) return 2;
        return 0;
    }

    Settings settings() const
    {
        Settings s;
        auto pc = [this](int i) { return get(i) * 0.01f; };
        for (int o = 0; o < 2; ++o)
        {
            const int b = o == 0 ? kO1Tune : kO2Tune;
            s.tune[o] = pc(b); s.shape[o] = pc(b + 1); s.width[o] = pc(b + 2); s.range[o] = mpc::clamp(getInt(b + 3), 0, 3);
        }
        s.oscMix = pc(kOscMix);
        s.sync = getInt(kSync) == 1;
        s.para = getInt(kPara) == 1;
        s.vcfMode = mpc::clamp(getInt(kVcfMode), 0, 2);
        s.freq = pc(kVcfFreq); s.reso = pc(kVcfReso);
        s.keyTrk = getInt(kKeyTrk) == 1;
        s.modDepth = pc(kModDepth); s.envDepth = pc(kEnvDepth);
        s.noise = pc(kNoise); s.vcaBias = pc(kVcaBias);
        s.lfoRate = pc(kLfoRate); s.lfoShape = pc(kLfoShape);
        s.lfoKeySync = getInt(kLfoKeySync) == 1;
        s.dTime = pc(kDTime); s.dRepeats = pc(kDRepeats); s.dMix = pc(kDMix);
        s.drive = pc(kDrive); s.tone = pc(kTone); s.odLevel = pc(kOdLevel); s.volume = pc(kVolume);
        s.shRate = pc(kShRate); s.shGlide = pc(kShGlide); s.slew = pc(kSlew); s.porta = pc(kPorta);
        s.att1 = pc(kAtt1); s.att2 = pc(kAtt2);
        for (int k = 0; k < 4; ++k) { s.env[0][k] = pc(kEnv1 + k); s.env[1][k] = pc(kEnv2 + k); }
        for (int c = 0; c < kCables; ++c)
        {
            s.cableSrc[c] = getInt(kCable1 + 3 * c);
            s.cableDst[c] = getInt(kCable1 + 3 * c + 1);
            s.cableAmt[c] = pc(kCable1 + 3 * c + 2);
        }
        s.priority = mpc::clamp(getInt(kPriority), 0, 2);
        s.tuneSnap = getInt(kTuneSnap) == 1;
        s.shapeSwitch[0] = getInt(kO1Switch) == 1;
        s.shapeSwitch[1] = getInt(kO2Switch) == 1;
        s.shapeSwitch[2] = getInt(kLfoSwitch) == 1;
        s.lfoSync = getInt(kLfoSync) == 1;
        s.lfoOneShot = getInt(kLfoOneShot) == 1;
        s.retrig = getInt(kRetrig) == 1;
        s.vcfModSrc = mpc::clamp(getInt(kVcfModSrc), 0, 3);
        s.vcfModAmt = pc(kVcfModAmt);
        s.assign = mpc::clamp(getInt(kAssign), 0, 4);
        s.bendRange = mpc::clamp(getInt(kBendRange), 0, 24);
        s.delaySync = getInt(kDelaySync) == 1;
        s.vcaVel = pc(kVcaVel);
        for (int k = 0; k < kFx; ++k)
        {
            s.fxType[k] = mpc::clamp(getInt(kFxBase + 4 * k), 0, isofx::kNumFx - 1);
            s.fxMix[k] = pc(kFxBase + 4 * k + 1);
            s.fxP1[k] = pc(kFxBase + 4 * k + 2);
            s.fxP2[k] = pc(kFxBase + 4 * k + 3);
        }
        s.fxRouting = mpc::clamp(getInt(kFxRouting), 0, kNumRoutings - 1);
        return s;
    }

    Transport transport(const mpc::ProcessContext& ctx) const
    {
        Transport q;
        const mpc::Transport& t = ctx.transport;
        q.playing = t.valid && t.playing;
        q.ppqValid = t.valid && t.ppqValid;
        q.ppq = t.ppqPos;
        q.bpm = t.tempoValid && t.bpm > 1.0 ? t.bpm : 120.0;
        q.ppqPerSample = q.bpm / 60.0 / sr_;
        return q;
    }

    // MIDI CC -> control, by the control's name (README: "MIDI controllers"). The standard "sound controller" numbers
    // where one fits, the rest on numbers the MIDI spec leaves undefined or general purpose. CCs the plugin handles
    // itself (mod wheel, sustain, expression ...) are not in the map. Keep README.md's table in step.
    struct CcMap { int cc; const char* name; };
    static const CcMap* ccMap(int& n)
    {
        static const CcMap map[] = {
            {2, "Cable 8 Level"},
            {3, "OSC1 Tune"},
            {4, "FX1 Param 1"},
            {5, "Porta Time"},
            {7, "Volume"},
            {8, "FX1 Param 2"},
            {9, "OSC1 Shape"},
            {10, "FX2 Param 1"},
            {12, "FX2 Param 2"},
            {13, "FX3 Param 1"},
            {14, "OSC1 Width"},
            {15, "OSC1 Range"},
            {16, "OSC2 Tune"},
            {17, "OSC2 Shape"},
            {18, "OSC2 Width"},
            {19, "OSC2 Range"},
            {20, "OSC Mix"},
            {21, "OSC Sync"},
            {22, "Paraphonic"},
            {23, "VCF Mode"},
            {24, "Key Track"},
            {25, "Mod Depth"},
            {26, "Env Depth"},
            {27, "Noise"},
            {28, "VCA Bias"},
            {29, "LFO Shape"},
            {30, "Env1 Sustain"},
            {31, "Env2 Attack"},
            {70, "FX3 Param 2"},
            {71, "VCF Reso"},
            {72, "Env1 Release"},
            {73, "Env1 Attack"},
            {74, "VCF Freq"},
            {75, "Env1 Decay"},
            {76, "LFO Rate"},
            {79, "FX4 Param 1"},
            {80, "Env2 Decay"},
            {81, "Env2 Sustain"},
            {82, "Env2 Release"},
            {83, "Delay Time"},
            {84, "FX4 Param 2"},
            {85, "Repeats"},
            {86, "Delay Mix"},
            {87, "Drive"},
            {89, "Tone"},
            {90, "OD Level"},
            {91, "FX1 Mix"},
            {92, "FX2 Mix"},
            {93, "FX3 Mix"},
            {95, "FX4 Mix"},
            {102, "S&H Rate"},
            {103, "S&H Glide"},
            {104, "Slew"},
            {105, "Att 1"},
            {106, "Att 2"},
            {107, "VCF Mod Source"},
            {108, "VCF Mod Amount"},
            {109, "Bend Range"},
            {110, "VCA Velocity"},
            {111, "Note Priority"},
            {112, "Tune Snap"},
            {113, "Cable 1 Level"},
            {114, "Cable 2 Level"},
            {115, "Cable 3 Level"},
            {116, "Cable 4 Level"},
            {117, "Cable 5 Level"},
            {118, "Cable 6 Level"},
            {119, "Cable 7 Level"}
        };
        n = (int)(sizeof(map) / sizeof(map[0]));
        return map;
    }
    void buildCcMap()
    {
        ccParam_.fill(-1);
        int n = 0;
        const CcMap* map = ccMap(n);
        for (int k = 0; k < n; ++k)
        {
            for (int i = 0; i < numParams(); ++i)
                if (param(i).name == map[k].name) { ccParam_[(size_t)map[k].cc] = (short)i; break; }
            if (ccParam_[(size_t)map[k].cc] < 0) std::fprintf(stderr, "CC %d: no parameter \"%s\"\n", map[k].cc, map[k].name);
        }
    }

    // A controller moves its control (and the host's screen with it); a switch takes its position from an equal part
    // of 0..127. True if one moved.
    bool controlChange(int cc, int value)
    {
        if (cc < 0 || cc > 127 || ccParam_[(size_t)cc] < 0) return false;
        const int i = ccParam_[(size_t)cc], steps = stepsOf(i);
        const float x = (float)mpc::clamp(value, 0, 127) / 127.0f;
        ccSet_ = true;                       // parameterChanged() treats it as a change from the host: switches snap, readouts follow
        setNormalised(i, steps >= 2 ? (float)zone(x, steps) / (float)(steps - 1) : x);
        ccSet_ = false;
        notify(i);
        ccMoved_ = true;
        return true;
    }

    void midi(const mpc::MidiEvent& m)
    {
        if (m.isController() && controlChange(m.controller(), m.controllerValue())) return;
        if (m.isNoteOn()) engine_.noteOn(m.note(), (float)m.velocity() / 127.0f);
        else if (m.isNoteOff()) engine_.noteOff(m.note());
        else if (m.isPitchBend()) engine_.setBend((float)m.pitchBend() / 8192.0f);
        else if (m.isAllNotesOff()) engine_.allNotesOff();
        else if (m.isController() && m.controller() == 1) engine_.setWheel((float)m.controllerValue() / 127.0f);
        else if (m.isController() && m.controller() == 64) engine_.setSustain(m.controllerValue() >= 64);
        else if (m.isAftertouch()) engine_.setAftertouch((float)(m.data[1] & 0x7F) / 127.0f);
        else if (m.status() == 0xA0) engine_.setAftertouch((float)(m.data[2] & 0x7F) / 127.0f);   // pads' pressure
        else if (m.isProgramChange()) selectProgram(m.data[1]);
    }

    // program k's values to every parameter but the program itself and the lights, told to the host
    void applyProgram(int k)
    {
        if (k < 0 || k >= (int)programValues_.size()) return;
        const auto& v = programValues_[(size_t)k];
        for (int i = 0; i < kNumParams; ++i)
        {
            if (i == kProgram || i == kProgramView || i == kLfoLight || i == kShLight || i == kBendRange || i == kLearnBlock) continue;
            mirror(i, param(i).toNormalised(v[(size_t)i]), true);
        }
        mirror(kProgramView, (float)k / (float)(kNumPrograms - 1), true);
    }

    void notify(int i) { notify_[(size_t)(i >> 5)].fetch_or(1u << (i & 31), std::memory_order_relaxed); }
    void mirror(int i, float n, bool tell)
    {
        if (std::fabs(getNormalised(i) - n) < 1e-6f) return;
        setNormalised(i, n);
        if (tell) notify(i);
    }
    void tellHost()
    {
        const bool block = getInt(kLearnBlock) == BlockAll;          // what is held back is told when the block ends
        for (int w = 0; w < (int)notify_.size(); ++w)
        {
            uint32_t mask = ~0u;
            if (block)
            {
                mask = 0;
                for (int l : {(int)kLfoLight, (int)kShLight}) if (l >> 5 == w) mask |= 1u << (l & 31);   // (their going out)
            }
            for (uint32_t bits = notify_[(size_t)w].fetch_and(~mask, std::memory_order_relaxed) & mask; bits != 0; bits &= bits - 1)
            {
                const int i = w * 32 + __builtin_ctz(bits);
                trace_.add(mttrace::Automate, i, getNormalised(i), true);
                notifyHostParameterChanged(i);
            }
        }
    }

    Engine engine_;
    double sr_ = 44100.0;
    std::array<float, kNumParams> defaults_{};
    std::array<std::string, kNumParams> units_{};
    std::vector<std::array<float, kNumParams>> programValues_;
    std::vector<float> scratch_ = std::vector<float>(4096, 0.0f);   // the right channel when the host gives one only
    bool built_ = false, skipSameProgram_ = false, inAudio_ = false;
    int sinceLight_ = 0;
    std::atomic<int> mirroring_{0};
    std::array<short, 128> ccParam_{};
    bool ccMoved_ = false, ccSet_ = false;                 // a CC moved a control: the block's settings are read again
    std::array<std::atomic<uint32_t>, (kNumParams + 31) / 32> notify_{};
    mttrace::Trace trace_;
};

}  // namespace

// ---------------------------------------------------------------------------------------------
// Entry point. The framework's dispatcher does everything but: a program is a factory program of the PROGRAM
// parameter (the values it sets are told to the host), and a project's state loads with nothing following until
// it is all in.
// ---------------------------------------------------------------------------------------------
static VstIntPtr isotopeDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Isotope* p = static_cast<Isotope*>(static_cast<mpc::Plugin*>(e->object));
    if (p != nullptr)
    {
        switch (opcode)
        {
            case effSetProgram:
                p->selectProgram((int)value);
                return 0;
            case effGetProgram:
                return p->programIndex();
            case effGetProgramName:
                mpc::copyString(static_cast<char*>(ptr), kVstMaxProgNameLen + 1, p->programNameOf(p->programIndex()));
                return 0;
            case effSetChunk:
            {
                p->beginLoad();
                const VstIntPtr r = mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
                p->endLoad();
                return r;
            }
            default:
                break;
        }
    }
    return mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
}

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;
    AEffect* e = mpc::detail::createEffect(new Isotope(), host);
    if (e != nullptr) e->dispatcher = &isotopeDispatcher;
    return e;
}
