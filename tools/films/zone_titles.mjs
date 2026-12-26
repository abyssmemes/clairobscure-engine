// The list for film.exe of the flight: node tools/films/zone_titles.mjs <film> <list> <music>
import fs from 'node:fs'; import {keys} from './zone.mjs';
const [,,film,list,music]=process.argv, end=keys.at(-1).t;
const says=[
 [2,"Кордон. Новое: утренний иней, который тает на солнце","Cordon. New: morning hoarfrost that melts in the sun"],
 [10.5,"Бесшовный мир: 24 локации GAMMA на одной карте, без загрузок и переходов","Seamless world: 24 GAMMA locations on one map, no loading and no exits"],
 [19.5,"Болота. Объёмный туман: в нём видны тени и лучи солнца, свет ламп","The swamps. Volumetric fog holds sun rays, shadows and the light of lamps"],
 [28.5,"Реки и озёра отражают берега, облака, солнце и луну","Rivers and lakes mirror banks, clouds, the sun and the moon"],
 [37.5,"Между локациями построена новая земля: 49 дорог, реки, леса и своя жизнь","New land between the locations: 49 roads, rivers, forests and a life of its own"],
 [46.5,"Оптимизация: деревья и трава рисуются копиями, стены и земля пачками","Optimised: trees and grass are drawn as copies, walls and ground in batches"],
 [55.5,"Свалка. Объёмные облака, их тени идут по земле. Погода меняется плавно","Garbage. Volumetric clouds cast moving shadows. Weather changes smoothly"],
 [64.5,"Оптимизация: то, что закрыто домами и холмами, не рисуется","Optimised: what is hidden behind houses and hills is not drawn"],
 [74.5,"Бар и Росток. Мир намокает и высыхает, под крышами остаётся сухо","Bar and Rostok. The world gets wet and dries, under roofs it stays dry"],
 [83.5,"Оптимизация: тени солнца обновляются по очереди, тени ламп запоминаются","Optimised: sun shadows update in turn, lamp shadows are remembered"],
 [92.5,"Военные склады. Гроза, морось и мокрый снег, у каждого дня своя температура","Army Warehouses. Storm, drizzle and wet snow, every day has its own temperature"],
 [101.5,"Полные текстуры в видеопамяти: было 2,9 ГБ, стало 1,2 ГБ","Full textures in video memory: 2.9 GB before, 1.2 GB now"],
 [110.5,"Дальность обзора в три раза больше, вдали трава и леса до горизонта","View distance is three times longer, with grass and forests to the horizon"],
 [119.5,"Рыжий лес. Листопад, свет сквозь листву, туман в цвет солнца","Red Forest. Falling leaves, light through foliage, fog in the colour of the sun"],
 [128.5,"Скорость на дорогах мира: было 13–30 FPS, стало 58–115","Speed on the roads of the world: 13–30 FPS before, 58–115 now"],
 [137.5,"Замер в 1600×900 на RTX 3070. В 2560×1440 вышло 62–92 FPS","Measured at 1600×900 on an RTX 3070. At 2560×1440 it was 62–92 FPS"],
 [146.5,"Оптимизация: видимое, трава и позы персонажей считаются на разных ядрах","Optimised: visibility, grass and character poses run on different cores"],
 [159,"Припять. Мягкий отражённый свет и контактные тени","Pripyat. Soft bounced light and contact shadows"],
 [168,"По желанию: DLSS, трассировка лучей и пути. В этом полёте снят обычный режим","Optional: DLSS, ray and path tracing. This flight shows the ordinary mode"],
 [177.5,"Модели, текстуры и столкновения читаются на ходу, заранее по направлению взгляда","Models, textures and collisions stream on the go, ahead of where you look"],
 [186.5,"NPC вдали живут упрощённо, без тела и физики, и не нагружают игру","Far characters live a simpler life without body and physics and cost little"],
 [201,"Затон. Дальняя дымка берёт цвет неба, закат у каждой погоды свой","Zaton. Far haze takes the colour of the sky, every weather has its own sunset"],
 [210,"Девять лабораторий и подземелий тоже открываются без экрана загрузки","Nine labs and undergrounds also open without a loading screen"],
 [224.5,"ЧАЭС. Весь путь от деревни новичков пройден без единой загрузки","The power plant. All the way from the rookie village without a single loading"],
];
const L=['size\t2560\t1440\t60\t40','even\t-20\t6','card\t4.5\tClair Obscure\tClair Obscure\tБесшовный мир, графика и оптимизация\tSeamless world, graphics and optimisation'];
if(music)L.push(`music\t${music}\t0.6\t0`);
L.push(`clip\t${film}\t0\t${end-.3}\t0.8\t0.8\t1.5`);
for(const [t,r,e] of says)L.push(`say\t${t.toFixed(2)}\t7.4\t${r}\t${e}`);
L.push('card\t5\tClair Obscure\tClair Obscure\tСнято внутри движка, без монтажа внутри полёта\tRecorded inside the engine, the flight has no cuts');
fs.writeFileSync(list,L.join('\n')+'\n');
let p=-9;for(const [t] of says){if(t-p<7)console.log('too close',t);p=t;}
