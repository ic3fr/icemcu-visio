"""Fiche des firmwares pour ICE INSTALLER : firmwares/manifest.json

Pour chaque firmware : version, taille du programme (fichier .bin) et place
disponible dans sa partition, RAM statique (variables globales, d'apres
l'edition de liens PlatformIO) et, quand elle a ete mesuree sur la carte, la
RAM encore libre une fois l'appli lancee (journal serie "... Ko libres").

    python scripts/make_manifest.py          (recompile si besoin chaque env)
"""
import json
import os
import re
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PIO = os.path.expanduser("~/.platformio/penv/bin/pio")
OTA0 = 0x210000          # partitions.csv : ota_0 (applis)
FACTORY = 0x1D0000       # partitions.csv : factory (lanceur)
RAM_MAX = 327680         # DRAM de l'ESP32 (pas de PSRAM sur la carte)

# env -> (titre affiche, nom du fichier)
APPS = {
    "launcher": ("BOOT", "launcher"), "astro": ("ASTRO", "astro"), "radio": ("RADIO", "radio"),
    "avions": ("AVIONS", "avions"), "forme": ("PIXEL 3D", "forme"), "horloge": ("HORLOGE", "horloge"),
    "spectre": ("SPECTRE", "spectre"), "spectreplus": ("MP3SP", "spectreplus"),
    "anspectre": ("ANSPECTRE", "anspectre"), "visage": ("VISAGE", "visage"), "reseau": ("WIFI BT", "reseau"),
    "infosys": ("INFOSYS", "infosys"), "ais": ("AIS", "ais"), "satellites": ("SATELLITES", "satellites"), "lanscan": ("SCAN LAN", "lanscan"),
    "facette": ("FACETTE 3D", "facette"),
    "vsisa": ("VSISA", "vsisa"),
}
# RAM libre mesuree sur la carte (Ko, journal serie), avec les conditions de la mesure
MEASURED = {
    "forme": (138, "10 000 points"),
    "radio": (123, "WiFi + donnees"),
    "anspectre": (143, "micro + images"),
    "spectreplus": (27, "Bluetooth + MP3"),
    "reseau": (210, "ecran d'accueil"),
}


def version(env):
    txt = open(os.path.join(ROOT, "platformio.ini")).read()
    sec = re.search(r"\[env:%s\](.*?)(?=\n\[env:|\Z)" % re.escape(env), txt, re.S).group(1)
    return re.search(r'APP_VERSION=\\"([\d.]+)\\"', sec).group(1)


def main():
    out = []
    for env, (title, base) in APPS.items():
        r = subprocess.run([PIO, "run", "-e", env], cwd=ROOT, capture_output=True, text=True)
        m = re.search(r"RAM:.*used (\d+) bytes", r.stdout)
        binp = os.path.join(ROOT, ".pio", "build", env, "firmware.bin")
        if r.returncode or not m or not os.path.exists(binp):
            print(f"{env}: ECHEC de compilation")
            continue
        size = os.path.getsize(binp)
        v = version(env)
        entry = {
            "env": env, "title": title, "version": v,
            "file": f"{base}-{v}.bin",
            "flash": size, "flashMax": FACTORY if env == "launcher" else OTA0,
            "ram": int(m.group(1)), "ramMax": RAM_MAX,
        }
        if env in MEASURED:
            entry["heapFreeKb"], entry["heapNote"] = MEASURED[env]
        out.append(entry)
        print(f"{env:12s} {v:5s} flash {size/1024:7.0f} Ko  RAM statique {entry['ram']/1024:5.0f} Ko")
    doc = {"generated": time.strftime("%Y-%m-%d %H:%M"), "apps": out}
    with open(os.path.join(ROOT, "firmwares", "manifest.json"), "w") as f:
        json.dump(doc, f, indent=1, ensure_ascii=False)


if __name__ == "__main__":
    main()
