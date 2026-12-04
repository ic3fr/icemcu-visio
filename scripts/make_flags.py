"""Pays d'immatriculation des avions -> src/avions/flagdata.c

L'adresse OACI 24 bits d'un avion (champ "hex" d'ADS-B) appartient a une
plage attribuee a un pays. Table des plages : tar1090 (html/flags.js,
github.com/wiedehopf/tar1090, licence GPL), noms traduits ici en francais.
Chaque pays connu recoit un petit drapeau dessine (12 x 8 px) : voir flags.cpp.

    python3 scripts/make_flags.py flags.js
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# type de dessin (flags.h) et couleurs
V3, H3, H2, V2, NORD, DOT, UK, US, CH, CA, ES, PT, GR, CZ, IL, BR, AU, AE, PLAIN = range(19)
R, W, B, G, K, Y = 0xD52B1E, 0xFFFFFF, 0x0035A0, 0x009246, 0x111111, 0xFFCE00
FLAGS = {
    "fr": ("France", V3, 0x0055A4, W, 0xEF4135), "it": ("Italie", V3, G, W, 0xCE2B37),
    "be": ("Belgique", V3, K, 0xFDDA24, 0xEF3340), "ie": ("Irlande", V3, 0x169B62, W, 0xFF883E),
    "ro": ("Roumanie", V3, 0x002B7F, 0xFCD116, 0xCE1126), "mx": ("Mexique", V3, 0x006847, W, 0xCE1126),
    "ng": ("Nigeria", V3, 0x008751, W, 0x008751), "td": ("Tchad", V3, 0x002664, 0xFECB00, 0xC60C30),
    "ml": ("Mali", V3, 0x14B53A, 0xFCD116, 0xCE1126), "sn": ("Senegal", V3, 0x00853F, 0xFDEF42, 0xE31B23),
    "ci": ("Cote d'Ivoire", V3, 0xF77F00, W, 0x009E60), "gn": ("Guinee", V3, 0xCE1126, 0xFCD116, 0x009460),
    "cm": ("Cameroun", V3, 0x007A5E, 0xCE1126, 0xFCD116), "pe": ("Perou", V3, 0xD91023, W, 0xD91023),
    "de": ("Allemagne", H3, K, 0xDD0000, 0xFFCE00), "nl": ("Pays-Bas", H3, 0xAE1C28, W, 0x21468B),
    "lu": ("Luxembourg", H3, 0xED2939, W, 0x00A1DE), "at": ("Autriche", H3, 0xED2939, W, 0xED2939),
    "ru": ("Russie", H3, W, 0x0039A6, 0xD52B1E), "hu": ("Hongrie", H3, 0xCD2A3E, W, 0x436F4D),
    "bg": ("Bulgarie", H3, W, 0x00966E, 0xD62612), "lt": ("Lituanie", H3, 0xFDB913, 0x006A44, 0xC1272D),
    "ee": ("Estonie", H3, 0x0072CE, K, W), "rs": ("Serbie", H3, 0xC6363C, 0x0C4076, W),
    "si": ("Slovenie", H3, W, 0x005DA4, 0xED1C24), "sk": ("Slovaquie", H3, W, 0x0B4EA2, 0xEE1C25),
    "hr": ("Croatie", H3, 0xFF0000, W, 0x171796), "lv": ("Lettonie", H3, 0x9E3039, W, 0x9E3039),
    "ar": ("Argentine", H3, 0x74ACDF, W, 0x74ACDF), "in": ("Inde", H3, 0xFF9933, W, 0x138808),
    "ir": ("Iran", H3, 0x239F40, W, 0xDA0000), "eg": ("Egypte", H3, 0xCE1126, W, K),
    "ye": ("Yemen", H3, 0xCE1126, W, K), "iq": ("Irak", H3, 0xCE1126, W, K),
    "sy": ("Syrie", H3, 0xCE1126, W, K), "am": ("Armenie", H3, 0xD90012, 0x0033A0, 0xF2A800),
    "ga": ("Gabon", H3, 0x009E60, 0xFCD116, 0x3A75C4), "co": ("Colombie", H3, 0xFCD116, 0x003893, 0xCE1126),
    "ua": ("Ukraine", H2, 0x0057B7, 0xFFD700, 0), "pl": ("Pologne", H2, W, 0xDC143C, 0),
    "sg": ("Singapour", H2, 0xEF3340, W, 0), "id": ("Indonesie", H2, 0xFF0000, W, 0),
    "mc": ("Monaco", H2, 0xCE1126, W, 0), "mt": ("Malte", V2, W, 0xCF142B, 0),
    "dz": ("Algerie", V2, 0x006233, W, 0), "qa": ("Qatar", V2, W, 0x8A1538, 0),
    "dk": ("Danemark", NORD, 0xC8102E, W, 0), "se": ("Suede", NORD, 0x006AA7, 0xFECC00, 0),
    "no": ("Norvege", NORD, 0xBA0C2F, W, 0x00205B), "fi": ("Finlande", NORD, W, 0x002F6C, 0),
    "is": ("Islande", NORD, 0x02529C, W, 0xDC1E35),
    "jp": ("Japon", DOT, W, 0xBC002D, 0), "cn": ("Chine", DOT, 0xDE2910, 0xFFDE00, 0),
    "tr": ("Turquie", DOT, 0xE30A17, W, 0), "tn": ("Tunisie", DOT, 0xE70013, W, 0),
    "ma": ("Maroc", DOT, 0xC1272D, 0x006233, 0), "kr": ("Coree du Sud", DOT, W, 0xCD2E3A, 0),
    "bd": ("Bangladesh", DOT, 0x006A4E, 0xF42A41, 0), "vn": ("Vietnam", DOT, 0xDA251D, 0xFFFF00, 0),
    "gb": ("Royaume-Uni", UK, 0x012169, W, 0xC8102E), "us": ("Etats-Unis", US, 0xB22234, W, 0x3C3B6E),
    "ch": ("Suisse", CH, 0xDA291C, W, 0), "ca": ("Canada", CA, 0xD52B1E, W, 0),
    "es": ("Espagne", ES, 0xAA151B, 0xF1BF00, 0), "pt": ("Portugal", PT, 0x006600, 0xFF0000, 0),
    "gr": ("Grece", GR, 0x0D5EAF, W, 0), "cz": ("Tchequie", CZ, W, 0xD7141A, 0x11457E),
    "il": ("Israel", IL, W, 0x0038B8, 0), "br": ("Bresil", BR, 0x009C3B, 0xFFDF00, 0x002776),
    "au": ("Australie", AU, 0x012169, W, 0xE4002B), "nz": ("Nouvelle-Zelande", AU, 0x012169, W, 0xC8102E),
    "ae": ("Emirats arabes unis", AE, 0x00732F, W, K), "sa": ("Arabie saoudite", PLAIN, 0x006C35, W, 0),
    "kw": ("Koweit", AE, 0x007A3D, W, K), "jo": ("Jordanie", AE, K, W, 0x007A3D),
    "za": ("Afrique du Sud", PLAIN, 0x007749, 0xFFB81C, 0), "ly": ("Libye", H3, 0xE70013, K, 0x239E46),
    "lb": ("Liban", H3, 0xED1C24, W, 0xED1C24), "cy": ("Chypre", PLAIN, W, 0xD57800, 0),
    "ge": ("Georgie", CH, W, 0xFF0000, 0), "by": ("Bielorussie", H2, 0xC8313E, 0x4AA657, 0),
    "md": ("Moldavie", V3, 0x003DA5, 0xFFD100, 0xCC092F), "al": ("Albanie", PLAIN, 0xE41E20, K, 0),
    "mk": ("Macedoine du Nord", DOT, 0xD20000, 0xFFE600, 0), "ba": ("Bosnie", PLAIN, 0x002395, 0xFECB00, 0),
    "me": ("Montenegro", PLAIN, 0xC40308, 0xD4AF37, 0), "az": ("Azerbaidjan", H3, 0x0092BC, 0xE4002B, 0x00AF66),
    "kz": ("Kazakhstan", PLAIN, 0x00AFCA, 0xFEC50C, 0), "pk": ("Pakistan", PLAIN, 0x01411C, W, 0),
    "et": ("Ethiopie", H3, 0x078930, 0xFCDD09, 0xDA121A), "ke": ("Kenya", H3, K, 0xBB0000, 0x006600),
    "cl": ("Chili", H2, W, 0xD52B1E, 0), "ve": ("Venezuela", H3, 0xFFCC00, 0x00247D, 0xCF142B),
    "my": ("Malaisie", US, 0xCC0001, W, 0x010066), "ph": ("Philippines", H2, 0x0038A8, 0xCE1126, 0),
    "tw": ("Taiwan", PLAIN, 0xFE0000, 0x000095, 0), "hk": ("Hong Kong", DOT, 0xDE2910, W, 0),
    "om": ("Oman", PLAIN, 0xDB161B, W, 0), "bh": ("Bahrein", V2, W, 0xCE1126, 0),
}


def main(path):
    src = open(path, encoding="utf-8").read()
    rows = re.findall(r'start:\s*(0x[0-9A-Fa-f]+),\s*end:\s*(0x[0-9A-Fa-f]+),\s*country:\s*"([^"]*)",\s*country_code:\s*"([^"]*)"', src)
    out = ["// genere par scripts/make_flags.py - ne pas modifier",
           "// plages d'adresses OACI : tar1090 (html/flags.js)",
           '#include "flags.h"', ""]
    ent = []
    for s, e, name, cc in rows:
        f = FLAGS.get(cc.lower())
        if f:
            fr, t, c1, c2, c3 = f
        else:
            fr, t, c1, c2, c3 = name, 255, 0, 0, 0       # pays sans drapeau dessine : nom seul
        fr = fr.replace('"', "")
        ent.append((int(s, 16), int(e, 16), fr, t, c1, c2, c3))
    ent.sort()
    out.append(f"const FlagRange FLAG_RANGES[{len(ent)}] = {{")
    for s, e, fr, t, c1, c2, c3 in ent:
        out.append(f'  {{0x{s:06X},0x{e:06X},"{fr}",{t},0x{c1:06X},0x{c2:06X},0x{c3:06X}}},')
    out.append("};")
    out.append(f"const int FLAG_RANGE_N = {len(ent)};")
    with open(os.path.join(ROOT, "src", "avions", "flagdata.c"), "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"{len(ent)} plages, {sum(1 for x in ent if x[3] != 255)} avec drapeau")


if __name__ == "__main__":
    main(sys.argv[1])
