// SPDX-License-Identifier: GPL-3.0-or-later
PitchMarkDetect : MultiOutUGen {
    *modeNumber { |mode|
        if(mode.isKindOf(Symbol)) {
            mode = [\lentBPF, \guidedPeak, \guidedCorrelation].indexOf(mode);
            if(mode.isNil) { Error("Unknown PitchMarkDetect mode").throw };
        };
        ^mode
    }
    *ar { |in, guideHz=0, confidence=1, voiced=1, mode=\lentBPF, minHz=65, maxHz=1500, centerHz=220, bandwidthHz=120, searchRadius=0.2|
        ^this.multiNew('audio', in, guideHz, confidence, voiced, this.modeNumber(mode), minHz, maxHz, centerHz, bandwidthHz, searchRadius)
    }
    init { arg ... theInputs;
        inputs = theInputs;
        ^this.initOutputs(5, rate)
    }
    checkInputs {
        if(inputs[0].rate != 'audio') { ^"input must be audio rate" };
        if(inputs.copyRange(1,3).any { |value| value.rate == 'audio' }) { ^"guide/confidence/voiced must be scalar or control rate" };
        if(inputs.copyRange(4,9).any { |value| value.rate != 'scalar' }) { ^"marker configuration must be scalar" };
        ^nil
    }
}

TDPSOLAShift : UGen {
    *ar { |in, pitchRatio=1.5, guideHz=0, confidence=1, voiced=1, mode=\lentBPF, minHz=65, maxHz=1500, centerHz=220, bandwidthHz=120, searchRadius=0.2, window=\hann, synthesis=\boundedOLA|
        if(mode == \frequencyClock) { mode = 3 };
        if(window.isKindOf(Symbol)) {
            window = [\hann, \triangular, \rectangular, \modifiedHamming, \rbjSmooth].indexOf(window);
            if(window.isNil) { Error("Unknown TDPSOLAShift window").throw };
        };
        if(synthesis.isKindOf(Symbol)) {
            synthesis = [\normalized, \boundedOLA].indexOf(synthesis);
            if(synthesis.isNil) { Error("Unknown TDPSOLAShift synthesis").throw };
        };
        ^this.multiNew('audio', in, pitchRatio, guideHz, confidence, voiced, PitchMarkDetect.modeNumber(mode), minHz, maxHz, centerHz, bandwidthHz, searchRadius, window, synthesis)
    }
    checkInputs {
        if(inputs[0].rate != 'audio') { ^"input must be audio rate" };
        if(inputs[1].rate != 'scalar') { ^"pitchRatio must be scalar" };
        if(inputs.copyRange(2,4).any { |value| value.rate == 'audio' }) { ^"guide/confidence/voiced must be scalar or control rate" };
        if(inputs.copyRange(5,12).any { |value| value.rate != 'scalar' }) { ^"marker and synthesis configuration must be scalar" };
        ^nil
    }
}
