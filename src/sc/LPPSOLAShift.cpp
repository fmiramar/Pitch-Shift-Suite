// SPDX-License-Identifier: GPL-3.0-or-later
#include "SC_PlugIn.h"
#include "dsp/LPPSOLAShift.hpp"
#include <new>
static InterfaceTable* ft;
struct LPState;
struct LPPSOLAShift : Unit {LPState* state;pitch::LPPSOLAShift* engine;};
struct LPJob {LPState* state;pitch::LPPSOLAShift* engine;bool prepare;};
struct LPState {
    LPPSOLAShift* unit; // Accessed only from RT stages.
    double rate,ratio;int block,mode,references;LPJob init,dispose;
};
static bool work(World*,void* data) {
    auto* job=static_cast<LPJob*>(data);const auto* s=job->state;
    if(job->prepare){try{job->engine=new pitch::LPPSOLAShift(s->rate,s->block,s->ratio,s->mode);}catch(...) {}}
    else {delete job->engine;job->engine=nullptr;}
    return true;
}
static bool attach(World*,void* data) {
    auto* job=static_cast<LPJob*>(data);
    if(job->prepare&&job->state->unit){job->state->unit->engine=job->engine;job->engine=nullptr;}
    return true;
}
static bool retire(World*,void* data){auto* job=static_cast<LPJob*>(data);delete job->engine;job->engine=nullptr;return false;}
static void cleanup(World* world,void* data){auto* s=static_cast<LPJob*>(data)->state;if(--s->references==0){s->~LPState();RTFree(world,s);}}
static void LPPSOLAShift_next(LPPSOLAShift* unit,int count) {
    if(!unit->engine){ClearUnitOutputs(unit,count);return;}
    unit->engine->process(IN(0),OUT(0),std::size_t(count),IN0(2),IN0(3),IN0(4));
}
static void LPPSOLAShift_Ctor(LPPSOLAShift* unit) {
    SETCALC(LPPSOLAShift_next);unit->state=nullptr;unit->engine=nullptr;ClearUnitOutputs(unit,1);
    if(INRATE(0)!=calc_FullRate||INRATE(1)!=calc_ScalarRate||INRATE(5)!=calc_ScalarRate)return;
    for(int j=2;j<=4;++j)if(INRATE(j)==calc_FullRate)return;
    const double ratio=IN0(1),mode=IN0(5);
    if(!std::isfinite(ratio)||ratio<.5||ratio>2||!std::isfinite(mode)||(mode!=1&&mode!=3))return;
    auto* memory=RTAlloc(unit->mWorld,sizeof(LPState));if(!memory)return;
    auto* s=new(memory) LPState{};s->unit=unit;s->rate=SAMPLERATE;s->ratio=ratio;s->mode=int(mode);s->block=BUFLENGTH;s->references=2;
    s->init={s,nullptr,true};s->dispose={s,nullptr,false};unit->state=s;
    if(DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->init,work,attach,retire,cleanup,0,nullptr))--s->references;
}
static void LPPSOLAShift_Dtor(LPPSOLAShift* unit) {
    auto* s=unit->state;if(!s)return;s->unit=nullptr;
    if(!unit->engine){cleanup(unit->mWorld,&s->dispose);return;}
    s->dispose.engine=unit->engine;
    // Inherited suite policy: queue exhaustion can retain storage until exit.
    DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&s->dispose,work,attach,retire,cleanup,0,nullptr);
}
PluginLoad(LPPSOLAShift){ft=inTable;DefineDtorUnit(LPPSOLAShift);}
