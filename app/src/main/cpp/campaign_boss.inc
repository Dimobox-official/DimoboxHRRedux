// Static helpers of Checkpoint. Install before World::start, after loading
// spawn definitions. All progression state lives in normal saved entities.
#define HR_CAMPAIGN_BOSS 1
static inline std::vector<int> lookTargets;
static inline int bossEntity=-1,bossDefinition=-1;
static inline float nextLook=0;

static void bindBoss(App& a){
    auto& w=a.world;auto& g=a.game;
    lookTargets.clear();bossEntity=bossDefinition=-1;nextLook=0;
    // Keep at most one map-specific skeleton. startLevel has released the
    // previous actors and their clip pointers before we reach this point.
    if(!g.defs.empty()&&!g.models.empty()&&g.defs.back().model==int(g.models.size())-1&&
       (std::strcmp(g.defs.back().name,"boss_atlas")==0||std::strcmp(g.defs.back().name,"boss_building_robot")==0||
        std::strcmp(g.defs.back().name,"mid1_police_gunship")==0)){
        g.models.back()->destroy();g.models.pop_back();g.defs.pop_back();
    }
    const int ch=chapter(a);
    if(ch<0)return;
    const std::string map=hr::chapterIds[ch];
    if(map=="mid1"&&!a.menu.flags.noEnemies&&g.defs.size()>13){
        // Use the native police model with the port's flyer controller.
        // Only a missing DLC rig falls back to the existing Levi.
        std::unique_ptr<SkinnedModel> m(new SkinnedModel());
        if(m->load(a.A,"data/dlc1_characters/police_gunship/police_gunship")&&m->clip(a.A,"fly_idle_1")){
            auto d=g.defs[13];
            d.name="mid1_police_gunship";d.model=int(g.models.size());d.hp=285.f;
            d.height=3.25f;d.radius=4.1f;d.run=d.idle="fly_idle_1";d.hit="hit_long1";
            d.death1="hit_long1";d.death2="hit_long2";
            LOGI("campaign gunship: original model bones=%zu",m->sk.names.size());
            g.models.push_back(std::move(m));g.defs.push_back(d);
        }else{
            LOGI("campaign gunship: using Levi fallback, %s",m->error.c_str());
            m->destroy();
        }
        return;
    }
    const bool atlas=map=="level11";
    if(!atlas&&map!="mid3")return;
    int body=w.named(atlas?"boss_atlas_000":"spawnpoint_boss");
    int exit=w.named("script_level_completed_000");
    if(body<0||exit<0||w.ents[exit].extra!="level_completed")return;
    auto& sp=w.ents[body];
    for(int i=0;i<int(w.ents.size());i++){
        auto& e=w.ents[i];
        if(e.ext!="script_lookat_activation_point"||!e.ev.count("OnAppear"))continue;
        for(auto& action:e.ev["OnAppear"]){
            if(w.find(i,action.obj)!=body)continue;
            if(atlas&&action.func.find("ActivateBoss_Atlas")!=std::string::npos)action.func="Activate()";
            lookTargets.push_back(i);break;
        }
    }
    if(lookTargets.empty()||a.menu.flags.noEnemies)return;
    std::unique_ptr<SkinnedModel> model(new SkinnedModel());
    const char* base=atlas?"data/characters/boss/atlas/atlas":"data/characters/boss/building_robot/building_robot";
    const char* idle=atlas?"idle":"climbing_01_still";
    if(!model->load(a.A,base)||!model->clip(a.A,idle)){
        LOGI("campaign boss: missing %s model or idle %s",base,model->error.c_str());
        model->destroy();return;
    }
    // Own boss actor and native animation set. Standard combat AI and HP
    // replace the original per-bone damage and multi-stage tactical scripts.
    const int idx=int(g.models.size());
    EnemyDef def=atlas?
        EnemyDef{"boss_atlas",idx,9000,.55f,6.f,24.f,.65f,3.8f,20.f,"idle","walk","kick","death_2","death1_start","hit1",false}:
        EnemyDef{"boss_building_robot",idx,12000,0.f,0.f,0.f,1.f,5.f,11.f,idle,idle,"taunt_01","last_death","last_death","taunt_01",false};
    def.fire=atlas?"fire_r_attack1":"fire_01_center";def.aim=idle;def.shot=5;def.sfx=2;
    def.fireCd=3.4f;def.fireDist=85.f;def.shotDmg=12.f;def.burst=3;def.xp=500;def.drops=0;
    bossEntity=body;bossDefinition=int(g.defs.size());
    g.models.push_back(std::move(model));g.defs.push_back(def);
    sp.kind=Ent::Spawn;sp.active=false;sp.actor=false;sp.lifetime=1;
    // endfightbossatlas/finalrechargbossatlas and fightbossbuildingrobot
    // activate the named completion script only after the actual fight.
    if(w.named("level")>=0)sp.ev["OnChildrenDeath"].push_back({"level","FireEvent(\"OnBossKilled\")",-1});
    sp.ev["OnChildrenDeath"].push_back({w.ents[exit].name,"Activate()",3.f});
    auto spawn=w.spawnCall;
    w.spawnCall=[&a,spawn,body,defId=bossDefinition](int id){
        if(id!=body)return spawn?spawn(id):0;
        auto& game=a.game;const auto& d=game.defs[defId];
        const auto& marker=a.world.ents[id];
        Enemy e{};e.def=defId;e.model=d.model;e.hp=d.hp;
        e.spawnEnt=id;e.body.speedMul=d.speed;e.state=1;e.shotT=2.5f;
        std::memcpy(e.body.pos,marker.m+12,12);
        e.yaw=std::atan2(a.player.pos[1]-e.body.pos[1],a.player.pos[0]-e.body.pos[0]);
        game.setAnim(e,std::strcmp(d.name,"boss_atlas")==0?"atlas_to_idle":"climbing_01",false);
        game.enemies.push_back(std::move(e));game.total++;
        LOGI("campaign boss: activated %s #%d",d.name,id);
        return 1;
    };
    LOGI("campaign boss: bound %s #%d bones=%zu",def.name,body,g.models.back()->sk.names.size());
}

