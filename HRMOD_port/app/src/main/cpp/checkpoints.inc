// Included in main.cpp after App/saveCampaign. Checkpoints are captured only
// after World::update drains script activations for this physics step.
#include "checkpoint_store.h"

struct Checkpoint {
    static int chapter(const App& a) {
        if(!a.gameOk||!a.level||a.levelIdx<0||a.levelIdx>=int(a.levels.size()))return -1;
        const int c=hr::chapterIndex(hr::chapterId(a.levels[a.levelIdx]));
        return c<hr::chapterCount?c:-1;
    }
    static bool marker(const Ent& e) {
        return e.ext=="script_save_game"||e.chain.find("script_save_game|")!=std::string::npos;
    }
    static bool available(const App& a) {
        const int c=a.menu.campaign.chapter;
        return c>=0&&!a.saves.base.empty()&&hr::CheckpointFile{a.saves.base}.latest().chapter==c;
    }
    static void discard(App& a) {
        a.resumeCheckpoint=false;
        a.checkpointPending=-1; a.checkpointNotice=0;
        if(!a.saves.base.empty()&&!getenv("HR_SMOKE")){
            hr::CheckpointFile file{a.saves.base};
            if(file.latest().chapter>=0&&!file.write(-1,0,{})) LOGI("checkpoint: failed to invalidate");
        }
    }
#include "campaign_boss.inc"
    static void watch(App& a) {
        bindBoss(a);
        a.checkpointPending=-1; a.checkpointNotice=0;
        a.world.checkpointCall={};
        if(chapter(a)<0){a.resumeCheckpoint=false;return;}
        a.world.checkpointCall=[&a](int id){
            if(id>=0&&id<int(a.world.ents.size())&&marker(a.world.ents[id]))a.checkpointPending=id;
        };
    }

    // IDs are only meaningful with exactly the same ordered map, parent links,
    // start transforms, available enemy definitions and scripted targets.
    static uint32_t fingerprint(const App& a) {
        uint32_t hash=2166136261u;
        auto raw=[&](const void* data,size_t n){
            const auto* p=static_cast<const unsigned char*>(data);
            for(size_t i=0;i<n;++i)hash=(hash^p[i])*16777619u;
        };
        auto str=[&](const std::string& s){raw(s.c_str(),s.size()+1);};
        str(a.levels[a.levelIdx]);
        for(const auto& e:a.world.ents) {
            str(e.name);str(e.ext);str(e.chain);str(e.next);str(e.outro);
            raw(&e.parent,4);raw(&e.kind,4);raw(&e.inst,4);raw(e.m0,sizeof e.m0);
            raw(e.poly.data(),e.poly.size()*sizeof(float));
            raw(e.T.data(),e.T.size()*sizeof(float));
            raw(e.P.data(),e.P.size()*sizeof(float));
            for(const auto& target:e.ctrl)str(target);
            for(const auto& act:e.sacts){str(act.obj);str(act.func);raw(&act.delay,4);}
            for(const auto& ev:e.ev){
                str(ev.first);
                for(const auto& act:ev.second){str(act.obj);str(act.func);raw(&act.delay,4);}
            }
        }
        for(const auto& s:a.game.spawnDefs){str(s.chain);raw(&s.ent,4);}
        return hash;
    }

