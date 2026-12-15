import * as T from 'three'
import { Reflector } from 'three/addons/objects/Reflector.js'

// All distances in metres. The river follows the -Z axis.
const TAU = Math.PI*2
const V = (x=0,y=0,z=0)=>new T.Vector3(x,y,z)
const C = hex=>new T.Color(hex)
const {sin,cos,abs,min,max,pow,sqrt,exp,floor} = Math
const clamp = x=>max(0,min(x,1))
const mix = (a,b,f)=>a+(b-a)*f
const curve = x=>x*x*(3-2*x)
const ease = (lo,hi,x)=>curve(clamp((x-lo)/(hi-lo)))
const hash = (x,z)=>{
  let k=Math.imul(x,73856093)^Math.imul(z,19349663)
  k=Math.imul(k^(k>>>13),0x5bd1e995)
  return ((k^(k>>>15))>>>0)/4294967296
}
function noise(x,z) {
  const i=floor(x),j=floor(z),u=curve(x-i),v=curve(z-j)
  return mix(mix(hash(i,j),hash(i+1,j),u),mix(hash(i,j+1),hash(i+1,j+1),u),v)
}
const river = z=>2.8*sin(z*.098)+1.2*sin(z*.211+1.6)
const width = z=>11.8+2.6*sin(.073*z+.4)+1.2*sin(.177*z+.2)
function bank(x,z) {
  return abs(x-river(z))-width(z)+(noise(x*.36,z*.36)-.5)*1.8
}
function ground(x,z) {
  const d=bank(x,z)
  const rise=max(0,d)
  return max(-2,d*.205)+rise*(.08+noise(x*.061,z*.061)*.45)
    +ease(0,12,rise)*(noise(x*.18,z*.18)-.45)*2.1
    +(noise(x*.74,z*.74)-.5)*.24
}

const glNoise=`
float h(vec2 p) {
  vec3 p3=fract(vec3(p.xyx)*.1031);
  p3+=dot(p3,p3.yzx+33.33);
  return fract((p3.x+p3.y)*p3.z);
}
float n(vec2 p) {
  vec2 a=floor(p),f=fract(p);
  f=f*f*(3.-2.*f);
  return mix(mix(h(a),h(a+vec2(1,0)),f.x),mix(h(a+vec2(0,1)),h(a+1.),f.x),f.y);
}
float fb(vec2 p) {
  return n(p)*.54+n(2.07*p+3.1)*.27+n(4.3*p)*.13+n(9.*p)*.06;
}`
const finish=`
  #include <tonemapping_fragment>
  #include <colorspace_fragment>
`
function sky(scene,sun,time) {
  // The dome is large enough for both the main view and the mirrored river camera.
  const mat = new T.ShaderMaterial({
    side:T.BackSide,depthWrite:false,uniforms:{sun:{value:sun},time},
    vertexShader:`
      varying vec3 dir;
      void main(){
        dir=position;
        gl_Position=projectionMatrix*viewMatrix*vec4(position+cameraPosition,1.);
      }`,
    fragmentShader:glNoise+`
      varying vec3 dir;
      uniform vec3 sun;
      uniform float time;
      void main(){
        vec3 rd=normalize(dir);
        float y=max(.001,rd.y);
        float r=distance(rd,sun);
        vec3 horizon=vec3(1.48,.565,.215);
        vec3 sky=mix(horizon,vec3(.30,.39,.61),smoothstep(.02,.48,y));
        sky=mix(sky,vec3(.042,.134,.29),smoothstep(.35,.91,y));
        vec2 uv=rd.xz/(.08+y)*vec2(.73,1.05)+vec2(time*.007,7.);
        float bands=fb(uv+fb(uv*1.7)*.4);
        float clouds=smoothstep(.48,.68,bands)*smoothstep(.05,.24,y);
        vec3 cloud=mix(vec3(1.54,.70,.31),vec3(.30,.25,.35),smoothstep(.48,.78,bands));
        sky=mix(sky,cloud,clouds*.77);
        sky+=vec3(1.,.51,.19)*(.36*exp(-r*2.)+1.35*exp(-r*8.)+2.7*exp(-r*29.));
        sky+=vec3(13.,10.,5.8)*(1.-smoothstep(.026,.028,r));
        gl_FragColor=vec4(sky,1.);
        ${finish}
      }`
  })
  const dome=new T.Mesh(new T.SphereGeometry(460,36,22),mat)
  dome.frustumCulled=false
  dome.renderOrder=-50
  scene.add(dome)
}

