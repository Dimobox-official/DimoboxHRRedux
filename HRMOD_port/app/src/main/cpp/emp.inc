// emp_barrel.nut: snapshot the targets at detonation, deliver each event after
// DistanceXY / WaveSpeed. The player and passive machines are not targets.
namespace {
enum class EmpAction { Ignore, Freeze, Jet, KillLevi };

constexpr EmpAction empAction(bool levi, bool jet, bool killLevi) {
    if (levi) return killLevi ? EmpAction::KillLevi : EmpAction::Ignore;
    return jet ? EmpAction::Jet : EmpAction::Freeze;
}

constexpr bool empContains(float d2, float dz, float radius, float height) {
    if (dz < -height || dz > height || height <= 0.f) return false;
    // FindObjectsInCone: lower radius R, upper radius R+1.
    const float r = radius + .5f * (1.f + dz / height);
    return d2 <= r*r;
}
static_assert(empAction(true, false, false) == EmpAction::Ignore &&
              empAction(true, false, true) == EmpAction::KillLevi &&
              empAction(false, true, true) == EmpAction::Jet &&
              empContains(900, -10, 30, 10) && !empContains(901, -10, 30, 10) &&
              empContains(961, 10, 30, 10) && !empContains(0, 10.1f, 30, 10));
}

void Game::detonateEmp(const PhysObj& o) {
    const auto& c = empBarrels[o.empIndex];
    const float radius = std::clamp(c.empRadius, .1f, 500.f);
    const float height = std::clamp(c.empHeight, .1f, 500.f);
    const float speed = std::clamp(c.empSpeed, .1f, 1000.f);
    const float secondsMin = std::clamp(c.freezeMin, 0.f, 120.f);
    const float secondsMax = std::clamp(c.freezeMax, secondsMin, 120.f);
    if (o.ent >= 0) worldEv.emplace_back(o.ent, "OnDetonation");
    // GetWorldPosition is the model origin, not the midpoint of the collider.
    float p[3];
    for (int k = 0; k < 3; ++k)
        p[k] = o.pos[k] - (o.R[k]*o.c[0] + o.R[k+3]*o.c[1] + o.R[k+6]*o.c[2]);
    const size_t before = empHits.size();
    unsigned spared = 0;
    for (size_t i = 0; i < enemies.size(); ++i) {
        const auto& e = enemies[i];
        const auto& df = defs[e.def];
        if (e.gone || e.state == 4 || e.hp <= 0.f || df.neutral) continue;
        const float dx = e.body.pos[0] - p[0], dy = e.body.pos[1] - p[1], dz = e.body.pos[2] - p[2];
        const float d2 = dx*dx + dy*dy;
        if (!empContains(d2, dz, radius, height)) continue;
        const auto action = empAction(!strncmp(df.name, "levi_", 5), !strncmp(df.name, "jet_robot", 9), c.killLevi);
        if (action == EmpAction::Ignore) { ++spared; continue; }
        float seconds = 0.f;
        if (action == EmpAction::Freeze) seconds = frnd(secondsMin, secondsMax);
        else if (action == EmpAction::Jet) {
            // JetRobot.FreezeTimeLateral in difficulty.nut. A jet keeps its parts.
            const char* profile = std::getenv("HR_BALANCE");
            seconds = profile && !strcmp(profile, "story") ? frnd(2.f, 3.f) : frnd(3.f, 4.5f);
        }
        empHits.push_back({i, sqrtf(d2) / speed, seconds, action == EmpAction::KillLevi});
    }
    LOGI("EMP: OnDetonation ent=%d targets=%zu levi_spared=%u radius=%.1f height=%.1f speed=%.1f freeze=%.1f..%.1f killLevi=%d",
         o.ent, empHits.size()-before, spared, radius, height, speed, secondsMin, secondsMax, (int)c.killLevi);
    empWaves.push_back({{o.pos[0], o.pos[1], o.pos[2]}, radius+1.f, speed});
    at(sEmp.ok() ? sEmp : sElExpl, o.pos, .95f, 65);
    glow(o.pos, 2.2f, .34f, 1.65f, 3.f, .4f, 1.4f);
    DynLight l{};
    memcpy(l.pos, o.pos, 12); l.pos[2] += .35f;
    l.col[0] = .42f; l.col[1] = 2.35f; l.col[2] = 4.2f;
    l.r = 10.f; l.life = l.maxLife = .47f; dlights.push_back(l);
    const int n = fxHigh ? 12 : 5;
    for (int i = 0; i < n; ++i) {
        const float a = i * (6.2831853f / n) + frnd(-.18f,.18f);
        Arc arc{}; memcpy(arc.a, o.pos, 12);
        arc.b[0] = o.pos[0] + cosf(a)*frnd(2.f,4.2f);
        arc.b[1] = o.pos[1] + sinf(a)*frnd(2.f,4.2f);
        arc.b[2] = o.pos[2] + frnd(-.35f,2.4f);
        arc.seed = rand(); arc.life = arc.maxLife = frnd(.16f,.4f);
        arcs.push_back(arc);
        Particle s{}; memcpy(s.pos, o.pos, 12);
        s.vel[0] = cosf(a)*7.f; s.vel[1] = sinf(a)*7.f; s.vel[2] = frnd(1.f,6.f);
        s.tex = 0; s.add = 1; s.life = s.maxLife = .68f; s.size = .043f; s.grav = 10.f;
        s.col[0] = .44f; s.col[1] = 1.65f; s.col[2] = 3.f; s.alpha = 1.f;
        addPart(s);
    }
}

