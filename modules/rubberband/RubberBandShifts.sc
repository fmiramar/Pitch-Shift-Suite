RubberBandR2Shift : UGen {
    *ar { |in, ratio=1, transients=\smooth|
        if(transients.isKindOf(Symbol)) {
            transients = [\smooth, \crisp].indexOf(transients);
            if(transients.isNil) { Error("Unknown RubberBandR2Shift transient mode").throw };
        };
        ^this.multiNew('audio', in, ratio, transients)
    }
    checkInputs {
        if (inputs.at(0).rate != 'audio') { ^"input must be audio rate" };
        if (inputs.at(1).rate == 'audio') { ^"ratio must be scalar or control rate" };
        if (inputs.size>2 and: { inputs[2].rate != 'scalar' }) { ^"transients must be scalar" };
        ^nil
    }
}

RubberBandR3Shift : RubberBandR2Shift {
    *ar { |in, ratio=1| ^this.multiNew('audio', in, ratio) }
}

RubberBandLiveShift : RubberBandR2Shift {
    *ar { |in, ratio=1| ^this.multiNew('audio', in, ratio) }
}
