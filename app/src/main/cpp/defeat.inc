// Death is a paused state. The original slot stays intact until a deliberate restart.
static void showDefeat(App& a) {
    if(a.defeat.on)return;
    releaseControls(a);
    a.upgradeOpen=false;a.sb.open=false;
    a.defeat={};
    a.defeat.on=true;
    a.defeat.saved=a.campaignPlaying&&Checkpoint::available(a);
    a.defeat.focus=a.defeat.saved?0:1;
    a.captureSent=0;setMouseCapture(a.app,false);
    LOGI("defeat: chapter=%d saved=%d",Checkpoint::chapter(a),a.defeat.saved);
}
static float defeatWidth(float w,float h){return std::min(w*.86f,h*.79f);}
static void defeatTap(App& a,float x,float y,float w,float h){
    if(fabsf(x-w*.5f)>defeatWidth(w,h)*.5f)return;
    float index=(y/h-.421f)/.103f;
    if(index>=0&&index<4&&index-floorf(index)<.9f)a.defeat.select(int(index));
}
static void drawDefeat(App& a,int w,int h) {
    auto& d=a.defeat;
    bool en=a.menu.flags.lang==1;
    glViewport(0,0,w,h);glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);
    glClearColor(.055f,.006f,.012f,1);glClear(GL_COLOR_BUFFER_BIT);
    a.deathArt.death(a.A,w,h,d.age,a.game.deathLayers());
    if(d.age<.25f)return;
    sbBegin(a,w,h);
    const float b=defeatWidth(w,h),x=(w-b)*.5f;
    const char* ru[]={"Загрузить контрольную точку","Перезапустить уровень","Настройки","Выйти в меню"};
    const char* eng[]={"Load checkpoint","Restart level","Settings","Exit to menu"};
    const int accent=0xff8058;
    sbRect(a,x,.386f*h,b,.002f*h,0xdc5432,.82f);
    sbRect(a,x,.386f*h,b*.16f,.005f*h,accent);
    for(int i=0;i<4;i++){
        float y=h*(.421f+i*.103f);bool selected=d.focus==i;
        sbRect(a,x,y,b,h*.092f,selected?0x912817:0x100b13,.87f);
        sbRect(a,x,y,h*.006f,h*.092f,selected?0xffb779:0x833126);
        sbRect(a,x,y+.09f*h,b,.002f*h,selected?0xe5643b:0x642e30);
        if(selected)sbRect(a,x+b-.042f*h,y+.04f*h,.012f*h,.012f*h,0xffcf99);
    }
    sbText(a,w,h,en?"SIGNAL LOST":"СИГНАЛ ПОТЕРЯН",x,.236f*h,h*.027f,b,accent);
    sbText(a,w,h,en?"YOU DIED":"ВЫ ПОГИБЛИ",x,.329f*h,h*.079f,b,0xffe6d7);
    for(int i=0;i<4;i++){
        bool disabled=!i&&!d.saved;
        float y=h*(.467f+i*.103f); int c=disabled?0x968887:d.focus==i?0xfff0db:0xe9d7cf;
        sbText(a,w,h,"0"+std::to_string(i+1),x+.028f*h,y,.027f*h,.06f*h,disabled?0x856970:accent);
        sbText(a,w,h,en?eng[i]:ru[i],x+.095f*h,y,h*.038f,b-.152f*h,c);
    }
    if(!d.saved)sbText(a,w,h,en?"No checkpoint on this level":"На уровне пока нет сохранения",w*.5f,.876f*h,h*.025f,b,0xc79592,1);
    glBindVertexArray(0);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);
}
