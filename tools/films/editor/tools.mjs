// The tools of the editor on the village of Cordon
import {to,w,click,eye,hidden,type} from './common.mjs';
export const soft=true;
export const steps=[
  ...hidden(click(97,53,.1),to(1200,500,{seconds:.01}),eye([-215,-9,-159.6],[-198,-18.5,-142]),click(614,1050,.1),click(497,1116,.1),w(1)),
  ['say',5.5,'Clair Obscure Editor: свой редактор, всё в одном окне','Clair Obscure Editor: our own editor, everything in one window'],
  eye([-209,-13.5,-155],[-196,-18.5,-141],5),w(5.4),
  ['say',7,'Библиотека: больше ста тысяч моделей, зверей, вещей, звуков и анимаций','The library: over a hundred thousand models, beasts, items, sounds and animations'],
  click(530,1196),w(1.4),['zoom',5,1250,1200,1.5],to(1240,1160),w(.6),to(1640,1160,{seconds:1}),w(.8),['hand',{scroll:-4}],w(1.4),
  ['say',7,'Поиск, картинки, и нужное перетаскивается прямо в сцену','Search, previews, and you drag what you need right into the scene'],
  click(530,1276),...type(840,1081,'veh_uaz_u'),w(2.2),
  to(755,1146,{drag:[1180,800],pull_seconds:1.8}),w(2),
  ['say',6.5,'Свойства вещи справа, а цветом видны зоны, которых в игре не видно','Its properties are on the right; coloured are the zones invisible in the game'],
  click(2067,144),['zoom',5,2200,420,1.6],to(2250,420,{seconds:1}),w(1.8),['hand',{scroll:-4}],w(2),
];
