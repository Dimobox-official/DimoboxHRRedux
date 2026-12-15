import * as T from 'three'

// A coastal stack in the first light. The fragment program solves the sea surface
// and the basalt field independently so that foam follows the moving waterline.
const fragment = /* glsl */`
precision highp sampler3D;
uniform sampler3D volume;
uniform vec2 resolution;
uniform float clockTime;
uniform vec3 eye;
uniform mat3 basis;
varying vec2 screen;
const vec3 sun = vec3(-.23221,.15380,.96043);
const vec3 sunTint = vec3(1.,.526,.208);
const float farClip=152.;
const float pi=3.14159265;

float sat(float v){return clamp(v,0.,1.);}
float sq(float v){return v*v;}
float jitter(vec2 uv) { return fract(52.982*.01*fract(dot(uv,vec2(.06711056,.00583715)))*100.); }
float noise3(vec3 p) { return texture(volume,p/64.).r; }
float noise2(vec2 p) { return noise3(vec3(p,.5)); }
const mat3 twist=mat3(.8,0.,-.6, -.36,.8,-.48, .48,.6,.64);
float fb(vec3 p) {
  float s=.54*noise3(p);
  p=twist*p*2.08;
  s+=.265*noise3(p);
  p=twist*p*2.17;
  s+=.132*noise3(p);
  return s+.063*noise3(twist*p*2.11);
}
float f2(vec2 p) {
  return .54*noise2(p)+.265*noise2(p*2.09)+.132*noise2(p*4.38)+.063*noise2(p*8.7);
}

vec3 clearSky(vec3 rd) {
  float r=length(rd-sun);
  vec3 horizon=mix(vec3(.82,.46,.34),vec3(1.7,.69,.27),exp(-r*1.1));
  float y=max(.0,rd.y);
  vec3 zenith=vec3(.065,.17,.335);
  vec3 color=mix(horizon,zenith,1.-exp(-y*5.7));
  color+=sunTint*(.21/(.075+r*r*3.4)+4.2*exp(-r*22.));
  return color;
}

// Cloud deck occupies a finite layer. Scale the marching interval with the
// view angle and integrate in front-to-back order using Beer attenuation.
float cloudShape(vec3 p) {
  float h=(p.y-36.)/43.;
  float shape=smoothstep(.0,.24,h)*(1.-smoothstep(.48,1.,h));
  p.xz+=vec2(.91,-.21)*clockTime;
  vec3 q=p*vec3(.021,.036,.021)+vec3(6.,0.,9.);
  float broad=noise3(q*.52);
  float tower=noise3(q+1.24);
  float density=.39*broad+.42*tower+.19*noise3(q*2.36);
  return (density-.48)*1.78 + (shape-.66)*.6;
}
float cloud(vec3 p) {
  float density=cloudShape(p);
  if(density<-.06) return 0.;
  vec3 detail=p*.136+vec3(.112,.016,-.025)*clockTime;
  float erosion=noise3(detail)-.5;
  #if QUALITY > 0
    erosion+=.53*(noise3(twist*detail*2.7)-.5);
  #endif
  return max(0.,density+.235*erosion);
}
vec3 sky(vec3 rd,float seed,bool reflected) {
  vec3 behind=clearSky(rd);
  float r=length(rd-sun);
  if(!reflected) behind+=vec3(29.,21.,11.)*(1.-smoothstep(.017,.0195,r));
  if(rd.y<.024) return behind;
  float bottom=36./rd.y;
  float span=min(43./rd.y,540.);
  float samples=reflected ? float(REFLECT_CLOUDS) : float(CLOUDS);
  float stepLen=span/samples;
  float trans=1.;
  vec3 light=vec3(0.);
  float aureole=.3+1.6*exp(-r*5.)+.72/(.27+12.*r*r);
  float gap=smoothstep(.018,.19,r);
  for(int i=0;i<CLOUDS;++i) {
    if(float(i)>=samples || trans<.018) break;
    float d=bottom+(float(i)+seed)*stepLen;
    vec3 p=rd*d;
    float den=cloud(p)*gap;
    if(den<.002) continue;
    float sunPath=max(0.,cloudShape(p+sun*9.5))*4.8;
    #if QUALITY > 0
      sunPath+=max(0.,cloudShape(p+sun*28.))*2.2;
    #endif
    float direct=exp(-sunPath);
    vec3 ambient=mix(vec3(.067,.080,.118),vec3(.35,.34,.355),sat((p.y-36.)*.026));
    vec3 scattering=ambient+vec3(1.,.59,.308)*direct*aureole*(.95+.4*den);
    scattering+=vec3(.23,.081,.019)*exp(-r*3.2);
    float absorb=1.-exp(-den*stepLen*.115);
    light+=trans*absorb*scattering;
    trans*=1.-absorb;
  }
  vec3 color=light+behind*trans;
  float haze=smoothstep(.025,.19,rd.y);
  color=mix(behind,color,haze);
  if(!reflected){
    // Thin shafts below the cloud layer, spreading away from the rising sun.
    float stripe=noise2(vec2(5.,atan(rd.x-sun.x,rd.y-sun.y)*28. + clockTime*.13));
    color+=sunTint*exp(-r*5.)*.26*stripe*smoothstep(.02,.15,r);
  }
  return color;
}

// A low offshore skyline and several overlapping strata of low coastal haze.
vec3 horizonLine(vec3 color,vec3 rd) {
  float x=rd.x/max(.1,rd.z);
  float ridge=.012+.084*smoothstep(.12,.77,abs(x+.16))+.065*f2(vec2(x*16.,7.1));
  float ridge2=.003+.063*smoothstep(.06,.68,abs(x+.26))+.053*f2(vec2(x*20.,3.2));
  float warmth=exp(-abs(x+.24)*2.7);
  vec3 land=mix(vec3(.185,.164,.158),vec3(.68,.326,.168),warmth);
  color=mix(land*1.33,color,smoothstep(ridge-.0016,ridge+.0016,rd.y));
  color=mix(land*.73,color,smoothstep(ridge2-.001,ridge2+.001,rd.y));
  return color;
}

// Tapered block with chipped vertical seams. Stack and arch sit right of the
// sun, with the smaller weathered needles farther out to sea.
float block(vec3 p,vec3 radius) {
  vec3 d=abs(p)-radius;
  return min(max(d.x,max(d.y,d.z)),0.)+length(max(d,0.));
}
float stack(vec3 p,vec3 c,vec3 radius) {
  vec3 s=p-c;
  s.xz+=s.y*vec2(.14,-.095);
  s.xz=mat2(.94,.341,-.341,.94)*s.xz;
  float body=block(s,radius-vec3(.74)+vec3(-s.y*.12,0.,-s.y*.08))-.74;
  return max(body,dot(s,vec3(.54,.84,-.03))-radius.y*.93);
}
float cobbles(vec3 p){
  vec3 t=p-vec3(-3.64,-.26,4.52);
  t.y+=t.x*.25;
  float nearRock=length(t*vec3(.8,1.58,1.08))-1.61;
  nearRock=min(nearRock,length((p-vec3(3.92,-.42,5.86))*vec3(.88,1.48,.67))-1.81);
  nearRock=min(nearRock,length((p-vec3(2.23,-.24,7.8))*vec3(.94,1.34,.62))-.87);
  nearRock=min(nearRock,length((p-vec3(-4.78,-.31,9.58))*vec3(.63,1.41,.84))-1.45);
  return nearRock*.65;
}
float coast(vec3 p) {
  float cliff=max(5.15+.348*p.z+.18*p.y-p.x,p.y-4.1-.24*p.z);
  cliff=max(cliff,6.-p.z);
  if(cliff<9.) cliff+=(noise3(vec3(p.z*.135,p.y*.075,p.x*.083))-.5)*4.3;
  float arch=stack(p,vec3(12.5,2.,30.),vec3(6.,8.55,4.4));
  vec2 mouth=vec2(p.x-11.65+.06*p.y,max(p.y-1.6,0.)*.83);
  arch=max(arch,2.52-length(mouth));
  float d=min(cliff,arch);
  d=min(d,stack(p,vec3(7.7,.5,20.5),vec3(1.7,2.7,2.5)));
  d=min(d,stack(p,vec3(-24.4,1.35,40.),vec3(3.85,6.9,3.8)));
  d=min(d,stack(p,vec3(-18.9,1.1,38.),vec3(1.5,3.44,1.9)));
  d=min(d,stack(p,vec3(-35.25,2.27,43.),vec3(5.7,8.,7.2)));
  d=min(d,stack(p,vec3(3.9,.2,65.),vec3(3.5,4.2,3.8)));
  d=min(d,stack(p,vec3(-7.3,-.4,46.6),vec3(3.44,1.62,2.8)));
  float amp=mix(.16,1.14,smoothstep(4.,34.,p.z));
  if(d<3.) {
    vec3 u=p*vec3(.76,.38,.63);
    d+=amp*(noise3(u)+.47*noise3(u*2.15)-.735);
  }
  if(p.z<16.) d=min(d,cobbles(p));
  if(d<.65){
    vec3 v=p*vec3(2.32,3.6,2.72);
    d+=(noise3(v)-.5)*.212+(noise3(v*2.4)-.5)*.106;
    #if QUALITY > 0
      d+=.052*(noise3(v*5.84)-.5);
    #endif
  }
  return d;
}
float traceRock(vec3 ro,vec3 rd,float limit,int steps) {
  float t=.035;
  for(int i=0;i<ROCK_STEPS;i++){
    if(i>=steps || t>limit) break;
    vec3 p=ro+rd*t;
    if(p.y>23. || p.y< -1.26 || p.z>115.) break;
    float h=coast(p);
    if(h<.003+t*.00072) return t;
    t+=max(.006,h*.61);
  }
  return farClip+1.;
}
float facets(vec3 p) {
  vec3 t=p*vec3(22.,38.,24.);
  return coast(p)+.013*(noise3(t)+.5*noise3(t*2.6)-.75);
}
vec3 rockNormal(vec3 p,float t) {
  vec2 e=vec2(1.,-1.)*min(.055,.002+t*.00058);
  return normalize(e.xyy*facets(p+e.xyy)+e.yyx*facets(p+e.yyx)+
                   e.yxy*facets(p+e.yxy)+e.xxx*facets(p+e.xxx));
}
float visibility(vec3 p, vec3 normal) {
  float t=.09, result=1.;
  for(int i=0;i<SHADOW_STEPS;i++) {
    float d=coast(p+normal*.055+t*sun);
    result=min(result,10.*d/t);
    t+=clamp(d*.78,.065,4.8);
    if(result<=.03 || t>32.) break;
  }
  return sat(result);
}
vec3 haze(vec3 color,vec3 rd,float d,vec3 p) {
  float fog=1.-exp(-.009*d-.014*d*exp(-max(.0,p.y)*.55)*(.28+noise2(p.xz*.08+.024*clockTime)));
  vec3 fogColor=mix(vec3(.24,.23,.216),vec3(.99,.48,.186),exp(-length(rd-sun)*2.1));
  return mix(color,fogColor,fog);
}
vec3 basalt(vec3 p,vec3 rd,float d) {
  vec3 n=rockNormal(p,d);
  float diffuse=max(.0,dot(n,sun));
  float occlusion=.38+.62*sat(coast(p+n*.64)*1.7);
  float facing=sat(1.+dot(n,rd));
  float wet=1.-smoothstep(.13,.96,p.y+.13*(noise3(p*2.3)-.5));
  float sunlit=diffuse>.001 ? visibility(p,n):0.;
  float grain=fb(p*vec3(2.87,8.75,2.48));
  float layer=smoothstep(.48,.75,fb(p*vec3(.8,3.86,.8)+vec3(0.,p.x*.37,0.)));
  float cracks=1.-smoothstep(.0,.042,abs(noise3(p*vec3(1.46,4.17,1.12))-.45));
  vec3 stone=mix(vec3(.086,.090,.099),vec3(.30,.192,.129),layer);
  stone*=.4+1.47*grain;
  stone*=1.-cracks*.32;
  float moss=smoothstep(.47,.67,noise3(p*1.32))*smoothstep(.32,.68,n.y)*smoothstep(1.,2.,p.y);
  stone=mix(stone,vec3(.153,.162,.065),moss);
  vec3 ambient=mix(vec3(.087,.096,.117),vec3(.48,.60,.77),n.y*.5+.5);
  vec3 color=stone*(1.-.53*wet)*(ambient*occlusion+sunTint*3.85*diffuse*sunlit);
  vec3 r=reflect(rd,n);
  float shine=max(dot(sun,r),.0);
  color+=vec3(.153,.203,.271)*pow(facing,4.)*occlusion*(.35+wet*2.);
  color+=sunTint*sunlit*(.52*pow(shine,36.)+wet*6.*pow(shine,124.));
  color+=wet*clearSky(r)*(.035+.22*pow(facing,5.))*smoothstep(.0,.44,r.y);
  return haze(color,rd,d,p);
}

// Swell phase velocities follow deep water dispersion. Short ripples die
// away with distance, keeping the sun's reflection stable in the far field.
float swell(vec2 p) {
  float t=clockTime;
  float a=dot(p,vec2(.44,1.19))+3.53*t;
  float b=dot(p,vec2(-.83,1.84))+4.45*t+.7*sin(.52*p.x);
  float c=dot(p,vec2(1.36,2.25))+5.08*t;
  return .162*sin(a)+.082*sin(b)+.047*sin(c)-.025*cos(2.*a)
    +.13*(noise2(p*.71+vec2(.18,.84)*t)-.5);
}
float sea(vec2 p,float d) {
  float h=swell(p),t=clockTime;
  float scale=1.-smoothstep(32.,96.,d);
  vec2 uv=vec2(p.x*.9,p.y*1.85);
  uv+=vec2(.16,.3)*noise2(p*1.8);
  h+=scale*(.071*(noise2(uv*1.7+vec2(-.43,1.61)*t)-.5)
     +.034*(noise2(uv*4.27+vec2(.67,2.22)*t)-.5));
  #if QUALITY > 0
    h+=.014*(1.-smoothstep(9.,42.,d))*(noise2(uv*8.8+vec2(-.75,3.2)*t)-.5);
  #endif
  return h;
}
float traceWater(vec3 ro,vec3 rd) {
  if(rd.y>=-.0001) return farClip+1.;
  float a=(ro.y-.49)/-rd.y,b=(ro.y+.49)/-rd.y;
  if(a>farClip) return farClip+1.;
  float t=ro.y/-rd.y;
  // Bracket the nearest crest before refining. Prevents the whole ocean
  // from stretching when the camera drops near grazing incidence.
  float end=min(b,farClip),stepLen=(end-a)/float(SEA_STEPS);
  for(int i=0;i<SEA_STEPS;i++) {
    t=a+stepLen;
    vec3 p=ro+t*rd;
    if(p.y<swell(p.xz)){b=t;break;}
    a=t;
  }
  for(int i=0;i<5;i++){
    t=(a+b)*.5;
    vec3 p=ro+rd*t;
    if(p.y<sea(p.xz,t)) b=t;else a=t;
  }
  return (a+b)*.5;
}
vec3 ocean(vec3 p,vec3 rd,float d,float seed) {
  vec2 e=vec2(.006+.0018*d,0.);
  float h=sea(p.xz,d);
  vec3 n=normalize(vec3(sea(p.xz-e.xy,d)-sea(p.xz+e.xy,d),e.x*2.,
                        sea(p.xz-e.yx,d)-sea(p.xz+e.yx,d)));
  // Blend away very steep normals when the local waves self-occlude.
  n=normalize(mix(n,vec3(0,1,0),.26+.26*smoothstep(14.,55.,d)));
  vec3 r=reflect(rd,n);
  r.y=max(.023,abs(r.y));r=normalize(r);
  float grazing=1.-sat(dot(-rd,n));
  float fresnel=.026+.91*pow(grazing,5.);
  vec3 env=sky(r,seed,true);
  float along=traceRock(p+n*.095,r,46.,REFLECT_STEPS);
  if(along<46.){
    vec3 rp=p+n*.095+r*along;
    env=haze(vec3(.044,.045,.054),r,along,rp);
  }
  float shadow=1.;
  if(dot(rd,sun)>.65 && d<46.) shadow=visibility(p,vec3(0,1,0));
  float facet=max(0.,dot(r,sun));
  float streak=pow(facet,165.)*.76+pow(facet,1640.)*4.5+pow(facet,7800.)*14.;
  vec3 deep=mix(vec3(.006,.035,.054),vec3(.013,.146,.146),smoothstep(-.24,.33,h));
  vec3 color=mix(deep,env,fresnel);
  color+=vec3(.028,.168,.143)*smoothstep(.085,.35,h)*shadow*pow(sat(dot(rd,sun)),4.);
  color+=sunTint*streak*shadow;
  float edge=max(coast(p),0.);
  vec2 flow=p.xz*1.9+vec2(.09,.53)*clockTime+vec2(h,.23*h);
  float foamNoise=f2(flow*1.21);
  float surf=1.-smoothstep(.04,1.08+.54*sin(clockTime*2.9+p.z),edge*1.34);
  float breakers=smoothstep(.205,.40,h)*(.33+.67*noise2(p.xz*2.3));
  float foam=smoothstep(.50,.75,.9*foamNoise+max(surf,breakers)*.63-.23);
  foam=max(foam,.77*(1.-smoothstep(.015,.058,edge)));
  float bubbles=smoothstep(.28,.65,noise2(flow*10.));
  color=mix(color,vec3(.61,.71,.75)*(.64+.36*bubbles)+sunTint*.27*shadow,foam);
  return haze(color,rd,d*.72,p);
}

void main() {
  vec2 uv=screen*2.-1.;
  uv.x*=resolution.x/resolution.y;
  vec3 rd=normalize(basis*vec3(uv*.455,1.));
  float seed=jitter(gl_FragCoord.xy);
  float seaHit=traceWater(eye,rd);
  float rockHit=traceRock(eye,rd,min(farClip,seaHit),ROCK_STEPS);
  vec3 color;
  if(rockHit<seaHit && rockHit<farClip){
    color=basalt(eye+rockHit*rd,rd,rockHit);
  } else if(seaHit<farClip) {
    color=ocean(eye+seaHit*rd,rd,seaHit,seed);
  } else {
    color=horizonLine(sky(rd,seed,false),rd);
  }
  // A subtle warm veil into the lens, with a soft rolloff in the corners.
  color+=sunTint*.104*exp(-length(rd-sun)*3.95);
  color*=1.-.235*dot(screen-.5,screen-.5);
  color+=.005*(seed-.5);
  gl_FragColor=vec4(max(vec3(.0),color),1.);
  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}`

