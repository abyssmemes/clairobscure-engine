// The project of the whole world: the map of regions and the brush of nature. Nothing is saved
import {to,w,click,eye,hidden} from './common.mjs';
export const steps=[
  ...hidden(click(1034,1050,.1),eye([-150,170,-520],[-150,0,-150]),to(1300,500,{seconds:.1}),w(4)),
  ['say',7,'Двадцать четыре локации и земля между ними собраны в один бесшовный мир','Twenty-four locations and the land between them are one seamless world'],
  eye([-420,90,-330],[-200,0,-120],6),w(1),
  ['say',7,'На карте регионов подгружаются только нужные места','The map of regions loads only the places you need'],
  ['zoom',6,770,1230,1.7],to(1000,1235,{seconds:1.5}),w(.8),to(836,1234,{seconds:1.2,click:2}),w(5),
  ...hidden(click(1097,1050,.1),eye([-20,45,-405],[-20,-10,-330]),w(4)),
  ['say',8,'Кисть природы сажает лес из деревьев этой же местности, в их настоящих долях','The nature brush plants a forest from the trees of the same land, in their real shares'],
  to(700,1180,{seconds:.8}),click(492,1073),w(.3),to(1130,760,{seconds:1}),to(1130,760,{drag:[1420,470],pull_seconds:3}),w(.4),to(1480,560,{drag:[1330,820],pull_seconds:2.5}),w(.4),to(1560,400,{drag:[1700,480],pull_seconds:1.5}),eye([-50,18,-400],[-10,-12,-325],3.5),w(4),
  ...hidden(click(492,1073,.1)),
];
