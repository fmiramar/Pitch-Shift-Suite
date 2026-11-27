// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/PeriodSynchronousShift.hpp"
#include <fstream>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n) {
    ++allocations;if (void* p=std::malloc(n ? n : 1)) return p;throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)
int main(int argc,char** argv) try {
    if(argc==6) {
        std::ifstream file(argv[1],std::ios::binary|std::ios::ate);CHECK(file.good());auto size=file.tellg();file.seekg(0);
        std::vector<float> input(std::size_t(size)/sizeof(float)),output(input.size());file.read(reinterpret_cast<char*>(input.data()),size);
        auto block=std::size_t(std::stoul(argv[4]));pitch::PeriodSynchronousShift engine(std::stod(argv[3]),block,std::stod(argv[5]));
        for(std::size_t n=0;n<input.size();n+=block)CHECK(engine.process(input.data()+n,output.data()+n,std::min(block,input.size()-n)));
        std::ofstream out(argv[2],std::ios::binary);out.write(reinterpret_cast<char*>(output.data()),output.size()*sizeof(float));return 0;
    }
    constexpr double tau=6.283185307179586;
    int cases=0;
    for(int rate:{44100,48000,96000})for(double ratio:{.5,.75,1.,1.25,1.5,2.}) {
        pitch::PeriodSynchronousShift engine(rate,257,ratio),other(rate,257,ratio);
        std::vector<float> in(rate*2),out(in.size()),alias(in.size());
        for(std::size_t n=0;n<in.size();++n) in[n]=float(.1*std::cos(tau*220*n/rate)+.03*std::cos(tau*440*n/rate));
        auto before=allocations.load();
        for(std::size_t n=0;n<in.size();) {auto count=std::min<std::size_t>(1+n%257,in.size()-n);CHECK(engine.process(in.data()+n,out.data()+n,count));n+=count;}
        CHECK(before==allocations.load());
        alias=in;before=allocations.load();
        for(std::size_t n=0;n<in.size();n+=64)CHECK(other.process(alias.data()+n,alias.data()+n,std::min<std::size_t>(64,in.size()-n)));
        CHECK(before==allocations.load() && alias==out);
        double power=0,re=0,im=0;
        for(int n=rate;n<2*rate;++n){double v=out[n];CHECK(std::isfinite(v)&&std::abs(v)<1);power+=v*v;re+=v*std::cos(tau*220*ratio*n/rate);im+=v*std::sin(tau*220*ratio*n/rate);}
        CHECK(power/rate>1e-5 && (re*re+im*im)/(double(rate)*rate)>1e-5);
        if(ratio==1) for(std::size_t n=0;n<out.size();++n)CHECK(out[n]==(n<engine.latencySamples()?0.f:in[n-engine.latencySamples()]));
        before=allocations.load();engine.reset();CHECK(before==allocations.load());
        float zeros[257]{};for(int n=0;n<100;++n){CHECK(engine.process(zeros,zeros,257));for(float x:zeros)CHECK(x==0);}
        if(argc>1 && rate==48000 && ratio==1.5){
            std::ofstream a(std::string(argv[1])+"/input.f32",std::ios::binary),b(std::string(argv[1])+"/output.f32",std::ios::binary);
            a.write(reinterpret_cast<char*>(in.data()),in.size()*sizeof(float));b.write(reinterpret_cast<char*>(out.data()),out.size()*sizeof(float));
            std::cout<<"oracle delay "<<engine.latencySamples()<<"\n";
        }
        ++cases;
    }
    for(int i=0;i<20;++i){pitch::PeriodSynchronousShift engine(48000,64,1.5);float x[64]{};auto before=allocations.load();
        for(int n=0;n<1000;++n){for(int k=0;k<64;++k)x[k]=n%2?std::numeric_limits<float>::quiet_NaN():.1f;CHECK(engine.process(x,x,64));for(float v:x)CHECK(std::isfinite(v));}CHECK(before==allocations.load());}
    bool rejected=false;try{pitch::PeriodSynchronousShift bad(48000,64,0);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);
    std::cout<<cases<<" rate/ratio cases passed; exact unity/partition/reset, aliasing, silence, nonfinite inputs, lifecycle and zero process/reset C++ new\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
