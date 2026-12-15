import {build} from 'esbuild'
import {readFile,mkdir,writeFile} from 'node:fs/promises'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('../',import.meta.url)))
const base=await readFile('bench/shell.html','utf8'),js=await readFile('bench/runner.mjs','utf8'),license=await readFile('node_modules/three/LICENSE','utf8')
await mkdir('Benchmarks',{recursive:true})
for(const [i,[file,title]] of [['storm','Проспект в грозу'],['grove','Золотая долина'],['forge','Последняя смена'],['coast','Край океана'],['atrium','Атриум']].entries()){
 if(process.argv.length>2&&!process.argv.includes(file))continue
 const result=await build({stdin:{contents:js.replace('BENCH_SCENE','./bench/'+file+'.mjs'),resolveDir:process.cwd()},bundle:true,format:'esm',target:'es2022',write:false,minify:true,legalComments:'inline',loader:{'.png':'dataurl'}})
 const html=base.replaceAll('TITLE',title).replaceAll('NUMBER',String(i+1)).replace('/*BUNDLE*/',()=>'/*\n'+license+'*/\n'+result.outputFiles[0].text.replace(/<\/script/gi,'<\\/script'))
 await writeFile('Benchmarks/0'+(i+1)+'-'+file+'.html',html)
}
