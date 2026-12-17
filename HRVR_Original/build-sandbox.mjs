// Standalone sandbox build. Keep the port checkout and its releases unchanged.
import {spawn} from 'node:child_process'
import {existsSync, writeFileSync, mkdirSync, readdirSync, copyFileSync, statSync, readFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const cc=process.env.CXX || 'clang++.exe'
const pc='../HRMOD_port/pc',src='../HRMOD_port/app/src/main/cpp',obj='build/sb-obj',eng='build/sb-src'
const sq=src+'/third_party/squirrel',xr=pc+'/third_party/openxr'
for(const dir of [eng,obj])mkdirSync(dir,{recursive:true})
for(const f of readdirSync(src,{withFileTypes:true})) {
  if(!f.isFile())continue
  const p=(existsSync('sandbox/'+f.name)?'sandbox':src)+'/'+f.name
  const to=eng+'/'+f.name
  if(!existsSync(to)||!readFileSync(to).equals(readFileSync(p)))copyFileSync(p,to)
}
const win=eng+'/platform_win.cpp'
const raw=readFileSync(pc+'/platform_win.cpp','utf8')
const mark="static int32_t mapKey(WPARAM vk, LPARAM lp) {"
if(!raw.includes(mark))throw Error('platform_win.cpp mapKey changed')
const bound=raw.replace(mark,mark+'\n    if(vk>=VK_OEM_1 && vk<=VK_OEM_8)return 1000+int(vk);')+'\n'+readFileSync('sandbox/bindings.inc','utf8')
if(!existsSync(win)||readFileSync(win,'utf8')!==bound)writeFileSync(win,bound)
const flags=['--target=x86_64-w64-windows-gnu','-std=c++17','-O2','-fms-extensions','-DNDEBUG','-D_FILE_OFFSET_BITS=64','-D_SQ64','-DNOMINMAX','-DHR_PC','-D_USE_MATH_DEFINES','-Wno-macro-redefined','-Wno-narrowing','-Wno-deprecated-declarations','-Wno-unknown-pragmas','-Wno-format','-I'+pc+'/compat','-I'+pc,'-I'+eng,'-I'+src,'-I'+sq,'-I'+xr+'/include']
const sources=[
 ...readFileSync(pc+'/CMakeLists.txt','utf8').match(/set\(SRC ([^)]*)\)/)[1].trim().split(/\s+/).map(f=>eng+'/'+f),
 ...readdirSync(sq).filter(f=>f.endsWith('.cpp')).map(f=>sq+'/'+f),
 win,...['video_pc.cpp','music_pc.cpp','vr_win.cpp'].map(f=>pc+'/'+f)
]
const run=args=>new Promise((resolve,reject)=>{
 const p=spawn(cc,args,{stdio:'inherit',windowsHide:true})
 p.on('error',reject); p.on('exit',c=>c?reject(Error('clang exit '+c+' '+args.at(-1))):resolve())
})
const stamp=f=>existsSync(f)?statSync(f).mtimeMs:Infinity
const objects=sources.map(f=>obj+'/'+f.split('/').pop()+'.o')
let bad=false, i=0
async function worker(){
 while(i<sources.length){
  const n=i++, file=sources[n], o=objects[n], dep=o+'.d'
  if(existsSync(o)&&existsSync(dep)&&!process.argv.includes('--clean')){
   const deps=readFileSync(dep,'utf8').replace(/\\\r?\n/g,' ').split(/:\s+/).slice(1).join(' ').trim().split(/\s+/)
   if(deps.length && ['build-sandbox.mjs',file,...deps].every(f=>stamp(f)<stamp(o))) continue
  }
  console.log(file)
  try {await run([...flags,'-MMD','-MF',dep,'-c',file,'-o',o])} catch {bad=true}
 }
}
await Promise.all(Array.from({length:5},worker))
if(bad) process.exit(1)
await run([flags[0],'-static','-mwindows',...objects,xr+'/openxr_loader.lib','-lopengl32','-lwinmm','-lole32','-lmfplat','-lmfuuid','-lwmcodecdspuuid','-lshell32','-luser32','-lgdi32','-luuid','-lksuser','-o','build/Dimobox-Sandbox.exe'])
