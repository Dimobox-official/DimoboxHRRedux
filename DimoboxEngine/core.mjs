import {analyze} from './spatial.mjs'
export const titles={box:'Модуль',model:'Модель',spawn:'Старт',exit:'Выход',goal:'Ядро',light:'Свет'}
const colors={box:'#516179',light:'#ff9954',spawn:'#5ae4ff',exit:'#73ffba',goal:'#ffc45b',model:'#ffffff'}
const num=(n,a,b,d)=>{
 if(n===undefined)return d
 if(!Number.isFinite(n)||n<a||n>b)throw Error('Число вне диапазона '+a+' … '+b)
 return Math.round(n*1000)/1000
}
export function normalize(raw) {
 if(!Array.isArray(raw?.objects)||raw.objects.length>1500)throw Error('Сцена должна содержать массив objects до 1500 элементов')
 const seen=new Set()
 let lights=0
 const objects=raw.objects.map((o,i)=>{
   const type=o.type,id=o.id??'o'+i
   if(!Object.hasOwn(titles,type)||typeof id!=='string'||!id.length||id.length>100||seen.has(id))throw Error('Недопустимый тип или повтор ID в позиции '+(i+1))
   seen.add(id)
   if(type==='light'&&++lights>16)throw Error('Лимит точечных ламп равен 16')
   const h=num(o.h,.001,80,type==='box'?2:1)
   const obj={id,type,name:String(o.name||titles[type]).slice(0,100),x:num(o.x,-40,40,0),y:num(o.y,-40,80,h/2),z:num(o.z,-40,40,0),
    yaw:num(o.yaw,-3600,3600,0),w:num(o.w,.001,80,1),h,d:num(o.d,.001,80,1),
    color:/^#[0-9a-f]{6}$/i.test(o.color)?o.color:colors[type],solid:['model','box'].includes(type)&&o.solid!==false}
   if(type==='model'){
     if(typeof o.asset!=='string'||!o.asset)throw Error('Нет ссылки на локальную модель')
     obj.asset=o.asset;obj.clip=Math.trunc(num(o.clip,-1,10000,-1))
   }
   return obj
 })
 return {name:String(raw.name||'Моя карта').slice(0,100),objects}
}
export function template(prompt=''){
 const words=prompt.toLowerCase(), count=Math.min(12,Math.max(1,Number(words.match(/\d+/)?.[0]||3)))
 const hot=/марс|огн|красн|жар|fire|red/.test(words), ice=/л[её]д|сне[гж]|бел|ice/.test(words), maze=/лабиринт|maze/.test(words)
 const name=hot?'Красный каньон':ice?'Ледяная станция':maze?'Лабиринт':'Станция «Контур»'
 const objects=[],add=(type,name,x,z,props={})=>objects.push({id:'s'+objects.length,type,name,x,z,...props})
 const colors=hot?['#aa5541','#783a39','#bc7954']:ice?['#a4cedb','#778eae','#a3abbd']:['#415978','#3c4861','#657a96']
 let i=0
 function wall(x,z,w,h,d,yaw=0) { add('box','Блок '+String(i+1).padStart(2,'0'),x,z,{w,h,d,yaw,color:colors[i++%3]}) }
 add('spawn','Старт',maze?-6.5:0,8,{yaw:0})
 add('exit','Шлюз',0,-8)
 for(let n=0;n<count;n++) add('goal','Ядро '+(n+1),maze?(n%2?7:-7):[-5,4,0,6,-6][n%5],count===1?0:6-n*12/(count-1))
 wall(-9,0,1.2,3.8,19);wall(9,0,1.2,3.8,19)
 wall(0,-10,19.2,4.2,1);wall(0,10,19.2,1.3,1)
 if(maze){
  for(let n=0;n<6;n++) wall(n%2?-1.5:1.5,5-n*2,10,2.2,.7)
 }else{
  wall(-3.3,2,3.5,2.8,2.2);wall(3.1,-3,3.6,4.2,2.5)
  wall(-6.5,-4,2.8,4.7,3);wall(6.7,4,2.5,2.1,2.6)
  wall(2.4,6,1.7,1.5,1.7);wall(-2.2,-6.8,1.65,2.2,1.65)
  for(const [x,z] of [[-7.5,8],[7.5,8],[7.5,-8],[-7.5,-8]])wall(x,z,1.5,5,1.5)
 }
 add('light','Свет слева',-4,4,{y:3.5,color:hot?'#ff8b38':'#51caff'})
 add('light','Свет справа',4,-1,{y:3.6,color:ice?'#7deaff':'#ff9645'})
 // Keep every generated core in a clear lane.
 const scene=normalize({name,objects})
 for(const [j,g] of scene.objects.filter(o=>o.type==='goal').entries()){
   const hit=scene.objects.some(o=>o.solid&&Math.abs(g.x-o.x)<o.w/2+.5&&Math.abs(g.z-o.z)<o.d/2+.5)
   if(hit)g.x=maze?(j%2?7:-7):0
 }
 return scene
}
export function context(scene,revision,assets=[],selected=null){
 return {revision,axes:'Y up, metres, floor y=0, centres, yaw degrees, X/Z between -40 and 40',scene,analysis:analyze(scene),selected,assets}
}
export function changes(a,b){
 const map=new Map(a.objects.map(o=>[o.id,o]))
 const added=[],changed=[]
 for(const o of b.objects){
   if(!map.has(o.id))added.push(o.name)
   else if(JSON.stringify(map.get(o.id))!==JSON.stringify(o))changed.push(o.name)
   map.delete(o.id)
 }
 return {added,changed,removed:Array.from(map.values(),o=>o.name)}
}
export function legacy(scene){
 return ['DIMO8',...scene.objects.map(o=>[o.type,o.x,o.y,o.z,o.w,o.h,o.d,o.yaw,+o.solid,...o.color.slice(1).match(/../g).map(s=>parseInt(s,16))].join(' '))].join('\r\n')+'\r\n'
}
