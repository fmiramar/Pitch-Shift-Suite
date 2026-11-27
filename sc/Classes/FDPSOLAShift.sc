// SPDX-License-Identifier: GPL-3.0-or-later
FDPSOLAShift : UGen {
    *ar { |in, pitchRatio=1.5, marks=0, markAge=0, voiced=1, spectralMode=\compression|
        if(spectralMode.isKindOf(Symbol)) {
            spectralMode = [\compression, \repetition].indexOf(spectralMode);
            if(spectralMode.isNil) { Error("Unknown FDPSOLAShift spectralMode").throw };
        };
        ^this.multiNew('audio', in, pitchRatio, marks, markAge, voiced, spectralMode)
    }
    checkInputs {
        if(inputs[0].rate != 'audio') { ^"input must be audio rate" };
        if(inputs[1].rate != 'scalar' or: { inputs[5].rate != 'scalar' }) { ^"ratio and spectralMode must be scalar" };
        if(inputs[4].rate == 'audio') { ^"voiced must be scalar or control rate" };
        if(inputs[2].rate == 'control') { ^"marks must be audio-rate one-sample notifications, or scalar zero" };
        ^nil
    }
}
