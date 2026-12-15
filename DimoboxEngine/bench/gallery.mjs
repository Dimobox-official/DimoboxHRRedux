import {chromium} from 'playwright-core'
import {fileURLToPath,pathToFileURL} from 'node:url'
import {resolve} from 'node:path'
import {readFile,writeFile,access} from 'node:fs/promises'
process.chdir(fileURLToPath(new URL('../Benchmarks/',import.meta.url)))
const catalog=[
 ['04-coast','Край океана','Базальтовые скалы, пена и просветы в облаках. Лучи ищут поверхность воды и скал в пиксельном шейдере.',4],
 ['05-atrium','Атриум','Бронза и полированный камень. Подвижная вода отражает галерею сквозь световые полосы.',7],
 ['01-storm','Проспект в грозу','Дождь, молнии и неон. Включите пожар для дополнительной нагрузки.',5],
 ['02-grove','Золотая долина','Ветер в траве, движение стаи и лес на склоне холма.',6],
 ['03-forge','Последняя смена','Походка робота, искры, пламя и рельеф стальных панелей.',2]
]
const capture=process.argv.includes('--capture')
const browser=capture?await chromium.launch({channel:process.env.BROWSER_CHANNEL||'msedge',headless:true}):null
let cards=''
try{
 for(const [key,title,desc,t] of catalog){
  await access(key+'.html')
  if(browser){
   const page=await browser.newPage({viewport:{width:1600,height:900}})
   page.on('pageerror',console.error)
   await page.goto(pathToFileURL(resolve(key+'.html')).href+'?q=2&preview='+t)
   await page.locator('body[data-ready="1"]').waitFor({state:'attached',timeout:60000})
   await page.keyboard.press('h')
   await page.waitForTimeout(2350)
   await page.screenshot({path:key+'.jpg',quality:94,timeout:60000})
   await page.close()
   console.log('Captured',key)
  }
  let cover='',metrics=''
  try{await access(key+'.jpg');cover='<img src="'+key+'.jpg" alt="'+title+'">'}catch{}
  if(process.argv.includes('--results')){
   const r=JSON.parse(await readFile('../test-output/'+key+'.json'))
   if(r.width!==1280||r.height!==720||!r.gpu.includes('RTX 4060')||r.seconds<30)throw Error('Different benchmark platform')
   const {avgFps,slowestOnePercentFps:low,p95ms}=r
   metrics='<aside><strong>'+avgFps+'</strong> FPS &ensp; '+low+'  FPS · 1% low &ensp; '+p95ms+' мс · P95</aside>'
  }
  cards+='<article><a class="pic" href="'+key+'.html">'+cover+'<span>0'+key[1]+' / 05</span><em>▶</em></a><section><h2>'+title+'</h2><p>'+desc+'</p>'+metrics+'<div>'+['540p','720p','1080p'].map((l,i)=>'<a href="'+key+'.html?q='+i+'">'+l+'</a>').join('')+'</div></section></article>'
 }
}finally{await browser?.close()}
const note=process.argv.includes('--results')?'На карточках приведены результаты одного прогона в Edge с RTX 4060 при 1280 × 720. Время измеряется между кадрами браузера с учётом синхронизации экрана.':''
await writeFile('index.html','<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Dimobox / Галерея</title><style>'+
'body{background:#0d1217;color:#e3e8ec;font:16px/1.5 "Segoe UI",sans-serif;max-width:1380px;margin:0 auto;padding:40px 4vw}header{color:#8ce5c5;letter-spacing:3px;font-size:13px;font-weight:bold;display:flex;justify-content:space-between}h1{font-size:clamp(34px,4.4vw,70px);letter-spacing:-.04em;margin:28px 0 0;line-height:1.04}p{color:#9eafbf;max-width:860px}main{display:grid;grid-template-columns:repeat(6,1fr);gap:22px;margin-top:35px}article{display:flex;flex-direction:column;grid-column:span 2;background:#171e25;border:1px solid #293540;border-radius:12px;overflow:hidden}article:nth-child(-n+2){grid-column:span 3}a{color:inherit;text-decoration:none}.pic{display:block;position:relative;overflow:hidden;aspect-ratio:16/9;background:linear-gradient(45deg,#18463d,#303747)}img{width:100%;height:100%;transition:.35s;object-fit:cover}.pic:hover img{transform:scale(1.035)}em,span{position:absolute;background:#0d141ac9;padding:5px 13px;border-radius:24px;letter-spacing:2px;font:13px/1.6 monospace}span{top:15px;left:15px}em{bottom:15px;right:15px;font-size:19px;color:#8ce5c5}section{display:flex;flex-direction:column;flex:1;padding:20px 24px}h2{font-size:25px;margin:0}section p{font-size:15px;margin:7px 0 16px}aside{font-size:13px;color:#bbc8d3;margin:auto 0 16px}strong{font-size:21px;color:#8ce5c5}div{display:flex;gap:8px}div a{font-size:14px;padding:6px 12px;border:1px solid #3b4c5a;border-radius:6px}div a:hover,.pic:hover em{color:#132723;background:#8ce5c5}@media(max-width:980px){main{grid-template-columns:1fr 1fr}article:nth-child(n){grid-column:span 1}}@media(max-width:720px){main{display:block}article{margin-bottom:20px}header{letter-spacing:1px}}'+
'</style><header>DIMOBOX &nbsp; / &nbsp; RENDER LAB <a href="../Editor.html">Открыть редактор ↗</a></header><h1>Пять сцен в движении</h1><p>Выберите разрешение. После прогрева каждая сцена измеряет 30 секунд и предлагает сохранить JSON. Клавиша H скрывает панель, R повторяет прогон.</p><main>'+cards+'</main><p>'+note+'</p></html>')
