// Survival playlists are read from the mounted level, not inferred from ordinary spawn templates.
// The Squirrel VM returns the original tables; store values, never live VM handles across levels.
struct Survival {
    struct Point { int id; std::string group; float cooldown = 0; };
    struct Block { int id; std::vector<std::string> names; };
    struct Type { std::vector<std::string> groups; std::string chain; int price = 0; };
    struct Wave { std::vector<std::string> list; int cap, pool; float period, target; };
    struct Active { int index, point, points, slot; };
    struct Item { int index; bool energy; float respawn=-1.f; };
    std::vector<Item> items;
    std::vector<Point> points;
    std::vector<Block> blocks;
    std::map<std::string,Type> types;
    std::vector<std::vector<Wave>> playlists;
    std::vector<Active> live;
    int controller=-1, wave=0, group=-1, pick=-1, cursor=0, pool=0, score=0, bonus=0;
    int cycle=22, first=0, last=10, ramp=21, multiplier=1, completePrice=0, timePrice=0;
    int waveStartIndex=0, spawned=0, skipped=0, proxies=0;
    float wait=5, interval=20, elapsed=0, refill=0, bonusTime=0;
    bool enabled=false, combat=false;

    void record(int id, const std::string& ext, const SqVal& source) {
        if (ext=="survival_spawnpoint") {
            std::string group=lower(source.get("SpawnGroup").str());
            if (!group.empty()) points.push_back({id,group});
        } else if (ext=="survival_spawnblocker") {
            Block b{id,{}};
            const auto links=source.get("BlocksSpawnpoints");
            for (int i=0;i<links.size();++i) b.names.push_back(lower(links.at(i).str()));
            blocks.push_back(std::move(b));
        } else if (ext=="script_survival_controller") controller=id;
    }

    bool configure(const SqVal& cfg, int difficulty) {
        const auto tables=cfg.get("WAVES");
        if (!tables.isArray() || tables.size() < 1 || tables.size()>64) return false;
        cycle=std::max(1,(int)cfg.get("WAVES_COUNT").num(22));
        first=(int)cfg.get("WAVE_DIFFICULTY_MIN").num(0);
        last=(int)cfg.get("WAVE_DIFFICULTY_MAX").num(10);
        ramp=std::max(2,(int)cfg.get("WAVE_DIFFICULTY_MAX_AT_WAVE").num(21));
        if (first<0 || last<first || last>=tables.size()) return false;
        interval=std::max(.1f,cfg.get("TIME_BETWEEN_WAVES").num(20));
        completePrice=(int)cfg.get("WAVE_PRICE").num();
        timePrice=(int)cfg.get("TIME_BONUS").num();
        multiplier=std::max(1,(int)cfg.get("DIFFICULTY_POINTS_MULTIPLIERS").at(difficulty).num(1));
        const float scale=cfg.get("DIFFICULTY_TIME_MULTIPLIERS").at(difficulty).num(1);
        const float base=cfg.get("DEFAULT_WAVE_TIME").num(60);
        cfg.get("TEMPLATES_LIST").forEachKey([&](const std::string& key,const SqVal& v){
            auto& type=types[lower(key)];
            type.chain=lower(key);
            type.price=(int)v.get("Price").num();
            const auto g=v.get("SpawnGroup");
            if (g.isArray()) for (int i=0;i<g.size();++i) type.groups.push_back(lower(g.at(i).str()));
            else type.groups.push_back(lower(g.str()));
            if (type.chain=="dlc_trooper_ranged_1") type.chain+="|cyborg_light";
            // Only here: the current port has no distinct Lucio or police aircraft AI.
            const char* proxy=key=="lucio_door" ? "cyborg_melee" : key=="lucio_laser_door" ? "cyborg_light" :
                              key=="dlc_police_exterior" ? "levi_gunner" : nullptr;
            if (proxy) {
                LOGI("survival: proxy %s -> %s",key.c_str(),proxy);
                type.chain=proxy; ++proxies;
            }
        });
        playlists.resize(tables.size());
        for (int i=first;i<=last;++i) {
            const auto choices=tables.at(i);
            for (int j=0;j<choices.size();++j) {
                const auto v=choices.at(j), list=v.get("Enemies");
                Wave row{};
                row.cap=std::clamp((int)v.get("MaxSpawns").num(),1,64);
                row.pool=std::clamp((int)v.get("MaxPool").num(),1,64);
                row.period=std::max(.05f,v.get("PoolGrowFrequency").num(1));
                row.target=v.get("WaveTime").num(base)*scale;
                if (scale!=1) row.target=5.f*(scale<1 ? floorf(row.target/5.f) : ceilf(row.target/5.f));
                row.target=std::max(1.f,row.target);
                for (int k=0;k<list.size();++k) row.list.push_back(lower(list.at(k).str()));
                if (!row.list.empty()) playlists[i].push_back(std::move(row));
            }
            if (playlists[i].empty()) return false;
        }
        return true;
    }

