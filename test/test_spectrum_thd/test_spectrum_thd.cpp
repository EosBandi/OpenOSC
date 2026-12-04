// THD of the FFT's peak (src/acquisition/spectrum_thd.cpp) on one-sided spectra of 2048 samples,
// scaled as Spectrum scales them: 2 / sum(weights), a sine of amplitude A codes reading A on its bin.
#include "openosc/acquisition/spectrum_thd.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <unity.h>

using openosc::scope::SpectrumResult;
using openosc::scope::SpectrumThd;
using openosc::scope::SpectrumWindow;

namespace {
constexpr unsigned Count=2048, Bins=Count/2+1, Decimated=Count*3/8+1;
constexpr double Pi=3.14159265358979323846;
const SpectrumWindow Windows[]={SpectrumWindow::Rectangular,SpectrumWindow::Hann,SpectrumWindow::Hamming,SpectrumWindow::Blackman};
const char *const Names[]={"Rectangular","Hann","Hamming","Blackman"};
float amplitude[Bins];
double cosine[Count], sine[Count];
uint32_t seed=1;
double noise() { seed=seed*1664525U+1013904223U; return double(seed>>8)/double(1U<<24)-.5; }
double weight(SpectrumWindow w,unsigned i) {
    const double a=2*Pi*i/(Count-1); // Symmetric, as Spectrum::window.
    switch (w) {
    case SpectrumWindow::Rectangular: return 1;
    case SpectrumWindow::Hann: return .5-.5*std::cos(a);
    case SpectrumWindow::Hamming: return .54-.46*std::cos(a);
    default: return .42-.5*std::cos(a)+.08*std::cos(2*a);
    }
}
struct Harmonic { unsigned order; double amplitude, phase; };
struct Signal {
    double bin=100.3; // The fundamental's frequency in bins.
    double amplitude=100; // Codes.
    std::vector<Harmonic> harmonics;
    double noise=0; // Uniform, codes peak to peak.
    bool quantize=false; // To integer codes, clipped to the ADC's -128..127.
    double extra=0, extraBin=0; // A tone that is no harmonic.
};
// The record, its mean removed (Spectrum's removeDc), windowed; the magnitudes up to Nyquist.
void spectrum(SpectrumWindow w,const Signal &s) {
    static double x[Count];
    if (cosine[1]==0) for (unsigned i=0;i<Count;++i) { cosine[i]=std::cos(2*Pi*i/Count); sine[i]=std::sin(2*Pi*i/Count); }
    seed=12345;
    double mean=0,sum=0;
    for (unsigned i=0;i<Count;++i) {
        double v=s.amplitude*std::sin(2*Pi*s.bin*i/Count+.7)+s.extra*std::sin(2*Pi*s.extraBin*i/Count)+s.noise*noise();
        for (const auto &h : s.harmonics) v+=h.amplitude*std::sin(2*Pi*h.order*s.bin*i/Count+h.phase);
        if (s.quantize) v=std::clamp(std::round(v),-128.,127.);
        x[i]=v; mean+=v;
    }
    mean/=Count;
    for (unsigned i=0;i<Count;++i) { x[i]=(x[i]-mean)*weight(w,i); sum+=weight(w,i); }
    for (unsigned k=0;k<Bins;++k) {
        double re=0,im=0;
        for (unsigned i=0,a=0;i<Count;++i,a=(a+k)%Count) { re+=x[i]*cosine[a]; im-=x[i]*sine[a]; }
        amplitude[k]=float(std::sqrt(re*re+im*im)*(k==0 || k==Count/2 ? 1 : 2)/sum);
    }
}
// The result Spectrum reports: its peak the largest bin past DC's lobe and short of the band's last bin.
SpectrumResult result(unsigned bins=Bins) {
    SpectrumResult r;
    r.valid=true; r.count=Count; r.bins=bins; r.binHz=1;
    for (unsigned k=3;k+1<bins;++k) if (amplitude[k]>amplitude[r.peakBin]) r.peakBin=k;
    r.hasPeak=r.peakBin!=0; r.peakHz=r.peakBin;
    return r;
}
SpectrumThd thd(SpectrumWindow w,const Signal &s,unsigned bins=Bins) {
    spectrum(w,s);
    return SpectrumThd::estimate(result(bins),amplitude,w);
}
// Rectangular reads only a fundamental on a bin: the bin it is tested on there.
double onBin(SpectrumWindow w,double bin) { return w==SpectrumWindow::Rectangular ? std::round(bin) : bin; }
// The true THD of s up to `highest`.
double expected(const Signal &s,unsigned highest) {
    double power=0;
    for (const auto &h : s.harmonics) if (h.order<=highest) power+=h.amplitude*h.amplitude;
    return 100*std::sqrt(power)/s.amplitude;
}
void assertReading(SpectrumWindow w,const Signal &s,double tolerance,unsigned highest=5,unsigned bins=Bins) {
    const SpectrumThd t=thd(w,s,bins);
    const double want=expected(s,highest);
    char message[160];
    std::snprintf(message,sizeof message,"%s, f %.3f: %.5f%% (H%u), expected %.5f%% (H%u)",
                  Names[unsigned(w)],s.bin,t.percent,t.highestHarmonic,want,highest);
    TEST_ASSERT_TRUE_MESSAGE(t.valid(),message);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(highest,t.highestHarmonic,message);
    TEST_ASSERT_TRUE_MESSAGE(std::fabs(t.percent-want)<=tolerance,message);
}
void assertInvalid(SpectrumWindow w,const Signal &s,const char *what,unsigned bins=Bins) {
    const SpectrumThd t=thd(w,s,bins);
    char message[160];
    std::snprintf(message,sizeof message,"%s, %s: %.5f%% (H%u)",Names[unsigned(w)],what,t.percent,t.highestHarmonic);
    TEST_ASSERT_FALSE_MESSAGE(t.valid(),message);
}
}

