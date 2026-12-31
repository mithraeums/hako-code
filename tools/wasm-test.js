// The browser build, run. make wasm-check compiles hako.c for a page and runs it here against a
// page made of a few functions: files in a map, replies from a table, a clock the test sets.
// What a page's own chats lacked for want of a folder listing: skills, past sessions, clearing
// them (12-26).
//
//   node tools/wasm-test.js hako.wasm
'use strict';
const code = new WebAssembly.Module(require('fs').readFileSync(process.argv[2]));
const files = new Map(), dirs = new Set(['/workspace']), asked = [];
let now = 1800000000, fails = 0;
const enc = new TextEncoder(), dec = new TextDecoder();
const check = (ok, what) => { console.log((ok ? '  ok   ' : '  FAIL ') + what); if (!ok) fails++; };

/* one turn of a page: a hako started anew, its lines in, what it said out */
function run(...lines) {
	let mem, out = '', at = 0, stopped = 0;
	const script = enc.encode(lines.map((l) => JSON.stringify(typeof l === 'string' ? { type: l[0] === ':' ? 'slash' : 'prompt', cmd: l, text: l } : l) + '\n').join(''));
	const u8 = () => new Uint8Array(mem.buffer), dv = () => new DataView(mem.buffer);
	const str = (p) => { const b = u8(); let e = p; while (b[e]) e++; return dec.decode(b.subarray(p, e)); };
	const give = (s) => { const b = typeof s === 'string' ? enc.encode(s) : s, p = app.exports.malloc(b.length + 1); u8().set(b, p); u8()[p + b.length] = 0; return p; };
	const path = (p) => '/' + str(p).split('/').filter((s) => s && s !== '.').join('/');
	const isDir = (p) => dirs.has(p) || [...files.keys()].some((f) => f.startsWith(p + '/'));
	const words = (list) => [
		(n, size) => { dv().setUint32(n, list.length, true); dv().setUint32(size, list.reduce((k, w) => k + w.length + 1, 0), true); return 0; },
		(ptrs, buf) => { list.forEach((w, i) => { dv().setUint32(ptrs + i * 4, buf, true); u8().set(enc.encode(w + '\0'), buf); buf += w.length + 1; }); return 0; }];
	const [argc, argv] = words(['hako', '--pipe', '--dir', '/workspace']), [envc, envv] = words(['HOME=/hako']);
	const iov = (p, n, each) => { let sum = 0; for (let i = 0; i < n; i++) sum += each(dv().getUint32(p + i * 8, true), dv().getUint32(p + i * 8 + 4, true)); return sum; };
	const wasi = {
		args_sizes_get: argc, args_get: argv, environ_sizes_get: envc, environ_get: envv,
		fd_write: (fd, p, n, done) => { dv().setUint32(done, iov(p, n, (a, l) => { if (fd === 1) out += dec.decode(u8().slice(a, a + l)); return l; }), true); return 0; },
		fd_read: (fd, p, n, done) => { dv().setUint32(done, iov(p, n, (a, l) => { const b = script.subarray(at, at + l); u8().set(b, a); at += b.length; return b.length; }), true); return 0; },
		fd_fdstat_get: (fd, p) => { u8().fill(0, p, p + 24); dv().setUint8(p, 4); return 0; },
		clock_time_get: (id, prec, p) => { dv().setBigUint64(p, BigInt(now) * 1000000000n, true); return 0; },
		random_get: (p, n) => { require('crypto').randomFillSync(u8().subarray(p, p + n)); return 0; },
		fd_prestat_get: () => 52,      /* no files here but the page's: one asked of the C library ends hako, exit 71 */
		fd_close: () => 0, sched_yield: () => 0, poll_oneoff: () => 0, fd_seek: () => 0,
		proc_exit: (n) => { if (n) out += '\n' + JSON.stringify({ type: 'system', text: 'exit ' + n }); throw app; },
	};
	const env = {
		/* a reply is its text; { text, stopped } is one the user stopped, as far as it had come */
		hkjs_http_fetch: (m, url, h, body, stream, limit) => {
			asked.push({ url: str(url), body: str(body), limit });
			const r = reply(str(url), str(body));
			stopped = r.stopped ? 1 : 0;
			return give(r.text ?? r);
		},
		hkjs_http_stopped: () => stopped,
		hkjs_http_headers: () => give(''),
		hkjs_fs_read: (p, to, len) => {
			const f = files.get(path(p));
			if (f === undefined) return -1;
			const a = give(f);
			dv().setUint32(to, a, true); dv().setUint32(len, f.length, true);
			return 0;
		},
		hkjs_fs_write: (p, a, n, append) => {
			const k = path(p), b = u8().slice(a, a + n);
			files.set(k, append && files.has(k) ? Buffer.concat([files.get(k), b]) : b);
			return 0;
		},
		hkjs_fs_stat: (p, size, mtime, dir) => {      /* no times: a browser's own files have none */
			const k = path(p), f = files.get(k);
			if (!f && !isDir(k)) return 0;
			if (size) dv().setUint32(size, f ? f.length : 0, true);
			if (mtime) dv().setUint32(mtime, 0, true);
			if (dir) dv().setUint32(dir, f ? 0 : 1, true);
			return 1;
		},
		hkjs_fs_mkdirp: (p) => { dirs.add(path(p)); return 0; },
		hkjs_fs_remove: (p) => (files.delete(path(p)) || dirs.delete(path(p)) ? 0 : -44),
		hkjs_fs_move: (a, b) => { const k = path(a), f = files.get(k); if (!f) return -44; files.delete(k); files.set(path(b), f); return 0; },
		hkjs_fs_list: (p) => {
			const k = path(p) === '/' ? '/' : path(p) + '/';
			const names = [...files.keys(), ...[...dirs].map((d) => d + '/')].filter((f) => f.startsWith(k) && f !== k)
				.map((f) => f.slice(k.length)).map((f) => (f.includes('/') ? f.slice(0, f.indexOf('/') + 1) : f));
			return give([...new Set(names)].sort().map((n) => n + '\n').join(''));
		},
	};
	const rest = new Proxy(wasi, { get: (t, k) => t[k] || (() => 52) });
	const app = new WebAssembly.Instance(code, { wasi_snapshot_preview1: rest, env });
	mem = app.exports.memory;
	try { app.exports._start(); } catch (e) { if (e !== app) throw e; }
	const ev = out.split('\n').filter((l) => l[0] === '{').map((l) => JSON.parse(l));
	return ev.filter((e) => e.type === 'message' || e.type === 'system').map((e) => e.text || '').join('\n');
}
let reply = () => JSON.stringify({ content: [{ type: 'text', text: 'noted' }], usage: { input_tokens: 9, output_tokens: 1 } });
const chats = () => [...files.keys()].filter((f) => f.endsWith('.jsonl'));

