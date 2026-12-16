// Screen-space controls for phones, tablets and monitors. VR retains the tracked machine plate.
// Navigation hits use negative IDs and never index a Page. Everything else uses the live item index.
namespace {
constexpr int previewHit=-2;
constexpr int restartHit=-3;
int pageHit(int p) { return -100-p; }
int menuGroup(int p) {
    switch(p) {
        case 2: case 6: case 11: case 15: case 16: case 17: case 18: return 0;
        case 4: case 7: case 8: case 9: case 13: return 1;
        case 10: case 12: case 19: case 20: case 21: return 2;
        default: return -1;
    }
}
struct MenuVertex { float x,y,r,g,b,a; };
struct MenuLabel { std::string text; float x,y,h,r,g,b,a; int align; };
}

void Menu::switchOverlay(int target) {
    if(target==page || target<0 || target>=(int)pages.size()) return;
    if(target==0 && screenPanel && machineOk){activate(0);return;}
    finishSlider(); page=target; pageAge=0; hot=-1; hotT=0;
    hits.clear(); lhits.clear(); rayHot=false;
    LOGI("menu: section %d",page);
}

void Menu::selectOverlay(int idx) {
    if(binding>=0) { captureKey(AKEYCODE_ESCAPE,true); return; }
    if(idx==restartHit) { int i=savedLevel(); if(i>=0){activate(100+i);pending.fromCheckpoint=true;} return; }
    if(idx<=-100) { sfx(sClick,.65f); switchOverlay(-100-idx); return; }
    if(idx>=0 && idx<(int)pages[page].items.size() && pages[page].items[idx].enabled)
        activate(pages[page].items[idx].id);
}

void Menu::overlayKey(int k) {
    if(k==4) {
        if(binding>=0) { captureKey(AKEYCODE_ESCAPE,true);return; }
        if(page==0) { if(pages[0].items[0].enabled) activate(1);return; }
        selectOverlay(pageHit(page>=16 && page<=18 ? 15 : 0));
        return;
    }
    const auto& items=pages[page].items;
    bool focused=hotT>0 && hot!=-1;
    if(k==3) { if(focused) selectOverlay(hot); return; }
    if((k==5 || k==6) && focused && hot>=0 && hot<(int)items.size()) {
        auto& it=items[hot];
        if(it.kind==1) {
            float lo,hi,st;
            if(optRange(it.id,lo,hi,st)) optSet(it.id,it.val+(k==6?1.f:-1.f)*st/(hi-lo));
            return;
        }
        if(it.kind==2 || it.kind==3) { activate(it.id);return; }
    }
    int n=(int)hits.size();
    if(!n) return;
    const int dir=(k==1 || k==5) ? -1 : 1;
    int pos=dir<0 ? 0 : -1;
    if(focused) for(int i=0;i<n;++i) if(hits[i].idx==hot) {pos=i; break;}
    for(int count=0; count<n; ++count) {
        pos=(pos+n+dir)%n;
        if(hits[pos].idx==previewHit) continue;
        hot=hits[pos].idx; hotT=1e6f; sfx(sHover,4.f);
        return;
    }
}