void setUp() {}
void tearDown() {}

// A pure tone anywhere between bins: only the window model's and the DFT's rounding remain.
void test_a_pure_tone_reads_near_zero() {
    for (auto w : Windows)
        for (double bin : {100.,100.25,100.5,137.37,200.8}) {
            Signal s; s.bin=onBin(w,bin);
            assertReading(w,s,.002);
        }
}

// H2..H5 in a known mix, the fundamental on and between bins, in every window.
void test_a_known_harmonic_mix() {
    for (auto w : Windows)
        for (double bin : {64.,64.5,101.3,150.77}) {
            Signal s; s.bin=onBin(w,bin);
            s.harmonics={{2,1,.3},{3,.5,1.9},{4,.2,-.4},{5,.1,2.6}};
            assertReading(w,s,.01*expected(s,5)+.01);
        }
}

// Single harmonics from 10 % to 0.1 %: the reading scales with them.
void test_single_harmonic_levels() {
    for (auto w : Windows)
        for (unsigned order : {2u,3u,5u})
            for (double level : {10.,1.,.1}) {
                Signal s; s.bin=onBin(w,87.6); s.harmonics={{order,level,1.1}};
                assertReading(w,s,.01*level+.005);
            }
}

// Rectangular leakage beats with harmonics between bins: a fundamental off its bin is no reading.
void test_rectangular_reads_only_a_fundamental_on_a_bin() {
    for (double bin : {64.03,64.5,100.25,137.37}) {
        Signal s; s.bin=bin; s.harmonics={{3,1,.4}};
        assertInvalid(SpectrumWindow::Rectangular,s,"between bins");
    }
    Signal coherent; coherent.bin=64; coherent.harmonics={{3,1,.4}}; coherent.noise=.5;
    assertReading(SpectrumWindow::Rectangular,coherent,.02);
}

