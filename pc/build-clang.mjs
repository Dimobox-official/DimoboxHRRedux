// Standalone x64 build for machines without MSVC. Node 20+ and LLVM-MinGW.
import {spawn} from 'node:child_process'
import {existsSync, mkdirSync, readdirSync, cpSync, statSync, readFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const cc=process.env.CXX || 'C:/Program Files/Windhawk/Compiler/bin/clang++.exe'
const out='../release_beta39_1/DimoboxHRRedux_PC', eng='../app/src/main/cpp', sq=eng+'/third_party/squirrel'
const obj='build-clang'
for (const dir of [obj,out]) mkdirSync(dir,{recursive:true})
const xr=process.env.HR_OPENXR_SDK||'third_party/openxr'
const lib=existsSync(xr+'/openxr_loader.lib')?xr:xr+'/native/x64/release/lib'
const dll=existsSync(xr+'/openxr_loader.dll')?xr:xr+'/native/x64/release/bin'
const flags=['--target=x86_64-w64-windows-gnu','-std=c++17','-O2','-fms-extensions','-DNDEBUG','-D_FILE_OFFSET_BITS=64','-D_SQ64','-DNOMINMAX','-DHR_PC','-D_USE_MATH_DEFINES','-Wno-macro-redefined','-Wno-narrowing','-Wno-deprecated-declarations','-Wno-unknown-pragmas','-Wno-format','-Icompat','-I.', '-I'+eng,'-I'+sq,'-I'+xr+'/include']
const sources=[
 ...readFileSync('CMakeLists.txt','utf8').match(/set\(SRC ([^)]*)\)/)[1].trim().split(/\s+/).map(f=>eng+'/'+f),
 ...readdirSync(sq).filter(f=>f.endsWith('.cpp')).map(f=>sq+'/'+f),
 'platform_win.cpp','video_pc.cpp','music_pc.cpp','vr_win.cpp'
]
const run=args=>new Promise((resolve,reject)=>{
 const p=spawn(cc,args,{stdio:'inherit'})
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
   if(deps.length && ['build-clang.mjs',...deps].every(f=>stamp(f)<stamp(o))) continue
  }
  console.log(file)
  try {await run([...flags,'-MMD','-MF',dep,'-c',file,'-o',o])} catch {bad=true}
 }
}
await Promise.all(Array.from({length:5},worker))
if(bad) process.exit(1)
const res='build/CMakeFiles/DimoboxHRRedux.dir/hrpc.rc.res'
await run([flags[0],'-static','-mwindows',...objects,...existsSync(res)?[res]:[],lib+'/openxr_loader.lib','-lopengl32','-lwinmm','-lole32','-lmfplat','-lmfuuid','-lwmcodecdspuuid','-lshell32','-luser32','-lgdi32','-luuid','-lksuser','-o',out+'/DimoboxHRRedux.exe'])
cpSync(eng+'/../assets',out+'/assets',{recursive:true})
cpSync(dll+'/openxr_loader.dll',out+'/openxr_loader.dll')
if(existsSync('README_PC.txt')) cpSync('README_PC.txt',out+'/README_PC.txt')
console.log('Built', out)
