"""Firmwares publics pour la page en ligne ICE-MCU-Visio (GitHub Pages)

Compile chaque firmware SANS les reglages prives (src/common/secrets.h ignore
grace a -D PUBLIC_BUILD), dans un dossier de compilation a part (.pio/public),
verifie qu'aucun .bin ne contient le mot de passe ou le reseau WiFi prive, puis
range le tout dans docs/firmwares/ :
    docs/firmwares/<appli>-<version>.bin
    docs/firmwares/launcher/ (lanceur + bootloader, partitions, boot_app0)
    docs/firmwares/manifest.json  (tailles) et index.json (liste des fichiers)

    python scripts/make_public.py
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_manifest import APPS, MEASURED, ROOT, PIO, OTA0, FACTORY, RAM_MAX, version  # noqa: E402

OUT = os.path.join(ROOT, "docs", "firmwares")
BUILD = os.path.join(ROOT, ".pio", "public")


def private_strings():
    """Chaines privees a ne jamais publier (lues dans secrets.h, s'il existe)."""
    p = os.path.join(ROOT, "src", "common", "secrets.h")
    if not os.path.exists(p):
        return []
    return [s.encode() for s in re.findall(r'#define\s+\w+\s+"([^"]{4,})"', open(p).read())]


def main():
    env_vars = dict(os.environ, PLATFORMIO_BUILD_DIR=BUILD, PLATFORMIO_BUILD_FLAGS="-D PUBLIC_BUILD")
    secrets = private_strings()
    os.makedirs(os.path.join(OUT, "launcher"), exist_ok=True)
    for f in glob.glob(os.path.join(OUT, "*.bin")) + glob.glob(os.path.join(OUT, "launcher", "*.bin")):
        os.remove(f)                                  # anciennes versions
    apps, files = [], []
    for env, (title, base) in APPS.items():
        r = subprocess.run([PIO, "run", "-e", env], cwd=ROOT, env=env_vars, capture_output=True, text=True)
        m = re.search(r"RAM:.*used (\d+) bytes", r.stdout)
        src = os.path.join(BUILD, env, "firmware.bin")
        if r.returncode or not m or not os.path.exists(src):
            sys.exit(f"{env}: ECHEC de compilation\n{r.stdout[-2000:]}")
        data = open(src, "rb").read()
        for s in secrets:
            if s in data:
                sys.exit(f"{env}: le firmware contient encore un reglage prive : publication annulee")
        v = version(env)
        name = f"{base}-{v}.bin"
        if env == "launcher":
            shutil.copy(src, os.path.join(OUT, "launcher", name))
            files.append(f"firmwares/launcher/{name}")
            for extra, frm in (("bootloader.bin", os.path.join(BUILD, env, "bootloader.bin")),
                               ("partitions.bin", os.path.join(BUILD, env, "partitions.bin")),
                               ("boot_app0.bin", os.path.join(ROOT, "firmwares", "launcher", "boot_app0.bin"))):
                shutil.copy(frm, os.path.join(OUT, "launcher", extra))
                files.append(f"firmwares/launcher/{extra}")
        else:
            shutil.copy(src, os.path.join(OUT, name))
            files.append(f"firmwares/{name}")
        entry = {"env": env, "title": title, "version": v, "file": name, "flash": len(data),
                 "flashMax": FACTORY if env == "launcher" else OTA0, "ram": int(m.group(1)), "ramMax": RAM_MAX}
        if env in MEASURED:
            entry["heapFreeKb"], entry["heapNote"] = MEASURED[env]
        apps.append(entry)
        print(f"{env:12s} {v:5s} {len(data) / 1024:7.0f} Ko")
    now = time.strftime("%Y-%m-%d %H:%M")
    with open(os.path.join(OUT, "manifest.json"), "w") as f:
        json.dump({"generated": now, "apps": apps}, f, indent=1, ensure_ascii=False)
    with open(os.path.join(OUT, "index.json"), "w") as f:
        json.dump({"generated": now, "files": files}, f, indent=1)
    print(f"{len(files)} fichiers dans docs/firmwares (sans reglages prives)")


if __name__ == "__main__":
    main()