static void observeBoss(App& a){
    auto& w=a.world;
    if(lookTargets.empty()||w.time<nextLook||!a.level||chapter(a)<0)return;
    nextLook=w.time+.10f;
    const float dir[3]={std::cos(a.pitch)*std::cos(a.yaw),std::cos(a.pitch)*std::sin(a.yaw),std::sin(a.pitch)};
    for(int id:lookTargets){
        if(id<0||id>=int(w.ents.size()))continue;
        auto& e=w.ents[id];
        if(e.destroyed||e.storyDone||!e.active)continue;
        float offset[3],length=0,dot=0;
        for(int j=0;j<3;j++){
            offset[j]=e.m[12+j]-a.cam[j];
            length+=offset[j]*offset[j];dot+=dir[j]*offset[j];
        }
        if(length<4||length>10000||dot<std::sqrt(length)*.8660254f)continue;
        float d=std::sqrt(length),t;
        for(float& v:offset)v/=d;
        if(a.level->col.rayStatic(a.cam,offset,d-.5f,t))continue;
        e.storyDone=true;
        w.fire(id,"OnAppear");
    }
}

#ifdef HR_PC
static void testBoss(const App& a){
    if(!getenv("HR_SMOKE")||bossEntity<0||lookTargets.empty())return;
    // Replay a minimal copy of the real event sources with their real names,
    // paths and delays. Keep the live map, game objects and save slots intact.
    World fixture;
    auto copy=[&](int from){
        Ent e=a.world.ents[from];
        e.parent=-1;e.kids.clear();e.inst=e.box=e.phys=-1;
        return fixture.add(e);
    };
    int originalExit=a.world.named("script_level_completed_000");
    if(originalExit<0)return;
    const int boss=copy(bossEntity),look=copy(lookTargets.front()),exit=copy(originalExit);
    int level=a.world.named("level");if(level>=0)copy(level);
    int count=0;
    fixture.spawnCall=[&](int id){if(id!=boss)return 0;count++;return 1;};
    fixture.fire(look,"OnAppear");
    fixture.update(4,nullptr);
    bool held=count==1&&!fixture.levelDone&&fixture.ents[boss].spawnAlive==1;
    if(held)fixture.childDied(boss);
    fixture.update(1.f,nullptr);
    const bool delayed=!fixture.levelDone;
    fixture.update(2.1f,nullptr);
    bool done=held&&delayed&&fixture.levelDone&&fixture.levelNext==fixture.ents[exit].next;
    LOGI("route-boss: map=%s type=%s spawn=%d held=%d delayed=%d complete=%d next=%s",
         hr::chapterIds[chapter(a)],a.game.defs[bossDefinition].name,count,held,delayed,done,fixture.levelNext.c_str());
}
#endif