void Game::updateEmp(Level& level, float dt) {
    if (dt <= 0.f) return;
    for (auto& w : empWaves) w.age += dt;
    empWaves.erase(std::remove_if(empWaves.begin(), empWaves.end(), [](const EmpWave& w) {
        return w.age * w.speed >= w.radius;
    }), empWaves.end());
    size_t kept = 0;
    for (auto h : empHits) {
        if (h.enemy >= enemies.size()) continue;
        auto& e = enemies[h.enemy];
        if (e.state == 4 || e.gone || e.hp <= 0.f) continue;
        h.delay -= dt;
        if (h.delay > 0.f) { empHits[kept++] = h; continue; }
        if (h.kill) {
            e.hp = 0.f;
            finishEnemy(level, e, 0.f, false);
            continue;
        }
        if (h.seconds <= 0.f) continue;
        // The enemy loop subtracts one dt below. Refund the fraction of this
        // tick before contact. Overlapping pulses must never shorten a freeze.
        e.empLeft = std::max(e.empLeft, h.seconds + dt + h.delay);
        e.empSpark = 0.f;
#ifdef HR_PC
        if ((int)h.enemy == empTest.inside) {
            empTest.anim = e.animT; empTest.stateTime = e.st; empTest.state = e.state;
            empTest.duration = h.seconds; empTest.stopped = true;
        }
#endif
    }
    empHits.resize(kept);
}

bool Game::frozenByEmp(Enemy& e, float dt) {
    if (e.hp <= 0.f || e.state == 4 || e.gone) { e.empLeft = 0.f; return false; }
    if (dt <= 0.f) return true;
    e.empLeft = std::max(0.f, e.empLeft - dt);
    if (e.empLeft <= 0.f) {
        if (e.empWake) { e.empWake = false; wakeEnemy(e); }
        return false;
    }
    if ((e.empSpark -= dt) <= 0.f) {
        e.empSpark = fxHigh ? frnd(.12f,.18f) : frnd(.25f,.31f);
        const auto& df = defs[e.def];
        if (arcs.size() < (fxHigh ? 80u : 22u)) {
            Arc a{};
            // Route the short arc across the visible shell. Endpoints chosen at
            // random around the whole body often put both behind the mesh.
            const float r = df.radius * 1.15f;
            const float facing = atan2f(lastEye[1]-e.body.pos[1],lastEye[0]-e.body.pos[0]);
            const float side = frand() < .5f ? -1.f : 1.f;
            const float top = facing + side*frnd(.35f,.75f), bottom = facing - side*frnd(.4f,.85f);
            a.a[0] = e.body.pos[0] + r*cosf(top); a.a[1] = e.body.pos[1] + r*sinf(top);
            a.a[2] = e.body.pos[2] + df.height * .88f;
            a.b[0] = e.body.pos[0] + r*cosf(bottom); a.b[1] = e.body.pos[1] + r*sinf(bottom);
            a.b[2] = e.body.pos[2] + df.height * .35f;
            a.seed = rand(); a.life = a.maxLife = fxHigh ? .29f : .36f;
            arcs.push_back(a);
            glow(a.a, .27f, .35f, 1.35f, 2.5f, .21f, .06f);
        }
    }
    return true;
}

// The regular transparent effects pass has depth testing and additive blending.
// One annular strip per band, no per-segment draw calls or texture allocations.
void Game::drawEmpWaves() {
    GLuint tex = ptex[0] ? ptex[0] : ptex[23];
    if (!tex) return;
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform4f(fxUV, .5f, .5f, 0.f, 0.f);
    constexpr int maxSegments = 96;
    const int steps = fxHigh ? maxSegments : 40;
    float strip[(maxSegments + 1) * 8];
    for (const auto& w : empWaves) {
        const float radius = w.age*w.speed;
        const float fade = std::min(1.f, (1.f - radius/w.radius)*2.f);
        if (radius < .05f || fade <= 0.f) continue;
        auto band = [&](float offset, float width, float height, float intensity, float alpha) {
            const float edge = radius - offset;
            if (edge < .02f) return;
            for (int i = 0; i <= steps; ++i) {
                const float a = i * (6.2831853f / steps);
                const float x = cosf(a), y = sinf(a);
                const float z = w.origin[2] + .1f + .11f*sinf(a*7.f+w.age*24.f) + .043f*sinf(a*21.f-w.age*16.f);
                for (int side = 0; side < 2; ++side) {
                    const float r = std::max(.01f, edge - side*width);
                    float* v = strip + i*8 + side*4;
                    v[0] = w.origin[0]+x*r; v[1] = w.origin[1]+y*r;
                    v[2] = z + (side-.5f)*height; v[3] = 0.f;
                }
            }
            glUniform4f(fxCol, .22f*intensity, 1.28f, 2.6f, alpha*fade);
            glBufferData(GL_ARRAY_BUFFER, (steps+1)*8*sizeof(float), strip, GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, (steps+1)*2);
        };
        band(0.f, .2f, .13f, 2.6f, .86f);
        band(0.f, .92f, .68f, .45f, .18f);
        if (fxHigh) band(.93f, .13f, -.14f, 1.3f, .45f);
    }
    glUniform4f(fxUV, 0.f, 0.f, 1.f, 1.f);
}

