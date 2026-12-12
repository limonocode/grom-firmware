"""Encode fresh RGB frames from the host build of the actual LCD renderer."""
from pathlib import Path
import struct
import subprocess
import sys
import zlib


def chunk(kind, payload):
    return struct.pack(">I",len(payload)) + kind + payload + struct.pack(">I",zlib.crc32(kind + payload))


def png(pixels, width, height):
    assert len(pixels) == width * height * 3
    lines = b"".join(b"\0"+pixels[i:i+width*3] for i in range(0,len(pixels),width*3))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,2,0,0,0)) +
            chunk(b"IDAT",zlib.compress(lines,9)) + chunk(b"IEND",b""))


def render(executable, destination, examples=None):
    if examples is None:
        examples={"user":"Grom, are you there?", "assistant":"Yes, I am here!"}
    destination.mkdir(parents=True,exist_ok=True)
    sheet = []
    for skin in ("sky","web2000","web3010"):
        row = []
        for phase in ("idle","listen","speak","pair","setup"):
            args=[executable,skin,phase]
            if phase in ("listen","speak"):
                args.append(examples["user"])
            if phase=="speak":
                args.append(examples["assistant"])
            pixels = subprocess.check_output(args)
            (destination / f"{skin}-{phase}.png").write_bytes(png(pixels,240,240))
            row.append(pixels)
        for y in range(240):
            # Neutral sheet outside the round mask. Individual frames remain exact LCD pixels.
            for frame in row[:3]:
                for x in range(240):
                    i=3*(y*240+x)
                    sheet.append(frame[i:i+3] if (x-120)**2+(y-120)**2<14400 else bytes((42,45,52)))
    (destination / "screens.png").write_bytes(png(b"".join(sheet),720,720))


if __name__ == "__main__":
    render(sys.argv[1],Path(sys.argv[2]))
