// Read-only checks on scene audit dumps. Pass scene_*.jsonl files or a save directory.
// No archive or game executable is needed; support directions measured on the map RHM.
import { readFileSync, readdirSync, statSync } from 'node:fs';
import { join, basename } from 'node:path';
import assert from 'node:assert/strict';

export function checkPlacements(file, entities) {
    const name=basename(file).toLowerCase();
    const root=entities.filter(x=>x.record==='entity' && !x.parent);
    const kind=t=>root.filter(x=>x.template===t);
    function one(n) {
        const a=root.filter(e=>e.name===n);
        assert.equal(a.length,1,n);
        return a[0];
    }
    const tests=[];
    // Local X of sign arms points into the wall. Local +Y is the back
    // of the bench (all vertices above 0.93 m on the intact RHM).
    if (name.startsWith('scene_2ndlevel_rhm')) {
        assert(one('sign_05_a_adv_01_000').matrix[1]>.99);
        assert(one('sign_04_b_adv_02_000').matrix[1]<-.99);
        assert(one('bench_01_a_015').matrix[4]<-.99);
        tests.push('station facade');
    }
    if (name.startsWith('scene_mid1_rhm')) {
        assert(one('bench_01_a_004').matrix[4]>.99);
        assert(one('sign_05_a_adv_01_003').matrix[1]<-.99);
        tests.push('metro facade');
    }
    if (name.startsWith('scene_level2_rhm')) {
        assert(one('bench_01_a_000').matrix[4]>.95);
        assert(one('bench_01_a_008').matrix[4]<-.4);
        tests.push('level2 seats');
    }
    if (name.startsWith('scene_midcity3_rhm')) {
        const g=kind('tk_glass_univ_des_01_b');
        assert.equal(g.length,5);
        // Long local Y follows the diagonal in each of the two openings.
        for (const e of g) {
            const m=e.matrix;
            const expected=e.position[1]>0?1:-1;
            assert(m[4]*m[5]*expected>.49,e.name);
        }
        const duplicate=one('tk_glass_univ_des_01_b_001');
        assert(duplicate.instance>=0 && duplicate.has_collider);
        assert.equal(duplicate.instance,one('tk_glass_univ_des_01_b_002').instance);
        const doors=kind('hospital_doors_glass_des_01_a').filter(e=>Math.abs(e.matrix[1])>.9);
        assert.equal(doors.length,6);
        for (const e of doors) assert(e.matrix[1]>.99,e.name);
        tests.push('hospital glass and shared pane');
    }
    if (name.startsWith('scene_dlc1_factory_inside')) {
        const panes=kind('ms_factory_window_02');
        assert.equal(panes.length,6);
        for (const e of panes) assert(e.matrix[0]*e.matrix[1]<-.49,e.name);
        tests.push('factory frames');
    }
    const nets=kind('fence_net_01_a').filter(e=>!e.children.length && Math.abs(e.matrix[1])>.1);
    const posts=entities.filter(e=>e.template==='fence_post_01_a');
    if (nets.length && posts.length) {
        // Most 2.14 m spans reach another post. In low3b three rows end at
        // sciana_13. The upper ends of two rows sit over a lower post.
        // Check the measured wall vertices separately instead of relaxing
        // the post test globally (low3 and low3b share the same RHM name).
        const walls=[ [114.779,-20.559], [121.47,-24.423], [-2.576,50.785], [107.385,-16.291] ];
        let joined=0, wall=0;
        for (const e of nets) {
            const tip=e.position.map((v,k)=>v+2.14*e.matrix[4+k]);
            if (posts.some(p=>Math.hypot(...tip.map((v,k)=>v-p.position[k]))<.2)) ++joined;
            else if (name.startsWith('scene_level_majkel_rhm') &&
                     walls.some(([x,y])=>Math.hypot(x-tip[0],y-tip[1])<.43)) ++wall;
            else assert.fail(name+' unsupported span '+e.name+' at '+tip.join(', '));
        }
        tests.push('fences '+joined+' post / '+wall+' wall / '+nets.length+' total');
    }
    return tests;
}

const files=process.argv.slice(2).flatMap(f=>statSync(f).isFile()?[f]:readdirSync(f)
    .filter(n=>/^scene_.*\.jsonl$/i.test(n)).map(n=>join(f,n)));
let checked=0;
for (const f of files) {
    const tests=checkPlacements(f,readFileSync(f,'utf8').trim().split(/\r?\n/).map(x=>JSON.parse(x)));
    if (tests.length) console.log(basename(f),tests.join(', '));
    checked+=tests.length;
}
assert(checked>0,'Pass at least one scene dump containing a covered fixture');