function lake(scene,sun,time,q) {
  const w=[400,768,1280][q]
  const lake=new Reflector(new T.PlaneGeometry(158,225),{
    textureWidth:w,textureHeight:Math.round(w*9/16),clipBias:.001,multisample:0,
    shader:{
      name:'River at dusk',uniforms:{...Reflector.ReflectorShader.uniforms,sun:{value:sun},time},
      vertexShader:`
        uniform mat4 textureMatrix;
        varying vec4 reflection;
        varying vec3 worldPos;
        void main(){
          worldPos=(modelMatrix*vec4(position,1.)).xyz;
          reflection=textureMatrix*vec4(position,1.);
          gl_Position=projectionMatrix*viewMatrix*vec4(worldPos,1.);
        }`,
      fragmentShader:glNoise+`
        uniform float time;
        uniform vec3 sun;
        uniform sampler2D tDiffuse;
        varying vec4 reflection;
        varying vec3 worldPos;
        float wave(vec2 p){
          return .45*n(p*vec2(.59,1.94)+vec2(time*.22,time*.4))
              +.28*n(p*vec2(1.3,4.2)-vec2(.19*time,.67*time))
              +.12*n(p*vec2(3.2,9.)+vec2(time*.7,time*.23));
        }
        void main(){
          vec3 view=cameraPosition-worldPos;
          float dist=length(view);
          view/=dist;
          vec2 p=worldPos.xz;
          float m=wave(p);
          vec2 slopes=vec2(m-wave(p+vec2(.055,0.)),m-wave(p+vec2(0.,.04)));
          vec3 normal=normalize(vec3(slopes.x*.72,1.,slopes.y*.61));
          float facing=clamp(dot(view,normal),0.,1.);
          float fresnel=.14+.85*pow(1.-facing,3.);
          float ripple=1./(1.+dist*.033);
          vec2 shift=vec2(slopes.x*.29,slopes.y*.40)*ripple;
          vec2 uv=reflection.xy/reflection.w;
          vec3 mirror=texture2D(tDiffuse,clamp(uv+shift,.001,.999)).rgb;
          vec3 deep=mix(vec3(.008,.051,.056),vec3(.057,.158,.138),m);
          vec3 color=mix(deep,mirror*vec3(.86,.95,1.),fresnel);
          vec3 refl=reflect(-view,normal);
          float glint=max(dot(refl,sun),0.);
          color+=vec3(1.,.57,.18)*(pow(glint,620.)*1.75+pow(glint,1850.)*4.);
          color=mix(color,vec3(.90,.47,.205),smoothstep(54.,152.,dist));
          gl_FragColor=vec4(color,1.);
          ${finish}
        }`
    }
  })
  lake.material.uniforms.time=time
  lake.rotation.x=-Math.PI*.5
  lake.position.z=-57
  scene.add(lake)
}

