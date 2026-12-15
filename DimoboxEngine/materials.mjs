// Deterministic, seamless PBR tiles. No original game data and no downloaded textures.
import {mkdirSync,writeFileSync} from 'node:fs'
import {deflateSync,crc32} from 'node:zlib'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const n=1024, dir='Materials'
mkdirSync(dir,{recursive:true})
const be=x=>{const b=Buffer.alloc(4);b.writeUInt32BE(x);return b}
function chunk(type,data){const bytes=Buffer.concat([Buffer.from(type),data]);return Buffer.concat([be(data.length),bytes,be(crc32(bytes))])}
function png(name,rgb){
 const raw=Buffer.alloc((3*n+1)*n)
 for(let y=0;y<n;y++)rgb.copy(raw,1+(1+3*n)*y,3*n*y,3*n*(y+1))
 writeFileSync(dir+'/'+name+'.png',Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',Buffer.concat([be(n),be(n),Buffer.from([8,2,0,0,0])])),chunk('IDAT',deflateSync(raw)),chunk('IEND',Buffer.alloc(0))]))
}
const clamp=x=>Math.max(0,Math.min(1,x)),byte=x=>Math.round(clamp(x)*255)
const mix=(a,b,t)=>a+(b-a)*t,fade=t=>t*t*(3-2*t)
function hash(x,y){
 let h=Math.imul(x,73856093)^Math.imul(y,19349663)
 h=Math.imul(h^h>>>16,0x7feb352d);h=Math.imul(h^h>>>15,0x846ca68b)
 return ((h^h>>>16)>>>0)/4294967296
}
function noise(x,y,w,h=w){
 const u=x*w,v=y*h,a=Math.floor(u),b=Math.floor(v),t=fade(u-a),s=fade(v-b)
 const at=(i,j)=>hash((i+w*2)%w,(j+h*2)%h)
 return mix(mix(at(a,b),at(a+1,b),t),mix(at(a,b+1),at(a+1,b+1),t),s)
}
const coarse=new Float32Array(n*n),fine=coarse.slice(),grain=coarse.slice(),ridge=coarse.slice()
for(let i=0;i<n*n;i++){
 const u=i%n/n,v=Math.floor(i/n)/n
 coarse[i]=noise(u,v,4)*.43+noise(u,v,8)*.26+noise(u,v,16)*.16+noise(u,v,32)*.1+noise(u,v,64)*.05
 fine[i]=noise(u,v,64)*.32+noise(u,v,128)*.32+noise(u,v,256)*.36
 grain[i]=hash(i%n,Math.floor(i/n))
 ridge[i]=Math.abs(noise(u+.08*coarse[i],v+.1*fine[i],5)-.5)
}
const surfaces=[
 ['Basalt',[.095,.115,.15],[.39,.42,.45],.84,0,3.8],
 ['Concrete',[.28,.29,.28],[.66,.645,.59],.76,0,1.9],
 ['Oxide',[.14,.20,.225],[.78,.31,.095],.48,.9,2.1],
 ['Steel',[.18,.215,.255],[.57,.63,.66],.36,.96,.8],
 ['Deck',[.17,.185,.21],[.44,.465,.485],.51,.76,1.5],
 ['Loam',[.115,.075,.05],[.455,.32,.23],.93,0,4.2],
 ['Moss',[.08,.12,.04],[.48,.53,.2],.87,0,4.7],
 ['Bitumen',[.07,.08,.102],[.28,.30,.34],.68,0,2.8]
]
for(const [name,base,light,rough,metal,strength] of surfaces){
 const rgb=Buffer.alloc(3*n*n),norm=Buffer.alloc(3*n*n),orm=Buffer.alloc(3*n*n),z=new Float32Array(n*n)
 for(let i=0;i<n*n;i++){
  const u=i%n/n,v=Math.floor(i/n)/n,c=coarse[i],f=fine[i],g=grain[i],r=ridge[i]
  let a=.48*c+.33*f+.19*g,h=c+.22*f+.045*g,wet=0,m=metal,ao=1,detail=0
  if(name==='Basalt'||name==='Loam'){
   const seam=Math.exp(-r*120)
   h+=.25*f-.27*seam;ao-=seam*.33;detail=(f-.5)*.24
  }else if(name==='Oxide'){
   a=fade(clamp((c+.55*f-.72)*5));m*=1-a;h=.12*f+.13*a+.02*g;wet=-.35*a;detail=(f-.5)*.17
  }else if(name==='Deck'||name==='Concrete'){
   const k=name==='Deck'?4:2,tx=(u*k)%1,ty=(v*k)%1
   const border=Math.min(tx,ty,1-tx,1-ty)
   const gap=clamp(1-border*k*12)
   const d=Math.hypot(Math.min(tx,1-tx)-.064,Math.min(ty,1-ty)-.064)
   const bolt=clamp((.023-d)*200)
   h=.12*f+.05*c+.027*g-.65*gap-.35*bolt;ao-=gap*.7+bolt*.44;detail=(hash(Math.floor(u*k),Math.floor(v*k))-.5)*.095
   if(name==='Deck'){const line=clamp((.005-Math.abs(border-.035))*400);h-=line*.16;ao-=line*.27}
   if(name==='Concrete'&&f<.23){h-=.10;ao-=.14}
  }else if(name==='Steel'){
   const brush=noise(u,v,12,960),scratch=noise(u,v,5,700)
   a=.38*c+.4*brush+.22*f;h=.16*brush+.04*f+.024*g;detail=scratch>.914?.10:0
  }else if(name==='Moss'){a=clamp(1.7*a-.37);h+=.28*f+.055*g}
  else {a=clamp(.65*f+.55*g-.14);h=.17*c+.26*f+.095*g;wet=clamp((c-.51)*5)*.35}
  z[i]=h
  for(let k=0;k<3;k++)rgb[3*i+k]=byte((mix(base[k],light[k],a)+detail+.065*(g-.5))*ao)
  orm[3*i]=byte(ao);orm[3*i+1]=byte(rough+.16*(f-.5)-wet);orm[3*i+2]=byte(m)
 }
 for(let i=0;i<n*n;i++){
  const x=i%n,y=Math.floor(i/n),dz=(a,b)=>strength*(z[a]-z[b])
  const dx=dz(y*n+(x+n-1)%n,y*n+(x+1)%n),dy=dz((y+1)%n*n+x,(y+n-1)%n*n+x)
  const k=.5/Math.hypot(dx,dy,1)
  norm[3*i]=byte(.5+dx*k);norm[3*i+1]=byte(.5+dy*k);norm[3*i+2]=byte(.5+k)
 }
 png(name+'_Color',rgb);png(name+'_NormalGL',norm);png(name+'_ORM',orm)
 console.log(name)
}
