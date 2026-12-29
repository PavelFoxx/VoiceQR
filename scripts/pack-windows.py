"""Package an existing self-contained WPF build, including corresponding source."""
from pathlib import Path
import hashlib
import os
import struct
import zipfile

root = Path(__file__).resolve().parents[1]
os.chdir(root)
artifacts = Path(os.environ.get("VOICEQR_ARTIFACTS", "artifacts"))
artifacts.mkdir(parents=True, exist_ok=True)
win = Path(".work/win")
nuget = win / "nuget"
prefix = "VoiceQR Studio/"
source = artifacts / "VoiceQR-Source.zip"
dist = artifacts / "VoiceQR-Studio-Windows-x64.zip"

def ensure_x64(path):
    with path.open("rb") as stream:
        assert stream.read(2) == b"MZ", path
        stream.seek(60)
        offset, = struct.unpack("<I", stream.read(4))
        stream.seek(offset)
        assert stream.read(6) == b"PE\0\0\x64\x86", path

def sources():
    for name in (".gitignore", "AGENTS.md", "CMakeLists.txt", "README.md", "DEVELOPMENT_LOG.md"):
        if Path(name).is_file():
            yield Path(name)
    for folder in ("docs", "apps", "scripts", "protocol", "native", "tests"):
        for d, dirs, files in os.walk(folder):
            dirs[:] = sorted(n for n in dirs if not n.startswith(".") and
                             n not in {"bin", "obj", "build", "assets", "__pycache__", "node_modules"})
            for name in sorted(files):
                p = Path(d, name)
                if name.startswith(".") or name == "local.properties" or name.endswith("_wpftmp.csproj"):
                    continue
                if p.is_symlink() or p.suffix.lower() in {".log", ".key", ".p12", ".pem", ".keystore", ".jks", ".pass", ".dll", ".exe", ".apk"}:
                    raise ValueError(f"Unexpected file: {p}")
                yield p

with zipfile.ZipFile(source, "w", zipfile.ZIP_DEFLATED, compresslevel=7) as z:
    for path in sources():
        z.write(path, "VoiceQR/" + path.as_posix())

with zipfile.ZipFile(dist, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for name in ("VoiceQR Studio.exe", "voiceqr.dll", "codec2.dll"):
        path = win / "publish" / name
        ensure_x64(path)
        z.write(path, prefix + name)
    z.writestr(prefix + "START.txt", Path("docs/WINDOWS.txt").read_text(encoding="utf-8").replace("\n", "\r\n").encode("utf-8-sig"))
    z.write("tests/fixtures/studio.png", prefix + "Examples/VoiceQR-30s.png")
    z.write("tests/fixtures/story.wav", prefix + "Examples/VoiceQR-30s.wav")
    z.write(source, prefix + "Source.zip", zipfile.ZIP_STORED)
    legal = prefix + "Licenses/"
    z.write("native/codec2/COPYING", legal + "Codec2-LGPL.txt")
    z.write("native/jabcode/LICENSE", legal + "JAB-MIT.txt")
    for name in ("Codec2-ThirdParty", "OpenCORE-AMR", "Opus", "Opusfile", "Ogg"):
        z.write("docs/licenses/" + name + ".txt", legal + name + ".txt")
    z.write("docs/DEPENDENCIES.md", legal + "Dependencies.md")
    z.write(next(win.glob("llvm-mingw-*/LICENSE.TXT"), Path(".work/llvm/LICENSE.TXT")), legal + "LLVM.txt")
    for package in ("microsoft.windowsdesktop.app.runtime.win-x64", "microsoft.netcore.app.runtime.win-x64",
                    "microsoft.extensions.logging.abstractions", "microsoft.extensions.dependencyinjection.abstractions"):
        for kind in ("LICENSE*", "THIRD-PARTY-NOTICES*"):
            texts = list((nuget / package).glob("*/" + kind))
            if kind.startswith("LICENSE") and not texts:
                raise RuntimeError(package)
            for path in texts:
                z.write(path, legal + package + "-" + path.name)
    notice = Path("native/jabcode/LICENSE").read_text(encoding="utf-8")
    permission = notice[notice.index("Permission is hereby granted"):]
    z.writestr(legal + "NAudio-PDFsharp-MIT.txt",
               "MIT License\n\nNAudio 2.2.1 (Core, WinMM, Wasapi)\nCopyright (c) Mark Heath 2023\n\n"
               "PDFsharp-WPF 6.2.4\nCopyright (c) 2026 empira\n\n" + permission)

for output in (source, dist):
    with zipfile.ZipFile(output) as z:
        assert z.testzip() is None
        print(output, len(z.namelist()), output.stat().st_size)
files = (dist, source, artifacts / "VoiceQR-Player.apk", artifacts / "VoiceQR-Player-parallel.apk",
         artifacts / "VoiceQR-Studio-macOS-Intel.zip", artifacts / "VoiceQR-Print.pdf")
with (artifacts / "SHA256SUMS.txt").open("w") as checks:
    for out in files:
        if out.exists():
            checks.write(hashlib.sha256(out.read_bytes()).hexdigest() + "  " + out.name + "\n")