function noiseVolume() {
  // Periodic Gaussian-like volume, generated once and trilinearly filtered by the GPU.
  const data=new Uint8Array(64**3)
  let state=183451
  for(let i=0;i<data.length;i++) {
    state=(Math.imul(state,1664525)+1013904223)>>>0
    data[i]=state>>>24
  }
  const tex=new T.Data3DTexture(data,64,64,64)
  tex.format=T.RedFormat
  tex.type=T.UnsignedByteType
  tex.minFilter=tex.magFilter=T.LinearFilter
  tex.wrapS=tex.wrapT=tex.wrapR=T.RepeatWrapping
  tex.needsUpdate=true
  return tex
}

export function create(scene,camera,renderer,quality=1){
  const q=quality===2?2:quality===0?0:1
  const eye=new T.Vector3(),basis=new T.Matrix3(),resolution=new T.Vector2()
  const uniforms={volume:{value:noiseVolume()},resolution:{value:resolution},eye:{value:eye},
    clockTime:{value:0},basis:{value:basis}}
  const material=new T.ShaderMaterial({
    uniforms,
    defines:{QUALITY:q, CLOUDS:[11,23,37][q],REFLECT_CLOUDS:[4,7,12][q],
      ROCK_STEPS:[47,76,108][q],SHADOW_STEPS:[5,9,15][q],SEA_STEPS:[6,11,17][q],REFLECT_STEPS:[9,17,26][q]},
    vertexShader:`varying vec2 screen;
      void main(){screen=uv;gl_Position=vec4(position.xy,0.,1.);}`,
    fragmentShader:fragment,
    depthWrite:false,depthTest:false
  })
  const viewport=new T.Mesh(new T.PlaneGeometry(2,2),material)
  viewport.frustumCulled=false
  scene.add(viewport)
  const forward=new T.Vector3(),right=new T.Vector3(),up=new T.Vector3()
  const update=(t,dt)=>{
    renderer.getDrawingBufferSize(resolution)
    uniforms.clockTime.value=t
    const theta=t*Math.PI/15
    eye.set(.42+2.25*Math.sin(theta),2.06+.82*Math.sin(theta-.17)+.14*Math.sin(3*theta),-1.85+1.93*Math.cos(theta))
    const yaw=.048-.138*Math.sin(theta+.34)
    const pitch=-.048+.036*Math.cos(theta*2+.6)
    forward.set(Math.sin(yaw)*Math.cos(pitch),Math.sin(pitch),Math.cos(yaw)*Math.cos(pitch))
    right.set(Math.cos(yaw),0,-Math.sin(yaw)).applyAxisAngle(forward,.011*Math.sin(theta*2))
    up.crossVectors(forward,right)
    basis.set(right.x,up.x,forward.x,right.y,up.y,forward.y,right.z,up.z,forward.z)
  }
  update(0,0)
  return update
}
