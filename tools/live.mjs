// Talk to a running game that was started with -gre_live.
//   node tools/live.mjs "gre_live.state()"        runs Lua, prints the answer
//   node tools/live.mjs --file piece.lua           the same from a file
//   node tools/live.mjs --watch sdk/play/gamedata/scripts  reloads a script whenever its file is saved
import fs from 'fs'; import net from 'net'; import path from 'path'; import {fileURLToPath} from 'url';

export const running = () => fs.readdirSync('\\\\.\\pipe\\').filter(n => n.startsWith('clair-live-'));
export function connect(name = process.env.CLAIR_LIVE || running()[0]) {
	if (!name) throw Error('No running game with a live link');
	return new Promise((ready, fail) => {
		const socket = net.connect('\\\\.\\pipe\\' + name), waiting = [];
		let got = Buffer.alloc(0);
		socket.on('data', part => {
			got = Buffer.concat([got, part]);
			while (got.length >= 4 && got.length >= 4 + got.readUInt32LE(0)) {
				const end = 4 + got.readUInt32LE(0), text = got.toString('utf8', 4, end);
				got = got.subarray(end);
				const {done, stop} = waiting.shift();
				text[0] === '+' ? done(text.slice(1)) : stop(Error(text.slice(1)));
			}
		});
		const broken = error => { fail(error); for (const w of waiting.splice(0)) w.stop(error); };
		socket.on('error', broken);
		socket.on('close', () => broken(Error('The game closed the link')));
		socket.on('connect', () => ready({
			run: code => new Promise((done, stop) => {
				waiting.push({done, stop});
				const body = Buffer.from(code), size = Buffer.alloc(4);
				size.writeUInt32LE(body.length);
				socket.write(Buffer.concat([size, body]));
			}),
			close: () => socket.destroy(),
		}));
	});
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
	const [what, where, to] = process.argv.slice(2), game = await connect();
	if (what === '--watch') {
		const target = to || '.build/gre-one/gamedata/scripts', later = new Map();
		fs.watch(where, (_, file) => {
			if (!file?.endsWith('.script')) return;
			clearTimeout(later.get(file));
			later.set(file, setTimeout(async () => {
				fs.copyFileSync(path.join(where, file), path.join(target, file));
				console.log(file, await game.run(`gre_live.reload("${file.slice(0, -7)}")`).catch(e => e.message));
			}, 150));
		});
		console.log('Watching', where);
	} else {
		let failed = false;
		console.log(await game.run(what === '--file' ? fs.readFileSync(where, 'utf8') : what).catch(e => (failed = true, e.message)));
		game.close();
		process.exitCode = failed ? 1 : 0;
	}
}
