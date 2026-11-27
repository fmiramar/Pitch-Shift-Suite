// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace pitch {
// Lent Fig.12-inspired fixed-duration streaming variant. Buffers prepared on worker.
// Coefficients, bounded gap reanchoring and exact unity bypass are project choices.
class PeriodSynchronousShift {
    struct Mark { std::int64_t m=0; int period=0; };
    struct Resonator { double y1=0,y2=0; };
    static constexpr double pi=3.14159265358979323846;
    double ratio_,a1_,a2_,gain_,previous_=0,s_=0;
    std::size_t maxBlock_,delay_,head_=0,count_=0;
    int minPeriod_,maxPeriod_,maxLaunches_;
    std::int64_t time_=0,lastMark_=-1;
    std::vector<float> history_;
    std::vector<double> future_;
    std::vector<Mark> pending_;
    Resonator sections_[2];
    double filter(double x) noexcept {
        for(auto& section:sections_) {
            double y=gain_*x-a1_*section.y1-a2_*section.y2;
            if(std::abs(y)<1e-30) y=0;
            section.y2=section.y1;section.y1=y;x=y;
        }
        return x;
    }
    float inputAt(std::int64_t t) const noexcept {
        if(t<0 || t>time_ || time_-t>=std::int64_t(history_.size()))return 0;
        return history_[std::size_t(t)%history_.size()];
    }
    void synthesize(Mark mark) noexcept {
        // Reanchor, rather than replay an arbitrarily long stale timeline.
        if(s_<double(mark.m-maxPeriod_) || s_>double(mark.m+2*maxPeriod_))s_=double(mark.m);
        int launches=0;
        while(s_<double(mark.m) && launches++<maxLaunches_) {
            s_+=mark.period/ratio_;
            auto center=std::int64_t(std::floor(s_+.5))+std::int64_t(delay_);
            for(int n=-mark.period;n<=mark.period;++n) {
                auto dest=center+n;
                if(dest<time_ || dest-time_>=std::int64_t(future_.size()))continue;
                double w=.5*(1+std::cos(pi*n/mark.period));
                future_[std::size_t(dest)%future_.size()]+=inputAt(mark.m+n)*w;
            }
        }
    }
public:
    PeriodSynchronousShift(double rate,std::size_t maxBlock,double ratio=1.5,
                           double center=220,double bandwidth=120,double minHz=65,double maxHz=1500)
        :ratio_(ratio),maxBlock_(maxBlock) {
        if(!std::isfinite(rate)||rate<44100||rate>96000||!maxBlock||maxBlock>4096||
           !std::isfinite(ratio)||ratio<.5||ratio>2||!std::isfinite(center)||center<1||center>=rate/2||
           !std::isfinite(bandwidth)||bandwidth<1||bandwidth>=rate/2||
           !std::isfinite(minHz)||!std::isfinite(maxHz)||minHz<40||maxHz>2000||maxHz<=minHz)
            throw std::invalid_argument("Invalid PeriodSynchronousShift configuration");
        minPeriod_=int(std::ceil(rate/maxHz));maxPeriod_=int(std::floor(rate/minHz));
        delay_=6*std::size_t(maxPeriod_)+2*maxBlock_;
        history_.resize(delay_+4*maxPeriod_+8,0);
        future_.resize(delay_+8*maxPeriod_+8,0);
        pending_.resize(std::size_t(maxPeriod_)+2);
        maxLaunches_=2*maxPeriod_/minPeriod_+4;
        double radius=std::exp(-pi*bandwidth/rate),omega=2*pi*center/rate;
        a1_=-2*radius*std::cos(omega);a2_=radius*radius;
        double re=1+a1_*std::cos(omega)+a2_*std::cos(2*omega);
        double im=-a1_*std::sin(omega)-a2_*std::sin(2*omega);
        gain_=std::hypot(re,im);
    }
    std::size_t latencySamples() const noexcept {return delay_;}
    void reset() noexcept {
        std::fill(history_.begin(),history_.end(),0);std::fill(future_.begin(),future_.end(),0);
        for(auto& section:sections_)section={};
        time_=0;lastMark_=-1;previous_=s_=0;head_=count_=0;
    }
    bool process(const float* input,float* output,std::size_t frames) noexcept {
        if(!output)return false;
        if(!input||frames>maxBlock_){std::fill_n(output,frames,0.f);return false;}
        for(std::size_t i=0;i<frames;++i,++time_) {
            float value=std::isfinite(input[i])?input[i]:0.f;
            history_[std::size_t(time_)%history_.size()]=value;
            double v=filter(value);
            if(previous_>0 && v<=0) {
                if(lastMark_>=0) {
                    auto length=time_-lastMark_;
                    if(length>=minPeriod_ && length<=maxPeriod_ && count_<pending_.size()) {
                        pending_[(head_+count_)%pending_.size()]={time_,int(length)};++count_;
                    } else s_=double(time_);
                }
                lastMark_=time_;
            }
            previous_=v;
            while(count_ && time_>=pending_[head_].m+pending_[head_].period) {
                synthesize(pending_[head_]);head_=(head_+1)%pending_.size();--count_;
            }
            auto slot=std::size_t(time_)%future_.size();double wet=future_[slot];future_[slot]=0;
            // Explicit enhanced identity path; other ratios retain raw OLA gain.
            output[i]=ratio_==1 ? inputAt(time_-std::int64_t(delay_)) : (std::isfinite(wet)?float(wet):0.f);
            if(!std::isfinite(output[i]))output[i]=0;
        }
        return true;
    }
};
}
