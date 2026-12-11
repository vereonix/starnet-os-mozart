// Starnet OS built on a PC (1 Dec 2026): os.c to one static ARM program with Zig, then packed
// with the sandbox kernel's drivers into a boot image. Node core only.
//   node sandbox/build.mjs      exit 0 built, 1 not. Tools in C:\StarnetOS-tools
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

export const TOOLS = process.env.STARNET_OS_TOOLS || 'C:/StarnetOS-tools';
export const OUT = path.join(TOOLS, 'out');
const here = path.dirname(fileURLToPath(import.meta.url));
const WANT = ['virtio_mmio', 'virtio-gpu', 'virtio_input', 'evdev', 'virtio_net', 'virtio_snd'];
const WANT_WIFI = [...WANT, 'virtio_blk', 'af_packet', 'ccm', 'ctr', 'cmac', 'gcm', 'mac80211_hwsim', 'leds-gpio', 'ledtrig-timer', 'uinput', 'virtio_console'];      // virtio_console: the cable's line in (5 Dec); the plain kernel has it built in

// The drivers in the order they must go in: what each one needs before it.
function modules(kernel, want) {
  const KMOD = path.join(TOOLS, kernel, 'lib/modules');
  const ver = path.join(KMOD, fs.readdirSync(KMOD)[0]);
  const dep = new Map(fs.readFileSync(path.join(ver, 'modules.dep'), 'utf8').split('\n').filter(Boolean).map(l => { const [a, b = ''] = l.split(':'); return [a, b.trim().split(/\s+/).filter(Boolean)]; }));
  const order = [];
  const take = f => { if (order.includes(f)) return; for (const d of [...dep.get(f)].reverse()) take(d); order.push(f); };
  for (const w of want) { const f = [...dep.keys()].find(k => k.endsWith('/' + w + '.ko.gz')); if (!f) throw new Error('no driver ' + w); take(f); }
  return order.map(f => ({ name: path.basename(f, '.gz'), data: zlib.gunzipSync(fs.readFileSync(path.join(ver, f))) }));
}
// The boot image, a "newc" cpio: each file a header of hex numbers, its name, its bytes.
function cpio(files) {
  const parts = []; let ino = 1;
  const pad = b => Buffer.concat([b, Buffer.alloc((4 - b.length % 4) % 4)]);
  for (const f of [...files, { name: 'TRAILER!!!', mode: 0, data: Buffer.alloc(0) }]) {
    const h = n => (n >>> 0).toString(16).padStart(8, '0'), data = f.data || Buffer.alloc(0), nm = Buffer.from(f.name + '\0');
    const head = '070701' + [ino++, f.mode, 0, 0, 1, 0, data.length, 0, 0, f.major || 0, f.minor || 0, nm.length, 0].map(h).join('');
    parts.push(pad(Buffer.concat([Buffer.from(head), nm])), pad(data));
  }
  return Buffer.concat(parts);
}
const AP = [['Starnet Test', 6, 'wpa=2\nwpa_key_mgmt=WPA-PSK\nrsn_pairwise=CCMP\nwpa_passphrase=starnet123\nwpa_group_rekey=15'], ['Open Cafe', 1, ''], ['New Router', 11, 'wpa=2\nwpa_key_mgmt=SAE\nrsn_pairwise=CCMP\nieee80211w=2\nsae_password=notthisphone']];
export function build() {
  fs.mkdirSync(OUT, { recursive: true });
  const zigDir = fs.readdirSync(path.join(TOOLS, 'zig'))[0], init = path.join(OUT, 'init');
  // when this build was made, this PC's time (8 Dec, the version on the lock screen: os.c versionLook): compiled into Starnet
  // OS as a bare number, YYYYMMDDHHMM (the compiler refuses __DATE__, and a number needs no quotes through Windows)
  const d = new Date(), p2 = x => String(x).padStart(2, '0'), ymd = d.getFullYear() + p2(d.getMonth() + 1) + p2(d.getDate()), hm = p2(d.getHours()) + p2(d.getMinutes());
  const compile = (out, ...src) => {
  const r = spawnSync(path.join(TOOLS, 'zig', zigDir, 'zig.exe'), ['cc', '-target', 'arm-linux-musleabihf', '-mcpu=cortex_a8', '-Os', '-static', '-s', '-Wall', '-Wextra', '-Wno-missing-field-initializers',
    '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections', ...(out === init ? ['-DSOS_BUILT=' + ymd + hm] : []), ...src.map(f => path.join(here, f)), '-o', out],
    { encoding: 'utf8', env: { ...process.env, ZIG_GLOBAL_CACHE_DIR: path.join(TOOLS, 'zig-cache'), ZIG_LOCAL_CACHE_DIR: path.join(TOOLS, 'zig-cache') } });
  if (r.error) throw r.error;
  if (r.stderr) console.log(r.stderr.trim());
  if (r.status) throw new Error('the compiler said no');
  };
  compile(init, '../os/os.c', '../os/wifi.c', '../os/sound.c', '../os/light.c', '../os/cable.c', '../os/backlight.c', '../os/codec.c'); compile(path.join(OUT, 'air'), 'air.c');
  const mods = modules('alpine-kernel', WANT), dir = (name) => ({ name, mode: 0o40755 });
  // the cable over WiFi's key (6 Dec, os/cable.c): a test key of the sandbox's own, made once, never the phone's
  // (kbuild\secret\cable.key); phone.mjs --key names it for a test
  const testKey = path.join(OUT, 'cable-test.key'); if (!fs.existsSync(testKey)) fs.writeFileSync(testKey, crypto.randomBytes(32).toString('hex') + '\n');
  const keyFiles = [dir('etc'), dir('etc/starnet'), { name: 'etc/starnet/cable-key', mode: 0o100600, data: fs.readFileSync(testKey) },
    // the version on the lock screen (8 Dec): the phone's images get a number from kbuild.mjs; the sandbox's say SANDBOX, and when
    { name: 'etc/starnet/release', mode: 0o100644, data: Buffer.from('SANDBOX\n' + ymd.slice(0, 4) + '-' + ymd.slice(4, 6) + '-' + ymd.slice(6) + ' ' + hm.slice(0, 2) + ':' + hm.slice(2) + '\n') }];
  const image = cpio([dir('dev'), dir('proc'), dir('sys'), dir('mods'), ...keyFiles, { name: 'dev/console', mode: 0o20600, major: 5, minor: 1 },
    { name: 'init', mode: 0o100755, data: fs.readFileSync(init) }, { name: 'mods/list', mode: 0o100644, data: Buffer.from(mods.map(m => m.name).join('\n') + '\n') },
    ...mods.map(m => ({ name: 'mods/' + m.name, mode: 0o100644, data: m.data }))]);
  fs.writeFileSync(path.join(OUT, 'initrd.gz'), zlib.gzipSync(image, { level: 9 }));
  // the WiFi sandbox: another kernel, the pretend air, and a real access point with its libraries
  const wm = modules('alpine-lts', WANT_WIFI), ap = f => fs.readFileSync(path.join(TOOLS, 'alpine-ap', f)), file = (name, data, mode = 0o100755) => ({ name, mode, data: Buffer.from(data) });
  const wifi = cpio([...['dev', 'proc', 'sys', 'mods', 'sandbox', 'lib', 'usr', 'usr/lib', 'usr/sbin'].map(dir), ...keyFiles, { name: 'dev/console', mode: 0o20600, major: 5, minor: 1 }, file('init', fs.readFileSync(init)), file('sandbox/air', fs.readFileSync(path.join(OUT, 'air'))),
    file('sandbox/list', wm.map(m => m.name + (m.name === 'mac80211_hwsim.ko' ? ' radios=4' : '')).join('\n') + '\n'), ...wm.map(m => file('mods/' + m.name, m.data)),
    file('lib/ld-musl-armhf.so.1', ap('lib/ld-musl-armhf.so.1')), file('usr/sbin/hostapd', ap('usr/sbin/hostapd')), file('usr/lib/libcrypto.so.3', ap('usr/lib/libcrypto.so.3')), file('usr/lib/libssl.so.3', ap('usr/lib/libssl.so.3')),
    file('lib/libc.musl-armv7.so.1', ap('lib/ld-musl-armhf.so.1')), file('usr/lib/libnl-3.so.200', ap('usr/lib/libnl-3.so.200.26.0')), file('usr/lib/libnl-genl-3.so.200', ap('usr/lib/libnl-genl-3.so.200.26.0')),
    ...AP.map(([ssid, ch, sec], i) => file('sandbox/ap' + (i + 1) + '.conf', 'interface=wlan' + (i + 1) + '\ndriver=nl80211\nssid=' + ssid + '\nhw_mode=g\nchannel=' + ch + '\n' + sec + '\n', 0o100600))]);
  fs.writeFileSync(path.join(OUT, 'initrd-wifi.gz'), zlib.gzipSync(wifi, { level: 6 }));
  return { init: fs.statSync(init).size, initrd: fs.statSync(path.join(OUT, 'initrd.gz')).size, mods: mods.length };
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  try { const b = build(); console.log('built: the OS ' + Math.round(b.init / 1024) + ' KB, boot image ' + Math.round(b.initrd / 1024) + ' KB (' + b.mods + ' sandbox drivers in it)'); }
  catch (e) { console.error('NOT BUILT: ' + e.message); process.exit(1); }
}
