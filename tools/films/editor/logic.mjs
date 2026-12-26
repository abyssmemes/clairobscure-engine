// Blueprints, windows, models and materials
import {to,w,click,eye,hidden,take} from './common.mjs';
export const soft=true;
export const steps=[
  ...hidden(['open',{blueprint:'box_'+take,example:'key_makes_a_box'}],w(1)),
  ['say',7,'Блюпринты: логика игры из узлов, без строчки кода','Blueprints: game logic made of nodes, without a line of code'],
  ['zoom',7,620,430,1.9],to(150,231),to(150,231,{drag:[210,190],pull_seconds:.8}),w(.4),to(430,231,{drag:[720,300],pull_seconds:1}),w(1),to(120,371,{drag:[230,470],pull_seconds:.8}),w(1.8),
  ...hidden(['interface',{new:'trade_'+take}],w(1)),
  ['say',7.5,'Свои окна и меню игры собираются из готовых частей','Windows and menus of your game are put together from ready parts'],
  ['interface',{add:'frame',name:'back',set:{x:312,y:184,width:400,height:400}}],w(.8),['interface',{add:'text',name:'title',set:{x:40,y:36,width:320,height:40,text:'Trader'}}],w(.8),
  ['interface',{add:'button',name:'buy',set:{x:100,y:200,width:200,height:44,text:'Buy'}}],w(.8),['interface',{add:'button',name:'leave',set:{x:100,y:270,width:200,height:44,text:'Leave'}}],w(3),
  ...hidden(['open',{model:'monsters\\krovosos\\krovosos_green'}],w(2.5)),
  ['say',7.5,'Модели и материалы: рельеф, блеск и вид поверхности меняются на глазах','Models and materials: relief, shine and surface change before your eyes'],
  to(2250,330,{seconds:1}),w(.8),['zoom',5.5,2290,700,1.4],to(2117,796,{drag:[2290,796],pull_seconds:1.3}),w(.3),to(2117,826,{drag:[2300,826],pull_seconds:1.3}),w(1.4),
];
