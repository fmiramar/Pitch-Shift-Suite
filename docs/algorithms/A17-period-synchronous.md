# PeriodSynchronousShift — Lent-style streaming checkpoint

Project-authored implementation and tests: GPL-3.0-or-later (SPDX headers). Complete GPLv3 text: `licenses/GPL-3.0.txt`; inherited SC interface obligations remain. No third-party DSP code, MIRa code or paper excerpts imported. Original pre-existing components retain their documented terms.

Source: Lent1989, CMJ13(4),65–71, DOI https://doi.org/10.2307/3679554, Figure12; project offline oracle and explicit Stage0 interpretation. The paper PDF remains excluded from distribution. See `Lent Pitch Shifter/RESEARCH_EVIDENCE.md` and `docs/checkpoints/lent-stage2.md` in the development tree.

Standalone DSP: `src/dsp/PeriodSynchronousShift.hpp`; thin adapter: `src/sc/PeriodSynchronousShift.cpp`; SC class/help carry the public API. This is a monophonic diagnostic implementation, not a polyphonic pitch shifter or exact reconstruction of unpublished original code.

Configuration is fixed at instance creation: scalar pitchRatio0.5–2, center/bandwidth of detector, minHz>=40/maxHz<=2000 (ordered), rates44.1–96kHz, maximum prepared block<=4096. Bandwidth is per-section pole decay rather than exact cascade3dB width. Two conjugate-pole resonators use the same coefficients as the independently specified offline oracle. Integer descending crossings create local periods; wavelets are copied at unit rate with centered2T Hann. Output accumulator advances by T/pitchRatio and is rounded half-up only for placement. Raw window sums are retained.

Streaming changes are explicit: pending marks are stored in a preallocated FIFO until their full wavelet is available; output contributions go into a prepared future ring. Delay is `6*floor(fs/minHz)+2*maxBlock` (4556 samples at48k/block64 with min65Hz). A fixed lookahead bound accommodates full source wavelets and synthesis support. Large invalid gaps reanchor scheduling; loop work is bounded from the prepared period limits. Unity uses exact delayed dry, an enhancement over baseline waveform reconstruction. No nonunity dry fallback or overlap normalization is included.

Optional MIRa guide inputs were deferred to the accurate-marking stage: adding an F0 input without defined mark alignment and confidence/voicing behavior would not establish a correct guide integration. Live duration is fixed1; independent time scaling remains offline. No formant-control parameter, fractional marks, linked stereo, general voicing or chord capability is claimed.

Remaining limits: fixed detector may track the wrong harmonic or miss fundamental; integer jitter, gain variation, transient smearing, phase interactions, octave-down coverage gaps and no clean unvoiced bypass. Ratios can require more processing at lower F0; no callback deadline certification. Async worker startup introduces silence; inherited emergency disposal-queue exhaustion can retain the state/engine until server exit. Repeated ordinary processing/reset allocates no observed C++ new; this is not complete allocator/lock instrumentation.

Reproduce standalone/SC build:

```sh
cmake -S . -B build-lent-stage2 -DCMAKE_BUILD_TYPE=Release \
  -DPITCH_BUILD_PERIOD_SYNCHRONOUS=ON -DPITCH_BUILD_SC=ON \
  -DSC_SOURCE_DIR=/path/to/matching/supercollider
cmake --build build-lent-stage2 --target PeriodSynchronousShift period_synchronous_smoke
ctest --test-dir build-lent-stage2 -R '^period_synchronous_smoke$' --output-on-failure
cmake --install build-lent-stage2 --prefix /path/to/stage --component PeriodSynchronousShift
```

The release folder and published repository are not automatically updated by this experimental checkpoint. macOS Intel binaries remain deferred.
