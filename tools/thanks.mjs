// Lists everyone whose work the pack uses, for the screen shown while the game starts.
// node tools/thanks.mjs [GAMMA folder]
import {libraryRoot} from './library-root.mjs';
import { readFileSync, writeFileSync } from 'node:fs';

const pack = libraryRoot(process.argv[2]);
const lines = readFileSync(`${pack}/Gamma/profiles/G.A.M.M.A/modlist.txt`, 'utf8').split(/\r?\n/);
// title | who | picture (a file in the game folder or a picture next to this list)
const main = [
  'S.T.A.L.K.E.R. | GSC Game World | stalker.ico',
  'X-Ray Engine | GSC Game World',
  'Anomaly | Anomaly Team | icon.ico',
  'G.A.M.M.A. | Grokitach and the G.A.M.M.A. team',
  'X-Ray Monolith | themrdemonized and contributors | stalker.ico',
  'IX-Ray | IX-Ray Team | ixray.ico',
  'Advanced X-Ray | AXR Team',
  'Call of Chernobyl | Team EPIC',
  'Screen Space Shaders | Ascii1457',
  'LuaJIT | Mike Pall',
  'Mod Organizer 2 | Mod Organizer 2 Team',
];
const people = new Map();
const add = (who, what) => {
  if (who === 'Grok') who = 'Grokitach';
  const key = who.toLowerCase();
  if (!people.has(key)) people.set(key, { who, mods: [] });
  people.get(key).mods.push(what);
};
const minor = /\b(fix|fixe[sd]|patch|compat|addon|update|tweaks?)\b/i;
for (const line of lines) {
  if (!line.startsWith('+') || line.endsWith('_separator')) continue;
  const name = line.slice(1).replace(/^\d+\s*-\s*/, '').trim();
  if (/^G\.?A\.?M\.?M\.?A/i.test(name)) continue; // one entry above speaks for the team
  const cut = name.lastIndexOf(' - ');
  let who, what;
  if (cut > 0) { what = name.slice(0, cut); who = name.slice(cut + 3).split(/\s*(?:&|,| and )\s*/); }
  else {
    const own = name.match(/^((?:.+?'s\s*(?:&|and)\s*)*.+?)'s\s+(.+)$/);
    if (!own) continue;
    who = own[1].split(/\s*(?:'s)?\s*(?:&|,| and )\s*/).map(x => x.replace(/'s$/, ''));
    what = own[2];
  }
  what = what.replace(/\s*\([^)]*\)/g, '').trim();
  for (const w of who) if (w && !/^(unknown|various)$/i.test(w)) add(w.trim(), what);
}
const rows = [...people.values()].sort((a, b) => b.mods.length - a.mods.length).map(({ who, mods }) => {
  const best = [...new Set(mods)].sort((a, b) => minor.test(a) - minor.test(b) || a.length - b.length);
  return `${who} | ${best.filter(x => x.length < 46)[0] ?? best[0]}`;
});
const ascii = s => s.normalize('NFD').replace(/[^\x20-\x7e]/g, '');
writeFileSync('sdk/world/configs/gamma_ray/thanks.txt', [...main.map(x => '* ' + x), ...rows].map(ascii).join('\r\n') + '\r\n');
console.log(`${main.length} engines and teams, ${rows.length} authors`);
