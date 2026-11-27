// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace pitch {
// Original weighted covariance variant, not the paper's sample-selective WCA.
// Fixed order16. Row-wise Givens QR avoids normal equations and heap workspace.
// Unlike the offline SVD/pole projection, reject deficient or too-narrow fits.
class LPCovariance16 {
public:
    static constexpr int order=16;
    using Reflection=std::array<double,order>;
    using Polynomial=std::array<double,order+1>;
private:
    std::vector<double> weights_;
    double radius_;
    std::array<Polynomial,order> qr_{};
    const double* input_=nullptr;
    double scale_=0;
    std::size_t row_=0;
    bool finite_=true;
public:
    LPCovariance16(std::size_t frame,double rate):radius_(std::exp(-3.14159265358979323846*10/rate)) {
        if(frame<35||frame>9601||!std::isfinite(rate)||rate<44100||rate>96000)throw std::invalid_argument("Invalid LPC frame/rate");
        weights_.resize(frame-order);
        for(std::size_t n=0;n<weights_.size();++n)
            weights_[n]=std::sqrt(.5*(1-std::cos(6.2831853071795864769*n/(weights_.size()-1))));
    }
    static bool stepDown(Polynomial a,Reflection& k) noexcept {
        for(int m=order;m>0;--m) {
            const double km=a[m];
            if(!std::isfinite(km)||std::abs(km)>=1)return false;
            k[m-1]=km; const auto old=a;
            for(int j=1;j<m;++j)a[j]=(old[j]-km*old[m-j])/(1-km*km);
        }
        return true;
    }
    static Polynomial stepUp(const Reflection& k) noexcept {
        Polynomial a{}; a[0]=1;
        for(int m=1;m<=order;++m) {
            const auto old=a;
            for(int j=1;j<m;++j)a[j]=old[j]+k[m-1]*old[m-j];
            a[m]=k[m-1];
        }
        return a;
    }
    void begin(const double* x) noexcept {
        input_=x;scale_=0;row_=0;finite_=true;qr_={};
        for(std::size_t i=0;i<weights_.size()+order;++i) {
            if(!std::isfinite(x[i]))finite_=false;
            scale_=std::max(scale_,std::abs(x[i]));
        }
    }
    bool advance(std::size_t rows) noexcept {
        if(!finite_||scale_==0){row_=weights_.size();return true;}
        const auto end=std::min(weights_.size(),row_+rows);
        for(;row_<end;++row_) {
            Polynomial v{};const auto n=row_+order;const double w=weights_[row_];
            for(int j=0;j<order;++j)v[j]=(input_[n-1-j]/scale_)*w;
            v[order]=-(input_[n]/scale_)*w;
            for(int j=0;j<order;++j) {
                if(v[j]==0)continue;
                const double h=std::hypot(qr_[j][j],v[j]),c=qr_[j][j]/h,s=v[j]/h;
                qr_[j][j]=h;
                for(int l=j+1;l<=order;++l) {
                    const double a=qr_[j][l],b=v[l];
                    qr_[j][l]=c*a+s*b;v[l]=c*b-s*a;
                }
            }
        }
        return row_==weights_.size();
    }
    // Return0 for silence,1 for accepted full-rank stable fit,-1 for rejection.
    int finish(Reflection& k) noexcept {
        k={};if(!finite_||row_!=weights_.size())return -1;if(scale_==0)return 0;
        double largest=0;
        for(int j=0;j<order;++j)largest=std::max(largest,std::abs(qr_[j][j]));
        Polynomial a{};a[0]=1;
        for(int j=order-1;j>=0;--j) {
            if(std::abs(qr_[j][j])<=1e-10*largest)return -1;
            double v=qr_[j][order];
            for(int l=j+1;l<order;++l)v-=qr_[j][l]*a[l+1];
            a[j+1]=v/qr_[j][j];
        }
        // Schur applied to a[k]/radius^k checks every pole inside radius.
        Polynomial expanded=a;double power=1;
        for(int j=1;j<=order;++j){power*=radius_;expanded[j]/=power;}
        Reflection check{};
        if(!stepDown(expanded,check)||!stepDown(a,k)){k={};return -1;}
        return 1;
    }
    int fit(const double* x,Reflection& k) noexcept {begin(x);advance(weights_.size());return finish(k);}
};

