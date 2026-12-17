// Mesh cache for local Source assets and the portable construction kit.
static void sbUpload(Sandbox::Part& out,const float* xyz,int n,const Image* tex){
    glGenVertexArrays(1,&out.vao);glBindVertexArray(out.vao);
    glGenBuffers(1,&out.vbo);glBindBuffer(GL_ARRAY_BUFFER,out.vbo);
    glBufferData(GL_ARRAY_BUFFER,n*32,xyz,GL_STATIC_DRAW);
    for(int k=0;k<3;k++){
        glEnableVertexAttribArray(k);
        glVertexAttribPointer(k,k==2?2:3,GL_FLOAT,GL_FALSE,32,(void*)(uintptr_t)(k*12));
    }
    out.n=n;
    glGenTextures(1,&out.tex);glBindTexture(GL_TEXTURE_2D,out.tex);
    if(tex&&tex->w)glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,tex->w,tex->h,0,GL_RGBA,GL_UNSIGNED_BYTE,tex->rgba.data());
    else {unsigned char pixels[]={75,107,117,255,170,115,55,255,35,43,51,255,65,191,202,255};
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,4,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);}
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glBindVertexArray(0);
}
static void sbBlock(std::vector<float>& data,float x,float y,float z,float w,float l,float h,int material){
    const float p[]={x,y,z},s[]={w*.5f,l*.5f,h*.5f};
    for(int k=0;k<3;k++)for(int sign:{1,-1})for(int idx:{0,1,3,3,2,0}){
        float v[8]={};
        for(int j=0;j<3;j++){
            const int axis=(j+3-k)%3;
            int side=axis==0?sign:axis==1?((idx&1)?sign:-sign):((idx&2)?1:-1);
            v[j]=p[j]+side*s[j];v[j+3]=axis==0?float(sign):0;
        }
        v[6]=(material+.5f)*.25f;v[7]=.5f;data.insert(data.end(),v,v+8);
    }
}
static void sbBuiltIn(int id,std::vector<float>& data){
    if(id==Sandbox::Car||id==Sandbox::Boat){
        sbBlock(data,0,0,.33f,1.64f,3.54f,.34f,0);
        sbBlock(data,0,1.07f,.63f,1.42f,1.2f,.25f,1);
        sbBlock(data,0,-.58f,.8f,.8f,.15f,.84f,2);
        for(int side:{-1,1}){
            sbBlock(data,side*.84f,0,.65f,.14f,3,.12f,1);
            sbBlock(data,side*.57f,1.76f,.48f,.34f,.09f,.17f,3);
            for(int j:{-1,1})sbBlock(data,side*.86f,j*1.14f,.33f,.34f,.68f,.65f,2);
        }
    }else if(id<Sandbox::Crate){
        sbBlock(data,0,.1f,0,.12f,.29f,.103f,0);sbBlock(data,0,0,-.09f,.064f,.09f,.16f,2);
        sbBlock(data,0,.27f,.005f,.068f,.12f,.065f,3);
        for(int i=0;i<3;i++)sbBlock(data,(i-1)*.059f,.28f,.042f-.03f*abs(i-1),.027f,.18f,.035f,1);
    }else{
        float w=id==Sandbox::Block?2.45f:.85f,d=id==Sandbox::Block?.48f:.85f,h=id==Sandbox::Chair?.45f:.85f;
        sbBlock(data,0,0,h*.5f,w,d,h,0);
        if(id==Sandbox::Chair)sbBlock(data,0,-.39f,.68f,.85f,.1f,.75f,1);
        if(id==Sandbox::Cone)sbBlock(data,0,0,.93f,.25f,.25f,.25f,3);
        for(int side:{-1,1})sbBlock(data,w*side*.36f,0,h*.5f,.074f,d+.01f,h+.01f,1);
    }
}
static bool sbReadMesh(std::vector<uint8_t>& b,std::vector<std::vector<float>>& data,std::vector<Image>& images){
    if(b.size()<12||memcmp(b.data(),"DMS1",4))return false;
    size_t off=4;
    auto u=[&](){uint32_t t=0;memcpy(&t,b.data()+off,4);off+=4;return t;};
    const uint32_t count=u();if(!count||count>48)return false;
    for(uint32_t j=0;j<count;j++){
        if(b.size()-off<8)return false;
        uint32_t n=u(),len=u();
        if(n==0||n%3||n>600000||len>8000000||b.size()-off<n*32ull+len)return false;
        auto& v=data.emplace_back(n*8);
        memcpy(v.data(),b.data()+off,n*32);off+=n*32;
        for(float f:v)if(!std::isfinite(f)||fabsf(f)>100000.f)return false;
        auto& img=images.emplace_back();
        if(len&&!decodeDDS(std::vector<uint8_t>(b.begin()+off,b.begin()+off+len),img,512))img={};
        off+=len;
    }
    return b.size()==off;
}
#include "jeep_mesh.inc"
bool Sandbox::loadModel(App& a,int i){
    if(i<0||i==Count||i>=Catalog+int(catalog.size()))return false;
    if(!models[i].parts.empty())return true;
    glActiveTexture(GL_TEXTURE0);
    {
        auto& mesh=models[i];
        std::vector<uint8_t> b;
        std::vector<std::vector<float>> data;std::vector<Image> images;
        const std::string path="data/dimobox/"+(i>=Catalog?"props/"+std::to_string(i-Catalog):std::string(names[i]))+".dms";
        const bool extra=propPack&&propPack->read(path,b);
        mesh.local=(extra||(i<Catalog&&a.A.read(path,b)))&&sbReadMesh(b,data,images);
        if(!mesh.local&&i==Gravity){
            data.clear();images.clear();
            mesh.local=a.A.read("data/dimobox/phys.dms",b)&&sbReadMesh(b,data,images);
        }
        if(!mesh.local){
            if(i>=Catalog)return false;
            data.clear();images.clear();
            if(i==Jeep)sbJeepMesh(data,images);
            else {sbBuiltIn(i,data.emplace_back());images.emplace_back();}
        }
        float lo[3]={1e6f,1e6f,1e6f},hi[3]={-1e6f,-1e6f,-1e6f};
        for(auto& v:data)for(size_t n=0;n<v.size();n+=8){
            if(mesh.local){
                for(int k=0;k<3;k++)v[n+k]*=.0254f;
                // Source vehicles face -Y (the airboat fan and rudders are at +Y).
                // Turn the asset and its normals together, keeping the driving axis +Y.
                if(i<Crate||vehicle(i))for(int k:{0,1,3,4})v[n+k]*=-1;
            }
            for(int k=0;k<3;k++){lo[k]=std::min(lo[k],v[n+k]);hi[k]=std::max(hi[k],v[n+k]);}
        }
        float pivot[]={(lo[0]+hi[0])*.5f,(lo[1]+hi[1])*.5f,lo[2]};
        if(i<Crate){pivot[1]=lo[1]+(hi[1]-lo[1])*.15f;pivot[2]=(lo[2]+hi[2])*.5f;}
        for(int k=0;k<3;k++){mesh.lo[k]=lo[k]-pivot[k];mesh.hi[k]=hi[k]-pivot[k];}
        for(size_t j=0;j<data.size();++j){
            auto& v=data[j];
            for(size_t n=0;n<v.size();n+=8)for(int k=0;k<3;k++)v[n+k]-=pivot[k];
            sbUpload(mesh.parts.emplace_back(),v.data(),int(v.size()/8),&images[j]);
        }
    }
    return !models[i].parts.empty();
}
void Sandbox::initRenderer(App& a){
    // Keep this optional local archive separate from the campaign index.
    propPack=std::make_unique<Archives>();
    std::vector<uint8_t> bytes;
    if(propPack->mountExtra("props.bin") &&
       propPack->read("data/dimobox/props/index.txt",bytes) && bytes.size()<=32768){
        const std::string labels(bytes.begin(),bytes.end());
        size_t start=0;
        while(start<labels.size()&&catalog.size()<CatalogLimit){
            const auto end=labels.find('\n',start),tab=labels.find('\t',start);
            if(end==std::string::npos||tab>=end||tab==start||tab+1>=end||end-start>160)break;
            if(!propPack->has("data/dimobox/props/"+std::to_string(catalog.size())+".dms"))break;
            catalog.push_back({labels.substr(start,tab-start),labels.substr(tab+1,end-tab-1)});
            start=end+1;
        }
    }else propPack.reset();
    int converted=0;
    for(int i=0;i<Count;i++)if(loadModel(a,i)&&models[i].local)converted++;
    LOGI("sandbox: catalog=%d pages=%d extra weapons=%d",int(catalog.size()),pageCount(),
         int(models[Gravity].local)+models[Frag].local+models[Baton].local+models[Bait].local+models[Slam].local);
    std::vector<float> line;sbBlock(line,0,.5f,0,.012f,1,.012f,3);
    sbUpload(beamPart,line.data(),int(line.size()/8),nullptr);
    static const char* vs=R"(#version 300 es
layout(location=0) in vec3 p;layout(location=1) in vec3 normal;layout(location=2) in vec2 uv;
uniform mat4 vp,model;out vec3 N,P;out vec2 tex;
void main(){P=(model*vec4(p,1.)).xyz;N=mat3(model)*normal;tex=uv;gl_Position=vp*vec4(P,1.);})";
    auto fs=std::string(R"(#version 300 es
precision highp float;in vec3 N,P;in vec2 tex;out vec4 color;
uniform vec3 uCam;uniform float uHasN,metal,glow;uniform sampler2D albedo;
)")+HR_LIGHT_GLSL+R"(
void main(){
    vec3 n=normalize(N);gView=normalize(uCam-P);vec3 r=reflect(-gView,n);
    float rim=pow(1.-clamp(dot(n,gView),0.,1.),3.);
    vec3 s=mix(vec3(.045,.047,.05),vec3(.39,.58,.79),smoothstep(-.2,.09,r.z));
    s+=vec3(.75,.86,.98)*pow(max(dot(r,uSunDir),0.),26.);
    gEnv=metal*s*(.105+rim*.45);gSpecK=.045+.095*metal;gSpecP=40.;
    vec3 diffuse=texture(albedo,tex).rgb;
    gEmis=vec3(.02,.59,1.)*glow*(.25+rim);
    color=vec4(hrLight(diffuse,n,P),1.);
})";
    program=compileProgram(vs,fs.c_str());
    if(program)lights.init(program);
    const char* skyVS=R"(#version 300 es
