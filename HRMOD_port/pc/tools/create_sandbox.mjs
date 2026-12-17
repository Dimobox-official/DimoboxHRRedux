// Tideworks. Original reproducible vehicle / environmental effects test range.
// No external data or image processing packages. Run from any working directory.
import {mkdirSync,writeFileSync} from 'node:fs'
import {dirname} from 'node:path'
import {fileURLToPath} from 'node:url'
import {SandboxMesh,unit,sub,cross,dot} from './sandbox_mesh.mjs'
import {rgbaDds} from './source_pack.mjs'

const m=new SandboxMesh('dm_sandbox'),scale={}
let seed=50937
const rand=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296)
const clamp=v=>Math.max(0,Math.min(255,Math.round(v)))
const tau=Math.PI*2
const nc={PhysicsCollisionGroup:0}
function texture(id,size,color,fn=(u,v)=>0,props={},res=128) {
  const b=Buffer.alloc(res*res*4)
  for(let y=0;y<res;y++)for(let x=0;x<res;x++){
    const u=x/res,v=y/res
    const n=fn(u,v)
    for(let i=0;i<3;i++)b[(y*res+x)*4+i]=clamp(Array.isArray(n)?n[i]:color[i]+n)
    b[(y*res+x)*4+3]=255
  }
  scale[id]=size
  m.material('tw_'+id,rgbaDds(res,res,b),props)
}
function grit(u,v){
  return 21*(rand()-.5)+4*Math.sin((7*u-2*v)*tau)+2*Math.cos((15*u+20*v)*tau)+3*Math.cos(v*tau)
}
texture('road_slab',4,[122,131,136],(u,v)=>grit(u,v)+
  (u<.008||v<.008?-45:u<.015||v<.015?16:0)-((u-.5)**2+(v-.5)**2>.42?9:0),{},256)
texture('wall',4,[184,181,173],(u,v)=>grit(u,v)+3*Math.sin(u*76*tau)+
  (u<.009||v%.5<.009?-51:Math.hypot(u%.5-.25,v%.5-.25)<.012?-84:0))
texture('basalt',3,[67,84,89],(u,v)=>grit(u,v)+5*Math.sin(20*u*tau)-10*(v%.5<.02))
texture('steel',2,[39,57,65],(u,v)=>grit(u,v)*.38-(u<.02||v<.02?12:0))
texture('brass',1,[238,139,36],(u,v)=>grit(u,v)*.5)
texture('red',1.5,[185,62,33],(u,v)=>grit(u,v)+22*Math.sin(7*u*tau))
texture('azure',1.5,[30,104,121],(u,v)=>grit(u,v)+17*Math.sin(7*u*tau))
texture('blue',3,[40,75,94],(u,v)=>u<.04||v<.04?[24,41,49]:grit(u,v)/3+35*v)
texture('towers',9,[96,129,149],(u,v)=>Math.min(u*4%1,v*3%1)<.1?-37:7*Math.sin(6*Math.floor(u*4)+Math.floor(v*3))+v*9,nc)
texture('safety',2,[],(u,v)=>(u*4+v*4)%1<.5?[252,167,42]:[36,40,44],nc)
texture('paint',1,[228,217,180],(u,v)=>grit(u,v)*1.4,nc)
texture('lamp',1,[155,229,247],()=>0,{...nc,Lighting:0,Emissive:'tw_lamp_d',fEmissiveMultiplier:.55},8)
texture('pool',5,[20,114,139],(u,v)=>grit(u,v)/6+
  30*Math.sin((9*u-21*v)*tau)*Math.cos(4*v*tau)+14*Math.cos((11*u+22*v)*tau),
  {Name:'water',CustomParams:'USE_BASE_UV_SCROLL USE_FRESNEL',BaseUVScaleScroll:'(1,1,0.015,-0.009)',
    fSpecularMultiplier:.54,fFresnelColor:'(0.25,0.35,0.48,1)',fFresnelPower:3})