    void begin(const Archives& a, Scripts& vm, const std::string& map, bool disabled) {
        if (map.size()<5 || map.compare(map.size()-5,5,"_surv")!=0) return;
        const auto path="data/scripts/gameplay/levels/"+map+"/templates/survival_conf.inc";
        std::vector<uint8_t> bytes;
        const char* setting=getenv("HR_BALANCE");
        const int difficulty=setting && !strcmp(setting,"story") ? 0 : setting && !strcmp(setting,"challenge") ? 2 : 1;
        if (disabled || points.empty() || !a.read(path,bytes) ||
            !configure(vm.runData(std::string(bytes.begin(),bytes.end()),path),difficulty)) {
            LOGI("survival: disabled=%d points=%zu configBytes=%zu",disabled,points.size(),bytes.size());
            return;
        }
        enabled=true;
        LOGI("survival: %s points=%zu blockers=%zu groups=%zu interval=%.1f cycle=%d proxies=%d",
             map.c_str(),points.size(),blocks.size(),playlists.size(),interval,cycle,proxies);
    }

    void startWave(Game& game, World& world) {
        // Если старый хвост списка целиком принадлежит завершённой волне, убираем только его.
        // При смешанных сценарных появлениях нельзя менять индексы посторонних NPC.
        if (wave && (int)game.enemies.size()==waveStartIndex+spawned &&
            std::all_of(game.enemies.begin()+waveStartIndex,game.enemies.end(),
                [](const Enemy& e){return e.state==4 || e.gone;}))
            game.enemies.erase(game.enemies.begin()+waveStartIndex,game.enemies.end());
        const int tier=first+(int)(std::min(1.f,float(wave%cycle)/(ramp-1))*(last-first)+.01f);
        const int count=(int)playlists[tier].size();
        int slot=rand()%count;
        if (tier==group && slot==pick && count>1) slot=(slot+1+rand()%(count-1))%count;
        group=tier; pick=slot;
        const Wave& w=playlists[group][pick];
        cursor=spawned=skipped=0;
        waveStartIndex=(int)game.enemies.size();
        pool=w.pool; refill=w.period; elapsed=0; combat=true;
        if (controller>=0) world.fire(controller,"OnActivate");
        LOGI("survival: wave=%d group=%d variant=%d count=%zu pool=%d cap=%d period=%.2f target=%.1f",
            wave+1,group,pick,w.list.size(),pool,w.cap,w.period,w.target);
    }

    int choosePoint(const World& world,const Type& type,const float* pos) const {
        int selected=-1, count=0, nearby=-1;
        for (int i=0;i<(int)points.size();++i) {
            const Point& p=points[i];
            if (p.cooldown>0 || std::find(type.groups.begin(),type.groups.end(),p.group)==type.groups.end()) continue;
            const auto& e=world.ents[p.id];
            if (e.destroyed) continue;
            const float dx=e.m[12]-pos[0], dy=e.m[13]-pos[1], dz=e.m[14]-pos[2];
            bool blocked=false;
            for (const auto& b:blocks) if (world.ents[b.id].inside &&
                std::find(b.names.begin(),b.names.end(),e.name)!=b.names.end()) { blocked=true; break; }
            if (blocked) continue;
            if (dx*dx+dy*dy+dz*dz<4.f) { nearby=i; continue; }
            if (rand()%(++count)==0) selected=i;
        }
        return selected>=0 ? selected : nearby;
    }