function mountainRange(scene,layer,q,sun) {
  // Broken ridgelines cut out against the low sun. Base the snow line on slope as well as altitude.
  const depth=[105,158,219][layer],nx=150+q*80,ny=18+q*10
  const geo=new T.PlaneGeometry(depth*4,1,nx,ny), pos=geo.attributes.position
  const tints=['#484c50','#765753','#ab7663'],lit=['#946445','#b67956','#d89264']
  for(let i=0;i<=nx;i++) {
    const u=i/nx, dx=(u-.5)*4, x=dx*depth
    const valley=ease(.025,.56,abs(dx-.1+.09*sin(layer*4+dx*2)))
    const ridge=.052+layer*.012+valley*(.19+.23*noise(dx*4+layer,22))
      +.10*noise(dx*11+layer*6,7)+.035*noise(dx*35,layer+90)
    for(let j=0;j<=ny;j++) {
      const v=j/ny
      const rough=noise(dx*31+v*1.5,layer*5+v*7)
      const z=depth*(-1-.14*layer+.18*v+.062*noise(dx*9,v*1.6)+.012*rough)
      const y=depth*(ridge*(1-v)+v*(-.04)+.025*rough*(1-v))
      pos.setXYZ(j*(nx+1)+i,x,y,z)
    }
  }
  geo.computeVertexNormals()
  const colors=[],a=C(tints[layer]),b=C(lit[layer]),snow=C('#fbd8b0'),mist=C('#edac71')
  const n=geo.attributes.normal
  for(let i=0;i<pos.count;i++) {
    const x=pos.getX(i), y=pos.getY(i), z=pos.getZ(i)
    const facing=clamp(-n.getX(i)*.78+n.getY(i)*.61)
    const cap=ease(.31,.38,y/depth+.075*noise(x*.44,z*.37))*ease(-.06,.54,n.getY(i))
    const c=a.clone().lerp(b,facing).lerp(snow,cap*.74)
    const sunGlow=exp(-abs(x/(-z)-sun.x)*3.2)
    c.lerp(mist,clamp(.19+.17*layer+sunGlow*.45-y/depth*.85))
    colors.push(c.r,c.g,c.b)
  }
  geo.setAttribute('color',new T.Float32BufferAttribute(colors,3))
  const mesh=new T.Mesh(geo,new T.MeshBasicMaterial({vertexColors:true,side:T.DoubleSide,fog:false}))
  scene.add(mesh)
}

function terrain(scene,q) {
  const geo=new T.PlaneGeometry(155,164,[112,206,270][q],[120,224,320][q])
  geo.rotateX(-Math.PI/2)
  geo.translate(0,0,-38)
  const pos=geo.attributes.position, vc=[]
  const earth=C('#826245'),moss=C('#8e994f'),pine=C('#334f37'),soil=C('#584137')
  for(let i=0;i<pos.count;i++) {
    const x=pos.getX(i),z=pos.getZ(i),h=ground(x,z)
    pos.setY(i,h)
    const c=earth.clone().lerp(moss,ease(.04,.75,h)).lerp(pine,ease(.8,4,h))
    c.lerp(soil,noise(x*.32,z*.32)*.65).multiplyScalar(.62+noise(x*1.85,z*1.85)*.65)
    vc.push(c.r,c.g,c.b)
  }
  geo.computeVertexNormals()
  geo.setAttribute('color',new T.Float32BufferAttribute(vc,3))
  const mesh=new T.Mesh(geo,new T.MeshLambertMaterial({vertexColors:true}))
  mesh.receiveShadow=true
  scene.add(mesh)
}

// Small, flat-shaded meshes are repeated with individual rotation, scale and tint.
function geometryBuilder(){
  const pos=[],rgb=[]
  return {
    tri(a,b,c,ca,cb=ca,cc=ca) {
      pos.push(...a,...b,...c)
      for(const color of [ca,cb,cc]) rgb.push(color.r,color.g,color.b)
    },
    geometry(){
      const g=new T.BufferGeometry()
      g.setAttribute('position',new T.Float32BufferAttribute(pos,3))
      g.setAttribute('color',new T.Float32BufferAttribute(rgb,3))
      g.computeVertexNormals()
      return g
    }
  }
}

