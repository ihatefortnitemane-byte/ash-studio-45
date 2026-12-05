#include "Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

static void require(bool ok, const std::string& name, const char* reason) {
    if (!ok) { std::cerr << name << ": " << reason << '\n'; std::exit(1); }
}

int main() {
    using namespace ash;
    static const char* names[] = {
        "Empty", "Compressor", "SoftClipper", "Limiter", "Saturation", "EQ",
        "Echo", "Gate", "Reverb", "Chorus", "DeEsser", "StereoWidth",
        "Tremolo", "AutoPan", "Bitcrusher", "Cassette", "BassEnhancer",
        "VocalEnhancer", "TiltEQ", "OptoCompressor", "FETCompressor",
        "VCACompressor", "Multiband", "PitchCorrection", "PlateReverb",
        "HallReverb", "PingPong", "TapeDelay", "Flanger", "TubeDrive",
        "ConsoleEQ", "PitchShift"
    };
    constexpr double sr = 44100.0;
    constexpr int frames = 44100;
    for (int id = 1; id < fxCount; ++id) {
        const auto type = static_cast<FX>(id);
        Insert fx = makeInsert(type);
        // Use a deliberately audible but safe stereo test signal and non-default
        // settings where a factory default can legitimately be unity.
        if (type == FX::Limiter) { fx.amount = 12; fx.p[0] = -6; }
        if (type == FX::EQ) { fx.bands[2].type = 1; fx.bands[2].gain = 6; fx.bands[5].type = 2; fx.bands[5].gain = -5; }
        if (type == FX::StereoWidth) fx.amount = 170;
        if (type == FX::TiltEQ) fx.p[0] = 6;
        if (type == FX::PitchCorrection) { fx.amount = 100; fx.p[3] = 0; }
        if (type == FX::EQ) for (auto& band : fx.bands) coefficients(band, sr);
        if (type == FX::PitchShift) fx.amount = 3;
        if (type == FX::ConsoleEQ) { fx.amount = 5; fx.p[0] = 3; fx.p[1] = -3; }
        double energy = 0, difference = 0;
        for (int i = 0; i < frames; ++i) {
            const double dryL = .82 * std::sin(2.0 * 3.141592653589793 * 440.0 * i / sr);
            const double dryR = .72 * std::sin(2.0 * 3.141592653589793 * 673.0 * i / sr + .2);
            double l = dryL, r = dryR;
            Engine::effect(fx, l, r, sr);
            require(std::isfinite(l) && std::isfinite(r), names[id], "non-finite output");
            require(std::abs(l) < 8.0 && std::abs(r) < 8.0, names[id], "unstable/unbounded output");
            energy += l*l + r*r;
            difference += std::abs(l-dryL) + std::abs(r-dryR);
        }
        require(energy > 1.0, names[id], "silent output");
        require(difference > .01, names[id], "effect did not alter the test signal");
        std::cout << "PASS " << names[id] << " | finite, bounded, audible processing\n";
    }
    std::cout << "All 31 native effects validated individually.\n";
}