    void update(Game& g, World& world, const float* pos,float dt) {
        if (!enabled || dt<=0 || g.health<=0) return;
        for (auto& item:items) if (item.respawn>0 && (item.respawn-=dt)<=0 && world.lvl) {
            auto& p=g.pickups[item.index];
            p.active=true; p.ttl=-1;
            world.lvl->setHidden(p.info.inst,false);
        }
        bonusTime=std::max(0.f,bonusTime-dt);
        for (auto& p:points) p.cooldown=std::max(0.f,p.cooldown-dt);
        if (!combat) {
            wait-=dt;
            if (wait>0) return;
            startWave(g,world);
        }
        const Wave& row=playlists[group][pick];
        elapsed+=dt;
        for (size_t i=0;i<live.size();) {
            const Active enemy=live[i];
            auto& e=g.enemies[enemy.index];
            if (e.hp>0 && e.state!=4 && !e.gone) {
                // Уход за нижнюю границу карты не даёт очков и не должен блокировать волну.
                if (world.lvl && e.body.pos[2] < world.lvl->bmin[2]-50.f) {
                    int idx=choosePoint(world,types.at(row.list[enemy.slot]),pos);
                    if (idx>=0) {
                        auto& point=points[idx]; point.cooldown=1.f;
                        live[i].point=point.id;
                        memcpy(e.body.pos,world.ents[point.id].m+12,12);
                        std::fill_n(e.body.vel,3,0.f);
                        LOGI("survival: returned off-map NPC %d at point #%d",enemy.index,point.id);
                    }
                }
                ++i; continue;
            }
            if (e.hp<=0 || e.state==4) score+=enemy.points*multiplier;
            world.fire(enemy.point,"OnChildrenDeath");
            live[i]=live.back();live.pop_back();
        }
        refill-=dt;
        while (refill<=0) { pool=std::min(pool+1,row.pool); refill+=row.period; }
        if (cursor<(int)row.list.size() && pool>0 && (int)live.size()<row.cap) {
            const auto& key=row.list[cursor];
            const auto it=types.find(key);
            if (it==types.end()) { LOGI("survival: unknown template %s",key.c_str()); ++cursor; ++skipped; return; }
            const auto& type=it->second;
            int idx=choosePoint(world,type,pos);
            if (idx<0) return; // suitable group currently blocked
            auto& p=points[idx]; const auto& e=world.ents[p.id];
            SpawnInfo info{}; info.ent=p.id; info.chain=type.chain;
            info.yaw=atan2f(e.m[1],e.m[0]);
            memcpy(info.pos,e.m+12,12);
            ++cursor;
            if (g.addEnemy(info,info.pos,-1,true)) {
                ++g.total; ++spawned; --pool; p.cooldown=1.f;
                live.push_back({(int)g.enemies.size()-1,p.id,type.price,cursor-1});
                world.fire(p.id,"OnChildrenSpawn");
            } else { ++skipped; LOGI("survival: no model %s",key.c_str()); }
        }
        if (cursor<(int)row.list.size() || !live.empty()) return;
        if (spawned==0) { enabled=false; LOGI("survival: no supported enemies"); return; }
        bonus=(completePrice+(int)ceilf(timePrice*std::max(0.f,1.f-elapsed/row.target)))*multiplier;
        score+=bonus; bonusTime=5.f;
        ++wave; combat=false; wait=interval;
        // funRegenerateItems: одна пустая точка на класс; 1 с до выбора и ещё 2–6 с до появления.
        for (bool energy : {false,true}) {
            Item* selected=nullptr;
            int n=0;
            for (auto& item:items) if (item.energy==energy && item.index<(int)g.pickups.size() &&
                !g.pickups[item.index].active && rand()%(++n)==0) selected=&item;
            if (selected) selected->respawn=3.f+4.f*(float(rand())/RAND_MAX);
        }
        if (controller>=0) world.fire(controller,"OnWaveCompleted");
        LOGI("survival: completed=%d spawned=%d skipped=%d score=%d bonus=%d rest=%.1f",
            wave,spawned,skipped,score,bonus,interval);
    }

    void draw(int w,int h,Menu& menu) const {
        if (!enabled || !menu.uiFont().ok() || w<=0 || h<=0) return;
        const bool en=menu.flags.lang!=0;
        const int remaining=combat ? int(playlists[group][pick].list.size())-cursor+(int)live.size() : 0;
        char text[256];
        if (combat) snprintf(text,sizeof text,en?"WAVE %d     LEFT %d     %d s     SCORE %d":"ВОЛНА %d     ОСТАЛОСЬ %d     %d с     ОЧКИ %d",
                            wave+1,remaining,std::max(0,(int)ceilf(playlists[group][pick].target-elapsed)),score);
        else snprintf(text,sizeof text,en?"WAVE %d   /   %d s     SCORE %d":"ВОЛНА %d   /   %d с     ОЧКИ %d",wave+1,(int)ceilf(wait),score);
        const float mat[16]={2.f/w,0,0,0, 0,2.f/h,0,0, 0,0,1,0, -1,-1,0,1};
        Font& f=menu.uiFont();
        float size=h*.034f*menu.uiFontK();
        size*=std::min(1.f,w*.54f/std::max(1.f,f.width(text,size)));
        glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        auto line=[&](float y,bool gold){
            f.draw(mat,text,w*.5f+1,h*y-1,size,0,0,0,.92f,1);
            f.draw(mat,text,w*.5f,h*y,size,gold?1.f:.64f,gold?.8f:1.f,gold?.31f:1.f,1,1);
        };
        line(.973f,false);
        if (bonusTime>0) {
            snprintf(text,sizeof text,en?"WAVE CLEARED   +%d":"ВОЛНА ЗАВЕРШЕНА   +%d",bonus);
            line(.912f,true);
        }
    }

#ifdef HR_PC
    void testAdvance(Game& game,World& world,const float* pos) {
        const int firstLive=(int)live.size();
        if (!enabled || !combat || !firstLive) {
            LOGI("smoke: survival firstLive=0 FAIL enabled=%d combat=%d worldTime=%.2f",enabled,combat,world.time);
            return;
        }
        // Exercise the real spawner and score transition without user input; deaths are simulated.
        for(int i=0;enabled && wave<1 && i<1200;++i) {
            for(const auto& active:live) {
                auto& e=game.enemies[active.index];
                e.hp=0; e.state=4; e.gone=true;
            }
            update(game,world,pos,.25f);
        }
        const int missing=skipped;
        for(int i=0;enabled && wave==1 && live.empty() && i<200;++i) update(game,world,pos,.25f);
        LOGI("smoke: survival firstLive=%d completed=%d missing=%d score=%d secondLive=%zu simulatedDeaths=1",
             firstLive,wave,missing,score,live.size());
    }
#endif
};
