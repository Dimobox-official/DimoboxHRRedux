import {normalize,template,context,titles,changes,legacy} from './core.mjs'
import {importAsset} from './importer.mjs'
import {convertModel,extensions} from './assimp.mjs'
import {encodeModel,decodeModel} from './model.mjs'
import {report} from './logs.mjs'
import {viewport} from './viewport.mjs'
const $=id=>document.getElementById(id)
const initial=JSON.parse($('pack').textContent)
const standalone=!!initial
const source=standalone?'':'<!doctype html>'+document.documentElement.outerHTML
const resources=new Map(),assets=new Map(),past=[],future=[]
let scene=template(),selected='s2',revision='',candidate,providers={},timer,logText='',link=false,syncTimer,dirty=false
const random=()=>crypto.randomUUID()
const icons={box:'▣',spawn:'➤',goal:'◆',exit:'⛩',light:'☼',model:'⬡'}
function notify(message){
 $('msg').hidden=false;$('msg').textContent=String(message);clearTimeout(timer)
 timer=setTimeout(()=>$('msg').hidden=true,4800)
}
const fail=e=>{notify(e.message||e);$('status').textContent='Ошибка · '+String(e.message||e).slice(0,120)}
const safe=fn=>(...args)=>{try{Promise.resolve(fn(...args)).catch(fail)}catch(e){fail(e)}}
function button(title,fn){const b=document.createElement('button');b.textContent=title;b.onclick=safe(fn);return b}
function dom(tag,parent,text){
 const e=document.createElement(tag);parent.append(e);if(text!=null)e.textContent=text;return e
}
const view=viewport({select,edit:safe(edit),standalone,settingsChanged:()=>{dirty=true}})
const current=()=>scene.objects.find(o=>o.id===selected)
const assetIds=()=>new Set(scene.objects.filter(o=>o.type==='model').map(o=>o.asset))
function snapshot(){return context(scene,revision,Array.from(assetIds(),id=>({id,...resources.get(id).info})),selected)}
function packed(){return {...scene,version:1,settings:view.settings(),assets:Object.fromEntries(Array.from(assetIds(),id=>[id,assets.get(id)]))}}
function save(name,text,type='application/json'){
 const url=URL.createObjectURL(new Blob([text],{type}))
 const a=document.createElement('a');a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),20000)
}
function validate(next){
 const valid=normalize(next)
 for(const o of valid.objects)if(o.type==='model'&&!resources.has(o.asset))throw Error('Не загружена модель '+o.name)
 return valid
}
function commit(next,id=selected,history=true){
 const valid=validate(next)
 if(history){
  past.push({scene,selected});if(past.length>60)past.shift()
  future.length=0;dirty=true
 }
 scene=valid;revision=random()
 selected=scene.objects.some(o=>o.id===id)?id:scene.objects[0]?.id
 view.rebuild(scene,resources,selected)
 $('undo').disabled=!past.length;$('redo').disabled=!future.length
 $('json').value=JSON.stringify(scene,null,2);$('name').value=scene.name
 $('count').textContent=scene.objects.length
 const {issues,routes}=snapshot().analysis
 $('checks').replaceChildren()
 const ok=routes.filter(x=>x.reachable).length
 const status=dom('div',$('checks'),ok+' из '+routes.length+' целей доступны')
 status.className=issues.length?'warn':'success'
 for(const issue of issues.slice(0,6))dom('p',$('checks'),issue)
 $('status').textContent=scene.name+'    /    '+scene.objects.length+' объектов    /    '+(issues.length?'Замечаний '+issues.length:'Маршрут свободен')
 select(selected);reject()
}
function restore(from,to){
 const snap=from.pop();if(!snap)return
 to.push({scene,selected});commit(snap.scene,snap.selected,false);dirty=true
}
function edit(id,props){commit({...scene,objects:scene.objects.map(o=>o.id===id?{...o,...props}:o)},id)}
function add(type,props={}){
 const id=random(),p=view.center(),h=type==='box'?2:1, index=scene.objects.length+1
 const o={type,name:titles[type]+' '+index,x:Math.round(Math.max(-38,Math.min(38,p.x))),z:Math.round(Math.max(-38,Math.min(38,p.z))),y:type==='light'?3:h/2,h,w:2,d:2,...props,id}
 let objects=scene.objects.filter(it=>type!=='spawn'||it.type!=='spawn')
 commit({...scene,objects:[...objects,o]},id)
}
function remove(){
 if(!current())return
 commit({...scene,objects:scene.objects.filter(o=>o.id!==selected)},null)
}
function duplicate(){
 const o=current();if(!o||o.type==='spawn')return
 add(o.type,{...o,name:o.name+' · копия',x:Math.min(39,o.x+o.w+.5)})
}
function tree(){
 const list=$('list');list.replaceChildren()
 for(const o of scene.objects){
  if(!(o.name+' '+o.type).toLowerCase().includes($('filter').value.toLowerCase()))continue
  const b=button('',()=>select(o.id))
  dom('span',b,icons[o.type]).style.color=o.color
  b.append(document.createTextNode(o.name))
  b.classList.toggle('on',selected===o.id);b.ondblclick=view.focus
  list.append(b)
 }
}
function select(id){
 selected=id;view.select(id);tree()
 const o=current(),panel=$('props');panel.replaceChildren()
 if(!o){dom('p',panel,'Выберите объект в сцене или списке');return}
 function field(parent,key,label,type='number'){
  const wrap=dom('label',parent,label)
  const el=dom('input',wrap);el.type=type;el.step=key==='yaw'?'5':'0.1';el.setAttribute('aria-label',label||key)
  if(type==='checkbox')el.checked=o[key];else el.value=o[key]
  el.onchange=()=>{try{edit(id,{[key]:type==='number'?el.valueAsNumber:type==='checkbox'?el.checked:el.value})}catch(e){fail(e);select(id)}}
 }
 field(panel,'name','','text')
 function trio(name,keys){
  dom('p',panel,name);const row=dom('div',panel);row.className='trio'
  keys.forEach((k,i)=>field(row,k,'XYZ'[i]))
 }
 trio('Позиция · м',['x','y','z'])
 if(['model','box'].includes(o.type))trio('Размер · м',['w','h','d'])
 field(panel,'yaw','Поворот °')
 if(o.type!=='model')field(panel,'color','Цвет','color')
 if(['box','model'].includes(o.type))field(panel,'solid','Коллизия','checkbox')
 if(o.type==='model'){
  const {info}=resources.get(o.asset)
  dom('p',panel,info.triangles.toLocaleString('ru')+' трис · '+info.materials+' мат. · '+info.textures+' текстур · '+info.animations.length+' анимаций')
  if(info.missing.length)dom('p',panel,'Не найдены '+info.missing.join(', ')).className='warn'
  const clips=dom('select',panel);clips.add(new Option('Без анимации',-1))
  info.animations.forEach((name,i)=>clips.add(new Option(name,i)))
  clips.value=o.clip;clips.onchange=()=>edit(id,{clip:+clips.value})
  panel.append(button('Сохранить .dimoboxmodel',async()=>{
   const bytes=await encodeModel(unpackFiles(assets.get(o.asset)),o)
   save(o.name.replace(/\.[a-z0-9]{2,5}$/i,'')+'.dimoboxmodel',bytes,'application/octet-stream')
  }))
 }
 const row=dom('div',panel);row.className='row'
 if(o.type!=='spawn')row.append(button('Копия',duplicate))
 row.append(button('На пол',()=>edit(id,{y:o.h/2})),button('Удалить',remove))
 clearTimeout(syncTimer);if($('mcp').checked)syncTimer=setTimeout(safe(sync),350)
}
for(const type of ['box','goal','spawn','exit','light','model']){
 const b=button(titles[type],()=>type==='model'?$('assetfile').click():add(type))
 const ic=document.createElement('b');ic.textContent=icons[type];b.prepend(ic);$('palette').append(b)
}
$('filter').oninput=tree
$('name').onchange=()=>commit({...scene,name:$('name').value})
$('undo').onclick=()=>restore(past,future);$('redo').onclick=()=>restore(future,past)
$('import').onclick=()=>$('assetfile').click()
$('import').title='Выберите модель вместе с текстурами и материалами. Форматы: .dimoboxmodel, '+extensions.join(', ')
$('bench').onclick=()=>window.open('Benchmarks/index.html','_blank','noopener')
$('open').onclick=()=>$('loadfile').click()
$('new').onclick=()=>{commit({name:'Новая карта',objects:template().objects.slice(0,2)},'s0');view.home()}
$('play').onclick=safe(view.start)
$('apply').onclick=safe(()=>{commit(JSON.parse($('json').value));notify('Сцена обновлена')})
$('copy').onclick=safe(async()=>{await navigator.clipboard.writeText(JSON.stringify(snapshot()));notify('Контекст скопирован')})
$('save').onclick=safe(()=>{save(scene.name+'.dimo',JSON.stringify(packed()));dirty=false})
$('legacy').onclick=()=>save('map.dimo8',legacy(scene),'text/plain')
$('export').onclick=safe(()=>{
 const ctx=snapshot().analysis
 if(!ctx.startId||!ctx.counts.exit||ctx.routes.some(r=>r.reachable!==true))throw Error('Проверьте доступность старта, целей и выхода')
 const data=JSON.stringify(packed()).replaceAll('<','\\u003c')
 const token='<script id="pack" type="application/json">null</script>'
 if(!source.includes(token))throw Error('Не найден блок проекта')
 save(scene.name+'.html',source.replace(token,()=>token.replace('>null<',()=>'>'+data+'<')),'text/html')
 notify('Автономная игра сохранена')
})
function dataURL(file){
 return new Promise((ok,fail)=>{const reader=new FileReader();reader.onload=()=>ok(reader.result);reader.onerror=()=>fail(reader.error);reader.readAsDataURL(file)})
}
function unpackFiles(entries){
 return entries.map(({name,data})=>{
  if(typeof data!=='string'||!/^data:[^,]*;base64,/.test(data))throw Error('Недопустимый формат ресурса')
  const bytes=Uint8Array.from(atob(data.slice(data.indexOf(',')+1)),c=>c.charCodeAt(0))
  return new File([bytes],name,{type:data.slice(5,data.indexOf(';'))})
 })
}
async function loadProject(raw){
 const valid=normalize(raw)
 for(const id of new Set(valid.objects.filter(o=>o.type==='model').map(o=>o.asset))){
  const entries=raw.assets?.[id]
  if(!Array.isArray(entries)||!entries.length)throw Error('В проекте отсутствует модель '+id)
  const files=unpackFiles(entries)
  const a=await importAsset(files)
  const nextId=random()
  resources.set(nextId,a);assets.set(nextId,entries)
  valid.objects.forEach(o=>{if(o.asset===id)o.asset=nextId})
 }
 commit(valid,null,!standalone);view.settings(raw.settings);dirty=false;view.home()
}
async function importFiles(input){
 let files=Array.from(input),settings={};if(!files.length)return
 if(files.length===1&&/\.dimoboxmodel$/i.test(files[0].name)){
  if(files[0].size>130*1024*1024)throw Error('Пакет больше 130 МБ')
  const pack=await decodeModel(await files[0].arrayBuffer());files=pack.files;settings=pack.settings
 }
 if(files.reduce((n,f)=>n+f.size,0)>128*1024*1024)throw Error('За один импорт поддерживается до 128 МБ')
 if(!files.some(f=>/\.(glb|gltf|obj|fbx|stl|bsp)$/i.test(f.name))){
  files=await convertModel(files)
  if(files.reduce((n,f)=>n+f.size,0)>128*1024*1024)throw Error('После конвертации модель превышает 128 МБ')
 }
 const a=await importAsset(files),id=random()
 const data=await Promise.all(files.map(async f=>({name:f.name,data:await dataURL(f)})))
 resources.set(id,a);assets.set(id,data)
 const map=/\.bsp$/i.test(a.info.file)
 const k=map?20:1
 add('model',{name:a.info.file,asset:id,w:a.size.w*k,d:a.size.d*k,h:a.size.h*k,
  y:(settings.h??a.size.h*k)/2,solid:!map,clip:a.clips.length?0:-1,...settings})
 view.focus();notify('Импортировано · '+a.info.file)
}
$('assetfile').onchange=safe(e=>{const files=Array.from(e.target.files);e.target.value='';return importFiles(files)})
$('assetfile').accept=[...extensions,'dimoboxmodel','png','jpg','jpeg','bmp','webp','dds','tga','mtl','bin','vmt','vtf'].map(s=>'.'+s).join(',')
$('stage').ondragover=e=>e.preventDefault()
$('stage').ondrop=safe(e=>{e.preventDefault();return importFiles(e.dataTransfer.files)})
$('loadfile').onchange=safe(async e=>{const f=e.target.files[0];e.target.value='';if(f)await loadProject(JSON.parse(await f.text()))})
function mode(id){
 if(!$('modes').querySelector('[data-mode="'+id+'"]'))return
 document.querySelectorAll('.panel').forEach(p=>p.hidden=p.id!==id)
 document.querySelectorAll('[data-mode]').forEach(p=>p.classList.toggle('on',p.dataset.mode===id))
 document.body.classList.toggle('wide',id!=='editor')
}
document.querySelectorAll('[data-mode]').forEach(b=>b.onclick=()=>mode(b.dataset.mode))
async function post(route,body={}){
 const r=await fetch('/'+route,{method:'POST',headers:{'X-Dimobox':'1','Content-Type':'application/json'},body:JSON.stringify(body)})
 const value=await r.json();if(!r.ok)throw Error(value.error);return value
}
function reject(){candidate=null;$('proposal').hidden=true}
function preview(p){
 if(p.revision!==revision)throw Error('Сцена изменилась. Запросите правки заново')
 const next=validate(p.scene),delta=changes(scene,next),test=context(next,revision).analysis
 const lines=[String(p.summary||next.name)]
 for(const [k,name] of [['added','Добавить'],['removed','Удалить'],['changed','Изменить']])
  if(delta[k].length)lines.push(name+' '+delta[k].length+' · '+delta[k].slice(0,6).join(', '))
 lines.push(...test.issues.slice(0,5))
 candidate={next,revision}
 $('diff').textContent=lines.join('\n')
 $('proposal').hidden=false;mode('ai')
}
$('accept').onclick=safe(()=>{if(candidate?.revision===revision){commit(candidate.next);view.home();notify('Предложение применено')}})
$('reject').onclick=reject
$('provider').onchange=()=>{
 const p=providers[$('provider').value]
 $('key').value='';$('vision').checked=false
 $('remote').hidden=$('visionLabel').hidden=!p
 $('url').value=p?.url||'';$('model').value=p?.model||''
 $('ask').textContent=p?'Отправить запрос':'Подготовить сцену'
 $('info').textContent=p?'По нажатию API получит запрос, объекты, имена ресурсов и диагностику. Проверьте адрес и модель. Возможна плата.':'Шаблон без ИИ. Задайте число ядер, тему «лёд» или «Марс», тип «лабиринт».'
}
$('url').onchange=()=>{$('key').value=''}
$('ask').onclick=safe(async()=>{
 const provider=$('provider').value,prompt=$('prompt').value
 if(provider==='local')return preview({revision,summary:'Замена текущей карты по шаблону',scene:template(prompt)})
 $('ask').disabled=true;$('ask').textContent='Ожидаю ответ…'
 try{preview(await post('ask',{provider,prompt,key:$('key').value,model:$('model').value,url:$('url').value,context:snapshot(),image:$('vision').checked?view.image():null}))}
 finally{$('ask').disabled=false;$('ask').textContent='Отправить запрос'}
})
async function sync(){
 if(!$('mcp').checked)throw Error('Включите доступ MCP')
 await post('sync',{context:snapshot(),image:$('mcpImage').checked?view.image():null})
}
$('mcp').onchange=safe(async()=>{if($('mcp').checked)await sync();else {clearTimeout(syncTimer);await post('stop')}})
$('mcpImage').onchange=safe(()=>{if($('mcp').checked)return sync()})
$('sync').onclick=safe(sync)
$('port').onclick=()=>$('launch').showModal()
$('run').onclick=safe(async()=>{await post('play',{preset:$('preset').value,balance:$('balance').value,trace:$('trace').checked});$('launch').close()})
$('cancel').onclick=()=>$('launch').close()
$('logFile').onchange=safe(async e=>{const f=e.target.files[0];if(f){logText=await f.text();$('find').click()}})
$('find').onclick=safe(async()=>{
 const query=$('query').value
 $('cards').textContent=logText?report(logText,query):(await post('log',{query})).text
})
$('query').onkeydown=e=>{if(e.key==='Enter')$('find').click()}
$('latest').onclick=()=>{logText='';$('logFile').value='';$('find').click()}
$('copylog').onclick=safe(async()=>{await navigator.clipboard.writeText($('cards').textContent);notify('Карточки скопированы')})
addEventListener('keydown',e=>{
 if(view.playing()||/INPUT|TEXTAREA|SELECT/.test(e.target.tagName))return
 if(e.code==='Delete')remove()
 if(e.ctrlKey&&['KeyS','KeyZ','KeyD','KeyY'].includes(e.code)){
  e.preventDefault()
  if(e.code==='KeyD')duplicate()
  else $({KeyS:'save',KeyZ:'undo',KeyY:'redo'}[e.code]).click()
 }
})
addEventListener('beforeunload',e=>{if(dirty&&!standalone){e.preventDefault();e.returnValue=''}})
async function init(){
 if(standalone){await loadProject(initial);return view.start()}
 commit(scene,selected,false)
 mode(['ai','code','logs'].includes(location.hash.slice(1))?location.hash.slice(1):'editor')
 if(location.protocol==='http:'){
  const info=await post('info');providers=info.providers;link=true
  for(const [k,p] of Object.entries(providers))$('provider').add(new Option(p.label,k))
  $('port').disabled=!info.pc;$('config').textContent=JSON.stringify(info.mcpConfig,null,2)
  setInterval(safe(async()=>{
   if($('mcp').checked){const p=await post('poll');if(p.scene)preview(p)}
  }),1800)
  setInterval(()=>post('info').catch(()=>{}),45000)
  addEventListener('pagehide',()=>{if($('mcp').checked)fetch('/stop',{method:'POST',headers:{'X-Dimobox':'1'},body:'{}',keepalive:true}).catch(()=>{})})
 }
 if(!link){
  $('config').textContent='Запустите Studio.cmd для подключения агентов, API и порта.'
  for(const id of ['port','mcp','mcpImage','sync','latest'])$(id).disabled=true
 }
}
init().catch(fail)
