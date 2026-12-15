import * as T from 'three'
import {Reflector} from 'three/addons/objects/Reflector.js'
import {mergeGeometries} from 'three/addons/utils/BufferGeometryUtils.js'

// Night shift on Meridian Avenue. All geometry, signs and textures generated locally.
export function create(scene,camera,renderer,quality,fire=false) {
  let seed=8127
  const rand=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296)
  const pi=Math.PI,cyan=0x40edff,amber=0xff9a41,rose=0xff3277,mint=0x53ffbc
  const add=(o,x=0,y=0,z=0)=>{o.position.set(x,y,z);scene.add(o);return o}
  const canvas=(w,h,draw)=>{
    const el=document.createElement('canvas');el.width=w;el.height=h
    draw(el.getContext('2d'))
    const tex=new T.CanvasTexture(el);tex.colorSpace=T.SRGBColorSpace;return tex
  }
  scene.background=new T.Color(0x324d6b)
  scene.fog=new T.FogExp2(0x365375,.023)
  renderer.toneMappingExposure=1.07
  camera.fov=65;camera.near=.08;camera.far=300;camera.updateProjectionMatrix()
  add(new T.HemisphereLight(0xb9d7ff,0x765590,1.12))
  const moon=add(new T.DirectionalLight(0x9bd5ff,1.25),9,22,-23)
  add(moon.target,0,0,-12)
  if(quality) {
    moon.castShadow=true
    const c=moon.shadow.camera
    Object.assign(c,{left:-22,right:22,top:19,bottom:-19,near:1,far:90});c.updateProjectionMatrix()
    moon.shadow.mapSize.setScalar(quality===2?2048:1024);moon.shadow.normalBias=.035
  }
  const halo=canvas(128,128,c=>{
    const f=c.createRadialGradient(64,64,0,64,64,64)
    for(const [r,a] of [[0,1],[.08,.72],[.25,.25],[.5,.07],[1,0]]) f.addColorStop(r,'rgba(255,255,255,'+a+')')
    c.fillStyle=f;c.fillRect(0,0,128,128)
  })
  const glowMats=new Map(),mist=[]
  function glow(x,y,z,color,w,h,steam=false) {
    if(!glowMats.has(color)) glowMats.set(color,new T.SpriteMaterial({map:halo,color,blending:T.AdditiveBlending,transparent:true,opacity:.64,depthWrite:false}))
    const s=add(new T.Sprite(steam?glowMats.get(color).clone():glowMats.get(color)),x,y,z)
    s.scale.set(w,h,1)
    if(steam)mist.push({s,x,z,phase:rand()})
    return s
  }
  const hull=[],lamps=[],cube=new T.BoxGeometry(),tmp=new T.Object3D()
  function box(x,y,z,w,h,d,color,power=0,tilt=0) {
    tmp.position.set(x,y,z);tmp.scale.set(w,h,d);tmp.rotation.set(0,0,tilt);tmp.updateMatrix()
    ;(power?lamps:hull).push([tmp.matrix.clone(),new T.Color(color).multiplyScalar(power||1)])
  }
  const cladding=canvas(512,512,c=>{
    const saved=seed
    c.fillStyle='#dededf';c.fillRect(0,0,512,512)
    for(let i=0;i<1300;i++){
      c.fillStyle=rand()<.5?'#18283c0a':'#ffffff21'
      c.fillRect(rand()*512,rand()*512,1+rand()*4,rand()*150)
    }
    for(let i=0;i<4;i++)for(let j=0;j<4;j++) {
      const x=i*128,y=j*128
      c.strokeStyle='#7d8691';c.strokeRect(x+.5,y+.5,127,127)
      c.strokeStyle='#ffffffa0';c.strokeRect(x+2.5,y+2.5,124,124)
      c.fillStyle='#475465'
      for(const dx of [6,120])for(const dy of [6,120])c.fillRect(x+dx,y+dy,2,2)
      if((i+j*3)%5===0)for(let k=0;k<8;k++)c.fillRect(x+68,y+10+k*4,42,2)
    }
    seed=saved
  })
  cladding.anisotropy=quality?4:1
  function batch(data,lit) {
    const b=add(new T.InstancedMesh(cube,lit?new T.MeshBasicMaterial():new T.MeshStandardMaterial({map:cladding,roughness:.58,metalness:.22}),data.length))
    data.forEach(([matrix,col],i)=>{b.setMatrixAt(i,matrix);b.setColorAt(i,col)})
    b.castShadow=b.receiveShadow=!lit&&!!quality
  }
  const signMats=['ION','09','ARC','METRO','OX','NOVA'].map((name,i)=>{
    const map=canvas(256,640,c=>{
      const accent=['#ff3366','#29f6ff','#ffad44','#3edcff','#69ffd5','#ff5f87'][i]
      c.fillStyle='#061322';c.fillRect(0,0,256,640)
      c.strokeStyle=c.fillStyle=accent;c.lineWidth=7;c.strokeRect(7,7,242,626)
      c.beginPath();c.arc(128,118,66,0,2*pi);c.stroke()
      for(let j=0;j<3;j++) {c.beginPath();c.moveTo(83+j*25,145);c.lineTo(120+j*25,86);c.stroke()}
      c.shadowColor=accent;c.shadowBlur=15
      c.textAlign='center';c.textBaseline='middle'
      c.font='900 '+Math.floor(362/name.length)+'px Arial'
      ;[...name].forEach((letter,j)=>c.fillText(letter,128,214+(j+.5)*363/name.length))
      for(let j=0;j<16;j++)c.fillRect(24+13*j,585,3+(j*7%8),24)
      c.fillStyle='#05112066';for(let j=0;j<640;j+=6)c.fillRect(0,j,256,2)
    })
    return new T.MeshBasicMaterial({map,color:new T.Color().setScalar(2.8),side:T.DoubleSide})
  })
  const panel=new T.PlaneGeometry(2.05,5.1)
  for(const side of [-1,1]) {
    const X=n=>side*n
    box(X(6.6),.07,-43,3.8,.14,176,0x435169)
    box(X(4.78),.17,-43,.18,.16,176,0x8795a7)
    for(let i=0;i<18;i++) {
      const z=24-9*i+(side>0?3:0), height=10+rand()*22
      const color=[cyan,amber,rose,cyan,mint,amber][(i+(side>0?2:0))%6]
      const steel=[0x30405a,0x222c40,0x40516a,0x213044][i%4]
      box(X(12),height/2,z,8,height,8.85,steel)
      box(X(8),2.1,z,1.2,4.2,8.7,0x101c2c)
      box(X(7.5),4.3,z,3,.4,9,0x485774)
      box(X(6.02),4.25,z,.08,.105,8.2,color,3.2)
      box(X(7.3),2.2,z+4,1.45,4.4,.8,0x54637b)
      box(X(6.55),2.35,z+4,.08,2.9,.13,amber,2)
      for(let j=0;j<11;j++)box(X(7.38),.4+j*.27,z,.12,.195,6.8,0x394659)
      for(let j=0;j<3;j++) {
        const yy=5+j*.24
        box(X(7.76),yy,z,.33,.15,9,0x60718b)
      }
      const stories=Math.floor((height-5)/2.75)
      for(let j=0;j<stories;j++) {
        const y=6.9+j*2.75
        box(X(7.94),y,z,.24,1.68,8.3,0x0b1628)
        box(X(7.68),y-.88,z,.7,.15,8.9,0x5c6985)
        for(let k=0;k<6;k++) {
          const lit=rand()>.42
          box(X(7.79),y,z-3.4+1.35*k,.08,1.22,1.06,lit?(rand()>.72?0xffad6a:0x68bbdf):0x162338,lit?.26+rand()*1.34:0)
        }
      }
      // High-rise setback, service spine and a rooftop beacon.
      box(X(8.05),height/2,z-3.94,.76,height,.54,0x64708b)
      box(X(15),height*.62,z+1,6,height*1.24,5.2,0x243650)
      box(X(10),height+1.4,z,.15,3,.15,0x445470)
      box(X(10),height+3,z,.21,.23,.21,rose,6)
      if(i%2===0) {
        const t=(i/2+(side>0?1:0))%6
        box(X(7),6.3,z,.27,6.4,.35,0x0e1725)
        box(X(6.8),8,z,2.4,.16,.28,0x435270)
        const sign=add(new T.Mesh(panel,signMats[t]),X(6.55),6.9,z+.3)
        sign.rotation.y=-side*.22
        glow(X(6.43),7,z+.67,[rose,cyan,amber,cyan,mint,rose][t],5,9).material.opacity=.45
      } else {
        box(X(5.2),2.8,z,.16,5.6,.16,0x35425a)
        box(X(4.56),5.58,z,1.55,.18,.24,0x55657a)
        box(X(4.04),5.43,z,.8,.09,.38,amber,5)
        glow(X(4.04),5.35,z+.1,amber,4.8,2.3)
        if(quality && z<=18 && z>=-84 && side===(i%4===1?1:-1)) {
          const light=add(new T.PointLight(0xff9540,34,10,1.65),X(4),4.8,z)
          light.userData.street=true
        }
      }
      for(let k=0;k<3;k++){
        box(X(4.96),.55,z+k*1.7,.2,.9,.2,0x273446)
        box(X(4.96),.8,z+k*1.7,.21,.14,.21,amber,1.8)
      }
      if(i%3===0) {
        box(X(5.9),.48,z,1.4,.7,1.8,0x455572)
        for(let k=0;k<6;k++) box(X(5.9),.855,z-.65+k*.25,1.2,.06,.11,0x101623)
        for(let k=0;k<(quality?9:5);k++)glow(X(5.9),1,z,0x80a5c1,2,2,true)
      }
    }
  }
  for(const z of [-6,-41,-79,-112]){
    box(0,8.55,z,17,.57,2.7,0x28374c)
    box(0,10.45,z,17,.34,2.7,0x415770)
    box(0,8.29,z+1.3,15,.09,.09,cyan,3)
    for(let j=0;j<12;j++) {
      box(j*1.35-7.4,9.58,z,.1,1.8,2.6,0x273749)
      box(j*1.35-7.4,9.6,z+1.37,.13,2.14,.12,0x627289,0,j%2?.68:-.68)
      box(j*1.35-7.4,9.75,z,1.12,.8,.12,j%4?cyan:amber,1.25)
    }
    for(const side of [-1,1])box(side*5.7,7,z,.42,5,1.5,0x3f5069,0,-side*.64)
    glow(0,8.07,z+1.42,cyan,14,1.5)
  }
  batch(hull,false);batch(lamps,true)
  // Two opposing lanes. Geometry is merged by surface; only wheels rotate separately.
  const traffic=[]
  function coupe(lane,offset,paint) {
    const car=add(new T.Group()),body=[],lenses=[],rims=[]
    const chrome=0xa7bdd1,rubber=0x141820
    function part(g,x,y,z,col,list=body,power=1) {
      const b=g.index?g.toNonIndexed():g
      b.translate(x,y,z);b.deleteAttribute('uv')
      const rgb=new T.Color(col).multiplyScalar(power),values=new Float32Array(3*b.attributes.position.count)
      for(let j=0;j<values.length;j+=3)rgb.toArray(values,j)
      b.setAttribute('color',new T.BufferAttribute(values,3));list.push(b)
    }
    const trim=(x,y,z,w,h,d,col,list,power)=>part(new T.BoxGeometry(w,h,d),x,y,z,col,list,power)
    // Sculpted body and glass with chamfered corners, tapering towards the roof.
    function shell(y,h,w,d,topW,topD,shift,color){
      const g=new T.BoxGeometry(w,h,d,4,1,6),p=g.attributes.position
      for(let i=0;i<p.count;i++){
        const x=p.getX(i),z=p.getZ(i),upper=p.getY(i)>0
        const bevel=Math.abs(z)>.49*d&&Math.abs(x)>.49*w
        p.setX(i,x*(upper?topW/w:1)*(bevel?.82:1))
        p.setZ(i,z*(upper?topD/d:1)*(bevel?.95:1)+(upper?shift:0))
      }
      g.computeVertexNormals();part(g,0,y,0,color)
    }
    shell(.51,.52,1.76,4.2,1.72,4.06,0,paint)
    shell(.99,.48,1.68,2.95,1.39,1.53,-.11,0x243b52)
    shell(1.255,.065,1.42,1.62,1.34,1.52,-.08,paint)
    trim(0,.39,2.103,1.16,.19,.05,rubber)
    for(let j=0;j<3;j++)trim(0,.35+j*.055,2.133,1.03,.013,.012,chrome)
    trim(0,.53,-2.11,.45,.135,.015,chrome)
    for(const s of [-1,1]){
      trim(s*.858,.745,0,.026,.037,3.54,chrome)
      trim(s*.78,.99,-.12,.064,.53,.085,rubber)
      trim(s*.934,.87,.94,.18,.09,.16,paint)
      trim(s*.57,.63,2.073,.49,.108,.086,0xbcecff,lenses,5)
      trim(s*.53,.65,-2.074,.56,.105,.09,0xff2515,lenses,4)
      for(const front of [true,false]){
        const col=front?0xb5eaff:0xff2e13
        const sprite=new T.Sprite(new T.SpriteMaterial({map:halo,color:col,blending:T.AdditiveBlending,depthWrite:false,opacity:front?.8:.48}))
        sprite.position.set(s*.58,.64,front?2.16:-2.16);sprite.scale.set(1.84,.85,1);car.add(sprite)
        const spill=new T.Mesh(new T.PlaneGeometry(1.75,front?6:2),new T.MeshBasicMaterial({
          color:col,map:halo,transparent:true,blending:T.AdditiveBlending,depthWrite:false,opacity:front?.47:.36}))
        spill.rotation.x=-pi/2;spill.position.set(s*.51,.014,front?3.7:-2.5);car.add(spill)
      }
      part(new T.CylinderGeometry(.343,.343,.215,20).rotateZ(pi/2),s*.802,0,0,rubber,rims)
      part(new T.CylinderGeometry(.231,.231,.02,16).rotateZ(pi/2),s*.915,0,0,0x566774,rims)
      for(let k=0;k<4;k++)part(new T.BoxGeometry(.012,.428,.035).rotateX(k*pi/4),s*.929,0,0,chrome,rims)
    }
    const steel=new T.MeshStandardMaterial({vertexColors:true,metalness:.34,roughness:.34})
    const base=new T.Mesh(mergeGeometries(body),steel)
    base.castShadow=!!quality
    car.add(base,new T.Mesh(mergeGeometries(lenses),new T.MeshBasicMaterial({vertexColors:true})))
    const axles=[],wheelGeo=mergeGeometries(rims)
    for(const z of [-1.34,1.34]){
      const wheel=new T.Mesh(wheelGeo,steel);car.add(wheel);wheel.position.set(0,.345,z);axles.push(wheel)
    }
    const speed=-lane*8
    car.rotation.y=lane>0?pi:0
    traffic.push((t,z)=>{
      const relative=offset+speed*t-z
      car.position.set(lane*2.85,0,z+relative-240*Math.floor((relative+120)/240))
      for(const w of axles)w.rotation.x=t*8/.345
    })
  }
  if(!fire) {
    coupe(-1,-46,0x83a5bc);coupe(1,12,0xa5412c)
    if(quality){coupe(-1,74,0xd18a33);coupe(1,-108,0x50758d)}
  }
  // A single planar capture shared across the full avenue. Wet and dry areas
  // have different reflection strength, roughness and normal perturbation.
  const asphalt={
    uniforms:{...Reflector.ReflectorShader.uniforms,time:{value:0},mirror:{value:quality>0},fire:{value:fire}},
    vertexShader:`
      uniform mat4 textureMatrix;
      varying vec4 proj;
      varying vec3 world;
      void main(){
        proj=textureMatrix*vec4(position,1.);
        world=(modelMatrix*vec4(position,1.)).xyz;
        gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);
      }`,
    fragmentShader:`
      varying vec3 world;
      varying vec4 proj;
      uniform sampler2D tDiffuse;
      uniform float time;
      uniform bool mirror,fire;
      float hash(vec2 p){
        vec3 q=fract(p.xyx*vec3(.1031,.103,.0973));
        q+=dot(q,q.yzx+33.33);
        return fract((q.x+q.y)*q.z);
      }
      float noise(vec2 p){
        vec2 i=floor(p),f=fract(p);
        f=f*f*(3.-2.*f);
        return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y);
      }
      void main(){
        vec2 p=world.xz;
        float dist=length(world-cameraPosition);
        float pebble=noise(p*72.);
        float puddle=smoothstep(.33,.56,.67*noise(p*vec2(.8,.52))+.26*noise(p*3.1)+pebble*.09);
        vec2 q=p*2., cell=floor(q);
        float h=hash(cell);
        float age=fract(h*97.+time*.8);
        vec2 drop=fract(q)-.5;
        float phase=(length(drop)-age*.46)*34.;
        float wave=phase*max(0.,1.-phase*phase)*(1.-age);
        vec2 rough=vec2(pebble-.5,noise(p*33.)-.5);
        vec2 delta=(rough*mix(.019,.004,puddle)+drop*wave*.042)*min(1.,9./dist);
        vec3 reflected;
        if(mirror){
          vec2 uv=proj.xy/proj.w+delta;
          vec2 d=vec2(.0007,.0015+.003*(1.-puddle));
          reflected=.56*texture2D(tDiffuse,uv).rgb+.22*(texture2D(tDiffuse,uv+d).rgb+texture2D(tDiffuse,uv-d).rgb);
        } else {
          float side=abs(p.x+delta.x*9.);
          vec3 tone=fire?vec3(1.,.18,.03):mix(vec3(.05,.6,.92),vec3(.9,.19,.05),step(0.,p.x));
          reflected=tone*(.06+.9*exp(-abs(side-2.7)*1.95))*noise(p*vec2(3.1,.15));
        }
        float x=abs(p.x);
        vec3 gravel=vec3(.023,.037,.053)*(.45+.6*pebble+.5*noise(p*4.));
        float lines=step(abs(x-.095),.042)*step(.38,fract(p.y*.19));
        lines+=step(abs(x-4.28),.045);
        float crosswalk=step(.93,fract((p.y+11.)/27.))*step(.45,fract(p.x*1.52))*step(x,3.8);
        gravel+=vec3(.56,.31,.06)*lines+vec3(.29,.33,.32)*crosswalk;
        float fres=.15+.73*pow(max(0.,1.-cameraPosition.y/dist),4.);
        vec3 col=gravel*(1.-.49*puddle)+reflected*(.16+.63*puddle)*fres;
        gl_FragColor=vec4(mix(col,vec3(.037,.081,.162),smoothstep(24.,85.,dist)),1.);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
      }`
  }
  const geo=new T.PlaneGeometry(10,185)
  const road=quality?new Reflector(geo,{shader:asphalt,textureWidth:quality===2?1024:640,textureHeight:quality===2?640:384,clipBias:.001,multisample:0}):
    new T.Mesh(geo,new T.ShaderMaterial(asphalt))
  if(!quality)road.material.uniforms.textureMatrix.value=new T.Matrix4()
  add(road,0,0,-43).rotation.x=-pi/2
  // Fine oblique rain streaks track the camera, with no CPU buffer uploads.
  const rainGeo=new T.BufferGeometry(),rainBuf=[]
  for(let i=0;i<[1500,4400,8600][quality];i++){
    const x=rand()*25-12.5,y=rand()*25,z=rand()*41-36
    rainBuf.push(x,y,z,x,y,z)
  }
  rainGeo.setAttribute('position',new T.Float32BufferAttribute(rainBuf,3))
  const rain=add(new T.LineSegments(rainGeo,new T.ShaderMaterial({
    transparent:true,depthWrite:false,blending:T.AdditiveBlending,uniforms:{time:{value:0}},
    vertexShader:`
      uniform float time;
      varying float strength;
      void main(){
        vec3 p=position;
        p.y=mod(p.y-time*15.,25.);
        p.x+=.135*(25.-p.y);
        float end=mod(float(gl_VertexID),2.);
        p+=end*vec3(-.035,.26,0.);
        strength=(1.-end*.7)*smoothstep(0.,2.8,-p.z)*(1.-smoothstep(12.,34.,-p.z));
        gl_Position=projectionMatrix*modelViewMatrix*vec4(p,1.);
      }`,
    fragmentShader:`varying float strength;void main(){gl_FragColor=vec4(.48,.78,1.,.32*strength);}`
  })))
  rain.frustumCulled=false
  const boltMat=new T.LineBasicMaterial({color:0xc9f0ff,transparent:true,opacity:0,depthWrite:false,fog:false,blending:T.AdditiveBlending})
  const bolts=add(new T.Group())
  function bolt(start,dir,steps,branch){
    const chain=[start]
    for(let i=0;i<steps;i++){
      const point=chain.at(-1).clone().add(dir)
      point.x+=rand()*1.7-.85;chain.push(point)
      if(branch&&i%7===3)bolt(point,new T.Vector3((rand()-.5)*1.6,-.56,0),10,false)
    }
    bolts.add(new T.Line(new T.BufferGeometry().setFromPoints(chain),boltMat))
  }
  bolt(new T.Vector3(2,26,0),new T.Vector3(-.12,-.78,0),26,true)
  const skyLight=glow(0,16,-42,0x93dfff,31,34,true)
  mist.pop()
  const sky0=new T.Color(fire?0x483742:0x385771),sky1=new T.Color(0x739bb9)
  const fires=[]
  if(fire) {
    // Orange ribbons behind the shopfronts and drifting smoke, with a few
    // fallen structural pieces in the gutter. All flame cards share a shader.
    const smoke=canvas(128,128,c=>{
      for(let i=0;i<78;i++) {
        const a=rand()*pi*2,r=35*rand(),x=64+Math.cos(a)*r,y=64+Math.sin(a)*r
        const g=c.createRadialGradient(x,y,0,x,y,23)
        g.addColorStop(0,'#ffffff3c');g.addColorStop(1,'#ffffff00')
        c.fillStyle=g;c.fillRect(x-24,y-24,48,48)
      }
    })
    const flame=new T.ShaderMaterial({
      transparent:true,depthWrite:false,side:T.DoubleSide,blending:T.AdditiveBlending,uniforms:{time:{value:0}},
      vertexShader:`
        varying vec2 v;
        void main(){v=uv;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}
      `,
      fragmentShader:`
        uniform float time;
        varying vec2 v;
        float hash(vec2 p){return fract(sin(dot(p,vec2(35.64,74.9)))*7218.39);}
        float n(vec2 p) {
          vec2 b=floor(p),f=fract(p); f=f*f*(3.-2.*f);
          return mix(mix(hash(b),hash(b+vec2(1,0)),f.x),mix(hash(b+vec2(0,1)),hash(b+1.),f.x),f.y);
        }
        void main(){
          vec2 uv=vec2(v.x,v.y-time*.88);
          float h=.6*n(uv*vec2(6.,3.))+.4*n(uv*vec2(17.,8.));
          float d=1.-v.y*1.14-abs(2.*v.x-1.+.25*(h-.55))+.84*(h-.53);
          float a=smoothstep(.04,.31,d)*smoothstep(0.,.11,v.y)*(1.-smoothstep(.72,1.,v.y));
          gl_FragColor=vec4(mix(vec3(1.,.11,.01),vec3(1.,.88,.41),smoothstep(.41,.9,d)),a);
        }`
    })
    const plane=new T.PlaneGeometry(1,1)
    const soot=new T.MeshStandardMaterial({color:0x252731,roughness:.72})
    for(let i=0;i<9;i++){
      const side=i%2?1:-1,z=7-12*i,y=i%3===0?.35:6.25,x=side*(y>1?7.46:4.54)
      const sprite=glow(x-.35*side,y+.65,z+.4,0xff5d1d,7,8,true)
      mist.pop()
      const strip=add(new T.Mesh(plane,flame),x,y+1.6,z)
      strip.scale.set(4,4,1);strip.rotation.y=-side*.98
      const light=quality&&i%3===0?add(new T.PointLight(0xff6327,56,9,1.7),x-side,y+1,z):null
      const puffs=[]
      for(let k=0;k<8;k++)puffs.push(add(new T.Sprite(new T.SpriteMaterial({
        map:smoke,color:0x212333,transparent:true,depthWrite:false
      }))))
      const embers=new T.BufferGeometry(),pts=[]
      for(let j=0;j<90;j++)pts.push((rand()-.5)*2,rand()*4,(rand()-.5)*2)
      embers.setAttribute('position',new T.Float32BufferAttribute(pts,3))
      const sparks=add(new T.Points(embers,new T.PointsMaterial({color:0xff9745,size:.045,transparent:true,depthWrite:false,blending:T.AdditiveBlending})),x,y,z)
      if(y<1)for(let k=0;k<7;k++) {
        const rubble=add(new T.Mesh(cube,soot),x-rand()*side,.19,z+rand()*3-1.5)
        rubble.scale.set(.55+.55*rand(),.45,.42);rubble.rotation.set(rand(),rand()*pi,rand())
      }
      fires.push(t=>{
        flame.uniforms.time.value=t
        const amount=.82+.08*Math.sin(10*t+i)+.1*Math.sin(17*t-i)
        sprite.material.opacity=.7*amount
        if(light)light.intensity=58*amount
        strip.scale.y=3.9*amount
        puffs.forEach((o,j)=>{
          const a=(t*.21+j/8)%1
          o.position.set(x-side*a*1.85+Math.sin(j*23+2*t)*.37,y+.45+a*6,z+1.62*a)
          o.material.opacity=.42*Math.sin(pi*a)
          o.material.rotation=.45*t+j
          o.scale.setScalar(1.7+3.45*a)
        })
        const attr=embers.attributes.position
        for(let j=0;j<attr.count;j++)attr.setY(j,(j*.57+t*2.35)%4.5)
        attr.needsUpdate=true
      })
    }
  }
  function update(t,dt) {
    const a=2*pi*t/30
    const z=15-38*(1-Math.cos(a))
    const x=1.34*Math.sin(a)+.46*Math.sin(3*a)
    for(const move of traffic)move(t,z)
    const y=1.56+.86*(1-Math.cos(2*a))+.15*Math.sin(5*a)
    camera.position.set(x,y,z)
    camera.lookAt(x*.28+.85*Math.sin(2*a),y+1.76+1.08*Math.sin(a),z-14)
    camera.rotateZ(.012*Math.sin(3*a))
    moon.position.z=z-20;moon.target.position.z=z-11
    rain.position.z=z;rain.material.uniforms.time.value=t
    road.material.uniforms.time.value=t
    for(const {s,x,z,phase} of mist) {
      const k=(phase+t*.31)%1
      s.position.set(x+.8*Math.sin(phase*71+t)*k,.96+k*3.1,z+.8*k)
      s.material.opacity=.25*Math.sin(k*pi);s.scale.setScalar(1.2+3*k)
    }
    const pulse=Math.pow(Math.max(0,Math.cos(2*pi*(t-4)/10)),23)
    bolts.position.set(-1,0,z-36);boltMat.opacity=.82*pulse
    skyLight.position.z=z-41;skyLight.material.opacity=.12+.66*pulse
    moon.intensity=1.25+pulse*.78
    scene.background.copy(sky0).lerp(sky1,pulse*.68)
    scene.fog.color.copy(scene.background).multiplyScalar(.82)
    for(const f of fires)f(t)
  }
  update(0,0)
  return update
}
