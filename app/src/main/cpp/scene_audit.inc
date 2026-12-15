// Read-only snapshot after World::build/start. Axes and IDs are native to this map load.
namespace scene_audit {
static void quoted(std::ostream& out, const std::string& s) {
    out << '"';
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i++];
        if (c == '"' || c == '\\') out << '\\' << char(c);
        else if (c < 32) {
            const char* hex = "0123456789abcdef";
            out << "\\u00" << hex[c>>4] << hex[c&15];
        } else if (c < 128) {
            size_t start=i-1;
            while (i<s.size() && (unsigned char)s[i]>=32 && (unsigned char)s[i]<128 && s[i]!='"' && s[i]!='\\') ++i;
            out.write(s.data()+start,i-start);
        }
        else {
            // Game strings may contain bytes from legacy encodings. Never emit invalid UTF-8.
            size_t n = c < 194 || c > 244 ? 0 : c < 224 ? 1 : c < 240 ? 2 : 3;
            bool ok = n && i+n <= s.size();
            for (size_t j=0; ok && j<n; ++j) ok = (s[i+j]&192)==128;
            if (ok) {
                unsigned char t=s[i];
                ok = !(c==224 && t<160) && !(c==237 && t>=160) && !(c==240 && t<144) && !(c==244 && t>=144);
            }
            if (ok) { out.write(s.data()+i-1,n+1); i+=n; }
            else out << "\\ufffd";
        }
    }
    out << '"';
}
struct Hit {
    float distance = -1;
    int inst = -1, box = -1;
    float dir[3] = {};
    void save(const Collision& c, float t, const float* d) {
        distance=t; inst=c.lastOwner; box=c.lastBox; memcpy(dir,d,sizeof(dir));
    }
};
}

