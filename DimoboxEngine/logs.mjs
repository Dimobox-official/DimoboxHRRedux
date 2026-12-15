// node logs.mjs [scene_*.jsonl | save] [#ID | имя | проблемы | модель | воздух | связи | коллизия]
// Можно импортировать report и в редакторе. Node нужен только для чтения файлов CLI.
const finite = Number.isFinite
const fmt = x => finite(x) ? String(+x.toFixed(3)) : '?'
const yes = x => x === true ? 'да' : x === false ? 'нет' : '?'
const array = v => Array.isArray(v) ? v : []
function short(v, n = 64) {
  const s = String(v ?? '').replace(/[\x00-\x1f\x7f]+/g, ' ').trim()
  return s.length > n ? s.slice(0,n-1)+'…' : s
}
const link = item => item && Number.isInteger(item.id) ? '#'+item.id+' '+short(item.name,28) : '?'
function rotation(m) {
  if (!Array.isArray(m) || m.length !== 16) return '?'
  const [x,y,z] = [0,4,8].map(i => m.slice(i,i+3))
  if (![...x,...y,...z].every(finite)) return '?'
  for (const axis of [x,y,z]) {
    const l = Math.hypot(...axis)
    if (l < 1e-8) return '?'
    for (let k=0;k<3;k++) axis[k] /= l
  }
  const det = x[0]*(y[1]*z[2]-y[2]*z[1]) + x[1]*(y[2]*z[0]-y[0]*z[2]) + x[2]*(y[0]*z[1]-y[1]*z[0])
  if (det < .9999) return '? (отражение или сдвиг осей)'
  const r = Math.hypot(x[0],x[1])
  const yaw = r > 1e-6 ? Math.atan2(x[1],x[0]) : Math.atan2(-y[0],y[1])
  return [yaw,Math.atan2(-x[2],r),r>1e-6 ? Math.atan2(y[2],z[2]) : 0]
    .map(a => +((180/Math.PI)*a).toFixed(1)+'°').join('/')
}

function hints(e) {
  const checks = []
  if (e.expected_mesh && e.has_model === false && !e.destroyed) checks.push('модель')
  if (e.has_collider && (e.hidden || e.destroyed || e.visible === false)) checks.push('коллизия')
  if ([...array(e.actions), ...array(e.controls)].some(a => a?.path && a.target === null)) checks.push('связи')
  if (!e.destroyed && e.support_hint === 'possibly_airborne') checks.push('воздух')
  return checks
}

function card(e, checks) {
  const pos = array(e.position).slice(0,3).map(fmt).join(', ') || '?'
  const support = {near_floor:'рядом пол',near_wall:'рядом стена',possibly_airborne:'возможно без опоры'}[e.support_hint] || 'неизвестно'
  const kids = array(e.children)
  const children = kids.slice(0,5).map(c => '#'+(c?.id ?? '?')).join(', ') + (kids.length>5 ? ' +'+(kids.length-5) : '')
  const edges = [...array(e.actions), ...array(e.controls)].filter(Boolean)
  const actions = edges.slice(0,3).map(a => {
    const target = a.target ? link(a.target) : short(a.path,30)+'?'
    return (short(a.event || 'Управляет',24)+' → '+target+' '+short(a.func,28)+(a.delay>0?' +'+fmt(a.delay)+'с':'')).trim()
  })
  if (edges.length > 3) actions.push('Ещё связей '+(edges.length-3))
  const dist = key => finite(e[key+'_gap_m']) ? fmt(e[key+'_gap_m'])+' м от границы'
    : finite(e[key+'_m']) ? fmt(e[key+'_m'])+' м от центра' : '?'
  const notes = {'модель':'проверь путь модели и заглушки', 'коллизия':'проверь скрытый коллайдер',
    'связи':'проверь пути целей', 'воздух':'проверь подвес или крепление'}
  const model = e.model ? short(e.model,88) + (e.instance_inferred ? ' (по матрице)' : '') :
    e.expected_mesh === false && e.has_model === false ? 'не запрошена' : yes(e.has_model)
  return [
    link(e)+' · '+short(e.kind,20)+' · '+short(e.template,48),
    'XYZ ['+pos+'] м · поворот Z/Y/X '+rotation(e.matrix),
    'Активен '+yes(e.active)+' · видим '+yes(e.visible)+' · скрыт '+yes(e.hidden)+' · уничтожен '+yes(e.destroyed),
    'Модель '+model+' · коллизия '+yes(e.has_collider),
    'Опора '+support+' · пол '+dist('floor')+' · стена '+dist('wall'),
    'Родитель '+(e.parent ? link(e.parent) : '—')+' · дети '+(children || '—')+' · скрипт '+yes(e.script),
    e.kind==='button' && 'Кнопка заблокирована '+yes(e.locked)+' · использована '+yes(e.used)+' · недоступна '+yes(e.unusable),
    e.kind==='counter' && 'Счётчик '+fmt(e.counter)+' из '+fmt(e.need),
    e.kind==='trigger' && 'Внутри '+yes(e.inside)+' · одноразовый '+yes(e.once),
    e.kind==='lift' && 'Этап лифта '+fmt(e.lift_stage)+' · путь '+short(e.lift_path),
    array(e.guards).length && 'Условия '+short(e.guards.join(', '),80),
    e.next && 'Далее '+short(e.next),
    ...actions,
    checks.map(k => notes[k]).join(', ')
  ].filter(Boolean).join('\n')
}

