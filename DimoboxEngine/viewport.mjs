import * as T from 'three'
import {OrbitControls} from 'three/addons/controls/OrbitControls.js'
import {TransformControls} from 'three/addons/controls/TransformControls.js'
import {clone} from 'three/addons/utils/SkeletonUtils.js'
import {RoundedBoxGeometry} from 'three/addons/geometries/RoundedBoxGeometry.js'
import {makeWorld} from './spatial.mjs'
const $=id=>document.getElementById(id)
const deg=Math.PI/180
function floorMaterial(){
 const el=document.createElement('canvas');el.width=el.height=512
 const c=el.getContext('2d');c.fillStyle='#353e50';c.fillRect(0,0,512,512)
 for(let x=0;x<512;x+=256)for(let y=0;y<512;y+=256){
  c.strokeStyle='#161d28';c.lineWidth=3;c.strokeRect(x,y,256,256)
  c.strokeStyle='#596170';c.lineWidth=1;c.strokeRect(x+4,y+4,248,248)
  for(const a of [12,244])for(const b of [12,244]){c.fillStyle='#1b2533';c.fillRect(x+a-2,y+b-2,4,4)}
 }
 for(let i=0;i<13000;i++){c.fillStyle=i%2?'#ffffff0d':'#0000001a';c.fillRect(Math.random()*512,Math.random()*512,1+Math.random()*3,1)}
 const map=new T.CanvasTexture(el);map.wrapS=map.wrapT=T.RepeatWrapping;map.repeat.set(18,18);map.colorSpace=T.SRGBColorSpace;map.anisotropy=4
 return new T.MeshStandardMaterial({map,metalness:.27,roughness:.48})
}
export function viewport(hooks){
 const stage=$('stage'),scene=new T.Scene(),camera=new T.PerspectiveCamera(45,1,.08,240)
 const renderer=new T.WebGLRenderer({antialias:true,powerPreference:'high-performance'})
 renderer.toneMapping=T.ACESFilmicToneMapping;renderer.shadowMap.type=T.PCFSoftShadowMap
 const canvas=renderer.domElement
 stage.append(canvas)
 const orbit=new OrbitControls(camera,canvas), gizmo=new TransformControls(camera,canvas),helper=gizmo.getHelper()
 orbit.target.set(0,1.4,0); orbit.maxPolarAngle=Math.PI*.489;orbit.minDistance=1;orbit.maxDistance=105
 const home=()=>{camera.position.set(17,23,26);orbit.target.set(0,1.4,0);orbit.update()}
 home();gizmo.setSize(.75);scene.add(helper)
 const hemi=new T.HemisphereLight(0xddedff,0xa9aed4,1.35)
 scene.background=new T.Color('#1e293b');scene.fog=new T.FogExp2(0x536281,.013)
 const sun=new T.DirectionalLight('#fff0d3',3.2)
 sun.position.set(-16,29,14);sun.castShadow=true
 Object.assign(sun.shadow.camera,{left:-24,right:24,top:24,bottom:-24,near:.5,far:90});sun.shadow.camera.updateProjectionMatrix()
 sun.shadow.bias=-.00015;sun.shadow.normalBias=.023
 scene.add(hemi,sun)
 const floor=new T.Mesh(new T.PlaneGeometry(80,80),floorMaterial());floor.rotation.x=-Math.PI/2;floor.receiveShadow=true
 const grid=new T.GridHelper(80,80,0x829bb4,0x7087a0)
 grid.material.transparent=true;grid.material.opacity=.26;grid.position.y=.008
 scene.add(floor,grid)
 const root=new T.Group();scene.add(root)
 const boxGeo=new RoundedBoxGeometry(1,1,1,1,.035),flat=new T.BoxGeometry()
 const oct=new T.OctahedronGeometry(.335),ring=new T.TorusGeometry(.62,.031,8,48)
 const pointGeo=new T.IcosahedronGeometry(.13,1)
 const mats=new Map()
 function mat(color,unlit=false){
  const key=color+unlit
  if(!mats.has(key))mats.set(key,unlit?new T.MeshBasicMaterial({color,toneMapped:false}):new T.MeshStandardMaterial({color,roughness:.56,metalness:.24}))
  return mats.get(key)
 }
 const mesh=(g,geom,color,x,y,z,w=1,h=1,d=1,lit=true)=>{
  const m=new T.Mesh(geom,mat(color,!lit))
  m.position.set(x,y,z);m.scale.set(w,h,d);m.castShadow=m.receiveShadow=lit;g.add(m);return m
 }
 const box=new T.Box3Helper(new T.Box3(),0xffb255);box.visible=false;scene.add(box)
 const nodes=new Map(),mixers=[],goals=[],lights=[]
 let data,selected,mode='translate',snap=true,game=null,drag=false,down=null
 function place(o,resources){
  const g=new T.Group();g.userData.id=o.id;g.position.set(o.x,o.y,o.z);g.rotation.y=o.yaw*deg
  if(o.type==='box'){
   mesh(g,boxGeo,o.color,0,0,0,o.w,o.h,o.d)
   if(Math.min(o.w,o.h,o.d)>.35){
    mesh(g,boxGeo,'#202838',0,o.h*.405,0,o.w*1.006,Math.min(.12,o.h*.075),o.d*1.006)
    mesh(g,boxGeo,'#283446',0,-o.h*.435,0,o.w*1.012,o.h*.095,o.d*1.012)
    mesh(g,flat,'#ffa85e',0,o.h*.409,.504*o.d,Math.min(.78,o.w*.56),.038,.016,false)
    mesh(g,flat,'#79e1ff',o.w*.504,o.h*.41,0,.014,.038,Math.min(1.2,o.d*.64),false)
    mesh(g,boxGeo,'#65748a',0,o.h*.495,0,o.w*.87,.045,o.d*.84)
   }
  }else if(o.type==='model'){
   const asset=resources.get(o.asset),obj=clone(asset.root)
   obj.scale.set(o.w/asset.size.w,o.h/asset.size.h,o.d/asset.size.d)
   obj.traverse(n=>{if(n.isMesh)n.castShadow=n.receiveShadow=true})
   g.add(obj)
   if(asset.clips[o.clip]){const m=new T.AnimationMixer(obj);m.clipAction(asset.clips[o.clip]).play();mixers.push(m)}
  }else if(o.type==='light'){
   const l=new T.PointLight(o.color,85,11,1.8);g.add(l);lights.push(l)
   const marker=mesh(g,pointGeo,o.color,0,0,0,1,1,1,false);marker.userData.editor=true
  }else{
   const base=mesh(g,ring,o.color,0,-o.y+.04,0,1,1,1,false);base.rotation.x=Math.PI/2
   if(o.type==='goal'){
    const shard=mesh(g,oct,o.color,0,.36,0,1,1.7,1,false)
    goals.push({id:o.id,g,shard})
   }else if(o.type==='spawn'){
    const marker=mesh(g,new T.ConeGeometry(.28,.92,3),o.color,0,-o.y+.19,0,1,1,1,false);marker.rotation.x=-Math.PI/2
    g.userData.editor=true
   }else{
    for(const s of [-1,1]){
     mesh(g,boxGeo,'#33444d',s*1.05,1.4-o.y,0,.31,2.8,.46)
     mesh(g,flat,o.color,s*.91,1.4-o.y,.22,.07,2.75,.075,false)
    }
    mesh(g,boxGeo,o.color,0,2.77-o.y,0,2.16,.11,.31,false)
   }
  }
  g.userData.source=o;root.add(g);nodes.set(o.id,g)
 }
 const size=()=>{
  const w=Math.max(1,stage.clientWidth),h=Math.max(1,stage.clientHeight)
  camera.aspect=w/h;camera.updateProjectionMatrix()
  renderer.setSize(w,h,false)
 }
 new ResizeObserver(size).observe(stage)
 function quality(){
  const q=+$('quality').value
  const az=deg*Number($('angle').value)
  scene.background.set($('sky').value)
  sun.intensity=+$('sun').value;hemi.intensity=+$('ambient').value
  sun.position.set(Math.sin(az)*21,29,Math.cos(az)*21)
  renderer.setPixelRatio(Math.min(window.devicePixelRatio,[.72,1.1,1.7][q]))
  renderer.shadowMap.enabled=$('shadows').checked
  const side=[512,1024,2048][q]
  if(sun.shadow.mapSize.x!==side){sun.shadow.map?.dispose();sun.shadow.map=null;sun.shadow.mapSize.set(side,side)}
  lights.forEach((l,i)=>l.visible=i<[1,4,12][q])
  renderer.toneMappingExposure=+$('exposure').value;scene.fog.density=+$('fog').value
  grid.visible=!game&&$('grid').checked;size()
 }
 const controls=['exposure','fog','quality','grid','shadows','angle','sun','sky','ambient','speed','bob','fov']
 for(const id of controls) $(id).oninput=()=>{quality();hooks.settingsChanged()}
 function settings(values){
  if(values){
   for(const id of controls){
    if(!Object.hasOwn(values,id))continue
    const el=$(id)
    if(el.type==='checkbox') el.checked=Boolean(values[id])
    else if(id!=='quality'||[0,1,2].includes(+values[id]))el.value=values[id]
   }
   quality()
  }
  return Object.fromEntries(controls.map(id=>[id,$(id).type==='checkbox'?$(id).checked:$(id).value]))
 }
 function rebuild(next,res,id){
  gizmo.detach()
  for(const g of root.children) if(g.userData.source.type==='spawn')g.children[1].geometry.dispose()
  root.clear();nodes.clear();goals.length=lights.length=mixers.length=0
  data=next;for(const o of next.objects)place(o,res)
  select(id);quality()
 }
 function select(id){
  selected=id
  const g=nodes.get(id)
  gizmo.detach();box.visible=false
  if(g&&!game){
   gizmo.attach(g);gizmo.setMode(mode)
   box.box.setFromObject(g);box.visible=true
   gizmo.showX=gizmo.showZ=mode!=='rotate'
   gizmo.showY=true
  }
  gizmo.setTranslationSnap(snap?.5:null)
  gizmo.setRotationSnap(snap?15*deg:null)
  gizmo.setScaleSnap(snap?.1:null)
 }
 document.querySelectorAll('[data-transform]').forEach(b=>b.onclick=()=>{
  mode=b.dataset.transform;select(selected)
  for(const el of document.querySelectorAll('[data-transform]'))el.classList.toggle('on',b===el)
 })
 document.querySelector('[data-transform]').click()
 $('snap').onclick=()=>{$('snap').classList.toggle('on',snap=!snap);select(selected)}
 gizmo.addEventListener('dragging-changed',e=>{
  drag=e.value;orbit.enabled=!drag&&!game
  if(drag){down=null;return}
  const g=gizmo.object
  if(!g)return
  const o=g.userData.source,s=g.scale
  const clamp=T.MathUtils.clamp
  hooks.edit(o.id,{x:clamp(g.position.x,-40,40),y:clamp(g.position.y,-40,80),z:clamp(g.position.z,-40,40),
   yaw:g.rotation.y/deg,w:clamp(o.w*Math.abs(s.x),.01,80),h:clamp(o.h*Math.abs(s.y),.01,80),d:clamp(o.d*Math.abs(s.z),.01,80)})
 })
 gizmo.addEventListener('objectChange',()=>{if(gizmo.object)box.box.setFromObject(gizmo.object)})
 const ray=new T.Raycaster()
 canvas.addEventListener('pointerdown',e=>{
  if(game){if(!game.won)canvas.requestPointerLock?.()?.catch(()=>{});return}
  if(!drag&&e.button===0)down=[e.clientX,e.clientY]
 })
 canvas.addEventListener('pointerup',e=>{
  if(game||drag||!down||Math.hypot(e.clientX-down[0],e.clientY-down[1])>4)return
  down=null
  const r=canvas.getBoundingClientRect()
  ray.setFromCamera(new T.Vector2((e.clientX-r.left)/r.width*2-1,1-(e.clientY-r.top)/r.height*2),camera)
  let hit=ray.intersectObjects(root.children,true)[0]?.object
  while(hit&&hit.parent!==root)hit=hit.parent
  hooks.select(hit?.userData.id)
 })
 function focus(){
  const g=nodes.get(selected);if(!g)return
  const dist=Math.max(4,box.box.getSize(new T.Vector3()).length()*1.55)
  camera.position.sub(orbit.target).setLength(dist).add(g.position);orbit.target.copy(g.position);orbit.update()
 }
 $('frame').onclick=focus;$('home').onclick=home
 const keys=new Set(),sticks=new Map()
 const touch={forward:0,right:0}
 canvas.addEventListener('pointerdown',e=>{
  if(!game||e.pointerType!=='touch')return
  canvas.setPointerCapture(e.pointerId)
  sticks.set(e.pointerId,{x:e.clientX,y:e.clientY,move:e.clientX<innerWidth*.45})
 })
 canvas.addEventListener('pointermove',e=>{
  const stick=sticks.get(e.pointerId)
  if(!game||!stick)return
  const dx=e.clientX-stick.x,dy=e.clientY-stick.y
  if(stick.move){touch.forward=T.MathUtils.clamp(-dy/55,-1,1);touch.right=T.MathUtils.clamp(dx/55,-1,1)}
  else{game.yaw-=dx*.006;game.pitch=T.MathUtils.clamp(game.pitch-dy*.006,-1.47,1.47);stick.x=e.clientX;stick.y=e.clientY}
 })
 for(const ev of ['pointerup','pointercancel','lostpointercapture'])canvas.addEventListener(ev,e=>{
  if(sticks.get(e.pointerId)?.move)touch.forward=touch.right=0
  sticks.delete(e.pointerId)
 })
 function stop(){
  if(!game)return
  if(document.pointerLockElement)document.exitPointerLock()
  document.body.classList.remove('playing');$('hud').hidden=true
  camera.position.copy(game.last);camera.fov=45;orbit.target.copy(game.target)
  orbit.enabled=true;orbit.update();keys.clear()
  game=null;root.traverse(n=>{if(n.userData.editor)n.visible=true})
  goals.forEach(({g})=>g.visible=true);quality();select(selected)
  if(hooks.standalone)start()
 }
 function start(){
  const spawn=data.objects.find(o=>o.type==='spawn'),world=makeWorld(data)
  if(!spawn||world.blocked(spawn.x,spawn.z)||!data.objects.some(o=>o.type==='exit'))throw Error('Нужны свободный старт и выход')
  game={world,last:camera.position.clone(),target:orbit.target.clone(),x:spawn.x,z:spawn.z,yaw:spawn.yaw*deg,pitch:0,t:0,won:false}
  keys.clear();orbit.enabled=false;gizmo.detach();box.visible=false;$('msg').hidden=true
  touch.forward=touch.right=0;sticks.clear()
  camera.fov=+$('fov').value;document.body.classList.add('playing');$('hud').hidden=false
  if(navigator.maxTouchPoints)$('help').textContent='Слева движение · справа обзор'
  $('back').textContent=hooks.standalone?'Заново':'В редактор'
  root.traverse(n=>{if(n.userData.editor)n.visible=false});quality();tick(0)
 }
 $('back').onclick=stop
 addEventListener('keydown',e=>{
  if(game){keys.add(e.code);if(e.code==='Escape')stop()}
  else if(e.code==='KeyF'&&!/INPUT|TEXTAREA/.test(e.target.tagName))focus()
 })
 addEventListener('keyup',e=>keys.delete(e.code));addEventListener('blur',()=>keys.clear())
 addEventListener('mousemove',e=>{
  if(!game||game.won||document.pointerLockElement!==canvas&&!(e.buttons&1))return
  game.yaw-=e.movementX*.002;game.pitch=T.MathUtils.clamp(game.pitch-e.movementY*.002,-1.47,1.47)
 })
 function tick(dt){
  const p=game;if(p.won)return
  const pressed=k=>Number(keys.has(k))
  p.t+=dt;p.yaw+=(pressed('ArrowLeft')-pressed('ArrowRight'))*dt*2
  const f=pressed('KeyW')-pressed('KeyS')+pressed('ArrowUp')-pressed('ArrowDown')+touch.forward,r=pressed('KeyD')-pressed('KeyA')+touch.right
  const s=Math.sin(p.yaw),c=Math.cos(p.yaw),v=dt*Number($('speed').value)*(keys.has('ShiftLeft')?1.7:1)/Math.max(1,Math.hypot(f,r))
  const ox=p.x,oz=p.z
  Object.assign(p,p.world.move(p.x,p.z,(r*c-f*s)*v,(-r*s-f*c)*v))
  const dist=Math.hypot(p.x-ox,p.z-oz)
  p.step=(p.step||0)+dist*2.9
  p.lift=T.MathUtils.lerp(p.lift||0,dist>0?Math.sin(p.step)*Number($('bob').value):0,Math.min(1,dt*22))
  camera.position.set(p.x,1.62+p.lift,p.z);camera.rotation.set(p.pitch,p.yaw,0,'YXZ')
  const near=pos=>Math.hypot(p.x-pos.x,p.z-pos.z)<=1
  for(const {g} of goals)if(near(g.position))g.visible=false
  const n=goals.filter(a=>a.g.visible).length
  if(!n&&data.objects.some(o=>o.type==='exit'&&near(o))){
   p.won=true;if(document.pointerLockElement)document.exitPointerLock()
  }
  $('mission').textContent=(p.won?'Маршрут пройден':n?'Соберите ядра    '+(goals.length-n)+' / '+goals.length:'Найдите зелёный шлюз')+'   ·   '+p.t.toFixed(1)+' c'
 }
 let last=0,count=0,time=0
 function render(t){
  const dt=Math.max(0,Math.min(.08,(t-last)*.001));last=t
  for(const {shard} of goals){shard.rotation.y=t*.0015;shard.position.y=.36+.1*Math.sin(t*.002)}
  for(const m of mixers)m.update(dt)
  if(game)tick(dt)
  renderer.render(scene,camera)
  count++
  if(t-time>800){$('perf').textContent=Math.round(1000*count/(t-time))+' FPS   /   '+renderer.info.render.triangles.toLocaleString('ru')+' трис';count=0;time=t}
  requestAnimationFrame(render)
 }
 requestAnimationFrame(render)
 return {rebuild,select,start,focus,home,settings,playing:()=>!!game,center:()=>orbit.target.clone(),image:()=>{
  renderer.render(scene,camera)
  const c=document.createElement('canvas');c.width=Math.min(900,canvas.width);c.height=Math.round(canvas.height*c.width/canvas.width)
  c.getContext('2d').drawImage(canvas,0,0,c.width,c.height)
  return c.toDataURL('image/jpeg',.84)
 }}
}