function fir(random,detail) {
  const g=geometryBuilder(), trunk=C('#93705a')
  const radial=(a,r,y)=>[cos(a)*r,y,sin(a)*r]
  for(let i=0;i<6;i++) {
    const a=TAU*i/6,b=a+TAU/6
    const p=radial(a,.021,-.08),p1=radial(b,.021,-.08),q=radial(a,.008,.78),q1=radial(b,.008,.78)
    g.tri(p,q,p1,trunk);g.tri(p1,q,q1,trunk)
  }
  // Whorls with sagging branch tips. The inner core is shaded by the layers above.
  const layers=detail?13:7, sides=detail?11:7
  for(let j=0;j<layers;j++) {
    const f=j/layers, y=.19+f*.79, r=.184*pow(1-.90*f,.69)*(.8+.34*random())
    const a0=random()*TAU
    const dark=C('#294d42').multiplyScalar(.8+f*.7)
    const light=C('#729860').multiplyScalar(.73+f*.55)
    const upper=[0,min(1.04,y+.21),0]
    for(let i=0;i<sides;i++){
      const a=a0+TAU*i/sides,b=a+TAU/sides
      const mid=(a+b)*.5
      const tip=radial(mid,r*(1+random()*.47),y-.03-random()*.071)
      const l=radial(a,r*.62,y+.014),rt=radial(b,r*.62,y+.014)
      g.tri(l,upper,tip,dark,dark,light)
      g.tri(tip,upper,rt,light,dark,dark)
      if(detail) {
        const inner=radial(mid,r*.53,y+.04)
        const end=radial(a+.12,r*1.18,y-.042)
        g.tri(end,inner,tip,light,dark,light)
        g.tri(tip,inner,radial(b-.1,r*1.23,y-.05),light,dark,light)
      }
    }
  }
  return g.geometry()
}

function populate(scene,geometry,mat,items,shadows){
  if (!items.length) return
  const mesh=new T.InstancedMesh(geometry,mat,items.length)
  const dummy=new T.Object3D()
  for(let i=0;i<items.length;i++){
    const [x,y,z,sx,sy,sz,yaw,tilt,color]=items[i]
    dummy.position.set(x,y,z)
    dummy.rotation.set(0,yaw,tilt,'YXZ')
    dummy.scale.set(sx,sy,sz)
    dummy.updateMatrix()
    mesh.setMatrixAt(i,dummy.matrix)
    mesh.setColorAt(i,color)
  }
  mesh.castShadow=shadows
  mesh.receiveShadow=true
  scene.add(mesh)
}