export function report(text, query = '', limit = 5) {
  const q = String(query).trim().toLowerCase()
  const id = /^(?:#|id\s*[:=]?\s*)?(\d+)$/.exec(q)
  const max = Math.min(20,Math.max(1,Math.trunc(limit) || 5))
  let meta, total = 0, broken = 0, matches = 0, checksCount = 0
  const selected = [], incoming = []
  let incomingCount = 0
  for (const row of String(text).split('\n')) {
    if (!row.trim()) continue
    let e
    try { e = JSON.parse(row.trim()) } catch { broken++; continue }
    if (e?.record === 'map') { meta = e; continue }
    if (e?.record !== 'entity' || !Number.isInteger(e.id)) { broken++; continue }
    total++
    if (id) {
      for (const edge of [...array(e.actions), ...array(e.controls)]) {
        if (edge?.target?.id !== Number(id[1])) continue
        if (++incomingCount <= 4) incoming.push(link(e)+' · '+short(edge.event || 'Управляет',24)+' → '+(short(edge.func,36)||'#'+id[1]))
      }
    }
    const checks = hints(e)
    if (checks.length) checksCount++
    const ok = !q || (id ? e.id === Number(id[1]) :
      ['проблемы','проблема','issues','проверить'].includes(q) ? checks.length :
      ['модель','воздух','связи','коллизия'].includes(q) ? checks.includes(q) :
      [e.name,e.kind,e.template,e.chain,e.model,e.support_hint].some(v=>String(v??'').toLowerCase().includes(q)))
    if (!ok) continue
    matches++
    // Сортируем только короткий список. Сначала точное имя и проверки модели, затем прочие.
    const rank = q && String(e.name).toLowerCase()===q ? 0 : checks.includes('модель') ? 1 :
      checks.includes('коллизия') ? 2 : checks.includes('связи') ? 3 : checks.length ? 4 : 5
    if (selected.length >= max && selected.at(-1).rank <= rank) continue
    selected.push({e,checks,rank})
    selected.sort((a,b)=>a.rank-b.rank)
    if (selected.length>max) selected.pop()
  }
  const lines = [
    'Карта '+short(meta?.map || '?',96)+' · Z вверх · объектов '+total+' · для проверки '+checksCount,
    'Скрипты загружены '+yes(meta?.scripts_ok)+' · неизвестных вызовов '+fmt(meta?.unknown_calls),
    'Подсказки требуют проверки. Расстояния оценены лучами. ? означает отсутствие данных.',
    broken ? 'Пропущено строк '+broken : '',
    meta && finite(meta.entities) && total !== meta.entities ? 'Неполный журнал, ожидалось объектов '+meta.entities : '',
    !meta ? 'Нет заголовка карты' : '',
    incomingCount && 'Входящих связей '+incomingCount+' · показано '+incoming.length,
    ...incoming,
    !matches ? 'Совпадений нет' : ''
  ].filter(Boolean)
  let result = lines.join('\n'), shown = 0
  for (const {e,checks} of selected) {
    const block = card(e,checks)
    if (result.length+block.length > 4890) break
    result+='\n\n'+block
    shown++
  }
  return result+'\n\nПоказано '+shown+' из '+matches+' · поиск по #ID, имени или слову «проблемы»'
}

async function cli() {
  const builtin = name => import('node:'+name)
  const fs = await builtin('fs/promises'), path = await builtin('path'), url = await builtin('url')
  if (url.pathToFileURL(process.argv[1]).href !== import.meta.url) return
  const [, ,input,...query] = process.argv
  let file = input || url.fileURLToPath(new URL('../HRMOD_port/release_beta37/DimoboxHRRedux_PC/save/',import.meta.url))
  if ((await fs.stat(file)).isDirectory()) {
    const entries = (await fs.readdir(file,{withFileTypes:true})).filter(f=>f.isFile() && /^scene_.*\.jsonl$/i.test(f.name))
    if (!entries.length) throw Error('В папке нет файлов scene_*.jsonl')
    const logs = await Promise.all(entries.map(async e=>{
      const name = path.join(file,e.name)
      return {name,time:(await fs.stat(name)).mtimeMs}
    }))
    file = logs.sort((a,b)=>b.time-a.time || b.name.localeCompare(a.name))[0].name
  }
  console.log(report(await fs.readFile(file,'utf8'),query.join(' ')))
}
if (typeof process !== 'undefined' && process.versions?.node && process.argv[1]) {
  cli().catch(e=>{ console.error('Ошибка чтения журнала. '+e.message); process.exitCode = 1 })
}
