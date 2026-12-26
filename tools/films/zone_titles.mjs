// The list for film.exe of the flight: node tools/films/zone_titles.mjs <film> <list> <music>
import fs from 'node:fs'; import {keys} from './zone.mjs';
const [,,film,list,music]=process.argv, end=keys.at(-1).t, at=(x,z)=>keys.find(k=>k.x===x&&k.z===z).t;
const says=[
 [2,'Кордон на рассвете. Иней лежит, пока его не растопит солнце','Cordon at dawn. Hoarfrost lies until the sun melts it'],
 [at(-330,-190),'Вся Зона: одна карта без загрузок между локациями','The whole Zone is one map with no loading between locations'],
 [at(-830,-40)-1,'Болота. Объёмная дымка светится там, где сквозь неё идёт свет','The swamps. Volumetric haze glows where light passes through it'],
 [at(-560,-80),'22 локации соединены новой землёй с лесами, дорогами и своей жизнью','22 locations are joined by new land with forests, roads and life of its own'],
 [at(66,960)-3,'Свалка. Погода приходит постепенно: сначала ветер, потом дождь','Garbage. Weather comes gradually: first the wind, then the rain'],
 [at(10,2100)-5,'Бар и Росток. Мокнут стены, дороги и одежда, на лужах круги от капель','Bar and Rostok. Walls, roads and clothes get wet, drops ring the puddles'],
 [at(130,2860)-7,'Военные склады. Гроза, а в мороз дождь становится мокрым снегом','Army Warehouses. A thunderstorm, and in the cold the rain turns to wet snow'],
 [at(-60,3720)-1,'Рыжий лес. Лучи солнца в тумане и настоящие тени дальних деревьев','Red Forest. Sun rays in the fog and real shadows of distant trees'],
 [at(-470,4270)+3,'Чем дальше место, тем проще модель, поэтому видно на километры','The farther a place is, the simpler its model, so you see for kilometres'],
 [at(430,4640)-2,'Припять. Туман собирается между домами','Pripyat. Mist gathers between the houses'],
 [at(600,5140)+2,'Мир подгружается на ходу, в памяти только то, что рядом','The world streams on the go, only what is near stays in memory'],
 [at(-60,5930)-1,'Затон. Отражённый свет и закат на воде','Zaton. Bounced light and the sunset on the water'],
 [at(80,6640)-1,'ЧАЭС. От деревни новичков до станции без единой загрузки','The power plant. From the rookie village to the station without a single loading'],
];
const L=['size\t2560\t1440\t60\t40','card\t4.5\tClair Obscure\tClair Obscure\tБесшовная Зона, погода и новый свет\tThe seamless Zone, weather and new light'];
if(music)L.push(`music\t${music}\t0.6\t0`);
L.push(`clip\t${film}\t0\t${end-.3}\t0.8\t0.8\t1.5`);
for(const [t,r,e] of says)L.push(`say\t${t.toFixed(2)}\t6.5\t${r}\t${e}`);
L.push('card\t5\tClair Obscure\tClair Obscure\tСнято внутри движка, без монтажа внутри полёта\tRecorded inside the engine, the flight has no cuts');
fs.writeFileSync(list,L.join('\n')+'\n');
let p=-9;for(const [t] of says){if(t-p<7)console.log('too close',t);p=t;}