function forest(scene,random,q,time) {
  const mat=new T.MeshLambertMaterial({vertexColors:true,side:T.DoubleSide})
  const near=[],far=[],rocks=[],tufts=[]
  const samples=[1800,3900,6000][q]
  for(let i=0;i<samples;i++){
    const x=(random()-.5)*136,z=39-random()*159,d=bank(x,z)
    if(d<1.6 || (d<6 && random()>.41)) continue
    const y=ground(x,z),height=3+pow(random(),1.42)*10,r=height*(.73+.58*random())
    const close=abs(x)<26 && z>-43 && q>0
    const color=C(random()<.12?'#edc274':'#bcd8cd').multiplyScalar(.47+random()*.62)
    ;(close?near:far).push([x,y,z,r,height,r,random()*TAU,(random()-.5)*.17,color])
  }
  populate(scene,fir(random,true),mat,near,true)
  populate(scene,fir(random,false),mat,far,false)
  // Eroded boulders cluster around the shore, becoming smaller towards the water.
  const stone=new T.IcosahedronGeometry(1,1),p=stone.attributes.position
  for(let i=0;i<p.count;i++){
    const x=p.getX(i),y=p.getY(i),z=p.getZ(i)
    const r=.77+.34*noise(x*3+y*2,z*3)
    p.setXYZ(i,x*r,max(-.65,y*r),z*r)
  }
  stone.computeVertexNormals()
  const groupCount=[66,126,185][q]
  for(let i=0;i<groupCount;i++){
    const z=35-random()*113,side=random()<.5?-1:1
    const x=river(z)+side*(width(z)+random()*5-3.1)
    const scale=.12+random()**3*1.48
    for(let j=0;j<5;j++){
      const xx=x+(random()-.5)*3*scale,zz=z+(random()-.5)*4*scale
      const rr=scale*(j===0?1:random()*.7),yy=ground(xx,zz)
      rocks.push([xx,yy,zz,rr*1.33,rr*(.52+random()*.67),rr,TAU*random(),random()*.6-.3,
        C('#82776b').lerp(C('#526569'),random()).multiplyScalar(.56+random()*.75)])
    }
  }
  populate(scene,stone,new T.MeshStandardMaterial({roughness:.82,flatShading:true}),rocks,q>0)
  const grass=geometryBuilder()
  const root=C('#554325'),blade=C('#b5bd54'),tip=C('#ffe397')
  for(let i=0;i<6;i++){
    const a=i*2.39,ux=sin(a),uz=cos(a),x=.13*ux,z=.13*uz,h=.45+.46*random()
    const left=[x-.027*uz,0,z+.027*ux],right=[x+.027*uz,0,z-.027*ux]
    const l=[1.6*x-.016*uz,h*.65,1.6*z+.016*ux],r=[1.6*x+.016*uz,h*.65,1.6*z-.016*ux]
    grass.tri(left,l,right,root,blade,root)
    grass.tri(right,l,r,root,blade,blade)
    grass.tri(l,[x*2.7,h,z*2.7],r,blade,tip,blade)
  }
  const count=[3400,11200,20100][q]
  for(let i=0;i<count;i++){
    const z=34-random()*87, x=river(z)+(random()<.5?1:-1)*(width(z)-.7+random()*9)
    const y=ground(x,z)
    if(y<-.15 || noise(x*.7,z*.7)<.25) continue
    const r=.26+random()*.47+noise(x*.54,z*.54)*.6
    const col=random()<.27 ? '#ecb568' : '#cdd9a3'
    tufts.push([x,y-.08,z,r,r*(.66+random()*.42),r,random()*TAU,0,C(col).multiplyScalar(.6+.73*random())])
  }
  const grassMat=new T.MeshLambertMaterial({vertexColors:true,side:T.DoubleSide,emissive:0x201806})
  grassMat.onBeforeCompile=shader=>{
    shader.uniforms.windTime=time
    shader.vertexShader='uniform float windTime;\n'+shader.vertexShader.replace('#include <project_vertex>',`
      vec4 mvPosition=instanceMatrix*vec4(transformed,1.);
      float phase=dot(mvPosition.xz,vec2(.37,.84))-windTime*2.2;
      float sway=.17+.125*sin(phase)+.063*sin(phase*3.+windTime*.62);
      mvPosition.xz+=position.y*position.y*sway*vec2(1.,.65);
      mvPosition=modelViewMatrix*mvPosition;
      gl_Position=projectionMatrix*mvPosition;
    `)
  }
  populate(scene,grass.geometry(),grassMat,tufts,false)
}

