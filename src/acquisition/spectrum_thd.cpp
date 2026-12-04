#include "openosc/acquisition/spectrum_thd.hpp"
#include "openosc/acquisition/spectrum_peak.hpp"
#include <algorithm>
#include <cmath>

namespace openosc::scope {
namespace {
constexpr double Pi=3.14159265358979323846;
// By SpectrumWindow: the cosine-sum coefficients of Spectrum::window; the main lobe's half-width in bins,
// which a tone's span covers; the closest fundamental, in bins, and so the closest harmonics: their spans
// and floor rings stay apart, and the leakage of the fundamental's negative-frequency image, which beats
// with its own, stays near an 8-bit record's floor (Hamming's falls only 6 dB an octave).
constexpr double Coefficients[4][3]={{1,0,0},{.5,.5,0},{.54,.46,0},{.42,.5,.08}};
constexpr int Lobe[4]={1,2,2,3};
constexpr double Spacing[4]={10,10,32,12};
// Rectangular leakage falls 6 dB an octave from -13 dB: harmonics between bins beat with the fundamental's,
// so it reads only a fundamental on a bin (coherent sampling), whose harmonics are on bins too.
constexpr double CoherentTolerance=.01;
constexpr int Ring=3; // Floor bins on each side of a span.
constexpr double MinimumSnr=1e4; // The fundamental's energy over the floor's in its span: 40 dB.
constexpr double ShapeTolerance=.05; // The fundamental's span departing from one tone's lobe, of its energy.
constexpr double Ambiguity=1e-4, Significance=3; // A subharmonic at -40 dBc and 3x its floor's energy.
constexpr double FullScale=127; // Codes: a sine this large spans the whole ADC.
double square(double v) { return v*v; }
double binSine(double angle) {
    // Most lobe bins use a small angle. The degree-seven series has an absolute
    // error below 1.1e-11 here. Bins farther out in the skirt use libm.
    if (std::abs(angle)>=.25) return std::sin(angle);
    const double x2=square(angle);
    return angle*(1-x2*(1./6-x2*(1./120-x2/5040)));
}
// |W(m - delta)| / |W(0)|: the share of a tone at bin b + delta that bin b + m holds, for Spectrum's
// symmetric window of count points. Its Dirichlet kernels sin(pi f)/sin(pi f/count) share one phase
// (SpectrumPeak), and sin(pi (m - x)) = -(-1)^m sin(pi x) leaves one sine a kernel for every bin.
// W(0) is the weights' sum: c0 count - c1 + c2.
class ToneShape {
public:
    ToneShape(unsigned window,unsigned count,double delta)
        : peak_(Coefficients[window][0]*count-Coefficients[window][1]+Coefficients[window][2]),
          anglePerBin_(Pi/count),count_(count) {
        const double r=double(count)/(count-1);
        for (int j=-2;j<=2;++j) {
            const unsigned i=unsigned(j+2);
            weight_[i]=j==0 ? Coefficients[window][0] : Coefficients[window][std::abs(j)]/2;
            if (!weight_[i]) continue;
            shift_[i]=delta+j*r;
            sine_[i]=std::sin(Pi*shift_[i]);
        }
    }
    double operator()(int m) const {
        double sum=0;
        for (unsigned i=0;i<Terms;++i) {
            if (!weight_[i]) continue;
            const double f=m-shift_[i];
            sum+=weight_[i]*(std::abs(f)<1e-9 ? ((m&1) ? 1. : -1.)*count_ : sine_[i]/binSine(f*anglePerBin_));
        }
        return std::abs(sum)/peak_;
    }
private:
    static constexpr unsigned Terms=5;
    double weight_[Terms],shift_[Terms]{},sine_[Terms]{},peak_,anglePerBin_;
    unsigned count_;
};
// A tone's share of the bins, to take out of a weaker tone's: the fundamental's leakage.
struct Leak {
    double power;
    int base;
    ToneShape shape;
};
struct Tone {
    double power=0; // Amplitude squared, codes: net of the floor, so it may fall below 0 over it alone.
    double signal=0,floor=0; // The tone's and the floor's energy in the span.
    double residual=0; // The span's departure from one tone over the floor, of its energy.
};
class Bins {
public:
    Bins(const float *magnitudes,unsigned bins,unsigned window,unsigned count)
        : magnitudes_(magnitudes),bins_(int(bins)),window_(window),count_(count) {}
    // The peak's centre from its larger neighbour's ratio to it, on the window's lobe.
    double centre(unsigned peak) const {
        const int side=magnitudes_[peak+1]>=magnitudes_[peak-1] ? 1 : -1;
        const double ratio=magnitudes_[peak+side]/std::max(magnitudes_[peak],1e-30f);
        if (ratio<=ToneShape(window_,count_,0)(1)) return peak; // At or below a tone on the bin.
        double low=0,high=.5;
        for (unsigned n=0;n<16;++n) {
            const double delta=(low+high)/2;
            const ToneShape shape(window_,count_,delta);
            (shape(1)<ratio*shape(0) ? low : high)=delta;
        }
        return peak+side*low; // Within 2^-16 bin; a tone on the bin stays on it.
    }
    // The tone at centre over the bins of its lobe and the floor of Ring bins on each side, which hold
    // its skirt too: two equations, two unknowns. Not past DC's lobe or the band's last bin.
    bool measure(double centre,const Leak *leak,Tone &tone) const {
        const int low=int(std::ceil(centre-Lobe[window_])),high=int(std::floor(centre+Lobe[window_]));
        if (low-Ring<int(SpectrumPeak::First[window_]) || high+Ring+1>=bins_) return false;
        const ToneShape shape(window_,count_,centre-low);
        constexpr int MaximumSpan=2*Lobe[unsigned(SpectrumWindow::Blackman)]+1; // The widest lobe's bins.
        double power[MaximumSpan],share[MaximumSpan];
        double span=0,spanShare=0,ring=0,ringShare=0;
        for (int k=low-Ring;k<=high+Ring;++k) {
            double p=square(magnitudes_[k]);
            if (leak) p-=leak->power*square(leak->shape(k-leak->base));
            const double g=square(shape(k-low));
            if (k<low || k>high) { ring+=p; ringShare+=g; continue; }
            power[k-low]=p; share[k-low]=g;
            span+=p; spanShare+=g;
        }
        const int width=high-low+1,ringWidth=2*Ring;
        const double determinant=spanShare*ringWidth-ringShare*width;
        if (!(determinant>0)) return false;
        tone.power=(span*ringWidth-ring*width)/determinant; // Below 0 over a floor alone.
        const double floor=std::max((ring-tone.power*ringShare)/ringWidth,0.);
        tone.signal=tone.power*spanShare; tone.floor=floor*width;
        double departure=0;
        for (int i=0;i<width;++i) departure+=std::abs(power[i]-floor-tone.power*share[i]);
        tone.residual=span>0 ? departure/span : 0;
        return true;
    }
private:
    const float *magnitudes_;
    int bins_;
    unsigned window_,count_;
};
}
SpectrumThd SpectrumThd::estimate(const SpectrumResult &r,const float *magnitudes,SpectrumWindow window) {
    SpectrumThd thd;
    const unsigned w=unsigned(window);
    if (!r.valid || !r.hasPeak || !magnitudes || w>3 || r.count<2 || r.peakBin<1 || r.peakBin+1>=r.bins) return thd;
    const Bins bins(magnitudes,r.bins,w,r.count);
    const double centre=bins.centre(r.peakBin);
    Tone fundamental;
    if (centre<Spacing[w] || (window==SpectrumWindow::Rectangular && std::abs(centre-std::round(centre))>CoherentTolerance) ||
        !bins.measure(centre,nullptr,fundamental) || !(fundamental.power>0) ||
        fundamental.signal<MinimumSnr*fundamental.floor || fundamental.residual>ShapeTolerance ||
        fundamental.power>=square(FullScale)) return thd;
    const int base=int(std::floor(centre));
    const Leak leak{fundamental.power,base,ToneShape(w,r.count,centre-base)};
    // The peak may be H2 or H3 of a weaker fundamental; then its "harmonics" are not the signal's.
    for (unsigned m=2;m<=3;++m) {
        Tone below;
        if (centre/m>=Spacing[w] && bins.measure(centre/m,&leak,below) &&
            below.power>=Ambiguity*fundamental.power && below.signal>=Significance*below.floor) return thd;
    }
    double harmonics=0;
    uint8_t highest=1;
    for (unsigned h=2;h<=MaximumHarmonic;++h) {
        Tone harmonic;
        if (!bins.measure(centre*h,&leak,harmonic)) break;
        harmonics+=harmonic.power; highest=uint8_t(h);
    }
    if (highest<2) return thd;
    // Each harmonic's estimate is unbiased over the floor; only their sum is kept from going below 0.
    thd.percent=float(100*std::sqrt(std::max(harmonics,0.)/fundamental.power));
    thd.highestHarmonic=highest;
    return thd;
}
} // namespace openosc::scope
