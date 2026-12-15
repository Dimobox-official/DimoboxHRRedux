import * as T from 'three'
import {Reflector} from 'three/addons/objects/Reflector.js'
import {mergeGeometries} from 'three/addons/utils/BufferGeometryUtils.js'
import concreteImage from '../Materials/Concrete_Color.png'
import concreteBump from '../Materials/Concrete_NormalGL.png'

// The tidal gallery. All dimensions in metres, all site geometry generated here.
export function create(scene,camera,renderer,quality) {
  const tau=Math.PI*2
  let seed=7139,loaded=0
  const rand=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296)
  function add(o,x=0,y=0,z=0){o.position.set(x,y,z);scene.add(o);return o}
  function canvas(w,h,paint) {
    const el=document.createElement('canvas');el.width=w;el.height=h
    paint(el.getContext('2d'))
    const tex=new T.CanvasTexture(el)
    tex.colorSpace=T.SRGBColorSpace;tex.anisotropy=4
    return tex
  }
  const timber=canvas(256,1024,c=>{
    c.fillStyle='#be7744';c.fillRect(0,0,256,1024)
    for(let i=0;i<6000;i++){
      const x=rand()*256,y=rand()*1250-256,swing=rand()*3
      c.strokeStyle=rand()<.6?'#54270626':'#ffce8450'
      c.lineWidth=rand()*1.7;c.beginPath();c.moveTo(x,y)
      c.bezierCurveTo(x+swing,y+85,x-swing*.3,y+170,x+.7,y+210+rand()*120);c.stroke()
    }
  })
  const load=(url,srgb)=>{
    const tex=new T.TextureLoader().load(url,()=>loaded++)
    tex.wrapS=tex.wrapT=T.RepeatWrapping
    tex.anisotropy=quality?4:1
    if(srgb)tex.colorSpace=T.SRGBColorSpace
    return tex
  }
  const stone=load(concreteImage,true),normal=load(concreteBump,false)
  const plaster=new T.MeshStandardMaterial({map:stone,normalMap:normal,normalScale:new T.Vector2(.29,.29),roughness:.85,color:0xfff6e8})
  const travertine=plaster.clone();travertine.color.setRGB(1.7,1.56,1.38);travertine.roughness=.55
  const oak=new T.MeshStandardMaterial({map:timber,roughness:.51})
  const metal=new T.MeshStandardMaterial({color:0x433d35,metalness:.61,roughness:.37})
  const charcoal=new T.MeshStandardMaterial({color:0x242527,roughness:.81})
  const cove=new T.MeshBasicMaterial({color:new T.Color(3.1,1.85,.61)})
  const fabric=new T.MeshStandardMaterial({color:0xd9cdb5,roughness:.95})
  const groups=new Map()
  function box(mat,x,y,z,w,h,d,angle=0) {
    const geo=new T.BoxGeometry(w,h,d)
    const uv=geo.attributes.uv
    if(mat===plaster||mat===travertine) {
      // Use one complete formed panel per slab, leaving a narrow shadow gap.
      const u=rand()<.5?.018:.518,v=rand()<.5?.018:.518
      for(let i=0;i<uv.count;i++)uv.setXY(i,u+.464*uv.getX(i),v+.464*uv.getY(i))
    } else if(mat===oak){
      const offset=rand()*.63
      for(let i=0;i<uv.count;i++)uv.setX(i,offset+uv.getX(i)*.36)
    }
    geo.rotateY(angle);geo.translate(x,y,z)
    if(!groups.has(mat))groups.set(mat,[])
    groups.get(mat).push(geo)
  }
  scene.background=new T.Color(0xe4efed)
  scene.fog=new T.FogExp2(0xe3e6dc,.009)
  renderer.toneMappingExposure=1.12
  camera.fov=52;camera.near=.08;camera.far=290;camera.updateProjectionMatrix()
  const sun=add(new T.DirectionalLight(0xffe6be,4.35),13,14,7)
  add(sun.target,-1,0,-2)
  renderer.shadowMap.enabled=true
  sun.castShadow=true
  sun.shadow.mapSize.setScalar([1024,2048,4096][quality])
  Object.assign(sun.shadow.camera,{left:-14,right:14,top:14,bottom:-14,near:1,far:48})
  sun.shadow.camera.updateProjectionMatrix();sun.shadow.normalBias=.012;sun.shadow.bias=-.00015
  add(new T.HemisphereLight(0xe0eeff,0xd4b89d,1.51))
  add(new T.PointLight(0xffb66a,21,10,1.6),-4.9,1,-1.1)
  add(new T.PointLight(0x9bdffc,16,10,1.7),1.2,.73,1)
  // Receding mountain ridges beyond a circular borrowed view.
  for(let layer=0;layer<5;layer++){
    const g=new T.PlaneGeometry(205,1,420,1),p=g.attributes.position
    for(let i=0;i<p.count;i++){
      const x=p.getX(i)
      const ridge=1.28+layer*2.35+Math.sin(x*.16+layer*4)*1.76+Math.cos(x*.45+layer)*.68+rand()*.31
      p.setY(i,p.getY(i)>0?ridge:-18)
    }
    const m=new T.MeshBasicMaterial({color:[0x638384,0x829a9b,0x92abad,0xaec1c0,0xc0caca][layer],side:T.DoubleSide})
    add(new T.Mesh(g,m),0,0,-16-layer*7)
    const side=add(new T.Mesh(g,m),20+layer*8,-.4,0);side.rotation.y=-tau/4
  }
  const shape=new T.Shape()
  shape.moveTo(-9,-4);shape.lineTo(-9,4);shape.lineTo(9,4);shape.lineTo(9,-4);shape.closePath()
  const circle=new T.Path();circle.absarc(1.55,-.56,2.54,0,tau,false);shape.holes.push(circle)
  const wall=new T.ExtrudeGeometry(shape,{depth:.65,curveSegments:80,bevelEnabled:false})
  const uv=wall.attributes.uv
  for(let i=0;i<uv.count;i++)uv.setXY(i,uv.getX(i)/6+.25,uv.getY(i)/4+.25)
  const back=add(new T.Mesh(wall,plaster),0,4,-6)
  back.castShadow=back.receiveShadow=true
  // Courtyard paving, slatted roof and freestanding cedar fins.
  for(let i=0;i<9;i++)for(let j=0;j<12;j++){
    const x=(i-4)*1.92,z=-4.76+j*1.36
    if(Math.abs(x)>4.8||j===0||j>=10)box(travertine,x,-.085,z,1.912,.24,1.351)
  }
  for(const s of [-1,1]){
    box(metal,s*4.79,-.08,2,.07,.29,14)
    box(cove,s*4.77,-.022,2,.04,.032,14)
    for(let i=0;i<4;i++){
      const z=-4.93+4.8*i
      box(plaster,s*7.7,3.98,z,.69,7.94,.76)
      box(metal,s*7.71,7.65,z,.88,.25,1.15)
    }
  }
  for(let i=0;i<64;i++)box(oak,-7.16,3.92,-5.15+i*.255,.26,7.84,.113,-.28)
  box(charcoal,-7.55,3.92,2.6,.18,7.85,16.3)
  for(let i=0;i<17;i++)box(metal,7.83,3.9,-5.15+i*.97,.16,7.8,.07)
  for(let i=0;i<32;i++)box(oak,-8+i*.52,7.77,2.3,.178,.5,16.2)
  for(let i=0;i<6;i++)box(metal,0,7.46,-5+i*3.1,16,.21,.18)
  for(let i=0;i<13;i++)box(oak,-5.65,7.15,-3.9+i*.8,4.2,.2,.39)
  // A low bench and flush approach stones.
  for(const z of [-2.4,2.7,6.6]){
    box(oak,-5.93,.36,z,1.02,.18,3.3)
    for(const s of [-1,1])box(metal,-5.93,.18,z+s*1.23,.81,.32,.11)
    for(let k=-1;k<=1;k++)box(fabric,-5.93,.5,z+k*1.02,.88,.13,.99)
  }
  for(let i=0;i<7;i++)box(travertine,2.76,.04,7.4-i*1.23,1.75,.22,1.02)
  const cx=-1.18,cz=-.67
  box(charcoal,cx,.02,cz,3.32,.42,3.32)
  box(cove,cx,.229,cz,3.36,.026,3.36)
  box(travertine,cx,.372,cz,3.78,.26,3.78)
  box(metal,cx,.538,cz,1.53,.08,.92)
  for(const [m,objects] of groups){
    const mesh=add(new T.Mesh(mergeGeometries(objects),m))
    mesh.castShadow=mesh.receiveShadow=m!==cove
  }
  // A continuous forged bronze loop on a shallow plinth.
  const path=[]
  for(let i=0;i<120;i++){
    const a=tau*i/120
    path.push(new T.Vector3(1.18*Math.cos(a)+.21*Math.sin(2*a),1.53*Math.sin(a),.63*Math.cos(2*a)))
  }
  const bronze=new T.MeshStandardMaterial({color:0xc78750,metalness:.91,roughness:.22,envMapIntensity:1.04})
  const sculpture=add(new T.Mesh(new T.TubeGeometry(new T.CatmullRomCurve3(path,true),245,.225,36,true),bronze),cx,2.32,cz+.38)
  sculpture.rotation.y=-.31
  sculpture.castShadow=sculpture.receiveShadow=true
  const probe=new T.WebGLCubeRenderTarget([128,256,512][quality],{type:T.HalfFloatType,generateMipmaps:true,minFilter:T.LinearMipmapLinearFilter})
  const cube=add(new T.CubeCamera(.06,160,probe),cx,2.13,cz)
  const width=[512,896,1440][quality]
  const pool=add(new Reflector(new T.PlaneGeometry(9.58,12.32),{
    textureWidth:width,textureHeight:Math.round(width*9/16),clipBias:.0004,multisample:0,
    shader:{
      uniforms:{...Reflector.ReflectorShader.uniforms,time:{value:0}},
      vertexShader:`
       uniform mat4 textureMatrix;varying vec4 proj;varying vec3 world;
       void main(){
         world=(modelMatrix*vec4(position,1.)).xyz;
         proj=textureMatrix*vec4(position,1.);
         gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);
       }`,
      fragmentShader:`
       uniform sampler2D tDiffuse;
       uniform float time;
       varying vec4 proj;
       varying vec3 world;
       void main(){
         vec2 p=world.xz;
         float k=time*.79;
         vec2 wave=vec2(sin(dot(p,vec2(4.,12.))+k),sin(dot(p,vec2(1.,23.))-k));
         wave+=.34*vec2(cos(29.*p.x+wave.y+k),sin(56.*p.y+wave.x+k));
         vec2 uv=proj.xy/proj.w+wave*vec2(.00082,.0029);
         vec3 bounce=texture2D(tDiffuse,uv).rgb;
         vec3 eye=normalize(cameraPosition-world);
         float fres=.075+.89*pow(1.-clamp(eye.y,0.,1.),4.);
         vec2 edge=abs(p-vec2(-1.18,-.67))-vec2(1.66);
         float occlusion=smoothstep(.0,.84,length(max(vec2(0),edge)));
         float caustic=pow(abs(.37*wave.x+.29*wave.y),4.);
         vec3 bed=vec3(.017,.089,.092)*(.46+.54*occlusion+.44*caustic);
         gl_FragColor=vec4(mix(bed,bounce,fres),1.);
         #include <tonemapping_fragment>
         #include <colorspace_fragment>
       }`
    }
  }),0,-.045,2.03)
  pool.rotation.x=-tau/4
  let captured=false
  function update(t){
    // Bake static indirect specular once, without the sculpture or its planar reflector.
    if(!captured&&loaded===2){
      sculpture.visible=pool.visible=false
      cube.update(renderer,scene)
      sculpture.visible=pool.visible=true
      bronze.envMap=probe.texture;bronze.needsUpdate=true
      metal.envMap=probe.texture;metal.envMapIntensity=.52;metal.needsUpdate=true
      captured=true
    }
    const a=t*tau/30
    camera.position.set(3.21*Math.cos(a+.46),1.61+.56*Math.sin(2*a+.41),6.85+1.65*Math.cos(a))
    camera.lookAt(-.39+.32*Math.sin(a),2.13+.28*Math.sin(a),-1.42)
    pool.material.uniforms.time.value=t
  }
  update(0)
  return update
}
