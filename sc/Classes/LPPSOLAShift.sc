// SPDX-License-Identifier: GPL-3.0-or-later
LPPSOLAShift : UGen {
    *ar { |in, pitchRatio=1.5, guideHz=0, confidence=1, voiced=1, mode=\frequencyClock|
        if(mode.isKindOf(Symbol)) {
            mode = [\residualPeak, \frequencyClock].indexOf(mode);
            if(mode.isNil) { Error("Unknown LPPSOLAShift mode").throw };
            mode = [1,3][mode];
        };
        ^this.multiNew('audio', in, pitchRatio, guideHz, confidence, voiced, mode)
    }
    checkInputs {
        if(inputs[0].rate != 'audio') { ^"input must be audio rate" };
        if(inputs[1].rate != 'scalar' or: { inputs[5].rate != 'scalar' }) { ^"ratio and mode must be scalar" };
        if(inputs.copyRange(2,4).any { |v| v.rate == 'audio' }) { ^"guide/confidence/voiced must be scalar or control rate" };
        ^nil
    }
}
