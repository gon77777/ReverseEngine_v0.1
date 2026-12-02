#pragma once

// ReverseEngine - segment reverse DSP core (JUCE-independent, plain C++17)
//
// Behaviour follows the reproduction spec (GlitchEngine_Spec v0.11):
//  - Input is recorded continuously into a 4-second ring buffer per channel.
//  - Every L samples (segment boundary) the most recent L samples are captured
//    and reversed, then played back over the next L samples with a
//    linear-interpolating reader.  Segments are back-to-back: with Trigger
//    Type "All" the whole output is reversed audio (no dry gaps).
//  - 10 ms linear crossfades join the reversed playback to the underlay
//    signal at the head and tail of every segment.
//  - Underlay ("base") signal (spec 2.7 step 1):
//        Time Align on : the input delayed by L samples (so the reversed
//                        segment lands on top of the very span it was cut from)
//        Time Align off: the raw input
//  - Trigger Type: All / Alternating / Random (CRT rand() < 0x2aaa, ~1/3).
//  - Trigger Mode: Milliseconds / Note Value / Trigger on Level.
//    Level detection: square -> one-pole smoothing (100 ms) -> sqrt * sqrt(2),
//    threshold = 10^(dB/20).
//  - Time Align: reported latency = Max Size (ms modes) or the current beat
//    length (Note Value).  The underlay already supplies L samples of delay;
//    two fractional delay stages (250 ms read smoothing) pad the remainder
//    (latency - L) so that, once settled, the total equals the reported latency.
//  - Mix: equal-power (cos/sin) crossfade, one-pole smoothed (2 ms).
//  - Stuck: at the next segment boundary, stop capturing and keep replaying
//    the held segment.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace reverseengine
{

// Beat fractions for the 13 Size Beats choices (index 7 = 1/4 note = default).
inline constexpr double kBeatFractions[13] = {
    1.0 / 6.0, 0.25, 0.375,   // 1/16 trip, 1/16, 1/16 dot
    1.0 / 3.0, 0.5,  0.75,    // 1/8 trip, 1/8, 1/8 dot
    2.0 / 3.0, 1.0,  1.5,     // 1/4 trip, 1/4, 1/4 dot
    4.0 / 3.0, 2.0,  3.0,     // 1/2 trip, 1/2, 1/2 dot
    4.0                       // 1 bar
};

// (min, max) seconds per Max Size choice: 500ms / 1 sec / 2 sec.
inline constexpr double kTimeRanges[3][2] = {
    { 0.02, 0.5 }, { 0.02, 1.0 }, { 0.02, 2.0 }
};

// Spec leaves the initial Alternating phase open (2.7: only "the flag is set on
// transport reset" is known).  true  = first segment is reversed,
//                              false = first segment passes through.
inline constexpr bool kAlternatingStartsReversed = true;

inline constexpr double kRingSeconds   = 4.0;
inline constexpr double kDelayMaxSec   = 4.5;

struct Params
{
    float size = 0.5f;          // 0..1 normalised
    int   sizeBeats = 7;        // 0..12
    float triggerLevelDb = -10.0f; // -45..0
    int   triggerType = 0;      // 0=All 1=Alternating 2=Random
    int   triggerMode = 1;      // 0=Milliseconds 1=Note Value 2=Trigger on Level
    int   maxSize = 1;          // 0..2
    bool  timeAlign = true;
    float mix = 100.0f;         // 0..100
    bool  stuck = false;
    double bpm = 120.0;
};

//------------------------------------------------------------------------------
// Fractional delay with a one-pole smoothed read position.
class FractionalDelay
{
public:
    void prepare (double sampleRate, double maxDelaySeconds)
    {
        const int len = (int) std::ceil (sampleRate * maxDelaySeconds) + 4;
        buffer.assign ((size_t) len, 0.0f);
        writePos = 0;
        currentDelay = targetDelay = 0.0;
        snapPending = true;
        smoothCoeff = 1.0 - std::exp (-1.0 / (0.250 * sampleRate)); // 250 ms
    }

    // Clears the audio and makes the next setDelaySamples() jump (not glide).
    void reset()
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        writePos = 0;
        snapPending = true;
    }

    void setDelaySamples (double d)
    {
        const double maxD = (double) buffer.size() - 2.0;
        targetDelay = std::min (std::max (d, 0.0), maxD);
        if (snapPending) { currentDelay = targetDelay; snapPending = false; }
    }

    float process (float x)
    {
        currentDelay += (targetDelay - currentDelay) * smoothCoeff;
        if (std::fabs (targetDelay - currentDelay) < 1.0e-3) currentDelay = targetDelay;

        buffer[(size_t) writePos] = x;
        const int len = (int) buffer.size();
        double readPos = (double) writePos - currentDelay;
        if (readPos < 0.0) readPos += (double) len;
        int i0 = (int) readPos;
        if (i0 >= len) i0 -= len;
        const int i1 = (i0 + 1 >= len) ? 0 : i0 + 1;
        const float frac = (float) (readPos - (double) i0);
        const float y = buffer[(size_t) i0] * (1.0f - frac) + buffer[(size_t) i1] * frac;
        if (++writePos >= len) writePos = 0;
        return y;
    }

private:
    std::vector<float> buffer;
    int writePos = 0;
    double currentDelay = 0.0, targetDelay = 0.0, smoothCoeff = 1.0;
    bool snapPending = true;
};

