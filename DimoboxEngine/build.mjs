import {build} from 'esbuild'
import {readFile,writeFile} from 'node:fs/promises'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const dist='node_modules/assimpjs/dist/'
const define={
 __ASSIMP_JS__:JSON.stringify(await readFile(dist+'assimpjs.js','utf8')),
 __ASSIMP_WASM__:JSON.stringify((await readFile(dist+'assimpjs.wasm')).toString('base64'))
}
const bundle=await build({entryPoints:['app.mjs'],bundle:true,format:'esm',define,target:'es2022',write:false,minify:true,legalComments:'inline'})
const html=await readFile('studio.html','utf8'),css=await readFile('theme.css','utf8')
const license=(await Promise.all(['node_modules/three/LICENSE',dist+'license.assimp.txt',dist+'license.assimpjs.txt'].map(f=>readFile(f,'utf8')))).join('\n')
await writeFile('Editor.html',html.replace('/*THEME*/',()=>css).replace('/*BUNDLE*/',()=>('/*\n'+license+'*/\n'+bundle.outputFiles[0].text.replace(/<\/script/gi,'<\\/script'))))
