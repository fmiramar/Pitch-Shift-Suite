# A18 — TDPSOLAShift and PitchMarkDetect (Lent add-on Stage 3)

Independent mono GPL-3.0-or-later project implementation; no third-party DSP code imported. Source papers are reading material, not distributed files. The historical A17/oracle remain unchanged. See `docs/checkpoints/lent-stage3.md` for tests and remaining failures.

## Source-to-code trace

Primary framework: Moulines & Charpentier, *Pitch-synchronous waveform processing techniques for text-to-speech synthesis using diphones*, Speech Communication 9, 453–467, DOI [10.1016/0167-6393(90)90021-Z](https://doi.org/10.1016/0167-6393(90)90021-Z), sections 1.1–1.5, especially printed p.455. [University reading copy](https://courses.grainger.illinois.edu/ece420/fa2023/5_PSOLA.pdf). Stage0 recorded the PDF hash and visually checked simple OLA versus least-squares OLA. Stage3 rechecked the primary framework. Lent1989's descending BPF crossings provide the comparison detector; RBJ1995 motivates Hann complementarity, with other windows deferred to Stage4.

For analysis mark m, measured preceding period T, synthesis mark s and transport delay D:

- `h(u) = (1 + cos(pi*u))/2`, for `abs(u)<=1`, otherwise0.
- `a[n] += h((n-D-s)/T) * x_interp(m+n-D-s)`; `w[n] += h((n-D-s)/T)`.
- Copy at unity reading speed; linear interpolation only handles fractional positions.
- At fixed duration, nearest analysis mark supplies each synthesis mark. Midpoints between successive analysis marks delimit each source mark's domain; increment synthesis time by `T/pitchRatio` after each launch. This is separate from Lent Figure12's progress scheduler.
- Normalized simple OLA `a/w` uses window sums, not squared windows. The implementation divides only above0.1. Coverage `clamp((w-0.1)/0.4,0,1)` blends wet toward delayed dry. A separate voiced mix slews over5ms, using transported detector decisions. These thresholds and dry replacement are project choices, not paper equations. Stage6c adds `boundedOLA` synthesis below; following user listening and approval, it is the default for new construction.

`src/dsp/TDPSOLAShift.hpp`: `grain` implements the waveform/window sums, `mapped` nearest-mark mapping, `tick` readiness, normalization, transported gate and fallback. Fixed scalar ratio0.5–2; unity is exact delayed dry. Full-wavelet insertion waits for `ceil(m+T)+1`. A second ready mark is needed to close the first mark's mapping domain.

Conservative delay `D=8*ceil(fs/minHz)+2*maxBlock+8`, default48k/block64: **6048 samples,126ms**, excludes async startup/device buffers and external-guide acquisition. For accepted adjacent marks, gaps are at most1.5 times the larger period. A mark's earliest mapped synthesis point is at most0.75*Tmax before it. The next mark becomes waveform-ready within2.5*Tmax+2; earliest output is at leastD-1.75*Tmax after the source mark. D exceeds the resulting4.25*Tmax+2 bound. Larger gaps reanchor and do not catch up. This is a buffer/scheduling bound, not minimum-latency optimization.

## Markers and external guide

`src/dsp/PitchMarkDetect.hpp` owns the input history reused by synthesis. All storage is prepared before processing. Its `Event` retains double-precision source timestamps; `PitchMarkDetect.ar` has five outputs: causal notification impulse, period(samples), quality, voiced, and age(samples) only on an impulse. Recover source time as notification sample minus age. Do not use notification impulses as original epochs.

- **lentBPF (0):** Stage1's explicit two-resonator coefficients, descending crossing interpolated between adjacent samples. Center/bandwidth fixed. A filtered crossing has a frequency-dependent phase offset; it is not a glottal closure.
- **guidedPeak (1):** external Hz predicts an interval, search within ±radius*T for a positive waveform maximum, fractional three-point parabolic refinement. Initialize with a maximum over one guide period.
- **guidedCorrelation (2):** same seed; then maximize demeaned normalized cross-correlation of trailing one-period segments against the previous mark. Up to64 pairs per candidate, uniformly sampled with linear reads; parabola refines the best integer candidate. This is a project marker policy, not another YIN/MPM estimator.

All modes require cycle correlation>=0.65 and valid period bounds. DC/low-energy covariance below1e-10 per sample is rejected. Guided modes require finite Hz in range, confidence>=0.6 and voiced>0.5; guide jumps>25% reset acquisition. BPF ignores Hz but respects the external confidence/voiced gate. A long crossing timeout clears held state. Invalid periods/rejected candidates reseed. Quality is a correlation heuristic, not a calibrated probability or proof of monophony. Search radius0.05–0.3; minHz>=40, maxHz<=2000; sample rates44.1–96kHz, maxBlock1–4096.

External MIRa `Pitch2.kr(..., smooth:0, hold:0)` can supply Hz/confidence/voiced; octaveAmbiguity can veto voicing. Pinned source audit remains Stage0 commit3cc1dc97c105dffc072d6587ccd13004984237c9. No source is copied; ordinary signal wiring only. Its trailing-frame/block estimate has no source timestamp, so the guide is applied when received; real onset/pitch-transition response includes this analysis lag. No invented frame-center alignment. See runtime test record for the installed binary actually exercised.

## Known quality failures and engineering limits

- **Normalized octave down retains a known pitch failure.** With T-periodic input, normalized waveform copies at synthesis spacing2T may all agree with the original T-periodic waveform. Dividing by the window sum removes the amplitude modulation that could create a lower fundamental. Dry replacement can reinforce the original pitch. The normalized safety test for ratio0.5 is not a successful pitch test; its measured failure remains. Default boundedOLA synthesis has separate controlled periodicity evidence, with listening and window limitations below.
- Marker phase depends on waveform. Peak search is noisy; correlation can accumulate phase drift despite acceptable period estimates. Wrong guides can fail or lock to the wrong structure; no general octave-error correction. Chords may falsely pass local correlation, so this is not a polyphonic shifter or voicing classifier.
- Transient smearing, guide acquisition lag, dry/wet phase interference, residual unshifted sound, sparse coverage and imperfect spectral-envelope preservation remain. No listening-quality, stereo-linking or formant-preservation guarantee.
- Scalar ratio/configuration, mono independent instances, fixed live duration. Stage4 windows/free-running-guide comparison and Stage5 LP/FD work remain separate.
- Processing is bounded and allocation-free for observed ordinary C++ new/reset calls. No full malloc/locking/deadline/platform certification. Correlation search work is concentrated at mark decisions. Inherited asynchronous SC disposal-queue exhaustion may retain memory until server exit. Invalid configurations produce silence; worker preparation adds variable startup.

## Build

Use the existing CMake configuration with `-DPITCH_BUILD_TD_PSOLA=ON`. With `-DPITCH_BUILD_SC=ON` and pinned `SC_SOURCE_DIR`, the `TDPSOLAShift` module registers both UGens; its install component includes their shared `.sc` file, separate help pages, this sheet and GPL3 text. Build/test targets: `TDPSOLAShift`, `td_psola_smoke`; focused scripts `tests/td_psola_audio.py` and `tests/sc_td_psola_smoke.py`. Private build/stage only at this checkpoint; no release-folder update or installed-user-extension replacement.

## Stage4a extension — standard windows and frequency clock (2026-11-24)

`TDPSOLAShift` now has a final scalar `window` argument: hann=0 (unchanged default), triangular=1, rectangular=2. For normalized offset u in[-1,1], triangular is1-|u|; rectangular is1 inside,0 outside,0.5 at the exact boundaries. Hann/triangular have unity complementary sums at one-period spacing; the two-period rectangular has overlap sum2, with the half-endpoint convention. The existing simple OLA normalizer and coverage fallback remain. Neither the historical oracle nor A17 has changed.

Shifter mode `frequencyClock`=3 provides the Stage4 period-guided comparison without a new UGen. It trusts finite external Hz/confidence/voiced, advances a fractional input-clock timeline by fs/guideHz, resets on loss or a guide-period jump>25%, and uses the existing mapping/synthesis path. It uses no waveform alignment or internal signal-based voicing. `PitchMarkDetect` retains only its original3 modes; the comparison clock is not exposed as a waveform detector. The control-rate guide is used when received, including its original analysis lag. No PitchShiftPA code or additional F0 estimator imported.

Standard window comparison motivation: RBJ1995 sections4–5, [author-uploaded full text](https://www.researchgate.net/publication/255966071_A_Detailed_Analysis_of_a_Time-Domain_Formant-Corrected_Pitch-Shifting_Algorithm). These three elementary formulas are independently explicit implementation choices. At the Stage4a checkpoint the two additional RBJ formulas remained unimplemented; Stage4b below resolves that source/formula work. No formula reconstruction was attempted on Sol.

Measured isolated window peak sidelobes (4097-point window,262144-point FFT): Hann−31.468dB, triangular−26.523dB, rectangular−13.264dB. These are window spectra, not output spectral-envelope/pitch quality measurements. Native tests find near-total target cancellation for rectangular at ratio1.5 on the controlled220Hz source, versus strong330Hz components for Hann/triangle. Rectangular remains a diagnostic choice. Existing octave-down failures remain open for all choices; no quality improvement is claimed merely by adding parameters.

New class adds a server input; rebuild SynthDefs using the updated class before loading the updated private module. Transport delay is unchanged. [Stage4a handoff](../checkpoints/lent-stage4a.md) includes the finite-input spectra/OLA measurements and tests. No user installation/publication at this checkpoint.

## Stage4b — RBJ windows (2026-11-25)

Added `modifiedHamming=3` and `rbjSmooth=4`; the existing enums, Hann expression, marker/scheduler, normalization, coverage thresholds and latency are unchanged. Source checks use the paper's section5.4–5.5 text and [RBJ's explicit 2007 restatement of his 1995 formula](https://dsprelated.com/showthread/comp.dsp/86280-1.php). The PDF service supplied extracted equations but did not deliver viewable screenshot bytes; no visual PDF verification or local PDF hash is claimed. The author restatement removes the missing-denominator ambiguity in the extraction.

For `|u|<1`, modified Hamming is `(0.54+0.46*cos(pi*u))/1.08 = 1/2+(23/54)*cos(pi*u)`. Derivation: divide the original window by its overlap sum `2*0.54`, rather than using the rounded0.926 printed scale. The paper's rectangle factor gives half the interior limit at `u=±1`: `1/27`; outside support it is0. The center is25/27. Consequently at integer marks the **three** contributions are `1/27+25/27+1/27=1`; between marks the two cosine terms cancel. Keeping full endpoint heights or forcing the center to1 would break this convention.

The smooth formula is `v(u)=1/2+(9/16)*cos(pi*u)-(1/16)*cos(3*pi*u)` for `|u|<=1`, zero outside. Independent coefficient check: writing `1/2+a*cos(pi*u)+b*cos(3*pi*u)`, zero endpoint and zero second derivative require `a+b=1/2`, `a+9b=0`, hence `a=9/16`, `b=-1/16`. Odd cosine orders ensure complementary overlap. `windowValue` evaluates the identical factorization `(1+c)^2*(2-c)/4`, `c=cos(pi*u)`, avoiding negative roundoff weights near the endpoints.

Our derivative check gives `v(1-e)=3*pi^4*e^4/16+O(e^6)`: extension to zero is C3, with a fourth-derivative jump `9*pi^4/2`. This is stronger than continuity through the second derivative stated in the paper; the author's later description of a third-derivative jump is inconsistent with his formula. We implement the formula, with this distinction explicit.

The preserved `rectangular=2` spans2T, whereas section5.1 uses1T (`|u|<0.5`). Existing rectangular measurements therefore do **not** reproduce that paper curve. The Python study records the five implemented windows, not a reproduction of all five figures. It checks actual C++ weights against independent expressions/SciPy Hamming, cosine-transform integrals, spectra and overlap sums; audio still uses the project's normalized OLA. Thus the raw-window spectral interpretation does not establish end-to-end musical superiority. See [Stage4b checkpoint](../checkpoints/lent-stage4b.md) for evidence and unchanged quality failures. No paper/upstream code redistribution or release-folder edit.

## Stage6c — optional bounded OLA (2026-11-26)

The user's first-C unchanged-octave report is reproduced with the original guidedCorrelation/Hann default. This is a synthesis-policy limitation, not an SC/native discrepancy or a detected marker/scheduling bug. Moulines–Charpentier§1.3 (printed p.455, text and rendered page rechecked) explicitly distinguishes normalized simple OLA from simplified summation, and only removes the denominator under specified constant-overlap conditions. Our two-analysis-period window at octave down does not meet those conditions. Neither the existing normalization nor this option is labeled a transcription error in the paper. Sections2.1–2.3 explain the role of prototype spectra, support and marker phase; they do not promise uniform pitch or envelope quality.

The new final scalar argument is `synthesis`: `normalized`=0, `boundedOLA`=1. BoundedOLA is now the default following the user's listening preference and explicit approval; at the initial Stage6c checkpoint normalized was still the default. Native construction has the corresponding final integer. With the unchanged accumulated waveform `a[n]`, nonnegative window sum `w[n]`, transported voiced mix `m[n]` and delayed dry `d[n]`:

```
wet[n] = a[n] / max(1, w[n])
y[n]   = d[n] + (wet[n] - d[n]) * m[n]
```

Ratio1 still returns exact delayed dry. No sparse-coverage dry filling is applied in this option; invalid/unvoiced tracking still uses the existing5ms fade. At steady Hann octave down, nonoverlapping2T grains make this equal raw OLA. Dividing by `max(1,w)` when grains overlap is an original project gain bound, not a recovered paper equation. Because windows and linear-read weights are nonnegative, `|a| <= maxInput*w`, hence `|wet| <= maxInput`; the voiced convex mixture preserves that bound. It adds no buffer, detector, resampler, latency or callback allocation. Mark selection, all window functions and other engines are unchanged. Older twelve-input Stage4 SynthDefs select normalized synthesis; new option requires matching Stage6c class/module.

For an exactly T-periodic cosine with marks aligned at its peaks and synthesis spacing2T, shifted waveform copies coincide. Normalized synthesis and dry filling reproduce the original cosine. Retaining the Hann envelope instead gives:

```
x(t) = A cos(2*pi*t/T)
y(t) = (A/2) cos(2*pi*t/T)
     + (A/4) cos(pi*t/T) + (A/4) cos(3*pi*t/T)
```

This is genuinely2T-periodic while its largest individual component is still at the original frequency. It is not sine-frequency translation or a general timbre-preserving solution. The independent analytical test agrees within3.73e-9 across44.1/48/96kHz; normalized output is exactly the original delayed samples. Fractional-marker OLA reconstruction agrees within4.78e-6 using rounded public float metadata, versus the native double timeline. The rectangle remains a negative control: constant-height contiguous2T grains can still reproduce the old pitch.

SC recordings now show first steady-segment periodicity220.000→110.000Hz for the synthetic vowel,109.736→54.849Hz for guitar, and110.134→110.137Hz for piano (which already downshifted on its first note). All three guitar and piano notes are separately measured. These are periodicity diagnostics; the subsequent user preference is recorded separately below. The new six-set player includes dry/default/optional audio at common gain; originals are preserved. [Handoff](../checkpoints/lent-stage6c.md) and [results](../checkpoints/lent-stage6c-results.json) hold checks, source boundaries and failed experiment details.

**Remaining limits:** grain-envelope modulation and changed level/timbre, sparse voiced quiet gaps, rectangular octave-down failure, modified-Hamming boundary jumps, marker/guide dependence, transients and original latency. Lower harmonics can remain perceptually weak; no uniform improvement or general listening acceptance claimed. Normalized octave-down failures remain available for comparison. Monophonic scope only; broader artifact work, live-device/all-allocator/locking/platform certification, inherited host shutdown and disposal retention remain open. Original GPL-3.0-or-later implementation; no new dependency or third-party code/paper distribution. Release folder and user installation are unchanged.


### Stage6c default selection — user feedback, 2026-11-26

The user reports “boundedOLA is sound a little better in all cases” for the six-set player, then explicitly requests boundedOLA as the default while keeping normalized. New SC calls and native constructors now default to boundedOLA; `synthesis: \normalized` (native final argument0) remains supported. Existing twelve-input Stage4 SynthDefs keep normalized behavior. Recompile SynthDefs with the updated class/module to use the new default; the user installation and release folder have not been updated. Historical tests specify normalized where their oracle requires it. The comparison tool selects both policies explicitly and also compares the omitted-argument SC default with boundedOLA. Listening preference covers these examples only. LP protection listening remains pending.