function air(scene,sun,time,random,q) {
  // Drifting, shallow sheets of river mist. Their noise is sampled in world space.
  const sheets=4+q*2
  const mist=new T.ShaderMaterial({
    transparent:true,depthWrite:false,side:T.DoubleSide,uniforms:{time},
    vertexShader:`
      varying vec3 vWorld;
      varying vec2 vUv;
      void main(){
        vUv=uv;
        vec4 p=modelMatrix*vec4(position,1.);
        vWorld=p.xyz;
        gl_Position=projectionMatrix*viewMatrix*p;
      }`,
    fragmentShader:glNoise+`
      uniform float time;
      varying vec3 vWorld;
      varying vec2 vUv;
      void main(){
        vec2 st=vec2(vWorld.x*.18-time*.058,vWorld.y*.5+vWorld.z*.36);
        float shaped=fb(st+fb(st*.56));
        float density=smoothstep(.22,.74,shaped)*sin(3.14159*vUv.y);
        density*=smoothstep(0.,.26,vUv.x)*smoothstep(0.,.26,1.-vUv.x);
        density*=smoothstep(1.,13.,length(vWorld-cameraPosition));
        gl_FragColor=vec4(.98,.60,.34,density*.19);
        ${finish}
      }`
  })
  const geo=new T.PlaneGeometry(1,1)
  for(let i=0;i<sheets;i++) {
    const m=new T.Mesh(geo,mist)
    m.position.set((random()-.5)*8,1.05,7-i*86/sheets)
    m.scale.set(53,2.7+random()*3,1)
    m.rotation.y=(random()-.5)*.4
    scene.add(m)
  }
  // Beams open out below the canopy. Depth testing cuts them off at the near branches.
  const rays=new T.ShaderMaterial({
    uniforms:{time},transparent:true,side:T.DoubleSide,blending:T.AdditiveBlending,depthWrite:false,
    vertexShader:`
      varying vec2 vUv;
      varying vec3 vWorld;
      void main(){
        vUv=uv;
        vWorld=position;
        gl_Position=projectionMatrix*viewMatrix*vec4(position,1.);
      }`,
    fragmentShader:glNoise+`
      uniform float time;
      varying vec2 vUv;
      varying vec3 vWorld;
      void main(){
        float dx=abs(vUv.x-.5)*2.;
        float streak=pow(max(0.,1.-dx),1.6)*sin(vUv.y*3.14159);
        float filaments=.4+.6*n(vec2(19.*vUv.x, time*.08+vWorld.x*.06));
        float fade=smoothstep(3.,16.,distance(vWorld,cameraPosition));
        gl_FragColor=vec4(1.,.68,.22,.115*filaments*streak*fade);
        ${finish}
      }`
  })
  const verts=[],uv=[]
  for(let i=0;i<18+q*7;i++){
    const z=24-random()*88,x=river(z)+(random()<.63?-1:1)*(width(z)*(.52+.70*random()))
    const h=5+random()*7,w=.46+random()*2.2
    const p0=V(x,.06,z),p1=p0.clone().addScaledVector(sun,h/sun.y)
    for (const [u,v] of [[0,0],[1,0],[0,1],[0,1],[1,0],[1,1]]) {
      const p=v?p1:p0
      verts.push(p.x+(u-.5)*w*(v?.37:1),p.y,p.z)
      uv.push(u,v)
    }
  }
  const shaftGeometry=new T.BufferGeometry()
  shaftGeometry.setAttribute('position',new T.Float32BufferAttribute(verts,3))
  shaftGeometry.setAttribute('uv',new T.Float32BufferAttribute(uv,2))
  scene.add(new T.Mesh(shaftGeometry,rays))

  const points=[],phase=[]
  for(let i=0;i<[200,420,710][q];i++){
    const z=32-random()*82,x=river(z)+(random()<.5?1:-1)*width(z)*(.44+.78*random())
    points.push(x,max(0,ground(x,z))+.38+2.55*random()**2,z)
    phase.push(random()*TAU)
  }
  const seeds=new T.BufferGeometry()
  seeds.setAttribute('position',new T.Float32BufferAttribute(points,3))
  seeds.setAttribute('phase',new T.Float32BufferAttribute(phase,1))
  const flies=new T.ShaderMaterial({
    transparent:true,depthWrite:false,blending:T.AdditiveBlending,uniforms:{time},
    vertexShader:`
      attribute float phase;
      uniform float time;
      varying float pulse;
      void main() {
        float p=time*(.73+.04*phase)+phase;
        vec3 pos=position+vec3(sin(p)*.52,.34*sin(p*1.72),cos(1.05*p)*.42);
        vec4 v=modelViewMatrix*vec4(pos,1.);
        pulse=smoothstep(.34,1.,sin(p*1.95))*smoothstep(.75,2.,-v.z)*(1.-smoothstep(16.,38.,-v.z));
        gl_Position=projectionMatrix*v;
        gl_PointSize=clamp(128./max(.1,-v.z),2.,38.);
      }`,
    fragmentShader:`
      varying float pulse;
      void main(){
        vec2 v=gl_PointCoord-.5;
        float d=dot(v,v);
        float glow=exp(-d*23.)*.29+exp(-d*240.)*1.34;
        gl_FragColor=vec4(1.,.87,.29,pulse*glow);
      }`
  })
  scene.add(new T.Points(seeds,flies))
}

