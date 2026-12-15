// World coordinates in metres, Y up. Three.js positive yaw turns +X towards -Z.
const EDGE = 40, R = .35, H = 1.75, EPS = 1e-8, PICKUP = 1;
const CELL = 4, N = 2 * EDGE / CELL;
const cell = x => Math.max(0, Math.min(N - 1, Math.floor((x + EDGE) / CELL)));
const label = o => o.name || o.id || o.type;
const marker = o => o.type === 'goal' || o.type === 'exit';
const geometry = o => o.type === 'box' || o.type === 'model';

function bounds(o) {
  const angle = (o.yaw || 0) * Math.PI / 180;
  const c = Math.cos(angle), s = Math.sin(angle), a = o.w / 2, b = o.d / 2;
  const w = Math.abs(c) * a + Math.abs(s) * b;
  const d = Math.abs(s) * a + Math.abs(c) * b;
  return {o, c, s, a, b, x0:o.x-w, x1:o.x+w, z0:o.z-d, z1:o.z+d,
    y0:o.y-o.h/2, y1:o.y+o.h/2};
}

// Separating axes of the two oriented footprints. Touching faces are OK.
function overlaps(A, B) {
  if (A.y0 >= B.y1-EPS || A.y1 <= B.y0+EPS || A.z0 >= B.z1-EPS || A.z1 <= B.z0+EPS) return false;
  const x = B.o.x-A.o.x, z = B.o.z-A.o.z;
  const c = Math.abs(A.c*B.c + A.s*B.s), s = Math.abs(A.c*B.s - A.s*B.c);
  const inside = (p,q) =>
    Math.abs(x*p.c - z*p.s) < p.a + q.a*c + q.b*s - EPS &&
    Math.abs(x*p.s + z*p.c) < p.b + q.a*s + q.b*c - EPS;
  return inside(A,B) && inside(B,A);
}

// Sweep a circle against the four faces and the rounded corners in local XZ.
// The earliest contact normal lets the remainder slide along a rotated wall.
function sweep(p, x, z, dx, dz, hit) {
  x -= p.o.x; z -= p.o.z;
  const {c,s,a,b} = p;
  const u = x*c-z*s, v = x*s+z*c, du = dx*c-dz*s, dv = dx*s+dz*c;
  function record(t, nu, nv) {
    if (t >= -EPS && t < hit.t) {
      hit.t = Math.max(0,t);
      hit.nx = nu*c + nv*s;
      hit.nz = -nu*s + nv*c;
    }
  }
  if (Math.abs(du) > EPS) {
    const n = -Math.sign(du), t = (n*(a+R)-u)/du;
    if (Math.abs(v+t*dv) <= b) record(t,n,0);
  }
  if (Math.abs(dv) > EPS) {
    const n = -Math.sign(dv), t = (n*(b+R)-v)/dv;
    if (Math.abs(u+t*du) <= a) record(t,0,n);
  }
  const len2 = du*du+dv*dv;
  for (let i=-1; i<=1; i+=2) for (let j=-1; j<=1; j+=2) {
    const X = u-i*a, Z = v-j*b, dot = X*du + Z*dv;
    if (dot >= 0) continue;
    const disc = dot*dot - len2*(X*X+Z*Z-R*R);
    if (disc <= 0) continue;
    const t = (-dot-Math.sqrt(disc))/len2;
    const nu = (X+t*du)/R, nv = (Z+t*dv)/R;
    if (nu*i >= 0 && nv*j >= 0) record(t,nu,nv);
  }
}

function build(rects) {
  const cells = Array.from({length:N*N}, () => []);
  const L = EDGE-R;
  for (const p of rects) {
    if (p.o.solid === false || p.y1 <= 0 || p.y0 >= H ||
        p.x0 > EDGE || p.x1 < -EDGE || p.z0 > EDGE || p.z1 < -EDGE) continue;
    // Pad buckets by at least the largest clearance used by the navigation grid.
    for (let j=cell(p.z0-.4); j<=cell(p.z1+.4); ++j)
      for (let i=cell(p.x0-.4); i<=cell(p.x1+.4); ++i) cells[i+j*N].push(p);
  }
  function blocked(x,z,radius=R) {
    if (!(Math.abs(x)<=L && Math.abs(z)<=L)) return true;
    for (const p of cells[cell(x)+cell(z)*N]) {
      const X = x-p.o.x, Z = z-p.o.z;
      const a = Math.max(0, Math.abs(X*p.c-Z*p.s)-p.a);
      const b = Math.max(0, Math.abs(X*p.s+Z*p.c)-p.b);
      if (a*a+b*b < radius*radius-EPS) return true;
    }
    return false;
  }
  let stamp = 0;
  function move(x,z,dx,dz) {
    if (blocked(x,z) || !Number.isFinite(dx*dx+dz*dz)) return {x,z};
    for (let pass=0; pass<4 && dx*dx+dz*dz>EPS*EPS; ++pass) {
      const hit = {t:1,nx:0,nz:0};
      if (Math.abs(x+dx)>L) {
        hit.t = (Math.sign(dx)*L-x)/dx;
        hit.nx = -Math.sign(dx);
      }
      if (Math.abs(z+dz)>L) {
        const t = (Math.sign(dz)*L-z)/dz;
        if (t<hit.t) { hit.t=t; hit.nx=0; hit.nz=-Math.sign(dz); }
      }
      ++stamp;
      const X=x+hit.t*dx, Z=z+hit.t*dz;
      for (let j=cell(Math.min(z,Z)); j<=cell(Math.max(z,Z)); ++j)
        for (let i=cell(Math.min(x,X)); i<=cell(Math.max(x,X)); ++i)
          for (const p of cells[i+j*N]) {
            if (p.stamp === stamp) continue;
            p.stamp = stamp;
            sweep(p,x,z,dx,dz,hit);
          }
      const t = hit.t < 1 ? Math.max(0,hit.t-EPS/Math.hypot(dx,dz)) : 1;
      x += dx*t; z += dz*t;
      const dot = dx*hit.nx + dz*hit.nz;
      dx = (dx-dot*hit.nx)*(1-hit.t); dz = (dz-dot*hit.nz)*(1-hit.t);
    }
    return {x,z};
  }
  return {blocked,move,cells};
}

