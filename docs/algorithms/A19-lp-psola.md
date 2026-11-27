# A19 — LPPSOLAShift

Development-only Lent Stage5c component, original GPL-3.0-or-later implementation.
Source: `src/dsp/LPPSOLAShift.hpp`; thin adapter: `src/sc/LPPSOLAShift.cpp`.

Moulines–Charpentier1990 sections1.1–1.5 and2.4 motivate inverse filtering, residual PSOLA, and LP synthesis. The source was verified in Stage5a. This is **not** Miyoshi's sample-selective weighted covariance algorithm. No upstream DSP code, paper text or new runtime dependency is imported. The previous Python oracle and all earlier UGens remain unchanged.

## Native equations and differences

Weighted covariance minimizes `sum Hann[n]*(x[n]+sum a[k]*x[n-k])^2` over valid rows. Fixed order16,30ms frames made odd,10ms hops. Amplitude-scaled rows enter double-precision Givens QR; no normal equations. A frame uses at most `ceil((frame-16)/hop)` rows per input sample. Preparation stores all weights/workspace. Diagonal magnitudes below1e-10 times the largest reject the fit; this is a QR diagonal screening rule, not an SVD rank estimate. Silence accepts identity coefficients.

For stability screening, Schur step-down on `a[k]/rho^k`, `rho=exp(-pi*10/fs)`, requires finite reflection magnitudes below1. This is equivalent in exact arithmetic to poles inside rho, with numerical limitations at high orders. Unlike the offline SVD/root projection, rejected fits use identity coefficients and a delayed dry fallback. Accepted reflections interpolate linearly, then step-up forms the sample's monic denominator. Pointwise stability is not a proof for arbitrary time-varying recursion.

```text
e[n] = x[n] + sum(k=1..16, a[n,k]*x[n-k])
grain[n] = (1+cos(pi*(n-s)/T))/2 * e_interp(m+n-s), |n-s|<=T
e_shift[n] = sum(grain[n]) / max(sum(window[n]), 0.1)
y[n] = e_shift[n] - sum(k=1..16, a[n,k]*y[n-k])
```

The0.1 denominator floor is a new native safeguard. Unbounded normalization of tiny Hann tails amplifies neighboring impulses admitted by fractional interpolation and can restore the original pitch at octave down. Gaps receive zero excitation, never dry excitation. Tests retain comparison with the unchanged Stage5b oracle and separately compare against that oracle with this explicit floor. Unity still runs through grains and filters, without a hard dry bypass.

`residualPeak` uses external F0/voicing and searches the **absolute residual** around the predicted next epoch (±20% of period), with three-point parabolic refinement. Initial seeding searches one guide period. Peak floor1e-12 is an explicit excitation-amplitude limitation, not calibrated voicing. The generic waveform detector's sparse correlation samples can miss narrow residual impulses, so that detector is not changed or silently reused. `frequencyClock` (now the default) follows the guide period, anchored on guide acquisition and reanchored on invalid guides or period jumps above25%. Ratio0.5–2; min65/max1500Hz fixed. Nearest-mark grain mapping and preceding source period follow Stage5b; variable unity uses each original source mark.

## Streaming and safety

Frame centers stay on the10ms grid. Initial boundary frames shift into actual available data and identical frames reuse one solve. The stream has no end-of-file knowledge: feed a tail to drain it; it does not shift the last analysis frame back into a finite clip as the offline oracle does. Input, guide and voicing histories share source timestamps; no invented correction for an external estimator's latency.

Analysis delay `A=odd(round(.03*fs))+round(.01*fs)`. Output delay `D=A+8*ceil(fs/65)+2*maxBlock+8`. Residual samples at source n are available at n+A; synthesis grains wait for their right-hand source support and next-mark midpoint before placement on the delayed output timeline. Coefficients used at output n+D are those used for inverse filtering at source n. At48k/block64, D=7969 samples (166.02ms). Startup preparation/device buffers are additional.

Unvoiced/invalid-fit output fades to delayed dry over5ms; accepted fits do not guarantee useful pitch/envelope quality. Nonfinite input is sanitized. Recursive output nonfinite or magnitude>16 resets the synthesis state/mix and increments a diagnostic counter; this is a fault guard, not musical limiting or an LTV-stability proof. Constructors allocate all rings and workspace; callback/reset perform no allocation, I/O, logging or locks in this code. Thin SC preparation/destruction uses the existing async pattern, including its disposal-queue exhaustion retention limitation.

## Validation and open limits