function birds(scene,random,q) {
  // Boids steer independently. Velocity is in m/s, acceleration is capped in m/s².
  const count=[16,27,42][q],spine=geometryBuilder(),dark=C('#24242b')
  const nose=[0,0,.33],tail=[0,-.035,-.34],a=[-.067,.005,0],b=[.067,.005,0]
  spine.tri(nose,a,b,dark)
  spine.tri(tail,a,b,dark)
  spine.tri(tail,[-.108,.008,-.46],[.108,.008,-.46],dark)
  const wing=new T.BufferGeometry()
  // Joint at the elbow with an independently delayed, tapering outer wing.
  const coords=[]
  for(const s of [-1,1]){
    const base1=[s*.04,0,.1],base2=[s*.04,0,-.16]
    const front=[s*.31,.07,.07],back=[s*.32,.06,-.13],tip=[s*.71,.055,-.17]
    coords.push(...base1,...front,...back,...base1,...back,...base2,...front,...tip,...back)
    for(let i=0;i<4;i++){
      const z=-.05*i
      coords.push(s*.32,.06,z,s*(.71-.044*i),.055,-.15+z,s*.36,.06,z-.04)
    }
  }
  wing.setAttribute('position',new T.Float32BufferAttribute(coords,3))
  const phases=new T.InstancedBufferAttribute(new Float32Array(count),1)
  wing.setAttribute('beat',phases)
  const material=new T.MeshBasicMaterial({side:T.DoubleSide,color:0x241d21})
  const time={value:0}
  material.onBeforeCompile=shader=>{
    shader.uniforms.flight=time
    shader.vertexShader='uniform float flight; attribute float beat;\n'+shader.vertexShader.replace('#include <begin_vertex>',`
      float swing=flight*(13.+beat*.6)+beat;
      float strength=.45+.55*smoothstep(-.4,.4,sin(flight*.92+beat));
      float shoulder=strength*sin(swing)*.47;
      float elbow=shoulder+strength*sin(swing-1.08)*.43;
      float r=abs(position.x),inner=min(.31,r),outer=max(0.,r-.31);
      vec3 transformed=vec3(sign(position.x)*(inner*cos(shoulder)+outer*cos(elbow)),
        position.y+inner*sin(shoulder)+outer*sin(elbow),position.z);
    `)
  }
  const wings=new T.InstancedMesh(wing,material,count)
  const bodies=new T.InstancedMesh(spine.geometry(),new T.MeshBasicMaterial({side:T.DoubleSide,vertexColors:true}),count)
  wings.frustumCulled=bodies.frustumCulled=false
  wings.instanceMatrix.setUsage(T.DynamicDrawUsage)
  bodies.instanceMatrix=wings.instanceMatrix
  scene.add(bodies,wings)
  const start=V(0,9,-25),flock=[]
  for(let i=0;i<count;i++) {
    phases.setX(i,TAU*random())
    flock.push({p:start.clone().add(V(random()*18-9,random()*4-2,random()*14-7)),
      v:V(4+random()*1.6,random()-.5,random()-1),a:V(),scale:.73+random()*.38})
  }
  const centroid=V(),heading=V(),separation=V(),offset=V(),waypoint=V(),facing=V(),dummy=new T.Object3D()
  function steer(t,dt) {
    const w=TAU*t/30
    waypoint.set(15*sin(w*2+.72),9.2+1.9*sin(w*3),-37+10*cos(w*2+.72))
    for(const bird of flock){
      centroid.setScalar(0);heading.setScalar(0);separation.setScalar(0)
      let n=0
      for(const other of flock) {
        if(other===bird) continue
        offset.subVectors(bird.p,other.p)
        const d=offset.lengthSq()
        if(d>56) continue
        n++
        centroid.add(other.p)
        heading.add(other.v)
        if(d<5) separation.addScaledVector(offset,(5-d)/max(d,.06))
      }
      bird.a.subVectors(waypoint,bird.p).multiplyScalar(.50).addScaledVector(bird.v,-.64)
      if(n){
        centroid.multiplyScalar(1/n).sub(bird.p)
        heading.multiplyScalar(1/n).sub(bird.v)
        bird.a.addScaledVector(centroid,.34).addScaledVector(heading,.85).addScaledVector(separation,2.7)
      }
      const below=ground(bird.p.x,bird.p.z)+6-bird.p.y
      bird.a.y+=below>0 ? min(8,below*2) : .42*sin(t*2+bird.p.x)
      bird.a.clampLength(0,9)
    }
    for(const bird of flock) {
      bird.v.addScaledVector(bird.a,dt).clampLength(3.35,8.8)
      bird.p.addScaledVector(bird.v,dt)
    }
  }
  return (t,dt)=>{
    time.value=t
    let remaining=min(.18,max(0,dt||0))
    while(remaining>1e-6) {
      const step=min(1/45,remaining)
      steer(t-remaining,step)
      remaining-=step
    }
    for(let i=0;i<flock.length;i++){
      const {p,v,a,scale}=flock[i]
      dummy.position.copy(p)
      dummy.lookAt(facing.addVectors(p,v))
      dummy.rotateZ(T.MathUtils.clamp((v.x*a.z-v.z*a.x)*.017,-.58,.58))
      dummy.scale.setScalar(scale)
      dummy.updateMatrix()
      wings.setMatrixAt(i,dummy.matrix)
    }
    wings.instanceMatrix.needsUpdate=true
  }
}