    // Decode twice. First validate all lengths, ranges and references without
    // changing any game state. Only then replay exactly the same schema.
    struct IO {
        std::string& bytes;
        bool reading=false, apply=false, ok=true;
        size_t pos=0;
        uint32_t word(uint32_t n=0) {
            if(!ok)return 0;
            if(!reading) {hr::CheckpointFile::put(bytes,n);return n;}
            if(pos+4>bytes.size()){ok=false;return 0;}
            pos+=4;
            return hr::CheckpointFile::word(bytes.data()+pos-4);
        }
        int number(int n,int low,int high){
            const int v=int32_t(word(uint32_t(n)));
            if(v<low||v>high){ok=false;return low;}
            return v;
        }
        void integer(int& n,int low=-1,int high=10000000) {
            const int v=number(n,low,high);
            if(apply)n=v;
        }
        float real(float f,float low=-1.e8f,float high=1.e8f){
            uint32_t raw;std::memcpy(&raw,&f,4);raw=word(raw);std::memcpy(&f,&raw,4);
            if(!std::isfinite(f)||f<low||f>high)ok=false;
            return f;
        }
        void scalar(float& f,float low=-1.e8f,float high=1.e8f){
            const float v=real(f,low,high);
            if(apply)f=v;
        }
        void vector(float* p,int n,float limit=100000.f){
            for(int i=0;i<n;i++)scalar(p[i],-limit,limit);
        }
        void require(size_t n) {if(word(uint32_t(n))!=n)ok=false;}
        std::string text(const std::string& value={}) {
            const int len=number(int(value.size()),0,4096);
            if(!ok)return {};
            if(!reading){bytes+=value;return value;}
            if(pos+len>bytes.size()){ok=false;return {};}
            pos+=len;
            return bytes.substr(pos-len,len);
        }
    };
    static void entity(IO& io,Ent& e,Level& l,int maxId) {
        auto& col=l.col;
        const bool hidden=l.instHidden(e.inst),moved=std::memcmp(e.m,e.m0,sizeof e.m)!=0;
        const unsigned f=io.word(
            e.active|e.visible<<1|e.destroyed<<2|e.inside<<3|e.used<<4|e.unusable<<5|e.buttonDisabled<<6|
            e.storyDone<<7|e.ratioFired<<8|e.liftRun<<9|e.liftDoorsOp<<10|e.locked<<11|
            hidden<<12|col.boxOn(e.box)<<13|col.auditGroupOn(e.inst)<<14|moved<<15|
            (!e.priv.empty())<<16|(e.offAt>=0)<<17|(e.lostPowerFrom>=0)<<18);
        if(f>>19)io.ok=false;
        if(io.apply){
            e.active=f&1;e.visible=f&2;e.destroyed=f&4;e.inside=f&8;e.used=f&16;e.unusable=f&32;e.buttonDisabled=f&64;
            e.storyDone=f&128;e.ratioFired=f&256;e.liftRun=f&512;e.liftDoorsOp=f&1024;e.locked=f&2048;
        }
        bool update=(f&32768)||moved;
        if(f&32768)io.vector(e.m,16);
        else if(io.apply&&moved)std::memcpy(e.m,e.m0,sizeof e.m);
        if(io.apply){
            // Apply each absolute transform once, without re-running child events.
            if(update){
                if(e.inst>=0)l.moveInstance(e.inst,e.m);
                if(e.box>=0)col.setBox(e.box,e.m);
            }
            if(e.inst>=0){
                l.setHidden(e.inst,(f&4096)!=0);
                if(e.isCable())l.setPowered(e.inst,e.active);
                if(col.auditGroupOn(e.inst)!=bool(f&16384))col.setGroupOn(e.inst,f&16384);
            }
            if(e.box>=0)col.enableBox(e.box,f&8192);
            e.priv.clear();
        }
        if(f&(1<<16)){
            const int count=io.number(int(e.priv.size()),0,256);
            if(io.reading){
                for(int i=0;i<count;i++){auto k=io.text();if(io.apply)e.priv.insert(k);}
            }else for(const auto& k:e.priv)io.text(k);
        }
        if(f&(1<<17))io.scalar(e.offAt);else if(io.apply)e.offAt=-1;
        if(f&(1<<18))io.integer(e.lostPowerFrom,0,maxId);else if(io.apply)e.lostPowerFrom=-1;
        if(e.kind==Ent::Animpath){
            io.scalar(e.t);io.scalar(e.dir);io.scalar(e.prog);io.scalar(e.goal);
            // The controller list can differ from .ctrl (initial lift doors and
            // presses). Resuming a moving door without it leaves a solid wall.
            int count=io.number(int(e.ctrlIds.size()),0,4096);
            if(io.apply)e.ctrlIds.clear();
            for(int i=0;i<count&&io.ok;i++){
                int target=io.number(io.reading?0:e.ctrlIds[i],0,maxId);
                if(io.apply)e.ctrlIds.push_back(target);
            }
        }
        if(e.kind==Ent::Lift)io.integer(e.liftStage,0,1);
        if(e.kind==Ent::Button)io.scalar(e.useCd);
        if(e.kind==Ent::Counter)io.integer(e.counter);
        if(e.kind==Ent::Spawn){
            io.integer(e.spawnTotal);io.integer(e.spawnAlive);io.integer(e.spawnDone);io.integer(e.activations);
        }
    }
    static void player(IO& io,App& a){
        auto& g=a.game;
        io.vector(a.player.pos,3,20000);
        io.scalar(a.yaw);io.scalar(a.pitch,-2.f,2.f);
        io.scalar(g.health,.001f,10000);io.scalar(g.armor,0,10000);
        io.scalar(g.ep1,-10,10000);io.scalar(g.ep2,-10,10000);io.scalar(g.xp,0,100000000);
        io.integer(g.kills,0);io.integer(g.total,0);io.integer(g.picked,0);
        for(int i=0;i<3;i++){
            const int tier=io.number(g.upgradeLevel[i],0,Game::upgradeMax);
            if(!io.apply)continue;
            const int delta=tier-g.upgradeLevel[i];
            if(i<2&&delta){
                const float f=std::pow(1.15f,float(delta));
                for(auto& m:g.modes[i]){m.damage*=f;m.splash*=f;}
            }else if(i==2)g.armorBonus=15.f*tier;
            g.upgradeLevel[i]=tier;
        }
        if(io.apply){
            g.setUnlockAll(a.menu.flags.unlockAll);
            g.armor=std::min(g.armor,g.maxArmor());g.health=std::min(g.health,g.maxHealth());
            a.fly=false;a.fast=false;a.jumpReq=false;
            a.player.onGround=false;
            for(int k=0;k<3;k++){
                a.player.vel[k]=0;
                g.lastPl[k]=a.cam[k]=a.player.pos[k];
            }
            a.cam[2]+=Player::eye;
        }
    }
    static void enemies(IO& io,Game& g,int maxId){
        // Recreate only live actors. The spawner counters and pending callbacks
        // are recorded separately. Restoring a kill must never trigger it twice.
        // A staged robot can have zero HP for a few frames before its
        // OnChildrenDeath notification. Keep it until the final stage.
        auto alive=[](const Enemy& e){return e.state!=4&&!e.gone;};
        const int count=io.number(io.reading?0:int(std::count_if(g.enemies.begin(),g.enemies.end(),alive)),0,4096);
        if(io.apply){g.enemies.clear();g.escapes.clear();g.worldEv.clear();}
        size_t next=0;
        for(int i=0;i<count&&io.ok;i++){
            Enemy local{};
            if(!io.reading)while(next<g.enemies.size()){
                if(alive(g.enemies[next]))break;
                ++next;
            }
            if(!io.reading&&next>=g.enemies.size()){io.ok=false;return;}
            Enemy& e=io.reading?local:g.enemies[next++];
            const int def=io.number(e.def,0,int(g.defs.size())-1);
            const int model=io.number(e.model,0,int(g.models.size())-1);
            const int sp=io.number(e.spawnEnt,-1,maxId);
            if(!io.ok||!g.models[model]||!g.arch){io.ok=false;return;}
            if(g.defs[def].model!=model&&!(def==12&&model>=11&&model<=13)){io.ok=false;return;}
            if(g.defs[def].neutral&&!g.models[model]->vao)g.loadConcreteMixer(*g.models[model]);
            if(!g.models[model]->vao){io.ok=false;return;}
            io.vector(e.body.pos,3);io.scalar(e.yaw);io.scalar(e.hp);
            io.scalar(e.empLeft);io.scalar(e.gorilla.wait);
            const int wake=io.number(e.empWake,0,1);
            const int awake=io.number(e.state!=0,0,1),plan=io.number(e.planI,-1,65535);
            const int stage=io.number(int(e.gorilla.stage),0,3),parts=io.number(e.gorilla.detached,0,31);
            if(io.apply){
                const auto& d=g.defs[def];
                e.def=def;e.model=model;e.spawnEnt=sp;e.body.speedMul=d.speed;
                e.state=awake;e.shotT=1.f;e.alt=2.f;e.empWake=wake;
                e.gorilla.stage=GorillaDamage::Event(stage);e.gorilla.detached=uint8_t(parts);
                g.setAnim(e,awake?d.run:d.idle,true);
                if(plan>=0&&sp>=0)for(const auto& s:g.spawnDefs)if(s.ent==sp&&s.plan){
                    g.buildPlan(e,*s.plan);
                    if(e.plan&&plan<int(e.plan->size()))e.planI=plan;
                    break;
                }
                g.enemies.push_back(std::move(e));
            }
        }
    }

