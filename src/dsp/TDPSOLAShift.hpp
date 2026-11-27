// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PitchMarkDetect.hpp"
#include <limits>

namespace pitch {
// Simple OLA, Moulines/Charpentier sections 1.1-1.5, with project causal policies.
// Nearest analysis-mark mapping at fixed duration, unity-speed waveform copies.
class TDPSOLAShift {
    using Mark=PitchMarkDetect::Event;
    static constexpr double pi=3.14159265358979323846;
    PitchMarkDetect detector_;
    double ratio_, next_=0, mix_=0, fadeStep_;
    double rate_, minHz_, maxHz_, clock_=0, lastClockPeriod_=0;
    int mode_, window_, synthesis_;
    bool clockActive_=false;
    std::size_t maxBlock_, delay_, head_=0, count_=0;
    std::vector<double> sum_, weight_;
    std::vector<unsigned char> gate_;
    std::vector<Mark> pending_;
    Mark previous_;

    void grain(const Mark& m,double s) noexcept {
        const double center=s+delay_;
        const auto begin=std::int64_t(std::ceil(center-m.period));
        const auto end=std::int64_t(std::floor(center+m.period));
        for(auto n=begin;n<=end;++n) {
            if(n<detector_.time() || n-detector_.time()>=std::int64_t(sum_.size()))continue;
            const double offset=double(n)-center;
            const double w=windowValue(offset/m.period,window_);
            const auto slot=std::size_t(n)%sum_.size();
            sum_[slot]+=w*detector_.read(m.mark+offset); weight_[slot]+=w;
        }
    }
    void mapped(const Mark& m) noexcept {
        if(!previous_.ready || m.mark-previous_.mark>1.5*std::max(m.period,previous_.period)) {
            previous_=m; next_=m.mark; return;
        }
        const double boundary=.5*(previous_.mark+m.mark);
        // Bounded by guide range and ratio. Never replay a stale timeline.
        const int limit=4*detector_.maxPeriod()+8;
        int launches=0;
        while(next_<boundary && launches++<limit) {
            grain(previous_,next_); next_+=previous_.period/ratio_;
        }
        previous_=m;
    }
public:
    // RBJ 1995 sections 5.4/5.5; exact formulas and boundary conventions in A18.
    // Preserve the Stage4a two-period rectangular diagnostic (paper uses one).
    static double windowValue(double u,int window=0) noexcept {
        if(!std::isfinite(u)||std::abs(u)>1)return 0;
        if(window==1)return 1-std::abs(u);
        if(window==2)return std::abs(u)==1?.5:1.;
        if(window==3)return std::abs(u)==1?1./27.:.5+(23./54.)*std::cos(pi*u);
        if(window==4) {
            // Equivalent to 1/2 + 9/16 cos(pi*u) - 1/16 cos(3*pi*u).
            // Factored form avoids cancellation to negative weights near +/-1.
            const double c=std::cos(pi*u),onePlus=1+c;
            return .25*onePlus*onePlus*(2-c);
        }
        return .5*(1+std::cos(pi*u));
    }
    TDPSOLAShift(double rate,std::size_t maxBlock,double ratio=1.5,int mode=0,
                 double minHz=65,double maxHz=1500,double center=220,double bandwidth=120,double radius=.2,int window=0,int synthesis=1)
        :detector_(rate,maxBlock,mode==3?0:mode,minHz,maxHz,center,bandwidth,radius),ratio_(ratio),
         fadeStep_(1/(.005*rate)),rate_(rate),minHz_(minHz),maxHz_(maxHz),mode_(mode),window_(window),synthesis_(synthesis),maxBlock_(maxBlock) {
        if(!std::isfinite(ratio)||ratio<.5||ratio>2||mode<0||mode>3||window<0||window>4||synthesis<0||synthesis>1)throw std::invalid_argument("Invalid TDPSOLAShift ratio/mode/window/synthesis");
        delay_=8*std::size_t(detector_.maxPeriod())+2*maxBlock+8;
        sum_.resize(delay_+8*detector_.maxPeriod()+32); weight_.resize(sum_.size());
        gate_.resize(delay_+1); pending_.resize(detector_.maxPeriod()+4);
    }
    std::size_t latencySamples() const noexcept { return delay_; }
    void reset() noexcept {
        detector_.reset(); std::fill(sum_.begin(),sum_.end(),0); std::fill(weight_.begin(),weight_.end(),0);
        std::fill(gate_.begin(),gate_.end(),0); head_=count_=0; previous_={}; next_=mix_=0; clock_=lastClockPeriod_=0; clockActive_=false;
    }
    float tick(float input,double guideHz=0,double confidence=1,double voiced=1) noexcept {
        // In comparison mode the detector supplies history only; no waveform search.
        auto event=detector_.tick(input,guideHz,mode_==3?0:confidence,voiced);
        bool reliable=detector_.voiced();
        if(mode_==3) {
            reliable=std::isfinite(guideHz)&&guideHz>=minHz_&&guideHz<=maxHz_&&
                     std::isfinite(confidence)&&confidence>=.6&&std::isfinite(voiced)&&voiced>.5;
            if(!reliable){clockActive_=false;previous_={};}
            else {
                const double p=rate_/guideHz,now=double(detector_.time());
                if(!clockActive_||std::abs(p/lastClockPeriod_-1)>.25) {
                    clock_=now;clockActive_=true;previous_={};
                }
                lastClockPeriod_=p;
                if(now>=clock_) {event={clock_,p,1,true};clock_+=p;}
            }
        }
        const auto now=detector_.time();
        if(event.ready && count_<pending_.size()) { pending_[(head_+count_)%pending_.size()]=event; ++count_; }
        // Fractional interpolation needs ceil(m+T), plus a conservative sample.
        while(count_ && double(now)>=std::ceil(pending_[head_].mark+pending_[head_].period)+1) {
            mapped(pending_[head_]); head_=(head_+1)%pending_.size(); --count_;
        }
        gate_[std::size_t(now)%gate_.size()]=reliable?1:0;
        const double dry=detector_.read(double(now)-delay_);
        const double target=now>=std::int64_t(delay_)?gate_[std::size_t(now-delay_)%gate_.size()]:0;
        mix_+=std::clamp(target-mix_,-fadeStep_,fadeStep_);
        const auto slot=std::size_t(now)%sum_.size(); const double w=weight_[slot];
        // Optional bounded OLA retains the grain envelope when w<1. Dividing
        // it away and filling with dry can erase octave-down periodicity.
        // This is a project policy, not a correction to the paper's formula.
        // Nonnegative windows / max(1,w) keep the wet sum bounded by input.
        const double wet=synthesis_==1?sum_[slot]/std::max(1.,w):(w>.1?sum_[slot]/w:0);
        const double coverage=synthesis_==1?1.:std::clamp((w-.1)/.4,0.,1.);
        const double out=ratio_==1?dry:dry+(wet-dry)*(mix_*coverage);
        sum_[slot]=weight_[slot]=0;
        return std::isfinite(out)&&std::abs(out)<=std::numeric_limits<float>::max()?float(out):0.f;
    }
    bool process(const float* input,float* output,std::size_t frames,double guideHz=0,
                 double confidence=1,double voiced=1) noexcept {
        if(!output)return false;
        if(!input||frames>maxBlock_){std::fill_n(output,frames,0.f);return false;}
        for(std::size_t i=0;i<frames;++i)output[i]=tick(input[i],guideHz,confidence,voiced);
        return true;
    }
};
}
