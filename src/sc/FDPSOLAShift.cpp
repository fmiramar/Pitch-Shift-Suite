// SPDX-License-Identifier: GPL-3.0-or-later
#include "SC_PlugIn.h"
#include "dsp/FDPSOLAShift.hpp"
#include <new>
static InterfaceTable* ft;
struct FDState;
struct FDPSOLAShift : Unit {FDState* state;pitch::FDPSOLAShift* engine;};
struct FDJob {FDState* state;pitch::FDPSOLAShift* engine;bool prepare;};
struct FDState {
    FDPSOLAShift* unit; // Accessed only from RT stages.
    double rate,ratio;int block,mode,references;FDJob init,dispose;
};
static bool work(World*,void* data) {
    auto* job=static_cast<FDJob*>(data);const auto* s=job->state;
    if(job->prepare){try{job->engine=new pitch::FDPSOLAShift(s->rate,s->block,s->ratio,s->mode);}catch(...) {}}
    else {delete job->engine;job->engine=nullptr;}
    return true;
}
static bool attach(World*,void* data) {
    auto* job=static_cast<FDJob*>(data);
    if(job->prepare&&job->state->unit){job->state->unit->engine=job->engine;job->engine=nullptr;}
    return true;
}
static bool retire(World*,void* data){auto* job=static_cast<FDJob*>(data);delete job->engine;job->engine=nullptr;return false;}
static void cleanup(World* world,void* data){auto* s=static_cast<FDJob*>(data)->state;if(--s->references==0){s->~FDState();RTFree(world,s);}}
static void FDPSOLAShift_next(FDPSOLAShift* unit,int count) {
    if(!unit->engine){ClearUnitOutputs(unit,count);return;}
    unit->engine->process(IN(0),OUT(0),std::size_t(count),IN(2),IN(3),IN0(4),INRATE(2)==calc_FullRate,INRATE(3)==calc_FullRate);
}
static void FDPSOLAShift_Ctor(FDPSOLAShift* unit) {
    SETCALC(FDPSOLAShift_next);unit->state=nullptr;unit->engine=nullptr;ClearUnitOutputs(unit,1);
    if(INRATE(0)!=calc_FullRate||INRATE(1)!=calc_ScalarRate||INRATE(5)!=calc_ScalarRate)return;
    if(INRATE(4)==calc_FullRate||INRATE(2)==calc_BufRate)return;
    const double ratio=IN0(1),mode=IN0(5);
    if(!std::isfinite(ratio)||ratio<.5||ratio>2||!std::isfinite(mode)||(mode!=0&&mode!=1))return;
    auto* memory=RTAlloc(unit->mWorld,sizeof(FDState));if(!memory)return;
    auto* s=new(memory) FDState{};s->unit=unit;s->rate=SAMPLERATE;s->ratio=ratio;s->mode=int(mode);s->block=BUFLENGTH;s->references=2;
    s->init={s,nullptr,true};s->dispose={s,nullptr,false};unit->state=s;
    if(DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->init,work,attach,retire,cleanup,0,nullptr))--s->references;
}
static void FDPSOLAShift_Dtor(FDPSOLAShift* unit) {
    auto* s=unit->state;if(!s)return;s->unit=nullptr;
    if(!unit->engine){cleanup(unit->mWorld,&s->dispose);return;}
    s->dispose.engine=unit->engine;
    // Inherited suite policy: queue exhaustion can retain storage until exit.
    DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->dispose,work,attach,retire,cleanup,0,nullptr);
}
PluginLoad(FDPSOLAShift){ft=inTable;DefineDtorUnit(FDPSOLAShift);}
