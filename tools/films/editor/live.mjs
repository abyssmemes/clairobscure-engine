// The living world on the page of the game. The world has to run already
import fs from 'node:fs';
import {to,w,click,hidden} from './common.mjs';
const lua=code=>['live',{code}], file=name=>lua(fs.readFileSync(new URL(name,import.meta.url),'utf8'));
const cam=(...k)=>lua(`film_cam({${k.map(a=>'{'+a.join(',')+'}').join(',')}})`);
export const soft=true;
export const steps=[
  ...hidden(file('camera.lua'),file('ready.lua'),cam([0,-222,-8,-172,-196,-18,-141]),click(152,1050,.1),click(35,1096,.1),to(1300,78,{seconds:.01}),lua('gre_live.undo()'),lua('gre_live.undo()'),lua('gre_live.choose(0)'),w(3)),
  ['say',7,'Весь мир запускается прямо в редакторе, на том же движке, что и игра','The whole world runs right inside the editor, on the same engine as the game'],
  cam([0,-222,-8,-172,-196,-18,-141],[4,-215,-10,-161,-198,-18.5,-142],[8,-204,-18,-147,-197,-19.3,-138]),w(8.2),
  ['say',5.5,'Время суток меняется ползунком','The time of day follows a slider'],
  to(514,118,{drag:[549,118],pull_seconds:3}),w(2.2),
  ['say',7.5,'Погода меняется на лету: дождь, туман, ясное утро','Weather changes on the fly: rain, fog, a clear morning'],
  lua('gre_live.set("hour",12) gre_live.set("weather","w_rain1")'),to(690,118),w(3.6),lua('gre_live.set("weather","w_foggy1") gre_live.set("hour",9)'),w(3),lua('gre_live.set("weather","w_clear1") gre_live.set("hour",11)'),w(1.4),
  ['say',7,'Зверь, человек или вещь ставится в живую сцену, и мир сразу отвечает','Put a beast, a person or a thing into the living scene and the world reacts at once'],
  lua('gre_live.spawn("boar_normal",{-198.6,-19.5,-142.2})'),w(1),lua('gre_live.spawn("dog_normal",{-196.4,-19.5,-142.6})'),w(1),lua('gre_live.spawn("dog_strong",{-200.4,-19.5,-139.8})'),w(4.5),
  ['say',7,'О любом персонаже видно всё: кто враг, что в руках, чем занят и куда идёт','Everything about a character is seen: the enemy, the weapon, what they do and where they go'],
  lua(`local best,far for i=1,65534 do local o=level.object_by_id(i) if o and IsStalker(o) and i~=0 and o:alive() then local d=o:position():distance_to(vector():set(-201,-19,-141)) if not far or d<far then best,far=i,d end end end if best then gre_live.choose(best) local p=level.object_by_id(best):position() film_cam({{0,-204,-18,-147,-197,-19.3,-138},{2.5,p.x-3.4,p.y+2,p.z-4.4,p.x,p.y+1.1,p.z}}) end`),
  ['zoom',5,2250,280,1.5],to(2250,300,{seconds:1.2}),w(5.4),
  ['say',5.5,'Любую правку можно отменить или оставить в проекте','Any edit can be undone or kept in the project'],
  lua('film_cam({{0,-204,-18,-147,-197,-19.3,-138},{4,-212,-14,-157,-199,-19,-143}})'),click(870,118),w(.8),click(870,118),w(.8),to(944,118),w(2.2),
];
