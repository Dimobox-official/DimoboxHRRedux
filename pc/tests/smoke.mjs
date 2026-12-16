import {cpSync,existsSync,mkdirSync,readFileSync,readdirSync,writeFileSync} from 'node:fs'
import {spawn} from 'node:child_process'
import {fileURLToPath} from 'node:url'
import {resolve} from 'node:path'
process.chdir(fileURLToPath(new URL('../',import.meta.url)))
const cwd=resolve('build-clang','smoke-'+Date.now())
mkdirSync(cwd,{recursive:true})
console.log(cwd)
const x86=process.env.HR_TEST_X86==='1'
const pack=x86?'DimoboxHRRedux_x86':'DimoboxHRRedux_PC'
for(const name of x86 ? ['DimoboxHRRedux.exe','assets'] : ['DimoboxHRRedux.exe','openxr_loader.dll','assets'])
 cpSync('../release_beta42/'+pack+'/'+name,cwd+'/'+name,{recursive:true})
const maps=process.argv.slice(2)
if(!maps.length) maps.push('mid1','level2','dlc1_junkyard','level11','dlc1_crusher','dlc1_boss_arena','low3','low3b','low4','mid3','dlc1_factory','dlc1_factory_inside','dlc0_hall_surv','dlc0_pad_surv','dlc1_boss_arena_surv','dlc1_factory_inside_surv')
const results=[]
for(const [i,map] of maps.entries()){
 if(!/^[a-z0-9_]+$/.test(map)) throw Error('Map ID')
 const preset=process.env.HR_PRESET||['rain','rain','eco','high','balanced'][i%5]
 const start=Date.now()
 const exit=await new Promise((ok,fail)=>{
   const p=spawn(cwd+'/DimoboxHRRedux.exe',['-window','+map',map],{cwd,windowsHide:true,timeout:240000,stdio:'ignore',env:{...process.env,HR_PRESET:preset,HR_AUDIT:'1',HR_SMOKE:'1',HR_SCRIPTLOG:'1'}})
   p.on('error',fail);p.on('close',ok)
 })
 const s=readFileSync(cwd+'/hrpc.log','utf8')
 writeFileSync(cwd+'/'+map+'.log',s)
 if(existsSync(cwd+'/shots/smoke.bmp') && s.includes('smoke: game ready')) cpSync(cwd+'/shots/smoke.bmp',cwd+'/'+map+'.bmp')
 const audit=s.match(/^scene audit: ok (\d+)\/(\d+) objects, (\d+) ms: (.+)$/m)
 let objects=0
 if(audit){
   const lines=readFileSync(audit[4],'utf8').trim().split('\n').map(l=>JSON.parse(l))
   objects=lines.length-1
   if(objects!==Number(audit[1]) || objects!==lines[0].entities || !lines[0].map.includes('/'+map+'/')) throw Error(map+' JSONL mismatch')
 }
 const result={map,preset,seconds:Math.round((Date.now()-start)/100)/10,exit,objects,ms:+audit?.[3],status:s.match(/^smoke:.+$/m)?.[0],audit:s.match(/^audit: кнопок.+$/m)?.[0],shaders:s.match(/^(shader:|link:|.*FBO не готов).+$/gm)||[],paths:s.match(/^audit: рёбер.+$/m)?.[0]}
 result.status=s.match(/^smoke: game ready,.+$/m)?.[0]
 result.ok=!!(exit===0&&objects&&result.status?.includes('GL=0,')&&!result.shaders.length)
 if(process.env.HR_TEST_UI==='power'&&map==='level2'){
   result.circuits=s.match(/^circuit test:.+$/m)?.[0]
   result.ok=result.ok&&result.circuits==='circuit test: motors=7 gates=7 fields=4 rays=12 wires=2 faults=0'
 }
 if(process.env.HR_TEST_UI==='terminal'&&map==='level2'){
   result.screen=s.match(/^terminal pick:.+$/m)?.[0]
   result.ok=result.ok&&result.screen?.includes('center=1 mapped=1')&&s.includes('clips=7/7')&&s.includes('anim=option_3')&&s.includes('terminal mesh: 560 triangles')
 }
 if(process.env.HR_TEST_UI==='story'&&map==='level2'){
   result.ok=result.ok&&s.includes('cln2=1 mech=1')
 }
 const ui=process.env.HR_TEST_UI
 if(ui==='drive'){
   result.drive=s.match(/^drive test: vehicle=.+$/gm)||[]
   result.ok&&=s.includes('drive test: passed=3/3')&&result.drive.length===3&&result.drive.every(x=>x.endsWith('ok=1'))
 }
 if(ui==='weather'){
   result.weather=s.match(/^weather test: .+$/m)?.[0]
   result.ok&&=!!result.weather?.endsWith('ok=1')
 }
 const cargoFixture=['level2','low3','dlc1_junkyard','dlc1_factory_inside'].includes(map)
 if(['inventory','cargo','physics'].includes(ui)){
   const detail=s.split(/\r?\n/).find(line=>line.startsWith(ui+' test: '))
   result[ui]=detail
   if(ui==='inventory')result.ok&&=detail==='inventory test: single=1 reload=1 complete=1 persisted=1'
   if(ui==='physics')result.ok&&=detail==='physics test: fall=1 stack=1 jump=1 wake=1 tip=1 roll=1 stop=1 push=1 faults=0'
   if(ui==='cargo'){
     result.ok&&=!!detail?.endsWith('faults=0')
     if(cargoFixture)result.ok&&=detail.includes('tested=5/5 boxJump=1 barrelJump=1 broke=1 woke=1 impulse=1')
   }
 }
 if(ui==='power'){
   result.mechanisms=s.match(/^(?:press|wagon|circuit|switch) test:.+$/gm)||[]
   result.ok&&=result.mechanisms.length>0&&result.mechanisms.every(line=>line.endsWith('faults=0'))
   if(map==='dlc1_factory_inside')result.ok&&=s.includes('press test: closed=6 open=6 robot=1 player=1 god=1 faults=0')
   if(map==='dlc1_junkyard')result.ok&&=s.includes('wagon test: lift')
 }
 if(ui==='sandbox'){
   result.sandbox=s.match(/^sandbox test:.+$/m)?.[0]
   result.ok&&=/grab=1 fixed=1 remove=1 vehicle=1 left=1 view=[01] rain=1 unlock=1/.test(result.sandbox)
   if(process.env.HR_TEST_LOCAL_ASSETS==='1')result.ok&&=result.sandbox.includes('view=1')
   result.spawn=s.match(/^sandbox spawn:.+$/m)?.[0]
   result.ok&&=result.spawn==='sandbox spawn: robots=6 pickups=3 god=1 ammo=1 off=1'&&s.includes('sandbox target: rgba8=1')
 }
 if(ui==='checkpoint'){
   result.checkpoint=s.match(/^test checkpoint:.+$/m)?.[0]
   result.ok&&=/fired=1 restored=1 rejected=1/.test(result.checkpoint)
   if(cargoFixture)result.ok&&=/^checkpoint cargo: .+ restored=1$/m.test(s)
 }
 if(ui==='death')result.ok&&=s.includes('death test: restart=1 GL=0')
 if(ui==='resume')result.ok&&=s.includes('resume menu: saved=1 picked=0')&&s.includes('checkpoint: resumed chapter=')&&s.includes('resume test: health=47.0 ok=1')
 if(ui==='route'){
   result.route=s.match(/^route: .+$/m)?.[0]
   result.walk=s.match(/^route test: .+$/m)?.[0]
   result.ok&&=/status=LINKED /.test(result.route)&&/status=MOVED .*replay=1/.test(result.walk)
 }
 // At the outdoor factory spawn the steps are west, at the indoor spawn
 // gate 03 is west. Both original markers are close to a quarter turn.
 if(map==='dlc1_factory'||map==='dlc1_factory_inside'){
   result.heading=Number(s.match(/^start point .+ yaw (-?[\d.]+)/m)?.[1])
   result.ok&&=Math.cos(result.heading*Math.PI/180)<-.99
 }
 if(ui==='factory'){
   const inside=map==='dlc1_factory_inside'
   result.gate=s.match(/^test factory: inside=.+$/m)?.[0]
   result.ok&&=!!(result.gate?.startsWith('test factory: inside='+Number(inside)+' ')&&
     result.gate.endsWith(' open=1')&&(inside||s.includes('test factory: use=1 active=1 locked=0')))
 }
 if(ui==='survival'){
   result.wave=s.match(/^smoke: survival .+$/m)?.[0]
   result.ok&&=/^smoke: survival firstLive=[1-9]\d* completed=1 missing=0 score=[1-9]\d* secondLive=[1-9]/.test(result.wave)
 }
 if(ui==='switch'){
   result.ok&&=['level2','low3','mid3','level2'].every((name,i)=>s.includes('test switch: step='+i+' map='+name+' GL=0'))
 }
 if(ui==='novak') result.ok&&=['spawn ok=1 actors=2','midway ok=1 run=1 clip=1','complete ok=1 actors=0'].every(k=>s.includes('test novak '+k))
 if(ui==='gorilla'||ui==='emp') result.ok&&=[0,1,2,3].every(i=>s.includes('test '+ui+' phase='+i+' ok=1'))
 if(ui==='objectives'&&map==='level2') result.ok&&=s.includes('smoke: objectives visible title=level2_m1 status=1')
 result.arch=x86?'x86':'x64'
 result.textures=s.match(/^texture quality: .*$/mg)?.at(-1)
 result.graphics=s.match(/^контекст: .+$/m)?.[0]
 result.scripts=s.match(/^scripts: actions=.+$/m)?.[0]
 if(!result.ok)process.exitCode=1
 results.push(result)
 writeFileSync(cwd+'/summary.json',JSON.stringify(results,null,2))
 console.log(JSON.stringify(result))
}
