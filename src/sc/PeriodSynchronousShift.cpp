// SPDX-License-Identifier: GPL-3.0-or-later
#include "SC_PlugIn.h"
#include "dsp/PeriodSynchronousShift.hpp"
#include <new>
static InterfaceTable* ft;
struct ShiftState;
struct PeriodSynchronousShift : Unit {
    ShiftState* state;
    pitch::PeriodSynchronousShift* engine;
};
struct ShiftJob { ShiftState* state; pitch::PeriodSynchronousShift* engine; bool prepare; };
struct ShiftState {
    PeriodSynchronousShift* unit; // Accessed only in RT stages, never on worker.
    double rate;
    int block;
    float ratio,center,bandwidth,minHz,maxHz;
    int references; // One for preparation command, one for unit/deletion command; RT only.
    ShiftJob init, dispose;
};
static bool work(World*, void* data) {
    auto* job=static_cast<ShiftJob*>(data);
    if (job->prepare) {
        try { job->engine=new pitch::PeriodSynchronousShift(job->state->rate, job->state->block,job->state->ratio,job->state->center,job->state->bandwidth,job->state->minHz,job->state->maxHz); }
        catch (...) { job->engine=nullptr; }
    } else { delete job->engine; job->engine=nullptr; }
    return true;
}
static bool attach(World*, void* data) {
    auto* job=static_cast<ShiftJob*>(data);
    if (job->prepare && job->state->unit) {
        job->state->unit->engine=job->engine;
        job->engine=nullptr;
    }
    return true;
}
static bool retire(World*, void* data) {
    auto* job=static_cast<ShiftJob*>(data);
    // Preparation may finish after its unit was freed. Delete orphan on worker.
    delete job->engine; job->engine=nullptr;
    return false;
}
static void cleanup(World* world, void* data) {
    auto* state=static_cast<ShiftJob*>(data)->state;
    if (--state->references==0) { state->~ShiftState(); RTFree(world,state); }
}
static void PeriodSynchronousShift_next(PeriodSynchronousShift* unit, int frames) {
    if (!unit->engine) { ClearUnitOutputs(unit,frames); return; }
    unit->engine->process(IN(0),OUT(0),std::size_t(frames));
}
static void PeriodSynchronousShift_Ctor(PeriodSynchronousShift* unit) {
    unit->state=nullptr; unit->engine=nullptr;
    SETCALC(PeriodSynchronousShift_next);
    ClearUnitOutputs(unit,1); // Do not advance spectral state during SC's constructor probe.
    if (INRATE(0)!=calc_FullRate) return;
    for(int i=1;i<=5;++i) if(INRATE(i)!=calc_ScalarRate || !std::isfinite(IN0(i))) return;
    auto* memory=RTAlloc(unit->mWorld,sizeof(ShiftState));
    if (!memory) return;
    auto* state=new(memory) ShiftState{};
    state->unit=unit; state->rate=SAMPLERATE; state->block=BUFLENGTH; state->references=2;
    state->ratio=IN0(1);state->center=IN0(2);state->bandwidth=IN0(3);state->minHz=IN0(4);state->maxHz=IN0(5);
    state->init={state,nullptr,true}; state->dispose={state,nullptr,false};
    unit->state=state;
    if (DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&state->init,work,attach,retire,cleanup,0,nullptr)) {
        // Queue failed before ownership transfer. Unit retains its sole reference.
        --state->references;
    }
}
static void PeriodSynchronousShift_Dtor(PeriodSynchronousShift* unit) {
    auto* state=unit->state;
    if (!state) return;
    state->unit=nullptr;
    if (!unit->engine) { cleanup(unit->mWorld,&state->dispose); return; }
    state->dispose.engine=unit->engine;
    // No heap destruction on audio thread. On RT-pool exhaustion, retain state
    // rather than performing an unsafe heap delete in this callback.
    DoAsynchronousCommand(unit->mWorld,nullptr,nullptr,&state->dispose,work,attach,retire,cleanup,0,nullptr);
}
PluginLoad(PeriodSynchronousShift) { ft=inTable; DefineDtorUnit(PeriodSynchronousShift); }
