// Experimental Win32 build. Node 20+ and LLVM-MinGW with the i686 target.
import {spawn} from 'node:child_process'
import {existsSync, mkdirSync, readdirSync, cpSync, statSync, readFileSync, writeFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'
import {basename} from 'node:path'

process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const cc=process.env.CXX || 'C:/Program Files/Windhawk/Compiler/bin/clang++.exe'
const out='../release_beta39_1/DimoboxHRRedux_x86', eng='../app/src/main/cpp', sq=eng+'/third_party/squirrel'
const obj='build-x86', target='--target=i686-w64-windows-gnu'
for (const dir of [obj,out]) mkdirSync(dir,{recursive:true})
// MinGW otherwise defines off_t as a 32-bit long, even for pc_arch_level2.bin (> 2 GiB).
const flags=[target,'-std=c++17','-O2','-fms-extensions','-DNDEBUG','-DNOMINMAX','-DHR_PC','-D_FILE_OFFSET_BITS=64',
  '-D_USE_MATH_DEFINES','-Wno-macro-redefined','-Wno-narrowing','-Wno-deprecated-declarations',
  '-Wno-unknown-pragmas','-Icompat','-I.', '-I'+eng,'-I'+sq]
const sources=[
  ...readFileSync('CMakeLists.txt','utf8').match(/set\(SRC ([^)]*)\)/)[1].trim().split(/\s+/).map(f=>eng+'/'+f),
  ...readdirSync(sq).filter(f=>f.endsWith('.cpp')).map(f=>sq+'/'+f),
  'platform_win.cpp','video_pc.cpp','music_pc.cpp','vr_stub.cpp'
]
function run(args) {
  return new Promise((resolve,reject)=>{
    const p=spawn(cc,args,{stdio:'inherit',windowsHide:true})
    p.once('error',reject)
    p.once('exit',c=>c===0 ? resolve() : reject(Error('clang exit '+c+' '+args.at(-1))))
  })
}
const objects=sources.map(f=>obj+'/'+basename(f)+'.o')
const stamp=f=>existsSync(f)?statSync(f).mtimeMs:Infinity
const clean=process.argv.includes('--clean')
let index=0, failed=false
async function worker() {
  while (index<sources.length && !failed) {
    const n=index++, file=sources[n], o=objects[n], dep=o+'.d'
    if (!clean && existsSync(o) && existsSync(dep)) {
      const deps=readFileSync(dep,'utf8').replace(/\\\r?\n/g,' ').split(/:\s+/).slice(1).join(' ').trim().split(/\s+/)
      const built=stamp(o)
      if (deps.length && ['build-x86.mjs',...deps].every(f=>stamp(f)<built)) continue
    }
    console.log(file)
    const sqFlags=file.startsWith(sq+'/') ? ['-fno-strict-aliasing','-w'] : []
    try { await run([...flags,...sqFlags,'-MMD','-MF',dep,'-c',file,'-o',o]) }
    catch(e) { console.error(e.message); failed=true }
  }
}
await Promise.all([worker(),worker()])
if (failed) process.exit(1)
const exe=out+'/DimoboxHRRedux.exe'
await run([target,'-static','-mwindows','-Wl,--large-address-aware',...objects,
  '-lopengl32','-lwinmm','-lole32','-lmfplat','-lmfuuid','-lwmcodecdspuuid',
  '-lshell32','-luser32','-lgdi32','-luuid','-lksuser','-o',exe])
const pe=readFileSync(exe), offset=pe.readUInt32LE(60)
if (pe.readUInt32LE(offset)!==0x4550 || pe.readUInt16LE(offset+4)!==0x14c ||
    pe.readUInt16LE(offset+24)!==0x10b || !(pe.readUInt16LE(offset+22)&0x20))
  throw Error('Expected PE32 i386 with LARGE_ADDRESS_AWARE')
cpSync(eng+'/../assets',out+'/assets',{recursive:true})
writeFileSync(out+'/README_PC.txt',
  'Dimobox HR Redux · экспериментальная сборка Windows x86 (32 бита) без OpenXR.\r\n'+
  'Требуется драйвер с OpenGL 3.3 Core или OpenGL ES 3.2. Поддержка Windows XP не проверена.\r\n'+
  'При нехватке памяти выберите профиль «Экономия». На 64-битных Windows рекомендуется пакет x64.\r\n\r\n'+
  (existsSync('README_PC.txt') ? readFileSync('README_PC.txt','utf8').split(/\r?\nVR \(/)[0].trim() : 'DimoboxHRRedux.exe -data <папка игры>')+'\r\n')
console.log('Built Win32 PE32 LARGE_ADDRESS_AWARE:',exe)
