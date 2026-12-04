#pragma once
#include "openosc/acquisition/spectrum.hpp"

namespace openosc::scope {
// Total harmonic distortion of the FFT's peak (GitHub #385): the RMS of H2..highestHarmonic over the
// fundamental's, from one Spectrum result's corrected magnitudes. Each tone's power is its energy in the
// window's main lobe, divided by the lobe's modelled share and net of the floor of the bins beside it,
// so a tone between bins reads as one on a bin. Noise and spurs outside the harmonics are left out: no THD+N.
struct SpectrumThd {
    static constexpr uint8_t MaximumHarmonic=5;
    float percent=0;
    uint8_t highestHarmonic=0; // The last of the contiguous harmonics measured; 0 without a reading.
    bool valid() const { return highestHarmonic>=2; }
    // magnitudes: the result's bins (SpectrumStorage::amplitude); window: the one they were taken with.
    // No reading when the peak is too close to DC, H2 is past the shown band, the fundamental is weak,
    // not one clean tone, at the ADC's full scale, or may itself be a harmonic of a weaker tone; and with
    // the Rectangular window, unless the fundamental is on a bin.
    static SpectrumThd estimate(const SpectrumResult &,const float *magnitudes,SpectrumWindow);
};
} // namespace openosc::scope
