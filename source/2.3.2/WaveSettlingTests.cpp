#include "Profiles.h"
#include "SurfaceWaves.h"
#include "ZeroWaveEligibility.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace nuka;

static void Check(bool ok, const std::string& msg) {
    if (!ok) throw std::runtime_error(msg);
}

static float ComputeFilled(const Settings& s, const Constants& c) {
    const Vec normal{c.plane.x, c.plane.y, c.plane.z};
    double volume = 0.0, wet = 0.0;
    for (const auto p : s.samples) {
        const Vec q{p.x, p.y, p.z};
        wet += (Dot(normal, q) - SurfaceWaveHeight(c, q) - MeniscusHeight(c, q) <= c.plane.w) ? p.w : 0.0;
        volume += p.w;
    }
    return float(wet / volume);
}

static void TestBottle(const std::string& label, const Settings& baseSettings, float fill,
                       float minPeak, float maxPeak, float minWaveHz, float maxWaveHz,
                       float minSloshHz, float maxSloshHz, float maxSettleSeconds) {
    Settings s = baseSettings;
    s.fill = fill;
    s.intensity = 0.f;
    s.shakingBubbles = 0.f;
    s.foamStrength = 0.f;

    Motion m{};
    m.lastUp = {0.f, 0.f, 1.f};
    m.restWorldThreshold = 0.1f;
    m.worldScale = 1.f;

    // Strong impulse (matches high excitation)
    Constants c = Simulate(s, m, {1800.f, 600.f, 0.f}, {0.f, 0.f, 1.f}, 1.f / 60.f, true, true, 1.f);
    const float peak = SurfaceWaveHeightBound(c);
    const float mode0Hz = std::abs(m.surface.rate[0] * (3.f * .607955f * 5.f)) / WaveTurn;
    const float sloshHz = 0.894051f * std::sqrt(1.f - 0.11f * 0.11f) * 3.f * m.surface.sloshRate;

    std::cout << "[" << label << " fill=" << fill << "]"
              << " r=" << std::sqrt(m.surface.section.area / 3.14159265f)
              << " depth=" << m.surface.section.depth
              << " peak=" << peak
              << " mode0Hz=" << mode0Hz
              << " sloshHz=" << sloshHz
              << " waveDecay0=" << m.surface.decay[0]
              << " sloshDecay=" << m.surface.sloshDecay
              << " noise0=" << c.waveDetail.w << "\n";

    Check(peak >= minPeak && peak <= maxPeak, label + " peak out of expected range: " + std::to_string(peak));
    Check(mode0Hz >= minWaveHz && mode0Hz <= maxWaveHz, label + " mode0Hz out of range: " + std::to_string(mode0Hz));
    Check(sloshHz >= minSloshHz && sloshHz <= maxSloshHz, label + " sloshHz out of range: " + std::to_string(sloshHz));

    // Check upright volume conservation at peak
    float volErr = std::abs(ComputeFilled(s, c) - fill);
    Check(volErr < 0.002f, label + " upright volume error: " + std::to_string(volErr));

    // Advance without input until fully settled
    float settledAt = -1.f;
    for (int step = 1; step <= 1800; ++step) {
        c = Simulate(s, m, {}, {0.f, 0.f, 1.f}, 1.f / 60.f, true, true, 1.f);
        if (step == 30) {
            float err = std::abs(ComputeFilled(s, c) - fill);
            Check(err < 0.002f, label + " settling volume error: " + std::to_string(err));
        }
        if (SurfaceWaveHeightBound(c) == 0.f && Length(m.slosh) == 0.f && m.surfaceNoise == 0.f) {
            settledAt = float(step) / 60.f;
            break;
        }
    }
    std::cout << "  -> settled to exact zero at t=" << settledAt << "s (quietAge=" << m.quietSurfaceAge << ")\n";
    Check(settledAt > 0.f && settledAt <= maxSettleSeconds,
          label + " did not settle within " + std::to_string(maxSettleSeconds) + "s (got " + std::to_string(settledAt) + "s)");

    // Check tilted volume conservation
    Motion mt{};
    mt.lastUp = Normalize({0.6f, 0.2f, 0.8f});
    mt.restWorldThreshold = 0.1f;
    mt.worldScale = 1.f;
    Constants ct = Simulate(s, mt, {900.f, 0.f, 0.f}, mt.lastUp, 1.f / 60.f, true, true, 1.f);
    float tiltErr = std::abs(ComputeFilled(s, ct) - fill);
    std::cout << "  -> tilted volume err=" << tiltErr << " peak=" << SurfaceWaveHeightBound(ct) << "\n";
    Check(tiltErr < 0.002f, label + " tilted volume error: " + std::to_string(tiltErr));

    // Check ZeroWaveEligible once settled
    Constants cz = c;
    cz.padding[1] = 1.f;
    cz.optics.w = 1.f;
    cz.trace.z = 0.f;
    Check(ZeroWaveEligible(cz), label + " not ZeroWaveEligible after settling");
}

int main(int argc, char** argv) {
    try {
        Check(argc >= 2, "settings dir required");
        const auto root = argv[1];
        auto profiles = LoadDrinks(root, LoadSettings(root), LoadTuning(root));

        const auto* nuka = FindProfile(profiles, "DynamicBottleLiquids:nukacolabottlefull", 291, 876);
        if (!nuka) nuka = FindProfile(profiles, "DynamicBottleLiquids:nukacolabottlefull", 803, 2952);
        Check(nuka != nullptr, "Missing NukaColaBottleFull profile");

        const auto* water = FindProfile(profiles, "DynamicBottleLiquids:sano_waterpurified", 2955, 16365);
        Check(water != nullptr, "Missing sano_waterpurified profile (overlay dev/patches!)");

        TestBottle("Nuka-Cola", nuka->settings, 0.95f, 0.06f, 0.16f, 1.7f, 2.3f, 3.2f, 4.2f, 6.0f);
        TestBottle("Nuka-Cola", nuka->settings, 0.60f, 0.22f, 0.56f, 1.2f, 1.7f, 2.2f, 3.2f, 12.0f);
        TestBottle("Sano Purified Water", water->settings, 0.90f, 0.20f, 0.38f, 1.4f, 1.9f, 2.6f, 3.5f, 11.0f);

        std::cout << "PASS WaveSettlingTests\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL WaveSettlingTests: " << e.what() << "\n";
        return 1;
    }
}