// The closest fundamental each window allows: neighbouring harmonics share no bins.
void test_adjacent_harmonics_at_the_closest_spacing() {
    const double closest[]={10.,10.,32.,12.};
    for (auto w : Windows)
        for (double offset : {0.,.37,.5}) {
            Signal s; s.bin=onBin(w,closest[unsigned(w)]+offset);
            s.harmonics={{2,2,.3},{3,1,1.9},{4,.5,-.4},{5,.3,2.6}};
            assertReading(w,s,.02*expected(s,5)+.02);
        }
}

// Closer to DC the spans and floors of neighbouring tones overlap, or Hamming's image leaks into them.
void test_a_fundamental_close_to_dc_is_no_reading() {
    const double closest[]={10.,10.,32.,12.};
    for (auto w : Windows)
        for (double bin : {4.,6.5,closest[unsigned(w)]-1}) {
            Signal s; s.bin=bin; s.harmonics={{2,1,.3}};
            assertInvalid(w,s,"close to DC");
        }
}

// Harmonics past the band (decimation's shown 769 bins, or Nyquist) are left out, from the first missing one.
void test_the_band_limits_the_harmonics() {
    const std::vector<Harmonic> mix={{2,1,.3},{3,.5,1.9},{4,.2,-.4},{5,.1,2.6}};
    for (auto w : Windows) {
        Signal s; s.bin=onBin(w,300.4); s.harmonics=mix;
        assertReading(w,s,.01,3);
        assertReading(w,s,.01,2,Decimated);
        Signal high; high.bin=onBin(w,400.3); high.harmonics=mix;
        assertInvalid(w,high,"H2 past the band",Decimated);
    }
    Signal edge; edge.bin=200.2; edge.harmonics=mix;
    assertReading(SpectrumWindow::Hann,edge,.01,3,Decimated); // H4 at 801: past 769.
    // H2's span and floor ring (Hann: 2 + 3 bins) must end short of the band's last bin.
    Signal fits; fits.bin=(Decimated-2-2-3)/2.; fits.harmonics={{2,1,.3}};
    assertReading(SpectrumWindow::Hann,fits,.01,2,Decimated);
    Signal tight=fits; tight.bin+=1;
    assertInvalid(SpectrumWindow::Hann,tight,"H2's ring past the band",Decimated);
}

// 8-bit codes with a little dither: the floor beside each harmonic is taken out of it. Quantizing a tone
// distorts it at about -70 dB; harmonics well above that read within a few percent.
void test_the_floor_of_a_quantized_record() {
    for (auto w : Windows) {
        Signal pure; pure.bin=onBin(w,97.31); pure.amplitude=110; pure.quantize=true; pure.noise=1;
        const SpectrumThd t=thd(w,pure);
        TEST_ASSERT_TRUE_MESSAGE(t.valid(),Names[unsigned(w)]);
        TEST_ASSERT_TRUE_MESSAGE(t.percent<.05,Names[unsigned(w)]);
        for (double level : {.3,1.,3.}) {
            Signal s=pure; s.harmonics={{3,level*1.1,.4}};
            assertReading(w,s,.03*expected(s,5)+.03);
        }
    }
}

// A sine that reaches the ADC's ends is no reading; a large one short of them still reads.
void test_a_clipped_sine_is_no_reading() {
    for (auto w : Windows) {
        Signal clipped; clipped.bin=73; clipped.amplitude=150; clipped.quantize=true;
        assertInvalid(w,clipped,"clipped");
        Signal touching=clipped; touching.amplitude=128.5;
        assertInvalid(w,touching,"at full scale");
        Signal large=clipped; large.amplitude=120; large.harmonics={{3,2.4,.2}};
        assertReading(w,large,.02);
    }
}

// A fundamental near the floor cannot show its harmonics.
void test_a_weak_fundamental_is_no_reading() {
    for (auto w : Windows) {
        Signal s; s.bin=onBin(w,120.3); s.amplitude=.5; s.noise=8; s.harmonics={{2,.05,0}};
        assertInvalid(w,s,"weak");
    }
}