function face(id,verts,n) {
  const t=unit(sub(verts[1],verts[0])),b=unit(cross(n,t))
  const uv=verts.map(p=>[dot(t,p)/scale[id],dot(b,p)/scale[id]])
  m.surface('tw_'+id,verts,uv,n)
}
function box(id,x0,y0,z0,x1,y1,z1) {
  const a=[x0,y0,z0],b=[x1,y0,z0],c=[x1,y1,z0],d=[x0,y1,z0]
  const e=[x0,y0,z1],f=[x1,y0,z1],g=[x1,y1,z1],h=[x0,y1,z1]
  if(z1!==z0){
    face(id,[a,b,f,e],[0,-1,0]);face(id,[c,d,h,g],[0,1,0])
    face(id,[d,a,e,h],[-1,0,0]);face(id,[b,c,g,f],[1,0,0])
    face(id,[a,d,c,b],[0,0,-1])
  }
  face(id,[e,f,g,h],[0,0,1])
}
function stripe(id,x0,y0,x1,y1,z=.018){box(id,x0,y0,z,x1,y1,z)}
function ramp(x,width,y0,y1,z0,z1) {
  const l=x-width/2,r=x+width/2
  const p=(u,v,d)=>[u,y0+(y1-y0)*v,z0+(z1-z0)*v+d]
  const n=unit([0,(z0-z1)/(y1-y0),1])
  face('road_slab',[p(l,0,0),p(r,0,0),p(r,1,0),p(l,1,0)],n)
  for(const a of [l,r])face('wall',[p(a,0,0),p(a,1,0),[a,y1,Math.min(z0,z1)-.2],[a,y0,Math.min(z0,z1)-.2]],[a===l?-1:1,0,0])
  for(const u of [l+.13,r-.58])face('safety',[p(u,0,.026),p(u+.45,0,.026),p(u+.45,1,.026),p(u,1,.026)],n)
}

// Solid volumes around a recessed, shallow basin. The bed stays walkable.
box('road_slab',-17,-56,-2,64,56,0)
box('road_slab',-64,-56,-2,-17,-22,0)
box('road_slab',-64,27,-2,-17,56,0)
box('road_slab',-64,-22,-2,-53,27,0)
box('basalt',-53,-22,-2,-17,27,-.82)
stripe('pool',-53,-22,-17,27,-.16)
for(const x of [-43,-29]) {
  ramp(x,8,-17,-22,-.82,.05)
  ramp(x,8,22,27,-.82,.05)
}
for(const x of [-17,-53])for(let y=-22;y<27;y+=4)box('brass',x-.15,y,-.6,x+.15,y+1,.05)
for(const x of [-63.9,63.5])box('basalt',x,-56,0,x+.4,56,1.28)
for(const y of [-56,55.6])box('basalt',-64,y,0,64,y+.4,1.28)

// Runway, twin launch ramps and marked bays.
ramp(0,10,-10,2,0,3.2)
ramp(0,10,26,10,0,2.1)
box('basalt',-5,1.82,0,5,2,3.19)
box('basalt',-5,10,0,5,10.18,2.09)
for(const x of [-6.25,6.1])stripe('paint',x,-55,x+.15,55)
for(let y=-49;y<54;y+=6)if(y<-14||y>26)stripe('paint',-.09,y,.09,y+3)
for(let i=0;i<6;i++)stripe('paint',-4.9,-17+i*.87,4.9,-16.55+i*.87)
for(let x=21;x<52;x+=4)stripe('paint',x,-48,x+.1,-39)
for(let y=-40;y<42;y+=6)stripe('safety',53,y,53.35,y+2)

