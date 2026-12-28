// Tools for the running Gamma Ray Editor. sdk/ix/GammaBridge.h answers one
// JSON line per request on a local named pipe.
import {connect} from 'node:net';
import {spawn} from 'node:child_process';
import {join, resolve} from 'node:path';
import {mkdtemp, readFile, readdir, rm, stat} from 'node:fs/promises';
import {existsSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {z} from 'zod';

const pipe = '\\\\.\\pipe\\'+(process.env.GRE_BRIDGE || 'GammaRayEditor');
let last = Promise.resolve(), serial = 0;
function send(op, args, timeout) {
  return new Promise((resolve, reject) => {
    const socket = connect(pipe), id = ++serial;
    let data = '';
    const done = (action, value) => {clearTimeout(timer); socket.destroy(); action(value);};
    const timer = setTimeout(() => done(reject, Error('The editor did not answer. It may be loading or showing a dialog')), timeout);
    socket.setEncoding('utf8');
    socket.on('connect', () => socket.write(JSON.stringify({id, op, args})+'\n'));
    socket.on('error', e => done(reject, Error(e.code==='ENOENT' ? 'The editor is not running. Call editor_start' : e.message)));
    socket.on('close', () => done(reject, Error('The editor closed the connection')));
    socket.on('data', chunk => {
      data += chunk;
      const end = data.indexOf('\n');
      if (end<0) return;
      const answer = JSON.parse(data.slice(0,end));
      const log = answer.log?.length ? '\nEditor log:\n'+answer.log.join('\n') : '';
      if (answer.error) done(reject, Error(answer.error+log));
      else done(resolve, answer.log?.length && answer.result ? {...answer.result, log:answer.log} : answer.result);
    });
  });
}
// The pipe serves one client. Keep parallel calls in order.
export function request(op, args={}, timeout=130000) {
  const next = last.then(() => send(op,args,timeout));
  last = next.catch(() => {});
  return next;
}

// The first error block of the newest editor log written after this start.
async function crash(folder, since) {
  try {
    const logs = join(folder,'logs');
    let newest;
    for (const name of await readdir(logs)) {
      const time = (await stat(join(logs,name))).mtimeMs;
      if (name.endsWith('.log') && time>=since && (!newest || time>newest.time)) newest = {name,time};
    }
    if (!newest) return '';
    const text = await readFile(join(logs,newest.name),'latin1');
    const at = text.search(/FATAL ERROR|stack trace:|Unhandled exception/i);
    return at<0 ? '' : text.slice(Math.max(0,at-600),at+2400);
  } catch {return '';}
}

export function registerEditor(server, root) {
  const vector = z.array(z.number()).length(3);
  const id = z.string().length(36);
  const page = {offset:z.number().int().min(0).optional(), limit:z.number().int().min(1).max(200).optional()};
  const kind = z.enum(['scene_object','spawn','group']);
  function tool(name, description, inputSchema, run, hints={}) {
    server.registerTool(name, {description, inputSchema, annotations:{
      readOnlyHint:false, destructiveHint:false, openWorldHint:false, ...hints
    }}, async args => {
      try {
        const result = await run(args);
        return result?.content ? result : {content:[{type:'text',text:JSON.stringify(result)}]};
      } catch (err) {
        return {isError:true, content:[{type:'text',text:String(err.message).slice(0,4000)}]};
      }
    });
  }
  const read = {readOnlyHint:true};
  tool('editor_start','Start the Gamma Ray Editor with the project start level, or return the state of the one already running.',{
    project:z.string().min(1).max(250).optional().describe('Project folder. Default: .build/gre-gamma, for an installed editor projects/Zone')
  }, async ({project}) => {
    try {return await request('status',{},10000);} catch (e) {if (!/not running/.test(e.message)) throw e;}
    const args = ['-NoProfile','-ExecutionPolicy','Bypass','-File',join(root,'tools/editor-project.ps1'),'-Open'];
    // An installed editor keeps projects beside itself
    const own = existsSync(join(root,'../world/gamedata')) ? '../projects/Zone' : '.build/gre-gamma', folder = resolve(root,project ?? own);
    args.push('-Project',folder);
    if (!project && own.startsWith('..')) args.push('-World');
    let output = '', code = null;
    const shell = spawn('powershell.exe',args,{cwd:root,windowsHide:true,stdio:['ignore','pipe','pipe']});
    for (const stream of [shell.stdout,shell.stderr]) stream.on('data', d => {output=(output+d).slice(-3000);});
    shell.on('error', e => {code=-1; output=e.message;});
    shell.on('exit', value => {code=value;});
    const begun = Date.now();
    const end = begun+120000;
    while (Date.now()<end) {
      await new Promise(r => setTimeout(r,1000));
      if (code) throw Error('Editor launch failed: '+output);
      const report = await crash(folder,begun);
      const pid = Number(output.match(/GRE process (\d+)/)?.[1]);
      let alive = true;
      if (pid) try {process.kill(pid,0);} catch {alive = false;}
      if (report || !alive) {
        // A crashed editor may still hold the project open.
        if (pid && alive) try {process.kill(pid);} catch {}
        throw Error('The editor crashed while loading:\n'+(report || 'No error in the log'));
      }
      try {
        const state = await request('status',{},60000);
        if (state.level) return state;
      } catch (e) {if (!/not running|closed/.test(e.message)) throw e;}
    }
    throw Error('The editor did not open the level in two minutes');
  });
  tool('editor_status','State of the running editor: level, unsaved changes, object counts, open documents, camera, build and play state, scene revision.',{},
    () => request('status'), read);
  tool('editor_find','Find placed objects by name or reference, by type, by selection or near a point. Near results are sorted by distance.',{
    text:z.string().max(200).optional(), type:z.string().max(40).optional().describe('scene_object, spawn, group, light, glow, shape, sound_src, sound_env, way, sector, portal, ps, fog_volume'),
    selected:z.boolean().optional(), near:vector.optional(), radius:z.number().positive().optional().describe('Metres, default 50'), ...page
  }, args => request('find',args), read);
  tool('editor_inspect','Read one placed object: transform in metres and degrees, bounding box, and every inspector property.',{id},
    args => request('inspect',args), read);
  tool('editor_library','List what can be placed: library models, spawn sections or group templates.',{
    type:kind, text:z.string().max(200).optional(), ...page
  }, args => request('library',args), read);
  tool('editor_assets','The library of everything in the game: things, people, beasts, models, sounds, particles, textures, materials, animations. Finds by words inside a folder, puts one entry into the open level or opens it: an animation plays on a model, a material goes onto the chosen surface of the opened model. The game started from it gets the thing at once.',{
    search:z.string().max(100).optional(), folder:z.string().max(200).optional().describe('For example Weapons/Rifles, * for favorites'),
    put:z.string().max(300).optional().describe('A key from the found list'), open:z.string().max(400).optional().describe('A key, opens or plays it'), x:z.number().min(0).max(1).optional().describe('Point of the picture, 0..1'), y:z.number().min(0).max(1).optional(), ...page
  }, args => request('assets',args));
  const place = {position:vector.optional(), rotation:vector.optional().describe('Degrees'), scale:vector.optional(),
    ground:z.boolean().optional().describe('Drop onto the first surface below')};
  tool('editor_edit','Edit the open level. All operations form one undo step. If one fails, nothing is changed. Pass the revision you read to refuse an edit over newer changes. The level is not saved.',{
    revision:z.number().int().positive().optional(),
    operations:z.array(z.discriminatedUnion('op',[
      z.object({op:z.literal('add'), type:kind, reference:z.string().min(1).max(200), name:z.string().max(200).optional(), ...place, position:vector}),
      z.object({op:z.literal('transform'), id, ...place}),
      z.object({op:z.literal('delete'), id}),
      z.object({op:z.literal('rename'), id, name:z.string().min(1).max(200)}),
      z.object({op:z.literal('set'), id, property:z.string().min(1).max(250).describe('Key from editor_inspect'), value:z.union([z.string(),z.number(),z.boolean()])})
    ])).min(1).max(500)
  }, args => request('edit',args), {destructiveHint:true});
  tool('editor_select','Select placed objects in the editor. Optionally move the camera to them.',{
    ids:z.array(id).max(500), focus:z.boolean().optional()
  }, args => request('select',args));
  tool('editor_camera','Move the level camera, optionally aiming it at a point.',{
    position:vector.optional(), target:vector.optional(), seconds:z.number().min(0).max(60).optional().describe('Fly there smoothly for so long')
  }, args => request('camera',args));
  tool('editor_view','Capture the editor window as an image.',{}, async () => {
    const dir = await mkdtemp(join(tmpdir(),'gre-view-'));
    try {
      const path = join(dir,'view.png');
      await request('capture',{path});
      return {content:[{type:'image',mimeType:'image/png',data:(await readFile(path)).toString('base64')}]};
    } finally {await rm(dir,{recursive:true,force:true});}
  }, read);
  tool('editor_open','Open a project level by name, a project file (model, text, Blueprint) in a tab, or a game model by its visual name.',{
    level:z.string().max(64).optional(), file:z.string().max(250).optional().describe('Path from the project folder'),
    model:z.string().max(200).optional(), blueprint:z.string().max(64).optional().describe('Name of a new blueprint'),
    example:z.string().max(64).optional().describe('With blueprint: a ready graph to begin with, a wrong name lists them')
  }, args => {
    if (Object.keys(args).filter(k => k!=='example').length!==1 || (args.example && !args.blueprint)) throw Error('Give exactly one of level, file, model, blueprint; example goes with blueprint');
    return request('open',args);
  });
  tool('editor_undo','Undo or redo the last editor step, including steps made by the user.',{redo:z.boolean().optional()},
    ({redo}) => request(redo?'redo':'undo'));
  tool('editor_save','Save the open document, or the level when its tab is active.',{}, () => request('save'), {destructiveHint:true});
  tool('editor_compile','Start a level build: build, light (with lighting), ways (after editor_ways, makes the game graph anew too) or verify. Watch compiling and lastCompileExit in editor_status.',{
    mode:z.enum(['build','light','ways','verify'])
  }, args => request('compile',args));
  tool('editor_play','Start or stop the game from the editor.',{stop:z.boolean().optional()},
    ({stop}) => request(stop?'stop':'play'));
  tool('editor_world','Start the whole seamless world inside the Game page of the editor. Loading takes about half a minute.',{},
    () => request('world'));
  tool('editor_live','Run a piece of Lua in the running scene. The module gre_live has near, about, choose, move, spawn, remove, undo, keep, set, reload, look_at, fly, state.',
    {code:z.string().max(100000)}, args => request('live',args));
  const word=z.string().max(300), number=z.number(), flag=z.boolean();
  tool('editor_properties','Properties of a thing, a weapon, a person or a beast by its section. Reads them, changes one key, returns one to its original value or makes a new section from this one. The running game gets the change at once.',{
    section:word, find:word.optional().describe('Only keys with this text'), key:word.optional(), value:z.string().max(4000).optional(),
    back:word.optional().describe('Key to return'), new:word.optional().describe('Name of a new section made from section')
  }, args => request('properties',args));
  tool('editor_interface','A window of the game made of parts. new or open names the window, part chooses one, add puts a new one into it, set changes its attributes.',{
    new:word.optional(), open:word.optional(), part:word.optional(), name:word.optional(), add:word.optional().describe('Kind of a new part'),
    set:z.record(z.string(),z.union([z.string(),z.number()])).optional(), delete:flag.optional(), blueprint:flag.optional(), save:flag.optional()
  }, args => request('interface',args));
  tool('editor_timeline','The line of time of cutscenes. add makes a track: camera, object, animation, sound, text, light, dark, event. key puts a key at time on the chosen track, with words when the track has them, value gives its numbers. light: x y z heading pitch red green blue power range beam. camera: x y z heading pitch bank angle.',{
    new:word.optional(), open:word.optional(), length:number.positive().optional(), add:word.optional(), track:number.int().min(0).optional(),
    time:number.min(0).optional(), key:word.optional(), value:z.array(number).max(16).optional(), play:flag.optional(), stop:flag.optional(), rest:flag.optional()
  }, args => request('timeline',args));
  tool('editor_mixer','The sound mixer: buses, their volume and effects, and moods. bus chooses one, the numbers change it in the current mood. Without arguments tells the state and what sounds now.',{
    show:flag.optional(), add:word.optional(), remove:word.optional(), new_mood:word.optional(), mood:word.optional(), bus:word.optional(), give:word.optional().describe('Sound or folder that goes to the bus'),
    volume:number.optional().describe('dB, -60..6'), lows:number.optional(), highs:number.optional(), reverb:number.optional(), room:number.optional(), echo:number.optional(), delay:number.optional(),
    mute:flag.optional(), solo:flag.optional(), duck:word.optional(), duck_by:number.optional(), into:word.optional()
  }, args => request('mixer',args));
  const spot=z.array(z.number().nullable()).length(3).describe('x y z in metres, y null: the ground is found by the game');
  tool('editor_places','Places of the world: camps, lairs and fields of anomalies with inhabitants, stashes and events. Without arguments tells all of them with who is alive there now, and the rules of life. add or place makes or changes one, scatter fills the level by itself. The running game changes at once, nothing has to be built. Only places away from the roads of the whole world need ground.',{
    add:z.enum(['camp','lair','anomalies']).optional().describe('Kind of a new place, stands at position or before the camera'), place:number.int().optional().describe('Number of a place to change'),
    position:spot.optional(), name:word.optional(), radius:number.min(8).max(120).optional(), danger:number.int().min(1).max(3).optional(),
    who:z.array(word).max(40).optional().describe('Squads, one of them is born by chance'), squads:z.union([number.int().min(0).max(10),word]).optional().describe('With a place: how many at once. A word alone: finds squads by it'),
    back:number.min(0).max(2400).optional().describe('Game hours until they are born again'), fire:flag.optional(), things:flag.optional(), stash:flag.optional(), events:flag.optional(),
    anomalies:number.int().min(0).max(40).optional(), matter:z.enum(['','electric','gravitational','thermal','acidic']).optional(), seed:number.int().min(0).max(1000000).optional().describe('Another number arranges the things anew'),
    delete:flag.optional(), go:flag.optional().describe('Bring the player and the camera there'), event:z.enum(['fight','hunt','robbers','swarm']).optional().describe('Let it happen at the place now'),
    scatter:number.int().min(1).max(200).optional().describe('How many new places to put where one can walk'), apart:number.min(20).max(3000).optional(), around:z.array(number).length(2).optional().describe('x z of the middle'), within:number.positive().optional(),
    shares:z.array(number.int().min(0).max(10)).length(3).optional().describe('Camps, lairs, anomalies'),
    clearings:number.int().min(1).max(100).optional().describe('How many free clearings beside the roads of the whole world to find and fill'), ground:flag.optional().describe('Calculate the paths to all places of the whole world, half a minute, the game has to be stopped'),
    route:word.optional().describe('Name of a route people walk by a blueprint; with points a new one or a change, with delete it goes away'), points:z.array(z.array(number).min(2).max(3)).max(200).optional().describe('[x,z] or [x,y,z] of a route'), round:flag.optional(),
    rules:z.record(z.enum(['events','population','home']),z.record(z.string(),z.union([number,flag]))).optional(), show:flag.optional()
  }, args => request('places',args,300000));
  tool('editor_tuning','Tables of the engine and the pack: clouds, mist, glowing days, air, smoke, cold, experience of fighters, habits of people, beasts. Without arguments lists tables and sets. table tells the lines with what they mean, values changes them; our own tables are seen in the running game at once.',{
    table:word.optional(), values:z.record(z.string(),z.record(z.string(),z.union([number,flag,z.string().max(300),z.array(number).max(8)]))).optional().describe('{section: {line: value}}'),
    keep:word.optional().describe('Keep the whole look as a set with this name'), set:word.optional().describe('Take a set, Original is what was before the first change'), show:flag.optional()
  }, args => request('tuning',args));
  tool('editor_factions','Factions and their relations. Without arguments tells all of them. a and b with value change how a sees b, with the running game at once. new makes a faction like another one, with squads.',{
    a:word.optional(), b:word.optional(), value:z.union([number.min(-2000).max(2000),z.enum(['enemy','neutral','friend'])]).optional(), both_ways:flag.optional(), player_too:flag.optional(),
    rank:z.enum(['novice','trainee','experienced','professional','veteran','expert','master']).optional(), up_to:number.int().optional().describe('Points where this rank ends'),
    new:word.optional().describe('Small Latin letters'), like:word.optional(), name:word.optional(), squads:word.optional().describe('Tells the squads of a faction'), show:flag.optional()
  }, args => request('factions',args,60000));
  tool('editor_mods','Mods of the profile and what ties them. Without arguments tells all of them with the number of ties. mod tells whom one needs, who needs it, whose files it covers; the first call reads the profile and may take a minute. open takes a mod from a folder or an archive, from with take brings its files into the project together with what they need.',{
    mod:word.optional(), find:word.optional().describe('Also files of this mod with such a name'), open:z.string().max(1000).optional().describe('Folder, .zip, .7z or .rar'),
    from:word.optional(), take:z.array(z.string().max(300)).max(200).optional().describe('Parts of names of files'), alone:flag.optional().describe('Without what they need'), replace:flag.optional().describe('Also over the files of the project'), show:flag.optional()
  }, args => request('mods',args,300000));
  tool('editor_regions','Regions of the big world in the scene. Without arguments tells all of them with their places in metres. go flies the camera to a point and brings what is around, load and unload hold single regions, around with reach follows the camera.',{
    load:z.array(word).max(60).optional(), unload:z.array(word).max(60).optional(), around:flag.optional(), reach:number.min(50).max(1200).optional(),
    go:z.array(number).length(2).optional().describe('x and z in metres'), show:flag.optional()
  }, args => request('regions',args,90000));
  tool('editor_nature','Brush of nature for the big world: trees, bushes and reeds of a biome, which is a region of the game. Without arguments tells the sorts of the biome. plant and wipe work in a circle around a point of the ground that editor_regions has brought. Every call is one step of undo.',{
    biome:word.optional().describe('Name of a location, such as l10_red_forest or k00_marsh'), plant:z.array(number).length(2).optional().describe('x and z'), wipe:z.array(number).length(2).optional(),
    radius:number.min(1).max(80).optional(), trees:number.min(0).max(8).optional().describe('For 100 square metres'), bushes:number.min(0).max(20).optional(), reeds:number.min(0).max(40).optional(),
    apart:number.min(.5).max(12).optional().describe('Metres between trees'), show:flag.optional()
  }, args => request('nature',args,120000));
  tool('editor_hand','A second pointer inside the editor window for lessons, checks and films: it is drawn over everything and presses the real controls, the mouse of the user stays free. to moves it to a point of the window, then click, drag, scroll, text or key act there. off gives the window back to the mouse. Take the points from editor_view.',{
    to:z.array(number).length(2).optional(), seconds:z.number().min(.01).max(30).optional(), click:number.int().min(0).max(3).optional(), right:flag.optional(), drag:z.array(number).length(2).optional().describe('Press at to and pull here'), pull_seconds:number.min(.05).max(30).optional(),
    scroll:number.optional(), text:z.string().max(400).optional(), key:z.enum(['enter','escape','delete','tab','backspace','down','up','a','s','z','y','f']).optional(), ctrl:flag.optional(), off:flag.optional()
  }, args => request('hand',args,90000));
  tool('editor_land','The land between the regions of the big world. Without arguments tells the rules, the strokes and the faults found: holes and steps. raise, lower, level and smooth put a stroke of the hand over the calculated land; every call is one step of undo. make join calculates all: slopes up to the open edges of regions, no land on roofs, no trees in the air, some minutes. make strokes makes only what the strokes changed, check only looks for faults. The game has to be stopped.',{
    raise:z.array(number).length(2).optional().describe('x and z'), lower:z.array(number).length(2).optional(), level:z.array(number).length(2).optional().describe('Flat at the height to, or of the middle'), smooth:z.array(number).length(2).optional(),
    radius:number.min(6).max(120).optional(), by:number.min(.2).max(10).optional().describe('Metres for raise and lower'), to:number.optional().describe('Height for level'),
    slope:number.min(.2).max(1.2).optional(), high:number.min(0).max(30).optional().describe('Higher edges are rocks and stay'), trees:number.min(.3).max(5).optional().describe('Trees hanging higher than this go'),
    make:z.enum(['join','strokes','check']).optional(), faults:number.int().min(0).max(500).optional().describe('How many faults to tell'), show:flag.optional()
  }, args => request('land',args,900000));
  tool('editor_material','Surfaces of the opened model. Without arguments tells them, with surface changes one.',{
    surface:number.int().min(0).optional(), texture:word.optional(), shader:word.optional(), relief:number.optional(), shine:number.optional(),
    kind:number.int().optional(), bump:word.optional(), detail:word.optional(), repeat:number.optional()
  }, args => request('material',args));
  tool('editor_import','Import a model of Blender, .glb or .blend, with its textures and animations, or a map of Counter-Strike 1.6, .bsp. A map writes <map>.pictures.json and <map>.places.json into rawdata/import: the first says which picture of the game stands for each texture of a wad.',{file:z.string().max(1000)}, args => request('import',args));
  tool('editor_ways','A new location. With map puts an imported map of Counter-Strike on the scene with the start points of its teams. Without arguments finds the ground where people walk from the start points; then save and compile with ways.',{
    map:z.string().max(200).optional().describe('File name of the map without .bsp')
  }, args => request('ways',args));
  tool('editor_projects','Projects of the author. Lists them, opens another one (this editor closes and the other starts), makes a new one from a template or packs the open one as a mod for Mod Organizer.',{
    open:z.union([word,flag]).optional().describe('Folder of a project; with create: true opens the new one'), create:word.optional().describe('Name of a new project'),
    template:z.enum(['empty','collect','world','level','copy']).optional(), location:word.optional().describe('Location of the game for the template level, or the name of the new one for empty'), folder:word.optional(),
    locations:flag.optional().describe('Also list the locations'), map:flag.optional().describe('Give the location of an own game to the big world as one more map to choose'), mod:flag.optional(),
    installer:flag.optional().describe('Make a finished game and one file that installs it; folder as for game'),
    game:flag.optional().describe('Make a finished game; folder says where finished games go'), check:flag.optional().describe('Look for files that the project names and that do not exist')
  }, args => request('projects',args,1800000));
  tool('editor_extensions','Extensions of the editor. Lists them with their tools, switches one on or off, makes a new one, reads them anew or calls a tool of an extension with args.',{
    on:word.optional(), off:word.optional(), new:word.optional(), reload:flag.optional(), panel:word.optional().describe('Panel to open'),
    call:word.optional().describe('Name of a tool'), args:z.record(z.string(),z.any()).optional()
  }, args => request('extensions',args));
}
