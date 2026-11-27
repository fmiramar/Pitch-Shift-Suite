// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/LPPSOLAShift.hpp"
#include <atomic>
#include <chrono>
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
template<class T>std::vector<T> read(const char* path){std::ifstream f(path,std::ios::binary|std::ios::ate);CHECK(f.good());auto bytes=f.tellg();CHECK(bytes>=0&&std::size_t(bytes)%sizeof(T)==0);f.seekg(0);std::vector<T> x(std::size_t(bytes)/sizeof(T));f.read(reinterpret_cast<char*>(x.data()),bytes);CHECK(f.good());return x;}
int main(int argc,char** argv) try {
    // Standalone fixed-frame coefficient export for NumPy SVD comparison.
    if(argc==6&&std::string(argv[1])=="--fit") {
        auto x=read<double>(argv[2]);const auto frame=std::stoul(argv[5]);CHECK(frame>34&&x.size()%frame==0);
        pitch::LPCovariance16 fit(frame,std::stod(argv[4]));std::ofstream f(argv[3],std::ios::binary);
        for(std::size_t n=0;n<x.size();n+=frame){pitch::LPCovariance16::Reflection k{};double row[17]{};row[0]=fit.fit(x.data()+n,k);std::copy(k.begin(),k.end(),row+1);f.write(reinterpret_cast<char*>(row),sizeof(row));}CHECK(f.good());return 0;
    }
    // Input4 channels: audio,guideHz,confidence,voiced. Output1 raw float channel.
    // Omit the final mode argument to exercise the public constructor default.
    if(argc==6||argc==7) {
        auto x=read<float>(argv[1]);CHECK(x.size()%4==0);std::vector<float> y(x.size()/4);
        auto block=std::stoul(argv[4]);auto s=argc==6?
            pitch::LPPSOLAShift(std::stod(argv[3]),block,std::stod(argv[5])):
            pitch::LPPSOLAShift(std::stod(argv[3]),block,std::stod(argv[5]),std::stoi(argv[6]));
        auto before=allocations.load();double maximum=0,total=0;
        for(std::size_t n=0;n<y.size();n+=block) {
            auto start=std::chrono::steady_clock::now();
            for(std::size_t j=n;j<std::min(n+block,y.size());++j)y[j]=s.tick(x[4*j],x[4*j+1],x[4*j+2],x[4*j+3]);
            auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();total+=elapsed;maximum=std::max(maximum,elapsed);
        }
        CHECK(before==allocations.load());for(float v:y)CHECK(std::isfinite(v));
        std::ofstream f(argv[2],std::ios::binary);f.write(reinterpret_cast<char*>(y.data()),y.size()*sizeof(float));CHECK(f.good());
        auto d=s.diagnostics();std::cout<<"{\"latency\":"<<s.latencySamples()<<",\"fits\":"<<d.fits<<",\"rejected\":"<<d.rejected<<",\"silent\":"<<d.silent<<",\"resets\":"<<d.resets<<",\"late_grains\":"<<d.lateGrains<<",\"ordinary_new\":0,\"max_block_seconds\":"<<maximum<<",\"processing_seconds\":"<<total<<"}\n";return 0;
    }
    for(int fs:{44100,48000,96000})for(int mode:{1,3}) {
        pitch::LPPSOLAShift a(fs,257,1.5,mode);
        // Compare explicit frequencyClock with the omitted-argument default.
        auto b=mode==3?pitch::LPPSOLAShift(fs,257,1.5):pitch::LPPSOLAShift(fs,257,1.5,mode);
        std::vector<float> x(fs/2),y(x.size()),z(x.size());
        for(std::size_t n=0;n<x.size();++n)x[n]=n%(fs/300)==0?.05f:0.f;
        z=x;auto before=allocations.load();
        for(std::size_t n=0;n<x.size();n+=257)CHECK(a.process(x.data()+n,y.data()+n,std::min<std::size_t>(257,x.size()-n),300));
        for(std::size_t n=0;n<x.size();n+=64)CHECK(b.process(z.data()+n,z.data()+n,std::min<std::size_t>(64,x.size()-n),300));
        CHECK(before==allocations.load()&&z==y);CHECK(a.diagnostics().lateGrains==0&&a.diagnostics().resets==0);
        for(float v:y)CHECK(std::isfinite(v)&&std::abs(v)<1);
        before=allocations.load();a.reset();CHECK(before==allocations.load());
        for(int n=0;n<fs/2;++n)CHECK(a.tick(0,300)==0);
        a.reset();before=allocations.load();
        // Explicit unvoiced state settles to delayed dry, hostile nonfinite audio sanitized.
        for(std::size_t n=0;n<x.size();++n) {
            float v=a.tick(x[n],std::numeric_limits<double>::quiet_NaN(),0,0);
            CHECK(v==(n<a.latencySamples()?0.f:x[n-a.latencySamples()]));
        }
        for(int n=0;n<10000;++n)CHECK(std::isfinite(a.tick(std::numeric_limits<float>::infinity(),300,0,0)));
        CHECK(before==allocations.load());
    }
    // Exercise the recursive-output guard deliberately, without an audio device.
    {pitch::LPPSOLAShift s(48000,64,1.5,3);auto before=allocations.load();
     for(int n=0;n<24000;++n)CHECK(std::isfinite(s.tick(n%160==0?100.f:0.f,300)));
     CHECK(s.diagnostics().resets>0&&before==allocations.load());s.reset();CHECK(s.diagnostics().resets==0);}
    for(double rate:{0.,96001.,std::numeric_limits<double>::quiet_NaN()}){bool rejected=false;try{pitch::LPPSOLAShift bad(rate,64);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    for(double ratio:{.49,2.01,std::numeric_limits<double>::quiet_NaN()}) {bool rejected=false;try{pitch::LPPSOLAShift bad(48000,64,ratio);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    for(int mode:{0,2,4}){bool rejected=false;try{pitch::LPPSOLAShift bad(48000,64,1.5,mode);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    std::cout<<"PASS 6 rate/marker cases, partitions/in-place, reset/silence, unvoiced dry, invalid/nonfinite controls; zero ordinary process/reset new\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