    static void scriptedActors(IO& io, Game& g,int mx){
        // A running scene still owns its spawn point. Keep the remaining
        // animation rather than invoking Activate() on its path a second time.
        const int count=io.number(int(g.escapes.size()),0,32);
        for(int i=0;i<count&&io.ok;i++){
            Game::EscapeActor actor;
            if(!io.reading)actor=g.escapes[i];
            actor.source=io.number(actor.source,0,mx);
            actor.path=io.number(actor.path,-1,mx);
            io.vector(actor.pos,3);io.scalar(actor.angle);
            actor.duration=io.real(actor.duration,.00001f);
            actor.elapsed=io.real(actor.elapsed,0,actor.duration);
            if(!g.arch||g.models.size()<=10||!g.models[10]||!g.models[10]->vao){io.ok=false;return;}
            if(!io.apply)continue;
            actor.clip=g.models[10]->clip(*g.arch,actor.path>=0?"run":"professor_escape_000");
            if(actor.clip&&actor.clip->frames>=2)g.escapes.push_back(actor);
            else g.worldEv.emplace_back(actor.source,"\x01");
        }
        const int events=io.number(int(g.worldEv.size()),0,8192);
        for(int i=0;i<events&&io.ok;i++){
            int id=io.number(io.reading?0:g.worldEv[i].first,0,mx);
            auto event=io.text(io.reading?std::string{}:g.worldEv[i].second);
            if(io.apply)g.worldEv.emplace_back(id,std::move(event));
        }
    }
    static void props(IO& io, Game& g,Level& l) {
        io.require(g.pickups.size());
        for(auto& p:g.pickups){
            if(!io.ok)return;
            int active=io.number(p.active,0,1);
            const float ttl=io.real(p.ttl);
            if(active&&ttl>=0)io.vector(p.info.m,16);
            if(io.apply){
                p.active=active;p.ttl=ttl;
                if(p.info.inst>=0){
                    l.setHidden(p.info.inst,!active);
                    if(active&&ttl>=0)l.moveInstance(p.info.inst,p.info.m);
                }
            }
        }
        io.require(g.phys.size());
        for(auto& o:g.phys){
            if(!io.ok)return;
            // Bit 5 extends live cargo records. Old saves stop at the rotation.
            int flags=io.number(o.dead|o.pinned<<1|o.immortal<<2|l.col.boxOn(o.box)<<3|l.instHidden(o.inst)<<4|
                                ((!o.dead && o.cargo.solid)?32:0),0,63);
            if((flags&32) && ((flags&1) || !o.cargo.solid)){io.ok=false;return;}
            if(!(flags&1)){
                // Missing meshes are placeholders with no initialized bounds.
                if(o.dead){float lo[3],hi[3];if(!l.instModelBox(o.inst,lo,hi)){io.ok=false;return;}}
                io.scalar(o.hp);io.scalar(o.burn);io.scalar(o.elecT);
                io.vector(o.pos,3);io.vector(o.R,9);
                if(flags&32) {
                    io.vector(o.vel,3,2000);io.vector(o.w,3,2000);
                    io.scalar(o.sleep,0.f,3600.f);
                    int motion=io.number(o.ground|o.impactArmed<<1,0,3);
                    if(io.apply){o.ground=motion&1;o.impactArmed=motion&2;}
                } else if(io.apply && o.cargo.solid) {
                    for(float& v:o.vel)v=0;
                    for(float& w:o.w)w=0;
                    o.sleep=1; o.ground=true; o.impactArmed=false;
                }
            }
            if(!io.apply)continue;
            o.dead=flags&1;o.pinned=flags&2;o.immortal=flags&4;
            if(o.inst>=0){
                l.setHidden(o.inst,flags&16);
                if(o.dead)l.lightsOff(o.inst);
                else if((!o.pinned||o.cargo.solid)&&!o.vehicle){
                    float m[16]={o.R[0],o.R[1],o.R[2],0,o.R[3],o.R[4],o.R[5],0,o.R[6],o.R[7],o.R[8],0,0,0,0,1};
                    for(int k=0;k<3;++k)m[12+k]=o.pos[k]-(o.R[k]*o.c[0]+o.R[k+3]*o.c[1]+o.R[k+6]*o.c[2]);
                    if(o.cargo.solid) {
                        o.hz=o.cargo.halfHeight(o.R);
                        if(o.pinned)memcpy(o.M0,m,sizeof m);
                    }
                    l.moveInstance(o.inst,m);
                    if(o.box>=0)l.col.setBox(o.box,m);
                }
            }
            if(o.box>=0) {
                // Legacy records did not have colliders for movable loads.
                const bool enabled=(flags&8) || (o.cargo.solid && !(flags&32));
                l.col.enableBox(o.box,o.cargo.solid ? enabled && !o.dead && !(flags&16) : enabled);
            }
        }
        // The collider IDs and revisions belong to this particular map load.
        // Only resolve supports after every box has its restored transform.
        if(io.apply)for(auto& o:g.phys) if(o.cargo.solid) {
            o.support=-1;o.supportRevision=0;
            if(o.dead || o.pinned || !l.col.boxOn(o.box) || (!o.ground && o.sleep<=.8f))continue;
            float z;
            if(o.cargoFloor(l.col,.24f,.32f,z,o.support))
                o.supportRevision=l.col.boxRevision(o.support);
            else {o.sleep=0;o.ground=false;}
        }
    }
    static void story(IO& io, App& a,int mx){
        const int count=io.number(int(a.objectives.size()),0,1024);
        if(!io.reading){
            for(const auto& item:a.objectives){
                io.text(item.first);io.text(item.second.title);io.number(item.second.status,0,Ent::Failed);
                io.number(item.second.source,-1,mx);
            }
        }else{
            if(io.apply){a.objectives.clear();a.objective={};a.objectiveRemaining=0;}
            for(int i=0;i<count&&io.ok;i++){
                auto key=io.text(),title=io.text();
                int st=io.number(0,0,Ent::Failed),src=io.number(0,-1,mx);
                if(io.apply)a.objectives[key]={title,Ent::ObjectiveStatus(st),src};
            }
        }
        // Interrupted dialogues are queued again from the start. Rebuild from
        // map IDs, never pass file-supplied paths to the audio engine.
        const bool current=a.storyRemaining>0&&a.story.source>=0;
        const int n=io.number(int(a.storyQueue.size())+current,0,2048);
        if(io.apply){a.storyQueue.clear();a.story={};a.storyAge=a.storyRemaining=0;}
        for(int i=0;i<n&&io.ok;i++){
            int id=io.number(io.reading?0:((!i&&current)?a.story.source:a.storyQueue[i-current].source),-1,mx);
            if(io.apply&&id>=0){
                const auto& e=a.world.ents[id];
                App::StoryLine line{e.storyText,e.storyTitle,e.storyDesc,e.storyPortrait,e.storyVoice};
                line.source=id;line.hint=e.storyHint;
                if(e.chain.find("script_subtitle")!=std::string::npos)line.subtitleEnt=id;
                a.storyQueue.push_back(std::move(line));
            }
        }
    }
    static bool snapshot(IO& io,App& a){
        auto& w=a.world;
        const int mx=int(w.ents.size())-1;
        if(mx<0)return false;
        player(io,a);
        io.scalar(w.time,0.f);io.integer(w.currentHint,-1,mx);
        io.require(w.ents.size());
        for(auto& e:w.ents){
            if(!io.ok)return false;
            entity(io,e,*a.level,mx);
        }
        io.require(w.doors.size());
        for(auto& d:w.doors){
            io.scalar(d.busyUntil);
            int f=io.number(d.open|d.enabled<<1,0,3);
            if(io.apply){d.open=f&1;d.enabled=f&2;}
        }
        io.require(w.presses.size());
        for(auto& p:w.presses){
            int f=io.number(p.live|p.closed<<1|p.checkedProps<<2,0,7);
            if(io.apply){p.live=f&1;p.closed=f&2;p.checkedProps=f&4;}
        }
        int n=io.number(int(w.pending.size()),0,8192);
        if(io.apply)w.pending.clear();
        for(int i=0;i<n&&io.ok;i++){
            World::Pending p{};
            if(!io.reading)p=w.pending[i];
            io.scalar(p.at);io.integer(p.ent,0,mx);io.integer(p.powerSource,-1,mx);
            p.func=io.text(p.func);
            if(io.apply)w.pending.push_back(std::move(p));
        }
        if(!io.ok)return false;
        props(io,a.game,*a.level);enemies(io,a.game,mx);
        scriptedActors(io,a.game,mx);story(io,a,mx);
        return io.ok&&(!io.reading||io.pos==io.bytes.size());
    }

