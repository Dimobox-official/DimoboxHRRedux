// PC-only smoke diagnostic. Every point is reached by integrating a branch of the
// normal Player controls. Never tick scripts, move the live player, open gates,
// remove colliders, or place a player at a target. All queries see the spawn snapshot.
#ifdef HR_PC
#include <queue>
#include <tuple>
namespace scene_audit { static void quoted(std::ostream&,const std::string&); }
namespace route_audit {
using Clock = std::chrono::steady_clock;
constexpr float tick=1.f/30.f;
static float sq(float x) { return x*x; }
static float xy(const float* a,const float* b) { return sqrtf(sq(a[0]-b[0])+sq(a[1]-b[1])); }
static float distance(const float* a,const float* b) { return sqrtf(sq(a[0]-b[0])+sq(a[1]-b[1])+sq(a[2]-b[2])); }
static void point(std::ostream& out,const float* p) { out<<"["<<p[0]<<","<<p[1]<<","<<p[2]<<"]"; }

// raycast writes these diagnostic fields even on a const Collision.
struct PreserveRay {
    const Collision& c;
    int box,owner,tag;
    float normal[3];
    explicit PreserveRay(const Collision& col):c(col),box(c.lastBox),owner(c.lastOwner),tag(c.lastTag) {
        memcpy(normal,c.hitN,sizeof normal);
    }
    ~PreserveRay() {
        c.lastBox=box; c.lastOwner=owner; c.lastTag=tag;
        memcpy(c.hitN,normal,sizeof normal);
    }
};
struct Input { float x=0,y=0; int frames=0; bool jump=false; };
struct Node {
    Player body;
    int parent=-1;
    Input input;
    float travel=0, ascent=0;
    int steps=0,jumps=0;
    bool expanded=false;
};
enum Type { Checkpoint, Panel, Trigger, Station, Stairs, TypeCount };
const char* const kinds[TypeCount]={"checkpoint_volume","button","trigger","terminal","stair_support"};
struct Goal {
    int id=-1,save=-1,nearest=0,reached=-1;
    Type type=Trigger;
    float center[3]={},inverse[16]={},radius=0,best=1e30f;
};
static bool inside(const Ent& e,const Goal& g,const float* feet) {
    const float* inv=g.inverse;
    float p[3];
    for(int k=0;k<3;++k) p[k]=inv[12+k]+inv[k]*feet[0]+inv[4+k]*feet[1]+inv[8+k]*(feet[2]+.5f);
    if(p[2]<-1.f || p[2]>e.height+.5f) return false;
    bool hit=false;
    const size_t n=e.poly.size()/2;
    for(size_t a=0,b=n-1;a<n;b=a++) {
        const float *u=&e.poly[2*a],*v=&e.poly[2*b];
        if((u[1]>p[1])!=(v[1]>p[1]) && p[0]<(v[0]-u[0])*(p[1]-u[1])/(v[1]-u[1])+u[0]) hit=!hit;
    }
    return hit;
}
static std::vector<Goal> goals(const App& a) {
    const World& w=a.world;
    std::vector<Goal> list;
    for(int id=0;id<int(w.ents.size());id++) {
        const Ent& e=w.ents[id];
        if(!e.active || e.destroyed) continue;
        Goal g; g.id=id; memcpy(g.center,e.m+12,12);
        if(e.kind==Ent::Button || e.upgradeMachine) {
            if(e.locked || e.unusable || e.useCd>0) continue;
            g.type=e.upgradeMachine?Station:Panel;
            if(!e.liftButton && e.chain.find("button_panel_02_a_useable")==std::string::npos &&
               e.chain.find("button_panel_03_a_useable")==std::string::npos)
                for(int k=0;k<3;++k) g.center[k]+=1.3f*e.m[8+k];
            for(int kid:e.kids) {
                const Ent& c=w.ents[kid];
                if((e.upgradeMachine && c.name=="upgrade_000") || (e.liftButton && c.name=="green") ||
                   c.name.rfind("animatix_env_button_enabled",0)==0) { memcpy(g.center,c.m+12,12);break; }
            }
        } else if(e.kind==Ent::Trigger && e.poly.size()>=6) {
            auto it=e.ev.find("OnEnter");
            if(it==e.ev.end() || it->second.empty() || !mat4Inverse(e.m,g.inverse)) continue;
            for(const auto& action:it->second) {
                if(!action.func.empty() && action.func.rfind("Activate(",0)!=0) continue;
                int dest=w.find(id,action.obj);
                if(dest>=0 && !w.ents[dest].destroyed && w.ents[dest].chain.find("script_save_game|")!=std::string::npos) {
                    g.type=Checkpoint; g.save=dest; break;
                }
            }
            float x=0,y=0;
            int n=int(e.poly.size()/2);
            for(int i=0;i<n;++i){x+=e.poly[2*i]; y+=e.poly[2*i+1];}
            for(int k=0;k<3;++k) g.center[k]+=e.m[k]*x/n+e.m[4+k]*y/n;
            for(int i=0;i<n;++i) {
                float dx=e.poly[2*i]-x/n,dy=e.poly[2*i+1]-y/n;
                g.radius=std::max(g.radius,std::hypot(dx*e.m[0]+dy*e.m[4],dx*e.m[1]+dy*e.m[5]));
            }
            g.radius+=1+e.height*std::hypot(e.m[8],e.m[9]);
        } else if(e.kind==Ent::Blocker && e.name.rfind("blocker_poch",0)==0 && a.level->col.boxOn(e.box)) {
            g.type=Stairs;
            a.level->col.boxCenter(e.box,g.center);
            float ext[3]={},axis[3]={};
            a.level->col.boxExt(e.box,ext,axis);
            g.radius=1+ext[0]+ext[1]+ext[2];
        } else continue;
        list.push_back(g);
    }
    std::stable_sort(list.begin(),list.end(),[&](const Goal& x,const Goal& y){
        return distance(x.center,a.player.pos)<distance(y.center,a.player.pos);
    });
    return list;
}
struct Hit { float d=-1; int box=-1,owner=-1,entity=-1; };
static Hit ray(const App& a,const float* o,const float* dir,float maxD) {
    const auto& c=a.level->col;
    Hit h; float t;
    if(!c.raycast(o,dir,maxD,t)) return h;
    h.d=t; h.box=c.lastBox; h.owner=c.lastOwner;
    if(h.box>=0) h.entity=a.game.physEntByBox(h.box);
    if(h.entity<0 && (h.box>=0 || h.owner>0)) for(int i=0;i<int(a.world.ents.size());++i) {
        const Ent& e=a.world.ents[i];
        if((h.box>=0 && e.box==h.box) || (h.owner>0 && e.inst==h.owner)) { h.entity=i;break; }
    }
    return h;
}
static void obstacle(std::ostream& out,const App& a,const Hit& h) {
    if(h.d<0) { out<<"null"; return; }
    out<<"{\"m\":"<<h.d<<",\"box\":"<<h.box<<",\"instance\":"<<h.owner<<",\"id\":"<<h.entity;
    if(h.entity>=0 && h.entity<int(a.world.ents.size())) { out<<",\"name\":";scene_audit::quoted(out,a.world.ents[h.entity].name); }
    else if(h.owner>=0) { out<<",\"model\":";scene_audit::quoted(out,a.level->instPath(h.owner)); }
    out<<"}";
}
static bool usable(const App& a,const Goal& g,const Player& p) {
    float eye[]={p.pos[0],p.pos[1],p.pos[2]+Player::eye};
    float d=distance(eye,g.center);
    if(d>2.65f || d<.001f) return false;
    float aim[3];
    for(int i=0;i<3;++i) aim[i]=(g.center[i]-eye[i])/d;
    if(a.world.usable(eye,aim)!=g.id) return false;
    Hit h=ray(a,eye,aim,std::max(.01f,d-.1f));
    if(h.d<0) return true;
    // The terminal face and the switch housing are valid first hits.
    for(int id=h.entity;id>=0;id=a.world.ents[id].parent) if(id==g.id) return true;
    return false;
}
struct Frontier {
    int target=-1;
    std::priority_queue<std::pair<float,int>> queue;
};
static void audit(const App& a) {
    if(!a.level || !a.app || !a.app->activity || !a.app->activity->internalDataPath ||
       a.fly || getenv("HR_TPPOS") || getenv("HR_TPENT")) {
        LOGI("route test: skipped, requires ordinary level spawn"); return;
    }
    const auto started=Clock::now();
    int ms=2000;
    if(const char* limit=getenv("HR_ROUTE_MS")) ms=std::max(200,std::min(30000,atoi(limit)));
    auto elapsed=[&](){return (int)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count();};
    auto expired=[&](){return elapsed()>=ms*9/10;};
    // low3 and low3b both load level_majkel.rhm, so a mesh basename
    // would overwrite the preceding chapter's replay.
    std::string map=(a.levelIdx>=0 && a.levelIdx<int(a.levels.size())) ?
        hr::chapterId(a.levels[a.levelIdx]) : std::string();
    if(map.empty()) {
        map=a.level->instPath(0);
        map=map.substr(map.find_last_of("/\\")+1);
        if(auto pos=map.rfind('.');pos!=std::string::npos) map.resize(pos);
    }
    for(char& c:map) if(!std::isalnum((unsigned char)c) && c!='-') c='_';
    const std::string path=std::string(a.app->activity->internalDataPath)+"/route_"+map+".jsonl";
    std::ostringstream out;
    out.precision(9);
    out<<"{\"record\":\"start\",\"map\":\""<<map<<"\",\"snapshot\":\"no_script_updates\",\"dt\":"<<tick
       <<",\"budget_ms\":"<<ms<<",\"feet\":";point(out,a.player.pos);
    out<<",\"velocity\":";point(out,a.player.vel);
    out<<",\"on_ground\":"<<a.player.onGround<<",\"run\":true,\"input_order\":[\"x\",\"y\",\"frames\",\"jump_first_frame\"]}\n";
    const auto& col=a.level->col;
    PreserveRay preserve(col);
    auto targets=goals(a);
    std::vector<Frontier> fronts(1);
    int aimed[TypeCount]={};
    for(int i=0;i<int(targets.size());++i) {
        auto type=targets[i].type;
        if(aimed[type]++<(type==Panel || type==Checkpoint?3:2)) fronts.push_back(Frontier{i,{}});
    }
    std::vector<Node> nodes;
    nodes.reserve(8192);
    using Cell=std::tuple<int,int,int>;
    auto cell=[](const float* p){
        return Cell{int(floorf(p[0]/1.1f)),int(floorf(p[1]/1.1f)),int(floorf(p[2]/.85f))};
    };
    std::set<Cell> visited;
    int attempts=0,falling=0,stuck=0,radial=0,exits=0,far=0,peak=0,stairs=0,frames=0;
    float extent=0,highest=a.player.pos[2],lowest=highest;
    auto insert=[&](const Node& n) {
        const float* p=n.body.pos;
        const int id=int(nodes.size());
        nodes.push_back(n);
        const float radius=xy(p,a.player.pos);
        if(radius>extent) {extent=radius;far=id;}
        if(p[2]>highest) {highest=p[2];peak=id;}
        lowest=std::min(lowest,p[2]);
        if(n.steps>nodes[stairs].steps) stairs=id;
        for(auto& g:targets) {
            if(g.reached>=0) continue;
            const float dist=distance(p,g.center);
            if(dist<g.best) {g.best=dist;g.nearest=id;}
            if(xy(p,g.center)>g.radius+3) continue;
            const Ent& e=a.world.ents[g.id];
            bool hit=false;
            if(g.type==Panel || g.type==Station) hit=usable(a,g,n.body);
            else if(g.type==Stairs) hit=col.boxUnder(p[0],p[1],p[2]+.16f,p[2]-.16f)==e.box;
            else hit=inside(e,g,p);
            if(hit) g.reached=id;
        }
        for(auto& f:fronts) {
            float reward=f.target<0 ? radius : -distance(p,targets[f.target].center);
            f.queue.emplace(reward-.32f*n.travel-.8f*n.jumps,id);
        }
        visited.insert(cell(p));
    };
    Node root;
    root.body=a.player;
    const float stop[2]={};
    for(int i=0;i<60;++i) {
        root.body.update(col,tick,stop,true,false);
        ++root.input.frames; ++frames;
        if(root.body.onGround || expired()) break;
    }
    const bool supported=root.body.onGround && std::isfinite(root.body.pos[2]);
    insert(root);
    nodes[0].expanded=true;
    auto advance=[&](int from,float x,float y,int count,bool jump,bool radialProbe) {
        ++attempts;
        Node n=nodes[from];
        n.parent=from; n.input={x,y,0,jump}; n.expanded=false;
        if(jump) ++n.jumps;
        const float wish[]={x,y};
        for(int i=0;i<count+24;++i) {
            if(i>=count && n.body.onGround) break;
            const Player prev=n.body;
            n.body.update(col,tick,wish,true,i==0 && jump);
            ++frames; ++n.input.frames;
            if(!std::isfinite(n.body.pos[0]+n.body.pos[1]+n.body.pos[2]) || n.body.pos[2]<a.level->bmin[2]-1) {
                ++falling; return -1;
            }
            n.travel+=xy(prev.pos,n.body.pos);
            float dz=n.body.pos[2]-prev.pos[2];
            if(prev.onGround && n.body.onGround && dz>.035f && dz<=.58f) { ++n.steps;n.ascent+=dz; }
            if(i>=2 && !(i%3) && expired()) return -1;
        }
        if(!n.body.onGround) {++falling; return -1;}
        const float progress=xy(n.body.pos,nodes[from].body.pos);
        if(progress<.38f) {++stuck;return -1;}
        const bool duplicate=visited.count(cell(n.body.pos))!=0;
        if(duplicate && !radialProbe) return -1;
        insert(n);
        if(duplicate) nodes.back().expanded=true;
        return int(nodes.size())-1;
    };
    // Probe high and low to separate a riser, a full-height obstruction and a drop.
    for(int i=0;supported && i<16 && !expired();++i) {
        float angle=i*.3926990817f+a.yaw;
        const float d[]={sinf(angle),cosf(angle),0};
        const auto* p=root.body.pos;
        int id=advance(0,d[0],d[1],9,false,true);
        float progress=id<0?0:xy(p,nodes[id].body.pos);
        ++radial;
        if(progress>=1.f) ++exits;
        out<<"{\"record\":\"start_probe\",\"dir\":";point(out,d);
        out<<",\"grounded_displacement_m\":"<<progress<<",\"rays\":[";
        for(float height:{.45f,1.35f}) {
            float o[]={p[0],p[1],p[2]+height};
            if(height>1) out<<",";
            obstacle(out,a,ray(a,o,d,4.f));
        }
        out<<"]}\n";
    }
    if(nodes.size()<4) nodes[0].expanded=false;
    int turn=0,deadEnds=0;
    while(supported && nodes.size()<8000 && !expired()) {
        int base=-1,goal=-1;
        for(int i=0;i<int(fronts.size());++i) {
            auto& f=fronts[(turn++)%fronts.size()];
            if(f.target>=0 && targets[f.target].reached>=0) continue;
            while(!f.queue.empty() && nodes[f.queue.top().second].expanded) f.queue.pop();
            if(f.queue.empty()) continue;
            base=f.queue.top().second;goal=f.target;
            break;
        }
        if(base<0) break;
        nodes[base].expanded=true;
        const Player here=nodes[base].body;
        const float* p=here.pos;
        const float* target=goal>=0 ? targets[goal].center : a.player.pos;
        float heading=atan2f(target[1]-p[1],target[0]-p[0])+(goal<0?3.14159265f:0);
        const int count=(!base || (goal>=0 && xy(p,target)<4.f))?5:9;
        int children=0;
        for(int offset:{0,-1,1,-2,2,-3,3,4}) {
            if(expired()) break;
            float theta=heading+offset*.7853981634f;
            float x=cosf(theta),y=sinf(theta);
            // Skip directions leading directly back to an already tested cell.
            float end[]={p[0]+x*(count-1.5f)*.3f+here.vel[0]*.05f,
                         p[1]+y*(count-1.5f)*.3f+here.vel[1]*.05f,p[2]};
            if(offset && visited.count(cell(end))) continue;
            if(advance(base,x,y,count,false,false)>=0) { ++children;continue; }
            if(offset==0 && !expired()) {
                // A failed straight approach may still be a legal jump. Never
                // infer a passage from a ray alone; require an actual landing.
                float o[]={p[0],p[1],p[2]+2.15f},dir[]={x,y,0},dist;
                if(!col.raycast(o,dir,1.8f,dist) && advance(base,x,y,18,true,false)>=0) ++children;
            }
        }
        if(!children && !expired()) ++deadEnds;
    }
    std::set<int> witnesses{far,peak,stairs};
    int found[TypeCount]={},total[TypeCount]={},bestByType[TypeCount]={};
    for(auto& g:targets) {
        ++total[g.type];
        if(g.reached>=0) {
            ++found[g.type];
            if(!bestByType[g.type]) { witnesses.insert(g.reached); bestByType[g.type]=1; }
        }
        const Ent& e=a.world.ents[g.id];
        const int node=g.reached<0?g.nearest:g.reached;
        const auto* p=nodes[node].body.pos;
        out<<"{\"record\":\"target\",\"kind\":\""<<kinds[g.type]<<"\",\"id\":"<<g.id<<",\"name\":";
        scene_audit::quoted(out,e.name);
        if(g.save>=0) {out<<",\"checkpoint\":";scene_audit::quoted(out,a.world.ents[g.save].name);}
        out<<",\"target\":";point(out,g.center);
        out<<",\"reached\":"<<(g.reached>=0?"true":"false")<<",\"node\":"<<node<<",\"feet\":";point(out,p);
        out<<",\"center_distance_m\":"<<distance(g.center,p)<<",\"walked_m\":"<<nodes[node].travel;
        if(g.type==Checkpoint || (g.reached<0 && (g.type==Panel || g.type==Station) && g.best<25.f)) {
            if(g.reached>=0) witnesses.insert(g.reached);
            else {
                float o[]={p[0],p[1],p[2]+Player::eye};
                float end[]={g.center[0],g.center[1],g.center[2]+(g.type==Checkpoint?1:0)};
                float d=distance(o,end);
                if(d>.15f) {
                    float dir[]={(end[0]-o[0])/d,(end[1]-o[1])/d,(end[2]-o[2])/d};
                    out<<",\"sight_obstruction\":";obstacle(out,a,ray(a,o,dir,d-.1f));
                }
            }
        }
        out<<"}\n";
    }
    // A witness is a replayable sequence of ordinary controls from the live
    // starting state. Re-simulate the farthest one to catch a broken parent chain.
    int replay=0;
    for(int id:witnesses) {
        std::vector<int> sequence;
        for(int i=id;i>=0;i=nodes[i].parent) sequence.push_back(i);
        std::reverse(sequence.begin(),sequence.end());
        out<<"{\"record\":\"witness\",\"node\":"<<id<<",\"feet\":";
        point(out,nodes[id].body.pos);
        out<<",\"walked_m\":"<<nodes[id].travel<<",\"grounded_rise_m\":"<<nodes[id].ascent
           <<",\"rise_frames\":"<<nodes[id].steps<<",\"jumps\":"<<nodes[id].jumps<<",\"input\":[";
        Player p=a.player;
        for(int i:sequence) {
            const Input& c=nodes[i].input;
            if(i) out<<",";
            out<<"["<<c.x<<","<<c.y<<","<<c.frames<<","<<int(c.jump)<<"]";
            if(id==far) {
                float wish[]={c.x,c.y};
                for(int k=0;k<c.frames;k++) p.update(col,tick,wish,true,k==0 && c.jump);
            }
        }
        if(id==far) replay=p.onGround && distance(p.pos,nodes[id].body.pos)<.001f;
        out<<"]}\n";
    }
    const char* status=!supported?"NO_SUPPORT":!replay?"REPLAY_FAILED":extent<2?"LIMITED_START":"MOVED";
    const auto& last=nodes[far];
    const int elapsedMs=elapsed();
    out<<"{\"record\":\"summary\",\"status\":\""<<status<<"\",\"scope\":\"spawn_collision_only\","
       <<"\"supported\":"<<supported<<",\"replay\":"<<replay<<",\"nodes\":"<<nodes.size()<<",\"frames\":"<<frames
       <<",\"attempts\":"<<attempts<<",\"failed_to_land\":"<<falling<<",\"stalled\":"<<stuck<<",\"unexpanded_exits\":"<<deadEnds
       <<",\"start_probes\":"<<radial<<",\"free_directions\":"<<exits<<",\"max_xy_m\":"<<extent
       <<",\"farthest_node\":"<<far<<",\"walked_m\":"<<last.travel<<",\"max_rise_frames\":"<<nodes[stairs].steps
       <<",\"min_z\":"<<lowest<<",\"max_z\":"<<highest<<",\"elapsed_ms\":"<<elapsedMs<<",\"budget_hit\":"<<expired();
    for(int i=0;i<TypeCount;i++) out<<",\""<<kinds[i]<<"\":{\"reached\":"<<found[i]<<",\"active\":"<<total[i]<<"}";
    out<<"}\n";
    bool saved=false;
    if(FILE* file=fopen(path.c_str(),"wb")) {
        const auto text=out.str();
        saved=fwrite(text.data(),1,text.size(),file)==text.size();
        if(fclose(file)!=0) saved=false;
    }
    LOGI("route test: map=%s status=%s probes=%d/%d nodes=%d max_xy_m=%.2f walked_m=%.2f far=%.2f,%.2f,%.2f z=%.2f..%.2f rise_frames=%d stairs=%d/%d buttons=%d/%d terminals=%d/%d triggers=%d/%d save_volumes=%d/%d replay=%d ms=%d saved=%d",
        map.c_str(),status,exits,radial,int(nodes.size()),extent,last.travel,last.body.pos[0],last.body.pos[1],last.body.pos[2],
        lowest,highest,nodes[stairs].steps,found[Stairs],total[Stairs],found[Panel],total[Panel],found[Station],total[Station],
        found[Trigger],total[Trigger],found[Checkpoint],total[Checkpoint],replay,elapsedMs,int(saved));
}
}
static void pathTest(const App& a) { route_audit::audit(a); }
#endif