files.set('/hako/.hakorc', enc.encode('ai_provider=anthropic\nai_model=claude-sonnet-5-6\nai_api_key=FAKE-key\n'));
files.set('/hako/.hako/skills/brief/SKILL.md', enc.encode('---\nname: brief\ndescription: Says it short, the zebra way.\n---\nSay it short.\n'));
files.set('/workspace/.hako/skills/letters.md', enc.encode('Write letters as the giraffe does.\n'));

let said = run('the first chat', ':skills');
const sent = asked.map((a) => a.body).find((b) => b.includes('the first chat')) || '';
check(said.includes('noted'), 'a page asks and is answered');
check(sent.includes('zebra') && sent.includes('giraffe'), 'the skills of its own and of the folder reach the model');
check(/\/brief .*zebra/.test(said) && said.includes('/letters'), ':skills names both');

now += 7200;
said = run(':session new', 'the "second"\nchat', ':sessions');
const rows = said.split('\n').filter((l) => /^[* ][0-9a-f]{8,}/.test(l));
check(chats().length === 2 && rows.length === 2, 'both chats are listed (' + rows.length + ' of ' + chats().length + ')');
check(/^\*\w+ +0m \d+t +the "second" chat/.test(rows[0] || '') && /^ \w+ +2h \d+t +the first chat/.test(rows[1] || ''), 'the newest first, how old each is, and its first words as they were typed (' + rows.join(' | ') + ')');

