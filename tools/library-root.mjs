// The folder that tools/library-root.ps1 remembers
import fs from 'node:fs';
export const libraryRoot=given=>{
  const note=new URL('../.build/library-root.txt',import.meta.url);
  const root=given??process.env.CLAIR_LIBRARY??(fs.existsSync(note)?fs.readFileSync(note,'utf8').trim():'');
  if(!root)throw Error('Say where the asset library or GAMMA is');
  return root.replaceAll('\\','/');
};