bool Menu::drawOverlay(int W,int H) {
    if (W<=0 || H<=0 || !font.ok()) return false;
    if (!panelProgram) {
        panelProgram=compileProgram(
            "#version 300 es\nlayout(location=0) in vec2 pos; layout(location=1) in vec4 rgba; out vec4 tint;"
            "void main(){gl_Position=vec4(pos,0.,1.); tint=rgba;}",
            "#version 300 es\nprecision mediump float; in vec4 tint; out vec4 color; void main(){color=tint;}");
        GLint ok=0;
        if(panelProgram) glGetProgramiv(panelProgram,GL_LINK_STATUS,&ok);
        if(!ok) { panelFailed=true; screenPanel=false; return false; }
        glGenVertexArrays(1,&panelVAO); glGenBuffers(1,&panelVBO);
        glBindVertexArray(panelVAO); glBindBuffer(GL_ARRAY_BUFFER,panelVBO);
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
        glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(MenuVertex),nullptr);
        glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(MenuVertex),(void*)(2*sizeof(float)));
        glBindVertexArray(0);
    }
    if (previewPointer>=0) return true;
    const float h=H, w=W;
    const float alpha=winAlpha*std::min(1.f,.67f+pageAge*3.2f);
    const bool en=flags.lang!=0;
    const int group=menuGroup(page);
    const Page& pg=pages[page];
    const int count=(int)pg.items.size();
    constexpr unsigned ink=0x041118, navy=0x143746, white=0xd6f4ff, ice=0x8ce1ff, muted=0x94b8c5, orange=0xffb76b;
    std::vector<MenuVertex> v; v.reserve(640);
    std::vector<MenuLabel> labels; labels.reserve(48);
    auto vertex=[&](float x,float y,unsigned color,float opacity){
        v.push_back({2*x/w-1,1-2*y/h,((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,opacity*alpha});
    };
    auto quad=[&](float x,float y,float width,float height,unsigned color,float opacity=1.f,float end=-1.f,float slant=0.f){
        if(width<=0 || height<=0) return;
        if(end<0) end=opacity;
        vertex(x+slant,y,color,opacity);vertex(x,y+height,color,opacity);vertex(x+width+slant,y,color,end);
        vertex(x+width+slant,y,color,end);vertex(x,y+height,color,opacity);vertex(x+width,y+height,color,end);
    };
    auto text=[&](const std::string& str,float x,float mid,float size,unsigned color,int align,float maxW,float opacity=1.f){
        float line=size*fontK;
        line*=std::min(1.f,maxW/std::max(.01f,font.width(str,line)));
        labels.push_back({str,x,h-mid+line*.49f,line,((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,opacity*alpha,align});
    };
    auto target=[&](float x,float y,float width,float height,int idx,float left=0,float extent=0){
        hits.push_back({x,y,x+width,y+height,idx,left,extent});
    };
    auto focused=[&](int idx){return idx==hot && hotT>0;};
    auto stripes=[&](float x,float y,float size,unsigned color){
        for(int i=0;i<3;i++) quad(x+.31f*size*i,y-.5f*size,.19f*size,size,color,1-i*.22f,-1,.29f*size);
    };
    const float px=std::max(1.f,h*.0016f);
    const float margin=std::max(w*.045f,h*.052f);
    const float maxPanel=std::min(w-2*margin,h*1.76f);
    const float x0=(w-maxPanel)/2, x1=w-x0;

    if(page==0) {
        const float x=std::max(margin,(w-1.98f*h)*.5f);
        const float width=std::min(.55f*h,w*.422f);
        quad(0,0,x+width,h,0x030b11,.97f,.81f);
        quad(x+width,0,std::min(w-x-width,.46f*h),h,0x030b11,.81f,0);
        quad(0,0,px*3,h,ice,.7f);
        stripes(x,.096f*h,.023f*h,ice);
        text("D I M O B O X",x+.044f*h,.096f*h,.025f*h,muted,0,width*.65f);
        text("BETA  41",x+width,.096f*h,.025f*h,ice,2,width*.31f);
        text("HARD RESET",x,.192f*h,.122f*h,white,0,width);
        text("R E D U X",x+.003f*h,.271f*h,.046f*h,orange,0,width*.5f);
        quad(x+.188f*h,h*.271f,width-.188f*h,px,orange,.93f,.04f);
        int n=0;
        const bool resume=pg.items[0].enabled;
        const int restart=resume?-1:savedLevel();
        const float pitch=h*(resume || restart>=0?.071f:.081f);
        auto action=[&](int i,const std::string& label,bool main=false){
            float top=h*.347f+pitch*n++, y=top+pitch*.45f;
            bool high=focused(i);
            if(main) {
                quad(x,top,width,pitch*.90f,high?0xffca70:orange);
                stripes(x+width-.061f*h,y,.027f*h,ink);
            } else {
                if(high) { quad(x,top,width,pitch*.90f,ice,.19f,.01f); quad(x,top,.005f*h,pitch*.90f,ice); }
                quad(x,top+pitch*.94f,width,px,muted,.32f,.06f);
                text(">",x+width-.023f*h,y,.034f*h,high?white:ice,2,.05f*h);
            }
            text(label,x+.026f*h,y,h*(main?.044f:.037f),main?ink:high?ice:white,0,width-.11f*h);
            target(x,top,width,pitch,i);
        };
        if(resume) action(0,pg.items[0].text,true);
        if(restart>=0) action(restartHit,T("Продолжить  /  ","Continue  /  ")+pages[1].items[restart].text,true);
        action(1,(resume || restart>=0) ? T("Выбор уровня","Select level") : T("Играть","Play"),!resume && restart<0);
        action(3,T("Настройки","Settings"));
        action(pageHit(4),T("Графика","Graphics"));
        action(2,pg.items[2].text);
        action(4,pg.items[4].text);
        action(5,pg.items[5].text);
        action(6,pg.items[6].text);
        text((campaign.chapter<0?pg.sub:pg.sub+"     /     "+std::to_string(campaign.xp)+" XP"),x,h*.953f,.026f*h,muted,0,width);
    } else {
        const int parent=page>=16 && page<=18 ? 15 : 0;
        const float titleY=.095f*h;
        const float rail=maxPanel*.236f, gap=maxPanel*.018f;
        const float left=group<0?x0:x0+rail+gap;
        const float body=x1-left;
        const float top=.184f*h, bottom=.929f*h;
        quad(0,0,w,h,ink,.52f,.37f);
        quad(x0-px*2,titleY-.044f*h,rail,.088f*h,focused(pageHit(parent))?0x20515a:ink,.94f);
        text(T("<   Назад","<   Back"),x0+.025f*h,titleY,.039f*h,ice,0,rail-.042f*h);
        quad(x0,.154f*h,maxPanel,px,0x88cede,.55f,.08f);
        auto back=[&](){target(x0,titleY-.05f*h,rail,.1f*h,pageHit(parent));};
        if(group>=0) {
            const int dest[]={2,4,12};
            const char* tabs[3][2]={{"Игра","Game"},{"Графика","Graphics"},{"Эффекты","Effects"}};
            const float tabsW=body*.74f;
            for(int i=0;i<3;i++) {
                float a=left+tabsW*i/3, b=tabsW/3;
                bool sel=group==i;
                quad(a,titleY-.044f*h,b-px,.088f*h,sel?navy:ink,sel?.96f:.75f);
                if(sel) quad(a,titleY+.042f*h,b-px,px*2,orange);
                text(tabs[i][en],a+b*.5f,titleY,.039f*h,sel?orange:focused(pageHit(dest[i]))?ice:white,1,b*.87f);
            }
            if(group>0) {
                quad(left+tabsW+gap*.5f,titleY-.044f*h,body-tabsW-gap*.5f,.088f*h,ink,.90f);
                text(T("Предпросмотр","Hold to preview"),x1-(body-tabsW-gap*.5f)*.5f,titleY,.03f*h,ice,1,body-tabsW-gap);
                target(left+tabsW+gap*.5f,titleY-.05f*h,body-tabsW-gap*.5f,.1f*h,previewHit);
            }
            const int nav[][7]={{2,11,15,16,17,18,6},{4,8,7,13,9,-1,-1},{12,19,20,21,10,-1,-1}};
            const char* titles[3][7][2]={
                {{"Общие","General"},{"Камера","Camera"},{"Управление","Controls"},{"Движение","Movement"},{"Действия","Actions"},{"Памятка","Shortcuts"},{"Cardboard","Cardboard"}},
                {{"Основные","General"},{"Профили","Presets"},{"Тени и отражения","Shadows"},{"Экран и текстуры","Display"},{"Изображение","Image"}},
                {{"Обработка","Processing"},{"Освещение","Lighting"},{"Цветокоррекция","Color grading"},{"Оптика","Lens"},{"Дождь и лужи","Rain and puddles"}}
            };
            quad(x0,top,rail,bottom-top,ink,.9f,.83f);
            for(int j=0;j<7 && nav[group][j]>=0;j++) {
                int id=nav[group][j];
                float y=top+.016f*h+j*.099f*h;
                if(id==page || focused(pageHit(id))) {
                    quad(x0,y,rail,.092f*h,ice,id==page?.20f:.08f,.025f);
                    quad(x0,y,px*2.7f,.092f*h,id==page?ice:muted);
                }
                text(titles[group][j][en],x0+rail*.09f,y+.046f*h,.034f*h,id==page?ice:white,0,rail*.86f);
            }
            // Links in the original in-world menu are all available as tabs on a flat display.
            std::vector<int> rows;
            for(int i=0;i<count-1;i++){
                const auto& it=pg.items[i];
                if(it.kind==0 && it.id>=0 && page!=8 && it.id!=54 && it.id!=89) continue;
                rows.push_back(i);
            }
            quad(left,top,body,bottom-top,ink,.91f,.80f);
            const float pad=body*.04f;
            const float start=top+.102f*h;
            const float row=std::min(.109f*h,(bottom-start-.016f*h)/std::max(1,(int)rows.size()));
            text(pg.title,left+pad,top+.052f*h,.045f*h,white,0,body*.66f);
            stripes(x1-pad-.023f*h,top+.052f*h,.022f*h,ice);
            quad(left+pad,start,body-2*pad,px,ice,.55f,.1f);
            for(size_t j=0;j<rows.size();++j) {
                int idx=rows[j];const Item& it=pg.items[idx];
                const float y=start+row*j, mid=y+row*.5f;
                const bool active=focused(idx) || (slider.pointer>=0 && slider.option==it.id);
                if(active && it.enabled) {
                    quad(left,y,body,row,ice,.14f,.02f);
                    quad(left,y,px*2,row,ice);
                }
                quad(left+pad,y+row,body-2*pad,px,muted,.21f,.09f);
                const float fh=std::min(.038f*h,row*.52f);
                const bool sleep=page>=19 && it.id!=lookSwitch && !flags.look.enabled;
                float labelSpace=it.kind==1?.40f:it.kind==3 || it.kind==4?.52f:.78f;
                text(it.text,left+pad,mid,fh,(!it.enabled || sleep)?muted:active?ice:white,0,body*labelSpace);
                float right=x1-pad;
                float trackX=0, trackWidth=0;
                if(it.kind==1) {
                    trackX=left+body*.47f; trackWidth=body*.335f;
                    const float thumb=trackX+trackWidth*it.val;
                    quad(trackX,mid-.003f*h,trackWidth,.006f*h,0x35505d);
                    quad(trackX,mid-.003f*h,thumb-trackX,.006f*h,sleep?muted:ice);
                    quad(thumb-.0045f*h,mid-.015f*h,.009f*h,.03f*h,active?orange:white);
                    text(it.vtext,right,mid,fh,active?orange:ice,2,body*.132f);
                } else if(it.kind==2) {
                    const bool checked=it.val>.5f;
                    float sw=.074f*h, sh=.034f*h;
                    quad(right-sw,mid-sh*.5f,sw,sh,checked?0x14625f:0x344653);
                    quad(right-(checked?.030f:.070f)*h,mid-.013f*h,.026f*h,.026f*h,checked?ice:muted);
                    text(checked?T("Вкл","On"):T("Выкл","Off"),right-sw-.018f*h,mid,fh*.84f,checked?ice:muted,2,body*.21f);
                } else if(it.kind>=3) {
                    text(it.vtext+(it.kind==3?"   >":""),right,mid,fh,binding>=0 && it.id==90+binding ? orange : ice,2,body*.36f);
                } else if(it.enabled) text(page==8 && it.id!=53?T("Применить","Apply"):">",right,mid,fh*.8f,orange,2,body*.23f);
                if(it.enabled) target(left,y,body,row,idx,trackX,trackWidth);
            }
            for(int id:nav[group]) if(id>=0 && id!=page) {
                int j=0; while(nav[group][j]!=id) ++j;
                target(x0,top+.012f*h+j*.099f*h,rail,.099f*h,pageHit(id));
            }
            for(int i=0;i<3;i++) if(group!=i) target(left+tabsW*i/3,titleY-.05f*h,tabsW/3,.1f*h,pageHit(dest[i]));
            std::string note;
            if(group==2 && !flags.look.enabled) note=T("Дополнительная обработка выключена","Extra processing is off");
            else if(page==10 && (flags.lowCostWet || !flags.reflection || !flags.wetness || !flags.reflectGain))
                note=T("Для SSR нужны лужи, отражения и полное качество луж","SSR requires wet surfaces, reflections and full puddle quality");
            else if(page==8) note=T("Выбор профиля заменит ручные настройки графики","Selecting a preset replaces custom graphics settings");
            else if(page==10) note=T("Дополнительные лужи появляются на открытых участках под дождём","Extra puddles appear outdoors in rainy levels");
            else if(group>0) note=T("Удерживайте «Предпросмотр», чтобы скрыть меню","Hold the preview button to hide the menu");
            else note=T("Параметры сохраняются автоматически","Changes are saved automatically");
            text(note,left,.963f*h,.026f*h,muted,0,body);
        } else {
            text(pg.title,x0+rail+gap,titleY,.05f*h,white,0,maxPanel-rail-gap);
            if(page==1 && maxPanel>1.3f*h){
                // Keep campaign ordering independent of the installed archive set.
                std::vector<int> groups[3];
                for(int i=0;i<count-1;i++){
                    auto name=hr::chapterId(levels[i]);
                    int category=hr::chapterIndex(name)<hr::chapterCount?0:
                        (name.find("_surv")!=std::string::npos?1:2);
                    groups[category].push_back(i);
                }
                const float wd=(maxPanel-2*gap)/3.f;
                const float title=.072f*h;
                const float height=std::min(.107f*h,(bottom-top-title)/std::max(1,int((groups[0].size()+1)/2)));
                auto heading=[&](float x,float y,float width,std::string name){
                    quad(x,y,width,title-px*2,navy,.88f,.58f);
                    quad(x,y+title-3*px,width,px,ice,.87f,.1f);
                    text(name,x+.023f*h,y+title*.45f,.031f*h,ice,0,width-.05f*h);
                };
                auto option=[&](int i,float x,float y,float size){
                    bool sel=focused(i);
                    float bh=size-.007f*h;
                    quad(x,y,wd,bh,sel?0x18546c:ink,sel?.9f:.84f);
                    quad(x,y,wd,px,ice,sel?.88f:.28f);
                    quad(x,y+bh-px,wd,px,ice,sel?.88f:.28f);
                    for(float a:{x,x+wd-px})quad(a,y,px,bh,ice,sel?.88f:.3f);
                    int chapter=hr::chapterIndex(hr::chapterId(levels[i]));
                    float start=.021f*h;
                    if(chapter<hr::chapterCount){
                        char num[8];snprintf(num,sizeof num,"%02d",chapter+1);
                        text(num,x+start,y+bh*.5f,.027f*h,(campaign.completed&(1u<<chapter))?orange:ice,0,.056f*h);
                        start+=.058f*h;
                    }
                    // This layout already names each mode in the column header.
                    const auto& caption=pg.items[i].text;
                    auto sep=chapter<hr::chapterCount ? std::string::npos : caption.find_first_of(":/");
                    auto first=sep==std::string::npos ? 0 : caption.find_first_not_of(' ',sep+1);
                    text(first && first!=std::string::npos ? caption.substr(first) : caption,
                         x+start,y+bh*.5f,std::min(.036f*h,bh*.57f),sel?0xffffff:white,0,wd-start-.018f*h);
                    target(x,y,wd,size,i);
                };
                heading(x0,top,2*wd+gap,T("КАМПАНИЯ","CAMPAIGN"));
                const int per=std::max(1,int((groups[0].size()+1)/2));
                for(int j=0;j<int(groups[0].size());++j)
                    option(groups[0][j],x0+(j/per)*(wd+gap),top+title+(j%per)*height,height);
                float sy=top,xx=x0+2*(wd+gap);
                const int headers=!groups[1].empty()+int(!groups[2].empty());
                const float pitch=std::min(height,(bottom-top-title*headers-.016f*h)/std::max(1,int(groups[1].size()+groups[2].size())));
                for(int j:{1,2})if(!groups[j].empty()){
                    heading(xx,sy,wd,j==1?T("ВЫЖИВАНИЕ","SURVIVAL"):T("ПЕСОЧНИЦА","SANDBOX"));sy+=title;
                    for(int i:groups[j]){option(i,xx,sy,pitch);sy+=pitch;}
                    sy+=.016f*h;
                }
            }else{
            int cols=page==1 ? (count>19?3:2) : 1;
            const float wd=(maxPanel-gap*(cols-1))/cols;
            const int nr=std::max(1,(count-1+cols-1)/cols);
            const float row=std::min(.122f*h,(bottom-top)/nr);
            for(int i=0;i<count-1;++i){
                const Item& it=pg.items[i];
                const float x=x0+(wd+gap)*(i/nr), y=top+row*(i%nr);
                const float fh=std::min(.038f*h,row*.52f);
                bool high=focused(i);
                quad(x,y,wd,row-px*2,high?0x164653:ink,high?.97f:.90f);
                if(high) quad(x,y,px*3,row-px*2,orange);
                if(page==1) {
                    int chapter=hr::chapterIndex(hr::chapterId(levels[i]));
                    if(chapter<hr::chapterCount && (campaign.completed & (1u<<chapter)))
                        quad(x+wd-.029f*h,y+row*.43f,.011f*h,.011f*h,ice);
                    char num[12];snprintf(num,sizeof num,"%02d",i+1);
                    text(num,x+.018f*h,y+row*.5f,fh*.84f,ice,0,.065f*h);
                }
                const float pad=page==1?.083f*h:.032f*h;
                text(it.text,x+pad,y+row*.5f,fh,it.enabled?white:muted,0,wd-pad-(it.kind==2?.18f*h:.048f*h));
                if(it.kind==2) text(it.val>.5f?T("Вкл","On"):T("Выкл","Off"),x+wd-.032f*h,y+row*.5f,fh,it.val>.5f?ice:muted,2,.158f*h);
                if(it.enabled) target(x,y,wd,row,i);
            }
            }
        }
        back();
    }
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(panelProgram);
    glBindVertexArray(panelVAO); glBindBuffer(GL_ARRAY_BUFFER,panelVBO);
    glBufferData(GL_ARRAY_BUFFER,v.size()*sizeof(MenuVertex),v.data(),GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES,0,(GLsizei)v.size());
    glBindVertexArray(0);
    const float M[16]={2/w,0,0,0,0,2/h,0,0,0,0,1,0,-1,-1,0,1};
    if(hud&&page>0){
        glBlendFunc(GL_SRC_ALPHA,GL_ONE);
        hud->panelSprite(M,"menu_window_2x3",w*.5f,h*.504f,.987f*h,.56f,.83f,1.f,.31f*alpha,maxPanel*1.065f);
        hud->panelSprite(M,"menu_window_2x3_blenda",w*.5f,h*.504f,.987f*h,.54f,.85f,1.f,(.10f+.03f*sinf(time*3))*alpha,maxPanel*1.065f);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    }
    for(auto& l:labels) font.draw(M,l.text,l.x,l.y,l.h,l.r,l.g,l.b,l.a,l.align);
    glEnable(GL_DEPTH_TEST);
    return true;
}