    static bool apply(App& a,hr::CheckpointFile::Record& record){
        if(record.chapter<0||record.chapter!=chapter(a)||record.map!=fingerprint(a))return false;
        IO check{record.bytes,true,false};
        if(!snapshot(check,a))return false;
        IO replay{record.bytes,true,true};
        if(!snapshot(replay,a))return false;
        a.checkpointPending=-1;
        return true;
    }
    static bool readOnly(const App& a) {
        return getenv("HR_SMOKE") && a.saves.base!="save/beta40-smoke-";
    }
    static bool restore(App& a){
        if(!a.resumeCheckpoint)return false;
        a.resumeCheckpoint=false;
        if(!a.campaignPlaying||chapter(a)<0||a.saves.base.empty()||readOnly(a))return false;
        auto record=hr::CheckpointFile{a.saves.base}.latest();
        if(!apply(a,record)){
            LOGI("checkpoint: ignored missing, outdated or invalid checkpoint");
            return false;
        }
        saveCampaign(a);
        LOGI("checkpoint: resumed chapter=%d seq=%u",record.chapter,record.seq);
        return true;
    }
    static void tick(App& a){
        observeBoss(a);
        const int id=a.checkpointPending;
        if(id<0)return;
        a.checkpointPending=-1;
        auto& w=a.world;
        if(id>=int(w.ents.size())||!marker(w.ents[id])||w.ents[id].destroyed)return;
        // The script's one-shot post-physics event must run even in read-only mode.
        w.fire(id,"OnPostSave");
        if(!w.ents[id].destroyed)w.destroy(id);
        const int ch=chapter(a);
        if(ch<0||!a.campaignPlaying||a.fly||w.levelDone||a.game.health<=0||a.saves.base.empty()||readOnly(a))return;
        std::string bytes;
        IO out{bytes};
        if(!snapshot(out,a)||!hr::CheckpointFile{a.saves.base}.write(ch,fingerprint(a),bytes)){
            LOGI("checkpoint: failed capture chapter=%d id=%d bytes=%zu",ch,id,bytes.size());
            return;
        }
        saveCampaign(a);a.checkpointNotice=a.time+2.5f;
        LOGI("checkpoint: saved chapter=%d id=%d bytes=%zu",ch,id,bytes.size());
    }
#ifdef HR_PC
    static void test(App& a){
        if(!getenv("HR_SMOKE")||chapter(a)<0)return;
        int id=-1;
        for(int i=0;i<int(a.world.ents.size());i++)if(marker(a.world.ents[i])&&!a.world.ents[i].destroyed){id=i;break;}
        if(id>=0)a.world.call(id,"Activate()");
        bool fired=id>=0&&a.checkpointPending==id;
        tick(a);
        hr::CheckpointFile::Record rec{1,fingerprint(a),chapter(a),{}};
        IO out{rec.bytes};
        const bool encoded=snapshot(out,a);
        int cargo=-1,support=-1;
        float speed=0,spin=0;
        for(int i=0;i<int(a.game.phys.size());++i) {
            auto& o=a.game.phys[i];
            if(o.dead || o.pinned || !o.cargo.solid || o.support<0 || !a.level->col.boxOn(o.box)) continue;
            cargo=i; support=o.support; speed=o.vel[0]; spin=o.w[1];
            o.vel[0]+=3; o.w[1]-=5; o.support=-1;
            a.level->col.enableBox(o.box,false);
            break;
        }
        const float h=a.game.health,x=a.player.pos[0];
        a.game.health=0;a.player.pos[0]=x+1;
        auto wrong=rec;wrong.chapter++;
        bool rejected=!apply(a,wrong);wrong=rec;wrong.map++;
        rejected&=!apply(a,wrong);wrong=rec;
        if(!wrong.bytes.empty())wrong.bytes.pop_back();
        rejected&=!apply(a,wrong)&&a.game.health==0;
        bool restored=encoded&&apply(a,rec)&&a.game.health==h&&a.player.pos[0]==x;
        if(cargo>=0) {
            const auto& o=a.game.phys[cargo];
            bool intact=a.level->col.boxOn(o.box) && o.support==support &&
                        o.supportRevision==a.level->col.boxRevision(support) && o.vel[0]==speed && o.w[1]==spin;
            LOGI("checkpoint cargo: id=%d support=%d restored=%d",o.ent,o.support,int(intact));
            restored&=intact;
        }
        LOGI("test checkpoint: fired=%d restored=%d rejected=%d bytes=%zu",fired,restored,rejected,rec.bytes.size());
    }
#endif
};