#ifdef HR_PC
// Smoke-only fixture. Keep enemy indices stable and never send a death event
// for temporary actors. Real barrel detonation, timing, animation and AI paths.
bool Game::testEmp(Level& level, int phase, float* center) {
    auto& t = empTest;
    if (!center) return false;
    if (phase == 0) {
        t = {};
        for (size_t i = 0; i < phys.size(); ++i) {
            const auto& b = phys[i];
            if (b.dead || b.empIndex < 0) continue;
            if (t.barrel < 0) t.barrel = (int)i;
            if (wld && b.ent >= 0 && b.ent < (int)wld->ents.size() && wld->ents[b.ent].name == "emp_barrel_003") {
                t.barrel = (int)i;
                break;
            }
        }
        if (t.barrel < 0) { LOGI("EMP test: no live barrel"); return false; }
    }
    if (t.barrel < 0 || t.barrel >= (int)phys.size()) return false;
    auto& o = phys[t.barrel];
    if (o.empIndex < 0 || o.empIndex >= (int)empBarrels.size()) return false;
    const auto& cfg = empBarrels[o.empIndex];
    memcpy(center, o.pos, 12);
    if (phase == 0) {
        SpawnInfo s{}; s.chain = "gorilla_melee"; s.yaw = -1.5707963f;
        for (int i = 0; i < 2; ++i) {
            float p[3] = {o.pos[0] + (i ? cfg.empRadius + 6.f : 2.4f), o.pos[1], o.pos[2] - o.hz};
            float ground, slope;
            if (level.col.groundBelow(p[0],p[1],o.pos[2]+.3f,o.pos[2]-2.f,ground,slope)) p[2] = ground;
            if (!addEnemy(s, p, -1, false)) return false;
            (i ? t.outside : t.inside) = (int)enemies.size() - 1;
            enemies.back().gorillaPreview = true;
        }
        LOGI("EMP test: barrel=%d center=%.2f %.2f %.2f, inside=%d outside=%d", t.barrel, center[0],center[1],center[2],t.inside,t.outside);
        return true;
    }
    if (t.inside < 0 || t.outside < 0 || t.outside >= (int)enemies.size()) return false;
    Enemy& in = enemies[t.inside];
    Enemy& out = enemies[t.outside];
    if (phase == 1) {
        t.outsideAnim = out.animT;
        explodePhys(level,t.barrel);
        explodePhys(level,t.barrel); // duplicate must have no effect
        const int events = (int)std::count(worldEv.begin(), worldEv.end(), std::make_pair(o.ent,std::string("OnDetonation")));
        int inside = 0, outside = 0;
        for (const auto& h : empHits) {
            if ((int)h.enemy == t.inside) { ++inside; t.delay = h.delay; }
            if ((int)h.enemy == t.outside) ++outside;
        }
        LOGI("EMP test: events=%d queued=%d outside=%d delay=%.3fs", events, inside, outside, t.delay);
        return o.dead && events == 1 && inside == 1 && outside == 0 && t.delay > 0.f;
    }
    if (phase == 2) {
        t.checked = t.stopped && in.empLeft > 0.f && in.state == t.state && in.st == t.stateTime &&
            in.animT == t.anim && out.animT > t.outsideAnim && out.empLeft == 0.f &&
            t.duration >= cfg.freezeMin && t.duration <= cfg.freezeMax;
        LOGI("EMP test: frozen=%d duration=%.3f left=%.3f state=%d animation=%.3f outside delta=%.3f",
             (int)t.checked, t.duration, in.empLeft, in.state, in.animT, out.animT-t.outsideAnim);
        // Advance only this test timer. The final 120 ms and all subsequent
        // motion use the regular frame loop, without the preview guard.
        if (in.empLeft > .12f) frozenByEmp(in, in.empLeft - .12f);
        in.gorillaPreview = false;
        return t.checked;
    }
    if (phase == 3) {
        const bool ok = t.checked && in.empLeft == 0.f && in.state != 4 &&
                        (in.st > t.stateTime || in.state != t.state) && in.animT != t.anim && out.empLeft == 0.f;
        LOGI("EMP test: resumed=%d state=%d animation=%.3f", (int)ok, in.state, in.animT);
        for (auto* e : {&in, &out}) { e->state = 4; e->gone = true; e->hp = 0.f; e->st = 3.f; e->empLeft = 0.f; }
        t = {};
        return ok;
    }
    return false;
}
#endif
