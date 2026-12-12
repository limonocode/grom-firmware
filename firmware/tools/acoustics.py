"""Measure time-aligned microphone, DAC reference and AFE output captured on a bench."""
import argparse
from array import array
import json
from math import log10, sqrt
from pathlib import Path
import sys
import wave


def metrics(mic, ref, out):
    if not (len(mic) == len(ref) == len(out) and len(mic)):
        raise ValueError("Provide three aligned channels of equal length")

    def power(x):
        return sum(a*a for a in x) / len(x)

    def corr(x, y):
        denom = sqrt(power(x)*power(y))
        return sum(a*b for a,b in zip(x,y)) / len(x) / denom if denom else None

    def level(x):
        p = power(x)
        return 10*log10(p / (32768**2)) if p else None

    before, after = level(mic), level(out)
    return {
        "mic_dbfs": before, "reference_dbfs": level(ref), "out_dbfs": after,
        "mic_reference": corr(mic,ref), "out_reference": corr(out,ref),
        "attenuation_db": before-after if None not in (before,after) else None,
    }


def report(path):
    with wave.open(str(path),"rb") as wav:
        if (wav.getframerate(), wav.getsampwidth(), wav.getnchannels()) != (16000,2,3):
            raise ValueError("Use 16 kHz PCM16 with three aligned channels")
        samples = array("h",wave.readframes(wav.getnframes()))
    if sys.byteorder != "little":
        samples.byteswap()
    return metrics(samples[0::3],samples[1::3],samples[2::3])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for case in ("speaker", "person", "both"):
        parser.add_argument("--"+case, type=Path, required=True)
    print(json.dumps({case:report(path) for case,path in vars(parser.parse_args()).items()},indent=2))
