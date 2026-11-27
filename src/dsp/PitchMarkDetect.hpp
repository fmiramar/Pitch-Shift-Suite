// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace pitch {
// Project marker policies, not a recovered speech/glottal-closure detector.
// F0 guides predict a search interval; accepted timestamps come from the audio.
class PitchMarkDetect {
public:
    enum Mode { lentBPF=0, guidedPeak=1, guidedCorrelation=2 };
    struct Event { double mark=0, period=0, quality=0; bool ready=false; };
private:
    static constexpr double pi=3.14159265358979323846;
    double rate_, minHz_, maxHz_, radius_, a1_, a2_, gain_;
    double y1_[2]{}, y2_[2]{}, previous_=0, crossing_=-1;
    double anchor_=-1, seed_=-1, guidePeriod_=0, period_=0, quality_=0;
    int mode_, maxPeriod_;
    std::int64_t time_=-1;
    std::vector<float> history_;
    bool voiced_=false;

    double filter(double x) noexcept {
        for(int k=0;k<2;++k) {
            double y=gain_*x-a1_*y1_[k]-a2_*y2_[k];
            if(std::abs(y)<1e-30)y=0;
            y2_[k]=y1_[k]; y1_[k]=y; x=y;
        }
        return x;
    }
    // Demeaned normalized correlation of trailing cycles; <=64 sample pairs.
    // Linear reads permit fractional marks. This is marker refinement, not F0 estimation.
    double correlation(double a,double b,double p) const noexcept {
        const int count=std::min(64,std::max(8,int(p)));
        if(a-p<0 || b-p<0)return 0;
        double sx=0,sy=0,xx=0,yy=0,xy=0;
        for(int j=0;j<count;++j) {
            const double u=-p+(j+.5)*p/count, x=read(a+u), y=read(b+u);
            sx+=x; sy+=y; xx+=x*x; yy+=y*y; xy+=x*y;
        }
        xx-=sx*sx/count; yy-=sy*sy/count; xy-=sx*sy/count;
        if(xx<count*1e-10 || yy<count*1e-10)return 0;
        return std::clamp(xy/std::sqrt(xx*yy),-1.,1.);
    }
    static double vertex(double left,double middle,double right) noexcept {
        const double d=left-2*middle+right;
        return d < -1e-20 ? std::clamp(.5*(left-right)/d,-.5,.5) : 0;
    }
    void lose() noexcept { anchor_=seed_=-1; period_=quality_=0; voiced_=false; }
    Event accept(double m,double p,double q) noexcept {
        if(p<rate_/maxHz_ || p>rate_/minHz_ || q<.65) { lose(); return {}; }
        anchor_=m; period_=p; quality_=std::clamp(q,0.,1.); voiced_=true;
        return {m,p,quality_,true};
    }
public:
    PitchMarkDetect(double rate,std::size_t maxBlock,int mode=0,double minHz=65,
                    double maxHz=1500,double center=220,double bandwidth=120,double searchRadius=.2)
        :rate_(rate),minHz_(minHz),maxHz_(maxHz),radius_(searchRadius),mode_(mode) {
        if(!std::isfinite(rate)||rate<44100||rate>96000||!maxBlock||maxBlock>4096||
           mode<0||mode>2||!std::isfinite(minHz)||!std::isfinite(maxHz)||minHz<40||
           maxHz>2000||maxHz<=minHz||!std::isfinite(center)||center<1||center>=rate/2||
           !std::isfinite(bandwidth)||bandwidth<1||bandwidth>=rate/2||
           !std::isfinite(searchRadius)||searchRadius<.05||searchRadius>.3)
            throw std::invalid_argument("Invalid PitchMarkDetect configuration");
        maxPeriod_=int(std::ceil(rate/minHz));
        history_.resize(16*std::size_t(maxPeriod_)+2*maxBlock+32);
        const double r=std::exp(-pi*bandwidth/rate), w=2*pi*center/rate;
        a1_=-2*r*std::cos(w); a2_=r*r;
        gain_=std::hypot(1+a1_*std::cos(w)+a2_*std::cos(2*w),
                        -a1_*std::sin(w)-a2_*std::sin(2*w));
    }
    int maxPeriod() const noexcept { return maxPeriod_; }
    std::int64_t time() const noexcept { return time_; }
    double period() const noexcept { return period_; }
    double quality() const noexcept { return quality_; }
    bool voiced() const noexcept { return voiced_; }
    // Valid only inside the prepared history and at/before the latest input sample.
    double read(double t) const noexcept {
        if(!std::isfinite(t)||t<0||t>double(time_)||double(time_)-t>=history_.size()-2)return 0;
        const auto n=std::int64_t(std::floor(t)); const double f=t-double(n);
        const double a=history_[std::size_t(n)%history_.size()];
        if(f==0)return a;
        return a+f*(history_[std::size_t(n+1)%history_.size()]-a);
    }
    void reset() noexcept {
        std::fill(history_.begin(),history_.end(),0.f);
        for(int k=0;k<2;++k)y1_[k]=y2_[k]=0;
        time_=-1; previous_=0; crossing_=-1; guidePeriod_=0; lose();
    }
    Event tick(float input,double guideHz=0,double confidence=1,double gate=1) noexcept {
        ++time_; history_[std::size_t(time_)%history_.size()]=std::isfinite(input)?input:0.f;
        const bool reliable=std::isfinite(confidence)&&confidence>=.6&&std::isfinite(gate)&&gate>.5;
        if(mode_==lentBPF) {
            const double v=filter(history_[std::size_t(time_)%history_.size()]);
            Event result;
            if(!reliable) { lose(); crossing_=-1; }
            else if(previous_>0 && v<=0) {
                const double m=double(time_)-1+previous_/(previous_-v), p=m-crossing_;
                if(crossing_>=0 && p>=rate_/maxHz_ && p<=rate_/minHz_)
                    result=accept(m,p,correlation(m,crossing_,p));
                else lose();
                crossing_=m;
            }
            previous_=v;
            if(anchor_>=0 && double(time_)-anchor_>2*maxPeriod_)lose();
            return result;
        }
        if(!reliable||!std::isfinite(guideHz)||guideHz<minHz_||guideHz>maxHz_) {
            lose(); guidePeriod_=0; return {};
        }
        const double p=rate_/guideHz;
        if(guidePeriod_>0 && std::abs(p/guidePeriod_-1)>.25)lose();
        guidePeriod_=p;
        if(anchor_<0) {
            if(seed_<0)seed_=double(time_);
            if(double(time_)<seed_+std::ceil(p)+2)return {};
            // Seed once at a positive waveform maximum over one guide period.
            auto best=std::int64_t(seed_)+1;
            for(auto n=best+1;n<=std::int64_t(seed_+std::ceil(p));++n)
                if(read(double(n))>read(double(best)))best=n;
            anchor_=double(best)+vertex(read(double(best)-1),read(double(best)),read(double(best)+1));
            seed_=-1;
        }
        const double prediction=anchor_+p;
        const auto lo=std::int64_t(std::ceil(prediction-radius_*p));
        const auto hi=std::int64_t(std::floor(prediction+radius_*p));
        if(time_<hi+2)return {};
        const auto score=[&](double t) noexcept {
            return mode_==guidedPeak ? read(t) : correlation(t,anchor_,p);
        };
        auto best=lo; double value=score(double(lo));
        for(auto n=lo+1;n<=hi;++n) {
            const double v=score(double(n));
            if(v>value || (v==value && std::abs(n-prediction)<std::abs(best-prediction))) {
                best=n; value=v;
            }
        }
        const double offset=(best>lo&&best<hi)?vertex(score(double(best)-1),value,score(double(best)+1)):0;
        const double m=double(best)+offset, measured=m-anchor_;
        const double q=correlation(m,anchor_,p);
        return accept(m,measured,q);
    }
};
}
