# Pictures of an emulator's screen as fast as they come, from the moment it is let run (4 Dec 2026), for the marks
# Starnet's loader and kernel paint on the bootloader's screen before there is a console (vm/dark-in.sh).
#   python3 -I shots.py <qmp socket> <folder> <how many> [seconds between]
# The emulator must have been started with -S (waiting): this lets it go, then asks for <how many> screen dumps,
# <folder>/m-000.ppm on. One QMP connection for all of them, so nothing is lost to starting Python each time.
import json, socket, sys, time

sock, out, count = sys.argv[1], sys.argv[2], int(sys.argv[3])
gap = float(sys.argv[4]) if len(sys.argv) > 4 else 0.03
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
for _ in range(100):
    try:
        s.connect(sock); break
    except OSError:
        time.sleep(0.1)
f = s.makefile('rw')
json.loads(f.readline())

def ask(cmd, **args):
    f.write(json.dumps({'execute': cmd, 'arguments': args} if args else {'execute': cmd}) + '\n'); f.flush()
    while True:
        r = json.loads(f.readline())
        if 'return' in r or 'error' in r:
            return r

ask('qmp_capabilities')
ask('cont')
t0 = time.time()
for i in range(count):
    ask('screendump', filename='%s/m-%03d.ppm' % (out, i))
    time.sleep(gap)
print('%d pictures in %.1f s' % (count, time.time() - t0))
s.close()
