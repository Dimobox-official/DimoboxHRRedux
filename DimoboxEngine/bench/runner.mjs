import * as T from 'three'
import {create} from 'BENCH_SCENE'
const $=id=>document.getElementById(id)
const query=new URLSearchParams(location.search)
const q=['0','1','2'].includes(query.get('q'))?+query.get('q'):1
const sizes=[[960,540],[1280,720],[1920,1080]]
const [w,h]=sizes[q],names=['Экономия','Баланс','Высокое']
const n=Number(document.body.dataset.n),fire=n===1&&query.has('fire')
const renderer=new T.WebGLRenderer({antialias:q>0,powerPreference:'high-performance'})
renderer.setSize(w,h,false);renderer.toneMapping=T.ACESFilmicToneMapping;renderer.toneMappingExposure=1.1
renderer.shadowMap.enabled=q>0;renderer.shadowMap.type=T.PCFSoftShadowMap;renderer.info.autoReset=false
document.body.prepend(renderer.domElement)
const scene=new T.Scene(),camera=new T.PerspectiveCamera(57,16/9,.09,380)
const gl=renderer.getContext(),ext=gl.getExtension('WEBGL_debug_renderer_info')
const gpu=gl.getParameter(ext?.UNMASKED_RENDERER_WEBGL??gl.RENDERER)
$('device').textContent=gpu.slice(0,115)
$('quality').selectedIndex=q
$('quality').onchange=()=>{query.set('q',$('quality').selectedIndex);location.search=query}
$('fire').hidden=n!==1;$('fire').textContent=fire?'Без пожара':'Пожар'
$('fire').onclick=()=>{if(fire)query.delete('fire');else query.set('fire','1');location.search=query.toString()||'?q='+q}
$('retry').onclick=()=>location.reload()
$('mode').textContent=w+' × '+h+'   /   '+names[q]
let failed=false
renderer.debug.onShaderError=(gl,p,vs,fs)=>{
 failed=true
 const log=[gl.getShaderInfoLog(vs),gl.getShaderInfoLog(fs),gl.getProgramInfoLog(p)].filter(Boolean).join('\n')
 $('note').textContent='Ошибка компиляции шейдера';console.error(log)
}
const tick=create(scene,camera,renderer,q,fire),hist=[],graph=$('graph').getContext('2d')
let last,start,frames=0,interval=0,report,time=0,warm=0,frozen=false
const preview=query.has('preview')?Math.max(0,+query.get('preview')||0):null
const drawChart=()=>{
 graph.clearRect(0,0,320,48)
 const list=hist.slice(-160)
 for(let i=0;i<list.length;i++){
  const ms=list[i],size=Math.min(48,ms*.7)
  graph.fillStyle=ms>34?'#fb9972':'#82e0cd'
  graph.fillRect(2*i,48-size,1.5,size)
 }
}
function finish(){
 const sorted=hist.slice().sort((a,b)=>a-b)
 const pct=x=>sorted[Math.max(0,Math.ceil(x*sorted.length)-1)]
 const round=x=>Math.round(x*100)/100
 report={scene:document.title,variant:fire?'fire':'default',quality:names[q],width:w,height:h,gpu,seconds:round(time),
 frames:sorted.length,avgFps:round(sorted.length/time),p50ms:round(pct(.5)),p95ms:round(pct(.95)),p99ms:round(pct(.99)),
 slowestOnePercentFps:round(1000/(sorted.slice(-Math.ceil(sorted.length*.01)).reduce((a,b)=>a+b)/Math.ceil(sorted.length*.01))),
 frameTimesMs:hist.map(round)}
 $('note').textContent='Готово · '+report.avgFps+' FPS в среднем   /   1% low '+report.slowestOnePercentFps+' FPS   /   P95 '+report.p95ms+' мс'
 $('download').hidden=false
 $('download').onclick=()=>{
  const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([JSON.stringify(report)],{type:'application/json'}))
  a.download='dimobox-'+n+'-'+q+'.json';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),3000)
 }
}
addEventListener('keydown',e=>{if(e.code==='KeyH')document.body.classList.toggle('clean');if(e.code==='KeyR')location.reload()})
document.addEventListener('visibilitychange',()=>{last=undefined;frozen=document.hidden})
function render(now){
 requestAnimationFrame(render)
 if(frozen||failed)return
 const ms=last==null?0:Math.max(now-last,0);last=now
 if(warm<2500){warm+=ms;$('note').textContent='Прогрев · '+Math.round(Math.min(warm/25,100))+'%'}
 else if(!report&&ms>0&&preview===null){
  time+=ms/1000;hist.push(ms)
  $('note').textContent='Измерение   '+Math.min(30,time).toFixed(1)+' / 30 с'
  $('progress').style.width=Math.min(100,time/30*100)+'%'
  if(time>=30)finish()
 }
 if(preview!==null)$('note').textContent='Предпросмотр'
 const t=preview??(report?time+=ms/1000:time)
 tick(t,Math.min(.08,ms/1000));renderer.info.reset();renderer.render(scene,camera)
 if(!start)start=now
 frames++
 if(now-start>=500){
  $('fps').textContent=Math.round(frames*1000/(now-start))
  $('draw').textContent=renderer.info.render.calls.toLocaleString('ru')+' вызовов   /   '+renderer.info.render.triangles.toLocaleString('ru')+' трис'
  start=now;frames=0;drawChart()
 }
 document.body.dataset.ready='1'
}
requestAnimationFrame(render)
