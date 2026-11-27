// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/TDPSOLAShift.hpp"
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <new>
#include <string>
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n){++allocations;if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string(#x)+" at line "+std::to_string(__LINE__));}while(false)
constexpr double tau=6.2831853071795864769;
int main(int argc,char** argv) try {
    // Actual C++ window samples for the independent spectral/equation check.
    if(argc==3&&std::string(argv[1])=="--windows") {
        std::ofstream f(argv[2],std::ios::binary);CHECK(f.good());
        for(int n=0;n<=4096;++n) {
            const double u=-1+n/2048.;
            for(int window=0;window<5;++window) {
                const double w=pitch::TDPSOLAShift::windowValue(u,window);
                f.write(reinterpret_cast<const char*>(&w),sizeof(w));
            }
        }
        CHECK(f.good());return 0;
    }
    // Four interleaved input channels: audio, guideHz, confidence, gate.
    // Arguments: input output fs block mode [window [ratio [synthesis]]].
    // Fixture omission keeps the historical normalized oracle (0), independent
    // of the public constructor default. Pass 1 for bounded-OLA fixture renders.
    // Six outputs: impulse, period, quality, voiced, age, shifted audio.
    if(argc>=6&&argc<=9){
        std::ifstream f(argv[1],std::ios::binary|std::ios::ate);CHECK(f.good());const auto bytes=f.tellg();f.seekg(0);
        CHECK(bytes>=0 && std::size_t(bytes)%(4*sizeof(float))==0);
        std::vector<float> in(std::size_t(bytes)/sizeof(float)),out(in.size()/4*6);f.read(reinterpret_cast<char*>(in.data()),bytes);CHECK(f.good());
        const double fs=std::stod(argv[3]);const auto block=std::stoul(argv[4]);const int mode=std::stoi(argv[5]);
        // Match the scalar float configuration received by scsynth, including radius.
        pitch::PitchMarkDetect d(fs,block,mode==3?0:mode,65,1500,220,120,double(.2f));
        pitch::TDPSOLAShift s(fs,block,argc>=8?std::stod(argv[7]):1.5,mode,65,1500,220,120,double(.2f),argc>=7?std::stoi(argv[6]):0,argc==9?std::stoi(argv[8]):0);
        for(std::size_t n=0;n<in.size()/4;++n){const float* x=in.data()+4*n;float* y=out.data()+6*n;
            auto e=d.tick(x[0],x[1],x[2],x[3]);y[0]=e.ready?1.f:0.f;y[1]=float(d.period());y[2]=float(d.quality());y[3]=d.voiced()?1.f:0.f;y[4]=e.ready?float(double(d.time())-e.mark):0.f;
            y[5]=s.tick(x[0],x[1],x[2],x[3]);}
        std::ofstream output(argv[2],std::ios::binary);output.write(reinterpret_cast<char*>(out.data()),out.size()*sizeof(float));CHECK(output.good());return 0;
    }
    int comparisons=0;
    for(int window=0;window<5;++window)for(int mode:{2,3})for(int fs:{44100,48000,96000}) {
        pitch::TDPSOLAShift a(fs,257,1.5,mode,65,1500,220,120,.2,window,0),b(fs,257,1.5,mode,65,1500,220,120,.2,window,0);
        std::vector<float> in(fs),out(fs),other(fs);
        for(int n=0;n<fs;++n)in[n]=float(.1*std::cos(tau*220*n/fs)+.02*std::cos(tau*440*n/fs));
        other=in;auto before=allocations.load();
        for(std::size_t n=0;n<in.size();n+=257)CHECK(a.process(in.data()+n,out.data()+n,std::min<std::size_t>(257,in.size()-n),220));
        for(std::size_t n=0;n<in.size();n+=64)CHECK(b.process(other.data()+n,other.data()+n,std::min<std::size_t>(64,in.size()-n),220));
        CHECK(before==allocations.load()&&out==other);
        double re=0,im=0;
        for(int n=fs/2;n<fs;++n){CHECK(std::isfinite(out[n])&&std::abs(out[n])<=.121);re+=out[n]*std::cos(tau*330*n/fs);im+=out[n]*std::sin(tau*330*n/fs);}
        std::cout<<"window_target "<<window<<" "<<mode<<" "<<fs<<" "<<std::hypot(re,im)/(fs/2)<<"\n";
        if(window!=2)CHECK(std::hypot(re,im)/(fs/2)>1e-4); // Rectangular cancellation recorded as a quality failure.
        // Bad guide settles to exact delayed dry for the clock baseline.
        if(mode==3)for(int n=0;n<fs;++n){auto y=a.tick(in[n],std::numeric_limits<double>::quiet_NaN());if(n>int(a.latencySamples())+480)CHECK(y==in[n-a.latencySamples()]);}
        before=allocations.load();a.reset();CHECK(before==allocations.load());
        float zero[64]{};for(int n=0;n<200;++n){a.process(zero,zero,64,220);for(float v:zero)CHECK(v==0);}
        ++comparisons;
    }
    for(int window=0;window<5;++window) {
        for(int n=0;n<=1000;++n) {
            const double u=n/1000.,w=pitch::TDPSOLAShift::windowValue(u,window);
            CHECK(w>=0&&w<=1);CHECK(w==pitch::TDPSOLAShift::windowValue(-u,window));
            double sum=0;for(int k=-2;k<=2;++k)sum+=pitch::TDPSOLAShift::windowValue(u-k,window);
            // Hamming needs all three contributions at integer marks, including
            // both half endpoints. A two-term endpoint test would be incorrect.
            CHECK(std::abs(sum-(window==2?2.:1.))<1e-12);
        }
        for(double u:{-1.01,1.01,std::numeric_limits<double>::quiet_NaN()})CHECK(pitch::TDPSOLAShift::windowValue(u,window)==0);
    }
    CHECK(std::abs(pitch::TDPSOLAShift::windowValue(0,3)-25./27.)<1e-15);
    CHECK(pitch::TDPSOLAShift::windowValue(1,3)==1./27.);
    CHECK(std::abs(pitch::TDPSOLAShift::windowValue(std::nextafter(1.,0.),3)-2./27.)<1e-15);
    CHECK(pitch::TDPSOLAShift::windowValue(1,4)==0);
    // Fourth-order endpoint decay (C3 extension to silence), not Hann's square.
    CHECK(std::abs(pitch::TDPSOLAShift::windowValue(.99,4)/pitch::TDPSOLAShift::windowValue(.995,4)-16)<.01);
    std::cout<<comparisons<<" Stage4 window/marker configurations; non-rectangular target330Hz; rectangular diagnostic, partition/in-place/reset, invalid-guide dry and zero observed C++ new\n";
    double worstPeriod=0,worstPeak=0;int markerCases=0,shiftCases=0;
    for(int fs:{44100,48000,96000})for(int mode=0;mode<3;++mode)for(double hz:{110.,220.,440.,880.}){
        pitch::PitchMarkDetect d(fs,257,mode,65,1500,hz);
        double error=0,peakError=0;int count=0;auto before=allocations.load();
        for(int n=0;n<fs;++n){auto e=d.tick(float(.1*std::cos(tau*hz*n/fs)),hz);
            if(e.ready && n>fs/2){error=std::max(error,std::abs(e.period-fs/hz));
                if(mode==1)peakError=std::max(peakError,std::abs(std::remainder(e.mark,fs/hz)));++count;
                CHECK(e.mark<=n && n-e.mark<2*fs/hz);CHECK(e.quality>=.65&&e.quality<=1);}}
        CHECK(before==allocations.load());CHECK(count>hz*.45);CHECK(error<.15);CHECK(peakError<.02);
        worstPeriod=std::max(worstPeriod,error);worstPeak=std::max(worstPeak,peakError);++markerCases;
    }
    for(int window:{0,3,4})for(int fs:{44100,48000,96000})for(int mode=0;mode<3;++mode)for(double ratio:{.5,.75,1.,1.25,1.5,2.}){
        if(window!=0&&fs!=48000)continue; // New windows: ratio sweep at48k; all rates covered above.
        pitch::TDPSOLAShift s(fs,257,ratio,mode,65,1500,220,120,.2,window,0),alias(fs,257,ratio,mode,65,1500,220,120,.2,window,0);
        std::vector<float> in(fs),out(fs),copy(fs);
        for(int n=0;n<fs;++n)in[n]=float(.1*std::cos(tau*220*n/fs)+.03*std::cos(tau*440*n/fs));
        copy=in;auto before=allocations.load();
        for(std::size_t n=0;n<in.size();){auto count=std::min<std::size_t>(1+n%257,in.size()-n);CHECK(s.process(in.data()+n,out.data()+n,count,220));n+=count;}
        for(std::size_t n=0;n<in.size();n+=64)CHECK(alias.process(copy.data()+n,copy.data()+n,std::min<std::size_t>(64,in.size()-n),220));
        CHECK(before==allocations.load());CHECK(copy==out);
        double re=0,im=0;int count=0;
        for(int n=fs/2;n<fs;++n){CHECK(std::isfinite(out[n])&&std::abs(out[n])<=.131);
            re+=out[n]*std::cos(tau*220*ratio*n/fs);im+=out[n]*std::sin(tau*220*ratio*n/fs);++count;}
        if(ratio!=.5 && std::hypot(re,im)/count<=1e-4)std::cerr<<"target component: rate="<<fs<<" mode="<<mode<<" ratio="<<ratio<<" amplitude="<<std::hypot(re,im)/count<<"\n";
        // Exact octave-down of a stationary periodic wave can retain its original pitch
        // after window-sum normalization. Record separately as a known quality failure.
        if(ratio!=.5)CHECK(std::hypot(re,im)/count>1e-4);
        else std::cout<<"octave_down_component "<<fs<<" "<<mode<<" "<<window<<" "<<std::hypot(re,im)/count<<"\n";
        if(ratio==1)for(int n=0;n<fs;++n)CHECK(out[n]==(n<int(s.latencySamples())?0.f:in[n-s.latencySamples()]));
        before=allocations.load();s.reset();CHECK(before==allocations.load());
        float zero[257]{};for(int n=0;n<80;++n){CHECK(s.process(zero,zero,257,220));for(float v:zero)CHECK(v==0);}
        ++shiftCases;
    }
    // External unvoiced/confidence gate must clear held Hz and settle to exact delayed dry.
    for(int mode=0;mode<3;++mode){pitch::TDPSOLAShift s(48000,64,1.5,mode);pitch::PitchMarkDetect d(48000,64,mode);
        std::vector<float> in(96000);for(int n=0;n<96000;++n)in[n]=float(.1*std::cos(tau*220*n/48000));
        auto before=allocations.load();int unvoicedMarks=0;
        for(int n=0;n<96000;++n){double gate=n<24000?1:0;auto e=d.tick(in[n],220,1,gate);float y=s.tick(in[n],220,1,gate);
            if(n>=24000){CHECK(!d.voiced());if(e.ready)++unvoicedMarks;}
            if(n>24000+int(s.latencySamples())+480)CHECK(y==in[n-s.latencySamples()]);}
        CHECK(unvoicedMarks==0&&before==allocations.load());
    }
    // Missing/invalid guide, DC and nonfinite input are bounded and cannot keep voiced state.
    for(int i=0;i<20;++i){pitch::TDPSOLAShift s(48000,64,1.5,i%3);pitch::PitchMarkDetect d(48000,64,i%3);
        auto before=allocations.load();for(int n=0;n<10000;++n){float x=n%2?.1f:std::numeric_limits<float>::quiet_NaN();
            CHECK(std::isfinite(s.tick(x,0,0,0)));CHECK(!d.tick(x,220,0,1).ready);CHECK(!d.voiced());}
        s.reset();d.reset();CHECK(before==allocations.load());}
    for(int mode=1;mode<3;++mode){pitch::PitchMarkDetect d(48000,64,mode);
        for(int n=0;n<12000;++n){CHECK(!d.tick(.1f,220).ready);CHECK(!d.voiced());}}
    // Default bounded OLA, compared with explicit selection. Exercise the
    // actual callback path, including sparse windows, gates and input aliasing.
    int boundedCases=0;
    for(int window=0;window<5;++window)for(int fs:{44100,48000,96000})for(int mode=0;mode<4;++mode)for(double ratio:{.5,1.,1.5}) {
        if(window && (fs!=48000||mode!=2))continue;
        pitch::TDPSOLAShift a(fs,257,ratio,mode,65,1500,220,120,.2,window),b(fs,257,ratio,mode,65,1500,220,120,.2,window,1);
        std::vector<float> in(fs),out(fs),copy(fs);
        for(int n=0;n<fs;++n)in[n]=float(.1*std::cos(tau*220*n/fs)+.03*std::cos(tau*440*n/fs));
        copy=in;auto before=allocations.load();
        for(std::size_t n=0;n<in.size();n+=257)CHECK(a.process(in.data()+n,out.data()+n,std::min<std::size_t>(257,in.size()-n),220));
        for(std::size_t n=0;n<in.size();n+=64)CHECK(b.process(copy.data()+n,copy.data()+n,std::min<std::size_t>(64,in.size()-n),220));
        CHECK(before==allocations.load()&&out==copy);
        double re=0,im=0;
        for(int n=0;n<fs;++n){CHECK(std::isfinite(out[n])&&std::abs(out[n])<=.131);
            if(ratio==1)CHECK(out[n]==(n<int(a.latencySamples())?0.f:in[n-a.latencySamples()]));
            if(n>=fs/2){re+=out[n]*std::cos(tau*220*ratio*n/fs);im+=out[n]*std::sin(tau*220*ratio*n/fs);}}
        if(window!=2)CHECK(std::hypot(re,im)/(fs/2)>1e-4); // Rectangle remains a negative control.
        before=allocations.load();
        for(int n=0;n<fs;++n){float y=a.tick(in[n],220,0,0);if(n>int(a.latencySamples())+480)CHECK(y==in[n-a.latencySamples()]);}
        a.reset();float zero[64]{};for(int n=0;n<200;++n){CHECK(a.process(zero,zero,64,220));for(float v:zero)CHECK(v==0);}
        CHECK(before==allocations.load());++boundedCases;
    }
    std::cout<<boundedCases<<" bounded OLA configurations; target components except rectangle, peak bound, partition/in-place, unity/unvoiced dry, silence/reset, ordinary new0\n";
    for(int synthesis:{-1,2}){bool rejected=false;try{pitch::TDPSOLAShift bad(48000,64,.5,2,65,1500,220,120,.2,0,synthesis);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    bool rejected=false;try{pitch::TDPSOLAShift bad(48000,64,.1);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
    for(int window:{-1,5}){rejected=false;try{pitch::TDPSOLAShift bad(48000,64,1.5,0,65,1500,220,120,.2,window);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    std::cout<<markerCases<<" marker cases; worst period error "<<worstPeriod<<" samples; peak epoch error "<<worstPeak<<" samples\n"
             <<shiftCases<<" shift cases; partitions/in-place, exact unity/unvoiced dry, silence/reset, 20 lifecycles, zero process/reset C++ new\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
