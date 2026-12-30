# Isotope

A paraphonic, semi-modular analogue-style synthesizer for Akai MPC standalone hardware (an instrument, VST2, built
with the MPC Plugin SDK). Its panel follows the layout of a well-known semi-modular desktop synthesizer (the
Behringer Neutron):
- two oscillators with their wave and octave lights, OSC MIX, sync and paraphonic keys;
- the multimode filter, noise and VCA bias, the LFO with its ring of lights;
- delay, overdrive, two envelopes, output, sample & hold, slew and the attenuators;
- the 56-jack patch bay.

The DSP, the drawings, the lettering and the emblem are original; no maker's name or logo is on the panel.

![The panel](preview/01_panel.png)
![The oscillators and the filter](preview/02_osc_vcf.png)
![The patch bay](preview/05_patch1_4.png)

## The sound

- **OSC 1 and 2**: SHAPE morphs from sine through triangle, saw and square to tone mod (a saw less a pulse: a saw
  with a step that WIDTH moves). WIDTH sets the pulse from 50 % to 3 %; the LFO moves it through ATT 2 (a
  default connection, as on the hardware). RANGE is 32', 16' or 8'; WIDE lights all three, and TUNE then reaches
  ±10 octaves (else ±1 octave).
- **The oscillators are band-limited**: every jump and every corner is smoothed at its exact time by a band-limited
  step or ramp. That includes sync restarts, a pulse edge moving across the wave and a switched shape. The voice
  runs at twice the sample rate. A 3.7 kHz saw, square or tone mod aliases at -93 to -100 dB, a narrow pulse at
  -85 dB, and a synced OSC 2 at -81 dB.
- **Drift**: each oscillator wanders by about a cent, slowly.
- **OSC SYNC**: OSC 1 restarts OSC 2. **PARAPHONIC**: with two keys held, each oscillator plays one of them
  (NOTE PRIORITY on SETUP: last, low or high).
- **VCF**: a 12 dB state-variable filter, LP, BP or HP (VCF 2 on the patch bay gives the complement: HP for LP).
  - The resonance sings, then self-oscillates in a sine over about 92 %, in tune with KEY TRK (within 0.2 %).
  - ENV DEPTH (envelope 2) and MOD DEPTH (the LFO, or what FREQ MOD receives) are bipolar.
  - The filter is clean at ordinary levels and bends softly when driven hard.
- **OVERDRIVE**: an asymmetric soft clip with antiderivative anti-aliasing, at twice the rate. At DRIVE 0 it is
  all but clean; turned up, the sound grows denser. TONE tilts from warm to bright; LEVEL sets the output.