//------------------------------------------------------------------------------
// Trigger Type "Random": the original calls the CRT rand() (0..32767) once per
// channel and starts a segment when rand() < 0x2aaa (10922/32768 ~ 1/3).
// Other CRTs have a different RAND_MAX (macOS/glibc: 2^31-1), so the value is
// rescaled to the 15-bit range to keep the probability at 1/3 everywhere.
// Like the original: global CRT state, unseeded, drawn independently per channel
// (L and R may therefore pick different segments).
inline int crtRand15()
{
    const long long r = (long long) std::rand();
    return (int) ((r * 32768LL) / ((long long) RAND_MAX + 1LL));
}
inline constexpr int kRandomThreshold = 0x2aaa;

// Per-block constants derived from Params (computed once per block).
struct BlockCtx
{
    int    L = 1;               // segment length in samples (already clamped)
    double thresholdSq = 0.0;   // (10^(dB/20))^2
    bool   timeAlign = true;
    bool   stuck = false;
    int    triggerType = 0;
    int    triggerMode = 1;
};

struct Frame
{
    float wet;   // segment-processed signal (what goes through delay A as "wet")
    float dry;   // underlay signal (what the Mix dry path uses)
};

//------------------------------------------------------------------------------
class SegmentChannel
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        ring.assign ((size_t) (kRingSeconds * sr) + 4, 0.0f);   // always recording
        segment.assign (ring.size(), 0.0f);
        envCoeff   = 1.0 - std::exp (-1.0 / (0.100 * sr));      // detector 100 ms
        delayCoeff = 1.0 - std::exp (-1.0 / (0.250 * sr));      // same as delay stages
        fadeLen = std::max (1, (int) std::round (0.010 * sr));  // 10 ms fades
        resetFull();
    }

    // Partial reset: segment state + detector (keeps the ring history).
    void reset()
    {
        playing = false;
        hasSegment = false;
        segmentLen = 0;
        readPos = 0.0;
        posInSegment = 0;
        sinceStart = 0;
        alternating = kAlternatingStartsReversed;
        reverseActive = true;
        env = 0.0;
    }

    // Full reset: also clears the ring buffer.
    void resetFull()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (segment.begin(), segment.end(), 0.0f);
        ringWrite = 0;
        snapUnderlay = true;
        reset();
    }

    Frame process (float input, const BlockCtx& c)
    {
        const int ringSize = (int) ring.size();

        // Always record.
        const int w = ringWrite;                 // index of the current sample
        ring[(size_t) w] = input;
        if (++ringWrite >= ringSize) ringWrite = 0;

        // Level detector: square -> one-pole -> sqrt * sqrt(2); compared in the
        // squared domain (level^2 = 2 * env).
        env += envCoeff * ((double) input * (double) input - env);
        if (env < 1.0e-27) env = 0.0;                    // denormal guard
        const bool triggered = (2.0 * env) > c.thresholdSq;

        const int L = c.L;
        currentL = L;

        // Underlay: raw input, or input delayed by L.  The delay is glided with the
        // same 250 ms constant as the delay stages, so underlay + stages settle at
        // exactly the reported latency (they are not exactly constant mid-glide).
        const double ulTarget = c.timeAlign ? (double) L : 0.0;
        if (snapUnderlay || c.timeAlign != lastTimeAlign)
        {
            underlayDelay = ulTarget;
            snapUnderlay = false;
            lastTimeAlign = c.timeAlign;
        }
        else
        {
            underlayDelay += (ulTarget - underlayDelay) * delayCoeff;
            if (std::fabs (ulTarget - underlayDelay) < 1.0e-3) underlayDelay = ulTarget;
        }
        float base = input;
        if (underlayDelay > 0.0)
        {
            double rp = (double) w - underlayDelay;
            if (rp < 0.0) rp += (double) ringSize;
            int i0 = (int) rp;
            if (i0 >= ringSize) i0 -= ringSize;
            const int i1 = (i0 + 1 >= ringSize) ? 0 : i0 + 1;
            const float fr = (float) (rp - (double) i0);
            base = ring[(size_t) i0] * (1.0f - fr) + ring[(size_t) i1] * fr;
        }

        // Segment boundary: L samples since the previous start.  The counter keeps
        // running during playback, so segments follow each other without gaps.
        ++sinceStart;
        if (! playing && sinceStart >= L)
        {
            const bool go = (c.triggerMode != 2) || triggered; // Level: wait for a hit
            if (go)
                beginSegment (c, w);
        }

        float out = base;
        if (playing)
        {
            if (reverseActive)
            {
                const float wet = readSegment();
                const int fade = std::max (1, std::min (fadeLen, L / 2));
                float g = 1.0f;
                if (posInSegment < fade) g = (float) posInSegment / (float) fade;
                if (L - posInSegment < fade)
                    g = std::min (g, (float) (L - posInSegment) / (float) fade);
                out = base * (1.0f - g) + wet * g;
            }
            readPos += step();
            ++posInSegment;
            if (posInSegment >= L)
            {
                playing = false;
                alternating = ! alternating;   // toggles at every segment completion
            }
        }
        return { out, base };
    }

