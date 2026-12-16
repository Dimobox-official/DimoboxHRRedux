R"(#version 300 es
precision highp float;
in vec3 ray;
out vec4 color;
uniform vec4 weather; // night, overcast, seconds, snowfall
uniform vec4 lunar;   // heading, moon, stars
uniform vec4 storm;   // heading, discharge, ground mist
float h2(vec2 p){
 vec3 v=fract(p.xyx*vec3(.1031,.1030,.0973));
 v+=dot(v,v.yzx+33.33);return fract((v.x+v.y)*v.z);
}
float noise2(vec2 p){
 vec2 b=floor(p),q=fract(p);q=q*q*(3.-2.*q);
 return mix(mix(h2(b),h2(b+vec2(1,0)),q.x),mix(h2(b+vec2(0,1)),h2(b+vec2(1)),q.x),q.y);
}
float bend(float h,float seed){
 vec2 uv=vec2(7.5*h,seed);
 return (noise2(uv)-.5)*.177+(noise2(uv*4.3)-.5)*.047+(noise2(uv*15.)-.5)*.019;
}
float arc(float x,float w){
 return 1.-smoothstep(.0,w,abs(x))+.17*exp(-abs(x)*85.);
}
void main(){
 vec3 d=normalize(ray);
 float u=max(0.,d.z),air=pow(u,.55),cover=weather.y;
 vec2 p=d.xy*2.7/max(.12,d.z+.14)+vec2(weather.z*.015*(1.+cover),0.);
 float cloud=.56*noise2(p)+.28*noise2(p*2.4)+.16*noise2(p*5.);
 float layer=smoothstep(.43-.23*cover,.77-.21*cover,cloud)*smoothstep(.015,.26,u);
 vec3 sky;
 if(weather.x>.5){
   sky=mix(vec3(.073,.14,.245),vec3(.005,.012,.048),air);
   if(lunar.w>.5 && u>.015){
     vec2 grid=d.xy*174./(1.+u);
     vec2 id=floor(grid);
     float key=h2(id);
     vec2 st=fract(grid)-(.18+.64*vec2(h2(id+43.),h2(id-17.)));
     float radius=.087+.067*key;
     float point=(1.-smoothstep(.0,radius,length(st)))*smoothstep(.967,1.,key);
     sky+=vec3(.82,.89,1.)*point*smoothstep(.015,.26,u)*(1.-cover);
   }
   if(lunar.z>.5){
     vec3 axis=vec3(lunar.xy*.94,.34117444);
     vec3 side=vec3(-lunar.y,lunar.x,0.);
     vec2 disk=vec2(dot(d,side),dot(d,cross(axis,side)))/.058;
     float r=length(disk);
     if(dot(d,axis)>.47){
       sky+=vec3(.24,.34,.49)*exp(-r*.64);
       if(r<1.04){
         float rock=.60*noise2(disk*3.1)+.26*noise2(disk*9.4)+.14*noise2(disk*26.);
         float z=sqrt(max(0.,1.-r*r));
         float shade=.68+.32*clamp(z-.48*disk.x+.13*disk.y,0.,1.);
         vec3 base=vec3(.86,.913,1.)*shade*(.78+.32*smoothstep(.3,.72,rock));
         sky=mix(sky,base,1.-smoothstep(.975,1.02,r));
       }
     }
   }
   sky=mix(sky,vec3(.089,.146,.245)*(.32+cloud),layer*.82);
   sky=mix(sky,vec3(.058,.093,.162)*(.45+cloud),cover*.75);
 }else{
   sky=mix(vec3(.78,.87,.94),vec3(.086,.36,.68),air);
   sky=mix(sky,vec3(.98,.985,.99),layer);
   sky=mix(sky,vec3(.118,.22,.33)+cloud*.31,cover);
   float sun=max(dot(d,normalize(vec3(.46,-.53,.71))),0.);
   sky+=vec3(1.,.84,.62)*(pow(sun,550.)+pow(sun,12.)*.32)*(1.-cover);
   sky=mix(sky,vec3(.81,.85,.9)-.15*cloud,weather.w*.77);
 }
 if(storm.z>.01){
   float nearBolt=dot(d.xy,storm.xy);
   sky+=vec3(.36,.43,.58)*storm.z*(.21+cloud)*pow(max(nearBolt,0.),3.);
   if(nearBolt>.63 && u>.008 && u<.66){
     float x=dot(d.xy,vec2(-storm.y,storm.x));
     float seed=storm.y*133.53+storm.x*17.;
     float spine=x-bend(u,seed);
     float light=arc(spine,.0025);
     if(u>.08&&u<.37){
       float branch=spine-(.37-u)*(.59+bend(u,seed+7.)*3.);
       light+=arc(branch,.0019)*.58*smoothstep(.08,.27,u);
     }
     if(u>.19&&u<.45){
       float branch=spine+(.45-u)*(.43+bend(u,seed+2.)*3.);
       light+=arc(branch,.0017)*.54*smoothstep(.19,.34,u);
     }
     sky+=vec3(.83,.88,1.)*light*storm.z*(1.-smoothstep(.43,.64,u))*smoothstep(.008,.075,u);
   }
 }
 float mist=storm.w*(1.-smoothstep(0.,.49,u));
 sky=mix(sky,weather.x>.5?vec3(.043,.079,.153):vec3(.57,.71,.82),mist*.88);
 color=vec4(sky,1.);
})"
