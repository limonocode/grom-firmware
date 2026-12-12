"""Build and validate one standalone ESP32-S3 application. Never flash a device."""
import argparse
import json
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys

from screens import render
from preflight import BOX, PROJECTS

ROOT = Path(__file__).resolve().parents[1]


def run(*cmd):
    subprocess.run(cmd, check=True, cwd=ROOT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=PROJECTS, default=BOX)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--overlay", type=Path, help="External UI pack, omitted for English")
    parser.add_argument("--language", default="en", help="Two-letter expected application language")
    parser.add_argument("--backup", type=Path, required=True)
    parser.add_argument("--verify-copy", type=Path, required=True)
    parser.add_argument("--server-python", type=Path, help="Enable the in-process mock gateway test")
    args = parser.parse_args()
    output = args.output.resolve()
    language = args.language
    if output.suffix != ".bin" or output in (args.backup.resolve(), args.verify_copy.resolve()):
        parser.error("Choose a separate .bin destination")
    if not re.fullmatch("[a-z]{2}", language) or (language == "en") == bool(args.overlay):
        parser.error("Use English without an overlay, or a separate language with an overlay")
    overlay = args.overlay.resolve() if args.overlay else None
    if overlay and any(p.is_relative_to(ROOT.parent) for p in (overlay, output)):
        parser.error("Keep the private UI pack and its output outside the checkout")
    profile = args.board + "-" + language
    target = ROOT / "build" / profile
    host = ROOT / "build" / ("tests-" + profile)
    flag = "-DGB_OVERLAY=" + str(overlay or "")
    run("idf.py", "-B", target, "-DIDF_TARGET=esp32s3", "-DGB_BOARD=" + args.board, flag,
        f"-DSDKCONFIG={target / 'sdkconfig'}", "build")
    run("cmake", "-S", "test/host", "-B", host, flag,
        f"-DPython3_EXECUTABLE={args.server_python.absolute() if args.server_python else sys.executable}",
        "-DGB_SERVER_TESTS=" + ("ON" if args.server_python else "OFF"))
    run("cmake", "--build", host, "-j", "4")
    run("ctest", "--test-dir", host, "--output-on-failure")
    image = target / (PROJECTS[args.board] + ".bin")
    run(sys.executable, "tools/preflight.py", "--board", args.board, "--image", image, "--backup", args.backup.resolve(),
        "--verify-copy", args.verify_copy.resolve())
    data = image.read_bytes()
    markers = (f"<html lang='{language}'>", f'{{"language":"{language}","board":')
    if not all(s.encode() in data for s in markers):
        parser.error("Wrong portal or activation language in the linked application")
    page = subprocess.check_output([host / "render", "sky", "portal"]).rstrip(b"\n")
    if page not in data:
        parser.error("Host and embedded portal content differs")
    output.parent.mkdir(exist_ok=True, parents=True)
    samples = json.loads((overlay / "examples.json").read_text(encoding="utf-8")) if overlay else None
    render(host / "render", output.parent, samples)
    output.write_bytes(data)
    digest = sha256(data).hexdigest()
    if sha256(output.read_bytes()).hexdigest() != digest:
        raise OSError("Application copy verification failed")
    output.with_suffix(".bin.sha256").write_text(f"{digest}  {output.name}\n", encoding="ascii")
    print(f"Verified {language} application {output}, {len(data):,} bytes, SHA-256 {digest}")


if __name__ == "__main__":
    main()
