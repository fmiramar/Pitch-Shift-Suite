// SPDX-License-Identifier: GPL-3.0-or-later
PeriodSynchronousShift : UGen {
    *ar { |in, pitchRatio=1.5, centerHz=220, bandwidthHz=120, minHz=65, maxHz=1500|
        ^this.multiNew('audio', in, pitchRatio, centerHz, bandwidthHz, minHz, maxHz)
    }
    checkInputs {
        if(inputs[0].rate != 'audio') { ^"input must be audio rate" };
        if(inputs.copyRange(1,5).any { |value| value.rate != 'scalar' }) { ^"configuration must be scalar" };
        ^nil
    }
}
