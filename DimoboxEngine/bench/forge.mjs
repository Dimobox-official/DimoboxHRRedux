import * as T from 'three'
import {RoundedBoxGeometry} from 'three/addons/geometries/RoundedBoxGeometry.js'
import {Reflector} from 'three/addons/objects/Reflector.js'
import deck from '../Materials/Deck_Color.png'
import normal from '../Materials/Deck_NormalGL.png'
import orm from '../Materials/Deck_ORM.png'
import steel from '../Materials/Steel_Color.png'
import oxide from '../Materials/Oxide_Color.png'
const TAU=Math.PI*2
export function create(scene,camera,renderer,q){
 let seed=38157
 const rnd=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296)
 const {sin,cos}=Math
 const group=(parent,x=0,y=0,z=0)=>{const a=new T.Group();a.position.set(x,y,z);parent.add(a);return a}
 const loader=new T.TextureLoader()
 function texture(url,scale=1,srgb=true){
  const t=loader.load(url);t.wrapS=t.wrapT=T.RepeatWrapping;t.repeat.setScalar(scale)
  t.colorSpace=srgb?T.SRGBColorSpace:T.NoColorSpace;t.anisotropy=[1,4,8][q];return t
 }
 const plate=new T.MeshStandardMaterial({map:texture(deck,5),normalMap:texture(normal,5,false),
  normalScale:new T.Vector2(.32,.32),metalness:.65,roughness:.72,roughnessMap:texture(orm,5,false)})
 const brushed=new T.MeshStandardMaterial({map:texture(steel),roughness:.44,metalness:.54})
 const rust=new T.MeshStandardMaterial({map:texture(oxide),roughness:.69,metalness:.49})
 const paint=(color,metalness=.37)=>new T.MeshStandardMaterial({color,metalness,roughness:.38})
 const emissive=color=>new T.MeshBasicMaterial({color,toneMapped:false})
 const cream=paint(0xdfdfce),orange=paint(0xf36820),dark=paint(0x171f27,.71),trim=paint(0x47535c)
 const white=emissive(0xd2fbff),cyan=emissive(0x32e6ff),red=emissive(0xff5d2f),gold=emissive(0xffc763)
 const cube=new T.BoxGeometry(),shell=new RoundedBoxGeometry(1,1,1,2,.095),drum=new T.CylinderGeometry(1,1,1,24)
 function put(p,geom,m,x,y,z,w=1,h=1,d=1){
  const a=new T.Mesh(geom,m);a.position.set(x,y,z);a.scale.set(w,h,d)
  a.castShadow=a.receiveShadow=!!q&&!m.isMeshBasicMaterial;p.add(a);return a
 }
 const box=(p,m,...a)=>put(p,cube,m,...a),panel=(p,m,...a)=>put(p,shell,m,...a)
 const cylinder=(p,m,x,y,z,r,h)=>put(p,drum,m,x,y,z,r,h,r)
 const light=(p,color,x,y,z,i,d=15)=>{const a=new T.PointLight(color,i,d,1.8);a.position.set(x,y,z);p.add(a);return a}
 function glowMap(){
  const c=document.createElement('canvas');c.width=c.height=128
  const ctx=c.getContext('2d'),g=ctx.createRadialGradient(64,64,0,64,64,64)
  for(const [x,a] of [[0,1],[.12,.62],[.32,.19],[.62,.038],[1,0]])g.addColorStop(x,'rgba(255,255,255,'+a+')')
  ctx.fillStyle=g;ctx.fillRect(0,0,128,128);return new T.CanvasTexture(c)
 }
 const halo=glowMap()
 function glow(p,x,y,z,w,h,color,amount=.6){
  const v=new T.Sprite(new T.SpriteMaterial({map:halo,color,opacity:amount,transparent:true,blending:T.AdditiveBlending,depthWrite:false}))
  v.position.set(x,y,z);v.scale.set(w,h,1);p.add(v);return v
 }
 scene.background=new T.Color(0x080f1c);scene.fog=new T.FogExp2(0x243241,.032)
 renderer.toneMappingExposure=1.3
 scene.add(new T.HemisphereLight(0xd8efff,0x714330,1.0))
 const key=new T.DirectionalLight(0xc5efff,3.8);key.position.set(6,14,9);key.castShadow=!!q
 key.shadow.mapSize.setScalar(q===2?2048:1024);key.shadow.normalBias=.018
 Object.assign(key.shadow.camera,{left:-14,right:14,top:14,bottom:-14,near:.1,far:65});key.shadow.camera.updateProjectionMatrix();scene.add(key)
 box(scene,plate,0,-.12,0,36,.24,42)
 if(q){
  const mirror=new Reflector(new T.PlaneGeometry(34,40),{color:0x878e9e,clipBias:.004,textureWidth:q===2?1024:512,textureHeight:q===2?512:256,multisample:0})
  mirror.rotation.x=-Math.PI/2;mirror.position.y=.008;mirror.material.transparent=true;mirror.material.depthWrite=false
  mirror.material.fragmentShader=mirror.material.fragmentShader.replace(/gl_FragColor\s*=\s*vec4\((.*),\s*1\.0\s*\);/,'gl_FragColor = vec4($1, 0.21);')
  scene.add(mirror)
 }
 // Service hall, rails and lights
 const staticItems=new Map()
 const addPart=(mat,x,y,z,w,h,d,angle=0)=>{
  const o=new T.Object3D();o.position.set(x,y,z);o.scale.set(w,h,d);o.rotation.z=angle;o.updateMatrix()
  if(!staticItems.has(mat))staticItems.set(mat,[])
  staticItems.get(mat).push(o.matrix)
 }
 for(const s of [-1,1]){
  addPart(dark,s*13,7,0,1,15,45)
  for(let z=-20;z<20;z+=4){
   addPart(brushed,s*11,6,z,.82,13,.83);addPart(rust,s*9,10,z,.42,7,.6,s*.86)
   addPart(dark,s*10,4,z,4.2,.35,4);addPart(trim,s*8.15,4.6,z,.1,1,.11)
   for(let j=0;j<3;j++)addPart(brushed,s*8.15,4.37+j*.34,z,.07,.07,4)
   addPart(z%8?cyan:gold,s*8,3.77,z,.1,.085,3.32)
   for(let k=0;k<8;k++)addPart(k%2?dark:orange,s*7.9,4,z-1.75+k*.5,.15,.25,.49)
   for(let k=0;k<4;k++)addPart(k%2?dark:trim,s*(8.4+k*.55),1.85,z+.73,.46,3.6,.6)
   addPart(orange,s*2.85,.024,z,.12,.02,3.65)
   for(let j=0;j<5;j++)addPart(trim,s*(3.25+j*.65),.027,z,.045,.02,3.82)
   addPart(white,s*4,11.8,z,.25,.14,3.4)
   if(z%8===0)glow(scene,s*7.7,3.8,z,4,1.5,0xff8844)
  }
  for(let i=0;i<34;i++){
   const k=rnd()*.55+.08
   addPart(i%3?rust:brushed,s*(3.6+rnd()*3.5),k*.5,-12+23*rnd(),k,k,.5*k,rnd())
  }
 }
 for(let z=-20;z<19;z+=4)addPart(brushed,0,12.4,z,22,.55,.73)
 for(let z of [-19,19]){
  addPart(dark,0,7,z,32,14,.2)
  for(let x=-12;x<=12;x+=2){addPart(trim,x,5,z*.984,1.9,9.5,.42);addPart(cyan,x,7,z*.969,.08,4,.09)}
 }
 for(const [m,matrices] of staticItems){
  const a=new T.InstancedMesh(cube,m,matrices.length);matrices.forEach((v,i)=>a.setMatrixAt(i,v));a.receiveShadow=true;scene.add(a)
 }
 // Annular induction system
 const rings=[]
 for(let j=0;j<3;j++){
  const g=group(scene,0,5.1,-10),r=3+j*.99
  put(g,new T.TorusGeometry(r,.25,12,100),brushed,0,0,0)
  put(g,new T.TorusGeometry(r-.17,.057,8,128),j===1?gold:cyan,0,0,.24)
  for(let k=0;k<18;k++){
   let a=TAU*k/18
   const frame=group(g,cos(a)*r,sin(a)*r,0);frame.rotation.z=a
   box(frame,k%3?trim:cream,0,0,0,.57,.45,.72)
   box(frame,k%3?cyan:gold,0,0,.365,.36,.078,.018)
  }
  rings.push(g)
 }
 light(scene,0x46c9ff,0,4,-7,360,15)
 glow(scene,0,4,-9,20,19,0x35b9ff,.51)
 // Jointed industrial inspection unit
 const mech=group(scene),body=group(mech,0,3.5,0)
 panel(body,dark,0,0,0,2.7,1.72,1.95)
 panel(body,orange,0,.28,.05,2.98,1.43,2.03)
 panel(body,cream,0,.31,1,2.24,1.04,.24)
 for(let k=-4;k<=4;k++)box(body,dark,k*.157,.34,1.126,.082,.42,.03)
 panel(body,trim,0,-.6,.23,1.65,.53,1.72)
 const head=group(body,0,1.38,.23)
 cylinder(head,brushed,0,-.46,0,.45,.52)
 panel(head,cream,0,0,0,1.86,.97,1.28)
 panel(head,dark,0,.01,.58,1.68,.64,.34)
 panel(head,cyan,0,.02,.757,1.19,.125,.047)
 glow(head,0,.02,.82,2.7,1.2,0x43faff,.99)
 const limbs=[]
 for(const s of [-1,1]){
  const arm=group(body,s*1.67,.42,0)
  panel(arm,cream,0,0,0,.98,1.07,1.52)
  box(arm,orange,0,.08,.77,.71,.18,.04)
  cylinder(arm,dark,0,-1.03,0,.26,1.43)
  panel(arm,orange,0,-1.56,.31,.81,1.17,1.1).rotation.x=-.44
  panel(arm,brushed,0,-2.16,.63,.64,.51,.73)
  for(const a of [-1,1])box(arm,dark,.24*a,-2.46,.75,.12,.47,.3).rotation.z=a*.17
  const hip=group(mech,s*.78,3,0),knee=group(hip,0,-1.32,0),ankle=group(knee,0,-1.32,0)
  for(const joint of [hip,knee]){
   cylinder(joint,trim,0,0,0,.42,1.12).rotation.z=Math.PI/2
   cylinder(joint,orange,s*.57,0,0,.29,.12).rotation.z=Math.PI/2
   cylinder(joint,brushed,0,-.68,0,.27,1.28)
   panel(joint,joint===hip?cream:orange,0,-.68,.21,.92,.93,.8)
   box(joint,trim,0,-.71,.625,.78,.08,.015)
  }
  panel(ankle,dark,0,-.1,.22,1.14,.36,1.8)
  panel(ankle,brushed,0,.07,.42,1.08,.38,1.2)
  box(ankle,gold,0,.12,1.024,.59,.056,.04)
  limbs.push({hip,knee,ankle,arm,s})
 }
 // Fire volumes, smoke and rising sparks.
 const fires=[]
 for(const [x,z] of [[-5,-2],[5,-5],[-5,7],[6,9]]){
  const p=group(scene,x,0,z),flame=[]
  glow(p,0,1.25,0,7,6,0xff5e12,.9)
  const l=light(p,0xff5a12,0,1.42,0,74)
  for(let j=0;j<(q?60:25);j++){
   const a=glow(p,0,0,0,1,1,j%3?0xff6911:0xffcf46,.93)
   flame.push([a,rnd(),rnd()*2-1,rnd()*2-1])
  }
  fires.push({p,flame,l})
 }
 const n=[1200,4800,12500][q],positions=new Float32Array(n*3)
 const seeds=Array.from({length:n},()=>[rnd(),rnd(),rnd(),rnd()])
 const emitter=new T.BufferGeometry();emitter.setAttribute('position',new T.BufferAttribute(positions,3))
 const sparks=new T.Points(emitter,new T.PointsMaterial({color:0xff9045,size:.057,map:halo,transparent:true,depthWrite:false,blending:T.AdditiveBlending}));sparks.frustumCulled=false;scene.add(sparks)
 return t=>{
  const a=t*TAU/30,step=12*a
  mech.position.z=2.65*sin(a*2)
  body.position.y=3.48+.069*cos(2*step);body.rotation.y=.095*sin(step)
  head.rotation.y=.62*sin(a*4);head.rotation.z=.067*cos(3*a)
  for(const {hip,knee,ankle,arm,s} of limbs){
   const b=step+(s<0?Math.PI:0)
   const z=.52*sin(b),y=2.58-.36*Math.max(0,cos(b))
   const bend=Math.acos(Math.min(1,Math.hypot(y,z)/2.64))
   hip.position.y=.28+y+.36*Math.max(0,cos(b))
   hip.rotation.x=-Math.atan2(z,y)-bend;knee.rotation.x=2*bend
   ankle.rotation.x=-knee.rotation.x-hip.rotation.x
   arm.rotation.x=.27*sin(b);arm.rotation.z=.09*s
  }
  rings.forEach((g,i)=>{g.rotation.z=a*(2*i+1)*(i%2?-1:1);g.rotation.y=.34*sin(3*a+i)})
  for(const {flame,l} of fires){
   l.intensity=92+12*sin(15*t)+4*sin(37*t)
   for(const [o,u,x,z] of flame){
    const k=(t*(.82+.24*z)+u)%1
    o.position.set(x*(1-k)*1.25+.31*sin(9*t+x*12)*k,.3+k*(2.5+x),z*.7+k*.34)
    o.scale.set(1.67-k*1.26,2.63-k*1.1,1)
    o.material.opacity=(1-k)*.9;o.material.color.setRGB(1,.12+.46*(1-k)**3,.019)
   }
  }
  for(let i=0;i<n;i++){
   const [u,v,w,r]=seeds[i],p=fires[i%4].p.position,k=(u+t*(.21+.28*w))%1
   positions[i*3]=p.x+3*(v-.5)+k*sin(t*1.4+r*21)*2
   positions[i*3+1]=k*(3+6*v);positions[i*3+2]=p.z+3*(w-.5)+k*cos(t+r*25)
  }
  emitter.attributes.position.needsUpdate=true
  camera.position.set(6.6*sin(a*2),1.44+1.9*(1-cos(a*3)),mech.position.z+9.1+2.55*cos(2*a))
  camera.lookAt(0,2.92+.19*cos(2*a),mech.position.z-.2)
 }
}
