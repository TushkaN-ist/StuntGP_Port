// Optional, offline export of the PSP shell resources using the original
// Stunt GP frontend materials. Build.py consumes the two shipped PNGs.
// Run with Node 22+ from a checkout alongside the retail wads directory.
import { readFileSync, writeFileSync } from 'node:fs';
import { crc32, deflateSync } from 'node:zlib';

function atlas(name) {
    const data = readFileSync(new URL('../../wads/' + name + '.wad', import.meta.url));
    const u32 = i => data.readUInt32LE(i);
    const table = u32(8), index = new Map();
    if (u32(0) !== 0x1a524944 || u32(4) !== data.length) throw Error(name);
    for (let bucket = 0; bucket < 1024; ++bucket) {
        for (let node = u32(table + 4 + bucket * 4); node; node = u32(table + node)) {
            const p = table + node;
            const key = data.toString('ascii',p+12,data.indexOf(0,p+12)).replaceAll('\\','/').toLowerCase();
            if (index.has(key)) throw Error(key);
            index.set(key, data.subarray(u32(p+4), u32(p+4)+u32(p+8)));
        }
    }
    return (key, size = 256) => {
        const raw = index.get('graphics24/frontend/' + key + '.pc');
        if (!raw || raw.readUInt32LE(0)!==0x1a214d54 || raw.readUInt16LE(4)!==3 ||
            raw.readUInt16LE(6)!==size || raw.readUInt16LE(8)!==size) throw Error(key);
        const texels = new Uint16Array(size*size);
        let used = 1;
        texels[0] = raw.readUInt16LE(10);
        for (let i=12;;i+=2) {
            const code = raw.readUInt16LE(i);
            if (!code) break;
            if (code & 0x8000) texels[used++] = code;
            else if (code & 0x4000) {
                const span = (code >> 11 & 7) + 2, delta = (code & 2047) + 1;
                if (delta > used) throw Error(key);
                for (let j=0;j<span;++j,++used) texels[used]=texels[used-delta];
            } else used+=code;
        }
        if (used !== texels.length) throw Error(key);
        return (x,y) => texels[Math.floor(y)*size+Math.floor(x)];
    };
}

function word(n) { const b=Buffer.alloc(4); b.writeUInt32BE(n); return b; }
function chunk(name, body) {
    const stream=Buffer.concat([Buffer.from(name),body]);
    return Buffer.concat([word(body.length),stream,word(crc32(stream))]);
}
function render(file, width, height, shader) {
    const rows = Buffer.alloc((width*4+1)*height);
    let pos=0;
    for (let y=0;y<height;++y) {
        ++pos;
        for (let x=0;x<width;++x) {
            let r=0,g=0,b=0,a=0;
            for(let j=0;j<4;++j)for(let i=0;i<4;++i) {
                const [red,green,blue,opacity=1] = shader(x+(i+.5)/4,y+(j+.5)/4);
                r+=red*opacity; g+=green*opacity; b+=blue*opacity; a+=opacity;
            }
            for(const value of [r,g,b])rows[pos++]=a?Math.min(255,Math.round(value/a)):0;
            rows[pos++]=Math.round(255*a/16);
        }
    }
    // PNG Sub filter. Walk backwards so each predictor sees the raw bytes.
    const stride=1+width*4;
    for(let start=0;start<rows.length;start+=stride) {
        rows[start]=1;
        for(let i=start+stride-1;i>=start+5;--i)rows[i]-=rows[i-4];
    }
    const header=Buffer.concat([word(width),word(height),Buffer.from([8,6,0,0,0])]);
    writeFileSync(new URL(file,import.meta.url),Buffer.concat([
        Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',header),
        chunk('IDAT',deflateSync(rows,{level:9})),chunk('IEND',Buffer.alloc(0))
    ]));
}
const rgb = v => [v>>10&31,v>>5&31,v&31].map(c=>c*255/31);
const title = atlas('p_title');
const logo = ['00','01','10','11'].map(id=>['a','s'].map(s=>title('pages/title/logo'+id+s)));
render('ICON0.PNG',144,80,(x,y)=>{
    const u=Math.floor((x-72)*4.27+256),v=Math.floor(y*4.27+83);
    if(u<0 || u>=512)return [0,0,0,0];
    const [colour,mask]=logo[(u>>8)+(v>>8)*2];
    return [...rgb(colour(u&255,v&255)),1-(mask(u&255,v&255)>>10&31)/31];
});

// Original two-tile Alley Kat preview, with the blue menu motif behind
// the XMB icon. The artwork is a single 344 x 256 card, including its flag.
const left = atlas('p_carsa')('pages/cars/a/car09');
const right = atlas('p_carsb')('pages/cars/b/car09');
const tile = atlas('tiles')('tiles/tile22',64);
render('PIC1.PNG',480,272,(x,y)=>{
    const d=x+y*.37-238;
    if(d>=0) {
        const u=(x-136)*256/272, v=y*256/272;
        const pixel=u<172?left(84+u,v):right(u-172,v);
        return rgb(pixel);
    }
    if(d>=-2)return [255,250,221];
    if(d>=-8)return [242,61+157*y/272,4];
    if(d>=-10)return [255,202,27];
    if(d>=-14)return [5,17,58];
    if(d>=-15)return [82,177,241];
    const ray=Math.atan2(y-144,292-x);
    const streak=.55+.19*Math.sin(52*ray)+.16*Math.sin(87*ray)+.1*Math.cos(183*ray);
    const flare=streak*Math.exp((d+15)/72);
    const motif=(tile(x%64,y%64)&31)*2.1;
    return [3+31*flare,18+110*flare+motif,61+178*flare+1.6*motif];
});
