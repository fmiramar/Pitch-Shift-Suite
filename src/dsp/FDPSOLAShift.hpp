// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "signalsmith-linear/fft.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace pitch {
// Stage5d equations, with supplied excitation epochs and preallocated FFT plans.
class FDPSOLAGrain {
    using Complex=std::complex<double>;
    static constexpr double pi=3.14159265358979323846;
    std::array<signalsmith::linear::SimpleFFT<double>,7> plans_;
    std::vector<Complex> time_,spectrum_,source_,work_,cepstrum_;
    std::vector<double> envelope_;
    double mark_=0,period_=0,synthesis_=0,ratio_=1,peak_=0;
    int mode_=0,n_=256,plan_=0,stage_=10;
    bool valid_=true;
public:
    static constexpr int capacity=16384;
    FDPSOLAGrain():time_(capacity),spectrum_(capacity),source_(capacity),work_(capacity),cepstrum_(capacity),envelope_(capacity/2+1) {
        for(int i=0;i<7;++i)plans_[i].resize(256<<i);
    }
    static double hann(double offset,double halfWidth) noexcept {
        if(std::abs(offset)>halfWidth)return 0;
        return .5*(1+std::cos(pi*offset/halfWidth));
    }
    static int fftSize(double period) noexcept {int n=256;while(n<8*period+2&&n<capacity)n*=2;return n;}
    void begin(double mark,double period,double synthesis,double ratio,int mode) noexcept {
        mark_=mark;period_=period;synthesis_=synthesis;ratio_=ratio;mode_=mode;n_=fftSize(period);plan_=0;
        while((256<<plan_)<n_)++plan_;stage_=0;peak_=0;valid_=true;
    }
    bool valid() const noexcept{return valid_;}
    template<class Read,class Add>
    bool step(Read read,Add add) noexcept {
        const int n=n_,half=n/2;auto& fft=plans_[plan_];
        switch(stage_++) {
        case 0: {
            const auto anchor=std::int64_t(std::floor(mark_));const double delta=mark_-double(anchor);
            for(int j=-half;j<half;++j)time_[std::size_t(j+n)%n]={read(anchor+j)*hann(j-delta,2*period_),0};
            break;
        }
        case 1:fft.fft(time_.data(),spectrum_.data());break;
        case 2: {
            const double delta=mark_-std::floor(mark_);
            for(int k=0;k<=half;++k){spectrum_[k]*=std::polar(1.,2*pi*k*delta/n);peak_=std::max(peak_,std::abs(spectrum_[k]));}
            for(int k=0;k<=half;++k)work_[k]={peak_==0?0:std::log(std::max(std::abs(spectrum_[k])/peak_,1e-6)),0};
            for(int k=1;k<half;++k)work_[n-k]=work_[k];break;
        }
        case 3:fft.ifft(work_.data(),cepstrum_.data());break;
        case 4: {
            std::fill_n(work_.begin(),n,Complex{});work_[0]={cepstrum_[0].real()/n,0};const int q=int(std::floor(period_/4));
            for(int k=1;k<=q;++k){double w=.5*(1+std::cos(pi*k/(q+1)));work_[k]={cepstrum_[k].real()*w/n,0};work_[n-k]={cepstrum_[n-k].real()*w/n,0};}
            break;
        }
        case 5:fft.fft(work_.data(),cepstrum_.data());break;
        case 6:
            for(int k=0;k<=half;++k){envelope_[k]=peak_==0?1:peak_*std::exp(cepstrum_[k].real());if(!std::isfinite(envelope_[k])||envelope_[k]<=0){valid_=false;return true;}source_[k]=spectrum_[k]/envelope_[k];}break;
        case 7: {
            const double fraction=synthesis_-std::floor(synthesis_),spacing=n/period_;
            for(int k=0;k<=half;++k) {
                double q=k/ratio_;
                if(mode_==1){double h=std::floor(k/(ratio_*spacing)+.5),j=std::floor(h*ratio_+.5);q=j*spacing+(k-h*ratio_*spacing)/ratio_;}
                Complex value{};
                if(q>=0&&q<=half){int b=int(std::floor(q));double a=q-b;value=source_[b];if(a>0&&b<half)value=(1-a)*value+a*source_[b+1];}
                work_[k]=value*envelope_[k]*std::polar(1.,-2*pi*k*fraction/n);
            }
            work_[0]={work_[0].real(),0};work_[half]={work_[half].real(),0};
            for(int k=1;k<half;++k)work_[n-k]=std::conj(work_[k]);break;
        }
        case 8:fft.ifft(work_.data(),time_.data());break;
        case 9: {
            const auto anchor=std::int64_t(std::floor(synthesis_));const double width=2*period_/ratio_;
            const auto first=std::int64_t(std::ceil(synthesis_-width)),last=std::int64_t(std::floor(synthesis_+width));
            for(auto i=first;i<=last;++i)if(!std::isfinite(time_[std::size_t(i-anchor+n)%n].real())){valid_=false;return true;}
            for(auto i=first;i<=last;++i){double w=hann(double(i)-synthesis_,width);add(i,w*time_[std::size_t(i-anchor+n)%n].real()/(n*ratio_),w*w);}return true;
        }
        default:return true;
        }
        return false;
    }
};

