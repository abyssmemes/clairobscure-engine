// The map of the whole world for the window Places of the editor: a quarter of the size of the map in the PDA.
//   node tools/world-map-picture.mjs <map.dds, 32 bits without compression> <gamedata>
import fs from 'node:fs';
const [IN,OUT]=process.argv.slice(2),b=fs.readFileSync(IN),h=b.readUInt32LE(12),w=b.readUInt32LE(16),o=b.length-w*h*4,W=1024,H=2048,sx=w/W,sy=h/H,head=Buffer.from(b.subarray(0,128)),px=Buffer.alloc(W*H*4);
if(o<128||o>148||w%W||h%H)throw Error('Unexpected picture');
head.writeUInt32LE(H,12);head.writeUInt32LE(W,16);head.writeUInt32LE(W*4,20);head.writeUInt32LE(11,28);head.writeUInt32LE(0x401008,108);head.writeUInt32LE(0x2100f,8);
for(let j=0;j<H;j++)for(let i=0;i<W;i++)for(let k=0;k<4;k++){let s=0;for(let y=0;y<sy;y++)for(let x=0;x<sx;x++)s+=b[o+((j*sy+y)*w+i*sx+x)*4+k];px[(j*W+i)*4+k]=k===3?255:s/(sx*sy);}
const mips=[px];// smaller copies, the map is mostly seen from afar
for(let m=1,a=px,mw=W,mh=H;m<11;m++){const q=mw>>1,r=mh>>1,c=Buffer.alloc(q*r*4);for(let j=0;j<r;j++)for(let i=0;i<q;i++)for(let k=0;k<4;k++)c[(j*q+i)*4+k]=(a[(j*2*mw+i*2)*4+k]+a[(j*2*mw+i*2+1)*4+k]+a[((j*2+1)*mw+i*2)*4+k]+a[((j*2+1)*mw+i*2+1)*4+k])>>2;mips.push(c);a=c;mw=q;mh=r;}
// blue first: the editor does not open the other order
for(const c of mips)for(let i=0;i<c.length;i+=4){const v=c[i];c[i]=c[i+2];c[i+2]=v;}
head.writeUInt32LE(0xff0000,92);head.writeUInt32LE(0xff00,96);head.writeUInt32LE(0xff,100);head.writeUInt32LE(0xff000000,104);
fs.mkdirSync(`${OUT}/textures/map`,{recursive:true});fs.writeFileSync(`${OUT}/textures/map/clair_world.dds`,Buffer.concat([head,...mips]));
console.log('map',W,H);