static void exportSceneAudit(App& a, const std::string& mapPath) {
    if (!a.level || !a.app || !a.app->activity || !a.app->activity->internalDataPath) return;
    auto before = std::chrono::steady_clock::now();
    const auto epoch = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string key = mapPath.substr(mapPath.find_last_of("/\\")+1,60);
    for (char& ch : key) if (!std::isalnum((unsigned char)ch) && ch!='-') ch='_';
    static unsigned serial=0;
    const std::string path=std::string(a.app->activity->internalDataPath)+"/scene_"+key+"_"+
        std::to_string(epoch)+"_"+std::to_string(++serial)+".jsonl";
    FILE* f=fopen(path.c_str(),"wb");
    if (!f) { LOGI("scene audit: cannot write %s",path.c_str()); return; }
    std::vector<char> writeBuffer(128*1024);
    setvbuf(f,writeBuffer.data(),_IOFBF,writeBuffer.size());
    Level& L=*a.level;
    Collision& C=L.col;
    const World& W=a.world;
    const int count=(int)W.ents.size(), instances=(int)L.propCount()+1;
    std::vector<int> tris(instances), physBox(count,-1), pickup(count,-1);
    for (const auto& k : a.pickups) if (k.ent>=0 && k.ent<count) pickup[k.ent]=k.inst;
    std::vector<const SkinPropInfo*> skin(count,nullptr);
    for (const auto& k : a.skinProps) if (k.ent>=0 && k.ent<count) skin[k.ent]=&k;
    for (int owner : C.auditOwners()) if (owner>=0 && owner<instances) ++tris[owner];
    if (a.gameOk) for (int b=0;b<C.auditBoxCount();++b) {
        int owner=a.game.physEntByBox(b);
        if (owner>=0 && owner<count) physBox[owner]=b;
    }
    // Static decorations have no Ent::inst. Match exact, unique original transforms only.
    auto matrixKey=[](const float* m) { return std::string((const char*)m,16*sizeof(float)); };
    std::unordered_map<std::string,int> statics;
    for (int i=1;i<instances;++i) if (!L.instDyn(i)) {
        auto slot=statics.emplace(matrixKey(L.instM(i)),i);
        if (!slot.second) slot.first->second=-2;
    }
    const int prevBox=C.lastBox, prevTag=C.lastTag, prevOwner=C.lastOwner;
    float prevNormal[3]; memcpy(prevNormal,C.hitN,sizeof(prevNormal));
    std::ostringstream out;
    out.imbue(std::locale::classic()); out.precision(8); out << std::boolalpha;
    auto q=[&](const std::string& s){ scene_audit::quoted(out,s); };
    auto num=[&](float v){
        if (v==0.f) out.put('0');
        else if (v==1.f) out.put('1');
        else if (v==-1.f) out.write("-1",2);
        else if (std::isfinite(v)) out<<v;
        else out<<"null";
    };
    auto arr=[&](const float* v,int n) {
        out<<'['; for (int j=0;j<n;++j) { if (j) out<<','; num(v[j]); } out<<']';
    };
    auto words=[&](const auto& names) {
        out<<'['; bool comma=false;
        for (const auto& s:names) { if (comma) out<<','; q(s); comma=true; }
        out<<']';
    };
    auto ref=[&](int i) {
        if (i<0 || i>=count) out<<"null";
        else { out<<"{\"id\":"<<i<<",\"name\":"; q(W.ents[i].name); out<<'}'; }
    };
    auto line=[&](){
        out<<"}\n";
        const std::string s=out.str();
        fwrite(s.data(),1,s.size(),f);
        out.str(""); out.clear();
    };
    out<<"{\"record\":\"map\",\"map\":"; q(mapPath);
    out<<",\"epoch_us\":"<<epoch<<",\"entities\":"<<count<<",\"instances\":"<<instances
       <<",\"scripts_ok\":"<<a.scriptsOk<<",\"unknown_calls\":"<<W.unknownFuncs
       <<",\"units\":\"m\",\"up\":\"Z\",\"matrix\":\"column-major world, basis columns include scale\""
       <<",\"probe\":\"floor from centre down 30m, wall min of horizontal samples 5m, own collider skipped. Null = unknown or no qualifying hit. Gaps relative to world AABB. Hints are not attachment constraints.\"";
    line();
    static const char* kinds[]={"generic","animpath","blocker","button","barrier","trigger","physics","spawn","counter","lift"};
    // Scripts, effects and controls frequently share a transform. Reuse an exact
    // sample only for the same world point and ray set, with no masked collider.
    struct Probe { scene_audit::Hit down, wall; };
    std::unordered_map<std::string,Probe> probes;
    probes.reserve(count/2);
    int written=0, reused=0;
    for (int i=0;i<count && !ferror(f);++i) {
        const Ent& e=W.ents[i];
        int inst=e.inst>=0 ? e.inst : pickup[i];
        bool inferred=false;
        if (inst<0 && e.mesh && !skin[i]) {
            auto it=statics.find(matrixKey(e.m0));
            if (it!=statics.end() && it->second>=0) { inst=it->second; inferred=true; }
        }
        const bool got=inst>=0 && inst<instances, model=got || e.mesh || skin[i];
        const int nt=got ? tris[inst] : 0;
        const bool group=nt && C.auditGroupOn(inst), box=C.boxOn(e.box), phys=C.boxOn(physBox[i]);
        out<<"{\"record\":\"entity\",\"id\":"<<i<<",\"name\":"; q(e.name);
        out<<",\"kind\":"; q((unsigned)e.kind<sizeof(kinds)/sizeof(*kinds) ? kinds[e.kind] : "other");
        out<<",\"template\":"; q(e.ext); out<<",\"chain\":"; q(e.chain);
        out<<",\"position\":"; arr(e.m+12,3);
        out<<",\"matrix\":"; arr(e.m,16);
        if (memcmp(e.m0,e.m,sizeof(e.m))) { out<<",\"initial_matrix\":"; arr(e.m0,16); }
        out<<",\"parent\":"; ref(e.parent);
        out<<",\"children\":[";
        for (size_t j=0;j<e.kids.size();++j) { if (j) out<<','; ref(e.kids[j]); }
        out<<"],\"active\":"<<e.active<<",\"visible\":"<<e.visible<<",\"destroyed\":"<<e.destroyed
           <<",\"expected_mesh\":"<<e.wantMesh<<",\"has_model\":"<<model<<",\"model\":";
        if (got) q(L.instPath(inst)); else if (skin[i]) q(skin[i]->base); else out<<"null";
        out<<",\"instance\":"<<inst<<",\"instance_inferred\":"<<inferred;
        if (got) out<<",\"hidden\":"<<L.instHidden(inst);
        if (e.phys>=0 && e.phys<(int)a.physObjs.size()) out<<",\"pinned_initial\":"<<a.physObjs[e.phys].pinned;
        out<<",\"triangles\":"<<nt<<",\"group_on\":"<<group<<",\"box\":"<<e.box
           <<",\"box_on\":"<<box<<",\"physics_box\":"<<physBox[i]<<",\"physics_box_on\":"<<phys
           <<",\"has_collider\":";
        bool uncertain=e.mesh && !got && !skin[i];
        if (uncertain && !box && !phys) out<<"null"; else out<<(box || phys || group);
        float lo[3],hi[3],center[3],half[3]={},mn[3],mx[3];
        bool bounds=got && L.instModelBox(inst,lo,hi);
        if (!bounds && e.kind==Ent::Blocker) {
            memcpy(lo,e.tmin,sizeof(lo)); memcpy(hi,e.tmax,sizeof(hi)); bounds=true;
        }
        const float* m=got ? L.instM(inst) : e.m;
        bool probe=!uncertain;
        for (int j=0;j<3;++j) {
            center[j]=m[12+j];
            if (bounds) for (int k=0;k<3;++k) {
                center[j]+=m[k*4+j]*(hi[k]+lo[k])*0.5f;
                half[j]+=fabsf(m[k*4+j]*(hi[k]-lo[k]))*0.5f;
            }
            mn[j]=center[j]-half[j]; mx[j]=center[j]+half[j];
            if (!std::isfinite(center[j]) || fabsf(center[j])>1e5f || !std::isfinite(half[j])) probe=false;
        }
        if (bounds) {
            out<<",\"world_min\":"; arr(mn,3); out<<",\"world_max\":"; arr(mx,3);
        }
        scene_audit::Hit floorHit,wall;
        const int samples=(bounds || e.kind==Ent::Button) ? 8 : 4;
        Probe* cache=nullptr;
        bool cached=false;
        if (probe && !group && !box && !phys) {
            std::string keyBytes((const char*)center,sizeof(center));
            keyBytes.push_back((char)samples);
            auto slot=probes.emplace(keyBytes,Probe{});
            cache=&slot.first->second;
            cached=!slot.second;
            if (cached) { floorHit=cache->down; wall=cache->wall; ++reused; }
        }
        if (probe && !cached) {
            // No callbacks, allocations or early exits while colliders are masked.
            if (group) C.setGroupOn(inst,false);
            if (box) C.enableBox(e.box,false);
            if (phys) C.enableBox(physBox[i],false);
            const float down[]={0,0,-1};
            const float u=0.70710678f;
            const float dirs[][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{u,u,0},{-u,u,0},{u,-u,0},{-u,-u,0}};
            float t;
            if (C.raycast(center,down,30.f,t) && C.hitN[2]>0.5f) floorHit.save(C,t,down);
            for (int j=0;j<samples;++j)
                if (C.raycast(center,dirs[j],wall.distance<0 ? 5.f : wall.distance,t) && fabsf(C.hitN[2])<0.45f)
                    wall.save(C,t,dirs[j]);
            if (group) C.setGroupOn(inst,true);
            if (box) C.enableBox(e.box,true);
            if (phys) C.enableBox(physBox[i],true);
            if (cache) { cache->down=floorHit; cache->wall=wall; }
        }
        out<<",\"probe_center\":"; if (probe) arr(center,3); else out<<"null";
        auto hit=[&](const char* key,const scene_audit::Hit& h) {
            out<<",\""<<key<<"_m\":";
            if (h.distance<0) out<<"null";
            else {
                num(h.distance);
                out<<",\""<<key<<"_instance\":"<<h.inst<<",\""<<key<<"_box\":"<<h.box;
                out<<",\""<<key<<"_direction\":"; arr(h.dir,3);
            }
            float edge=1e9f;
            for (int j=0;j<3;++j) if (fabsf(h.dir[j])>1e-5f)
                edge=std::min(edge,half[j]/fabsf(h.dir[j]));
            out<<",\""<<key<<"_gap_m\":";
            if (h.distance<0 || !bounds) { out<<"null"; return 1e9f; }
            num(h.distance-edge); return h.distance-edge;
        };
        const float fg=hit("floor",floorHit), wg=hit("wall",wall);
        const char* hint="unknown";
        if (bounds && probe && !e.destroyed) {
            if (fabsf(fg)<=0.15f) hint="near_floor";
            else if (fabsf(wg)<=0.15f) hint="near_wall";
            else if (fg>0.4f && fg<1e8f && wg>0.4f) hint="possibly_airborne";
        }
        out<<",\"support_hint\":"; q(hint);
        out<<",\"script\":"<<e.script;
        if (e.kind==Ent::Button) out<<",\"locked\":"<<e.locked<<",\"used\":"<<e.used<<",\"unusable\":"<<e.unusable;
        if (e.kind==Ent::Counter) out<<",\"counter\":"<<e.counter<<",\"need\":"<<e.need;
        if (e.kind==Ent::Trigger) out<<",\"inside\":"<<e.inside<<",\"once\":"<<e.once;
        if (!e.extra.empty()) { out<<",\"extra\":"; q(e.extra); }
        if (!e.next.empty()) { out<<",\"next\":"; q(e.next); }
        if (!e.outro.empty()) { out<<",\"outro\":"; q(e.outro); }
        if (e.kind==Ent::Lift) {
            out<<",\"lift_path\":"; q(e.liftPath);
            out<<",\"lift_doors\":"; words(e.liftDoor);
            out<<",\"lift_stage\":"<<e.liftStage;
        }
        if (!e.priv.empty()) { out<<",\"private\":"; words(e.priv); }
        if (e.script) { out<<",\"guards\":"; words(e.sguard); out<<",\"sets\":"; words(e.sset); }
        if (!e.ctrl.empty()) {
            out<<",\"controls\":[";
            for (size_t j=0;j<e.ctrl.size();++j) {
                if (j) out<<',';
                out<<"{\"path\":"; q(e.ctrl[j]); out<<",\"target\":"; ref(W.find(i,e.ctrl[j])); out<<'}';
            }
            out<<']';
        }
        bool comma=false;
        auto action=[&](const std::string& event,const EntAct& act,bool scripted) {
            int target=W.find(scripted && e.parent>=0 ? e.parent : i,act.obj);
            if (scripted && target<0) target=W.find(i,act.obj);
            if (!scripted && !act.obj.empty() && act.obj[0]=='.')
                for (int p=e.parent,k=0; target<0 && p>=0 && k<4; p=W.ents[p].parent,++k)
                    target=W.find(p,act.obj);
            if (comma) out<<',';
            comma=true; out<<"{\"event\":"; q(event); out<<",\"path\":"; q(act.obj);
            out<<",\"target\":"; ref(target); out<<",\"func\":"; q(act.func);
            out<<",\"delay\":"; num(act.delay); out<<'}';
        };
        out<<",\"actions\":[";
        for (const auto& pair:e.ev) for (const auto& act:pair.second) action(pair.first,act,false);
        for (const auto& act:e.sacts) action("ScriptActivate",act,true);
        out<<']'; line(); ++written;
    }
    C.lastBox=prevBox; C.lastOwner=prevOwner; C.lastTag=prevTag;
    memcpy(C.hitN,prevNormal,sizeof(prevNormal));
    const bool failed=ferror(f)!=0;
    const int closeResult=fclose(f);
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-before).count();
    LOGI("scene probes: reused %d",reused);
    LOGI("scene audit: %s %d/%d objects, %lld ms: %s",failed||closeResult?"incomplete":"ok",written,count,(long long)ms,path.c_str());
}