private:
    // Step correction so playback spans the *current* segment length even when
    // the length changed after capture (approximation of F0097).
    double step() const
    {
        return currentL > 0 ? (double) segmentLen / (double) currentL : 1.0;
    }

    float readSegment() const
    {
        if (segmentLen <= 0) return 0.0f;
        const double rp = std::min (readPos, (double) segmentLen - 1.0);
        const int i0 = (int) rp;
        const int i1 = std::min (i0 + 1, segmentLen - 1);
        const float frac = (float) (rp - (double) i0);
        return segment[(size_t) i0] * (1.0f - frac) + segment[(size_t) i1] * frac;
    }

    void beginSegment (const BlockCtx& c, int w)
    {
        const int L = c.L;
        const int ringSize = (int) ring.size();

        // Stuck: keep the held segment instead of capturing a new one.
        if (! (c.stuck && hasSegment))
        {
            // Most recent L samples, oldest first: indices w-L+1 .. w.
            for (int i = 0; i < L; ++i)
            {
                int src = w - L + 1 + i;
                if (src < 0) src += ringSize;
                segment[(size_t) i] = ring[(size_t) src];
            }
            std::reverse (segment.begin(), segment.begin() + L);   // no window
            segmentLen = L;
            hasSegment = true;
        }

        switch (c.triggerType)
        {
            case 1:  reverseActive = alternating; break;                               // Alternating
            case 2:  reverseActive = (crtRand15() < kRandomThreshold); break;          // Random, ~1/3
            default: reverseActive = true; break;                                      // All
        }

        readPos = 0.0;
        posInSegment = 0;
        sinceStart = 1;          // this sample is the first of the new segment
        playing = true;
    }

    double sampleRate = 44100.0;
    std::vector<float> ring, segment;
    int ringWrite = 0;
    int segmentLen = 0, currentL = 0;
    double readPos = 0.0;
    int posInSegment = 0, sinceStart = 0;
    bool playing = false, hasSegment = false;
    bool alternating = kAlternatingStartsReversed, reverseActive = true;
    double env = 0.0, envCoeff = 1.0;
    double underlayDelay = 0.0, delayCoeff = 1.0;
    bool snapUnderlay = true, lastTimeAlign = true;
    int fadeLen = 441;
};

//------------------------------------------------------------------------------
class Engine
{
public:
    void prepare (double sr, int numChannels)
    {
        sampleRate = sr;
        const size_t n = (size_t) std::max (1, numChannels);
        channels.assign (n, SegmentChannel{});
        delayA.assign (n, FractionalDelay{});
        delayADry.assign (n, FractionalDelay{});
        delayB.assign (n, FractionalDelay{});
        for (auto& c : channels)  c.prepare (sr);
        for (auto& d : delayA)    d.prepare (sr, kDelayMaxSec);
        for (auto& d : delayADry) d.prepare (sr, kDelayMaxSec);
        for (auto& d : delayB)    d.prepare (sr, kDelayMaxSec);
        mixCoeff = 1.0 - std::exp (-1.0 / (0.002 * sr)); // 2 ms
        mixInit = true;
    }

