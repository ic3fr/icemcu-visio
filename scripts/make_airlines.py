"""Compagnies aeriennes (code OACI 3 lettres -> nom) -> src/avions/airlinedata.c

L'indicatif d'un vol de ligne commence par le code OACI de la compagnie
(AFR1234 = Air France). Source : OpenFlights airlines.dat (ODbL),
github.com/jpatokal/openflights ; quelques compagnies recentes ajoutees a la main.

    python3 scripts/make_airlines.py airlines.dat
"""
import csv
import os
import sys
import unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXTRA = {   # absentes ou perimees dans OpenFlights
    "VOE": "Volotea", "TVF": "Transavia France", "TRA": "Transavia", "EJU": "easyJet Europe",
    "EZS": "easyJet Suisse", "EZY": "easyJet", "RYR": "Ryanair", "RUK": "Ryanair UK",
    "LDM": "Lauda Europe", "MAY": "Malta Air", "WZZ": "Wizz Air", "WUK": "Wizz Air UK",
    "WMT": "Wizz Air Malta", "NSZ": "Norwegian Air Sweden", "NOZ": "Norwegian",
    "FBU": "French Bee", "AFR": "Air France", "HOP": "Air France Hop", "BEE": "Flybe",
    "VLG": "Vueling", "IBS": "Iberia Express", "DLH": "Lufthansa", "EWG": "Eurowings",
    "CFG": "Condor", "BAW": "British Airways", "KLM": "KLM", "SWR": "Swiss",
    "TAP": "TAP Air Portugal", "AEA": "Air Europa", "ITY": "ITA Airways", "SXS": "SunExpress",
    "TFL": "TUI fly Netherlands", "TUI": "TUI Airways", "JAF": "TUI fly Belgium",
    "XLF": "XL Airways", "ASL": "Air Serbia", "ASR": "Air Saint-Pierre", "AIB": "Airbus",
    "FDX": "FedEx", "UPS": "UPS", "DHK": "DHL", "BCS": "DHL (EAT Leipzig)", "SAS": "SAS",
    "FIN": "Finnair", "AUA": "Austrian", "BEL": "Brussels Airlines", "LOT": "LOT",
    "THY": "Turkish Airlines", "PGT": "Pegasus", "UAE": "Emirates", "QTR": "Qatar Airways",
    "ETD": "Etihad", "DAL": "Delta", "UAL": "United", "AAL": "American", "ACA": "Air Canada",
    "TSC": "Air Transat", "CLH": "Lufthansa CityLine", "CTN": "Croatia Airlines",
    "EIN": "Aer Lingus", "EXS": "Jet2", "TOM": "TUI Airways", "AFL": "Aeroflot",
    "FPO": "ASL Airlines France", "CCM": "Air Corsica", "TJT": "Twin Jet", "AIZ": "Airzena",
    "GAF": "Luftwaffe", "FAF": "Armee de l'Air", "CTM": "COTAM (Armee de l'Air)",
}


def ascii(s):
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    return s.replace('"', "").replace("\\", "").strip()[:22]


def main(path):
    best = {}
    with open(path, encoding="utf-8", errors="ignore") as f:
        for row in csv.reader(f):
            if len(row) < 8:
                continue
            name, icao, active = row[1], row[4].strip().upper(), row[7]
            if len(icao) != 3 or not icao.isalpha():
                continue
            if icao not in best or (active == "Y" and best[icao][1] != "Y"):
                best[icao] = (ascii(name), active)
    names = {k: v[0] for k, v in best.items() if v[0]}
    names.update({k: ascii(v) for k, v in EXTRA.items()})
    out = ["// genere par scripts/make_airlines.py - ne pas modifier",
           "// OpenFlights airlines.dat (ODbL) + ajouts",
           '#include "airlines.h"', "",
           f"const Airline AIRLINES[{len(names)}] = {{"]
    for k in sorted(names):
        out.append(f'  {{"{k}","{names[k]}"}},')
    out.append("};")
    out.append(f"const int AIRLINE_N = {len(names)};")
    with open(os.path.join(ROOT, "src", "avions", "airlinedata.c"), "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"{len(names)} compagnies")


if __name__ == "__main__":
    main(sys.argv[1])
