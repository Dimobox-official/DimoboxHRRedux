// Local-only Source import. No files are fetched or copied into the release.
import {openVpk,packArchive} from '../HRMOD_port/pc/tools/source_pack.mjs'
import {readModel} from '../HRMOD_port/pc/tools/source_models.mjs'
import {fileURLToPath} from 'node:url'
import {join,resolve,dirname} from 'node:path'
import {mkdirSync,writeFileSync,renameSync} from 'node:fs'

const here=dirname(fileURLToPath(import.meta.url))
const hl2=process.argv[2]?resolve(process.argv[2]):resolve(here,'../../Half-Life 2/hl2')
const dest=process.argv[3]?resolve(process.argv[3]):join(here,'ModsGame/Sandbox/props.bin')
const libraries=['hl2_misc','hl2_textures'].map(n=>openVpk(join(hl2,n+'_dir.vpk')))
function read(key) {
  key=key.toLowerCase().replaceAll('\\','/').replace(/\/+/g,'/')
  for(const lib of libraries)if(lib.has(key))return lib.get(key)()
  return null
}
const files=new Map()
for(const [id,path] of Object.entries({grenade:'grenade',stunstick:'stunbaton',bugbait:'bugbait',slam:'slam',physcannon:'physics'})){
  const bytes=readModel(read,'models/weapons/w_'+path,0)
  files.set('data/dimobox/'+id+'.dms',bytes)
  console.log(id,bytes.length)
}
// Keep the selection deterministic and avoid fragments, scenery and very large meshes.
const pages=[
 ['Склад','junk','wood_pallet001a Поддон','wood_crate002a Большой ящик','plasticcrate01a Пластиковый ящик','cardboard_box001a Коробка','cardboard_box002a Высокая коробка','cardboard_box004a Широкая коробка'],
 ['Улица','junk','bicycle01a Велосипед','wheebarrow01a Тачка','pushcart01a Тележка','trashbin01a Урна','trashdumpster01a Контейнер','cinderblock01a Шлакоблок'],
 ['Мастерская','junk','sawblade001a Диск пилы','shovel01a Лопата','metalgascan Канистра','metal_paintcan001a Краска','metalbucket01a Ведро','propanecanister001a Баллон'],
 ['Мелочи','junk','watermelon01 Арбуз','terracotta01 Горшок','metalbucket02a Ведёрко','garbage_coffeemug001a Кружка','garbage_milkcarton002a Молоко','popcan01a Банка'],
 ['Гостиная','c17','furniturearmchair001a Кресло','furniturecouch001a Диван','furnituretable001a Стол','furnituredresser001a Комод','furniturecupboard001a Шкаф','furnitureshelf001a Полки'],
 ['Квартира','c17','furniturebed001a Кровать','furniturebathtub001a Ванна','furniturefridge001a Холодильник','furniturestove001a Плита','furniturewashingmachine001a Стиральная машина','furnitureradiator001a Батарея'],
 ['Вокзал','trainstation','bench_indoor001a Скамья','benchoutdoor01a Лавка','trashcan_indoor001a Мусорный бак','payphone001a Таксофон','clock01 Часы','traincar_seats001 Сиденья'],
 ['Город','c17','briefcase001a Портфель','suitcase001a Чемодан','bench01a Скамейка','cashregister01a Касса','display_cooler01a Витрина','lockers001a Шкафчики'],
 ['Кабинет','interiors','furniture_desk01a Письменный стол','furniture_chair01a Стул','furniture_lamp01a Торшер','furniture_shelf01a Стеллаж','furniture_couch02a Софа','vendingmachinesoda01a Автомат напитков'],
 ['Оборудование','lab','monitor01a Монитор','monitor02 Дисплей','harddrive01 Компьютер','citizenradio Радио','reciever01a Приёмник','desklamp01 Лампа'],
 ['Лаборатория','lab','cactus Кактус','clipboard Планшет','binderblue Синяя папка','jar01a Колба','chess Шахматы','huladoll Фигурка'],
 ['Исследования','lab','filecabinet02 Картотека','box01a Короб архивов','kennel_physics Клетка','partsbin01 Органайзер','miniteleport Телепорт','hev_case Футляр HEV'],
 ['Подсобка','wasteland','laundry_basket001 Корзина','laundry_cart001 Бельевая тележка','laundry_washer001a Стиральный автомат','laundry_dryer001 Сушилка','kitchen_stove001a Печь','kitchen_shelf001a Кухонный стеллаж'],
 ['Пост охраны','wasteland','controlroom_chair001a Рабочее кресло','controlroom_desk001a Пульт','controlroom_filecabinet001a Тумба','controlroom_monitor001a Экран','controlroom_storagecloset001a Шкаф охраны','prison_metalbed001a Койка'],
 ['Инструменты','c17','tools_wrench01a Ключ','tools_pliers01a Плоскогубцы','pushbroom Щётка','computer01_keyboard Клавиатура','chair_office01a Офисное кресло','chair_stool01a Табурет'],
 ['Столовая','wasteland','cafeteria_bench001a Скамья столовой','cafeteria_table001a Обеденный стол','kitchen_fridge001a Холодильный шкаф','kitchen_counter001a Кухонная тумба','prison_sink001a Раковина','prison_shelf001a Полка']
]
const labels=[]
for(const [section,dir,...rows] of pages)for(const row of rows){
  const [name,...label]=row.split(' '),path='models/props_'+dir+'/'+name.toLowerCase()
  try{
    const bytes=readModel(read,path,0)
    if(bytes.length>4*1024*1024)throw Error('oversize')
    files.set('data/dimobox/props/'+labels.length+'.dms',bytes)
    labels.push(section+'\t'+label.join(' '))
  }catch(e){console.warn('Skipped',path,e.message)}
}
if(!labels.length)throw Error('No supported props')
files.set('data/dimobox/props/index.txt',Buffer.from(labels.join('\n')+'\n'))
const result=packArchive(files)
mkdirSync(dirname(dest),{recursive:true})
writeFileSync(dest+'.partial',result)
renameSync(dest+'.partial',dest)
console.log(labels.length,'props + 5 weapons,',result.length,'bytes:',dest)