// Dockside maintenance bays, glazed control room, observation stairs.
for(let i=0;i<3;i++){
  const x=22+10*i
  box('basalt',x,27,0,x+10,28,8)
  for(const a of [x,x+9.5])box('wall',a,15,0,a+.5,27,8)
  box('steel',x,13,7.3,x+10,28,8)
  box('azure',x,14.4,6,x+10,15,7.4)
  box('brass',x+.6,14.1,5.75,x+9.4,14.8,6)
  box('lamp',x+2,14.02,6.7,x+8,14.16,6.84)
  for(let j=0;j<=i;j++)box('paint',x+1+j*.35,14.33,6.2,x+1.17+j*.35,14.41,7.18)
  stripe('paint',x+1.2,5,x+1.32,14)
}
box('wall',31,18,8,42,26,18)
box('steel',29,16,15,44,28,15.45)
box('blue',29.6,16.6,15.45,43.4,27.4,19.1)
for(let x=30;x<44;x+=2)box('steel',x,16.4,15.45,x+.11,16.7,19.12)
box('steel',29,16,19,44,28,19.8)
box('brass',28.95,15.95,19,44.05,28.05,19.15)
for(let j=0;j<40;j++)box('wall',18,1+j*.5,0,21.5,1.5+j*.5,.2*(j+1))
box('brass',18,21,7.72,22.2,24,8)
for(let i=0;i<3;i++)box('steel',35+i*1.6,22,19.8,35.18+i*1.6,22.18,24+i*2)

// Cargo gantry with overhead beams, suspended spreader and crane rails.
for(const x of [-49,-21])for(const y of [31,40]) {
  box('basalt',x-1.6,y-1.3,0,x+1.6,y+1.3,1.25)
  box('brass',x-.77,y-.7,1.25,x+.77,y+.7,19)
  box('steel',x-.9,y-.86,7,x+.9,y+.86,7.45)
  box('steel',x-.9,y-.86,15,x+.9,y+.86,15.45)
}
for(const y of [31,40]){
  box('brass',-57,y-.91,19,-13,y+.91,21)
  box('steel',-57,y-.7,18.55,-13,y+.7,19)
  for(let x=-56;x<-13;x+=2)box('steel',x,y-.5,21,x+.07,y-.41,22)
  box('steel',-57,y-.5,21.9,-13,y-.41,22)
}
box('steel',-37,29,18,-30,42,19.2)
for(const x of [-36.5,-30.5])for(const y of [33,37])box('steel',x,y,9,x+.06,y+.06,18)
box('brass',-37,32,8.35,-30,38,9)
box('blue',-23,29,14,-19,32,17)
for(const [x,y,z,paint] of [[-47,-35,0,'red'],[-46,-32,0,'azure'],[-46,-32,2.8,'red'],[-26,37,0,'red'],
  [-28,34,0,'azure'],[25,-12,0,'azure'],[24,-15,0,'red'],[25,-12,2.8,'red'],[36,-2,0,'red']]) {
  box(paint,x,y,z,x+7.7,y+2.7,z+2.8)
  for(const a of [x,x+7.58])for(const b of [y,y+2.55])box('steel',a-.025,b-.05,z,a+.14,b+.21,z+2.8)
  for(const a of [x+.2,x+7.17])box('paint',a,y-.025,z+2,a+.32,y+.02,z+2.43)
}
for(const x of [-11,56])for(const y of [-46,-22,5,33,51]){
  box('steel',x,y,0,x+.19,y+.19,8.4)
  box('steel',x-.1,y-.2,8.4,x+2,y+.3,8.6)
  box('lamp',x+.5,y-.1,8.3,x+1.9,y+.2,8.39)
  box('brass',x-.1,y-.1,0,x+.29,y+.29,1.3)
}
// The depot sits across the water from the skyline.
for(let i=0;i<84;i++) {
  const a=tau*i/84,r=130+rand()*120
  const x=Math.cos(a)*r,y=Math.sin(a)*r,w=12+rand()*28,h=6+rand()**2*88
  box('towers',x,y,-25,x+w,y+w,h)
  if(h>40)box('towers',x+3,y+3,h,x+w-3,y+w-3,h+8)
}
const out=fileURLToPath(new URL('../../app/src/main/assets/sandbox/pc_arch_dimobox_sandbox.bin',import.meta.url))
const bin=m.finish([0,-28,.065],90)
mkdirSync(dirname(out),{recursive:true})
writeFileSync(out,bin)
console.log('Tideworks',m.vertices,'vertices,',m.triangles,'triangles,',bin.length,'bytes')