    void resetFull()
    {
        for (auto& c : channels)  c.resetFull();
        for (auto& d : delayA)    d.reset();
        for (auto& d : delayADry) d.reset();
        for (auto& d : delayB)    d.reset();
        mixInit = true;
    }

    void resetPartial()
    {
        for (auto& c : channels) c.reset();
    }

    // Longest segment that fits into the capture ring.
    int maxSegmentSamples() const { return std::max (1, (int) (kRingSeconds * sampleRate)); }

    int segmentLengthSamples (const Params& p) const
    {
        double samples;
        if (p.triggerMode == 1)
        {
            const double bpm = (std::isfinite (p.bpm) && p.bpm > 1.0) ? p.bpm : 120.0;
            samples = (60.0 / bpm) * sampleRate * kBeatFractions[clampi (p.sizeBeats, 0, 12)];
        }
        else
        {
            const auto& r = kTimeRanges[clampi (p.maxSize, 0, 2)];
            const double s = std::min (std::max ((double) p.size, 0.0), 1.0);
            samples = (r[0] + s * (r[1] - r[0])) * sampleRate;
        }
        return clampi ((int) std::llround (samples), 1, maxSegmentSamples());
    }

    int latencySamples (const Params& p) const
    {
        if (! p.timeAlign) return 0;
        if (p.triggerMode == 1) return segmentLengthSamples (p);
        return (int) std::llround (kTimeRanges[clampi (p.maxSize, 0, 2)][1] * sampleRate);
    }

    // io: one pointer per channel, processed in place.
    void process (float* const* io, int numChannels, int numSamples, const Params& p)
    {
        const int n = std::min (numChannels, (int) channels.size());
        if (n <= 0) return;

        BlockCtx c;
        c.L = segmentLengthSamples (p);
        const double thr = std::pow (10.0, (double) p.triggerLevelDb * 0.05);
        c.thresholdSq = thr * thr;
        c.timeAlign = p.timeAlign;
        c.stuck = p.stuck;
        c.triggerType = clampi (p.triggerType, 0, 2);
        c.triggerMode = clampi (p.triggerMode, 0, 2);

        // Underlay supplies L samples of delay; the stages pad the rest.
        const int latency = latencySamples (p);
        const double pad = p.timeAlign ? (double) std::max (0, latency - c.L) : 0.0;
        const double dA = pad * 0.5, dB = pad - dA;
        for (int ch = 0; ch < n; ++ch)
        {
            delayA[(size_t) ch].setDelaySamples (dA);
            delayADry[(size_t) ch].setDelaySamples (dA);
            delayB[(size_t) ch].setDelaySamples (dB);
        }

        const double mixTarget = (double) std::min (std::max (p.mix, 0.0f), 100.0f) * 0.01;
        if (mixInit) { mixCurrent = mixTarget; mixInit = false; gainsMix = -1.0; }

        for (int i = 0; i < numSamples; ++i)
        {
            // One smoothed Mix value per sample, shared by every channel.
            mixCurrent += (mixTarget - mixCurrent) * mixCoeff;
            if (std::fabs (mixTarget - mixCurrent) < 1.0e-6) mixCurrent = mixTarget;
            if (mixCurrent != gainsMix)
            {
                gainsMix = mixCurrent;
                if (mixCurrent <= 0.0)      { gDry = 1.0f; gWet = 0.0f; }
                else if (mixCurrent >= 1.0) { gDry = 0.0f; gWet = 1.0f; }
                else
                {
                    const double a = mixCurrent * 1.5707963267948966;   // equal power
                    gDry = (float) std::cos (a);
                    gWet = (float) std::sin (a);
                }
            }

            for (int ch = 0; ch < n; ++ch)
            {
                const Frame f = channels[(size_t) ch].process (io[ch][i], c);
                const float wet = delayA[(size_t) ch].process (f.wet);
                const float dry = delayADry[(size_t) ch].process (f.dry);
                io[ch][i] = delayB[(size_t) ch].process (dry * gDry + wet * gWet);
            }
        }
    }

private:
    static int clampi (int v, int lo, int hi) { return std::min (std::max (v, lo), hi); }

    double sampleRate = 44100.0;
    std::vector<SegmentChannel> channels;
    std::vector<FractionalDelay> delayA, delayADry, delayB;
    double mixCurrent = 1.0, mixCoeff = 1.0, gainsMix = -1.0;
    float gDry = 0.0f, gWet = 1.0f;
    bool mixInit = true;
};

} // namespace reverseengine
