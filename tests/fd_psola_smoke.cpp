// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp/FDPSOLAShift.hpp"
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
    // Audio, one-sample mark trigger, notification age, voiced; raw mono output.
    if(argc==7) {
        auto x=read<float>(argv[1]);CHECK(x.size()%4==0);std::vector<float> y(x.size()/4);
        auto block=std::stoul(argv[4]);pitch::FDPSOLAShift s(std::stod(argv[3]),block,std::stod(argv[5]),std::stoi(argv[6]));
        auto before=allocations.load();double maximum=0,total=0;
        for(std::size_t n=0;n<y.size();n+=block){auto start=std::chrono::steady_clock::now();for(std::size_t j=n;j<std::min(n+block,y.size());++j)y[j]=s.tick(x[4*j],x[4*j+1],x[4*j+2],x[4*j+3]);double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();total+=elapsed;maximum=std::max(maximum,elapsed);}
        CHECK(before==allocations.load());for(float v:y)CHECK(std::isfinite(v));std::ofstream f(argv[2],std::ios::binary);f.write(reinterpret_cast<char*>(y.data()),y.size()*sizeof(float));CHECK(f.good());
        const auto d=s.diagnostics();std::cout<<"{\"latency\":"<<s.latencySamples()<<",\"grains\":"<<d.grains<<",\"invalid_marks\":"<<d.invalidMarks<<",\"late_grains\":"<<d.lateGrains<<",\"failed_grains\":"<<d.failedGrains<<",\"queue_overruns\":"<<d.queueOverruns<<",\"ordinary_new\":0,\"max_block_seconds\":"<<maximum<<",\"processing_seconds\":"<<total<<"}\n";return 0;
    }
    for(int fs:{44100,48000,96000})for(int mode:{0,1}) {
        pitch::FDPSOLAShift a(fs,257,1,mode),b(fs,257,1,mode);
        std::vector<float> x(fs/2),y(x.size()),z(x.size()),marks(x.size()),ages(x.size());
        for(std::size_t n=0;n<x.size();++n){x[n]=float(.03*std::cos(6.2831853071795864769*300*n/fs));marks[n]=n%(fs/300)==0?1:0;}z=x;auto before=allocations.load();
        for(std::size_t n=0;n<x.size();n+=257)CHECK(a.process(x.data()+n,y.data()+n,std::min<std::size_t>(257,x.size()-n),marks.data()+n,ages.data()+n));
        for(std::size_t n=0;n<x.size();n+=64)CHECK(b.process(z.data()+n,z.data()+n,std::min<std::size_t>(64,x.size()-n),marks.data()+n,ages.data()+n));
        CHECK(before==allocations.load()&&z==y);CHECK(a.diagnostics().lateGrains==0&&a.diagnostics().failedGrains==0&&a.diagnostics().grains>10);
        for(std::size_t n=0;n<x.size();++n)CHECK(std::abs(y[n]-(n<a.latencySamples()?0.f:x[n-a.latencySamples()]))<1e-7);
        before=allocations.load();a.reset();CHECK(before==allocations.load());for(int n=0;n<fs/2;++n)CHECK(a.tick(0,n%(fs/300)==0?1:0)==0);
        a.reset();for(std::size_t n=0;n<x.size();++n)CHECK(a.tick(x[n],0,0,0)==(n<a.latencySamples()?0.f:x[n-a.latencySamples()]));
        for(int n=0;n<10000;++n)CHECK(std::isfinite(a.tick(std::numeric_limits<float>::quiet_NaN(),1,-1)));
        CHECK(a.diagnostics().invalidMarks>0);
    }
    // Exact period endpoints and near-maximum age exercise float timestamp
    // quantization. These previously rejected valid65/1500Hz notifications.
    for(int fs:{44100,48000,96000})for(double hz:{65.,1500.})for(bool delayed:{false,true})for(double ratio:{.5,2.}) {
        pitch::FDPSOLAShift s(fs,64,ratio);const int lag=delayed?2*int(std::ceil(fs/65.))-1:0;
        const double period=fs/hz;int epoch=0;auto before=allocations.load();
        for(int n=0;n<fs;++n){double mark=epoch*period;bool trigger=n==int(std::ceil(mark))+lag;float age=trigger?float(n-mark):0;
            CHECK(std::isfinite(s.tick(float(.01*std::cos(6.2831853071795864769*n/period)),trigger?1.f:0.f,age)));if(trigger)++epoch;}
        const auto d=s.diagnostics();CHECK(before==allocations.load()&&d.grains>10&&d.invalidMarks==0&&d.lateGrains==0&&d.failedGrains==0&&d.queueOverruns==0);
    }
    for(double hz:{64.99,1500.1}){pitch::FDPSOLAShift s(48000,64);int epoch=0;for(int n=0;n<48000;++n){double mark=epoch*48000./hz;bool trigger=n==int(std::ceil(mark));s.tick(0,trigger?1.f:0.f,trigger?float(n-mark):0);if(trigger)++epoch;}CHECK(s.diagnostics().invalidMarks>10&&s.diagnostics().grains==0);}
    for(double r:{.49,2.01,std::numeric_limits<double>::quiet_NaN()}){bool rejected=false;try{pitch::FDPSOLAShift bad(48000,64,r);}catch(const std::invalid_argument&){rejected=true;}CHECK(rejected);}
    std::cout<<"PASS6 rate/mode cases;24 exact endpoint/age/ratio cases; full-pipeline unity, partition/in-place, reset/silence/unvoiced, invalid marks, ordinary new0\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
