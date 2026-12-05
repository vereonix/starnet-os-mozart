// A stand-in station for Starnet OS, for the public repo (5 Dec 2026). Node core only.
//
// Starnet OS is a small screen for a bigger system (the "station"): it asks the station for a few plain
// lines of text and draws them. The real station is private, so the sandbox and the kernel tests use this
// instead. It speaks the same lines, with made-up figures from fixture-state.json. Every line is ASCII,
// one thing a line, fields split by tabs. The whole protocol is in AGENTS.md, "The station protocol".
//
//   GET  /api/handset/face          the home: the time, the assistant, computers, jobs, widgets, alerts
//   GET  /api/handset/page?id=<id>  one full page: a widget's, a wing's (wing:<id>) or a crew member's (crew:<id>)
//   GET  /api/handset/odin          the chat with the station's assistant, its last turns
//   POST /api/handset/odin {text}   a message to the assistant; answers as GET
//
// sandbox.mjs and kernel/kbuild.mjs import these four functions; the names are the ones the private
// station's own code uses, so the two can be swapped.

const ascii = s => String(s ?? '').normalize('NFKD').replace(/[^\x20-\x7e\n]/g, '');
const one = (s, n) => ascii(s).replace(/\s+/g, ' ').trim().slice(0, n);
const esc = s => ascii(s).trim().replace(/\\/g, '\\\\').replace(/\n/g, '\\n');

// The local time as one number of seconds, so the phone needs no time zones.
const localSecs = now => Math.floor(now / 1000) - new Date(now).getTimezoneOffset() * 60;
const hhmm = at => { const d = new Date(at); return ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'][d.getDay()] + ' ' + String(d.getHours()).padStart(2, '0') + ':' + String(d.getMinutes()).padStart(2, '0'); };

// The home screen's lines.
//   starnet 1 | time <secs> | odin working|idle | awake <words> | working <words>
//   node <status> <label>          job <state> <title> <who>
//   w, need, wing, crew            the widgets (from widgetLines)
//   alerts <n>                     alert <id> <when> <text>
export function faceText({ now = Date.now(), odin, nodes, jobs, alerts = [], widgets = [] }) {
  const up = nodes.filter(n => n.status === 'online').length, run = jobs.filter(j => j.state === 'running').length, wait = jobs.filter(j => j.state === 'queued').length;
  const out = ['starnet\t1', 'time\t' + localSecs(now), 'odin\t' + (odin ? 'working' : 'idle'), 'awake\t' + up + ' of ' + nodes.length + ' awake',
    'working\t' + (run ? run + ' running' : 'None running') + (wait ? ', ' + wait + ' waiting' : '')];
  for (const n of nodes.slice(0, 12)) out.push('node\t' + one(n.status, 12) + '\t' + one(n.label, 24));
  for (const j of jobs.slice(0, 20)) out.push('job\t' + one(j.state, 12) + '\t' + one(j.title, 110) + '\t' + one(j.agent_id, 14));
  out.push(...widgets);
  out.push('alerts\t' + alerts.length);
  for (const a of alerts.slice(0, 6)) out.push('alert\t' + a.id + '\t' + hhmm(a.at) + '\t' + one(a.text, 400));
  return out.join('\n') + '\n';
}

// The chat: state working|waiting|failed|idle, then "me" and "odin" turns, a newline inside one written as \n.
export function odinText({ turns, msgs }) {
  const st = msgs.some(m => m.state === 'working') ? 'working' : msgs.some(m => m.state === 'waiting') ? 'waiting' : msgs.some(m => m.state === 'failed') ? 'failed' : 'idle';
  const said = turns.map(t => (t.who === 'npc' ? 'odin\t' : 'me\t') + esc(String(t.text).slice(0, 2500)));
  const last = turns[turns.length - 1];
  for (const m of msgs) if (!(m.state === 'working' && last && last.who !== 'npc' && last.text === m.text)) said.push('me\t' + esc(String(m.text).slice(0, 2500)));
  let keep = said.slice(-14); while (keep.join('\n').length > 16000) keep = keep.slice(1);
  return ['state\t' + st, ...keep].join('\n') + '\n';
}

// The widget lines, as they are in the fixture:
//   w     id, size (W wide or H half), tone (ok, warn, bad), title, big words, small words
//   need  id of the page it opens, what, detail
//   wing  id, name, its one figure
//   crew  id, name, wing, job
export function widgetLines(fix) {
  return (fix.lines || []).map(l => l.map((f, i) => (i ? one(f, 120) : f)).join('\t'));
}

// A full page: title; h heading; k label, value; t words; bar label, 0 to 100, words;
// g label, numbers 0 to 100 joined by commas (a graph); l path, name, summary, status (a row to tap).
export function pageText(id, fix) {
  const page = (fix.pages || {})[id];
  if (page) return page.map(l => l.join('\t')).join('\n') + '\n';
  const m = /^(wing|crew):([\w-]{1,40})$/.exec(String(id || ''));
  if (!m) return null;
  const line = (fix.lines || []).find(l => l[0] === m[1] && l[1] === m[2]);
  if (!line) return null;
  if (m[1] === 'wing') return ['title\t' + one(line[2], 20), 't\tA made-up wing of the stand-in station. On a real station this lists its rooms and its crew.', 'h\tITS ONE FIGURE', 'k\tNOW\t' + one(line[3], 60)].join('\n') + '\n';
  return ['title\t' + one(line[2], 20), 'k\tJOB\t' + one(line[4], 60), 'k\tWING\t' + one(line[3], 30), 'k\tNOW\tidle', 'h\tLATELY', 'k\tdone\tA made-up job that finished'].join('\n') + '\n';
}
