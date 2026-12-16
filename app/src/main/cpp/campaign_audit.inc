// PC smoke test. Conservative potential reachability, not a gameplay replay.
// A vertex represents an event on one concrete object. A target name alone
// cannot make an exit reachable: Deactivate, FireEvent and Activate differ.
// Runtime inputs (walking through an enabled volume, using a button,
// destroying a prop or clearing a spawned group) are assumed possible.
#ifdef HR_PC
namespace {
struct RouteGraph {
    const App& a;
    const World& w;
    const std::string map;
    struct Vertex {
        int owner;
        std::string event;
        std::vector<int> edges;
        int previous=-2,need=1,hits=0;
    };
    std::map<std::pair<int,std::string>,int> ids;
    std::vector<Vertex> nodes;
    std::vector<int> queue;
    std::vector<std::pair<int,std::string>> unresolved;
    std::set<int> spawners;
    int links=0,scripts=0,starts=0,triggers=0,invalid=0,noFloor=0;
    int detailCount=0,liftWarnings=0,volumeWarnings=0;
    explicit RouteGraph(const App& app):a(app),w(a.world),map(hr::chapterId(a.levels[a.levelIdx])){
        for(const auto& s:a.game.spawnDefs)if(s.ent>=0)spawners.insert(s.ent);
#ifdef HR_CAMPAIGN_BOSS
        if(Checkpoint::bossEntity>=0)spawners.insert(Checkpoint::bossEntity);
#endif
    }
    int id(int owner,const std::string& evt){
        auto it=ids.emplace(std::make_pair(owner,evt),int(nodes.size()));
        if(it.second) nodes.push_back(Vertex{owner,evt,{}});
        return it.first->second;
    }
    bool live(int owner,const std::string& evt) const {
        const auto it=ids.find({owner,evt});
        return it!=ids.end()&&nodes[it->second].previous!=-2;
    }
    void edge(int src,int target,const std::string& evt){
        if(target<0||target>=int(w.ents.size()))return;
        int dst=id(target,evt);
        nodes[src].edges.push_back(dst);
    }
    void seed(int node){
        if(nodes[node].previous!=-2)return;
        nodes[node].previous=-1;queue.push_back(node);
    }
    void report(int i,const std::string& reason){
        if(detailCount++>=32)return;
        const Ent& e=w.ents[i];
        LOGI("route-detail: map=%s id=%d name=%s type=%s xyz=%.2f,%.2f,%.2f %s",
             map.c_str(),i,e.name.c_str(),e.ext.c_str(),e.m[12],e.m[13],e.m[14],reason.c_str());
    }
    bool lift(int from,int src,const std::string& path){
        const auto dot=path.rfind('.');
        const std::string cmd=path.substr(dot==std::string::npos?0:dot+1);
        if(cmd!="on_arrive"&&cmd!="on_activate"&&cmd!="on_door_closed"&&cmd!="forcegoup"&&cmd!="forcegodown")return false;
        int owner=from;
        if(dot!=std::string::npos&&path.substr(0,dot).find_first_not_of('.')!=std::string::npos)
            owner=w.find(from,path.substr(0,dot));
        for(int k=0;k<6&&owner>=0;k++,owner=w.ents[owner].parent){
            if(w.ents[owner].kind==Ent::Lift){edge(src,owner,cmd);return true;}
        }
        return false;
    }
    static std::string quoted(const std::string& f){
        size_t q=f.find('"'),end=q==std::string::npos?q:f.find('"',q+1);
        return end==std::string::npos?"":f.substr(q+1,end-q-1);
    }
    void action(int i,int src,const EntAct& act,bool script){
        const Ent& e=w.ents[i];
        int t=w.find(script&&e.parent>=0?e.parent:i,act.obj);
        if(t<0&&script)t=w.find(i,act.obj);
        std::string f=act.func;
        f.erase(0,f.find_first_not_of(" \t\r\n"));
        if(f.rfind("AddObjectEvent(",0)==0)f=quoted(f);
        const auto command=f.substr(0,f.find('('));
        const bool on=f.empty()||command=="Activate"||command=="ActivateForTime"||command=="ActivateIfParentActivated";
        if(t<0){
            if(!script&&on&&lift(i,src,act.obj))return;
            unresolved.emplace_back(src,act.obj);
            return;
        }
        if(script&&t==i)return;
        links++;
        if(on||command=="GoTo")edge(src,t,"activate");
        if(command=="Deactivate"||command=="ActivateForTime")edge(src,t,"OnDeactivate");
        else if(command=="Use")edge(src,t,"OnUse");
        else if(command=="SetUseable"&&f.find("false")==std::string::npos)edge(src,t,"usable");
        else if(command=="FireEvent")edge(src,t,quoted(f));
        else if(command=="DestroySelf")edge(src,t,"OnDestroy");
        else if(command=="ApplyDamage")edge(src,t,"damage");
        else if(command=="ActivateChildrenOfType"&&f.find("ANIMPATH")!=std::string::npos){
            auto children=w.ents[t].kids;
            while(!children.empty()){
                int child=children.back();children.pop_back();
                const auto& c=w.ents[child];
                if(c.kind==Ent::Animpath)edge(src,child,"activate");
                children.insert(children.end(),c.kids.begin(),c.kids.end());
            }
        }
    }
    bool floor(float x,float y,float top,float bottom) const {
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(top)||!std::isfinite(bottom))return false;
        float z,n;
        const auto& c=a.level->col;
        return c.groundBelow(x,y,top,bottom,z,n)||c.boxUnder(x,y,top,bottom)>=0;
    }
    bool volume(int i){
        const auto& e=w.ents[i];
        const size_t n=e.poly.size()/2;
        float cx=0,cy=0,area=0;
        for(size_t j=0;j<n;j++){
            const size_t k=(j+1)%n;
            float x=e.poly[j*2],y=e.poly[j*2+1];
            cx+=x;cy+=y;area+=x*e.poly[k*2+1]-y*e.poly[k*2];
        }
        if(n<3||!std::isfinite(area)||std::abs(area)<1.e-6f||!std::isfinite(e.height)||e.height< -1.5f){
            ++invalid;report(i,"degenerate-trigger");return false;
        }
        cx/=float(n);cy/=float(n);
        // Probe the centroid plus up to eight inward samples. Suspended lift
        // volumes and drop shafts can legitimately have no static floor.
        auto hit=[&](float x,float y){
            const auto m=e.m;
            const float z=m[14]+x*m[2]+y*m[6];
            return floor(m[12]+x*m[0]+y*m[4],m[13]+x*m[1]+y*m[5],z+std::max(1.f,e.height),z-2.f);
        };
        bool support=hit(cx,cy);
        for(size_t j=0;!support&&j<n;j+=(n+7)/8)
            support=hit(cx*.2f+e.poly[2*j]*.8f,cy*.2f+e.poly[2*j+1]*.8f);
        if(!support){
            ++noFloor;
            if(volumeWarnings++<3)report(i,"trigger-no-sampled-floor");
        }
        if(!e.liftFrom.empty()||!e.liftTo.empty()){
            int u=w.find(i,e.liftFrom),v=w.find(i,e.liftTo);
            if(u<0||v<0||u==v||w.ents[u].kind!=Ent::Lift||w.ents[v].kind!=Ent::Lift){
                ++liftWarnings;report(i,"missing-lift-transfer");
            }
        }
        return true;
    }
    void object(int i){
        const Ent& e=w.ents[i];
        for(const auto& ev:e.ev){
            int event=id(i,ev.first);
            if(e.name=="level"&&ev.first=="OnLevelStarted"){seed(event);++starts;}
            for(const auto& act:ev.second)action(i,event,act,false);
        }
        const bool liftAction=e.name=="on_arrive"||e.name=="on_activate"||e.name=="on_door_closed"||
                              e.name=="forcegoup"||e.name=="forcegodown";
        if(e.ev.empty()&&!e.script&&!liftAction&&e.kind==Ent::Generic&&e.extra.empty()&&e.outro.empty()&&
           e.chain.find("script_save_game")==std::string::npos&&e.ext!="script_save_game")return;
        int on=id(i,"activate");
        if(liftAction&&lift(i,on,e.name))return;
        if(e.script){
            ++scripts;
            for(const auto& act:e.sacts)action(i,on,act,true);
        }
        if(e.extra=="level_completed"&&e.next.empty()&&!e.outro.empty()){
            int target=w.find(i,e.outro);
            if(target<0||target==i)unresolved.emplace_back(on,e.outro);
            else edge(on,target,"activate");
        }
        if(e.destroyed)return;
        if(e.ext=="script_save_game"||e.chain.find("script_save_game|")!=std::string::npos){
            edge(on,i,"OnPostSave");edge(on,i,"OnDestroy");return;
        }
        if(e.ext=="script_lookat_activation_point"&&e.ev.count("OnAppear")){
#ifdef HR_CAMPAIGN_BOSS
            const auto& looks=Checkpoint::lookTargets;
            if(std::find(looks.begin(),looks.end(),i)!=looks.end()){
                if(e.active)seed(on);
                edge(on,i,"OnAppear");
            }
#endif
        }
        if(e.script)return;
        if(e.kind!=Ent::Counter&&e.kind!=Ent::Spawn)edge(on,i,"OnActivate");
        if(e.story&&!e.storyLook){
            if(e.storyKind==1)edge(on,i,"OnMessageShown");
            if(e.storyKind==2)edge(on,i,"OnBriefingEnd");
            if(e.chain.find("script_subtitle")!=std::string::npos)edge(on,i,"OnSubtitleEnd");
        }
        switch(e.kind){
        case Ent::Trigger:{
            // Lighting/atmosphere volumes share a base class with triggers.
            // A global area_start without transitions need not have a polygon.
            if(e.ext=="areamodifiervolume"&&!e.ev.count("OnEnter")&&!e.ev.count("OnLeave"))break;
            ++triggers;
            if(!volume(i))break;
            int enabled=id(i,"enabled");if(e.active)seed(enabled);
            edge(on,i,"enabled");edge(enabled,i,"OnEnter");edge(enabled,i,"OnLeave");
            if(e.once)edge(enabled,i,"OnDeactivate");
            break;
        }
        case Ent::Button:{
            int ready=id(i,"usable");
            if(e.active&&!e.unusable&&!e.used&&!e.buttonDisabled)seed(ready);
            edge(on,i,"usable");edge(on,i,"OnButtonEnable");
            edge(ready,i,"OnUse");edge(id(i,"OnUse"),i,"OnButtonDisable");
            break;
        }
        case Ent::Counter:
            nodes[on].need=std::max(1,e.need-e.counter);
            edge(on,i,"OnCounterHit");
            break;
        case Ent::Spawn:
            if(e.spawnAlive>0||e.spawnTotal>0)seed(on);
            if(!e.actor&&spawners.count(i)){
                edge(on,i,"OnChildrenSpawn");edge(on,i,"OnChildrenDeath");edge(on,i,"OnRatioKilled");
            }
            break;
        case Ent::Phys:{
            int damaged=id(i,"damage");
            if(e.phys>=0&&e.visible)seed(damaged);
            for(const char* ev:{"OnBreak","OnExplode","OnDamage","OnStartBurning"})edge(damaged,i,ev);
            break;
        }
        case Ent::Animpath:
            if(e.t>=0)seed(on);
            if(!e.T.empty()){
                if(e.startEvents)edge(on,i,"OnPathStarted");
                if(!e.loop||e.goal>=0)edge(on,i,"OnPathCompleted");
            }
            break;
        case Ent::Lift:{
            const int path=w.find(i,"."+e.liftPath);
            if(path<0||w.ents[path].kind!=Ent::Animpath||w.ents[path].T.empty()){
                ++liftWarnings;report(i,"missing-lift-path");break;
            }
            for(const char* cmd:{"on_activate","on_door_closed","forcegoup","forcegodown"}){
                int request=id(i,cmd);
                edge(request,path,"activate");edge(request,i,"OnLiftStage0");edge(request,i,"OnLiftStage1");
            }
            int arrive=id(i,"on_arrive");
            edge(arrive,i,"OnLiftArrive0");edge(arrive,i,"OnLiftArrive1");
            edge(arrive,w.find(i,".mesh.button"),"OnButtonEnable");
            break;
        }
        default:break;
        }
    }

