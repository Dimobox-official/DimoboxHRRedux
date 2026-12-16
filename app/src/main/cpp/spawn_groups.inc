// The engine's spawnpointgroup has no SpawnTemplate of its own. Its children
// can be activated individually, at different times. Model the one-shot group
// as a counter so save/load and the route graph see the same event sequence.
static void bindSpawnGroups(World& world){
    for(auto& group:world.ents){
        if(group.ext!="spawnpointgroup" || group.kind!=Ent::Spawn || group.destroyed)continue;
        const auto all=group.ev.find("OnAllKilled");
        if(all==group.ev.end() || all->second.empty())continue;
        int n=0;
        for(int id:group.kids){
            const auto& child=world.ents[id];
            if(child.kind==Ent::Spawn && !child.actor && child.spawnCount>0)++n;
        }
        if(!n)continue;
        group.kind=Ent::Counter;
        group.need=n;group.active=false;group.resetOnEnd=false;
        group.ev["OnCounterHit"].push_back({".","FireEvent(\"OnAllKilled\")",-1.f});
        for(int id:group.kids){
            auto& child=world.ents[id];
            if(child.kind==Ent::Spawn && !child.actor && child.spawnCount>0)
                child.ev["OnChildrenDeath"].push_back({"..","Activate()",-1.f});
        }
        LOGI("spawn group: %s waits for %d child spawners",group.name.c_str(),n);
    }
}

// A duplicate notification or an external Activate() must not replace a
// different child that has yet to spawn. Use persisted child totals rather
// than the number of callback deliveries. Mark complete before firing links.
static bool updateSpawnGroup(const World& world,Ent& group){
    if(group.counter>=group.need)return false;
    int cleared=0;
    for(int id:group.kids){
        const auto& child=world.ents[id];
        if(child.kind!=Ent::Spawn || child.actor || child.spawnCount<=0)continue;
        if(child.spawnTotal>0 && !child.spawnAlive && child.spawnDone>=child.spawnTotal)++cleared;
    }
    group.counter=cleared;
    if(cleared!=group.need)return false;
    LOGI("spawn group: %s OnAllKilled (%d/%d)",group.name.c_str(),cleared,group.need);
    return true;
}
