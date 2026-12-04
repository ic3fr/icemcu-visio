#!/usr/bin/env python3
# ICE SYNC — met la carte SD a jour depuis un dossier de firmwares, par le cable USB
# (protocole de src/launcher/usblink.h, comme ICE INSTALLER). Necessite pyserial.
#
#   python tools/ice-sync.py PORT firmwares
#
# Envoie chaque <appli>-<version>.bin absent de /firmware, puis retire les autres
# versions de la meme appli (le lanceur prend la plus haute). Rien n'est supprime
# si l'envoi a echoue ; chaque envoi est retente 3 fois.
import serial, sys, time, os, re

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

s.write(b'ICE LS\n'); sd = []
while True:
    l = expect(['F ', 'END'])
    if not l or l == 'END': break
    p = l[2:].split('\t')[0]
    if p.startswith('/firmware/'): sd.append(p[10:])

pat = re.compile(r'^(.+)-\d+(\.\d+)*\.bin$')
local = sorted(f for f in os.listdir(sys.argv[2]) if pat.match(f))
base = lambda n: pat.match(n).group(1)

def send(n):
    data = open(os.path.join(sys.argv[2], n), 'rb').read()
    s.reset_input_buffer()
    s.write(f'ICE PUT /firmware/{n} {len(data)}\n'.encode())
    if expect(['READY', 'ERR'], 10) != 'READY': return False
    i = 0
    while i < len(data):
        s.write(data[i:i + 4096]); i += min(4096, len(data) - i)
        a = expect(['ACK', 'ERR'], 15)
        if not a or a.startswith('ERR'):
            print('  coupure a', i, a, flush=True); time.sleep(6); return False
    return expect(['DONE', 'ERR'], 15) == 'DONE'

for n in local:
    if n in sd: continue
    good = False
    for essai in range(3):
        good = send(n)
        print('envoye' if good else 'echec', n, 'essai', essai + 1, flush=True)
        if good: break
    if not good: continue                   # rien n'est supprime sans envoi reussi
    for o in sd:
        if pat.match(o) and base(o) == base(n) and o != n:
            s.write(f'ICE DEL /firmware/{o}\n'.encode()); print('supprime', o, expect(['OK', 'ERR']), flush=True)

s.write(b'ICE BYE\n'); expect(['OK'])
print('fini', flush=True)
