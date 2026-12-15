import {chromium} from 'playwright-core'
import {fileURLToPath,pathToFileURL} from 'node:url'
import {resolve} from 'node:path'
import {mkdir,readFile} from 'node:fs/promises'
import assert from 'node:assert/strict'
process.chdir(fileURLToPath(new URL('../',import.meta.url)))
const folder=resolve('test-output')
await mkdir(folder,{recursive:true})
const browser=await chromium.launch({channel:'msedge',headless:true,args:['--enable-unsafe-swiftshader']})
let bad=0
try{
 for(const file of process.argv.slice(2)){
  const page=await browser.newPage({viewport:{width:960,height:540}})
  page.on('pageerror',e=>{bad++;console.error('page',e.message)})
  page.on('console',m=>{if(m.type()==='error'){bad++;console.error(m.text().slice(0,600))}})
  const url=pathToFileURL(resolve('Benchmarks',file+'.html')).href
  const run=!!process.env.BENCH_RUN
  await page.goto(url+'?q='+(process.env.BENCH_Q||'1')+(run?'':'&preview=4')+(process.env.BENCH_FIRE?'&fire':''))
  try{
   await page.locator('body[data-ready="1"]').waitFor({state:'attached',timeout:30000})
   await page.waitForTimeout(800)
   await page.screenshot({path:folder+'/'+file+(process.env.BENCH_FIRE?'fire':'')+'.png',timeout:45000})
   console.log(file,await page.locator('#draw').textContent(),await page.locator('#device').textContent())
   if(run){
    await page.locator('#download').waitFor({timeout:90000})
    const dl=page.waitForEvent('download');await page.locator('#download').click()
    const out=folder+'/'+file+'.json';await (await dl).saveAs(out)
    const result=JSON.parse(await readFile(out,'utf8'))
    assert.ok(result.seconds>=30&&result.avgFps>0&&result.frames>1)
    console.log(file,result.avgFps,result.p95ms)
   }
  }catch(error){bad++;console.log(file,error.message)}
  await page.close()
 }
}finally{await browser.close()}
assert.equal(bad,0)
