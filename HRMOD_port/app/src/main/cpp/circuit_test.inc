// Isolated map regressions. Called only by the PC smoke runner in a disposable profile.
void Game::testCircuits(Level& level, bool start) {
    if (!wld) return;
    int motors=0, gates=0, fields=0, rays=0, wires=0, faults=0;
    const std::string map=level.instPath(0);
    const bool first=map.find("/level2/")!=std::string::npos;
    const bool bazaar=map.find("/low4/")!=std::string::npos;
    const bool factory=map.find("/dlc1_factory/")!=std::string::npos || map.find("/dlc1_factory_inside/")!=std::string::npos;
    auto activeRays=[&](int owner) {
        int count=0;
        if (owner>=0) for(int id:wld->ents[owner].kids) {
            const auto& beam=wld->ents[id];
            if (beam.fieldRay() && beam.active && !beam.destroyed && level.col.boxOn(beam.box)) ++count;
        }
        return count;
    };
    if (!start) {
        int strips=0;
        for(const auto& e:wld->ents) if(e.isCable()) {
            if (level.hasCableStrip(e.inst)) ++strips;
            if (level.col.groupTris(e.inst)!=0 || level.isPowered(e.inst)!=e.active) ++faults;
        }
        if(first) {
            if(strips!=3) ++faults;
            int feed=wld->named("button_01_useable_shield_002"), panel=wld->named("button_01_useable_shield_001");
            int line=wld->named("cable_003"), curtain=wld->named("bariera_00_trigger"), block=wld->named("blocker_002");
            if(feed<0 || panel<0 || line<0 || curtain<0 || block<0) ++faults;
            else {
                if(wld->ents[panel].active || level.isPowered(wld->ents[line].inst) || activeRays(curtain)!=6) ++faults;
                wld->use(feed);
                if(!wld->ents[panel].active || !level.isPowered(wld->ents[line].inst)) ++faults;
                wld->use(panel);
                if(level.isPowered(wld->ents[line].inst) || activeRays(curtain)!=0 ||
                   wld->ents[block].active || !wld->ents[curtain].destroyed) ++faults;
            }
        }
        if(bazaar) {
            int id=wld->named("barrier_nw00_trigger_001");
            if(strips!=11 || id<0 || !wld->ents[id].destroyed) ++faults;
            int bank=wld->named("lightning_deco_006");
            wld->call(bank,"Activate()");
            if(activeRays(bank)!=6) ++faults;
            wld->call(bank,"Deactivate()");
            if(activeRays(bank)!=0) ++faults;
        }
        if(factory) {
            int id=wld->named("barrier_nw04_trigger_001");
            if(strips!=(map.find("_inside/")!=std::string::npos?3:2) || id<0 ||
               !wld->ents[id].destroyed || activeRays(id)!=0) ++faults;
        }
        if (map.find("/dlc1_junkyard/")!=std::string::npos) {
            int id=wld->named("junkyard_wagon_000");
            if (id<0 || !level.hasWagons() || wld->ents[id].phys>=0 || wld->ents[id].box>=0 ||
                level.col.groupTris(wld->ents[id].inst)!=0) ++faults;
            level.stepWagons(13.f);
            float raised=level.wagonLiftZ();
            if (id>=0) wld->call(id,"PlayAnimation(\"Down\", 0.0)");
            level.stepWagons(1.05f);
            float lowered=level.wagonLiftZ();
            if (raised-lowered<43.f || raised-lowered>47.f) ++faults;
            LOGI("wagon test: lift %.2f -> %.2f faults=%d",raised,lowered,faults);
        }
        if (map.find("/dlc1_factory_inside/")!=std::string::npos) {
            for (auto& p:wld->presses) wld->call(p.owner,"Activate()");
            for (int n=0;n<16;n++) wld->update(.05f,nullptr);
            int shut=0,opened=0,robot=0,player=0,safe=0;
            for (auto& p:wld->presses) {
                const auto& a=wld->ents[p.path];
                const auto& b=wld->ents[p.other];
                if (!p.live || !p.closed || !level.col.boxOn(p.gap) ||
                    a.ctrlIds.size()!=1 || b.ctrlIds.size()!=1) { ++faults; continue; }
                const auto& left=wld->ents[a.ctrlIds[0]];
                const auto& right=wld->ents[b.ctrlIds[0]];
                float center[3],dist2=0;
                for (int k=0;k<3;k++) {
                    center[k]=(left.m[12+k]+right.m[12+k])*.5f;
                    float d=left.m[12+k]-right.m[12+k]; dist2+=d*d;
                }
                if (dist2>5.f || !p.contains(wld->ents[p.trigger],center)) ++faults;
                if (++shut!=1) continue;
                const bool oldGod=god;
                const float oldHp=health,oldArmor=armor;
                god=true;
                bool spawned=testGorilla(level,center,0,0);
                updatePresses(level,center);
                safe=health==oldHp && armor==oldArmor;
                robot=spawned && enemies.back().state==4;
                god=false;
                updatePresses(level,center);
                player=health<=0;
                god=oldGod; health=oldHp; armor=oldArmor;
            }
            for (int n=0;n<12;n++) wld->update(.05f,nullptr);
            for (auto& p:wld->presses)
                if (!p.live && !p.closed && !level.col.boxOn(p.gap)) ++opened;
            if (shut!=6 || opened!=6 || !robot || !player || !safe) ++faults;
            LOGI("press test: closed=%d open=%d robot=%d player=%d god=%d faults=%d",shut,opened,robot,player,safe,faults);
        }
        LOGI("switch test: map=%s strips=%d faults=%d",map.c_str(),strips,faults);
    }
    if (start) {
        if (bazaar) {
            // These feeds cannot break until the two combat areas have opened.
            // Trigger 017 removes protection after its scripted one-second wait.
            wld->fire(wld->named("trigger_016"),"OnEnter");
            wld->fire(wld->named("trigger_017"),"OnEnter");
            for(int i=0;i<11;++i) wld->update(.1f,nullptr);
        }
        // Two controllers have story prerequisites. Test the actual events instead of
        // clearing their protection. A controller that was already unlocked is a regression.
        for (auto& obj : phys) {
            if (obj.ent<0 || obj.ent>=(int)wld->ents.size()) continue;
            Ent& e=wld->ents[obj.ent];
            if (!first || e.ext!="garage_gate_engine_01_a" || !obj.immortal) continue;
            for (int i=0; i<(int)wld->ents.size(); ++i) {
                auto& source=wld->ents[i];
                for (auto& entry : source.ev) {
                    if (entry.first!="OnBreak" && entry.first!="OnEnter") continue;
                    for (auto& a : entry.second)
                        if (a.func=="SetImmortal(false)" && wld->find(i,a.obj)==obj.ent) {
                            LOGI("circuit dependency #%d %s -> #%d",i,entry.first.c_str(),obj.ent);
                            wld->fire(i,entry.first);
                        }
                }
            }
        }
    }
    for (int id=0; id<(int)wld->ents.size(); ++id) {
        Ent& e=wld->ents[id];
        bool motor=first && e.ext=="garage_gate_engine_01_a";
        bool feed=e.ext=="generator_01_a" || (bazaar && (e.ext=="generator_01_a_occ" || e.ext=="generator_02_a_occ"));
        if ((motor || feed) && e.phys>=0 && e.phys<(int)phys.size()) {
            PhysObj& p=phys[e.phys];
            if (motor) ++motors;
            if (start) {
                LOGI("circuit input #%d %s hp=%.1f immune=%d active=%d",id,e.ext.c_str(),p.hp,(int)p.immortal,(int)e.active);
                float zero[3]={};
                hitPhys(level,e.phys,p.hp+1.f,zero,0);
            } else {
                if (!p.dead || level.col.boxOn(p.box)) ++faults;
                if (!motor) continue;
                auto ev=e.ev.find("OnBreak");
                if (ev==e.ev.end()) { ++faults; continue; }
                for (auto& action : ev->second) if (action.func.find("ApplyDamage(")==0) {
                    int dst=wld->find(id,action.obj);
                    if (dst<0 || wld->ents[dst].phys<0) { ++faults; continue; }
                    const auto& gate=wld->ents[dst];
                    auto& body=phys[gate.phys];
                    if (!body.dead || level.col.boxOn(body.box)) ++faults;
                    for (int k : gate.kids)
                        if (wld->ents[k].kind==Ent::Blocker && level.col.boxOn(wld->ents[k].box)) ++faults;
                    LOGI("circuit gate #%d -> #%d cleared=%d",id,dst,(int)body.dead);
                    ++gates;
                }
            }
        }
        // Simulate leaving the player inside an active field when the feed switches off.
        if (start && e.fieldTrigger() && e.name.find("barrier_nw")==0) {
            wld->fire(id,"OnEnter");
            LOGI("field entry test: bank=%s live=%d",e.name.c_str(),activeRays(id));
        }
        if (start || e.lostPowerFrom<0) continue;
        if (e.kind==Ent::Barrier) {
            ++fields;
            if (!level.instHidden(e.inst) || level.col.auditGroupOn(e.inst)) ++faults;
        }
        if (e.fieldRay()) { ++rays; wld->call(id,"Activate()"); }
        if (e.isCable()) { ++wires; if (level.isPowered(e.inst)) ++faults; }
        if (e.active || level.col.boxOn(e.box)) ++faults;
    }
    if (!start) LOGI("circuit test: motors=%d gates=%d fields=%d rays=%d wires=%d faults=%d",motors,gates,fields,rays,wires,faults);
}
