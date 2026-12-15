// Isolated level2 regression. Called only by the PC smoke runner in a disposable profile.
void Game::testCircuits(Level& level, bool start) {
    if (!wld) return;
    int motors=0, gates=0, fields=0, rays=0, wires=0, faults=0;
    if (start) {
        // Two controllers have story prerequisites. Test the actual events instead of
        // clearing their protection. A controller that was already unlocked is a regression.
        for (auto& obj : phys) {
            if (obj.ent<0 || obj.ent>=(int)wld->ents.size()) continue;
            Ent& e=wld->ents[obj.ent];
            if (e.ext!="garage_gate_engine_01_a" || !obj.immortal) continue;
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
        bool motor=e.ext=="garage_gate_engine_01_a";
        if ((motor || e.ext=="generator_01_a") && e.phys>=0 && e.phys<(int)phys.size()) {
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
        if (start && e.fieldRay() && e.name.find("barrier_nw")==0) wld->call(id,"Activate()");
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
