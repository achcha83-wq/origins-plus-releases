"""Build the portable Tizen TPK. The installer signs it for the recipient's TV."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from xml.etree import ElementTree
from zipfile import ZipFile, ZIP_DEFLATED, ZipInfo

ROOT = Path(__file__).resolve().parents[1]
# Only the unmodified Samsung host adapters and support libraries are reused.
# They come from the matching open source stremio-origin/tizen v1.2.0 release.
HOST_SHA = "af993bb8bc790a1d27096499c5a528816461bc5373ceef775a5aaf46967d0cd6"
HOST = ("StremioOrigin.deps.json", "bin/StremioOrigin.dll", "res/libsbengine.so", "res/libsbdts.so",
        *(f"bin/StremioOrigin.Host{letter}.dll" for letter in "ABCD"))


def build(host):
    if hashlib.sha256(host.read_bytes()).hexdigest() != HOST_SHA:
        raise ValueError("Unexpected Samsung host package")
    native = ROOT / "build/tizen/libstremioorigin.so"
    stripped = native.with_suffix(".so.stripped")
    subprocess.run([sys.executable, ROOT / "tools/elfstrip.py", native, stripped], check=True)
    subprocess.run([sys.executable, ROOT / "tools/tizen-libcheck.py", stripped], check=True)
    tv = ROOT / "tizentv"
    manifest = (tv / "tizen-manifest.xml").read_bytes()
    version = json.loads((ROOT / "pkg/appinfo.json").read_bytes())["version"]
    if ElementTree.fromstring(manifest).get("version") != version:
        raise ValueError("Mismatched Samsung version")
    target = ROOT / "dist" / f"Origins-Plus-{version}-Samsung-TV.tpk"
    target.parent.mkdir(exist_ok=True)
    work = target.with_suffix(".partial")
    with ZipFile(host) as source, ZipFile(work, "w") as archive:
        def put(name, data):
            info = ZipInfo(name)
            info.create_system = 3
            info.external_attr = (0o100755 if name.endswith(".so") else 0o100644) << 16
            archive.writestr(info, data, compress_type=ZIP_DEFLATED)
        for name in HOST:
            put(name, source.read(name))
        put("tizen-manifest.xml", manifest)
        put("res/appinfo.json", json.dumps(dict(id="StrOrigTV1.StremioOrigin", version=version)).encode())
        put("res/versao.txt", version.encode())
        put("shared/res/StremioOriginTile.png", (tv / "launcher-icon.png").read_bytes())
        put("res/silence.wav", (tv / "silence.wav").read_bytes())
        for directory in ("lib", "res"):
            put(directory + "/" + native.name, stripped.read_bytes())
        assets = ROOT / "assets"
        for path in sorted(assets.rglob("*")):
            if path.is_symlink():
                raise ValueError("Asset link in TPK")
            if path.is_file() and not path.name.startswith("."):
                body = tv / "whatsnew.json" if path == assets / "whatsnew.json" else path
                put("res/art/" + path.relative_to(assets).as_posix(), body.read_bytes())
    subprocess.run([sys.executable, ROOT / "tools/private-check.py", work], check=True)
    work.replace(target)
    print(target)


if __name__ == "__main__":
    build(Path(sys.argv[1]))