out vec3 ray;uniform mat4 vp;uniform vec3 eye;
void main(){vec2 xy=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2))*2.-1.;
 vec4 world=inverse(vp)*vec4(xy,0.,1.);ray=world.xyz/world.w-eye;gl_Position=vec4(xy,.99999,1.);})";
    const char* skyFS=
#include "sandbox_sky.inc"
    ;
    sky=compileProgram(skyVS,skyFS);glGenVertexArrays(1,&emptyVao);
    LOGI("sandbox: models=%d/%d renderer=%d sky=%d",converted,int(Count),int(program!=0),int(sky!=0));
}
void Sandbox::drawSky(const float* vp,const float* eye,float time){
    if(!active||!sky)return;
    glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glUseProgram(sky);glUniformMatrix4fv(glGetUniformLocation(sky,"vp"),1,GL_FALSE,vp);
    glUniform3fv(glGetUniformLocation(sky,"eye"),1,eye);
    glUniform4f(glGetUniformLocation(sky,"weather"),float(night),storm?1.f:rain?.82f:snow?.67f:0.f,time,float(snow));
    glUniform4f(glGetUniformLocation(sky,"lunar"),cosf(moonYaw),sinf(moonYaw),float(moon),float(stars));
    glUniform4f(glGetUniformLocation(sky,"storm"),cosf(boltYaw),sinf(boltYaw),flash,float(mist));
    glBindVertexArray(emptyVao);glDrawArrays(GL_TRIANGLES,0,3);glBindVertexArray(0);
    glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
}
void Sandbox::drawModel(App& a,int id,const float* m,const float* vp,const float* eye,float glow,const Prop* prop){
    if(!program)return;
    glUseProgram(program);
    glUniformMatrix4fv(glGetUniformLocation(program,"vp"),1,GL_FALSE,vp);
    glUniformMatrix4fv(glGetUniformLocation(program,"model"),1,GL_FALSE,m);
    glUniform3fv(glGetUniformLocation(program,"uCam"),1,eye);
    glUniform1f(glGetUniformLocation(program,"uHasN"),1);
    glUniform1f(glGetUniformLocation(program,"glow"),glow);
    glUniform1f(glGetUniformLocation(program,"metal"),reflect&&(id<Crate||vehicle(id)||id==Drum)?1.f:.05f);
    a.level->applyArea(lights,nullptr);a.level->applyLightsAt(lights,m+12,1.6f);
    glActiveTexture(GL_TEXTURE0);
    auto draw=[](const Part& p){
        glBindTexture(GL_TEXTURE_2D,p.tex);glBindVertexArray(p.vao);glDrawArrays(GL_TRIANGLES,0,p.n);
    };
    if(id==Count){draw(beamPart);return;}
    auto& mesh=models[id];
    if(id!=Jeep||mesh.local||!prop||mesh.parts.size()!=5){
        for(auto& p:mesh.parts)draw(p);
        return;
    }
    draw(mesh.parts[0]);
    for(int i=0;i<4;i++){
        const float pivot[]={(i&1)?.885f:-.885f,i<2?1.34f:-1.34f,.425f};
        const float angle=i<2?prop->steer:0.f;
        const float s=sinf(angle),c=cosf(angle),r=sinf(prop->spin),u=cosf(prop->spin);
        float local[]={c,s,0,0,-s*u,c*u,r,0,s*r,-c*r,u,0,pivot[0],pivot[1],pivot[2],1};
        for(int k=0;k<3;++k)for(int j=0;j<3;++j)local[12+k]-=local[4*j+k]*pivot[j];
        float transform[16];mul(m,local,transform);
        glUniformMatrix4fv(glGetUniformLocation(program,"model"),1,GL_FALSE,transform);
        draw(mesh.parts[i+1]);
    }
}
void Sandbox::render(App& a,const float* vp,const float* eye,const float* fwd,const float* vrGrip){
    if(!active||!program)return;
    glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);
    for(int i=0;i<int(props.size());i++)if(props[i].type>=0){
        auto& p=props[i];float m[16];matrix(p,m);
        drawModel(a,p.type,m,vp,eye,held==i?.55f:p.fixed?.12f:0,&p);
    }
    if(item>=0&&ride<0&&(!a.fly||third)&&(!a.game.vr||vrGrip)&&(!a.game.hasAvatarViewModel()||third||vrGrip)){
        float m[16]={};
        if(vrGrip)memcpy(m,vrGrip,64);
        else if(third)memcpy(m,a.game.avatarHand,64);
        else{
            m[0]=sinf(a.yaw);m[1]=-cosf(a.yaw);
            memcpy(m+4,fwd,12);m[8]=-fwd[2]*cosf(a.yaw);m[9]=-fwd[2]*sinf(a.yaw);m[10]=cosf(a.pitch);m[15]=1;
            for(int k=0;k<3;k++)m[12+k]=eye[k]+m[k]*(.16f+a.game.bob[0])+fwd[k]*(.285f+a.game.bob[1])-m[k+8]*(.128f-a.game.bob[2]);
            glDepthRangef(0.f,.09f);
        }
        drawModel(a,item,m,vp,eye,item==Phys?.27f:0);
        glDepthRangef(0.f,1.f);
        if(beam){
            for(int k=0;k<3;k++){
                m[12+k]+=m[4+k]*models[item].hi[1]*.83f;
                m[4+k]=beamEnd[k]-m[12+k];
            }
            drawModel(a,Count,m,vp,eye,4.f);
        }
    }
    glBindVertexArray(0);
}