class LPPSOLAShift {
    struct Mark {double mark=0,period=0,quality=0;bool ready=false;};
    using Reflection=LPCovariance16::Reflection;
    using Polynomial=LPCovariance16::Polynomial;
    struct Frame { Reflection k{};std::int64_t center=-1;bool valid=false; };
    struct Control {double hz=0,confidence=0,voiced=0;};
    double rate_,ratio_,clock_=0,lastPeriod_=0,next_=0,mix_=0,anchor_=-1,seed_=-1,guidePeriod_=0;
    int mode_,maxPeriod_;
    std::size_t maxBlock_,frame_,hop_,analysisDelay_,delay_,size_,head_=0,count_=0;
    std::int64_t nextCenter_=0,time_=-1;
    bool clockActive_=false,fitting_=false, previousControlVoiced_=false;
    std::int64_t lastControlChange_=-1;
    std::vector<std::int64_t> controlChanges_;
    LPCovariance16 fit_;
    std::vector<double> input_,residual_,sum_,weight_,scratch_;
    std::vector<unsigned char> gate_,valid_;
    std::vector<Polynomial> coefficients_;
    std::vector<Control> controls_;
    std::vector<Mark> pending_;
    std::array<Frame,16> frames_{};
    Polynomial state_{};
    Mark previous_{};
public:
    struct Diagnostics {std::size_t fits=0,rejected=0,silent=0,resets=0,lateGrains=0;};
private:
    Diagnostics stats_{};
    static double checkedRate(double rate,std::size_t block) {
        if(!std::isfinite(rate)||rate<44100||rate>96000||!block||block>4096)throw std::invalid_argument("Invalid LPPSOLAShift rate/block");
        return rate;
    }
    // Sparse residual impulses can fall between the waveform detector's
    // correlation samples. This new engine therefore searches residual |peaks|
    // directly, using the external guide/voicing as evidence (not an F0 tracker).
    Mark residualMark(std::int64_t n,const Control& control) noexcept {
        const bool reliable=std::isfinite(control.hz)&&control.hz>=65&&control.hz<=1500&&std::isfinite(control.confidence)&&control.confidence>=.6&&std::isfinite(control.voiced)&&control.voiced>.5&&valid_[std::size_t(n)%size_];
        if(!reliable){anchor_=seed_=-1;guidePeriod_=0;return {};}
        const double p=rate_/control.hz;
        if(guidePeriod_>0&&std::abs(p/guidePeriod_-1)>.25)anchor_=seed_=-1;
        guidePeriod_=p;
        auto magnitude=[&](std::int64_t i){return std::abs(read(residual_,double(i),n));};
        if(anchor_<0) {
            if(seed_<0)seed_=double(n);
            if(double(n)<seed_+std::ceil(p)+2)return {};
            auto best=std::int64_t(seed_);
            for(auto j=best+1;j<std::int64_t(seed_+std::ceil(p));++j)if(magnitude(j)>magnitude(best))best=j;
            if(magnitude(best)<=1e-12){seed_=double(n);return {};}
            anchor_=double(best);seed_=-1;
        }
        const double prediction=anchor_+p;
        const auto lo=std::int64_t(std::ceil(prediction-.2*p)),hi=std::int64_t(std::floor(prediction+.2*p));
        if(n<hi+2)return {};
        auto best=lo;for(auto j=lo+1;j<=hi;++j)if(magnitude(j)>magnitude(best))best=j;
        const double middle=magnitude(best),left=magnitude(best-1),right=magnitude(best+1),d=left-2*middle+right;
        if(middle<=1e-12){anchor_=seed_=-1;return {};}
        const double offset=best>lo&&best<hi&&d<0?std::clamp(.5*(left-right)/d,-.5,.5):0;
        const double mark=double(best)+offset,period=mark-anchor_;anchor_=mark;
        if(period<rate_/1500||period>rate_/65){anchor_=seed_=-1;return {};}
        return {mark,period,control.confidence,true};
    }
    double read(const std::vector<double>& data,double t,std::int64_t newest) const noexcept {
        if(t<0||t>double(newest)||double(newest)-t>=size_-2)return 0;
        const auto i=std::int64_t(std::floor(t));const double f=t-double(i),a=data[std::size_t(i)%size_];
        return f==0?a:a+f*(data[std::size_t(i+1)%size_]-a);
    }
    void analyze(std::int64_t now) noexcept {
        const auto start=std::max<std::int64_t>(0,nextCenter_-std::int64_t(frame_/2));
        if(!fitting_) {
            if(now<start+std::int64_t(frame_)-1)return;
            for(std::size_t j=0;j<frame_;++j)scratch_[j]=input_[std::size_t(start+j)%size_];
            fit_.begin(scratch_.data());fitting_=true;
        }
        // At most ceil(validRows/hop) QR rows per sample; same solve/order,
        // completed before the corresponding delayed inverse-filter interval.
        if(!fit_.advance((frame_-LPCovariance16::order+hop_-1)/hop_))return;
        Reflection k{}; const int result=fit_.finish(k);fitting_=false;
        ++stats_.fits;if(result<0)++stats_.rejected;if(result==0)++stats_.silent;
        // Initial shifted boundary frames have the same samples; solve once.
        do {
            frames_[std::size_t(nextCenter_/hop_)%frames_.size()]={k,nextCenter_,result>=0};
            nextCenter_+=hop_;
        }while(start==0&&nextCenter_<=std::int64_t(frame_/2));
    }
    void inverse(std::int64_t n) noexcept {
        const auto index=n/std::int64_t(hop_);
        const auto& left=frames_[std::size_t(index)%frames_.size()];
        const auto& right=frames_[std::size_t(index+1)%frames_.size()];
        const bool valid=left.center==index*std::int64_t(hop_)&&right.center==(index+1)*std::int64_t(hop_)&&left.valid&&right.valid;
        Reflection k{};
        if(valid) {
            const double t=double(n-left.center)/hop_;
            for(int j=0;j<LPCovariance16::order;++j)k[j]=left.k[j]+t*(right.k[j]-left.k[j]);
        }
        const auto slot=std::size_t(n)%size_;const auto a=LPCovariance16::stepUp(k);
        coefficients_[slot]=a;valid_[slot]=valid;
        double e=input_[slot];
        for(int j=1;j<=LPCovariance16::order&&j<=n;++j)e+=a[j]*input_[std::size_t(n-j)%size_];
        residual_[slot]=e;
    }
    void grain(const Mark& m,double s,std::int64_t now) noexcept {
        const double center=s+delay_;
        const auto first=std::int64_t(std::ceil(center-m.period)),last=std::int64_t(std::floor(center+m.period));
        if(first<now){++stats_.lateGrains;return;}
        for(auto n=first;n<=last;++n) {
            if(n-now>=std::int64_t(size_)){++stats_.lateGrains;return;}
            const double offset=double(n)-center,w=.5*(1+std::cos(3.14159265358979323846*offset/m.period));
            const auto slot=std::size_t(n)%size_;
            sum_[slot]+=w*read(residual_,m.mark+offset,now-std::int64_t(analysisDelay_));weight_[slot]+=w;
        }
    }
    void mapped(const Mark& m,std::int64_t now) noexcept {
        if(!previous_.ready||m.mark-previous_.mark>1.5*std::max(m.period,previous_.period)) {
            previous_=m;next_=m.mark;return;
        }
        if(ratio_==1)grain(previous_,previous_.mark,now);
        else {
            const double boundary=.5*(previous_.mark+m.mark);
            int budget=4*maxPeriod_+8;
            while(next_<boundary&&budget-->0){grain(previous_,next_,now);next_+=previous_.period/ratio_;}
        }
        previous_=m;
    }
public:
    // Fixed preset: order16,30ms covariance frames/10ms hop,Hann residual grains.
    LPPSOLAShift(double rate,std::size_t maxBlock,double ratio=1.5,int mode=3)
      :rate_(checkedRate(rate,maxBlock)),ratio_(ratio),mode_(mode),maxPeriod_(int(std::ceil(rate/65))),maxBlock_(maxBlock),
       frame_(std::size_t(std::llround(rate*.03))|1),hop_(std::size_t(std::llround(rate*.01))),
       analysisDelay_(frame_+hop_),delay_(analysisDelay_+8*maxPeriod_+2*maxBlock+8),
       size_(delay_+8*maxPeriod_+frame_+32),fit_(frame_,rate) {
        if(!std::isfinite(ratio)||ratio<.5||ratio>2||(mode!=1&&mode!=3))throw std::invalid_argument("Invalid LPPSOLAShift ratio/mode");
        input_.resize(size_);residual_.resize(size_);sum_.resize(size_);weight_.resize(size_);
        gate_.resize(size_);valid_.resize(size_);coefficients_.resize(size_);controls_.resize(size_);scratch_.resize(frame_);
        pending_.resize(maxPeriod_+4);controlChanges_.resize(size_,-1);
    }
    std::size_t latencySamples() const noexcept{return delay_;}
    std::size_t analysisDelaySamples() const noexcept{return analysisDelay_;}
    const Diagnostics& diagnostics() const noexcept{return stats_;}
    void reset() noexcept {
        for(auto* v:{&input_,&residual_,&sum_,&weight_})std::fill(v->begin(),v->end(),0);
        std::fill(gate_.begin(),gate_.end(),0);std::fill(valid_.begin(),valid_.end(),0);
        std::fill(coefficients_.begin(),coefficients_.end(),Polynomial{});
        frames_={};state_={};previous_={};stats_={};head_=count_=0;nextCenter_=0;time_=-1;
        clock_=lastPeriod_=next_=mix_=guidePeriod_=0;anchor_=seed_=-1;clockActive_=fitting_=previousControlVoiced_=false;lastControlChange_=-1;
        std::fill(controlChanges_.begin(),controlChanges_.end(),-1);
    }
    float tick(float input,double guideHz,double confidence=1,double voiced=1) noexcept {
        const auto now=++time_;const auto slot=std::size_t(now)%size_;
        input_[slot]=std::isfinite(input)?input:0;
        controls_[slot]={guideHz,confidence,voiced};
        const bool controlVoiced=std::isfinite(guideHz)&&guideHz>=65&&guideHz<=1500&&std::isfinite(confidence)&&confidence>=.6&&std::isfinite(voiced)&&voiced>.5;
        // The first control establishes state; it is not an artificial boundary.
        if(now>0&&controlVoiced!=previousControlVoiced_)lastControlChange_=now;
        previousControlVoiced_=controlVoiced;controlChanges_[slot]=lastControlChange_;
        analyze(now);Mark event{};
        if(now>=std::int64_t(analysisDelay_)) {
            const auto n=now-std::int64_t(analysisDelay_);inverse(n);const auto source=std::size_t(n)%size_;
            const auto control=controls_[source];bool reliable=false;
            if(mode_==3) {
                reliable=std::isfinite(control.hz)&&control.hz>=65&&control.hz<=1500&&std::isfinite(control.confidence)&&control.confidence>=.6&&std::isfinite(control.voiced)&&control.voiced>.5;
                if(!reliable){clockActive_=false;previous_={};}
                else {
                    const double period=rate_/control.hz;
                    if(!clockActive_||std::abs(period/lastPeriod_-1)>.25){clock_=double(n);clockActive_=true;previous_={};}
                    lastPeriod_=period;
                    if(double(n)>=clock_){event={clock_,period,1,true};clock_+=period;}
                }
            } else {
                event=residualMark(n,control);reliable=anchor_>=0;
            }
            gate_[source]=reliable;
        }
        if(event.ready&&count_<pending_.size()){pending_[(head_+count_)%pending_.size()]=event;++count_;}
        while(count_&&double(now)-analysisDelay_>=std::ceil(pending_[head_].mark+pending_[head_].period)+1) {
            mapped(pending_[head_],now);head_=(head_+1)%pending_.size();--count_;
        }
        // Fractional reads leak neighboring impulses into near-zero Hann tails.
        // A denominator floor retains their attenuation instead of amplifying
        // them to full excitation (which defeats octave down). No dry filling.
        const double excitation=sum_[slot]/std::max(weight_[slot],.1);
        sum_[slot]=weight_[slot]=0;
        if(now<std::int64_t(delay_))return 0;
        const auto n=now-std::int64_t(delay_);const auto source=std::size_t(n)%size_;
        // Anticipate externally reported voicing changes within the LPC frame,
        // interpolation hop and maximum two-period residual read footprint.
        // D already exceeds this lookahead; no added transport latency.
        const auto radius=std::int64_t(frame_/2+hop_+2*maxPeriod_);
        const auto change=controlChanges_[std::size_t(n+radius)%size_];
        const bool transition=change>=0&&change>=n-radius;
        // Once fully dry, track the dry filter history for a coherent restart.
        if(transition&&mix_==0)for(int j=1;j<=LPCovariance16::order;++j)state_[j]=read(input_,double(n-j),now);
        const auto& a=coefficients_[source];double wet=excitation;
        for(int j=1;j<=LPCovariance16::order;++j)wet-=a[j]*state_[j];
        // Fail closed on recursive runaway; no claim of general LTV stability.
        bool fault=!std::isfinite(wet)||std::abs(wet)>16;
        if(fault){state_={};wet=0;mix_=0;++stats_.resets;}
        for(int j=LPCovariance16::order;j>1;--j)state_[j]=state_[j-1];
        state_[1]=std::abs(wet)<1e-30?0:wet;
        const double target=gate_[source]&&valid_[source]&&!fault&&!transition?1.:0.;
        mix_+=std::clamp(target-mix_,-1/(.005*rate_),1/(.005*rate_));
        const double dry=input_[source],out=dry+(wet-dry)*mix_;
        return std::isfinite(out)&&std::abs(out)<=std::numeric_limits<float>::max()?float(out):0.f;
    }
    bool process(const float* input,float* output,std::size_t count,double guideHz,double confidence=1,double voiced=1) noexcept {
        if(!output)return false;
        if(!input||count>maxBlock_){std::fill_n(output,count,0.f);return false;}
        for(std::size_t n=0;n<count;++n)output[n]=tick(input[n],guideHz,confidence,voiced);
        return true;
    }
};
}
