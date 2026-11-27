// SPDX-License-Identifier: GPL-3.0-or-later
#include "SC_PlugIn.h"
#include "dsp/TDPSOLAShift.hpp"
#include <new>
static InterfaceTable* ft;
struct PsolaState;
struct PsolaUnit : Unit {
    PsolaState* state;
    pitch::PitchMarkDetect* detector;
    pitch::TDPSOLAShift* shift;
};
struct PitchMarkDetect : PsolaUnit {};
struct TDPSOLAShift : PsolaUnit {};
struct PsolaJob {
    PsolaState* state;
    pitch::PitchMarkDetect* detector;
    pitch::TDPSOLAShift* shift;
    bool prepare;
};
struct PsolaState {
    PsolaUnit* unit; // RT stages only.
    double rate,ratio,minHz,maxHz,center,bandwidth,radius;
    int block,mode,window,synthesis,references;
    bool analysis;
    PsolaJob init,dispose;
};
static bool work(World*,void* data) {
    auto* job=static_cast<PsolaJob*>(data); const auto* s=job->state;
    if(job->prepare) {
        try {
            if(s->analysis)job->detector=new pitch::PitchMarkDetect(s->rate,s->block,s->mode,s->minHz,s->maxHz,s->center,s->bandwidth,s->radius);
            else job->shift=new pitch::TDPSOLAShift(s->rate,s->block,s->ratio,s->mode,s->minHz,s->maxHz,s->center,s->bandwidth,s->radius,s->window,s->synthesis);
        } catch(...) {} // Invalid configuration/allocation failure remains silent.
    } else { delete job->detector; delete job->shift; job->detector=nullptr; job->shift=nullptr; }
    return true;
}
static bool attach(World*,void* data) {
    auto* job=static_cast<PsolaJob*>(data);
    if(job->prepare && job->state->unit) {
        job->state->unit->detector=job->detector; job->detector=nullptr;
        job->state->unit->shift=job->shift; job->shift=nullptr;
    }
    return true;
}
static bool retire(World*,void* data) {
    auto* job=static_cast<PsolaJob*>(data);
    delete job->detector; delete job->shift; job->detector=nullptr; job->shift=nullptr; return false;
}
static void cleanup(World* world,void* data) {
    auto* s=static_cast<PsolaJob*>(data)->state;
    if(--s->references==0){s->~PsolaState();RTFree(world,s);}
}
static void PitchMarkDetect_next(PitchMarkDetect* unit,int frames) {
    if(!unit->detector){ClearUnitOutputs(unit,frames);return;}
    auto* d=unit->detector;
    const double hz=IN0(1), confidence=IN0(2), gate=IN0(3);
    for(int n=0;n<frames;++n) {
        const auto event=d->tick(IN(0)[n],hz,confidence,gate);
        OUT(0)[n]=event.ready?1.f:0.f;
        OUT(1)[n]=float(d->period()); OUT(2)[n]=float(d->quality()); OUT(3)[n]=d->voiced()?1.f:0.f;
        OUT(4)[n]=event.ready?float(double(d->time())-event.mark):0.f;
    }
}
static void TDPSOLAShift_next(TDPSOLAShift* unit,int frames) {
    if(!unit->shift){ClearUnitOutputs(unit,frames);return;}
    unit->shift->process(IN(0),OUT(0),std::size_t(frames),IN0(2),IN0(3),IN0(4));
}
static void initialize(PsolaUnit* unit,bool analysis) {
    unit->state=nullptr; unit->detector=nullptr; unit->shift=nullptr; ClearUnitOutputs(unit,1);
    const int offset=analysis?0:1;
    if(INRATE(0)!=calc_FullRate)return;
    for(int i=1+offset;i<=3+offset;++i)if(INRATE(i)==calc_FullRate)return;
    for(int i=4+offset;i<=9+offset;++i)
        if(INRATE(i)!=calc_ScalarRate||!std::isfinite(IN0(i)))return;
    if(!analysis && (INRATE(1)!=calc_ScalarRate||!std::isfinite(IN0(1))))return;
    // Validate before float-to-int conversion; no out-of-range conversion on hostile input.
    const float mode=IN0(4+offset);
    if(mode<0||mode>(analysis?2:3)||mode!=std::floor(mode))return;
    float window=0,synthesis=0;
    if(!analysis) {
        if(INRATE(11)!=calc_ScalarRate)return;
        window=IN0(11);
        if(!std::isfinite(window)||window<0||window>4||window!=std::floor(window))return;
        // Stage4 SynthDefs have twelve inputs. Preserve their original synthesis.
        if(unit->mNumInputs>12) {
            if(INRATE(12)!=calc_ScalarRate)return;
            synthesis=IN0(12);
            if(!std::isfinite(synthesis)||synthesis<0||synthesis>1||synthesis!=std::floor(synthesis))return;
        }
    }
    auto* memory=RTAlloc(unit->mWorld,sizeof(PsolaState)); if(!memory)return;
    auto* s=new(memory) PsolaState{};
    s->unit=unit;s->analysis=analysis;s->rate=SAMPLERATE;s->block=BUFLENGTH;s->references=2;
    s->ratio=analysis?1.:IN0(1);s->mode=int(mode);s->window=int(window);s->synthesis=int(synthesis);
    s->minHz=IN0(5+offset);s->maxHz=IN0(6+offset);s->center=IN0(7+offset);
    s->bandwidth=IN0(8+offset);s->radius=IN0(9+offset);
    s->init={s,nullptr,nullptr,true};s->dispose={s,nullptr,nullptr,false};unit->state=s;
    if(DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->init,work,attach,retire,cleanup,0,nullptr))--s->references;
}
static void PitchMarkDetect_Ctor(PitchMarkDetect* unit){SETCALC(PitchMarkDetect_next);initialize(unit,true);}
static void TDPSOLAShift_Ctor(TDPSOLAShift* unit){SETCALC(TDPSOLAShift_next);initialize(unit,false);}
static void dispose(PsolaUnit* unit) {
    auto* s=unit->state;if(!s)return;s->unit=nullptr;
    if(!unit->detector&&!unit->shift){cleanup(unit->mWorld,&s->dispose);return;}
    s->dispose.detector=unit->detector;s->dispose.shift=unit->shift;
    // Existing suite policy: queue exhaustion may retain memory until server exit.
    DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->dispose,work,attach,retire,cleanup,0,nullptr);
}
static void PitchMarkDetect_Dtor(PitchMarkDetect* unit){dispose(unit);}
static void TDPSOLAShift_Dtor(TDPSOLAShift* unit){dispose(unit);}
PluginLoad(TDPSOLAShift){ft=inTable;DefineDtorUnit(PitchMarkDetect);DefineDtorUnit(TDPSOLAShift);}