export function create(scene,camera,renderer,quality=1){
  const q=quality===2?2:quality===0?0:1
  let state=0x9e3779b9
  const random=()=>((state=(Math.imul(state,1664525)+1013904223)>>>0)/4294967296)
  const sun=V(.126,.229,-1).normalize(),time={value:0}
  scene.background=C('#eba776')
  scene.fog=new T.Fog('#f0b37e',10,127)
  camera.fov=52
  camera.near=.085
  camera.far=540
  camera.updateProjectionMatrix()
  const hemi=new T.HemisphereLight('#fff0d6','#887363',1.25)
  const key=new T.DirectionalLight('#ffcf89',3.65)
  key.target.position.set(0,0,-7)
  key.position.copy(key.target.position).addScaledVector(sun,95)
  key.castShadow=q>0
  key.shadow.mapSize.setScalar(q===2?2048:1024)
  Object.assign(key.shadow.camera,{left:-33,right:33,top:21,bottom:-21,near:1,far:170})
  key.shadow.camera.updateProjectionMatrix()
  key.shadow.normalBias=.038
  key.shadow.bias=-.00015
  const bounce=new T.DirectionalLight('#aaccff',.56)
  bounce.position.set(-16,18,4)
  scene.add(key,key.target,hemi,bounce)
  sky(scene,sun,time)
  for(let i=2;i>=0;i--) mountainRange(scene,i,q,sun)
  terrain(scene,q)
  forest(scene,random,q,time)
  lake(scene,sun,time,q)
  air(scene,sun,time,random,q)
  const fly=birds(scene,random,q)
  function update(t,dt) {
    time.value=t
    const phase=t*TAU/30
    const z=18.5*cos(phase+.42)-1.8
    const x=river(z)+sin(phase-1.12)*(width(z)-.12)
    const y=2.2+.63*sin(phase*2+.45)+4.05*(.5-.5*cos(phase+.15))
    camera.position.set(x,y,z)
    camera.lookAt(x*.54+1.55,y-1.28+.5*cos(phase*2),z-28)
    camera.rotateZ(.017*sin(phase*2+.3))
    fly(t,dt)
  }
  update(0,0)
  return update
}