const id = ((rows[1] || '').match(/\w+/) || ['none'])[0];
said = run(':resume ' + id, ':sessions');
check(said.split('\n').some((l) => l.startsWith('*' + id)), 'one of them opened is the one marked');
const had = chats();
said = run(':sessions clear', ':sessions');
check(!had.some((f) => files.has(f)) && said.includes('no sessions yet'), ':sessions clear clears them (' + had.filter((f) => files.has(f)).length + ' of ' + had.length + ' left)');

/* a chat longer than hako reads goes on from its end: a page got its start (12-26) */
run('the oldest line', 'one in the middle ' + 'x'.repeat(20000), 'the newest line');
const log = chats()[0], lines = dec.decode(files.get(log)).split('\n'), mid = lines.findIndex((l) => l.includes('one in the middle'));
files.set(log, enc.encode([...lines.slice(0, mid), ...Array(450).fill(lines[mid]), ...lines.slice(mid)].join('\n')));
const usual = reply;
asked.length = 0; reply = (url, body) => (body ? { text: '', stopped: true } : '{}');
run('never mind');
check(asked.length === 1, 'stopped while a long chat is summed up, the message itself is not sent as well (' + asked.length + ' asked)');
reply = usual;
asked.length = 0;
run('and now');
const went = asked.map((a) => a.body).find((b) => b.includes('and now')) || '';
check(files.get(log).length > 8 << 20 && went.includes('the newest line'), 'a very long chat goes on from its end (' + (went.length >> 10) + ' KB sent)');
check(asked.length === 2 && asked[0].body.includes('Stop the work here'), 'and is summed up by the model before the next message is answered (' + asked.length + ' asked)');

/* a repository of skills, as GitHub lists one */
const api = 'https://api.github.com/repos/some/repo/contents/', raw = 'https://raw.example/';
const hub = {
	[api + 'skills']: [{ name: 'poem', path: 'skills/poem', type: 'dir', download_url: null }, { name: 'notes.md', type: 'file', download_url: raw + 'n' }],
	[api + 'skills/poem']: [{ name: 'SKILL.md', type: 'file', download_url: raw + 'poem' }],
	[raw + 'poem']: '---\nname: poem\ndescription: Verses about the heron.\n---\nWrite verses.\n',
};
/* it spreads its JSON out for a browser */
reply = (url) => (typeof hub[url] === 'string' ? hub[url] : JSON.stringify(hub[url] || { message: 'Not Found', status: '404' }, null, 2));
said = run(':skill install some/repo', ':skills');
check(files.has('/hako/.hako/skills/poem/SKILL.md') && /\/poem .*heron/.test(said), 'a skill installed from a repository is there (' + said.split('\n')[0] + ')');
said = run(':skill uninstall poem', ':skills');
check(!files.has('/hako/.hako/skills/poem/SKILL.md') && /uninstalled: poem/.test(said) && !/\/poem /.test(said), 'and gone when it is taken out (' + said.split('\n')[0] + ')');
said = run(':skill install some/repo/gone');
check(said.includes('no such repo or path'), 'a folder that is not there is told as that (' + said.split('\n')[0] + ')');
reply = () => JSON.stringify({ message: 'API rate limit exceeded for 192.0.2.1. (more words)', documentation_url: 'https://docs.example' }, null, 2);
said = run(':skill install some/repo');
check(said.includes('sixty requests an hour') && !said.includes('SKILL.md'), 'and GitHub turning hako down is not a repository without skills (' + said.split('\n')[0] + ')');

/* a reply the user stops (12-28): the page hands over what had come and says it was stopped */
const sse = (...ev) => ev.map((e) => 'data: ' + JSON.stringify(e) + '\n\n').join('');
const words = (t) => [{ type: 'content_block_start', index: 0, content_block: { type: 'text', text: '' } }, { type: 'content_block_delta', index: 0, delta: { type: 'text_delta', text: t } }];
const start = { type: 'message_start', message: { usage: { input_tokens: 9, output_tokens: 1 } } };
const turn = (text, next, stopped = true) => { let n = 0; asked.length = 0; reply = (url, body) => (!body ? '{}' : n++ ? next : { text, stopped }); };
const noted = sse(start, ...words('noted'), { type: 'content_block_stop', index: 0 }, { type: 'message_delta', delta: { stop_reason: 'end_turn' }, usage: { output_tokens: 2 } }, { type: 'message_stop' });

