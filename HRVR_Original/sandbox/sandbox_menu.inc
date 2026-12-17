// Screen geometry is identical for touch, controller navigation and desktop clicks.
static const char* const sbTabs[]={"Инструменты","Объекты","NPC","Мир и свет","Half-Life 2","Игрок и читы","Погода","HL2 и физика","Каталог HL2"};
static constexpr int sbCatalogTab=8;
static constexpr int sbTabCount=int(sizeof(sbTabs)/sizeof(sbTabs[0]));
static constexpr float sbTabPitch=.652f/sbTabCount;
struct SbLayout {
    float x,y,w,h,tab,step,r,gap;
    SbLayout(int width,int height) {
        h=height*.846f;w=std::min(width*.9f,h*1.83f);x=(width-w)*.5f;y=(height-h)*.5f;
        tab=w*.216f;gap=h*.018f;step=(w-tab-4*gap)/3;r=.198f*h;
    }
    int hit(float mx,float my)const{
        float u=mx-x,v=my-y;
        if(v<0||u<0||u>w||v>h)return -1;
        if(v<.152f*h && u>w-.17f*h)return 99;
        v-=h*.184f;
        if(v<0)return -1;
        if(u<tab&&v<.652f*h)return 20+std::min(sbTabCount-1,int(v/(sbTabPitch*h)));
        u-=tab+gap;
        int col=int(u/(step+gap)),row=int(v/(r+gap));
        if(u>=0&&col<3&&row<3&&u-col*(step+gap)<step&&v-row*(r+gap)<r)return row*3+col;
        return -1;
    }
};
static void sbBegin(App& a,int w,int h){
    glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(a.uiProg);glBindVertexArray(a.uiVao);glUniform2f(a.uScreen,float(w),float(h));
}
static void sbText(App& a,int w,int h,const std::string& str,float x,float y,float size,float maxWidth,int col,int align=0){
    auto& font=a.menu.uiFont();
    if(!font.ok()||str.empty())return;
    float m[]={2.f/w,0,0,0,0,2.f/h,0,0,0,0,-1,0,-1,-1,0,1};
    size*=std::min(1.48f,a.menu.uiFontK());
    float px=std::min(size,size*maxWidth/std::max(1.f,font.width(str,size)));
    font.draw(m,str,x,h-y+px*.30f,px,((col>>16)&255)/255.f,((col>>8)&255)/255.f,(col&255)/255.f,1,align);
}
static void sbRect(App& a,float x,float y,float w,float h,int color,float alpha=1.f){
    uiRect(a,x,y,w,h,((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f,alpha,0);
}
static const char* const sbCells[][9]={
    {"Физган","Ремувер","Сменить вид","Зафиксировать","Повернуть","Отпустить","Ближе","Дальше","Убрать всё"},
    {"Ящик","Бочка","Стул","Конус","Ограждение","Багги","Аэролодка","Джип","Сесть / выйти"},
    {"Разведчик","Горилла","Подрывник","Погрузчик","Гренадёр","Леви","Три робота","Убрать роботов","Бессмертие"},
    {"Дождь","Ночь","Обработка","Bloom","HDR","Отражения","Виньетка","FXAA","Сбросить"},
    {"Пистолет","ПП","Дробовик","Импульсная","Арбалет","Ракетница","Монтировка","Револьвер","Арсенал HR"},
    {"Бессмертие","Беск. патроны","Сменить вид","Аптечка","Патроны","Энергия","Пополнить всё","К точке старта","Перезарядка"},
    {"Дождь","Снег","Гроза и молнии","Ночь","Луна","Звёзды","Туман","Сила осадков","Ясный день"},
    {"Гравипушка","Граната","Электродубинка","Приманка","SLAM","Физган","Ремувер","Перезарядить","Арсенал HR"},
    {"","","","","","","Назад","В начало","Вперёд"}
};
static_assert(sizeof(sbCells)/sizeof(sbCells[0])==sbTabCount);
void Sandbox::toggle(App& a){
    if(!active)return;
    open=!open;releaseControls(a);lockFire=true;rep=0;
    a.mBtnPrev=gMouseBtn.load();
    if(open) a.game.stopSounds();
}
void Sandbox::key(App& a,int k){
    if(k==AKEYCODE_ESCAPE||k==AKEYCODE_BACK){toggle(a);return;}
    if(k==AKEYCODE_Q||k==AKEYCODE_E||k==AKEYCODE_TAB){tab=(tab+(k==AKEYCODE_Q?sbTabCount-1:1))%sbTabCount;cell=0;}
    if(k==AKEYCODE_DPAD_LEFT||k==AKEYCODE_A)cell=(cell+8)%9;
    if(k==AKEYCODE_DPAD_RIGHT||k==AKEYCODE_D)cell=(cell+1)%9;
    if(k==AKEYCODE_DPAD_UP||k==AKEYCODE_W)cell=(cell+6)%9;
    if(k==AKEYCODE_DPAD_DOWN||k==AKEYCODE_S)cell=(cell+3)%9;
    if(k==AKEYCODE_ENTER||k==AKEYCODE_SPACE)action(a,cell);
    if(k>=AKEYCODE_1&&k<AKEYCODE_1+9)action(a,k-AKEYCODE_1);
}
void Sandbox::tap(App& a,float x,float y){
    int i=SbLayout(a.W,a.H).hit(x,y);
    if(i==99||i<0){if(i==99)toggle(a);return;}
    if(i>=20){tab=i-20;cell=0;return;}
    cell=i;action(a,i);
}
void Sandbox::action(App& a,int i){
    if(i<0||i>8)return;
    Game& g=a.game;
    bool stay=false;
    if(tab==sbCatalogTab){
        if(catalog.empty()){message(a,"Для каталога нужен локальный props.bin");return;}
        if(i>=PageSize){
            const int pages=pageCount();
            catalogPage=i==7?0:(catalogPage+(i==6?pages-1:1))%pages;
            return;
        }
        const int row=catalogPage*PageSize+i;
        if(row>=int(catalog.size()))return;
        if(place(a,Catalog+row)<0)stay=true;
    }
    if(tab==0){
        if(i<=1)choose(a,i);
        if(i==2)switchView();
        if(i==3)grab(a,true);
        if(i==4&&held>=0)props[held].yaw+=.785398f;
        if(i==5)grab(a,false);
        if(i==6||i==7)distance=std::clamp(distance+(i==6?-1.f:1.f),2.4f,24.f);
    }
    if(tab==1){
        if(i<8)place(a,Crate+i);
        if(i==8)interact(a);
    }
    if(tab==0&&i==8){
        if(ride>=0)interact(a);
        for(int k=0;k<int(props.size());++k)erase(a,k);
        message(a,"Созданные объекты убраны");
    }
    if(tab==2){
        if(i<7){
            const char* id[]={"bird_saw","gorilla","bird_bomb","stacker","grenadier","levi_fighter"};
            int added=0;
            const float yaw=a.yaw;
            for(int j=0;j<(i==6?3:1);j++){
                if(g.enemies.size()>=96)break;
                SpawnInfo def{};def.chain=id[i==6?j:i];
                // Try nearby lines of sight if a vehicle or a wall occupies the reticle.
                for(float offset:{0.f,.22f,-.22f,.44f,-.44f}){
                    a.yaw=yaw+(i==6?float(j-1)*.52f:0)+offset;
                    if(i==5){
                        // Flyers may hover above a low obstacle, without a floor immediately below.
                        const float angle=std::clamp(a.pitch+.22f,.13f,.64f);
                        const float dir[]={cosf(a.yaw)*cosf(angle),sinf(a.yaw)*cosf(angle),sinf(angle)};
                        auto& col=a.level->col;float hit,n[3];
                        if(col.raycast(a.cam,dir,8.5f,hit)&&hit<8.5f)continue;
                        for(int k=0;k<3;k++)def.pos[k]=a.cam[k]+7.5f*dir[k];
                        if(col.pushSphere(def.pos,1.15f,n))continue;
                    }else if(!point(a,def.pos,7.5f,.82f))continue;
                    bool space=true;
                    for(auto& e:g.enemies)if(!e.gone&&e.hp>0&&fabsf(e.body.pos[2]-def.pos[2])<2.f&&hypotf(e.body.pos[0]-def.pos[0],e.body.pos[1]-def.pos[1])<1.6f){
                        space=false;break;
                    }
                    if(!space)continue;
                    def.yaw=a.yaw+3.14159265f;
                    if(g.addEnemy(def,def.pos,-1,true)){++g.total;++added;}
                    break;
                }
            }
            a.yaw=yaw;message(a,added?"Роботы активированы":"Освободите место для появления");
        }
        if(i==7){g.enemies.clear();g.eshots.clear();g.scanIdx=-1;g.total=g.kills=0;message(a,"Роботы убраны");}
        if(i==8){g.god=!g.god;stay=true;}
    }
    if(tab==3){
        if(i==0)changeWeather(a,storm?2:0);
        if(i==1)changeWeather(a,3);
        if(i==2)post=!post;
        if(i==3)quality.bloom=!quality.bloom;
        if(i==4)hdr=!hdr;
        if(i==5)reflect=!reflect;
        if(i==6)quality.vignetteAmount=quality.vignetteAmount>.01f?0:.62f;
        if(i==7)quality.fxaa=!quality.fxaa;
        if(i==8){changeWeather(a,8);post=hdr=reflect=true;quality=a.menu.flags;}
        stay=true;
    }
    if(tab==6){changeWeather(a,i);stay=true;}
    if(tab==4){
        if(i==8){choose(a,-1);g.selectWeapon(0);}
        else if(models[Pistol+i].local||a.A.has("data/dimobox/pistol.dms"))choose(a,Pistol+i);
        else{message(a,"Подключите pc_arch_dimobox_models.bin");stay=true;}
    }
    if(tab==7){
        if(i<=4)choose(a,Gravity+i);
        else if(i<=6)choose(a,i==5?Phys:Tool);
        else if(i==7)g.reloadAvatarItem();
        else {choose(a,-1);g.selectWeapon(0);}
    }
    if(tab==5){
        if(i==0){g.god=!g.god;stay=true;}
        if(i==1){g.infAmmo=!g.infAmmo;stay=true;}
        if(i==2)switchView();
        if(i>=3&&i<=5){
            const char* key=i==3?"hp_large":i==4?"energy_1_small":"energy_2_small";
            bool placed=false;
            for(auto& p:g.pickups)if(!p.active&&p.info.name==key&&p.info.inst>=0){
                if(!point(a,p.info.m+12,3,.25f))break;
                p.active=true;p.ttl=-1;
                a.level->moveInstance(p.info.inst,p.info.m);a.level->setHidden(p.info.inst,false);
                placed=true;break;
            }
            message(a,placed?"Предмет добавлен":"Нет места или запас исчерпан");
        }
        if(i==6){g.health=g.maxHealth();g.armor=g.maxArmor();g.ep1=g.ep1Max;g.ep2=g.ep2Max;g.refillAvatarAmmo();message(a,"Запасы пополнены");}
        if(i==7&&ride<0){memcpy(a.player.pos,spawn,12);memset(a.player.vel,0,12);a.fly=false;}
        if(i==8)g.reloadAvatarItem();
    }
    LOGI("sandbox action: tab=%d choice=%d enemies=%zu god=%d third=%d rain=%d night=%d",tab,i,g.enemies.size(),g.god,third,rain,night);
    if(open&&!stay)toggle(a);
}
static int sbButton(int w,int h,float x,float y){
    if(y<.052f*h||y>.148f*h)return -1;
    const float u=(x-.322f*h)/(.145f*h);
    if(u<0||u>=4||x>w*.73f)return -1;
    return int(u);
}
void Sandbox::drawMenu(App& a,int w,int h,bool vr){
    if(!active)return;
    const int cyan=0x6aeee4,orange=0xffac55,muted=0x94b6c1,white=0xf0f6f7;
    const float H=float(h);sbBegin(a,w,h);
    if(!open){
        const float x=.322f*H,y=.052f*H;
        for(int i=0;i<3;i++)sbRect(a,x+i*.145f*H,y,.138f*H,.096f*H,i==0?0x0d4f5c:0x10232e,.84f);
        const bool loading=a.game.avatarReloading();
        const auto ammo=loading?std::to_string(a.game.ammo())+" / "+std::to_string(a.game.avatarReserve()):a.game.avatarAmmoText(a.menu.flags.lang==1);
        const float ax=x+.435f*H;
        if(!ammo.empty()){
            sbRect(a,ax,y,.24f*H,.096f*H,0x0b2431,.9f);
            sbRect(a,ax,y+.091f*H,.24f*H*std::clamp(loading?a.game.reloadFrac():a.game.ammoFrac(),0.f,1.f),.005f*H,loading?orange:cyan);
        }
        const char* names[]={"СПАВН",third?"1 ЛИЦО":"3 ЛИЦО",ride>=0?"ВЫЙТИ":held>=0?"СТОП":"ВХОД"};
        if(!ammo.empty()){
            sbText(a,w,h,ammo,ax+.12f*H,.085f*H,.039f*H,.221f*H,a.game.avatarReloading()?orange:white,1);
            std::string label=a.menu.flags.lang==1?"RELOAD":"ПЕРЕЗАРЯДКА";
            if(loading)label+="  "+std::to_string(int(100.f*a.game.reloadFrac()))+"%";
#ifdef HR_PC
            else label="R   "+label;
#endif
            sbText(a,w,h,label,ax+.12f*H,.123f*H,.023f*H,.225f*H,loading?orange:cyan,1);
        }
        for(int i=0;i<3;++i)sbText(a,w,h,names[i],x+(.069f+.145f*i)*H,.1f*H,.027f*H,.121f*H,i?white:cyan,1);
        std::string status=a.time<noticeTo?notice:ride>=0?std::to_string(int(fabsf(speed)*3.6f))+" км/ч":item==Gravity?"Гравипушка    ПКМ   Притянуть    ЛКМ   Бросить":held>=0?"E   Закрепить    /    Колесо   Расстояние":item==Phys?"Физган   /   Удерживайте огонь":item==Tool?"Ремувер   /   Удалить объект":"";
        if(!status.empty())sbText(a,w,h,status,w*.5f,H*.884f,H*.032f,w*.52f,cyan,1);
        return;
    }
    SbLayout L(w,h);
    const float x=L.x,y=L.y,b=L.h,top=y+b*.184f;
    sbRect(a,0,0,w,h,0x00080f,.58f);
    sbRect(a,x,y,L.w,b,0x06161f,.96f);sbRect(a,x,y,L.w,b*.005f,cyan);
    sbRect(a,x,y+.151f*b,L.w,1,0x295160);
    for(int i=0;i<sbTabCount;i++)if(i==tab){
        sbRect(a,x,top+sbTabPitch*b*i,L.tab,(sbTabPitch-.006f)*b,0x133743);
        sbRect(a,x,top+sbTabPitch*b*i,.007f*b,(sbTabPitch-.006f)*b,orange);
    }
    for(int i=0;i<9;i++){
        float l=x+L.tab+L.gap+(i%3)*(L.step+L.gap),t=top+(i/3)*(L.r+L.gap);
        sbRect(a,l,t,L.step,L.r,cell==i?0x1c4855:0x0e2935);
        if(cell==i)sbRect(a,l,t+L.r-.006f*b,L.step,.006f*b,cyan);
    }
    sbRect(a,x+.025f*b,y+.865f*b,L.w-.05f*b,1,0x254652);
    auto label=[&](const std::string& s,float px,float py,float fs,float max,int color,int align=0){sbText(a,w,h,s,px,py,fs*b,max,color,align);};
    std::string title="ПЕСОЧНИЦА";
    if(tab==sbCatalogTab)title=catalog.empty()?"КАТАЛОГ HL2":
        catalog[catalogPage*PageSize].group+"    "+std::to_string(catalogPage+1)+" / "+std::to_string(pageCount());
    label(title,x+.032f*b,y+.08f*b,.066f,L.w*.43f,white);
    label(hr::chapterId(a.levels[a.levelIdx])+"    /    "+std::to_string(activeCount())+" из 64",x+L.w-.19f*b,y+.083f*b,.036f,L.w*.46f,cyan,2);
    label("X",x+L.w-.08f*b,y+.08f*b,.057f,.08f*b,orange,1);
    for(int i=0;i<sbTabCount;i++)label(sbTabs[i],x+.032f*b,top+(.044f+i*sbTabPitch)*b,.039f,L.tab-.052f*b,i==tab?white:muted);
    const bool fx[]={rain,night,post,quality.bloom,hdr,reflect,quality.vignetteAmount>.01f,quality.fxaa};
    const bool skyFx[]={rain&&!storm,snow,storm,night,night&&moon,night&&stars,mist};
    for(int i=0;i<9;i++){
        float l=x+L.tab+L.gap+(i%3)*(L.step+L.gap),t=top+(i/3)*(L.r+L.gap);
        std::string value;
        if(tab==3&&i<8)value=fx[i]?"ВКЛ":"ВЫКЛ";
        if((tab==2&&i==8)||(tab==5&&i==0))value=a.game.god?"ВКЛ":"ВЫКЛ";
        if(tab==5&&i==1)value=a.game.infAmmo?"ВКЛ":"ВЫКЛ";
        if((tab==5||tab==0)&&i==2)value=third?"3-е":"1-е";
        if((tab==4&&i<8)||(tab==7&&i>0&&i<5))value=hl2?"HL2":"МОД ВЫКЛ";
        if(tab==1&&i<8)value=models[Crate+i].local?"SOURCE":"DIMObox";
        if(tab==6&&i<7)value=skyFx[i]?"ВКЛ":"ВЫКЛ";
        if(tab==6&&i==7)value=precipitation==0?"СЛАБО":precipitation==1?"СРЕДНЕ":"СИЛЬНО";
        label("0"+std::to_string(i+1),l+.026f*b,t+.054f*b,.033f,L.step*.25f,cell==i?orange:muted);
        label(value,l+L.step-.022f*b,t+.054f*b,.028f,L.step*.58f,value=="ВЫКЛ"?muted:cyan,2);
        const bool drivingView=vr&&ride>=0&&(tab==0||tab==5)&&i==2;
        std::string name=drivingView?(third?"Вид из кабины":"Вид сзади"):sbCells[tab][i];
        if(tab==sbCatalogTab&&i<PageSize){
            const int row=catalogPage*PageSize+i;
            name=row<int(catalog.size())?catalog[row].title:"—";
        }
        label(name,l+.026f*b,t+.131f*b,.045f,L.step-.045f*b,tab==sbCatalogTab&&i>=PageSize?cyan:white);
    }
    label(tab==sbCatalogTab&&catalog.empty()?"Для каталога нужен локальный импорт props.bin":tab==6?"Выберите осадки и время суток. Луна и звёзды включают ночной режим.":a.time<noticeTo?notice:
        tab==sbCatalogTab?(vr?"Курок   Выбрать     Нижний ряд   Страницы     B   Назад":"1–6   Создать     7 / 9   Страницы     8   В начало     Esc   Закрыть"):
        vr?"Стик   Выбор     X / A   Раздел     Курок   Принять     B   Назад":
        "Q / E    Раздел       1–9    Действие       Esc    Закрыть",x+.035f*b,y+.922f*b,.032f,L.w-.07f*b,muted);
}