See `docs/checkpoints/lent-stage5c.md` and its JSON for actual tests and measurements. `tests/lp_psola_audio.py` compares independent SVD fits and offline residual grains/filtering; `tests/lp_psola_smoke.cpp` checks partitions, aliasing, reset, bad configuration and guards; `tests/sc_lp_psola_smoke.py` compares rendered SC against native controls. No claim of general listening superiority or POG behavior. Fixed mono preset/ratio, externally guided, significant latency; transient smearing, ambiguous excitation, deficient fits, unshifted fallback, envelope errors and platform/live-device audits remain open.

The SC NRT invalid-configuration test initially left a node alive at shutdown and exited with SIGSEGV in graph destruction. The pinned `SC_World.cpp::World_Cleanup` calls `deinitialize_library()` before `Group_DeleteAll`; `SC_Lib_Cintf.cpp` closes dynamic libraries in that first call. This ordering and the crash stack point to a host shutdown issue. Freeing the node explicitly before NRT completion passes, as do64 immediate create/free pairs. No SC core change was made; surviving-node shutdown remains an observed limitation, not a passed lifecycle check.


## Stage6b — reported-transition guard

The Stage6a noise-to-voiced input revealed peaks4.618603/11.874076 despite finite accepted fits and normal overlap weights. Exact SC/native agreement and an independent reconstruction of the exported recursion locate the spike in residual/filter interaction during rapidly changing fitted coefficients; it is not a proven indexing or stale-state defect. Resetting dry history alone and clearing old marks do not fix it; polynomial coefficient interpolation is worse and is not adopted. Moulines–Charpentier§2.4 describes a slowly varying LP model of quasi-stationary speech and does not specify this guard.

The explicit native safety policy now extends existing dry fallback around externally reported guide/voicing changes. Set `R=floor(frameSize/2)+hopSize+2*ceil(fs/65)`: LPC frame/interpolation support plus a conservative two-period residual footprint. A preallocated history records the latest actual control-validity change at each source sample. While producing source sample n, inspect that history at n+R; a change within [n−R,n+R] makes the output target dry; the existing5ms crossfade is retained. When fully dry inside this interval, seed synthesis history with delayed input history. At48kHz, R=2678samples/55.79ms on each side. Existing output delay exceeds R; no added latency, allocation, lock or I/O. Parameters, fitting, residual marking, grains and steady-region processing remain the same. The first control establishes initial state; it is not an artificial transition. Early real changes are retained in the history.

This is a documented boundary policy, not an exact reproduction of a paper or a correction to its mathematics. It prevents the tested correctly gated spike by passing that transition dry. Unknown signal transients with an always-voiced control remain a failure (peak4.560956 in the control); source colouring, recorded-note quality and general LTV stability remain unresolved. See Stage6b handoff for tests and comparison audio. Earlier oracle and Stage6a listening samples are preserved.

## Stage6d — recorded-note quality failure

User listening accepts the Stage6b synthetic transition correction but reports substantial noisy/watery guitar/piano in both before and after. Twelve controls of existing modes show full-clip unity within4.44e-14, while residualPeak produces no strong autocorrelation peak in12 shifted steady note segments. Actual residualPeak mark-interval deviations from the nominal guide reach13.82–18.95% at the95th percentile on the recordings, versus0.207% on the steady synthetic control. The peak selector may move between residual landmarks; its measured intervals also drive synthesis spacing/window support. FrequencyClock yields periodicity near the intended ratio in11/12 segments, but the third piano down note retains its original pitch. These results support marking/timing as a leading contributor; they do not establish a unique implementation error or general clock-mode sound quality. No LP default or equation changed. [Diagnosis/reproduction](../checkpoints/lent-stage6d.md), [measurements](../checkpoints/lent-stage6d-results.json). Instrument quality, residual-envelope/phase issues and earlier engineering limits remain open.

Stage6d listening follow-up: the user reports “frequencyClock is way better” in the recorded guitar/piano comparison. This supports the marking/timing diagnosis and establishes a preference for that existing mode on these examples. The measured third piano octave-down failure and other quality/engineering limits remain open. A frequencyClock default with residualPeak retained is recommended for explicit user choice; this feedback update does not change the LP default or DSP.

## Approved default — 2026-11-26

Following the Stage6d preference, the user explicitly approved making `frequencyClock` the LP default while keeping `residualPeak`. New native construction defaults to mode3; new SC calls default to `mode: \frequencyClock`. Select `mode: \residualPeak` (native1) for peak search. Existing compiled SynthDefs keep their encoded mode; recompile them with the updated class to select the new default. No spectral-envelope, grain, transition-guard or latency equation changes. The third piano octave-down failure and other recorded limitations remain. Stage6b comparison generation now selects residualPeak explicitly to preserve its historical purpose. The change is staged privately; the release folder and user installation are not updated.