export function makeWorld(scene) {
  const {blocked,move} = build(scene.objects.filter(geometry).map(bounds));
  return {blocked,move};
}

// One bounded floor flood fill for all goals. The extra clearance guarantees
// the whole edge between neighbouring samples is safe, even near a corner.
const STEP = .25;
function reachableFrom(start, world) {
  const n = EDGE*2/STEP + 1, r = Math.hypot(R,STEP/2);
  const seen = new Uint8Array(n*n), queue = new Int32Array(n*n);
  const pos = i => (i-(n-1)/2)*STEP;
  const index = x => Math.round(x/STEP)+(n-1)/2;
  let head=0, tail=0, budget=3000000;
  function visit(i,j) {
    const k=i+j*n;
    if (seen[k]) return;
    seen[k]=1;
    const x=pos(i), z=pos(j);
    budget -= world.cells[cell(x)+cell(z)*N].length;
    if (world.blocked(x,z,r)) return;
    seen[k]=2;
    queue[tail++]=k;
  }
  // Connect the exact spawn to nearby grid nodes via verified straight paths.
  for (let i=index(start.x)-1; i<=index(start.x)+1; ++i)
    for (let j=index(start.z)-1; j<=index(start.z)+1; ++j) {
      const end=world.move(start.x,start.z,pos(i)-start.x,pos(j)-start.z);
      if (Math.hypot(end.x-pos(i),end.z-pos(j)) < EPS) visit(i,j);
    }
  while (head<tail && budget>0) {
    const k=queue[head++], i=k%n, j=Math.floor(k/n);
    visit(i-1,j); visit(i+1,j); visit(i,j-1); visit(i,j+1);
  }
  if (budget<=0) return null;
  return goal => {
    if (Math.hypot(start.x-goal.x,start.z-goal.z)<=PICKUP) return true;
    const cx=index(goal.x), cz=index(goal.z), d=Math.ceil(PICKUP/STEP);
    for (let i=Math.max(0,cx-d); i<=Math.min(n-1,cx+d); ++i)
      for (let j=Math.max(0,cz-d); j<=Math.min(n-1,cz+d); ++j)
        if (seen[i+j*n]===2 && Math.hypot(pos(i)-goal.x,pos(j)-goal.z)<=PICKUP) return true;
    return false;
  };
}

export function analyze(scene) {
  const issues=[], intersections=[], routes=[], rects=[], starts=[], targets=[], counts={};
  const warn = msg => { if (issues.length<48) issues.push(msg); };
  for (const o of scene.objects) {
    counts[o.type]=(counts[o.type]||0)+1;
    if (![o.x,o.y,o.z,o.yaw??0].every(Number.isFinite) ||
        (geometry(o) && ![o.w,o.h,o.d].every(n=>Number.isFinite(n)&&n>0))) {
      warn(`Некорректная геометрия «${label(o)}»`); continue;
    }
    if (o.type==='spawn') starts.push(o);
    if (marker(o)) targets.push(o);
    if (geometry(o)) {
      const p=bounds(o);
      rects.push(p);
      if (p.y1<=0) warn(`«${label(o)}» под полом`);
      if (Math.max(p.x1,-p.x0,p.z1,-p.z0)>EDGE+EPS) warn(`«${label(o)}» за краем карты`);
    } else if (Math.max(Math.abs(o.x),Math.abs(o.z))>EDGE) warn(`«${label(o)}» вне карты`);
  }
  const world = build(rects);
  const start = starts[0];
  if (!start) issues.unshift('Нет точки старта');
  else if (starts.length>1) issues.unshift('Лишние точки старта. Проверена первая');
  if (!counts.exit) issues.unshift('Нет выхода');
  const blockedStart = start && world.blocked(start.x,start.z);
  if (blockedStart) issues.unshift('Старт внутри препятствия или за границей карты');
  if (targets.length) {
    const test = start && !blockedStart ? reachableFrom(start,world) : null;
    if (start && !blockedStart && !test) issues.unshift('Слишком плотная сцена для проверки пути');
    for (const goal of targets) {
      const reachable = test ? test(goal) : null;
      routes.push({id:goal.id,reachable});
      if (reachable===false) warn(`Нет пути к «${label(goal)}» по сетке 25 см`);
    }
  }
  rects.sort((a,b)=>a.x0-b.x0);
  let budget=100000;
  scan: for (let i=0; i<rects.length; ++i) {
    const a=rects[i];
    for (let j=i+1; j<rects.length && rects[j].x0<a.x1-EPS; ++j) {
      if (--budget<=0 || intersections.length>=48) {
        issues.push('Показана только часть проверок пересечений'); break scan;
      }
      const b=rects[j];
      if (overlaps(a,b)) {
        intersections.push([a.o.id,b.o.id]);
        warn(`Пересечение «${label(a.o)}» и «${label(b.o)}»`);
      }
    }
  }
  return {issues,counts,intersections,routes,player:{radius:R,height:H,pickupRadius:PICKUP},
    floor:{y:0,xz:[-EDGE,EDGE],gridStep:STEP},startId:start?.id??null};
}
