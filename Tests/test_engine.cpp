// Behavioural tests for the rewritten engine (no JUCE needed).
#include "../Source/Engine.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
using namespace reverseengine;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...) do { if (cond) { ++g_pass; } else { ++g_fail; std::printf("  FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double SR = 48000.0;

static std::uint32_t rs = 12345u;
static float noise() { rs = rs * 1664525u + 1013904223u; return ((rs >> 8) * (1.0f / 8388608.0f)) - 1.0f; }

static void run (Engine& e, const Params& p, std::vector<float>& l, std::vector<float>& r, int block)
{
    const int N = (int) l.size();
    for (int pos = 0; pos < N; pos += block)
    {
        const int n = std::min (block, N - pos);
        float* io[2] = { l.data() + pos, r.data() + pos };
        e.process (io, 2, n, p);
    }
}
static Engine make() { Engine e; e.prepare (SR, 2); e.resetFull(); return e; }

static Params noteParams (int beats = 1) // 1 = 1/16 @120 -> L = 6000
{
    Params p; p.triggerMode = 1; p.sizeBeats = beats; p.bpm = 120; p.timeAlign = false;
    p.mix = 100; p.triggerType = 0; return p;
}

// 1. All: gapless reversal, exact sample mapping --------------------------------
static void testAllGapless()
{
    std::printf("All: gapless reversal\n");
    Engine e = make(); Params p = noteParams();
    const int L = e.segmentLengthSamples (p); // 6000
    const int N = L * 10;
    std::vector<float> in (N), l, r;
    for (int i = 0; i < N; ++i) in[i] = (float) (i + 1) * 1e-5f;
    l = r = in; run (e, p, l, r, 512);
    CHECK (L == 6000, "L=%d", L);
    int bad = 0, checked = 0;
    for (int k = 1; k < 10; ++k)
    {
        const int s = k * L - 1;                       // segment start sample
        for (int j = 480; j < L - 480; ++j)            // skip the 10 ms fades
        {
            const int n = s + j; if (n >= N) break;
            ++checked;
            if (std::fabs (l[n] - in[s - j]) > 1e-6f) ++bad;
            if (std::fabs (r[n] - l[n]) > 0.0f) ++bad;
        }
    }
    CHECK (bad == 0, "%d / %d samples differ from the expected reversal", bad, checked);
    // before the first boundary the output is the dry signal
    bool dry = true; for (int i = 0; i < L - 1; ++i) if (std::fabs (l[i] - in[i]) > 1e-6f) dry = false;
    CHECK (dry, "pre-roll must be dry");
}

// 2. Mix=0 / latency ------------------------------------------------------------
static void testLatency()
{
    std::printf("Latency / Time Align\n");
    // (a) Time Align off, mix 0 -> bit exact
    {
        Engine e = make(); Params p = noteParams(); p.mix = 0;
        std::vector<float> l (20000), r;
        for (auto& v : l) v = noise();
        auto in = l; r = l; run (e, p, l, r, 333);
        bool same = true; for (size_t i = 0; i < in.size(); ++i) if (l[i] != in[i]) same = false;
        CHECK (same, "mix 0 / Time Align off must be bit-exact dry");
    }
    // (b) Time Align on: impulse arrives exactly `latency` later, for several modes/sizes
    struct Case { int mode, maxSize, beats; float size; };
    const Case cases[] = { {0,1,7,0.0f}, {0,1,7,0.5f}, {0,1,7,1.0f}, {0,0,7,0.3f}, {0,2,7,0.9f},
                           {2,1,7,0.25f}, {1,1,7,0.f}, {1,1,0,0.f}, {1,1,12,0.f}, {1,1,9,0.f} };
    for (auto c : cases)
    {
        Engine e = make(); Params p; p.triggerMode = c.mode; p.maxSize = c.maxSize; p.sizeBeats = c.beats;
        p.size = c.size; p.bpm = 120; p.timeAlign = true; p.mix = 0;
        const int lat = e.latencySamples (p);
        const int N = lat + 30000;
        std::vector<float> l (N, 0.f), r;
        l[1234] = 1.0f; r = l; run (e, p, l, r, 480);
        int peak = 0; for (int i = 0; i < N; ++i) if (std::fabs (l[i]) > std::fabs (l[peak])) peak = i;
        CHECK (peak == 1234 + lat && std::fabs (l[peak] - 1.0f) < 1e-6f,
               "mode %d size %.2f beats %d: peak %d expected %d (amp %.4f)", c.mode, c.size, c.beats, peak, 1234 + lat, l[peak]);
    }
    // (c) reported latency values
    {
        Engine e = make(); Params p; p.timeAlign = true; p.triggerMode = 0; p.maxSize = 2;
        CHECK (e.latencySamples (p) == 96000, "2 sec -> 96000");
        p.timeAlign = false; CHECK (e.latencySamples (p) == 0, "Time Align off -> 0");
        p.timeAlign = true; p.triggerMode = 1; p.sizeBeats = 7; p.bpm = 120;
        CHECK (e.latencySamples (p) == 24000, "1/4 @120 -> 24000");
    }
}

// 3. Time Align puts the reversed segment on top of the span it was cut from ---------
static void testTimeAlignPlacement()
{
    std::printf("Time Align: reversed segment overlays its source span\n");
    Engine e = make(); Params p; p.triggerMode = 0; p.size = 0.0f; p.maxSize = 1; p.timeAlign = true; p.mix = 100;
    const int L = e.segmentLengthSamples (p);   // 960
    const int lat = e.latencySamples (p);       // 48000
    const int N = lat + L * 8;
    std::vector<float> l (N, 0.f), r;
    const int m = 2 * L + L / 2;                // impulse in the window [2L, 3L-1]
    l[m] = 1.0f; r = l; run (e, p, l, r, 256);
    int peak = 0; for (int i = 0; i < N; ++i) if (std::fabs (l[i]) > std::fabs (l[peak])) peak = i;
    const int lo = 2 * L + lat, hi = 3 * L - 1 + lat;
    CHECK (peak >= lo && peak <= hi, "peak %d should be inside source span [%d,%d]", peak, lo, hi);
    // L = 960 = 2 x fade length, so mid-segment the head fade is at 479/480
    CHECK (std::fabs (l[peak]) > 0.995f, "peak amplitude %.4f", l[peak]);
    // mirrored position: out = 2s - m + latency - L with s = 3L-1
    CHECK (peak == 2 * (3 * L - 1) - m + lat - L, "peak %d expected %d", peak, 2 * (3 * L - 1) - m + lat - L);
}

// 4. Alternating ------------------------------------------------------------------
static void testAlternating()
{
    std::printf("Alternating\n");
    Engine e = make(); Params p = noteParams(); p.triggerType = 1;
    const int L = 6000, N = L * 8;
    std::vector<float> in (N), l, r;
    for (int i = 0; i < N; ++i) in[i] = (float) (i + 1) * 1e-5f;
    l = r = in; run (e, p, l, r, 777);
    for (int k = 1; k < 7; ++k)
    {
        const int s = k * L - 1;
        bool reversed = true, passed = true;
        for (int j = 600; j < L - 600; ++j)
        {
            if (std::fabs (l[s + j] - in[s - j]) > 1e-6f) reversed = false;
            if (std::fabs (l[s + j] - in[s + j]) > 1e-6f) passed = false;
        }
        const bool expectRev = (k % 2 == 1) == kAlternatingStartsReversed;
        CHECK (expectRev ? reversed : passed, "segment %d expected %s", k, expectRev ? "reversed" : "pass-through");
    }
}

// 5. Random: ratio ~1/3, L/R coherent -----------------------------------------------
static void testRandom()
{
    std::printf("Random\n");
    Engine e = make(); Params p; p.triggerMode = 0; p.size = 0.0f; p.maxSize = 1; p.timeAlign = false; p.mix = 100; p.triggerType = 2;
    const int L = e.segmentLengthSamples (p), segs = 4000, N = L * (segs + 2);
    std::vector<float> in (N), l, r;
    for (auto& v : in) v = noise();
    l = r = in; run (e, p, l, r, 1024);
    int rev = 0, differ = 0, n = 0;
    for (int k = 1; k <= segs; ++k)
    {
        const int s = k * L - 1, mid = s + L / 3;
        const bool pass = std::fabs (l[mid] - in[mid]) < 1e-6f;
        const bool pass2 = std::fabs (r[mid] - in[mid]) < 1e-6f;
        if (! pass) ++rev;
        if (pass != pass2) ++differ;
        ++n;
    }
    const double ratio = (double) rev / n;
    std::printf("  reversed ratio = %.4f over %d segments, L/R disagreements = %d\n", ratio, n, differ);
    CHECK (std::fabs (ratio - 1.0 / 3.0) < 0.03, "ratio %.4f", ratio);
    // Original behaviour: draws are independent per channel, so L/R may differ.
    CHECK (differ > 0, "per-channel independent draws expected (CRT rand() per channel)");
}

// 6. Stuck ---------------------------------------------------------------------------
static void testStuck()
{
    std::printf("Stuck\n");
    const int L = 6000, N = L * 12;
    std::vector<float> in (N);
    for (auto& v : in) v = noise() * 0.5f;
    Params p = noteParams();
    // control run
    Engine e1 = make(); auto c1 = in, c2 = in; run (e1, p, c1, c2, 512);
    // stuck engaged mid-segment 4 (samples 4L-1 .. 5L-2), at sample 4L + 1500
    Engine e2 = make(); auto s1 = in, s2 = in;
    const int engage = 4 * L + 1500;
    run (e2, p, s1, s2, 512);                  // placeholder, overwritten below
    e2 = make(); s1 = in; s2 = in;
    {
        std::vector<float> a (in.begin(), in.begin() + engage), b = a;
        run (e2, p, a, b, 500);
        Params ps = p; ps.stuck = true;
        std::vector<float> a2 (in.begin() + engage, in.end()), b2 = a2;
        run (e2, ps, a2, b2, 500);
        std::copy (a.begin(), a.end(), s1.begin()); std::copy (a2.begin(), a2.end(), s1.begin() + engage);
    }
    // everything up to the segment-5 boundary (sample 5L-1) is identical to the control
    bool same = true; for (int i = 0; i < 5 * L - 1; ++i) if (s1[i] != c1[i]) { same = false; break; }
    CHECK (same, "output before the next boundary must be unaffected by engaging Stuck");
    // afterwards the held segment (captured at 4L-1) loops with period L
    int bad = 0, chk = 0;
    for (int k = 5; k < 11; ++k)
        for (int j = 480; j < L - 480; ++j)
        {
            const int n = k * L - 1 + j;
            ++chk; if (std::fabs (s1[n] - s1[n + L]) > 1e-6f) ++bad;
            // and it is the reversal of the window captured at 4L-1
            if (std::fabs (s1[n] - in[4 * L - 1 - j]) > 1e-6f) ++bad;
        }
    CHECK (bad == 0, "%d of %d looped samples wrong", bad, chk);
    // no hard jump when engaging
    float maxJump = 0; for (int i = engage - 50; i < engage + 50; ++i) maxJump = std::max (maxJump, std::fabs (s1[i + 1] - s1[i]));
    float refJump = 0; for (int i = engage - 50; i < engage + 50; ++i) refJump = std::max (refJump, std::fabs (c1[i + 1] - c1[i]));
    CHECK (maxJump <= refJump + 1e-6f, "jump %.4f vs control %.4f at engage", maxJump, refJump);
    // releasing Stuck resumes capturing
    Engine e3 = make(); auto t1 = in, t2 = in;
    {
        Params ps = p; ps.stuck = true;
        std::vector<float> a (in.begin(), in.begin() + 6 * L), b = a;
        run (e3, ps, a, b, 640);                       // stuck from the start: nothing held yet -> first capture happens
        std::vector<float> a2 (in.begin() + 6 * L, in.end()), b2 = a2;
        run (e3, p, a2, b2, 640);
        const int s = 8 * L - 1; bool rev = true;
        for (int j = 600; j < L - 600; ++j) if (std::fabs (a2[s + j - 6 * L] - in[s - j]) > 1e-6f) rev = false;
        CHECK (rev, "after release a fresh segment must be captured");
    }
}

// 7. Level trigger ----------------------------------------------------------------------
static void testLevel()
{
    std::printf("Trigger on Level\n");
    Engine e = make(); Params p; p.triggerMode = 2; p.size = 0.0f; p.maxSize = 1; p.timeAlign = false;
    p.mix = 100; p.triggerLevelDb = -20.0f;
    const int L = e.segmentLengthSamples (p);                 // 960
    const int quiet = 30000, N = quiet + 20000;
    std::vector<float> in (N), l, r;
    for (int i = 0; i < quiet; ++i) in[i] = 0.02f * noise();  // ~ -40 dB: below threshold
    for (int i = quiet; i < N; ++i) in[i] = 0.6f * std::sin (0.07f * (float) (i - quiet)) + 0.1f * noise();
    l = r = in; run (e, p, l, r, 500);
    bool dryBefore = true; for (int i = 0; i < quiet; ++i) if (std::fabs (l[i] - in[i]) > 1e-6f) { dryBefore = false; break; }
    CHECK (dryBefore, "below threshold nothing may be reversed");
    int firstDiff = -1; for (int i = quiet; i < N; ++i) if (std::fabs (l[i] - in[i]) > 1e-4f) { firstDiff = i; break; }
    CHECK (firstDiff > quiet && firstDiff < quiet + 2000, "first reversal at %d (burst at %d)", firstDiff, quiet);
    (void) L;
}

// 8. Block-size independence + channel symmetry -------------------------------------------
static void testBlockIndependence()
{
    std::printf("Block-size independence / channel symmetry\n");
    const int N = 200000;
    std::vector<float> in (N); for (auto& v : in) v = noise() * 0.5f;
    Params p; p.triggerMode = 0; p.size = 0.37f; p.maxSize = 1; p.timeAlign = true; p.mix = 63.0f; p.triggerType = 1;
    std::vector<float> ref;
    for (int block : { 1, 7, 64, 480, 4096, 200000 })
    {
        Engine e = make(); auto l = in, r = in; run (e, p, l, r, block);
        if (ref.empty()) ref = l;
        bool eq = true; for (int i = 0; i < N; ++i) if (l[i] != ref[i]) { eq = false; break; }
        CHECK (eq, "block %d differs from block 1", block);
        bool lr = true; for (int i = 0; i < N; ++i) if (l[i] != r[i]) { lr = false; break; }
        CHECK (lr, "L != R with identical input (block %d)", block);
    }
    // Mix automation: identical channels stay identical
    Engine e = make(); auto l = in, r = in;
    for (int pos = 0; pos + 1000 <= N; pos += 1000)
    {
        p.mix = (float) ((pos / 1000) % 5) * 25.0f;
        float* io[2] = { l.data() + pos, r.data() + pos }; e.process (io, 2, 1000, p);
    }
    bool lr = true; for (int i = 0; i < N; ++i) if (l[i] != r[i]) { lr = false; break; }
    CHECK (lr, "L != R while automating Mix");
}

// 9. Extremes ---------------------------------------------------------------------------------
static void testExtremes()
{
    std::printf("Extremes\n");
    Engine e = make();
    Params p; p.triggerMode = 1; p.sizeBeats = 12; p.bpm = 30; p.timeAlign = true; p.mix = 50;
    const int L = e.segmentLengthSamples (p), lat = e.latencySamples (p);
    CHECK (L == (int) (4.0 * SR) && lat == L, "1 bar @30 bpm must clamp to the 4 s ring (L=%d lat=%d)", L, lat);
    const int N = (int) (SR * 12);
    std::vector<float> l (N), r;
    for (auto& v : l) v = noise() * 0.5f;
    r = l; run (e, p, l, r, 512);
    bool finite = true; for (float v : l) if (! std::isfinite (v) || std::fabs (v) > 2.0f) finite = false;
    CHECK (finite, "output must stay finite and bounded");
    // garbage params
    p.bpm = 0.0; p.sizeBeats = 99; p.triggerType = 9; p.triggerMode = -3; p.maxSize = 7; p.size = 5.0f; p.mix = 900.f;
    std::vector<float> a (4096, 0.1f), b = a; run (e, p, a, b, 128);
    finite = true; for (float v : a) if (! std::isfinite (v)) finite = false;
    CHECK (finite, "garbage parameters must not break the engine");
    p.bpm = std::nan ("");  run (e, p, a, b, 128);
    finite = true; for (float v : a) if (! std::isfinite (v)) finite = false;
    CHECK (finite, "NaN bpm");
    // mono use (only ch 0 processed)
    Engine m = make(); Params q = noteParams(); std::vector<float> x (50000, 0.3f);
    float* io[1] = { x.data() }; m.process (io, 1, (int) x.size(), q);
    CHECK (std::isfinite (x[100]), "mono");
}

// 10. Click guard: smooth input stays smooth ---------------------------------------------------
static void testClicks()
{
    std::printf("Click guard\n");
    for (int type = 0; type < 3; ++type)
        for (bool ta : { false, true })
        {
            Engine e = make(); Params p = noteParams(); p.triggerType = type; p.timeAlign = ta; p.mix = 100;
            const int N = 6000 * 12;
            std::vector<float> l (N), r;
            for (int i = 0; i < N; ++i) l[i] = 0.5f * std::sin (0.05f * (float) i);
            r = l; run (e, p, l, r, 512);
            float maxStep = 0; for (int i = 1; i < N; ++i) maxStep = std::max (maxStep, std::fabs (l[i] - l[i - 1]));
            CHECK (maxStep < 0.06f, "type %d timeAlign %d: max sample-to-sample step %.4f", type, (int) ta, maxStep);
        }
}

int main()
{
    testAllGapless();
    testLatency();
    testTimeAlignPlacement();
    testAlternating();
    testRandom();
    testStuck();
    testLevel();
    testBlockIndependence();
    testExtremes();
    testClicks();
    std::printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
