// Destructive checks only in the throw-away PC smoke process, after the last frame.
void Game::testCargo(Level& level) {
    auto& col=level.col;
    int crates=0,drums=0,stacks=0,cardboard=-1,upper=-1,drum=-1,faults=0;
    const char* model="cardboard_box_";
    for(int i=0;i<int(phys.size());++i) {
        const auto& o=phys[i];
        if(o.dead || !o.cargo.solid || level.instHidden(o.inst)) continue;
        if(!col.boxOn(o.box) || physByBox(o.box)!=i) ++faults;
        if(o.cargo.axis>=0) {
            ++drums;
            // Junkyard's ordinary barrels all belong to water_junk.layer.
            // Prefer a free ordinary drum, then a free, intact powered one.
            if(!o.pinned && !o.immortal && o.burn<0 && o.hp>0 && o.hp==o.hpMax &&
               (drum<0 || (phys[drum].explosive && !o.explosive))) drum=i;
        } else ++crates;
        if(o.support>=0 && col.boxOn(o.support)) {
            ++stacks;
            int k=physByBox(o.support);
            if(k>=0 && !phys[k].dead && !phys[k].immortal && phys[k].explosive && phys[k].burn<0 &&
               strstr(level.instPath(phys[k].inst),model)) {cardboard=k;upper=i;}
        }
        if(cardboard<0 && o.explosive && !o.immortal && o.burn<0 && strstr(level.instPath(o.inst),model)) cardboard=i;
    }
    const float dt=1.f/60,stop[]={0,0},vertical[]={0,0,-1};
    auto jump=[&](bool barrel) {
        // Prefer one-HP cardboard. In low3 most cartons lean against the
        // wall and scripted overhead blockers cover part of the only flat one.
        // Also look for another flat-topped crate if none has headroom.
        for(int pass=0;pass<(barrel?1:2);++pass)
        for(int i=0;i<int(phys.size());++i) {
            const auto& o=phys[i];
            if(o.dead || !o.cargo.solid || o.pinned || o.burn>=0 || level.instHidden(o.inst) ||
               (o.cargo.axis>=0)!=barrel) continue;
            const char* mesh=level.instPath(o.inst);
            if(!barrel && (pass==0 ? !strstr(mesh,model) :
                !(strstr(mesh,"crate_") || strstr(mesh,"carton_") || strstr(mesh,"tools_box_")))) continue;
            Player p;
            float top=0;
            auto clear=[&](float dx,float dy) {
                float ray[]={o.pos[0]+dx,o.pos[1]+dy,o.pos[2]+o.hz+2.6f},t;
                if(!col.raycast(ray,vertical,3.f,t) || col.lastBox!=o.box || col.hitN[2]<.97f) return false;
                top=ray[2]-t;
                // A centre ray can miss the overhang of the next row. Test the
                // player's full jump clearance and the four edge support rays.
                for(float h=.9f;h<2.31f;h+=.15f) {
                    float c[]={ray[0],ray[1],top+h},n[3];
                    if(col.pushSphere(c,Player::radius,n)) return false;
                }
                for(int edge=0;edge<4;++edge) {
                    float z,n,r=Player::radius*.8f*(edge%2?1.f:-1.f);
                    if(col.groundBelow(ray[0]+(edge<2?r:0),ray[1]+(edge<2?0:r),top+1.5f,top+.06f,z,n))return false;
                }
                p.pos[0]=ray[0]; p.pos[1]=ray[1]; p.pos[2]=top+.05f;
                return true;
            };
            bool found=clear(0,0);
            for(float offset:{.20f,.34f,.52f}) {
                if(found) break;
                found=clear(offset,0) || clear(-offset,0) || clear(0,offset) || clear(0,-offset);
            }
            if(!found) continue;
            float hp=o.hp,peak=top,original[3];
            memcpy(original,o.pos,sizeof original);
            for (int j=0;j<68;++j) {
                p.update(col,dt,stop,true,j==12);
                updatePhysics(level,p,dt);
                peak=std::max(peak,p.pos[2]);
            }
            const bool ok=!o.dead && hp==o.hp && o.burn<0 && col.boxOn(o.box) &&
                p.onGround && peak-top>.65f && fabsf(p.pos[2]-top)<.06f &&
                col.boxUnder(p.pos[0],p.pos[1],p.pos[2]+.12f,p.pos[2]-.12f)==o.box &&
                !memcmp(original,o.pos,sizeof original);
            LOGI("cargo jump: id=%d model=%s hp=%.1f/%.1f rise=%.2f error=%.3f ok=%d",
                o.ent,level.instPath(o.inst),hp,o.hp,peak-top,p.pos[2]-top,int(ok));
            return int(ok);
        }
        LOGI("cargo skipped: no level %s with player clearance",barrel?"barrel":"crate");
        return -1;
    };
    int crateJump=jump(false),drumJump=jump(true);
    // -1 records an unavailable fixture, 0 an actual failure, 1 a pass.
    int broke=-1,woke=-1,impulse=-1;
    Player distant;
    distant.pos[2]=level.bmin[2]-10;
    if(cardboard>=0) {
        auto& o=phys[cardboard];
        LOGI("cargo break: lower=%d upper=%d support=%d",o.ent,upper>=0?phys[upper].ent:-1,o.box);
        hitPhys(level,cardboard,o.hp+1,vertical,0);
        for(int i=0;i<20;++i) updatePhysics(level,distant,dt);
        broke=o.dead && !col.boxOn(o.box) && level.instHidden(o.inst);
        if(upper>=0) woke=phys[upper].support!=o.box && !phys[upper].dead;
    }
    if(cardboard<0) LOGI("cargo skipped: no breakable cardboard");
    if(upper<0) LOGI("cargo skipped: no load resting on breakable cardboard");
    if(drum>=0) {
        auto& o=phys[drum];
        const float d[]={1,0,0};
        unsigned before=col.boxRevision(o.box);
        const float hp=o.hp,vx=o.vel[0];
        hitPhys(level,drum,0,d,2*o.mass);
        const float delta=o.vel[0]-vx;
        updatePhysics(level,distant,dt);
        float c[3]={}; col.boxCenter(o.box,c);
        impulse=fabsf(delta-2.f)<.001f && o.hp==hp && o.burn<0 &&
            col.boxRevision(o.box)!=before && !o.dead && col.boxOn(o.box) &&
            fabsf(c[0]-o.pos[0])+fabsf(c[1]-o.pos[1])+fabsf(c[2]-o.pos[2])<.001f;
        LOGI("cargo impulse: id=%d model=%s hp=%.2f/%.2f dv=%.3f ok=%d",
            o.ent,level.instPath(o.inst),hp,o.hp,delta,impulse);
    } else LOGI("cargo skipped: no movable barrel");
    int tested=0;
    for(int result:{crateJump,drumJump,broke,woke,impulse}) {
        if(result>=0) ++tested;
        if(result==0) ++faults;
    }
    LOGI("cargo test: crates=%d barrels=%d stacks=%d tested=%d/5 boxJump=%d barrelJump=%d broke=%d woke=%d impulse=%d faults=%d",
         crates,drums,stacks,tested,crateJump,drumJump,broke,woke,impulse,faults);
}
