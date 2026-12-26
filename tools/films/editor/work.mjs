// Cutscenes, sound, factions, balance, weather and the look
import {to,w,click,eye,hidden,take} from './common.mjs';
export const soft=true;
const shot=(time,p,t)=>[['camera',{position:p,target:t}],['timeline',{time,track:0,key:''}]];
export const steps=[
  ...hidden(click(97,53,.1),['timeline',{new:'scene_'+take,length:8}],click(677,1050,.1),['timeline',{add:'camera'}],
    ...shot(0,[-222,-8,-172],[-196,-18,-141]),...shot(4,[-215,-9,-159.6],[-198,-18.5,-142]),...shot(8,[-209,-13.5,-155],[-196,-18.5,-141]),
    ['timeline',{add:'text'}],['timeline',{track:1,time:1,key:'The village of rookies'}],['timeline',{add:'dark'}],['timeline',{track:2,time:0,key:'',value:[1]}],['timeline',{track:2,time:1.2,key:'',value:[0]}],['timeline',{time:0}],w(.6)),
  ['say',7.5,'Шкала времени: катсцены с камерой, анимацией, звуком, светом и надписями','The timeline: cutscenes with camera, animation, sound, light and words'],
  ['timeline',{play:true}],to(1200,1200,{seconds:1}),w(7.6),['timeline',{stop:true}],
  ['say',6.5,'Микшер: громкость, эхо и комната для каждого вида звука, слышно сразу в игре','The mixer: volume, echo and room for every kind of sound, heard in the game at once'],
  click(738,1050),w(.8),['zoom',4.6,1250,1200,1.5],['mixer',{bus:'Weapons',volume:-4}],w(.8),['mixer',{bus:'Beasts',reverb:.5}],w(.8),['mixer',{bus:'Music',volume:-9}],w(2),
  ['say',6,'Группировки: кто кому друг и враг, отряды, война за места','Factions: who is a friend and who is an enemy, squads, war for places'],
  click(913,1050),w(.6),['zoom',4.8,1100,1210,1.6],to(900,1240,{seconds:.8}),to(1010,1300,{seconds:1.2}),w(3),
  ['say',6,'Баланс и настройки мира в таблицах, без поиска по файлам','Balance and settings of the world in tables, no hunting through files'],
  click(850,1050),w(.6),['zoom',4.8,1250,1210,1.5],click(520,1120),w(1.2),click(520,1180),w(1.2),click(520,1300),w(2),
  ['say',5.5,'Погода: небо, туман, лучи, ветер, мокрые поверхности','Weather: sky, fog, sun rays, wind, wet surfaces'],
  click(2193,144),w(.5),['zoom',4.5,2290,560,1.5],click(2100,354),w(1.2),click(2100,294),w(3),
  ['say',5,'Тёмный и светлый вид одной кнопкой','Dark and light look with one button'],
  click(2378,14),w(2.4),click(2378,14),w(1.4),
];