    void door(const World::Door& d){
        if(d.owner<0||d.controller<0)return;
        int enabled=id(d.owner,"enabled"),request=id(d.owner,"request"),opened=id(d.owner,"OnOpen");
        nodes[opened].need=2;
        if(w.ents[d.owner].active)seed(enabled);
        if(d.open)seed(opened);
        if(w.ents[d.controller].active)seed(request);
        edge(id(d.owner,"activate"),d.owner,"enabled");
        edge(id(d.controller,"activate"),d.owner,"request");
        if(d.area>=0)edge(id(d.area,"OnEnter"),d.owner,"request");
        edge(enabled,d.owner,"OnOpen");edge(request,d.owner,"OnOpen");
        edge(opened,d.owner,"OnClose");
        for(int k=0;k<2;k++){
            edge(enabled,d.button[k],"usable");
            edge(opened,d.openPath[k],"activate");
            edge(id(d.owner,"OnClose"),d.closePath[k],"activate");
        }
    }
    void traverse(){
        for(size_t h=0;h<queue.size();++h){
            int src=queue[h];
            for(int t:nodes[src].edges){
                auto& n=nodes[t];
                if(++n.hits>=n.need&&n.previous==-2){
                    n.previous=src;queue.push_back(t);
                }
            }
        }
    }
    std::string path(int i){
        std::string result;
        for(int n=id(i,"activate");n>=0;n=nodes[n].previous){
            const auto& v=nodes[n];
            result="#"+std::to_string(v.owner)+"."+v.event+(result.empty()?"":" > ")+result;
            if(result.size()>650){result="... "+result;break;}
        }
        return result;
    }
    void run(){
        const int chapter=hr::chapterIndex(map);
        if(chapter>=hr::chapterCount){LOGI("route: map=%s status=SKIP",map.c_str());return;}
        const float* p=a.player.pos;
        bool ground=floor(p[0],p[1],p[2]+.8f,p[2]-5.f);
        for(int i=0;i<int(w.ents.size());i++)object(i);
        for(const auto& d:w.doors)door(d);
        traverse();
        int exits=0,reached=0,transitions=0,saves=0,reachableSaves=0,openable=0;
        int orphan=0,blockedCounters=0,missingLive=0,buttons=0,usable=0;
        for(int i=0;i<int(w.ents.size());++i){
            const auto& e=w.ents[i];
            if(e.extra=="level_completed"){
                ++exits;
                const bool found=live(i,"activate")&&!e.destroyed;
                std::string next=e.next;
                if(next.empty()&&!e.outro.empty()){
                    int t=w.find(i,e.outro);
                    if(t>=0&&w.ents[t].extra=="level_completed")next=w.ents[t].next;
                }
                if(next.empty())next=chapter+1<hr::chapterCount?hr::chapterIds[chapter+1]:"_quit";
                const bool valid=next=="_quit"||std::any_of(a.levels.begin(),a.levels.end(),[&](const std::string& l){
                    return hr::chapterId(l)==next&&map!=next;
                });
                reached+=found;transitions+=found&&valid;
                LOGI("route-exit: map=%s id=%d name=%s reachable=%d next=%s found=%d path=%s",
                     map.c_str(),i,e.name.c_str(),found,next.c_str(),valid,found?path(i).c_str():"-");
                if(!found||!valid)report(i,found?"next-map-missing":"exit-no-event-path");
            }
            if(e.ext=="script_save_game"||e.chain.find("script_save_game|")!=std::string::npos){
                ++saves;
                if(live(i,"activate")||e.destroyed)++reachableSaves;
                else report(i,"save-no-event-path");
            }
            if(e.kind==Ent::Button){
                ++buttons;usable+=live(i,"OnUse");
            }
            if(e.kind==Ent::Trigger&&!e.destroyed&&!e.active&&!live(i,"enabled")&&e.ev.count("OnEnter")){
                if(++orphan<=4)report(i,"inactive-trigger-no-enable-path");
            }
            if(e.kind==Ent::Counter&&e.ev.count("OnCounterHit")){
                const auto& n=nodes[id(i,"activate")];
                if(n.hits<n.need){
                    if(++blockedCounters<=4)
                        report(i,"counter-links="+std::to_string(n.hits)+" required="+std::to_string(n.need));
                }
            }
        }
        for(const auto& d:w.doors){
            if(live(d.owner,"OnOpen"))++openable;
            else if(d.owner>=0)report(d.owner,"door-no-open-path");
        }
        for(const auto& item:unresolved){
            const auto& n=nodes[item.first];
            if(n.previous==-2)continue;
            if(++missingLive<=6)report(n.owner,n.event+" missing="+item.second);
        }
        const char* status=!exits?"NO_EXIT":!reached?"NO_PATH":!transitions?"BAD_TARGET":"LINKED";
        LOGI("route: map=%s status=%s start=%.2f,%.2f,%.2f ground=%d startEvents=%d exits=%d/%d transitions=%d saves=%d/%d doors=%d/%zu buttons=%d/%d triggers=%d orphan=%d malformed=%d noFloor=%d liftIssues=%d counterShort=%d scripts=%d links=%d missingLive=%d missing=%zu nodes=%zu/%zu",
             map.c_str(),status,p[0],p[1],p[2],ground,starts,reached,exits,transitions,reachableSaves,saves,
             openable,w.doors.size(),usable,buttons,triggers,orphan,invalid,noFloor,liftWarnings,blockedCounters,
             scripts,links,missingLive,unresolved.size(),queue.size(),nodes.size());
    }
};
}
static void campaignAudit(const App& a){
    if(!a.level||a.levelIdx<0||a.levelIdx>=int(a.levels.size())){
        LOGI("route: map=? status=NOT_LOADED");return;
    }
    RouteGraph(a).run();
#ifdef HR_CAMPAIGN_BOSS
    Checkpoint::testBoss(a);
#endif
}
#endif
