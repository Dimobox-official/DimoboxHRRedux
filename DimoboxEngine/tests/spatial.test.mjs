import {test} from 'node:test';
import assert from 'node:assert/strict';
import {analyze, makeWorld} from '../spatial.mjs';

const box = (id, opts={}) => ({id,type:'box',solid:true,x:0,y:1,z:0,w:4,h:2,d:1,yaw:0,...opts});
const scene = (...objects) => ({objects:[box('s',{type:'spawn',z:-5}),box('e',{type:'exit',z:5}),...objects]});
const near = (x,y) => assert.ok(Math.abs(x-y)<1e-5,`${x} ≠ ${y}`);

test('body clearance, XZ edges and non-solid geometry',()=>{
  const world = makeWorld(scene(box('lamp',{y:2.75}),box('rug',{y:-1}),box('fog',{solid:false})));
  assert.equal(world.blocked(0,0),false);
  assert.equal(world.blocked(39.66,0),true);
  assert.equal(world.blocked(-39.65,0),false);
  const {x,z}=world.move(0,0,-100,150);
  near(x,-39.65); near(z,39.65);
  assert.equal(makeWorld(scene(box('low',{type:'model',y:2.74}))).blocked(0,0),true);
});

test('continuous sweep cannot tunnel through thin walls across multiple grid cells',()=>{
  const world = makeWorld(scene(box('wall',{w:50,d:.002})));
  const {x,z}=world.move(-12,-38,26,76);
  near(z,-.351); near(x,14);
  assert.equal(world.blocked(x,z),false);
  near(world.move(x,z,0,1).z,z);
  near(world.move(x,z,0,-1).z,z-1);
});

test('Three.js yaw sign and diagonal sliding',()=>{
  const world=makeWorld(scene(box('wall',{w:20,yaw:45})));
  assert.equal(world.blocked(3,-3),true);
  assert.equal(world.blocked(3,3),false);
  const {x,z}=world.move(0,-4,0,8);
  near((x+z)/Math.SQRT2,-.85);
  assert.ok(x<0 && z>0);
  assert.equal(world.blocked(x,z),false);
});

test('corner contact has a circular radius and allows a glancing pass',()=>{
  const world=makeWorld(scene(box('corner',{w:2,d:2})));
  assert.equal(world.blocked(1.3,1.3),false);
  const {x,z}=world.move(-5,-5,9,9);
  near(x,-1-.35/Math.SQRT2); near(z,x);
  near(world.move(-5,-1.36,9,0).x,4);
});

test('separating axes reject overlapping AABBs and touching faces',()=>{
  const pair=[box('a',{yaw:45}),box('b',{yaw:45,z:1.6})];
  assert.deepEqual(analyze(scene(...pair)).intersections,[]);
  assert.deepEqual(analyze(scene(...pair,box('c',{y:3}))).intersections,[]);
  assert.deepEqual(analyze(scene(box('a'),box('b',{z:1}))).intersections,[]);
  assert.deepEqual(analyze(scene(...pair.map(p=>({...p,z:p.z/2})))).intersections,[['a','b']]);
});

test('reachability checks every goal within collection radius, including goals near walls',()=>{
  const goal = box('g',{type:'goal',z:-.4});
  const sealed = analyze(scene(box('wall',{w:80}),goal));
  assert.deepEqual(sealed.routes,[{id:'e',reachable:false},{id:'g',reachable:true}]);
  assert.equal(sealed.issues.length,1);
  const open = analyze(scene(box('wall',{w:78}),goal));
  assert.ok(open.routes.every(r=>r.reachable));
  const invalid = analyze(scene(box('spawn cover',{z:-5})));
  assert.ok(invalid.issues[0].includes('Старт'));
  assert.equal(invalid.routes[0].reachable,null);
});