- **VCA**: envelope 1 (or VCA CV), VCA BIAS opens it without a key; VCA VELOCITY (FX · OUT page) adds velocity.
- **ENVELOPES**: two ADSRs. The attack reaches 0.5 ms to 10 s, decay and release 2 ms to 15 s.
- **LFO**: 0.01 Hz to 10 kHz, band-limited too, its SHAPE morphing through sine, triangle, saw, square and reverse
  saw. KEY SYNC restarts it with each key. On SETUP:
  - LFO CLOCK MPC: RATE picks a division of the bar (4/1 to 1/64, as the hardware's MIDI clock divisions) and
    the LFO follows the MPC's bars while it plays;
  - ONE SHOT: one cycle per key.
- **DELAY**: a bucket-brigade model, 24 to 640 ms. Its bandwidth falls as the time grows; each repeat is darker;
  TIME glides, so the pitch bends while it turns. REPEATS past about 85 % goes over one and keeps building,
  softly clipped. DELAY CLOCK MPC (SETUP) makes TIME a note value (1/32 to 1/2, dotted and triplet).
- **EFFECTS (F5)**: after the delay, four slots with the 38 effect types of Noema (same author), in stereo:
  - each slot has a TYPE, a MIX and two parameters; ROUTING joins them as 1>2>3>4, 1+2>3>4, 1>2 + 3>4 or all four
    side by side;
  - **Reverbs** (P1 decay, P2 tone): Hall, Plate, Room, Deep Verb, Ambience, Vintage Room, Chamber, Rich Plate,
    Gated Verb, Reverse Verb, and Chorus Verb, Delay Verb, Flange Verb, Mod Dly Verb;
  - **Delays** on the MPC's tempo (P1 the note value, P2 feedback): Delay, Ping-Pong, 3-Tap Delay, 4-Tap Delay,
    Decimator Dly; and Tape Echo (60-700 ms, wow and flutter);
  - **Modulation**: Chorus, Ensemble, Dimension, Flanger, Phaser, Mood Filter, Rotary, Auto Pan;
  - **Pitch**: Dual Pitch, Vintage Pitch;
  - **Processing**: EQ, Enhancer, Compressor, Multi Dist, Amp, Stereo Width, Noise Gate, Drive.
- **SAMPLE & HOLD** (noise, or S&H IN; its RATE or S&H CLOCK), GLIDE; **SLEW**; **PORTA TIME**; **ATT 1** (with
  ATT 1 CV; with nothing in ATT 1 IN it passes +5 V, a manual offset) and **ATT 2**.

## The patch bay

Eight cables (F3), each a source (one of the 24 outputs), a destination (one of the 32 inputs) and a LEVEL (±100 %).
- Their plugs show in the jacks on PANEL and on the patch pages.
- LEVEL has an audio taper (the gain is its square), so small amounts such as a vibrato are easy to set.
- A cable into an input that has a default connection replaces it, as a jack does:
  - VCF IN (the oscillators and noise);
  - FREQ MOD (the LFO);
  - PW 1 / PW 2 (ATT 2);
  - OD IN (VCF 1);
  - VCA IN (the overdrive) and VCA CV (envelope 1);
  - DELAY IN (the VCA);
  - E.GATE 1 / 2 (the keys);
  - S&H IN (noise), S&H CLOCK (its RATE);
  - ATT 2 IN (the LFO).
- The voltages:
  - pitch inputs take 1 V per octave;
  - the LFO swings ±5 V, the envelopes 0 to 5 V;
  - SHAPE, PW, RES and DELAY TIME move their knob by a fifth of its turn per volt.
- ASSIGN carries OSC 1 or OSC 2's pitch, velocity, the mod wheel or aftertouch (SETUP).

## Pages

| Key | Page | Q-Links (four at a time) |
|---|---|---|
| F1 | PANEL: the whole front panel, the cables' plugs, the program | the oscillators, the filter, LFO and delay, envelope 1 |
| F2 | OSC · VCF: OSC 1, OSC 2, the mix and keys, the filter (its modes and KEY TRK at the row's end) | each row |
| F2 again | ENV · LFO: the envelopes, the LFO (its waves, its clock), S&H, slew and portamento | each row |
| F2 a third time | FX · OUT: the delay, the overdrive and volume, VCA bias, velocity, the attenuators | each row |
| F3 | PATCH 1-4, PATCH 5-8 (F3 again): the cables by the patch bay | each cable's from, to, level |
| F4 | SETUP: note priority, retrigger, tune snap, the filter's MIDI modulation, ASSIGN, the shapes blended or switched, the clocks, one shot, bend range, the program | blocks of four |
| F5 | EFFECTS: the four slots, the routing | each slot's type, mix, parameters |

On PANEL:
- touch a wave light, an octave light, a filter mode light or an LFO wave light to choose it;
- touch RANGE or MODE to give it the Q-Link (the hardware steps them);
- touch the program's name to choose one.

## Programs

57 programs set the whole synth, its cables, its settings and the effects (not the bend range); 26 of them use the
effects (reverbs on the pads and leads, chorus and ensemble on the saws, a rotary on the organ, rooms on the drums):
- **Basses**: ISOTOPE BASS, SUB BASS, ACID LINE, DETUNE SAWS, SYNC BASS, REESE, RUBBER BASS, DIRTY SQUARE, PLUCK BASS,
  WOBBLE BASS.
- **Leads**: SOLO SAW, SYNC LEAD, SCREAMER, FIFTH LEAD, WHISTLE (the filter alone, self-oscillating), TONE MOD LEAD,
  WHEEL VIBRATO (the mod wheel through ATT 1's CV), GLIDE SQUARE, THIN PULSE.
- **Paraphonic and keys**: PARA STRINGS, PARA ORGAN, DUO PLUCK, BBD CHORUS PAD (the LFO on the delay's time),
  ELECTRIC KEYS, SYNTH BRASS, HOLLOW BAND.
- **Drums**: ANALOG KICK, SNARE, HI-HAT, ANALOG TOM, ZAP, COWBELL.
- **The patch bay and modulation**:
  - S&H BUBBLES, S&H MELODY, SLEW STEPS (sample & hold through the slew), SCI-FI GURGLE;
  - FM BELL (the LFO at audio rate on OSC 1), RING TONES (the LFO amplitude-modulating through ATT 1);
  - SHAPE MORPH (envelope 2 on both shapes), PWM DREAM;
  - NOTCH SWEEP (VCF 1 + VCF 2 summed into the overdrive);
  - TRANCE GATE (the LFO gating through ATT 1), LASER ONE SHOT;
  - VELO FILTER, WHEEL WAH.
- **Effects and atmospheres**: DUB ECHO, INFINITE ECHO, BBD WARBLE, DRONE (VCA BIAS), SIREN, WIND, TALKING BP.
- **On the MPC's tempo**: STEP FILTER (the LFO clocking the sample & hold), DOTTED PLUCK, TRIPLET WOBBLE, SLOW SWEEP
  PAD.

INIT comes last. The programs are levelled to the same loudness: their loudest 100 ms are within 5 dB.

## MIDI controllers

Isotope answers MIDI CC messages: the control moves on screen and in the sound, and the MPC's parameter display follows. A
switch takes its position from an equal part of 0 to 127. Where the MIDI specification has a standard number for the
job, Isotope uses it (5 portamento time, 7 volume, 71 resonance, 74 cutoff, 73/75/72 envelope 1 attack/decay/release, 76 LFO rate, 91, 92, 93 and 95 the four effect mixes); the other controls sit on numbers it leaves undefined or general purpose.

| CC | Control | | CC | Control |
|---|---|---|---|---|
| 2 | Cable 8 Level | | 76 | LFO Rate |
| 3 | OSC1 Tune | | 79 | FX4 Param 1 |
| 4 | FX1 Param 1 | | 80 | Env2 Decay |
| 5 | Porta Time | | 81 | Env2 Sustain |
| 7 | Volume | | 82 | Env2 Release |
| 8 | FX1 Param 2 | | 83 | Delay Time |
| 9 | OSC1 Shape | | 84 | FX4 Param 2 |
| 10 | FX2 Param 1 | | 85 | Repeats |
| 12 | FX2 Param 2 | | 86 | Delay Mix |
| 13 | FX3 Param 1 | | 87 | Drive |
| 14 | OSC1 Width (switch) | | 89 | Tone |
| 15 | OSC1 Range (switch) | | 90 | OD Level |
| 16 | OSC2 Tune | | 91 | FX1 Mix |
| 17 | OSC2 Shape | | 92 | FX2 Mix |
| 18 | OSC2 Width (switch) | | 93 | FX3 Mix |
| 19 | OSC2 Range (switch) | | 95 | FX4 Mix |
| 20 | OSC Mix | | 102 | S&H Rate |
| 21 | OSC Sync (switch) | | 103 | S&H Glide |
| 22 | Paraphonic (switch) | | 104 | Slew |
| 23 | VCF Mode (switch) | | 105 | Att 1 |
| 24 | Key Track (switch) | | 106 | Att 2 |
| 25 | Mod Depth | | 107 | VCF Mod Source (switch) |
| 26 | Env Depth | | 108 | VCF Mod Amount |
| 27 | Noise | | 109 | Bend Range |
| 28 | VCA Bias | | 110 | VCA Velocity |
| 29 | LFO Shape | | 111 | Note Priority (switch) |
| 30 | Env1 Sustain | | 112 | Tune Snap (switch) |
| 31 | Env2 Attack | | 113 | Cable 1 Level |
| 70 | FX3 Param 2 | | 114 | Cable 2 Level |
| 71 | VCF Reso | | 115 | Cable 3 Level |
| 72 | Env1 Release | | 116 | Cable 4 Level |
| 73 | Env1 Attack | | 117 | Cable 5 Level |
| 74 | VCF Freq | | 118 | Cable 6 Level |
| 75 | Env1 Decay | | 119 | Cable 7 Level |

Also, as before: the mod wheel (CC 1), sustain (CC 64), pitch bend, aftertouch, program change and all notes off. Controls not in the table (the program, the patch bay's sources and destinations, the effects' types, the
sequencer's buttons) are for the MPC's own automation.

## Differences from the hardware

- Eight cables at a time (the hardware takes as many as it has jacks), each with its own LEVEL.
- The hardware's hidden settings (held keys, its app) are on SETUP; poly chain, MIDI channel and calibration are
  not there.
- An audio input is not there (VCF IN and the others take the patch bay's own signals).
- The synthesizer is mono, as the hardware; the effects after it are stereo.

## Building and testing

```
python3 tools/build.py      # the native build, the parameter check, the skin, the MPC builds, the validator
sh tests/run.sh             # every program, tuning, aliasing, the filter, paraphonic, envelopes, LFO, delay, the patch bay
```

- `tools/make_skin.py` draws the pages.
- `tests/params.lock` keeps the parameters' numbers: new parameters go at the end.
- `build/tests/plugin_test build/native/isotope.so --levels > src/program_levels.h` levels the programs again.

## Changes

**Unreleased**
- MIDI LEARN BLOCK (SETUP): the LFO and S&H lights are parameters told to the MPC, and its MIDI Learn took them
  for the control being learned. LIGHTS (the default) keeps them dark and silent; ALL tells the MPC nothing at all
  until it is turned off (a program's values reach the screen then); OFF is as before.

**1.1.0**
- MIDI CC control: 68 controllers move the panel's knobs and switches, with the standard numbers where the MIDI specification has one. The screen and the MPC's parameter display follow. See "MIDI controllers".
- A CC that arrives in the middle of an audio buffer takes effect at once, not at the next buffer.
- The parameters are unchanged (same numbers): projects saved with earlier versions load as they were.

Earlier versions: see the GitHub releases.

## Licence

GPL-3.0-only. Copyright (C) 2026 Stephane Schmitz. `src/fx.h` comes from Noema and `src/fx_blocks.h` from Rack-95
(same author, same licence).
