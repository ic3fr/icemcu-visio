#!/usr/bin/env python3
# ICE VSISA — copie le dossier /vsisa (sons, spectres, textes, polices de l'appli VSISA)
# sur la carte SD par le cable USB, avec le lanceur 2.2 ou plus (protocole de
# src/launcher/usblink.h, comme ICE SYNC). Necessite pyserial.
#
#   python tools/ice-vsisa.py PORT DOSSIER_VSISA [vsisa-x.y.bin]
#   ex. : python tools/ice-vsisa.py COM5 dist/sd/vsisa docs/firmwares/vsisa-1.0.bin
#
# DOSSIER_VSISA : le dossier "vsisa" produit par src/mcu/build_sd.py du depot VSISA
# (ou le contenu de vsisa-sd.zip). Seuls les fichiers absents ou de taille differente
# sont envoyes : on peut relancer apres une coupure. Le fichier sig/index.json part en
# dernier (l'appli ne voit les signaux qu'une fois tous les sons copies).
# Environ 60 Ko/s : ~17 min pour 60 Mo (3 variantes), ~6 min avec 1 variante
# (python3 src/mcu/build_sd.py dist/sd 1).
import serial, sys, time, os

if len(sys.argv) < 3:
    sys.exit(__doc__ if __doc__ else "usage : ice-vsisa.py PORT DOSSIER_VSISA [vsisa-x.y.bin]")
SRC = sys.argv[2].rstrip('/\\')
FW = sys.argv[3] if len(sys.argv) > 3 else None

s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 921600; s.dtr = False; s.rts = False; s.timeout = 0.1
s.open()

def line(timeout=5):
    t = time.time() + timeout; b = b''
    while time.time() < t:
        c = s.read(1)
        if not c: continue
        if c == b'\n': return b.decode('utf-8', 'replace').strip('\r')
        b += c
    return None

def expect(prefixes, timeout=5):
    t = time.time() + timeout
    while time.time() < t:
        l = line(max(0.1, t - time.time()))
        if l is None: continue
        if any(l.startswith(p) for p in prefixes): return l
    return None

ok = None
for i in range(60):
    s.write(b'ICE HELLO\n'); ok = expect(['ICE OK'], 0.25)
    if ok: break
print('hello:', ok, flush=True)
if not ok: sys.exit(1)
ver = ok.split()[2] if len(ok.split()) > 2 else '0'
if tuple(int(x) for x in ver.split('.')[:2]) < (2, 2):
    sys.exit(f'lanceur {ver} : il faut le lanceur 2.2 ou plus pour copier /vsisa')

def listing(cmd):
    s.reset_input_buffer(); s.write(cmd.encode() + b'\n'); out = {}
    while True:
        l = expect(['F ', 'END'], 10)
        if not l or l == 'END': return out
        p, _, n = l[2:].partition('\t')
        out[p] = int(n or 0)

def send(path, local):
    data = open(local, 'rb').read()
    s.reset_input_buffer()
    s.write(f'ICE PUT {path} {len(data)}\n'.encode())
    r = expect(['READY', 'ERR'], 10)
    if r != 'READY': print('  refus :', r, flush=True); return False
    i = 0
    while i < len(data):
        s.write(data[i:i + 4096]); i += min(4096, len(data) - i)
        a = expect(['ACK', 'ERR'], 15)
        if not a or a.startswith('ERR'):
            print('  coupure a', i, a, flush=True); time.sleep(6); return False
    return expect(['DONE', 'ERR'], 15) == 'DONE'

def put(path, local):
    for essai in range(3):
        if send(path, local): return True
        print('  nouvel essai', path, flush=True)
    return False

# 1. le firmware dans /firmware
if FW:
    name = os.path.basename(FW)
    have = listing('ICE LS')
    if have.get('/firmware/' + name) == os.path.getsize(FW): print('firmware deja present :', name)
    else: print('firmware', name, 'envoye' if put('/firmware/' + name, FW) else 'ECHEC', flush=True)

# 2. le dossier /vsisa
have = listing('ICE LS /vsisa')
todo = []
for dp, _, fs in os.walk(SRC):
    for f in sorted(fs):
        local = os.path.join(dp, f)
        rel = os.path.relpath(local, SRC).replace('\\', '/')
        if f.startswith('.'): continue
        if have.get('/vsisa/' + rel) != os.path.getsize(local): todo.append((rel, local))
todo.sort(key=lambda x: x[0] == 'sig/index.json')            # index.json en dernier
total = sum(os.path.getsize(l) for _, l in todo)
print(f'{len(todo)} fichier(s) a envoyer, {total / 1048576:.1f} Mo', flush=True)
t0 = time.time(); sent = 0; fails = 0
for k, (rel, local) in enumerate(todo):
    if put('/vsisa/' + rel, local): sent += os.path.getsize(local)
    else: fails += 1; print('ECHEC', rel, flush=True)
    if k % 20 == 0 or k == len(todo) - 1:
        el = time.time() - t0; rate = sent / el if el else 0
        rest = (total - sent) / rate if rate else 0
        print(f'  {k + 1}/{len(todo)}  {sent / 1048576:.1f} Mo  {rate / 1024:.0f} Ko/s  reste ~{rest / 60:.0f} min', flush=True)

s.write(b'ICE BYE\n'); expect(['OK'])
print('fini' if not fails else f'fini, {fails} echec(s) : relancer la commande', flush=True)
