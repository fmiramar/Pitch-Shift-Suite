# A20 — FDPSOLAShift

Development Lent Stage5e, original GPL-3.0-or-later engine/adapter. `src/dsp/FDPSOLAShift.hpp` implements the preserved Stage5d calculation; `src/sc/FDPSOLAShift.cpp` is the thin async SC wrapper. The existing pinned Signalsmith Linear `SimpleFFT<double>` is reused unmodified, with its MIT notice installed. No new dependency or paper/DSP algorithm code import.

## Equation trace

The complete equations, source access and distinctions from Moulines–Charpentier1990§3 / Charpentier–Moulines1989§2(2) remain in [Stage5d](../checkpoints/lent-stage5d.md). The native kernel retains:

- Four-period analysis Hann; prepared power-of-two FFT sizes256–16384 selected by `N>=8T+2`.
- Integer input grid, analysis-origin phase factor `exp(+i*omega*(m-floor(m)))`.
- Real-cepstrum magnitude envelope, relative floor1e-6 and cosine lifter through floor(T/4). Its phase remains in the source spectrum.
- Compression query `q=k/beta`, or original repetition cell rule `h=floor(k/(beta*d)+.5)`, `j=floor(h*beta+.5)`, `q=j*d+(k-h*beta*d)/beta`, with `d=N/T`.
- Cartesian complex interpolation, zero out-of-band reads, original-frequency envelope restoration.
- Output-origin factor `exp(-i*omega*(s-floor(s)))`, then real DC/Nyquist projection and Hermitian reconstruction. Each Signalsmith IFFT is explicitly normalized by N.
- Synthesis Hann half-width2T/beta, amplitude factor1/beta and sum-of-squared-window normalization. Unity runs through this path. No envelope retuning, hybrid or high-frequency fill.

## Streaming policies

The period-range comparison allows `2*ceil(fs/65)*epsilon(float)` samples of endpoint rounding error from two notification ages, then clamps T to the stated range. Without this bound, exact65/1500Hz marks were falsely rejected. The24 endpoint/rate/age/ratio regression cases include near-maximum notification age; genuinely out-of-range65−0.01/1500+0.1Hz controls remain rejected.

Input/notification age are sampled together. Source timestamp is current sample minus age; consecutive epochs supply T. The first pair queues both epochs with the first measured period. Input range44.1–96kHz, source periods65–1500Hz, scalar ratio0.5–2. No F0 estimator. Notifications may arrive up to2*ceil(fs/65) samples late; malformed/too-short/too-long intervals reset acquisition. A stale marker stream times out after that same notification gap; a fresh valid pair reacquires it. Voiced is an independent scalar/control gate in SC.

Analysis waits until the source frame's right support is available, then nearest-mark mapping schedules grains. Each grain executes ten bounded stages, spaced by `max(1,floor(T/(12*beta)))` samples, through one prepared kernel and bounded FIFO. This corrects the measured full-grain callback overrun without changing arithmetic or adding threads/locks. The conservative output delay is `16*ceil(fs/65)+2*maxBlock+8`:11960 samples/249.17ms at48k/block64, plus async startup/device buffers. Late/invalid/overflow jobs have counters in native tests; they are not silently counted as successful frames.

Let Y be accumulated weighted samples, W summed Hann squares, d delayed dry, and mu the5ms voiced/coverage crossfade. Streaming output uses

```text
out = d + mu*(Y-d*W)/max(0.1,W)
```

For full coverage this equals ordinary normalized wet/dry mixing. At low coverage it blends toward dry without amplifying a tiny denominator, and unity reconstruction is retained because `Y=d*W`. This is a **native boundary policy**, not a change to Stage5d spectral processing. It was required by an observed repetition-mode dropout peak2.0565 from input peak0.1. No audio limiter or global gain normalization was added. Output becomes delayed dry on missing/unvoiced tracking; that audio is unshifted. Nonfinite input is sanitized; failed numerical grains are rejected.

All FFT plans, history, sums, weights and queues are prepared before processing. No callback allocation, file I/O, logging or locks in this code. Existing async wrapper policy includes disposal-queue exhaustion retention. The SC surviving-node NRT shutdown issue found in Stage5c remains: tests/examples explicitly free nodes before completion; core is unchanged.

## Acceptance and limits

Actual numerical/audio/RT observations are in [Stage5e](../checkpoints/lent-stage5e.md) and its JSON. The offline formant-envelope errors (up10.46dB/compression and4.82dB/repetition) are retained limitations, not a reason to silently modify the validated estimator in a port. Exact epochs, fixed mono preset, significant latency, sparse-harmonic/phase/cell-boundary/transient artifacts and missing upper band remain. A waveform peak/correlation mark is not necessarily an excitation epoch. No general polyphony, listening superiority, live-device, multi-instance deadline or cross-platform claim.
