#!/usr/bin/env python3
# ICE CLI — client en ligne de commande du protocole USB du lanceur (meme protocole
# que docs/index.html (ICE-MCU-Visio), voir src/launcher/usblink.h). Necessite pyserial.
#
#   python tools/ice-cli.py PORT commande...
#     ls                       liste les fichiers de la carte SD
#     put LOCAL DISTANT        envoie un fichier (ex. /firmware/forme-2.1.bin)
#     del DISTANT              supprime un fichier
#     cfg CLE VALEUR           reglage (city, lat, lon, iana, bt on/off...)
#     run ICONE SECONDES       lance une appli et affiche son journal (115 200 bauds)
#     bye                      fin de session
# Ouvrir le port redemarre la carte : le lanceur attend "ICE HELLO" au demarrage.
import serial, sys, time

s = serial.Serial()
s.port = sys.argv[1]; s.baudrate = 921600; s.dtr = False; s.rts = False; s.timeout = 0.1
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
        if l.startswith('['): print('   log:', l)
    return None

ok = None
for i in range(40):
    s.write(b'ICE HELLO\n')
    ok = expect(['ICE OK'], 0.25)
    if ok: break
print('hello:', ok)
if not ok: sys.exit(1)

args = sys.argv[2:]
while args:
    c = args.pop(0)
    if c == 'ls':
        s.write(b'ICE LS\n')
        while True:
            l = expect(['F ', 'END'])
            if not l or l == 'END': break
            print(' ', l)
    elif c == 'put':
        local, remote = args.pop(0), args.pop(0)
        data = open(local, 'rb').read()
        s.write(f'ICE PUT {remote} {len(data)}\n'.encode())
        r = expect(['READY', 'ERR'])
        print('put', remote, r)
        if r != 'READY': continue
        t0 = time.time(); i = 0
        while i < len(data):
            s.write(data[i:i + 4096]); i += min(4096, len(data) - i)
            a = expect(['ACK', 'ERR'], 10)
            if not a or a.startswith('ERR'): print('  erreur', a); break
        print('  ', expect(['DONE', 'ERR'], 10), f'{len(data)/1024/(time.time()-t0):.0f} Ko/s')
    elif c == 'del':
        r = args.pop(0); s.write(f'ICE DEL {r}\n'.encode()); print('del', r, expect(['OK', 'ERR']))
    elif c == 'cfg':
        k, v = args.pop(0), args.pop(0); s.write(f'ICE CFG {k} {v}\n'.encode()); print('cfg', k, v, expect(['OK', 'ERR']))
    elif c == 'run':
        k = args.pop(0); s.write(f'ICE RUN {k}\n'.encode()); print('run', k, expect(['OK', 'ERR']))
        time.sleep(0.3)                                # les applis ecrivent aussi a 921 600 bauds
        t = time.time() + float(args.pop(0))
        while time.time() < t:
            l = line(1)
            if l: print(l, flush=True)
    elif c == 'bye':
        s.write(b'ICE BYE\n'); print('bye', expect(['OK']))