turn(sse(start, ...words('Half of the poem')), noted);
said = run(':clear', 'a poem please');          /* the long chat above would be summed up first */
check(asked.length === 1, 'a stopped reply is not asked for again (' + asked.length + ' asked)');
check(said.includes('Half of the poem') && !/Error|ended early|network/.test(said), 'what had come of it stays, and nothing blames the network (' + said.replace(/\n/g, ' | ') + ')');
reply = () => noted;
said = run('go on');
check(said.includes('noted') && asked[asked.length - 1].body.includes('Half of the poem'), 'the next message is answered, and the model sees its own half');

turn('', noted);
said = run('another one');
check(asked.length === 1 && /interrupted/.test(said) && !/Error|network|key/.test(said), 'stopped before its first word it says so, no more (' + said.replace(/\n/g, ' | ') + ')');

/* a tool call it had written to the end: run when nobody stops it, not run when somebody does */
const half = () => { const f = files.get('/workspace/half.txt'); files.delete('/workspace/half.txt'); return f ? dec.decode(f) : ''; };
const go = [':trust', ':auto on', 'write the file'];
const call = sse(start, ...words('I write it now.'), { type: 'content_block_stop', index: 0 },
	{ type: 'content_block_start', index: 1, content_block: { type: 'tool_use', id: 'toolu_1', name: 'write_file', input: {} } },
	{ type: 'content_block_delta', index: 1, delta: { type: 'input_json_delta', partial_json: '{"path":"half.txt","content":"half"}' } },
	{ type: 'content_block_stop', index: 1 }, { type: 'message_delta', delta: { stop_reason: 'tool_use' }, usage: { output_tokens: 9 } }, { type: 'message_stop' });
turn(call, noted, false);
run(...go);
const wrote = half();
turn(call, noted);
said = run(...go);
check(wrote === 'half' && !half() && asked.length === 1, 'a tool call it had written is run when nobody stops it (' + (wrote || 'no file') + '), and not after a stop (' + asked.length + ' asked)');

/* the engine a host holds, as the app does: one R frame, short where it stopped */
const rc = files.get('/hako/.hakorc');
files.set('/hako/.hakorc', enc.encode('ai_provider=mithraeum\nai_model=hako-sho\n'));
const local = 'The engine got this far.\n<tool_call>\n{"name": "write_file", "arguments": {"path": "half.txt", "content": "half"}}\n</tool_call>';
turn('R ' + local.length + '\n' + local, 'R 5\nnoted', false);
run(':provider mithraeum', ...go);
const wrote2 = half();
turn('R 900\n' + local, 'R 5\nnoted');
said = run(...go);
const engine = asked.filter((a) => a.url.startsWith('hakm://serve/'));
check(engine.length === 1 && said.includes('The engine got this far') && !/Error/.test(said), 'a stopped model on the device keeps its words too (' + engine.length + ' asked)');
check(wrote2 === 'half' && !half(), 'and its tool call is not run either (' + (wrote2 || 'no file') + ' when nobody stops it)');
files.set('/hako/.hakorc', rc);

/* how long a call may take is the page's to keep: a reply as long as it wants, a look at a list not */
asked.length = 0;
reply = (url) => (url.startsWith('https://api.github.com') ? JSON.stringify({ message: 'Not Found', status: '404' }) : noted);
run(':skill install some/repo');
const look = asked.find((a) => a.url.startsWith('https://api.github.com'));
check(look && look.limit > 0 && look.limit <= 30, 'a call with a limit hands it to the page (' + (look && look.limit) + ' s)');

console.log(fails ? 'wasm-check: FAIL' : 'wasm-check: hako runs in a page');
process.exit(fails ? 1 : 0);
