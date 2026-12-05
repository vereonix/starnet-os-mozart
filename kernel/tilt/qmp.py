# Talks to a QEMU over its QMP socket for the tilt test (3 Dec 2026), as vm/qmp.py does, with negative numbers:
#   python3 -I qmp.py <socket> screendump <file.ppm> | key <qcode> | tilt <x> <y> <z> | quit
# tilt sets the emulated MicroP's G-sensor (tilt/qemu-hd2-gsensor.patch), in steps of 1/256 g.
import json, socket, sys, time

def talk(path, cmds):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    for _ in range(100):
        try:
            s.connect(path); break
        except OSError:
            time.sleep(0.1)
    f = s.makefile('rw')
    json.loads(f.readline())
    out = []
    for c in [{'execute': 'qmp_capabilities'}] + cmds:
        f.write(json.dumps(c) + '\n'); f.flush()
        while True:
            r = json.loads(f.readline())
            if 'return' in r or 'error' in r:
                out.append(r); break
    s.close()
    return out[1:]

if __name__ == '__main__':
    sock, what = sys.argv[1], sys.argv[2]
    if what == 'screendump':
        cmds = [{'execute': 'screendump', 'arguments': {'filename': sys.argv[3]}}]
    elif what == 'key':
        cmds = [{'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': sys.argv[3]}], 'hold-time': 200}}]
    elif what == 'tilt':
        cmds = [{'execute': 'qom-set', 'arguments': {'path': '/machine', 'property': 'gsensor-' + a, 'value': int(v)}} for a, v in zip('xyz', sys.argv[3:6])]
    elif what == 'quit':
        cmds = [{'execute': 'quit'}]
    else:
        sys.exit('what?')
    for r in talk(sock, cmds):
        if 'error' in r:
            sys.exit(json.dumps(r['error']))
