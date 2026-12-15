import http from 'node:http'
import {spawn} from 'node:child_process'
import {randomUUID} from 'node:crypto'
import {readFile,writeFile,mkdir,rename,rm,readdir} from 'node:fs/promises'
import {existsSync} from 'node:fs'
import {resolve,dirname,join} from 'node:path'
import {fileURLToPath} from 'node:url'
import {ask,providers} from './provider.mjs'
import {normalize,template,context} from './core.mjs'
import {report} from './logs.mjs'

const root=dirname(fileURLToPath(import.meta.url)), bridge=join(root,'.bridge')
const [task, ...params]=process.argv.slice(2)
if(task==='generate'||task==='check'||task==='ask'){
 const prompt=params.join(' ')
 if(task==='generate')console.log(JSON.stringify(template(prompt),null,2))
 else {
  const scene=normalize(JSON.parse(await readFile(params.shift(),'utf8')))
  const ctx=context(scene,randomUUID())
  if(task==='check') console.log(JSON.stringify(ctx.analysis,null,2))
  else {
   const {DIM_PROVIDER:provider='ollama',DIM_KEY:key,DIM_MODEL:model,DIM_URL:url}=process.env
   const proposed=await ask({provider,model,url,key,prompt:params.join(' '),context:ctx})
   console.log(JSON.stringify(normalize(proposed.scene),null,2))
  }
 }
 process.exit(0)
}
const html=await readFile(join(root,'Editor.html'),'utf8')
const host='127.0.0.1:48971'
const base='http://'+host
const mcp=join(root,'mcp.mjs')
const mcpConfig={mcpServers:{dimobox:{command:process.execPath,args:[mcp]}}}
const pc=[resolve(root,'../release_beta37/DimoboxHRRedux_PC'),resolve(root,'../HRMOD_port/release_beta37/DimoboxHRRedux_PC')].find(d=>existsSync(join(d,'DimoboxHRRedux.exe')))||resolve(root,'../build/Release')
const game=join(pc,'DimoboxHRRedux.exe')
const data=join(pc,'save')
const handle=path=>join(bridge,path)
let opened=false, updated=Date.now(), gamePid=null
async function atomic(path,body){
 const temp=handle(randomUUID()+'.tmp')
 await writeFile(temp,body,{flag:'wx'})
 await rename(temp,handle(path))
}
async function unlink(name){await rm(handle(name),{force:true})}
async function clear(){
 for(const f of ['context.json','view.jpg','proposal.json'])await unlink(f)
 opened=false
}
async function post(route,b){
 switch(route){
 case '/info':return {providers,mcpConfig,pc:existsSync(game),mode:task}
 case '/play':{
  if(!['atom','auto','eco','balanced','high','rain','original'].includes(b.preset)||!existsSync(game)) throw Error('Порт или профиль не найден')
  if(gamePid)throw Error('Порт уже запущен через редактор')
  const env={...process.env}
  env.HR_BALANCE=['classic','story','challenge','redux'].includes(b.balance)?b.balance:'redux'
  delete env.HR_PRESET
  if(b.preset!=='original')env.HR_PRESET=b.preset
  if(b.trace)env.HR_SCRIPTLOG='1'
  const child=spawn(game,['-window','-novid'],{cwd:pc,stdio:'ignore',env})
  await new Promise((ok,fail)=>{child.once('spawn',ok);child.once('error',fail)})
  gamePid=child.pid; child.once('exit',()=>{gamePid=null});child.unref()
  return {pid:child.pid}
 }
 case '/log': {
  if(!existsSync(data))throw Error('Сначала запустите карту в beta37 или выберите JSONL вручную')
  const list=(await readdir(data,{withFileTypes:true})).filter(f=>f.isFile()&&/^scene_.+\.jsonl$/.test(f.name)).map(f=>f.name)
  const name=list.sort((a,b)=>Number(b.split('_').at(-2))-Number(a.split('_').at(-2)))[0]
  if(!name)throw Error('В save пока нет карты. Откройте JSONL вручную.')
  return {text:report(await readFile(join(data,name),'utf8'),b.query)}
 }
 case '/ask': {
  const r=await ask(b)
  return {summary:r.summary,scene:normalize(r.scene),revision:b.context.revision}
 }
 case '/sync':
  await mkdir(bridge,{recursive:true})
  if(!opened)await clear()
  if(b.image?.startsWith('data:image/jpeg;base64,'))await atomic('view.jpg',Buffer.from(b.image.split(',')[1],'base64'))
  else await unlink('view.jpg')
  await atomic('context.json',JSON.stringify(b.context))
  opened=true
  return {ok:true}
 case '/stop':await clear();return {}
 case '/poll':
  if(opened&&existsSync(handle('proposal.json'))){
   const f=randomUUID()+'.json'
   await rename(handle('proposal.json'),handle(f))
   try {const p=JSON.parse(await readFile(handle(f),'utf8'));return {...p,scene:normalize(p.scene)}}
   finally{await unlink(f)}
  }
  return {}
 default:throw Error('Неизвестный запрос')
 }
}
const server=http.createServer(async(req,res)=>{
 res.setHeader('Cache-Control','no-store')
 res.setHeader('X-Content-Type-Options','nosniff')
 res.setHeader('Content-Security-Policy',"default-src 'none'; script-src 'unsafe-inline' 'wasm-unsafe-eval'; worker-src blob:; style-src 'unsafe-inline'; img-src 'self' data: blob:; connect-src 'self' blob: data:; frame-ancestors 'none'; base-uri 'none'; object-src 'none'")
 if(req.headers.host!==host){res.writeHead(403);return res.end()}
 if(req.method==='GET' && req.url==='/favicon.ico'){res.writeHead(204);return res.end()}
 if(req.method==='GET' && (req.url==='/'||req.url==='/Editor.html')){res.setHeader('Content-Type','text/html; charset=utf-8');return res.end(html)}
 if(req.method==='GET' && /^\/Benchmarks\/(?:index\.html|0[1-5]-(?:storm|grove|forge|coast|atrium)\.(?:html|jpg))(?:\?[^#]*)?$/.test(req.url)){
  const file=req.url.slice(1).split('?')[0]
  try{
   const bytes=await readFile(join(root,file))
   res.setHeader('Content-Type',file.endsWith('.jpg')?'image/jpeg':'text/html; charset=utf-8')
   return res.end(bytes)
  }catch{res.writeHead(404,{'Content-Type':'text/plain; charset=utf-8'});return res.end('Соберите галерею командой npm run gallery')}
 }
 if(req.method!=='POST'||req.headers.origin!==base||req.headers['x-dimobox']!=='1'){res.writeHead(403);return res.end()}
 updated=Date.now()
 res.setHeader('Content-Type','application/json; charset=utf-8')
 try{
  const parts=[];let n=0
  for await (const chunk of req){n+=chunk.length;if(n>8e6)throw Error('Слишком большой запрос');parts.push(chunk)}
  const data=await post(req.url,JSON.parse(Buffer.concat(parts).toString()))
  res.end(JSON.stringify(data))
 }catch(err){res.writeHead(400);res.end(JSON.stringify({error:err.message}))}
})
function launch(){
 const url=base+'/#'+(task==='--ai'?'ai':task==='--code'?'code':'editor')
 const edge=[process.env['ProgramFiles(x86)'],process.env.ProgramFiles,process.env.LOCALAPPDATA].filter(Boolean).map(p=>join(p,'Microsoft/Edge/Application/msedge.exe')).find(existsSync)
 const p=edge?spawn(edge,['--app='+url,'--window-size=1510,940'],{detached:true,stdio:'ignore'}):
  spawn('rundll32.exe',['url.dll,FileProtocolHandler',url],{detached:true,stdio:'ignore'})
 p.unref()
}
const gui=process.argv.includes('--gui')
server.on('error',err=>{
 if(err.code==='EADDRINUSE'&&gui)launch()
 else {console.error(err.message);process.exitCode=1}
})
server.listen(48971,'127.0.0.1',async()=>{
 if(existsSync(bridge))await clear()
 console.log('Dimobox Studio '+base)
 if(gui){
  launch()
  setInterval(async()=>{if(Date.now()-updated>180000){await clear();server.close();process.exit()}},30000).unref()
 }
})
process.once('SIGINT',async()=>{await clear();process.exit()})