class FDPSOLAShift {
    struct Mark {double time=0,period=0;bool valid=false;};
    double rate_,ratio_,next_=0,mix_=0,lastEvent_=-1;
    int mode_,maxPeriod_;
    std::size_t maxBlock_,delay_,size_,head_=0,count_=0;
    std::int64_t now_=-1;
    Mark previous_{},first_{};
    struct Job {Mark mark;double synthesis=0;};
    std::vector<Job> jobs_;
    Job job_{};
    std::size_t jobHead_=0,jobCount_=0;
    std::int64_t nextWork_=0,workSpacing_=1;
    bool working_=false;
    FDPSOLAGrain kernel_;
    std::vector<double> input_,sum_,weight_;
    std::vector<unsigned char> gate_;
    std::vector<Mark> pending_;
    bool active_=false;
public:
    struct Diagnostics {std::size_t grains=0,invalidMarks=0,lateGrains=0,failedGrains=0,queueOverruns=0;};
private:
    Diagnostics stats_{};
    static double checkedRate(double rate,std::size_t block){if(!std::isfinite(rate)||rate<44100||rate>96000||!block||block>4096)throw std::invalid_argument("Invalid FDPSOLAShift rate/block");return rate;}
    double read(std::int64_t n) const noexcept {return n<0||n>now_||now_-n>=std::int64_t(size_)?0:input_[std::size_t(n)%size_];}
    void queue(Mark m) noexcept {if(count_==pending_.size()){++stats_.queueOverruns;active_=false;return;}pending_[(head_+count_)%pending_.size()]=m;++count_;}
    void emit(const Mark& m,double s) noexcept {
        const auto first=std::int64_t(std::ceil(s-2*m.period/ratio_))+std::int64_t(delay_);
        const auto last=std::int64_t(std::floor(s+2*m.period/ratio_))+std::int64_t(delay_);
        if(first<now_||last-now_>=std::int64_t(size_)){++stats_.lateGrains;return;}
        if(jobCount_==jobs_.size()){++stats_.queueOverruns;active_=false;return;}
        jobs_[(jobHead_+jobCount_)%jobs_.size()]={m,s};++jobCount_;
    }
    void work() noexcept {
        if(!working_&&jobCount_) {
            job_=jobs_[jobHead_];jobHead_=(jobHead_+1)%jobs_.size();--jobCount_;working_=true;
            kernel_.begin(job_.mark.time,job_.mark.period,job_.synthesis,ratio_,mode_);
            workSpacing_=std::max<std::int64_t>(1,std::int64_t(std::floor(job_.mark.period/(12*ratio_))));nextWork_=now_;
        }
        if(!working_||now_<nextWork_)return;
        if(std::ceil(job_.synthesis-2*job_.mark.period/ratio_)+delay_<double(now_)){++stats_.lateGrains;working_=false;return;}
        const bool done=kernel_.step([&](std::int64_t n){return read(n);},[&](std::int64_t n,double y,double w){auto slot=std::size_t(n+std::int64_t(delay_))%size_;sum_[slot]+=y;weight_[slot]+=w;});
        nextWork_+=workSpacing_;
        if(done){working_=false;++stats_.grains;if(!kernel_.valid())++stats_.failedGrains;}
    }
    void mapped(Mark m) noexcept {
        if(!previous_.valid||m.time-previous_.time>1.5*std::max(m.period,previous_.period)){previous_=m;next_=m.time;return;}
        if(ratio_==1)emit(previous_,previous_.time);
        else {const double boundary=.5*(previous_.time+m.time);int budget=4*maxPeriod_+8;while(next_<boundary&&budget-->0){emit(previous_,next_);next_+=previous_.period/ratio_;}}
        previous_=m;
    }
public:
    FDPSOLAShift(double rate,std::size_t maxBlock,double ratio=1.5,int spectralMode=0)
      :rate_(checkedRate(rate,maxBlock)),ratio_(ratio),mode_(spectralMode),maxPeriod_(int(std::ceil(rate/65))),maxBlock_(maxBlock),
       delay_(16*maxPeriod_+2*maxBlock+8),size_(delay_+8*maxPeriod_+FDPSOLAGrain::capacity+32),
       input_(size_),sum_(size_),weight_(size_),gate_(size_),pending_(maxPeriod_+4) {
        if(!std::isfinite(ratio)||ratio<.5||ratio>2||mode_<0||mode_>1)throw std::invalid_argument("Invalid FDPSOLAShift ratio/mode");
        jobs_.resize(maxPeriod_+4);
    }
    std::size_t latencySamples() const noexcept{return delay_;}
    const Diagnostics& diagnostics() const noexcept{return stats_;}
    void reset() noexcept {
        for(auto* v:{&input_,&sum_,&weight_})std::fill(v->begin(),v->end(),0);std::fill(gate_.begin(),gate_.end(),0);
        head_=count_=jobHead_=jobCount_=0;now_=-1;previous_=first_={};next_=mix_=0;lastEvent_=-1;active_=working_=false;stats_={};
    }
    // trigger>0 is a one-sample notification. age is its nonnegative source-time
    // lookback in samples, e.g. PitchMarkDetect's fifth output. No F0 estimation.
    float tick(float input,float trigger=0,float age=0,float voiced=1) noexcept {
        ++now_;const auto slot=std::size_t(now_)%size_;input_[slot]=std::isfinite(input)?input:0;
        const bool allowed=std::isfinite(voiced)&&voiced>.5;
        if(!allowed){first_={};active_=false;}
        if(allowed&&std::isfinite(trigger)&&trigger>0) {
            const double mark=double(now_)-age;
            if(!std::isfinite(age)||age<0||age>2*maxPeriod_||mark<0||(first_.valid&&mark<=first_.time)) {++stats_.invalidMarks;first_={};active_=false;}
            else if(!first_.valid){first_={mark,0,true};lastEvent_=double(now_);}
            else {
                double period=mark-first_.time;
                // Two float notification ages can straddle an exact range
                // endpoint. Allow their bounded rounding error, then clamp T.
                const double tolerance=2*maxPeriod_*std::numeric_limits<float>::epsilon();
                if(period<rate_/1500-tolerance||period>rate_/65+tolerance){++stats_.invalidMarks;first_={mark,0,true};lastEvent_=double(now_);active_=false;}
                else {
                    period=std::clamp(period,rate_/1500,rate_/65);
                    if(first_.period==0)queue({first_.time,period,true});
                    queue({mark,period,true});first_={mark,period,true};active_=true;lastEvent_=double(now_);
                }
            }
        }
        if(lastEvent_>=0&&double(now_)-lastEvent_>2*maxPeriod_){active_=false;first_={};}
        gate_[slot]=allowed&&active_;
        while(count_&&double(now_)>=std::ceil(pending_[head_].time+2*pending_[head_].period)+1){mapped(pending_[head_]);head_=(head_+1)%pending_.size();--count_;}
        work();
        const double w=weight_[slot],total=sum_[slot];sum_[slot]=weight_[slot]=0;
        if(now_<std::int64_t(delay_))return 0;
        const auto source=std::size_t(now_-std::int64_t(delay_))%size_;
        const double target=gate_[source]&&w>.1&&std::isfinite(total)?1.:0.;mix_+=std::clamp(target-mix_,-1/(.005*rate_),1/(.005*rate_));
        // Incomplete coverage blends toward dry without dividing by a tiny
        // Hann-square sum. Writing the difference this way preserves unity.
        const double dry=input_[source],y=dry+mix_*(total-dry*w)/std::max(.1,w);
        return std::isfinite(y)&&std::abs(y)<=std::numeric_limits<float>::max()?float(y):float(dry);
    }
    bool process(const float* input,float* output,std::size_t count,const float* trigger,const float* age,float voiced=1,bool triggerAudio=true,bool ageAudio=true) noexcept {
        if(!output)return false;if(!input||!trigger||!age||count>maxBlock_){std::fill_n(output,count,0.f);return false;}
        for(std::size_t n=0;n<count;++n)output[n]=tick(input[n],trigger[triggerAudio?n:0],age[ageAudio?n:0],voiced);return true;
    }
};
}