// The largest tone may be H2 or H3 of a weaker fundamental: then no reading.
void test_a_harmonic_stronger_than_its_fundamental_is_no_reading() {
    for (auto w : Windows) {
        Signal second; second.bin=onBin(w,40.3); second.amplitude=10; second.harmonics={{2,50,.5},{3,5,1}};
        assertInvalid(w,second,"H2 strongest");
        Signal third; third.bin=onBin(w,40.3); third.amplitude=10; third.harmonics={{3,50,.5}};
        assertInvalid(w,third,"H3 strongest");
    }
}

// A tone at half the peak's frequency: at -34 dBc it may be the fundamental, at -50 dBc it is left out.
void test_a_subharmonic_over_minus_40_dbc_is_no_reading() {
    for (auto w : Windows) {
        Signal s; s.bin=onBin(w,80.6); s.harmonics={{2,1,.3}}; s.extraBin=s.bin/2;
        s.extra=2;
        assertInvalid(w,s,"a subharmonic at -34 dBc");
        s.extra=.3;
        assertReading(w,s,.01);
    }
}

// Two tones closer than the lobe are no one fundamental.
void test_an_unresolved_pair_is_no_reading() {
    for (auto w : Windows) {
        Signal s; s.bin=onBin(w,150.2); s.extra=40; s.extraBin=s.bin+1.2;
        assertInvalid(w,s,"two tones");
    }
}

// A tone that is no harmonic, away from them all, leaves the reading alone.
void test_a_spur_between_harmonics_is_left_out() {
    for (auto w : Windows) {
        Signal s; s.bin=onBin(w,90.3); s.harmonics={{2,1,.3}}; s.extra=2; s.extraBin=225;
        assertReading(w,s,.01);
    }
}

void test_no_spectrum_is_no_reading() {
    Signal s;
    spectrum(SpectrumWindow::Hann,s);
    SpectrumResult r=result();
    TEST_ASSERT_TRUE(SpectrumThd::estimate(r,amplitude,SpectrumWindow::Hann).valid());
    TEST_ASSERT_FALSE(SpectrumThd::estimate(r,nullptr,SpectrumWindow::Hann).valid());
    TEST_ASSERT_FALSE(SpectrumThd::estimate(r,amplitude,SpectrumWindow(7)).valid());
    r.hasPeak=false;
    TEST_ASSERT_FALSE(SpectrumThd::estimate(r,amplitude,SpectrumWindow::Hann).valid());
    r=result(); r.valid=false;
    TEST_ASSERT_FALSE(SpectrumThd::estimate(r,amplitude,SpectrumWindow::Hann).valid());
    TEST_ASSERT_FALSE(SpectrumThd{}.valid());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_pure_tone_reads_near_zero);
    RUN_TEST(test_a_known_harmonic_mix);
    RUN_TEST(test_single_harmonic_levels);
    RUN_TEST(test_rectangular_reads_only_a_fundamental_on_a_bin);
    RUN_TEST(test_adjacent_harmonics_at_the_closest_spacing);
    RUN_TEST(test_a_fundamental_close_to_dc_is_no_reading);
    RUN_TEST(test_the_band_limits_the_harmonics);
    RUN_TEST(test_the_floor_of_a_quantized_record);
    RUN_TEST(test_a_clipped_sine_is_no_reading);
    RUN_TEST(test_a_weak_fundamental_is_no_reading);
    RUN_TEST(test_a_harmonic_stronger_than_its_fundamental_is_no_reading);
    RUN_TEST(test_a_subharmonic_over_minus_40_dbc_is_no_reading);
    RUN_TEST(test_an_unresolved_pair_is_no_reading);
    RUN_TEST(test_a_spur_between_harmonics_is_left_out);
    RUN_TEST(test_no_spectrum_is_no_reading);
    return UNITY_END();
}
