#include <chrono>
#include <cstdlib>
#include <queue>
#include <algorithm>
#include <array>
#include <sys/system_properties.h>
// HR Redux Mobile — игровой процесс. Автор: dimobox
// Враги появляются в точках спавна уровня (SpawnTemplate в слоях), спят, пока не увидят игрока,
// потом бегут к нему и атакуют. Оружие — CLN (data/items/gun_kinetic) в режиме пулемёта.
#include "game.h"
#include "world.h"
#include "level.h"
#include "dds.h"
#include "hud_image.h"
#include "script.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)
#include "gorilla_debris.h"
#include "local_view.inc"

static float frand() { return (float)rand() / (float)RAND_MAX; }
static float frnd(float a, float b) { return a + (b - a) * frand(); }
static const float MODEL_YAW = -1.5707963f;   // модели смотрят вдоль +Y, а yaw = 0 — вдоль +X

static float clipLen(const Clip* c) { return c && c->frames > 1 ? (c->frames - 1) * c->frameDur : 0.5f; }

static GLuint loadTex(const Archives& A, const std::string& name) {
    std::string p = A.findTexture(name);
    std::vector<uint8_t> d; Image img;
    if (p.empty() || !A.read(p, d) || !decodeDDS(d, img, 512)) { LOGI("fx: нет текстуры %s", name.c_str()); return 0; }
    if (name.rfind("hud_blood",0)==0) limitHudImage(img);
    {
        double sa = 0, sl = 0; size_t np = (size_t)img.w * img.h;
        for (size_t i = 0; i < np; i++) { sa += img.rgba[i * 4 + 3]; sl += img.rgba[i * 4] + img.rgba[i * 4 + 1] + img.rgba[i * 4 + 2]; }
        LOGI("fx tex %s %dx%d: mean a %.0f, mean rgb %.0f, corner %d %d %d %d", name.c_str(), img.w, img.h, sa / np, sl / np / 3,
             img.rgba[0], img.rgba[1], img.rgba[2], img.rgba[3]);
    }
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static GLuint makeArcCore() {
    uint8_t pixels[32 * 4];
    for (int i = 0; i < 32; ++i) {
        const float y = fabsf((i + 0.5f) / 16.f - 1.f);
        pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = 255;
        pixels[i * 4 + 3] = (uint8_t)(255 * std::max(0.f, 1.f - y * y) * (1.f - y));
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

static const char* FXVS = R"(#version 300 es
layout(location=0) in vec4 aP;   // xyz, w — индекс угла
uniform mat4 uMVP; uniform vec4 uUV; out vec2 vUV;
void main(){ int c = int(aP.w); vUV = uUV.xy + vec2(float(c & 1), float(c >> 1)) * uUV.zw; gl_Position = uMVP * vec4(aP.xyz, 1.0); })";
static const char* FXFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; uniform sampler2D uTex; uniform vec4 uCol; out vec4 o;
void main(){ vec4 t = texture(uTex, vUV); o = vec4(t.rgb * uCol.rgb, t.a * uCol.a); })";

// вспышка: CLN — fx_minigun_shot (p_w1_gun_muzzle_flash: sprites/flash_3, 0.05–0.1 с, + искра spark_mini),
// NRG — fx_plasma_shot (p_plasma_muzzle: muzzle_plasma, голубая)
void Game::spawnMuzzle() {
    const float mp[3] = {0.135f, 0.86f, -0.13f};   // перед дулом: вспышка теперь проверяется по глубине оружия
    bool nrg = curGun == 1;
    int kind = mode().kind;
    float big = (kind == 1 || kind == 3) ? 1.6f : (kind == 2 || kind == 4) ? 1.3f : 1.f;   // дробовик/ракета ярче
    auto add = [&](int tex, float size, float grow, float life, float r, float g, float b, float fwdOff) {
        MuzzleFx m; m.pos[0] = mp[0]; m.pos[1] = mp[1] + fwdOff; m.pos[2] = mp[2];
        m.size = size; m.grow = grow; m.rot = frand() * 6.2832f; m.life = m.maxLife = life; m.r = r; m.g = g; m.b = b; m.tex = tex;
        mfx.push_back(m);
    };
    if (!nrg) {
        for (int i = 0; i < 2; i++) add(0, (0.065f + frand() * 0.035f) * big, 0.17f * big, 0.05f + frand() * 0.05f, 1.f, 0.85f, 0.6f, 0.02f + i * 0.04f);
        add(1, 0.07f * big, -0.05f, 0.065f, 1.f, 0.95f, 0.8f, 0.0f);
    } else {
        add(2, 0.11f * big, 0.2f, 0.12f, 0.55f, 0.85f, 1.f, 0.02f);
        add(1, 0.06f * big, -0.03f, 0.12f, 0.6f, 0.85f, 1.f, 0.0f);
    }
    if (mfx.size() > 24) mfx.erase(mfx.begin(), mfx.begin() + (mfx.size() - 24));
}

void Game::drawMuzzle(const float* VP, const float* s, const float* f, const float* u) {
    if (mfx.empty() || !fxProg) return;
    glUseProgram(fxProg);
    glUniformMatrix4fv(fxMVP, 1, GL_FALSE, VP);
    glUniform4f(fxUV, 0, 0, 1, 1);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    // глубина оружия уже записана: вспышка видна только перед стволом, а не поверх модели
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
    glBindVertexArray(fxVao); glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    for (auto& m : mfx) {
        GLuint t = fxTex[m.tex];
        if (!t) continue;
        float k = m.life / m.maxLife;                // 1 -> 0
        float sz = m.size + m.grow * (1 - k);
        float c[3], cr = cosf(m.rot) * sz, sr = sinf(m.rot) * sz;
        for (int j = 0; j < 3; j++) c[j] = s[j] * m.pos[0] + f[j] * m.pos[1] + u[j] * m.pos[2];
        float ax[3], ay[3];
        for (int j = 0; j < 3; j++) { ax[j] = s[j] * cr + u[j] * sr; ay[j] = -s[j] * sr + u[j] * cr; }
        float q[16];
        for (int ci = 0; ci < 4; ci++) {
            float dx = (ci & 1) ? 1.f : -1.f, dy = (ci >> 1) ? 1.f : -1.f;
            for (int j = 0; j < 3; j++) q[ci * 4 + j] = c[j] + ax[j] * dx + ay[j] * dy;
            q[ci * 4 + 3] = (float)ci;
        }
        glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
        glBindTexture(GL_TEXTURE_2D, t);
        float a = k > 0.8f ? (1 - k) / 0.2f : k / 0.8f;   // быстро вспыхивает, гаснет
        glUniform4f(fxCol, m.r * 1.6f, m.g * 1.6f, m.b * 1.6f, a);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glBindVertexArray(0);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
}

bool Game::init(const Archives& A, Mixer* mixer, Scripts* S) {
    arch = &A; mix = mixer;
    arcCore = makeArcCore();
    fxTex[0] = loadTex(A, "flash_3"); fxTex[1] = loadTex(A, "spark_mini"); fxTex[2] = loadTex(A, "muzzle_plasma");
    {   // снаряды: fx_w1_rocket_trail (flare_g, p_engine_blast: sprites/engine), fx_w1_grenade_trail (flare_rail: flare1),
        // fx_plasmagun_proj (p_bird_lightning), след пули p_trail_test_1 (sprites/trail_test)
        const char* n[5] = {"flare_g", "flare1", "engine", "bird_lightning", "trail_test"};
        for (int i = 0; i < 5; i++) wfxTex[i] = loadTex(A, n[i]);
        for (int i = 0; i < 4; i++) {
            bloodTex[i] = loadTex(A, ("hud_blood" + std::to_string(i + 1)).c_str());
            bloodTex[4 + i] = loadTex(A, ("hud_blood_light" + std::to_string(i + 1)).c_str());
        }
        splatTex = loadTex(A, "blood_directional_splatter_big");
    }
    fxProg = compileProgram(FXVS, FXFS);
    fxMVP = glGetUniformLocation(fxProg, "uMVP"); fxCol = glGetUniformLocation(fxProg, "uCol"); fxUV = glGetUniformLocation(fxProg, "uUV");
    {   // частицы и следы из оригинала: p_w1 / p_exp_* (sprites/), decals/preload/
        const char* n[23] = {"spark_mini", "fireball_4", "fire_9", "smallsmoke", "steam", "debris_wall", "exp_new3", "kamulce",
                             "scorch_d", "bh_concrete_2_d", "bh_concrete_3_d", "bh_concrete_4_d", "decal_oil_1_d", "decal_oil_2_d", "decal_oil_3_d",
                             "blood_gore_pieces", "splat2", "blood_stream", "blood_hit_1", "splat3", "decal_blood_1_d", "decal_blood_2_d", "splat_blood_long"};
        for (int i = 0; i < 23; i++) ptex[i] = loadTex(A, n[i]);
        ptex[23] = loadTex(A, "bird_lightning");
        ptex[24] = loadTex(A, "firesheet");
    }
    glUseProgram(fxProg); glUniform1i(glGetUniformLocation(fxProg, "uTex"), 0);
    glGenVertexArrays(1, &fxVao); glBindVertexArray(fxVao);
    glGenBuffers(1, &fxVbo); glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    glBindVertexArray(0);
    // звуки: банки FSB4 из data/sound; имена сэмплов — как в банках (варианты _01.._NN выбираются случайно)
    lib.open(A, {"player", "player_comp", "footsteps", "character_bird", "character_bird_comp_ad", "character_gorilla", "placeable_comp", "character_biomech", "placeable", "placeable_comp_ad", "dlc1_character_levi", "character_human", "character_human_2", "player_upd", "gui_sfx"});
    auto G = [&](const char* bank, const char* prefix) { Sfx f; f.v = lib.group(bank, prefix); return f; };
    snd.fireLoop = G("player_comp", "minigun_v3_stereo");
    snd.dash = G("player", "hero-jump_up");
    snd.landHard = G("player_comp", "hero-jump_land_hurt");       // player/weapons/automatic/minigun1
    snd.fireTail = G("player_comp", "minigun_tail");
    snd.afterFire = G("player", "after_fire_3.L");              // automatic_after_fire
    snd.noAmmo = G("player", "no_ammo.L");
    snd.pain = G("player", "hero-hit_pain");
    snd.death = G("player_comp", "hero-death");
    snd.impactEnemy = G("character_bird", "character_bird_impact_metal");
    snd.impactWall = G("player", "bullet-impact-metal_small");
    snd.step = G("footsteps", "player-step-metal-0");
    snd.land = G("footsteps", "hero-jump_land");
    snd.birdWake = G("character_bird_comp_ad", "character_bird_saw_revup");
    snd.birdAttack = G("character_bird_comp_ad", "character_bird_saw_attack");
    snd.birdPain = G("character_bird", "character_bird_saw_pain");
    snd.birdDeath = G("character_bird_comp_ad", "character_bird_saw_death");
    snd.bombCount = G("character_bird_comp_ad", "character_bird_bomb_start");
    snd.bombExplo = G("character_bird_comp_ad", "character_bird_bomb_explo");
    snd.gorWake = G("character_gorilla", "character_gorilla_taunt");
    snd.gorAttack = G("character_gorilla", "character_gorilla_attack");
    snd.gorPain = G("character_gorilla", "character_gorilla_pain");
    snd.gorDeath = G("character_gorilla", "character_gorilla_death");
    snd.gorStep = G("character_gorilla", "character_gorilla_step_0");
    snd.cybWake = G("character_biomech", "character_biomech_taunt");
    snd.cybAttack = G("character_biomech", "character_biomech_melee");
    snd.cybPain = G("character_biomech", "character_biomech_pain");
    snd.cybDeath = G("character_biomech", "character_biomech_death");
    snd.cybStep = G("character_biomech", "character_biomech_footstep");
    snd.shotBolt = G("character_biomech", "character_biomech_weapon_plas");
    snd.shotShotgun = G("character_biomech", "character_biomech_weapon_shot");
    snd.shotRocket = G("character_biomech", "character_biomech_weapon_gren");
    snd.shotPlasma = G("character_gorilla", "character_gorilla_weapon_atta");
    snd.shotGren = G("character_gorilla", "character_gorilla_weapon_rock");
    snd.shotStacker = G("character_bird_comp_ad", "character_bird_rotor_weapon");
    snd.hpLarge = G("placeable_comp", "healt_large");           // placeable/oneshots/pickups/health_large
    snd.hpSmall = G("placeable_comp", "healt_small");
    snd.enLarge = G("placeable_comp", "energy_large");
    snd.enSmall = G("placeable_comp", "energy_small");
    snd.xpLarge = G("placeable_comp", "xp_large");
    snd.xpSmall = G("placeable_comp", "xp_small");
    snd.switchK = G("player", "kinetic_transform");
    snd.switchE = G("player", "energy_transform");
    snd.selectK = G("player", "weapon_kinetic_select");
    snd.selectE = G("player", "weapon_energy_select");
    snd.explGren = G("player", "grenade_launcher-explosion");
    snd.explRocket = G("player", "rocket-explosion");
    snd.explPlasma = G("player", "plasma_grenade_explode");
    snd.stickyArm = G("player_comp", "sticky_arm");
    sAlarm = G("placeable", "alarm");                       // placeable/loops/car-alarm1..3
    sScreenTouch = G("gui_sfx", "screen-touch");
    sElevatorButton = G("gui_sfx", "elevator-button");
    sBip = G("placeable", "holo-bip");                      // кнопки-голограммы
    sBarOn = G("placeable_comp_ad", "energy_barrier_start");
    sBarOff = G("placeable_comp_ad", "energy_barrier_stop");
    sExplCar = G("placeable", "explo_vehicle");             // explosion_vehicle
    sGate = G("placeable_comp", "garage_gate");
    sLiftStart = G("placeable_comp", "elevator2_start");          // placeable/lifts/lift2/lift_start
    sLiftStop = G("placeable_comp", "elevator2_slowingdown_stop"); // lift_slow_stop
    sLiftDoor = G("placeable_comp", "elevator2_open_close_door");  // lift_doors
    LOGI("lift snd: start %zu stop %zu doors %zu", sLiftStart.v.size(), sLiftStop.v.size(), sLiftDoor.v.size());
    sLeviEngine = G("dlc1_character_levi", "character_lewi_engine_0");   // engine/engine_start
    sLeviShoot = G("dlc1_character_levi", "character_lewi_shoot_loop");  // минигун
    sLeviRocket = G("dlc1_character_levi", "character_lewi_rocket_0");   // weapons/rocket_shoot
    sLeviPain = G("dlc1_character_levi", "character_lewi_pain");
    sLeviBoom = G("dlc1_character_levi", "character_lewi_rocket_explode");
    // зомби: события character_human/zombie/* (taunt, attack, pain, death, шаги) + из zombie.nut
    // SoundHit "weaponshit/bullet_flesh" (flesh-hit*), SoundGib "human-gib" (human_gib*)
    sZombHit = G("player", "flesh-hit"); sZombGib = G("player", "human_gib");
    sZombTaunt = G("character_human_2", "zombie_voice_taunt"); sZombAttack = G("character_human_2", "zombie_voice_attack");
    sZombPain = G("character_human_2", "zombie_voice_pain_0"); sZombDeath = G("character_human_2", "zombie_voice_death");
    sZombStep = G("character_human", "Zombie_step_default");
    LOGI("zombie sounds: hit %zu gib %zu taunt %zu attack %zu pain %zu death %zu step %zu", sZombHit.v.size(), sZombGib.v.size(),
         sZombTaunt.v.size(), sZombAttack.v.size(), sZombPain.v.size(), sZombDeath.v.size(), sZombStep.v.size());
    sElStart = G("placeable_comp", "electric_start");         // explosions/electric_start
    sElSpark = G("placeable", "electric-sparks");
    sElExpl = G("placeable_comp", "explo_electric");          // explosion_electric_med
    sFanExpl = G("placeable_comp", "fan-explode");            // fan_explode
    sDebris = G("placeable_comp_ad", "debris-");              // explosion-debris (колонны)
    sCrash = G("placeable_comp_ad", "crash_metal_small");
    snd.elecLoop = G("player_comp", "electric_shot01_loop_stereo");
    snd.elecStop = G("player_comp", "electric_shot01_stop_stereo");
    snd.laserImpact = G("player", "tesla2_hit");
    snd.plasmaImpact = G("player", "plasma_impact");
    snd.bounce = G("player", "grenade_bounce");

    rend.init();
    // модели: части по префиксу (гориллы) или версии деталей из .sqdesc — как Versions/VersionsHR в шаблонах врагов
    struct M { const char* path; std::set<std::string> parts; std::vector<std::string> vers; };
    const M ms[] = {
        {"data/characters/birds_bigger/birds_bigger", {}, {"body", "saw", "legs1"}},          // 0 bird_saw
        {"data/characters/gorillas/gorillas", {"gorillas_melee"}, {}},                        // 1 gorilla_melee
        {"data/characters/birds_bigger/birds_bigger", {}, {"bomb", "legs1"}},                 // 2 bird_bomb
        {"data/characters/birds_bigger/birds_bigger", {}, {"stacker", "body", "legs3"}},      // 3 bird_stacker
        {"data/characters/gorillas/gorillas", {"gorillas_ranged"}, {}},                       // 4 gorilla_ranged / slim
        {"data/characters/gorillas/gorillas", {"gorillas_grenadier"}, {}},                    // 5 gorilla_grenadier
        {"data/characters/biomech/biomech", {}, {"minigun"}},                                 // 6 cyborg_light
        {"data/characters/biomech/biomech", {}, {"shotgun", "minigun"}},                      // 7 cyborg_shotgun
        {"data/characters/biomech/biomech", {}, {"minigun", "rocket"}},                       // 8 cyborg_heavy
        {"data/characters/biomech/biomech", {}, {"minigun", "melee"}},                        // 9 cyborg_melee
        {"data/characters/trooper/trooper", {}, {}},                                          // 10 trooper
        {"data/characters/man/zombies", {}, {"clean", "clean_leg_l", "clean_leg_r", "clean_arm_l", "arm03_r"}},        // 11 zombie
        {"data/characters/man/zombies", {}, {"chick", "chick_leg_l", "chick_leg_r", "chick_arm_l", "chick_arm_r"}},   // 12
        {"data/characters/man/zombies", {}, {"fatty", "fatty_leg_l", "fatty_leg_r", "fatty_arm_l", "fatty_arm_r"}},   // 13
        {"data/dlc1_characters/levi/levi", {}, {"body", "minigun", "wing"}},                   // 14 levi_gunner
        {"data/dlc1_characters/levi/levi_launcher", {}, {"body", "launcher", "wing"}},         // 15 levi_fighter
    };
    for (auto& m : ms) {
        std::unique_ptr<SkinnedModel> sm(new SkinnedModel());
        if (!sm->load(A, m.path, m.parts)) LOGI("model failed: %s", sm->error.c_str());
        else if (!m.vers.empty() && S) {
            std::vector<uint8_t> d;
            std::set<std::string> vis;
            if (A.read(std::string(m.path) + ".sqdesc", d)) {
                SqVal r = S->runData(std::string(d.begin(), d.end()), m.path);
                SqVal P = r.get("Parts");
                if (P.isTable()) P.forEachKey([&](const std::string&, const SqVal& part) {
                    if (!part.isTable()) return;
                    SqVal V = part.get("Versions");
                    if (!V.isTable()) return;
                    for (auto& v : m.vers) {
                        SqVal ver = V.get(v.c_str());
                        if (!ver.isTable()) continue;
                        SqVal list = ver.get("Meshes");
                        for (int i = 0; i < list.size(); i++) vis.insert(lower(list.at(i).str()));
                    }
                });
            } else LOGI("no sqdesc: %s", m.path);
            sm->setVisibleOnly(vis);
        }
        if (std::string(m.path).find("gorillas/gorillas") != std::string::npos && sm->vao) {
            std::set<std::string> dn;
            for (const char* n : GORILLA_DEBRIS) dn.insert(n);
            markGorillaParts(*sm);
            sm->markDebris(dn);
        }
        models.push_back(std::move(sm));
    }
    //             имя        мод  hp   скор   дальн урон удар  рад   рост  покой     бег            атака            смерть 1   смерть 2   удар         бомба
    defs.push_back({"bird_saw", 0, 70, 1.25f, 2.2f, 12, 0.45f, 0.5f, 1.4f, "idle_01", "run_fast_04", "saw_attack_01", "death_l", "death_r", "hit_front", false});
    defs.push_back({"bird_bomb", 0, 35, 1.35f, 2.6f, 40, 0.0f, 0.5f, 1.4f, "idle_01", "run_fast_04", "bomb_explode", "death_l", "death_r", "hit_front", true});
    defs.push_back({"gorilla", 1, 320, 1.0f, 3.2f, 28, 0.55f, 0.8f, 2.6f, "idle1", "run", "attack_melee_leftfoot", "death_01", "death_02", "hit_front", false});
    defs[1].model = 2;
    defs[2].sfx = 1; defs[2].xp = 150; defs[2].drops = 2;
    auto gun = [](EnemyDef& d, int shot, const char* fire, const char* aim, float cd, float dist, int burst, float dmg) {
        d.shot = shot; d.fire = fire; d.aim = aim; d.fireCd = cd; d.fireDist = dist; d.burst = burst; d.shotDmg = dmg;
    };
    // HP — из шаблонов (bird_stacker 40, gorilla_ranged 350, gorilla_grenadier 800, gorilla_slim_1 450,
    // cyborg_light_1 50, cyborg_shotgun_1 60, cyborg_heavy_1 115, cyborg_melee_1 65, trooper 50, zombie_redux 50)
    defs.push_back({"bird_stacker", 3, 40, 1.2f, 2.2f, 8, 0.45f, 0.5f, 1.4f, "idle_01", "run_fast_04", "saw_attack_01", "death_l", "death_r", "hit_front", false});      // 3
    gun(defs.back(), 1, "stacker_attack_01", nullptr, 1.8f, 24, 3, 3);
    defs.push_back({"gorilla_ranged", 4, 350, 1.0f, 3.2f, 22, 0.55f, 0.8f, 2.6f, "ranged_idle", "ranged_aim_run", "attack_melee_leftfoot", "death_01", "death_02", "hit_front", false});   // 4
    gun(defs.back(), 5, "ranged_aim_fire_straight_ahead", "ranged_idle", 2.2f, 40, 5, 6); defs.back().sfx = 1; defs.back().xp = 120; defs.back().drops = 2;
    defs.push_back({"gorilla_grenadier", 5, 800, 0.7f, 3.4f, 30, 0.5f, 0.9f, 2.8f, "grenadier_fire_horizont_idle", "grenadier_walk", "stomp_l", "death_01", "death_02", "hit_front", false});   // 5
    gun(defs.back(), 4, "grenadier_fire_once_horizont", "grenadier_fire_horizont_idle", 2.8f, 42, 1, 25); defs.back().sfx = 1; defs.back().xp = 200; defs.back().drops = 2;
    defs.push_back({"gorilla_slim", 4, 450, 1.2f, 3.2f, 25, 0.55f, 0.75f, 2.5f, "idle1", "run", "attack_melee_rightfoot", "death_01", "death_02", "hit_front", false});   // 6
    defs.back().sfx = 1; defs.back().xp = 120; defs.back().drops = 2;
    defs.push_back({"cyborg_light", 6, 50, 0.95f, 2.0f, 10, 0.45f, 0.45f, 1.9f, "idle", "run", "attack_kick_l", "hit_to_death", "hit_to_death", "hit_into_chest", false});   // 7
    gun(defs.back(), 1, "riffleaimfire", "riffleaimidle", 1.6f, 32, 4, 4); defs.back().sfx = 2; defs.back().xp = 40;
    defs.push_back({"cyborg_shotgun", 7, 60, 0.95f, 2.0f, 12, 0.45f, 0.45f, 1.9f, "idle", "run", "attack_kick_r", "hit_to_death", "hit_to_death", "hit_into_belly", false});   // 8
    gun(defs.back(), 2, "shotgun_shot_static_1", "riffleaimidle", 1.9f, 16, 1, 3); defs.back().sfx = 2; defs.back().xp = 50;
    defs.push_back({"cyborg_heavy", 8, 115, 0.8f, 2.0f, 14, 0.45f, 0.5f, 1.95f, "idle", "run", "attack_kick_l", "hit_to_death", "hit_to_death", "heavy_aim_hit", false});   // 9
    gun(defs.back(), 3, "heavy_aim_shot", "heavy_aim_idle", 3.2f, 38, 1, 28); defs.back().sfx = 2; defs.back().xp = 80;
    defs.push_back({"cyborg_melee", 9, 65, 1.2f, 2.1f, 15, 0.45f, 0.45f, 1.9f, "idle", "run_fast", "attack_hook_01", "hit_to_death", "hit_to_death", "hit_into_chest", false});   // 10
    defs.back().sfx = 2; defs.back().xp = 50;
    defs.push_back({"trooper", 10, 50, 0.9f, 1.9f, 10, 0.45f, 0.45f, 1.85f, "idle1", "run", "idle_attack_melee", nullptr, nullptr, "aim_hit", false});   // 11
    gun(defs.back(), 1, "aim_fire", "aim_idle1", 1.5f, 30, 3, 3); defs.back().sfx = 2; defs.back().xp = 40;
    defs.push_back({"zombie", 11, 50, 0.85f, 1.8f, 12, 0.45f, 0.4f, 1.8f, "zombie/idle", "zombie/run", "zombie/attack_right_hand_01", "zombie/zombie_death1", "zombie/zombie_death2", "zombie/zombie_hit_front1", false});   // 12
    defs.back().sfx = 3; defs.back().xp = 10;
    // dlc1 levi (levi.nut, levi_gunner.nut, levi_fighter.nut, weapons/levi_launcher.nut): летуны.
    // gunner — HP 100, минигун DirectDamage 5, ReloadTime 0.2; fighter — HP 120, 6 ракет (Direct 10 + Splash 30, 3.5 м,
    // ReloadTime 0.75 x 0.5..1.5), затем FULL_RELOAD_TIME 5 с
    defs.push_back({"levi_gunner", 14, 100, 1.f, 0.f, 0, 0.f, 1.2f, 2.3f, "fly_idle_1", "fly_run_1", "dive_attack", "fold_left", "fold_right", "dodge_left", false});   // 13
    defs.back().fly = true; defs.back().sfx = 4; defs.back().shot = 1; defs.back().fireCd = 2.2f; defs.back().fireDist = 40; defs.back().shotDmg = 5; defs.back().burst = 10; defs.back().xp = 20;
    defs.push_back({"levi_fighter", 15, 120, 1.f, 0.f, 0, 0.f, 1.2f, 2.3f, "fly_idle_1", "fly_run_1", "dive_attack", "fold_left", "fold_right", "dodge_right", false});   // 14
    defs.back().fly = true; defs.back().sfx = 4; defs.back().shot = 3; defs.back().fireCd = 5.f; defs.back().fireDist = 50; defs.back().shotDmg = 30; defs.back().burst = 6; defs.back().xp = 30;

    // Load the maintenance robot's geometry and audio only on maps using it.
    defs.push_back({"concrete_mixer", (int)models.size(), 40, .78f, 0, 0, 0, .6f, 1.5f,
                    "sleeping_idle", "mixing_run", nullptr, nullptr, nullptr, "scared_hit", false}); // 15
    defs.back().neutral = true; defs.back().sfx = 5; defs.back().xp = 0; defs.back().drops = 0;
    models.emplace_back(new SkinnedModel());

    // Scale once when loading definitions. Spawn, scanner and scripted hits see the same maximum.
    const char* profile = std::getenv("HR_BALANCE");
    const std::string balance = profile ? profile : "redux";
    const bool classic = balance=="classic", story = balance=="story", challenge = balance=="challenge";
    for (auto& d : defs) {
        if (d.neutral) continue;
        const float hpScale = classic ? 1.f : story ? .80f : challenge ? 1.10f : d.hp>=300 ? .94f : 1.f;
        const float hitScale = classic ? 1.f : story ? .68f : challenge ? 1.15f : .94f;
        // The armored melee template has 600 HP. Keep the explicit classic profile intact.
        if (d.sfx == 1 && !classic) d.hp = std::max(600.f, d.hp * 1.35f);
        d.hp = std::max(1.f, std::round(d.hp*hpScale));
        d.damage *= hitScale;
        d.shotDmg *= hitScale;
    }
    LOGI("NPC balance: %s (%zu)", classic?"classic":story?"story":challenge?"challenge":"redux", defs.size());

    gunsOk[0] = guns[0].load(A, "data/items/gun_kinetic/gun_kinetic");
    gunsOk[1] = guns[1].load(A, "data/items/gun_energetic/gun_energetic");
    guns[0].darkMetal = guns[1].darkMetal = true;
    initModes();
    curGun = 0; curMode[0] = curMode[1] = 0;
    applyMode();
    LOGI("guns: kinetic %d energetic %d", gunsOk[0], gunsOk[1]);
    bodyOk = bodyModel.load(A, "data/characters/player/player");
    if (bodyOk) {
        bodyModel.localAvatar = true;
        // The player.sqdesc armor set. The renderer excludes the head from
        // first-person sword clips and controller hands.
        bodyModel.setVisibleOnly({"mesh_body", "mesh_body_lower", "mesh_head",
            "mesh_left_cybereye", "mesh_teeth", "mesh_right_eye", "mesh_mouth", "mesh_left_eye"});
        landClip = bodyModel.clip(A, "full_jump_landing_hard1");
        boneHead = bodyModel.bone("Head"); boneHand = bodyModel.bone("RightHandSlot");
        LOGI("player body: bones %zu, head %d, hand %d, landing clip %s", bodyModel.sk.names.size(), boneHead, boneHand, landClip ? "ok" : "missing");
        if (!landClip || boneHead < 0 || boneHand < 0) landClip = nullptr;
    } else LOGI("player body failed: %s", bodyModel.error.c_str());
    swordOk = sword.load(A, "data/weapon/player/sword/sword_energetic");
    if (!swordOk) LOGI("sword failed: %s", sword.error.c_str());
    if (swordOk) {   // клинок — по самой длинной оси модели
        float ext[3] = {sword.bmax[0] - sword.bmin[0], sword.bmax[1] - sword.bmin[1], sword.bmax[2] - sword.bmin[2]};
        swordLen = std::max(ext[0], std::max(ext[1], ext[2]));
        int ab = ext[0] >= ext[1] && ext[0] >= ext[2] ? 0 : ext[1] >= ext[2] ? 1 : 2;   // клинок
        int ae = -1, at = -1;                                                            // кромка (шире) и толщина
        for (int k = 0; k < 3; k++) if (k != ab) { if (ae < 0 || ext[k] > ext[ae]) { at = ae; ae = k; } else at = k; }
        if (at < 0) for (int k = 0; k < 3; k++) if (k != ab && k != ae) at = k;
        float sb = fabsf(sword.bmax[ab]) >= fabsf(sword.bmin[ab]) ? 1.f : -1.f;          // клинок — в сторону дальнего края
        swordHandle = std::min(0.35f, sb > 0 ? fabsf(sword.bmin[ab]) : fabsf(sword.bmax[ab]));
        // swordFix: столбцы — куда идут оси модели в осях (X плашмя, Y клинок, Z кромка)
        float F[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        F[ab * 4 + 1] = sb; F[ae * 4 + 2] = 1; F[at * 4 + 0] = 1;
        memcpy(swordFix, F, 64);
        LOGI("sword: %.2f x %.2f x %.2f (%.2f..%.2f, %.2f..%.2f, %.2f..%.2f), bones %zu", ext[0], ext[1], ext[2],
             sword.bmin[0], sword.bmax[0], sword.bmin[1], sword.bmax[1], sword.bmin[2], sword.bmax[2], sword.sk.names.size());
    }
    initKatana(A);
    thirdSlotLoaded = swordOk;
    swordOk = thirdSlotLoaded && slotThreeAvailable();
    hudOk = hudModel.load(A, "data/items/hud/hud");
    if (hudOk) {
        hudIdle = hudModel.clip(A, "idle");
        boneBars = hudModel.bone("main");   // слот main_attachment
        boneStats = hudModel.bone("arm02");   // слот arm02_attachment
        std::string names;
        for (auto& n : hudModel.sk.names) names += n + " ";
        LOGI("hud model: bones %s; bars %d stats %d idle %s", names.c_str(), boneBars, boneStats, hudIdle ? "ok" : "-");
    } else LOGI("hud model failed: %s", hudModel.error.c_str());
    return true;
}

// ---- граф путей: формат .waypoints (версия 3/4: байт 2 — число float в заголовке) ----
bool Game::loadWaypoints(const Archives& A, const std::string& rhm) {
    nav.p.clear(); nav.adj.clear();
    std::string dir = rhm.substr(0, rhm.rfind('/') + 1);
    std::string base = rhm.substr(dir.size()); base = base.substr(0, base.rfind('.'));
    std::vector<std::string> files = A.list(dir.c_str(), ".waypoints");
    std::sort(files.begin(), files.end(), [&](const std::string& a, const std::string& b) {
        bool ma = a.find(base + ".waypoints") != std::string::npos, mb = b.find(base + ".waypoints") != std::string::npos;
        return ma > mb; });
    for (auto& f : files) {
        if (f.compare(0, dir.size(), dir) != 0 || f.find('/', dir.size()) != std::string::npos) continue;   // только в папке уровня
        std::vector<uint8_t> d;
        if (!A.read(f, d) || d.size() < 20 || d[0] != 3) continue;
        size_t o = 3 + 4 * (size_t)d[2];
        auto u16 = [&](size_t at) { return (int)(d[at] | (d[at + 1] << 8)); };
        if (o + 4 > d.size()) continue;
        int n = u16(o), ne = u16(o + 2); o += 4;
        std::vector<float> P; bool bad = false;
        for (int i = 0; i < n && !bad; i++) {
            if (o + 17 > d.size()) { bad = true; break; }
            float v[3]; memcpy(v, &d[o + 4], 12); P.insert(P.end(), v, v + 3);
            int k = d[o + 16]; o += 17 + 2 * (size_t)k;
        }
        if (bad || o + (size_t)ne * 12 > d.size()) continue;
        std::vector<std::vector<std::pair<int, float>>> adj(n);
        for (int i = 0; i < ne; i++, o += 12) {
            float len; memcpy(&len, &d[o + 4], 4);
            int a = u16(o + 8), b = u16(o + 10);
            if (a >= n || b >= n) { bad = true; break; }
            adj[a].push_back({b, len}); adj[b].push_back({a, len});
        }
        if (bad) continue;
        nav.p = std::move(P); nav.adj = std::move(adj);
        LOGI("waypoints %s: %d узлов, %d рёбер", f.c_str(), n, ne);
        return true;
    }
    LOGI("waypoints: нет графа для %s", rhm.c_str());
    return false;
}

static bool losAB(const Collision& col, const float* a, const float* b) {
    float v[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l < 1e-3f) return true;
    for (float& x : v) x /= l;
    float t; return !col.raycast(a, v, l, t);
}

// ближайший узел графа, до которого видно (из 8 ближайших по расстоянию)
int Game::navNearest(const Collision& col, const float* pos) const {
    int n = (int)nav.adj.size();
    if (!n) return -1;
    int best[8]; float bd[8]; int cnt = 0;
    for (int i = 0; i < n; i++) {
        const float* q = &nav.p[3 * i];
        float dx = q[0] - pos[0], dy = q[1] - pos[1], dz = (q[2] - pos[2] - 1.f) * 2.f;
        float d = dx * dx + dy * dy + dz * dz;
        if (cnt < 8) { best[cnt] = i; bd[cnt++] = d; }
        else { int w = 0; for (int k = 1; k < 8; k++) if (bd[k] > bd[w]) w = k; if (d < bd[w]) { best[w] = i; bd[w] = d; } }
    }
    for (int a = 0; a < cnt; a++) for (int b = a + 1; b < cnt; b++) if (bd[b] < bd[a]) { std::swap(bd[a], bd[b]); std::swap(best[a], best[b]); }
    float o[3] = {pos[0], pos[1], pos[2] + 1.0f};
    for (int k = 0; k < cnt; k++) {
        const float* q = &nav.p[3 * best[k]];
        float t[3] = {q[0], q[1], q[2] + 0.3f};
        if (losAB(col, o, t)) return best[k];
    }
    return cnt ? best[0] : -1;
}

bool Game::navPath(int from, int to, std::vector<int>& out) const {
    out.clear();
    int n = (int)nav.adj.size();
    if (from < 0 || to < 0 || from >= n || to >= n) return false;
    std::vector<float> g(n, 1e30f); std::vector<int> prev(n, -1); std::vector<char> done(n, 0);
    auto h = [&](int i) { const float* a = &nav.p[3 * i]; const float* b = &nav.p[3 * to];
        return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); };
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<std::pair<float, int>>> q;
    g[from] = 0; q.push({h(from), from});
    while (!q.empty()) {
        int u = q.top().second; q.pop();
        if (done[u]) continue;
        done[u] = 1;
        if (u == to) break;
        for (auto& e : nav.adj[u]) {
            float ng = g[u] + e.second;
            if (ng < g[e.first]) { g[e.first] = ng; prev[e.first] = u; q.push({ng + h(e.first), e.first}); }
        }
    }
    if (!done[to]) return false;
    for (int v = to; v >= 0; v = prev[v]) out.push_back(v);
    std::reverse(out.begin(), out.end());
    return true;
}

// куда идти: прямо к цели, если видно, иначе по графу; лучи-щупы обходят углы, при застревании — шаг вбок
void Game::enemySteer(Enemy& e, const EnemyDef& df, const Collision& col, const float* target, float dt, float* dir) {
    float* p = e.body.pos;
    e.directT -= dt;
    if (e.directT <= 0) {
        e.directT = 0.2f + frand() * 0.1f;
        float a0[3] = {p[0], p[1], p[2] + 0.5f}, b0[3] = {target[0], target[1], target[2] + 0.5f};
        float a1[3] = {p[0], p[1], p[2] + 1.2f}, b1[3] = {target[0], target[1], target[2] + 1.2f};
        e.direct = fabsf(target[2] - p[2]) < 2.2f && losAB(col, a0, b0) && losAB(col, a1, b1);
    }
    float tg[3] = {target[0], target[1], target[2]};
    if (!e.direct && !nav.adj.empty()) {
        e.replanT -= dt;
        if ((e.path.empty() || e.replanT <= 0) && navBudget > 0) {
            navBudget--;
            e.replanT = 1.2f + frand() * 0.4f;
            int s = navNearest(col, p), g = navNearest(col, target);
            if (navPath(s, g, e.path)) {
                e.pathI = 0;
                float o[3] = {p[0], p[1], p[2] + 0.8f};   // срезать: самый дальний видимый узел из ближайших
                for (int i = std::min((int)e.path.size() - 1, 4); i > 0; i--) {
                    const float* q = &nav.p[3 * e.path[i]];
                    float t[3] = {q[0], q[1], q[2] + 0.3f};
                    if (fabsf(q[2] - p[2]) < 2.5f && losAB(col, o, t)) { e.pathI = i; break; }
                }
            } else e.path.clear();
        }
        if (!e.path.empty()) {
            while (e.pathI < (int)e.path.size()) {
                const float* q = &nav.p[3 * e.path[e.pathI]];
                float dx = q[0] - p[0], dy = q[1] - p[1];
                if (dx * dx + dy * dy < 1.1f * 1.1f && fabsf(q[2] - p[2]) < 2.6f) e.pathI++; else break;
            }
            if (e.pathI < (int)e.path.size()) memcpy(tg, &nav.p[3 * e.path[e.pathI]], 12);
        }
    } else e.path.clear();
    float dx = tg[0] - p[0], dy = tg[1] - p[1], l = sqrtf(dx * dx + dy * dy);
    float base = l > 1e-3f ? atan2f(dy, dx) : e.yaw;
    // застревание: за 0.8 с сдвинулся меньше чем на 0.35 м — шаг в сторону и новый путь
    e.progT += dt;
    if (e.progT >= 0.8f) {
        float mx = p[0] - e.progP[0], my = p[1] - e.progP[1];
        if (mx * mx + my * my < 0.35f * 0.35f && l > 1.5f) { e.sideT = 0.7f + frand() * 0.4f; e.sideSign = -e.sideSign; e.replanT = 0; e.direct = false; e.directT = 0.6f; }
        e.progT = 0; e.progP[0] = p[0]; e.progP[1] = p[1];
    }
    if (e.sideT > 0) { e.sideT -= dt; base += e.sideSign * 1.5708f; }
    // щупы: прямо и под углами ±0.6, ±1.2, ±1.8 — первый свободный, сначала в «свою» сторону
    e.avoidT -= dt;
    if (e.avoidT <= 0) {
        e.avoidT = 0.1f;
        float o[3] = {p[0], p[1], p[2] + 0.7f};
        float reach = std::min(1.4f + df.radius, l + 0.2f);
        const float offs[7] = {0, 0.6f, -0.6f, 1.2f, -1.2f, 1.8f, -1.8f};
        e.avoidA = 0;
        for (float a : offs) {
            float an = base + a * e.sideSign, v[3] = {cosf(an), sinf(an), 0}, t;
            if (!col.raycast(o, v, reach, t)) { e.avoidA = a * e.sideSign; break; }
            if (a == offs[6]) e.avoidA = 0;
        }
    }
    base += e.avoidA;
    dir[0] = cosf(base); dir[1] = sinf(base);
}

// семейство: 0 птицы, 1 гориллы, 2 киборги, 3 прочие
static int enemyFam(int def) {
    if (def == 0 || def == 1 || def == 3) return 0;
    if (def == 2 || def == 4 || def == 5 || def == 6) return 1;
    if (def >= 7 && def <= 10) return 2;
    return 3;
}

bool Game::startSpecial(Enemy& e, int spec, const char* anim, float turnK, bool root) {
    const Clip* c = models[e.model]->clip(*arch, anim);
    if (!c) return false;
    e.state = 6; e.st = 0; e.spec = spec; e.specHit = false; e.turnK = turnK; e.rootMove = root;
    e.lockYaw = e.yaw; e.procV[0] = e.procV[1] = 0; e.rmZ = 0;
    setAnim(e, anim, false);
    return true;
}

// уворот в свободную сторону (луч на 3 м на уровне пояса)
bool Game::tryDodge(Enemy& e, const Collision& col) {
    int fam = enemyFam(e.def);
    static const char* L[3][2] = {{"dodge_l", "big_trick_l"}, {"dodge_01_l", "dodge_02_l"}, {"dodge_l_02", "dodge_l_continuous"}};
    static const char* R[3][2] = {{"dodge_r", "big_trick_r"}, {"dodge_01_r", "dodge_02_r"}, {"dodge_r_02", "dodge_r_continuous"}};
    if (fam > 2) return false;
    float c = cosf(e.yaw), s = sinf(e.yaw);
    float o[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.8f}, t;
    float lv[3] = {-s, c, 0}, rv[3] = {s, -c, 0}, bv[3] = {-c, -s, 0};
    bool lOk = !col.raycast(o, lv, 3.f, t), rOk = !col.raycast(o, rv, 3.f, t), bOk = !col.raycast(o, bv, 3.f, t);
    int side = -1;   // 0 влево, 1 вправо, 2 назад
    if (lOk && rOk) side = frand() < 0.5f ? 0 : 1; else if (lOk) side = 0; else if (rOk) side = 1; else if (bOk && fam != 1) side = 2;
    if (side < 0) return false;
    if (side < 2 && fam != 1 && frand() < 0.2f) side = 2 * (bOk ? 1 : 0) + side * (bOk ? 0 : 1);   // иногда отскок назад
    const char* an = side == 2 ? "dodge_back" : (side == 0 ? L : R)[fam][frand() < 0.6f ? 0 : 1];
    if (fam == 2 && side < 2 && frand() < 0.15f) an = "trick";
    if (!startSpecial(e, 1, an, 0.25f, true)) return false;
    float sp = 3.2f / std::max(0.3f, clipLen(e.clip));   // запас на случай клипа без смещения
    e.procV[0] = side == 2 ? -sp : 0; e.procV[1] = side == 2 ? 0 : (side == 0 ? sp : -sp);
    e.dodgeCd = fam == 1 ? 3.f + frand() * 2.f : 1.3f + frand() * 1.5f;
    return true;
}

// смещение тела по вынесенному движению клипа (или по своему, если его нет) — сквозь столкновения тела
void Game::rootMotion(Enemy& e, const Collision& col, float dt) {
    float m0[4], m1[4];
    const Clip* c = e.clip;
    float dl[3] = {0, 0, 0};
    bool has = false;
    if (c && !c->motion.empty()) {
        float a[4], b[4]; c->motionAt(0, a); c->motionAt(1e9f, b);
        has = fabsf(b[0] - a[0]) + fabsf(b[1] - a[1]) > 0.3f;
        if (has) {
            c->motionAt(std::max(0.f, e.animT - dt), m0); c->motionAt(e.animT, m1);
            for (int k = 0; k < 3; k++) dl[k] = m1[k] - m0[k];
            e.rmZ = std::max(0.f, m1[2] - a[2]);
        }
    }
    float vx, vy;
    float an = e.lockYaw + MODEL_YAW, ca = cosf(an), sa = sinf(an);
    if (has) { vx = (ca * dl[0] - sa * dl[1]) / dt; vy = (sa * dl[0] + ca * dl[1]) / dt; }
    else {   // procV: x — вперёд, y — влево
        float cy = cosf(e.lockYaw), sy = sinf(e.lockYaw);
        vx = cy * e.procV[0] - sy * e.procV[1]; vy = sy * e.procV[0] + cy * e.procV[1];
    }
    float walk = 5.5f * std::max(0.05f, e.body.speedMul);
    e.body.vel[0] = vx; e.body.vel[1] = vy;
    float w[2] = {vx / walk, vy / walk};
    e.body.update(col, dt, w, false, false);
}

void Game::setAnim(Enemy& e, const char* name, bool loop) {
    if (!name) { e.loop = false; return; }   // нет такой анимации (смерть трупера) — замираем, тело падает
    const Clip* c = models[e.model]->clip(*arch, name);
    if (!c) { LOGI("anim missing: %s / %s", defs[e.def].name, name); if (e.clip) return; }
    e.clip = c; e.anim = name;
    e.animT = 0; e.loop = loop;
}

const Sfx& Game::voice(int set, int what) const {
    switch (set) {
    case 0: { const Sfx* v[5] = {&snd.birdWake, &snd.birdAttack, &snd.birdPain, &snd.birdDeath, &snd.none}; return *v[what]; }
    case 1: { const Sfx* v[5] = {&snd.gorWake, &snd.gorAttack, &snd.gorPain, &snd.gorDeath, &snd.gorStep}; return *v[what]; }
    case 2: { const Sfx* v[5] = {&snd.cybWake, &snd.cybAttack, &snd.cybPain, &snd.cybDeath, &snd.cybStep}; return *v[what]; }
    case 3: { const Sfx* v[5] = {&sZombTaunt, &sZombAttack, &sZombPain, &sZombDeath, &sZombStep}; return *v[what]; }
    case 4: { const Sfx* v[5] = {&sLeviEngine, &sLeviShoot, &sLeviPain, &sLeviBoom, &snd.none}; return *v[what]; }
    case 5: { const Sfx* v[5] = {&snd.mixerWake, &snd.none, &snd.mixerPain, &snd.mixerDeath, &snd.mixerStep}; return *v[what]; }
    default: return snd.none;
    }
}

void Game::playStep() {
    if (mix && snd.step.ok()) mix->play(snd.step.pick(), 0.25f, 0, false, 0.95f + frand() * 0.1f);
}

void Game::hurtPlayer(float dmg, const float* from) {
    if (!god) { float ab = std::min(armor, dmg * 0.6f); armor -= ab; health -= dmg - ab; }
    playerHit(dmg, from);
}

void Game::setUnlockAll(bool enabled) {
    unlockAll = enabled;
    swordOk = thirdSlotLoaded && slotThreeAvailable();
    if (!slotThreeAvailable() && katana) selectWeapon(curGun);
    for (int i = 0; i < 2; ++i) {
        if (curMode[i] < availableModes(i)) continue;
        curMode[i] = 0;
        if (i == curGun && !modes[i].empty()) {
            switchClip = nullptr; switchT = 0;
            applyMode();
        }
    }
    LOGI("progress: unlock=%d modes=%d/%d slot3=%d upgrades=%d xp=%.0f",
         (int)enabled, availableModes(0), availableModes(1), (int)slotThreeAvailable(), totalUpgrades(), xp);
}

int Game::upgradeCost(int index) const {
    if (index < 0 || index > 2) return -1;
    return index == 2 ? 150 + upgradeLevel[index] * 75 : 100 + upgradeLevel[index] * 50;
}

bool Game::purchaseUpgrade(int index) {
    int cost = upgradeCost(index);
    if (cost < 0 || xp < cost || upgradeLevel[index] >= upgradeMax) return false;
    xp -= cost;
    if (index < 2) {
        for (auto& m : modes[index]) { m.damage *= 1.15f; m.splash *= 1.15f; }
    } else {
        armorBonus += 15.f;
        armor = std::min(maxArmor(), armor + 15.f);
    }
    upgradeLevel[index]++;
    swordOk = thirdSlotLoaded && slotThreeAvailable();
    LOGI("progress: branch=%d tier=%d paid=%d xp=%.0f modes=%d/%d slot3=%d",
         index, upgradeLevel[index], cost, xp, availableModes(0), availableModes(1), (int)slotThreeAvailable());
    return true;
}

// выстрел врага из «ствола» перед грудью в точку target (глаза игрока)
void Game::enemyFire(Enemy& e, const EnemyDef& df, const float* target, const Collision& col) {
    float c = cosf(e.yaw), s = sinf(e.yaw);
    float mz[3] = {e.body.pos[0] + c * 0.65f + s * 0.2f, e.body.pos[1] + s * 0.65f - c * 0.2f, e.body.pos[2] + df.height * 0.7f};
    float d[3] = {target[0] - mz[0], target[1] - mz[1], target[2] - mz[2]};
    float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dist < 1e-3f) return;
    for (float& x : d) x /= dist;
    auto jit = [&](float a, float* o) {   // Missrate: случайное отклонение
        for (int k = 0; k < 3; k++) o[k] = d[k] + (frand() * 2 - 1) * a;
        float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]); for (int k = 0; k < 3; k++) o[k] /= l;
    };
    {   // вспышка выстрела
        DynLight L; memcpy(L.pos, mz, 12);
        bool blue = df.shot == 5;
        L.col[0] = blue ? 0.4f : 1.f; L.col[1] = blue ? 0.9f : 1.f; L.col[2] = blue ? 1.5f : 0.6f;   // light_w1_gun: (1, 1, 0.6), AttenuationEnd 3.5
        L.r = 3.5f; L.life = L.maxLife = 0.06f;
        dlights.push_back(L);
    }
    const Sfx* sfx = df.shot == 2 ? &snd.shotShotgun : df.shot == 3 ? &snd.shotRocket : df.shot == 4 ? &snd.shotGren :
                     df.shot == 5 ? &snd.shotPlasma : df.sfx == 0 ? &snd.shotStacker : &snd.shotBolt;
    if (df.sfx == 4) {   // levi: минигун — звук очереди один раз, ракеты — каждая
        if (df.shot == 3) at(sLeviRocket.ok() ? sLeviRocket : snd.shotRocket, mz, 0.9f, 70);
        else if (e.burstLeft == df.burst) at(sLeviShoot.ok() ? sLeviShoot : snd.shotStacker, mz, 0.9f, 70);
    } else at(*sfx, mz, 0.8f, 60);
    if (df.shot == 2) {   // дробь: 8 дробин мгновенно, урон за каждую попавшую
        int hits = 0;
        for (int i = 0; i < 8; i++) {
            float o[3]; jit(0.07f, o);
            float t = dist; bool wall = col.raycast(mz, o, dist, t);
            float w[3] = {target[0] - 0.f - mz[0], target[1] - mz[1], target[2] - 0.4f - mz[2]};
            float pr = w[0] * o[0] + w[1] * o[1] + w[2] * o[2];
            float q[3] = {mz[0] + o[0] * pr - target[0], mz[1] + o[1] * pr - target[1], mz[2] + o[2] * pr - (target[2] - 0.4f)};
            bool hitP = pr > 0 && q[0] * q[0] + q[1] * q[1] + q[2] * q[2] < 0.55f * 0.55f && (!wall || t >= pr);
            if (hitP) hits++;
            Tracer tr; memcpy(tr.a, mz, 12);
            float len = hitP ? pr : (wall ? t : 40.f);
            for (int k = 0; k < 3; k++) tr.b[k] = mz[k] + o[k] * len;
            tr.life = tr.maxLife = 0.07f;
            tracers.push_back(tr);
            if (!hitP && wall && i < 3) { float hp[3] = {tr.b[0], tr.b[1], tr.b[2]}; spawnImpact(hp, col.hitN, true, false); }
        }
        while (tracers.size() > 32) tracers.erase(tracers.begin());
        if (hits) hurtPlayer(hits * df.shotDmg, mz);
        return;
    }
    EnemyShot sh; memcpy(sh.pos, mz, 12); memcpy(sh.from, mz, 12);
    sh.kind = df.shot; sh.dmg = df.shotDmg; sh.radius = 0; sh.grav = 0; sh.ttl = 4;
    float o[3];
    if (df.shot == 4) {   // граната навесом: время полёта по горизонтальной скорости 13 м/с
        sh.grav = 9.8f; sh.radius = 4.5f; sh.ttl = 6;
        float hx = target[0] - mz[0], hy = target[1] - mz[1], hz = target[2] - 1.2f - mz[2];
        float hd = sqrtf(hx * hx + hy * hy) + (frand() * 2 - 1) * 1.2f;
        float T = std::max(0.6f, hd / 13.f), a = atan2f(hy, hx) + (frand() * 2 - 1) * 0.05f;
        float vh = hd / T;
        sh.vel[0] = cosf(a) * vh; sh.vel[1] = sinf(a) * vh; sh.vel[2] = hz / T + 0.5f * sh.grav * T;
    } else {
        float sp = df.shot == 3 ? (df.fly ? 10.f : 16.f) : df.shot == 5 ? 24.f : 30.f;   // levi_rocket Speed 10
        jit(df.shot == 3 ? 0.02f : df.fly ? 0.07f : 0.035f, o);   // минигун levi бьёт веером
        if (df.shot == 3) sh.radius = 4.f;
        for (int k = 0; k < 3; k++) sh.vel[k] = o[k] * sp;
    }
    eshots.push_back(sh);
}

void Game::updateEnemyShots(Level& lvl, const Player& pl, float dt) {
    const Collision& col = lvl.col;
    float pc[3] = {pl.pos[0], pl.pos[1], pl.pos[2] + 0.9f};
    for (size_t i = 0; i < eshots.size();) {
        EnemyShot& s = eshots[i];
        s.age += dt; s.ttl -= dt;
        s.vel[2] -= s.grav * dt;
        float v[3] = {s.vel[0] * dt, s.vel[1] * dt, s.vel[2] * dt};
        float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        int hit = 0;   // 1 игрок, 2 стена
        if (l > 1e-5f) {
            float d[3] = {v[0] / l, v[1] / l, v[2] / l}, t = l;
            bool wall = col.raycast(s.pos, d, l, t);
            float seg = wall ? t : l;
            float w[3] = {pc[0] - s.pos[0], pc[1] - s.pos[1], pc[2] - s.pos[2]};
            float pr = std::max(0.f, std::min(seg, w[0] * d[0] + w[1] * d[1] + w[2] * d[2]));
            float q[3] = {s.pos[0] + d[0] * pr - pc[0], s.pos[1] + d[1] * pr - pc[1], s.pos[2] + d[2] * pr - pc[2]};
            if (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] < 0.5f * 0.5f) { hit = 1; for (int k = 0; k < 3; k++) s.pos[k] += d[k] * pr; }
            else if (wall) { hit = 2; for (int k = 0; k < 3; k++) s.pos[k] += d[k] * std::max(0.f, t - 0.05f); }
            else for (int k = 0; k < 3; k++) s.pos[k] += v[k];
            if (hit == 2 && s.kind == 4 && s.age < 2.5f && col.hitN[2] < 0.6f) {   // граната отскакивает от стен, взрывается на полу
                s.vel[0] *= -0.4f; s.vel[1] *= -0.4f; hit = 0;
            }
        }
        if (!hit && s.ttl > 0) { i++; continue; }
        if (s.radius > 0) {
            at(s.kind == 4 ? snd.explGren : snd.explRocket, s.pos, 1.0f, 80);
            explode(lvl, s.pos, s.dmg * 0.4f, s.radius, 1.8f, 0.8f, 0.25f, s.dmg, 0);
        } else if (hit == 1) {
            hurtPlayer(s.dmg, s.from);
        } else if (hit == 2) {
            if (s.kind == 5) glow(s.pos, 0.25f, 0.4f, 1.2f, 1.8f, 0.15f, 0.4f);
            spawnImpact(s.pos, col.hitN, s.kind != 5, false);
        }
        eshots.erase(eshots.begin() + i);
    }
}

void Game::at(const Sfx& s, const float* pos, float vol, float range) {
    if (mix && s.ok()) mix->play3d(s.pick(), pos, vol, range, 0.96f + frand() * 0.08f);
}

const Sfx* Game::pickupSound(const std::string& n) const {
    if (n == "health_large") return &snd.hpLarge;
    if (n == "health_small") return &snd.hpSmall;
    if (n == "energy_large") return &snd.enLarge;
    if (n == "energy_small") return &snd.enSmall;
    if (n == "xp_large") return &snd.xpLarge;
    if (n == "xp_small") return &snd.xpSmall;
    return nullptr;
}

void Game::stopSounds() {
    avatarItem.silence(mix);
    if (mix && fireVoice) mix->stopVoice(fireVoice);
    if (mix && elecVoice) mix->stopVoice(elecVoice);
    fireVoice = 0; elecVoice = 0;
}

// Числа урона и расхода — из скриптов оригинала. Здоровье наших врагов задано в «своих» единицах
// (пулемёт 14 за попадание при 4.8 в скрипте), поэтому урон умножается на DMG.
static const float DMG = 14.f / 4.8f;
static void enemyMatrix(const Enemy& e, float* m, float tilt = 0);

void Game::initModes() {
    auto S = [&](const char* bank, const char* prefix) { Sfx f; f.v = lib.group(bank, prefix); return f; };
    const std::set<std::string> rocketBody = {"00_body_new01", "00_body_new02"};
    std::set<std::string> hMinigun = {"02_shotgun_9", "02_shotgun_10", "04_grenade_laucher_3", "04_grenade_laucher_4", "04_grenade_laucher_5", "00_body_new01", "00_body_new02"};
    std::set<std::string> rifle = {"01_rifle_3", "01_rifle_4", "01_rifle_5", "01_rifle_6", "01_rifle_7"};
    std::set<std::string> rocket;
    for (int i = 6; i <= 22; i++) rocket.insert("05_rocket_launcher_" + std::to_string(i));
    rocket.insert("00_body_new01"); rocket.insert("00_body_new02");
    std::set<std::string> stickyG = {"03b_sticky_grenade_1", "03b_sticky_grenade_2", "03b_sticky_grenade_3", "03b_sticky_grenade_4", "03b_sticky_grenade_5", "03b_sticky_grenade_6"};
    auto U = [](std::initializer_list<std::set<std::string>> l) { std::set<std::string> r; for (auto& x : l) r.insert(x.begin(), x.end()); return r; };
    std::set<std::string> hGrenade = U({{"02_shotgun_9", "02_shotgun_10"}, rifle, rocket});
    std::set<std::string> hShotgun = U({{"04_grenade_laucher_3", "04_grenade_laucher_4", "04_grenade_laucher_5", "01_rifle_2"}, rifle, stickyG, rocket});
    std::set<std::string> hRocket = U({{"02_shotgun_9", "02_shotgun_10", "04_grenade_laucher_3", "04_grenade_laucher_4", "04_grenade_laucher_5", "01_rifle_2"}, rifle, stickyG});
    std::set<std::string> hSticky = U({rifle, rocket, {"02_shotgun_9", "02_shotgun_10"}});
    //                 имя                 оружие вид перезарядка расход урон  взрыв радиус скорость грав.  покой              выстрел               переходы
    modes[0] = {
        {"minigun",         0, 0, 0.11f, 0.5f,  4.8f,  0,     0,    0,    0,    "automatic_idle",   "automatic_fire_barrel", "automatic",  S("player_comp", "minigun_v3_stereo"), hMinigun},
        {"shotgun",         0, 1, 1.2f,  9.f,   40.f,  0,     12.5f, 0,   0,    "shotgun_idle",     "shotgun_fire",          "shotgun",    S("player_comp", "shotgun_shot"), hShotgun},
        {"grenade",         0, 2, 2.0f,  13.f,  0,     98.f,  5.0f, 16.f, 9.8f, "granatnik_idle",   "granatnik_fire",        "granatnik",  S("player_comp", "grenade_launch"), hGrenade},
        {"rocket",          0, 3, 2.7f,  24.f,  0,     150.f, 4.0f, 28.f, 0,    "rakietnica_idle",  "rakietnica_fire",       "rakietnica", S("player_comp", "rocket_launcher"), hRocket},
        {"sticky",          0, 4, 1.6f,  14.f,  0,     90.f,  4.0f, 17.f, 9.8f, "sticky_idle",      "sticky_fire",           "sticky",     S("player_comp", "sticky_0"), hSticky},
    };
    modes[1] = {
        {"plasma gun",      1, 5, 0.1f,  0.65f, 4.5f,  0,     0,    40.f, 0,    "plasma_idle",      "plasma_fire",           "", S("player_comp", "plasma_shot"), {}},
        {"electric gun",    1, 6, 0.1f,  0.7f,  3.6f,  0,     7.f,  0,    0,    "electric_idle",    "electric_fire",         "", Sfx{}, {}},
        {"plasma grenade",  1, 2, 2.0f,  15.f,  0,     100.f, 5.5f, 16.f, 9.8f, "grenade_idle",     "grenade_fire",          "", S("player_comp", "plasma_grenade"), {}},
        {"laser",           1, 7, 2.0f,  14.f,  90.f,  0,     0,    0,    0,    "laser_idle",       "laser_fire",            "", S("player_comp", "laser_shot"), {}},
        {"x-ray",           1, 9, 1.0f,  7.25f, 0,     32.f,  1.5f, 13.f, 0,    "x-ray_idle",       "x-ray_fire",            "", S("player_comp", "x-ray_shoot"), {}},
    };
    (void)rocketBody;
    // NRG: подсетки эффектов fx1_plasma..fx5_xray (Temp_HideParts) — светящиеся сферы без своего шейдера, скрываем
    std::set<std::string> fx;
    for (auto& sb : guns[1].subs) { std::string n = sb.name; for (auto& ch : n) ch = (char)tolower(ch); if (n.rfind("fx", 0) == 0) fx.insert(n); }
    // Temp_ShowParts из weapon_modes_electric.inc: plasma — fx1 (сфера), electric — fx2 (звезда), grenade — fx4 (ячейка),
    // laser — fx3 (цилиндр), x-ray — fx5 (узел); стеклянная сфера fx0_base видна всегда
    static const char* SHOW[5] = {"fx_1_", "fx_2_", "fx_4_", "fx_3_", "fx_5_"};
    for (size_t i = 0; i < modes[1].size() && i < 5; i++) {
        modes[1][i].hide.clear();
        for (auto& n : fx) if (n.rfind(SHOW[i], 0) != 0 && n.find("refraction") == std::string::npos) modes[1][i].hide.insert(n);
    }
    LOGI("NRG fx parts hidden: %zu", fx.size());
}

// клипы и скрытые части текущего режима
void Game::applyMode() {
    WeaponMode& m = mode();
    SkinnedModel& g = guns[curGun];
    if (!gunsOk[curGun]) return;
    gunIdle = g.clip(*arch, m.idle);
    gunFire = g.clip(*arch, m.fire);
    {   // база имени режима: automatic_idle -> automatic, laser_idle -> laser
        std::string b = m.idle; size_t p = b.rfind("_idle"); if (p != std::string::npos) b = b.substr(0, p);
        gunReload = nullptr; gunAfter = nullptr;
        auto has = [&](const std::string& n) { std::vector<uint8_t> d; return arch->has(g.dir + "animations/" + n + ".hkt"); };
        if (curGun == 0 && b != "automatic" && has(b + "_reload")) gunReload = g.clip(*arch, b + "_reload");
        if (curGun == 1 && b == "laser" && has("laser_load")) gunReload = g.clip(*arch, "laser_load");
        if ((b == "automatic" || b == "plasma") && has(b + "_after_fire")) gunAfter = g.clip(*arch, b + "_after_fire");
        loadGunEvents(gunFire, m.fire);
        if (gunReload) loadGunEvents(gunReload, curGun == 0 ? b + "_reload" : "laser_load");
        if (gunAfter) loadGunEvents(gunAfter, b + "_after_fire");
    }
    g.setHidden(m.hide);
    LOGI("weapon %s/%s: idle %s fire %s", curGun ? "NRG" : "CLN", m.name, gunIdle ? "ok" : "-", gunFire ? "ok" : "-");
}

// PlaySound из animations/<клип>.nut (Sound = @"player/player/weapons/rocket/rocket_reload", time = 0.012)
void Game::loadGunEvents(const Clip* c, const std::string& name) {
    if (!c || gunEvents.count(c) || !arch) return;
    std::vector<GunEv>& ev = gunEvents[c];
    std::vector<uint8_t> d;
    if (!arch->read(guns[curGun].dir + "animations/" + name + ".nut", d)) return;
    std::string s(d.begin(), d.end());
    size_t p = 0;
    while ((p = s.find("Sound = @\"", p)) != std::string::npos) {
        p += 10; size_t e = s.find('"', p); if (e == std::string::npos) break;
        std::string path = s.substr(p, e - p);
        size_t tp = s.find("time = ", e); float t = tp != std::string::npos ? (float)atof(s.c_str() + tp + 7) : 0.f;
        std::string last = path.substr(path.rfind('/') + 1);
        GunEv g; g.t = t;
        for (const char* bank : {"player_comp", "player"}) { g.s.v = lib.group(bank, last); if (g.s.ok()) break; }
        if (g.s.ok()) ev.push_back(g);
        p = e;
    }
    LOGI("gun anim %s: %zu звуков", name.c_str(), ev.size());
}

// выстрел доигрывает клип целиком, затем перезарядка (растянута на остаток Reload режима) или after_fire после очереди
void Game::updateGunAnim(float dt) {
    const WeaponMode& wm = mode();
    const Clip* c = gunIdle; float ct = gunT; bool loop = true;
    bool loopFire = wm.kind == 0 || wm.kind == 6 || wm.kind == 5;
    if (fireHold > 0) releaseT = 0; else releaseT += dt;
    if (switchClip) { c = switchClip; ct = clipLen(switchClip) - switchT; loop = false; }
    else if (loopFire && fireHold > 0 && gunFire) { c = gunFire; ct = fireHold; }
    else if (loopFire && gunAfter && lastShot < 5.f && releaseT < clipLen(gunAfter)) { c = gunAfter; ct = releaseT; loop = false; }
    else if (!loopFire && gunFire) {
        float fl = clipLen(gunFire), fd = fl, rd = 0, rl = gunReload ? clipLen(gunReload) : 0;
        if (gunReload) { fd = std::min(fl, wm.reload * 0.5f); rd = std::max(0.25f, wm.reload - fd); }
        if (lastShot < fd) { c = gunFire; ct = lastShot * fl / fd; loop = false; }
        else if (gunReload && lastShot < fd + rd) { c = gunReload; ct = (lastShot - fd) * rl / rd; loop = false; }
    }
    if (c != gunCur) {   // плавный переход из текущей позы
        if (gunCur && !gunLast.empty()) { gunFrom = gunLast; gunBlend = 0; }
        gunCur = c; gunPrevCt = -1;
    }
    // звуки событий клипа
    if (mix && c && !loop && !avatarAmmoActive()) {
        auto it = gunEvents.find(c);
        if (it != gunEvents.end()) for (auto& e : it->second) if (e.t > gunPrevCt && e.t <= ct) mix->play(e.s.pick(), 0.55f);
    }
    gunPrevCt = ct; gunCt = ct; gunLoop = loop;
    gunBlend = std::min(1.f, gunBlend + dt / 0.12f);
}

void Game::selectWeapon(int g) {
    if (!gunsOk[g] || (g == curGun && !katana)) return;
    stopSounds();
    katana = false; kickY = kickP = kickR = 0; kWindV = 0; kKickT = 9.f;
    curGun = g;
    applyMode();
    switchClip = nullptr; switchT = 0.45f; gunT = 0; modeShowT = 2.f;
    if (mix) { const Sfx& s = g ? snd.selectE : snd.selectK; if (s.ok()) mix->play(s.pick(), 0.7f); }
}

void Game::nextMode(int dir) {
    if (switchT > 0 || katana) return;
    const int n = modeCount();
    if (n <= 1) return;
    const int from = curMode[curGun], to = (from + dir % n + n) % n;
    if (from == to) return;
    stopSounds();
    SkinnedModel& g = guns[curGun];
    switchClip = nullptr;
    if (curGun == 0 && gunsOk[0]) {
        // переход X_to_Y из animations оружия; во время него видны части обоих режимов
        std::string a = std::string(modes[0][from].anim) + "_to_" + modes[0][to].anim;
        switchClip = g.clip(*arch, a);
        std::set<std::string> both;
        for (auto& x : modes[0][from].hide) if (modes[0][to].hide.count(x)) both.insert(x);
        g.setHidden(both);
    }
    curMode[curGun] = to;
    switchT = switchClip ? clipLen(switchClip) : 0.3f;
    gunT = 0; modeShowT = 2.f;
    if (mix) { const Sfx& s = curGun ? snd.switchE : snd.switchK; if (s.ok()) mix->play(s.pick(), 0.7f); }
    if (!switchClip) applyMode();
    LOGI("mode -> %s (%s, %.2f s)", modes[curGun][to].name, switchClip ? "transition" : "instant", switchT);
}

void Game::glow(const float* p, float size, float r, float g, float b, float life, float grow) {
    Particle q{};
    memcpy(q.pos, p, sizeof q.pos);
    const bool electric = b > r;
    q.tex = electric ? 23 : 2;
    q.frame = electric ? 0 : rand() % 9;
    q.add = 1;
    q.size = size * (electric ? 0.72f : 0.85f);
    q.grow = grow * 0.55f;
    q.life = q.maxLife = life;
    q.col[0] = r; q.col[1] = g; q.col[2] = b;
    q.alpha = 0.78f;
    q.vel[2] = electric ? 0.f : 0.9f;
    q.grav = electric ? 0.f : -1.6f;
    q.rot = electric ? frnd(0.f, 6.28f) : frnd(-0.4f, 0.4f);
    q.rotV = electric ? frnd(-18.f, 18.f) : frnd(-0.7f, 0.7f);
    addPart(q);
}

// луч против врагов (две сферы на тело); возвращает индекс или -1
int Game::rayEnemies(const float* o, const float* d, float maxT, float& bt) const {
    int best = -1; bt = maxT;
    for (size_t i = 0; i < enemies.size(); i++) {
        const Enemy& e = enemies[i];
        if (e.state == 4) continue;
        const EnemyDef& df = defs[e.def];
        for (float hf : {0.35f, 0.75f}) {
            float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + df.height * hf};
            float r = std::max(df.radius, df.height * 0.32f);
            float oc[3] = {o[0] - c[0], o[1] - c[1], o[2] - c[2]};
            float b = oc[0] * d[0] + oc[1] * d[1] + oc[2] * d[2];
            float cc = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - r * r;
            float disc = b * b - cc;
            if (disc < 0) continue;
            float t = -b - sqrtf(disc);
            if (t < 0 && cc < 0) t = 0;   // начало луча внутри
            if (t >= 0 && t < bt) { bt = t; best = (int)i; }
        }
    }
    return best;
}

void Game::detachGorilla(Enemy& e, uint8_t part) {
    using G = GorillaDamage;
    if (!part || (part & e.gorilla.detached)) return;
    SkinnedModel& m = *models[e.model];
    auto d = std::make_shared<Enemy::Debris>();
    if (e.clip) e.clip->sample(e.animT, e.loop, m.sk, pose); else pose = m.sk.ref;
    skinPalette(m.sk, pose, world, d->pal);
    enemyMatrix(e, d->M0, 0.f);
    const float* M = d->M0;
    float p[3] = {};
    float totalWeight = 0.f;
    for (size_t i = 0; i < m.pieces.size(); ++i) {
        const auto& s = m.subs[m.pieces[i].sub];
        if (s.part != part || s.bone < 0 || (size_t)s.bone >= d->pal.size() / 16) continue;
        const float* B = d->pal.data() + 16 * s.bone;
        float c[3];
        for (int q = 0; q < 3; ++q) c[q] = B[q] * s.c[0] + B[4+q] * s.c[1] + B[8+q] * s.c[2] + B[12+q];
        for (int q = 0; q < 3; ++q) p[q] += s.triCount * (M[q] * c[0] + M[4+q] * c[1] + M[8+q] * c[2] + M[12+q]);
        totalWeight += s.triCount;
        d->idx.push_back((int)i);
    }
    const float x = cosf(e.yaw), y = sinf(e.yaw);
    const bool plate = part == G::Belly;
    float side = part == G::Left ? -1.f : 1.f;
    if (totalWeight > 0) {
        for (float& a : p) a /= totalWeight;
        if (!plate) side = ((p[0] - M[12])*y - (p[1] - M[13])*x < 0) ? -1.f : 1.f;
        // A plate or arm is a single rigid assembly, including all its fingers.
        d->c0.assign(p, p + 3); d->pos = d->c0;
        // Clear the large outer walking supports before the arm starts falling.
        float out = plate ? 3.8f : 2.3f, lateral = plate ? frnd(-1.6f,1.6f) : 8.5f * side;
        d->vel = {out*x + lateral*y, out*y - lateral*x, plate ? 3.1f : 5.3f};
        d->R = {1,0,0,0,1,0,0,0,1};
        d->w = {frnd(-6.f,6.f), side*8.f, frnd(-4.f,4.f)};
        d->rest = {0}; d->radius = plate ? .17f : .23f;
        d->previous = e.deb; e.deb = d;
        e.gorilla.detached |= part;
    } else {
        // Older rigs may be a single mesh. Throw a metal shard without hiding
        // the entire torso or delaying the kill while waiting for missing parts.
        p[0] = M[12] + .42f*x; p[1] = M[13] + .42f*y; p[2] = M[14] + 1.62f;
        Particle chip{};
        memcpy(chip.pos,p,12); chip.vel[0] = 3.8f*x; chip.vel[1] = 3.8f*y; chip.vel[2] = 3.f;
        chip.life = chip.maxLife = 1.5f; chip.size = .32f; chip.grav = 13.f; chip.rotV = 8.f;
        chip.col[0] = .68f; chip.col[1] = .72f; chip.col[2] = .77f;
        chip.alpha = 1.f; chip.tex = 5; chip.frame = rand()%25; addPart(chip);
    }
    // The light stays at the severed joint; the solid mesh follows its own path.
    const size_t joint = part == G::Left ? 15 : 20;
    if (!plate && joint < world.size()/16) {
        const float* J = world.data() + joint*16;
        for (int q = 0; q < 3; ++q) p[q] = M[q]*J[12] + M[4+q]*J[13] + M[8+q]*J[14] + M[12+q];
    }
    float n[3] = {x, y, .35f};
    spawnImpact(p, n, false, true);
    if (!plate) {
        float sideDir[3] = {side*y, -side*x, .75f};
        spawnImpact(p, sideDir, false, true);
    }
    glow(p, .53f, 1.6f, .8f, .32f, .34f, .45f);
    DynLight l{};
    l.pos[0] = p[0] + .25f*x; l.pos[1] = p[1] + .25f*y; l.pos[2] = p[2];
    l.col[0] = 2.2f; l.col[1] = 1.1f; l.col[2] = .42f;
    l.r = 3.8f; l.life = l.maxLife = .44f;
    dlights.push_back(l);
    at(snd.impactEnemy, p, .85f, 36);
    unsigned visible = 0, removed = 0;
    for (const auto& s : m.subs) if (s.visible && s.tex && s.triCount && !s.fx) {
        if (G::visible(s.part, e.gorilla.detached)) ++visible;
        else if (s.part != G::Cracked) ++removed;
    }
    LOGI("gorilla: %s detached, %zu meshes, mask %u, removed=%u visible=%u", plate ? "plate" : part == G::Left ? "left arm" : "right arm", d->idx.size(), (unsigned)e.gorilla.detached, removed, visible);
}

void Game::stepGorilla(Level& lvl, Enemy& e, float dt) {
    using G = GorillaDamage;
    auto event = e.gorilla.step(e.hp, defs[e.def].hp, dt);
    if (event == G::Plate) detachGorilla(e, G::Belly);
    else if (event == G::ArmCheck) {
        unsigned available = 0;
        const auto& m = *models[e.model];
        for (const auto& p : m.pieces) available |= m.subs[p.sub].part;
        float roll = frand();
#ifdef HR_PC
        if (e.gorillaPreview) roll = .5f; // right arm flies out on the unobstructed side of the preview
#endif
        auto arm = G::chooseArm(roll, available);
        if (arm) detachGorilla(e, arm);
        else LOGI("gorilla: arm retained");
    } else if (event == G::Death) {
        LOGI("gorilla: death, mask %u, spawn %d", (unsigned)e.gorilla.detached, e.spawnEnt);
        finishEnemy(lvl, e, 0.f, false);
    }
}

#ifdef HR_PC
bool Game::testGorilla(Level& level, const float* feet, float yaw, int phase) {
    if (phase == 0) {
        SpawnInfo s{}; s.chain = "gorilla_melee"; s.yaw = yaw;
        if (!addEnemy(s, feet, -1, false)) return false;
        enemies.back().gorillaPreview = true;
        LOGI("gorilla preview: HP %.0f", enemies.back().hp);
        return true;
    }
    for (int i = (int)enemies.size() - 1; i >= 0; --i) {
        Enemy& e = enemies[i];
        if (!e.gorillaPreview || e.state == 4) continue;
        const float hp = defs[e.def].hp;
        float target = phase == 1 ? .60f * hp : phase == 2 ? .30f * hp : phase == 3 ? 0.f : -10.f * hp;
        if (e.hp > target) damageEnemy(level, i, e.hp - target, nullptr, true);
        return true;
    }
    return false;
}
#endif

void Game::finishEnemy(Level& lvl, Enemy& e, float dmg, bool heavy) {
    if (e.state == 4) return;
    const EnemyDef& df = defs[e.def];
    e.state = 4; e.st = 0;
    if (!df.neutral) ++kills;
    if (e.spawnEnt >= 0) worldEv.push_back({e.spawnEnt, "\x01"});
    if (df.neutral) {
        float p[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 1.f};
        spawnExplosion(lvl.col, p, 1.8f, false); // particles only
        at(voice(df.sfx, 3), p, .75f, 30);
        startRagdoll(e);
        if (!e.rag) e.gone = true;
        return;
    }
    if (df.sfx == 3) {   // зомби: лужа крови; разрез или сильный удар — тело рвётся на части
        float o[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.6f}, dn[3] = {0, 0, -1}, t;
        if (lvl.col.raycast(o, dn, 3.f, t)) { float hp[3] = {o[0], o[1], o[2] - t}; addDecal(hp, lvl.col.hitN, frnd(1.2f, 1.8f), 20 + rand() % 2, 1.f); }
        e.gib = cutHit ? 1 : (dmg >= 65.f ? 2 : 0);
    } else oilPool(lvl, e.body.pos, df.sfx == 1 ? 3.f : 1.6f);
    startRagdoll(e);
    if (!e.rag) setAnim(e, frand() < 0.5f ? df.death1 : df.death2, false);
    if (df.suicide) e.boomAt = 0.05f + frand() * 0.1f;   // LotsADamage: взрыв через 0.05–0.15 с
    else at(voice(df.sfx, 3), e.body.pos, 1.0f, 60);
    if (df.sfx == 3 && heavy && sZombGib.ok()) at(sZombGib, e.body.pos, 0.9f, 50);   // SoundGib
    xp += df.xp;
    drop(lvl, e);
}

void Game::damageEnemy(Level& lvl, int i, float dmg, const float* at3, bool heavy) {
    Enemy& e = enemies[i];
    lvlGore = &lvl;
    if (e.state == 4 || (defs[e.def].sfx == 1 && e.hp <= 0.f)) return;
    e.hp -= dmg; e.flash = 1; hitMark = 0.15f;
    if (at3 && lastEye[2] > -1e8f) {   // направление выстрела — для толчка трупа
        float d[3] = {at3[0] - lastEye[0], at3[1] - lastEye[1], at3[2] - lastEye[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l > 1e-3f) { for (int k = 0; k < 3; k++) e.hitDir[k] = d[k] / l; e.hitK = heavy ? 1.f : 0.5f; }
    }
    if (at3 && frand() < 0.5f) at(defs[e.def].sfx == 3 && sZombHit.ok() ? sZombHit : snd.impactEnemy, at3, 0.45f);
    const EnemyDef& df = defs[e.def];
    if (at3) {
        if (df.sfx == 3) {   // зомби-люди: кровь (fx_splat_blood_zombie_hit), разрез — струя и куски (fx_blood_zombie_gib)
            const float* gd = cutHit ? cutDir : e.hitDir;
            gore(lvl, at3, gd, cutHit ? 1 : 0);
        } else oilHit(lvl, e, at3);
    }
    // Frozen robots can still take damage. Do not replace their animation,
    // interrupt a scripted plan or reset AI timers on a non-fatal hit.
    if (e.empLeft > 0.f && e.hp > 0.f) {
        if (df.sfx == 1) stepGorilla(lvl, e, 0.f);
        return;
    }
    if (e.hp <= 0.f) { e.empLeft = 0.f; e.empWake = false; }
    if (df.neutral) {
        if (e.hp <= 0.f) finishEnemy(lvl, e, dmg, heavy);
        else {
            if (e.hurtT > .3f) at(voice(df.sfx, 2), e.body.pos, .68f, 28);
            e.hurtT = 0.f; e.state = 3; e.st = 0.f;
            setAnim(e, df.hit, false);
        }
        return;
    }
    if (e.state == 0) { e.state = 1; e.st = 0; setAnim(e, df.run, true); at(voice(df.sfx, 0), e.body.pos, 0.8f); }
    if (df.sfx == 1) stepGorilla(lvl, e, 0.f);
    if (e.hp <= 0) {
        if (df.sfx != 1) finishEnemy(lvl, e, dmg, heavy);
        else if (e.state != 4) { e.state = 3; e.st = 0.f; setAnim(e, df.hit, false); }
    } else if ((e.hurtT = 0, true) && e.state != 2 && e.state != 5 && e.state != 6 &&
               e.state != 7 && df.radius <= 0.5f && frand() < (heavy ? 0.72f : 0.28f)) {
        // Мелкие противники иногда переживают тяжёлое попадание: сбиваются с ног,
        // лежат короткое время и возвращаются в бой.
        e.state = 7; e.st = 0; setAnim(e, df.hit, false);
        e.body.vel[0] += e.hitDir[0] * (heavy ? 2.2f : 1.1f);
        e.body.vel[1] += e.hitDir[1] * (heavy ? 2.2f : 1.1f);
        startRagdoll(e);
    } else if (e.state != 2 && e.state != 5 && e.state != 6 && frand() < (heavy ? 0.6f : 0.12f)) {
        e.state = 3; e.st = 0; setAnim(e, df.hit, false);
        at(voice(df.sfx, 2), e.body.pos, 0.8f);
    }
}

// поза тела на время t: C — camera_attachment (кость Head + смещение из player.hkt), G — RightHandSlot (right_weapon)
void Game::landPose(float t, float* C, float* G) {
    static const float CAM_ATT[16] = {0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0.03f, 0.1f, 0, 1};
    landClip->sample(t, false, bodyModel.sk, pose);
    skinPalette(bodyModel.sk, pose, world, pal);
    mat4Mul(&world[16 * boneHead], CAM_ATT, C);
    memcpy(G, &world[16 * boneHand], 64);
}

bool Game::startHardLanding() {
    landT = 0;
    return true;
}

bool Game::landingView(float* off, float& dYaw, float& dPitch, float& dRoll) {
    // жёсткое приземление: длительность — клип full_jump_landing_hard1; герой приседает, взгляд уходит вниз и
    // возвращается, оружие опускается. Поворот по рысканию не меняется (раньше оси крепления угадывались
    // неверно — камера крутилась на 360°, руки переворачивались)
    static const float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    memcpy(landGun, I, 64);
    if (landT < 0) return false;
    float len = landClip ? std::max(0.5f, clipLen(landClip)) : 0.9f;
    float u = std::min(1.f, landT / len);
    float dip = u < 0.18f ? sinf(u / 0.18f * 1.5708f) : 1.f - (u - 0.18f) / 0.82f;   // быстро вниз, плавно вверх
    dip = std::max(0.f, dip); dip = dip * dip * (3 - 2 * dip);
    off[0] = off[1] = 0; off[2] = -0.55f * dip;
    dYaw = 0;
    dPitch = -0.42f * dip;
    dRoll = 0.06f * dip * sinf(u * 9.f);
    landGun[14] = -0.18f * dip; landGun[13] = -0.05f * dip;   // оружие уходит вниз
    return true;
}

// смерть: поза на момент гибели становится рэгдоллом (Remains в оригинале) и отлетает от удара;
// гориллы разваливаются — ноги, торс, руки и голова отрываются от таза
// раскладка костей по кускам разорванного рэгдолла (кости вне дерева таза едут с тазом) -> вершины по кускам
static GLuint splitFor(SkinnedModel& m, const Ragdoll& r) {
    std::vector<int> bp(r.nb);
    for (int i = 0; i < r.nb; i++) bp[i] = r.sub[i] ? r.piece[i] : r.root;
    return m.splitVao(bp);
}

void Game::startRagdoll(Enemy& e) {
    if(std::strcmp(defs[e.def].name,"boss_building_robot")==0||std::strcmp(defs[e.def].name,"boss_atlas")==0)return;
    if (defs[e.def].fly) return;   // levi_death_corkscrew: падает штопором и взрывается (updateFlyer)
    SkinnedModel& m = *models[e.model];
    if (e.clip) e.clip->sample(e.animT, e.loop, m.sk, pose); else pose = m.sk.ref;
    skinPalette(m.sk, pose, world, pal);
    float M[16]; enemyMatrix(e, M, 0);
    std::shared_ptr<Ragdoll> r = std::make_shared<Ragdoll>();
    if (!r->init(m.sk, world, M, e.body.vel)) { LOGI("ragdoll: нет таза у %s", defs[e.def].name); return; }
    e.rag = r;
    float k = e.hitK, dir[3] = {e.hitDir[0], e.hitDir[1], 0};
    float l = sqrtf(dir[0] * dir[0] + dir[1] * dir[1]);
    if (l > 1e-3f) { dir[0] /= l; dir[1] /= l; r->impulse(dir, 2.2f + k * 3.f, 1.2f + k * 1.6f); }
    if (defs[e.def].sfx == 3 && e.gib && lvlGore) {
        // zombie.nut: Break_head_1 / Break_r_arm_1 / Break_l_arm_1 / Break_torso_1 / Break_pelvis_1 — отрыв частей с fx на head_off,
        // rightarm_off...; remainsZombie: RagdollExplosionOnDamage 65, fx_blood_zombie_exp. Разрез — 1..2 части, сильный удар — 3..5
        static const char* PART[6][2] = {{"head", nullptr}, {"leftarm", nullptr}, {"rightarm", nullptr}, {"leftforearm", nullptr},
                                         {"rightforearm", nullptr}, {"leftupleg", "rightupleg"}};
        int want = e.gib == 1 ? 1 + (frand() < 0.45f) : 3 + rand() % 3;
        std::vector<std::string> names; std::vector<int> bones;
        for (int tries = 0; tries < 20 && (int)names.size() < want; tries++) {
            int pi = rand() % 6;
            if (pi == 5 && e.gib == 1 && frand() < 0.7f) continue;   // ноги разрезом — реже
            for (int j = 0; j < 2 && PART[pi][j]; j++) {
                std::string nm = PART[pi][j];
                if (std::find(names.begin(), names.end(), nm) != names.end()) continue;
                int b = -1;
                for (size_t q = 0; q < m.sk.names.size(); q++) {
                    std::string ln = m.sk.names[q]; for (auto& ch : ln) ch = (char)tolower((unsigned char)ch);
                    if (ln == nm) { b = (int)q; break; }
                }
                if (b < 0) continue;
                names.push_back(nm); bones.push_back(b);
            }
        }
        if (!names.empty()) {
            float cc[3] = {r->c[0] - dir[0] * 0.3f, r->c[1] - dir[1] * 0.3f, r->c[2]};
            // отрыв частей: вершины на шве раньше тянулись между кусками (голова улетала на 3 м вместе с шеей) —
            // теперь у трупа своя копия вершин, где каждая привязана только к костям своего куска
            r->breakAt(m.sk, names, cc, e.gib == 1 ? 1.2f : 2.5f);
            e.splitVao = splitFor(m, *r);
            for (int b : bones) {
                if (b >= (int)world.size() / 16) continue;
                const float* W = &world[16 * b];
                float wp[3]; for (int q = 0; q < 3; q++) wp[q] = M[q] * W[12] + M[4 + q] * W[13] + M[8 + q] * W[14] + M[12 + q];
                float gd[3] = {dir[0] + frand() - 0.5f, dir[1] + frand() - 0.5f, 0.6f};
                gore(*lvlGore, wp, gd, 1);
            }
            if (e.gib == 2) { float gd[3] = {dir[0], dir[1], 0.5f}; gore(*lvlGore, r->c, gd, 2); }
            if (sZombGib.ok()) at(sZombGib, r->c, 0.9f, 50);
        }
    }
    if (defs[e.def].sfx == 1 && !m.pieces.empty()) {
        // remains_gorilla_*: RagdollExplosionAttachment center_attachment, Radius 2, Force 250 — детали корпуса
        // разлетаются изнутри торса, рэгдолл с руками падает целым; fx_gorilla_death_exp — искры и масло
        auto d = std::make_shared<Enemy::Debris>();
        d->pal = pal; memcpy(d->M0, M, 64);
        const char* center = e.model == 5 ? "gorillas_grenadier:center_attachment"
                           : e.model == 4 ? "gorillas_ranged:center_attachment"
                                          : "gorillas_melee:center_attachment";
        int cb = m.bone(center);
        float ctr[3] = {r->c[0], r->c[1], r->c[2] + 0.5f};
        if (cb >= 0 && cb < (int)world.size() / 16) { const float* W = &world[16 * cb]; for (int q = 0; q < 3; q++) ctr[q] = M[q] * W[12] + M[4 + q] * W[13] + M[8 + q] * W[14] + M[12 + q]; }
        for (size_t i = 0; i < m.pieces.size(); i++) {
            const auto& sb = m.subs[m.pieces[i].sub];
            if (!sb.debris || !GorillaDamage::visible(sb.part, e.gorilla.detached)) continue;
            const float* B = &pal[16 * std::min<int>(sb.bone, (int)pal.size() / 16 - 1)];
            float lc[3], wc[3];
            for (int q = 0; q < 3; q++) lc[q] = B[q] * sb.c[0] + B[4 + q] * sb.c[1] + B[8 + q] * sb.c[2] + B[12 + q];
            for (int q = 0; q < 3; q++) wc[q] = M[q] * lc[0] + M[4 + q] * lc[1] + M[8 + q] * lc[2] + M[12 + q];
            float dv[3] = {wc[0] - ctr[0], wc[1] - ctr[1], wc[2] - ctr[2]};
            float l = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]);
            if (l < 0.05f) { dv[0] = frand() - 0.5f; dv[1] = frand() - 0.5f; dv[2] = 0.5f; l = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + 0.25f); }
            float sp = (4.f + 6.f * std::max(0.f, 1.f - l / 2.f)) * (0.7f + 0.6f * frand()) + k * 2.f;
            d->idx.push_back((int)i);
            d->c0.insert(d->c0.end(), wc, wc + 3); d->pos.insert(d->pos.end(), wc, wc + 3);
            d->vel.push_back(dv[0] / l * sp + dir[0] * k * 2.f); d->vel.push_back(dv[1] / l * sp + dir[1] * k * 2.f); d->vel.push_back(dv[2] / l * sp + 2.5f + frand() * 2.f);
            float R9[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; d->R.insert(d->R.end(), R9, R9 + 9);
            for (int q = 0; q < 3; q++) d->w.push_back((frand() - 0.5f) * 24.f);
            d->rest.push_back(0);
        }
        if (!d->idx.empty()) { d->previous = e.deb; e.deb = d; }
        for (int q = 0; q < 4; q++) { float n[3] = {frand() - 0.5f, frand() - 0.5f, 0.8f}; spawnImpact(ctr, n, false, true); }
        glow(ctr, 1.6f, 1.8f, 1.2f, 0.6f, 0.25f, 2.f);
        r->impulse(dir, 1.5f, 1.5f);
    }
}

// мина: fx_explosion_bird, DoExplosion (SuicideDamage 40, SuicideRange 3, SuicideForce 350), ExplodeRagdoll
void Game::bombBoom(Level& lvl, Enemy& e) {
    e.boomed = true;
    float p[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.9f};
    if (e.rag) { p[0] = e.rag->c[0]; p[1] = e.rag->c[1]; p[2] = e.rag->c[2] + 0.1f; }
    at(snd.bombExplo, p, 1.0f, 60);
    explode(lvl, p, 4.f, 3.f, 1.8f, 0.9f, 0.35f, defs[e.def].damage, 350.f);
    if (e.rag) { float cc[3] = {p[0], p[1], p[2] - 0.35f}; e.rag->breakAt(models[e.model]->sk, {"l_thigh", "r_thigh"}, cc, 3.f); e.splitVao = splitFor(*models[e.model], *e.rag); }
}

// взрыв: урон спадает к краю радиуса до половины; себя тоже задевает (15 %)
void Game::explode(Level& lvl, const float* p, float dmg, float radius, float r, float g, float b, float playerDmg, float force, float playerR, bool fx) {
    // взрыв не проходит сквозь стены и перекрытия (иначе бочки этажом ниже взрываются цепочкой)
    auto blocked = [&](const float* q) {
        float o[3] = {p[0], p[1], p[2] + 0.25f}, d[3] = {q[0] - o[0], q[1] - o[1], q[2] - o[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 0.5f) return false;
        for (float& x : d) x /= l;
        float t;
        return lvl.col.rayStatic(o, d, l - 0.35f, t);
    };
    // предметы: отбрасывает (Force), взрывчатку повреждает — цепная реакция
    for (size_t i = 0; i < phys.size(); i++) {
        PhysObj& o = phys[i];
        if (o.dead) continue;
        float dv[3] = {o.pos[0] - p[0], o.pos[1] - p[1], o.pos[2] - p[2]};
        float d = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]);
        float R = std::max(radius, 3.f) * 1.3f;
        if (d > R || blocked(o.pos)) continue;
        float k = 1.f - d / R;
        if (d > 1e-3f) for (float& x : dv) x /= d; else { dv[0] = 0; dv[1] = 0; dv[2] = 1; }
        dv[2] += 0.6f;
        hitPhys(lvl, (int)i, dmg * DMG * k, dv, (force > 0 ? force : 120.f + dmg * 2.f) * k * 0.05f);
    }
    {   // тряска от взрыва: сильнее рядом (ShakeDistance)
        float dx = p[0] - lastEye[0], dy = p[1] - lastEye[1], dz = p[2] - lastEye[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        float envelope = std::max(0.f, 1.f - d / (radius * 4.f + 8.f));
        shake = std::max(shake, 1.65f * envelope * envelope * (3.f - 2.f * envelope));
        float vk = 1.f - d / (radius * 3.f + 6.f);
        if (vk > 0) { vibMs = std::max(vibMs, (int)(60 + vk * 180)); vibAmp = std::max(vibAmp, (int)(70 + vk * 185)); }
        // w1_rocket_explosion: pointlight Intensity 5, AttenuationEnd 10, цвет (0.96, 0.78, 0.56)
        DynLight L; memcpy(L.pos, p, 12); L.pos[2] += 0.5f;
        float bl = b > r ? 1.f : 0.f;
        L.col[0] = (bl ? 0.5f : 2.4f); L.col[1] = (bl ? 1.4f : 1.9f); L.col[2] = (bl ? 2.4f : 1.3f);
        L.r = std::max(8.f, radius * 2.f); L.life = L.maxLife = 0.6f;
        dlights.push_back(L);
    }
    for (size_t i = 0; i < enemies.size(); i++) {
        Enemy& e = enemies[i];
        float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.5f};
        float dx = c[0] - p[0], dy = c[1] - p[1], dz = c[2] - p[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz) - defs[e.def].radius;
        if (e.state == 4) {   // трупы раскидывает
            if (e.rag && d < radius * 1.5f) e.rag->blast(p, 7.f * (1.f - std::max(0.f, d) / (radius * 1.5f)) + 1.f);
            continue;
        }
        if (dmg <= 0 || d > radius || blocked(c)) continue;
        float k = 1.f - 0.5f * std::max(0.f, d) / radius;
        { float l = sqrtf(dx * dx + dy * dy + dz * dz) + 1e-4f; e.hitDir[0] = dx / l; e.hitDir[1] = dy / l; e.hitDir[2] = dz / l; e.hitK = 1.6f; }
        damageEnemy(lvl, (int)i, dmg * DMG * k, nullptr, true);
    }
    if (lastEye[2] > -1e8f) {
        float dx = lastEye[0] - p[0], dy = lastEye[1] - p[1], dz = lastEye[2] - 0.8f - p[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        float pc[3] = {lastEye[0], lastEye[1], lastEye[2] - 0.6f};
        float pr = playerR > 0 ? playerR : radius;
        if (d < pr && !blocked(pc) && playerDmg != 0) {
            float pd = (playerDmg >= 0 ? playerDmg : dmg * 0.15f) * (1.f - d / pr);
            if (!god) { float ab = std::min(armor, pd * 0.6f); armor -= ab; health -= pd - ab; }
            playerHit(pd, p);
        }
    }
    if (fx) spawnExplosion(lvl.col, p, radius, b > r);
}

float Game::traceImpact(Level& lvl,const float* eye,const float* d,float dmg,float range,bool walls){
    const Collision& col=lvl.col;
    float tw = range;
    float wn[3] = {-d[0], -d[1], -d[2]};
    int bp = -1;
    if (walls && col.raycast(eye, d, range, tw)) { memcpy(wn, col.hitN, 12); if (col.lastBox >= 0) bp = physByBox(col.lastBox); }
    float pt; int pi = rayPhys(eye, d, tw, pt);
    if (pi < 0 && bp >= 0) { pi = bp; pt = tw; }   // закреплённый предмет (машина, мотор ворот) — по коробке
    if (pi >= 0) tw = pt;
    float bt; int best = rayEnemies(eye, d, tw, bt);
    if (best < 0 && pi >= 0) {
        hitPhys(lvl, pi, dmg * DMG, d, 0.25f + dmg * 0.08f);
        float hp3[3] = {eye[0] + d[0] * pt, eye[1] + d[1] * pt, eye[2] + d[2] * pt};
        float bn[3] = {-d[0], -d[1], -d[2]};
        spawnImpact(hp3, bn, false, true);
        if (phys[pi].vehicle) carHit(lvl, phys[pi], hp3, bn);
        if (frand() < 0.5f) at(snd.impactWall, hp3, 0.35f, 30);
        return pt;
    }
    if (best >= 0) {
        float hp3[3] = {eye[0] + d[0] * bt, eye[1] + d[1] * bt, eye[2] + d[2] * bt};
        damageEnemy(lvl, best, dmg * DMG, hp3, dmg > 20);
        float bn[3] = {-d[0], -d[1], -d[2]};
        spawnImpact(hp3, bn, false, true);   // враги — роботы: искры
        return bt;
    }
    if (tw < range) {
        float hp3[3] = {eye[0] + d[0] * tw, eye[1] + d[1] * tw, eye[2] + d[2] * tw};
        if (frand() < 0.35f) at(snd.impactWall, hp3, 0.35f, 30);
        spawnImpact(hp3, wn, true, false);
    }
    return tw;
}

void Game::advanceAvatarBolts(Level& lvl,float dt) {
    if(dt<=0)return;
    for(size_t i=0;i<avatarBolts.size();){
        auto& bolt=avatarBolts[i];
        const float h=std::min(dt,bolt.ttl);
        float delta[3]={bolt.velocity[0],bolt.velocity[1],bolt.velocity[2]-h*3.f};
        const float speed=std::sqrt(delta[0]*delta[0]+delta[1]*delta[1]+delta[2]*delta[2]);
        if(speed<.001f){avatarBolts.erase(avatarBolts.begin()+i);continue;}
        for(float& v:delta)v/=speed;
        // Sweep precisely this frame's path against the current scene so
        // moving props and actors can enter or leave the trajectory.
        const float travel=h*speed;
        const float dmg=hr::AvatarInventory::profiles[hr::AvatarInventory::Bow].damage;
        const float distance=traceImpact(lvl,bolt.pos,delta,dmg,travel,true);
        Tracer streak{};
        memcpy(streak.a,bolt.pos,12);
        for(int k=0;k<3;++k)bolt.pos[k]+=delta[k]*distance;
        memcpy(streak.b,bolt.pos,12);
        streak.life=streak.maxLife=.045f;tracers.push_back(streak);
        if(tracers.size()>24)tracers.erase(tracers.begin());
        bolt.velocity[2]-=6.f*h;bolt.ttl-=h;
        if(distance<travel||bolt.ttl<=0)avatarBolts.erase(avatarBolts.begin()+i);
        else ++i;
    }
}

void Game::fireMode(Level& lvl, const float* eye, const float* fwd) {
    const Collision& col = lvl.col;
    WeaponMode& m = mode();
    using Inventory=hr::AvatarInventory;
    const auto item=avatarInventory.current();
    const bool local=avatarAmmoActive();
    const bool melee=local&&(item==Inventory::Bar || item==Inventory::Baton);
    if(!local){
        float& am = ammoRef();
        am = std::max(0.f, am - m.cost);
    }
    muzzle = melee?0.f:1.f; lastShot = 0;
    if (!local && curGun == 0) heat = std::min(1.f, heat + 0.05f);
    if(!melee)spawnMuzzle();
    if(!melee){   // camera_shake из fx: minigun_shake 0.3, rocket_shake/плазма сильнее
        int k = m.kind;
        float sh = k == 0 || k == 5 || k == 6 ? 0.3f : k == 1 ? 0.8f : k == 3 || k == 7 ? 0.9f : 0.55f;
        shake = std::max(shake, sh);
        // отдача: оружие уходит назад и задирается ствол
        float kick = k == 0 ? 0.35f : k == 5 ? 0.3f : k == 6 ? 0.15f : k == 1 ? 1.f : k == 3 ? 0.9f : 0.7f;
        recoil = std::min(1.f, recoil + kick);
    }
    if(local){
        avatarItem.trigger(mix);
        if(!avatarItem.soundReady() && mix && !melee){
            const auto& cue=item==Inventory::Shotgun?snd.shotShotgun:item==Inventory::Rocket?snd.shotRocket:snd.shotBolt;
            if(cue.ok())mix->play(cue.pick(),.65f);
        }
    }else if (mix && m.shot.ok() && m.kind != 0) mix->play(m.shot.pick(), 0.75f, 0, false, 0.97f + frand() * 0.06f);
    // точка вылета снаряда — чуть правее и ниже глаза, как ствол
    float right[3] = {fwd[1], -fwd[0], 0};
    float rl = sqrtf(right[0] * right[0] + right[1] * right[1]); if (rl > 1e-4f) { right[0] /= rl; right[1] /= rl; }
    float muzzleP[3] = {eye[0] + fwd[0] * 0.5f + right[0] * 0.12f, eye[1] + fwd[1] * 0.5f + right[1] * 0.12f, eye[2] + fwd[2] * 0.5f - 0.12f};
    auto hitscan = [&](const float* d,float dmg,float range,bool walls) {
        return traceImpact(lvl,eye,d,dmg,range,walls);
    };
    auto jitter = [&](float sx, float sy, float* d) {
        float up[3] = {-fwd[0] * fwd[2], -fwd[1] * fwd[2], fwd[0] * fwd[0] + fwd[1] * fwd[1]};
        float ul = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]); if (ul > 1e-4f) for (float& x : up) x /= ul;
        float a = (frand() - 0.5f) * 2 * sx, b = (frand() - 0.5f) * 2 * sy;
        for (int k = 0; k < 3; k++) d[k] = fwd[k] + right[k] * a + up[k] * b;
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); for (int k = 0; k < 3; k++) d[k] /= l;
    };
    // The local view model is independent of the hidden HR weapon branch.
    // Reuse the port's collision / impact pipeline. Only the RPG uses the
    // original HR launcher projectile, which owns its own mode during flight.
    if(local&&item!=Inventory::Rocket&&item!=Inventory::Frag&&item!=Inventory::Slam){
        const auto& profile=Inventory::profiles[item];
        if(item==Inventory::Bait){
            const float distance=std::min(17.f,hitscan(fwd,0.f,17.f,true));
            for(auto& e:enemies)if(!e.gone && e.hp>0){
                const float dx=eye[0]+distance*fwd[0]-e.body.pos[0],dy=eye[1]+distance*fwd[1]-e.body.pos[1];
                if(dx*dx+dy*dy<144.f){e.body.vel[0]=dx*.55f;e.body.vel[1]=dy*.55f;}
            }
            return;
        }
        if(melee){hitscan(fwd,profile.damage,1.8f,true);return;}
        if(item==Inventory::Bow){
            AvatarBolt bolt{};memcpy(bolt.pos,eye,12);
            for(int k=0;k<3;++k)bolt.velocity[k]=fwd[k]*84.f;
            avatarBolts.push_back(bolt);
            return;
        }
        if(item==Inventory::Shotgun){
            for(int i=0;i<7;++i){
                float d[3];jitter(.087f,.087f,d);
                hitscan(i?d:fwd,profile.damage,65.f,true);
            }
            return;
        }
        float d[3];memcpy(d,fwd,sizeof d);
        if(item==Inventory::Smg || item==Inventory::Pulse)jitter(.008f,.008f,d);
        const float distance=hitscan(d,profile.damage,250.f,true);
        if(distance>1.5f){
            Tracer tr;memcpy(tr.a,muzzleP,12);
            for(int k=0;k<3;++k)tr.b[k]=eye[k]+d[k]*std::min(distance,120.f);
            tr.life=tr.maxLife=.05f;tracers.push_back(tr);
            if(tracers.size()>24)tracers.erase(tracers.begin());
        }
        return;
    }
    switch (m.kind) {
    case 0: {   // очередь: Missrate 7 -> разброс ~0.6°
        float d[3]; jitter(0.006f, 0.006f, d);
        float tt = hitscan(d, m.damage, 250.f, true);
        if (tt > 1.5f) {   // в упор след не нужен: попадание ближе ствола
            Tracer tr; memcpy(tr.a, muzzleP, 12);
            for (int k = 0; k < 3; k++) tr.b[k] = eye[k] + d[k] * std::min(tt, 120.f);
            tr.life = tr.maxLife = 0.07f;
            tracers.push_back(tr);
            if (tracers.size() > 24) tracers.erase(tracers.begin());
        }
        break;
    }
    case 1: {   // дробовик: ударная волна в конусе ±35° на 12.5 м (ShockDamage 40, к краю 0.5) + 12 дробин по 1
        for (size_t i = 0; i < enemies.size(); i++) {
            Enemy& e = enemies[i];
            if (e.state == 4) continue;
            float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.5f};
            float v[3] = {c[0] - eye[0], c[1] - eye[1], c[2] - eye[2]};
            float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > m.radius || l < 1e-3f) continue;
            float cosA = (v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l;
            float ang = acosf(std::max(-1.f, std::min(1.f, cosA))) * 57.2958f;
            float lim = 35.f + atanf(defs[e.def].radius / l) * 57.2958f;
            if (ang > lim) continue;
            float vn[3] = {v[0] / l, v[1] / l, v[2] / l}, tw;
            if (col.raycast(eye, vn, l, tw)) continue;   // за стеной
            float k = 1.f - 0.5f * std::min(1.f, ang / 35.f);
            damageEnemy(lvl, (int)i, m.damage * DMG * k * (1.f - 0.4f * l / m.radius), c, true);
        }
        for (int p = 0; p < 12; p++) { float d[3]; jitter(0.35f, 0.2f, d); hitscan(d, 1.f, 14.f, true); }

        break;
    }
    case 2: case 3: case 4: case 5: case 9: {   // снаряды
        Projectile pr;
        memcpy(pr.pos, muzzleP, 12);
        float d[3] = {fwd[0], fwd[1], fwd[2]};
        if (m.kind == 2) {   // ProjectileForcePitchAngle = 6°
            d[2] += 0.105f;
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); for (float& x : d) x /= l;
        }
        if (m.kind == 5) { float dj[3]; jitter(0.01f, 0.01f, dj); memcpy(d, dj, 12); }
        if (m.kind == 9) {   // plasma xray: цель — враг ближе всего к прицелу (сквозь стены), FireCone 0..0.25
            float bc = cosf(22.f / 57.2958f);
            for (size_t i = 0; i < enemies.size(); i++) {
                const Enemy& e = enemies[i];
                if (e.state == 4 || e.gone) continue;
                float v[3] = {e.body.pos[0] - eye[0], e.body.pos[1] - eye[1], e.body.pos[2] + defs[e.def].height * 0.5f - eye[2]};
                float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (l < 1e-3f || l > 80.f) continue;
                float c = (v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l;
                if (c > bc) { bc = c; pr.target = (int)i; }
            }
            float dj[3]; jitter(0.12f, 0.12f, dj); memcpy(d, dj, 12);
        }
        for (int k = 0; k < 3; k++) pr.vel[k] = d[k] * m.speed;
        pr.mode = curMode[curGun] + curGun * 16;
        pr.ttl = m.kind == 2 ? (curGun == 1 ? 6.f : 2.2f) : m.kind == 4 ? 8.f : m.kind == 5 ? 3.f : m.kind == 9 ? (pr.target >= 0 ? 20.f : 5.f) : 6.f;
        if (m.kind == 2 || m.kind == 4) { pr.w[0] = (frand() - 0.5f) * 14; pr.w[1] = (frand() - 0.5f) * 14; pr.w[2] = (frand() - 0.5f) * 8; }
        projs.push_back(pr);
        break;
    }
    case 6: {   // электричество: бьёт до трёх ближайших врагов в конусе ±25° на 9 м, разряд перескакивает
        int hits = 0;
        std::vector<std::pair<float, int>> cand;
        for (size_t i = 0; i < enemies.size(); i++) {
            Enemy& e = enemies[i];
            if (e.state == 4) continue;
            float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.5f};
            float v[3] = {c[0] - eye[0], c[1] - eye[1], c[2] - eye[2]};
            float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > m.radius || l < 1e-3f) continue;
            float cosA = (v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l;
            if (cosA < cosf(25.f / 57.2958f)) continue;
            float vn[3] = {v[0] / l, v[1] / l, v[2] / l}, tw;
            if (col.raycast(eye, vn, l, tw)) continue;
            cand.push_back({l, (int)i});
        }
        std::sort(cand.begin(), cand.end());
        const float* from = muzzleP;
        float prev[3];
        for (auto& c : cand) {
            if (hits >= 3) break;
            Enemy& e = enemies[c.second];
            float to[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.5f};
            for (int r2 = 0; r2 < 2; r2++) {   // молния Beam_lightning_gun к цели (Rays 5 — по две на выстрел)
                Arc A; memcpy(A.a, from, 12); memcpy(A.b, to, 12); A.b[2] += (frand() - 0.5f) * 0.6f;
                A.life = A.maxLife = 0.09f + frand() * 0.06f; A.env = false; A.seed = rand(); arcs.push_back(A);
            }
            glow(to, 0.25f, 0.5f, 1.2f, 1.8f, 0.1f, 0.5f);
            damageEnemy(lvl, c.second, m.damage * DMG, nullptr, false);
            memcpy(prev, to, 12); from = prev;
            hits++;
        }
        {   // предметы в конусе разряда: взрывные бочки/баллоны срабатывают, электрические — заряжаются
            std::vector<std::pair<float, int>> pc;
            for (size_t i = 0; i < phys.size(); i++) {
                const PhysObj& o = phys[i];
                if (o.dead) continue;
                float v[3] = {o.pos[0] - eye[0], o.pos[1] - eye[1], o.pos[2] - eye[2]};
                float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (l > m.radius || l < 1e-3f) continue;
                if ((v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l < cosf(25.f / 57.2958f)) continue;
                float vn[3] = {v[0] / l, v[1] / l, v[2] / l}, tw;
                if (col.raycast(eye, vn, std::max(0.f, l - std::max(o.r, o.hz) - 0.1f), tw)) continue;
                pc.push_back({l, (int)i});
            }
            std::sort(pc.begin(), pc.end());
            for (size_t q = 0; q < pc.size() && q < 2 && hits + (int)q < 4; q++) {
                PhysObj& o = phys[pc[q].second];
                { Arc A; memcpy(A.a, muzzleP, 12); memcpy(A.b, o.pos, 12); A.life = A.maxLife = 0.12f; A.env = false; A.seed = rand(); arcs.push_back(A); }
                float d[3] = {o.pos[0] - eye[0], o.pos[1] - eye[1], o.pos[2] - eye[2]};
                float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); for (float& x : d) x /= l;
                hitPhys(lvl, pc[q].second, m.damage * DMG, d, 0.2f);
                hits++;
            }
        }
        // ближний разряд: слабые молнии (Beam_lightning_gun_weak) хлещут во все стороны перед стволом — в стены, пол, воздух
        for (int r2 = 0; r2 < (hits ? 2 : 4); r2++) {
            float d[3]; jitter(0.9f, 0.7f, d);
            float tw = 3.5f; bool hw = col.raycast(muzzleP, d, 3.5f, tw);
            float len = hw ? tw : 1.2f + frand() * 1.6f;
            Arc A; memcpy(A.a, muzzleP, 12);
            for (int k = 0; k < 3; k++) A.b[k] = muzzleP[k] + d[k] * len;
            A.life = A.maxLife = 0.06f + frand() * 0.07f; A.env = true; A.seed = rand(); arcs.push_back(A);
            if (hw && frand() < 0.4f) glow(A.b, 0.12f, 0.5f, 1.2f, 1.8f, 0.08f);
        }
        break;
    }
    case 7: case 8: {   // лазер пробивает всех врагов на линии (LaserDamage 90); x-ray — ещё и стены
        float range = 300.f, tw = range;
        if (m.kind == 7) col.raycast(eye, fwd, range, tw);
        int hitN = 0;
        for (size_t i = 0; i < enemies.size(); i++) {
            Enemy& e = enemies[i];
            if (e.state == 4) continue;
            float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.5f};
            float v[3] = {c[0] - eye[0], c[1] - eye[1], c[2] - eye[2]};
            float t = v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2];
            if (t < 0 || t > tw) continue;
            float q[3] = {v[0] - fwd[0] * t, v[1] - fwd[1] * t, v[2] - fwd[2] * t};
            float r = std::max(defs[e.def].radius, defs[e.def].height * 0.4f);
            if (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] > r * r) continue;
            damageEnemy(lvl, (int)i, m.damage * DMG, c, true); hitN++;
        }
        if (m.kind == 7 && col.lastBox >= 0 && tw < range) { int bp = physByBox(col.lastBox); if (bp >= 0) hitPhys(lvl, bp, m.damage * DMG, fwd, 0.5f); }
        for (size_t i = 0; i < phys.size(); i++) {   // предметы на линии луча
            const PhysObj& o = phys[i];
            if (o.dead || o.box >= 0) continue;
            float v[3] = {o.pos[0] - eye[0], o.pos[1] - eye[1], o.pos[2] - eye[2]};
            float t = v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2];
            if (t < 0 || t > tw) continue;
            float q[3] = {v[0] - fwd[0] * t, v[1] - fwd[1] * t, v[2] - fwd[2] * t}, r = std::max(o.r, o.hz) * 0.9f;
            if (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] > r * r) continue;
            hitPhys(lvl, (int)i, m.damage * DMG, fwd, 0.5f);
        }
        float len = std::min(tw, 100.f);   // MaxDistance 100
        float cr = m.kind == 8 ? 0.6f : 0.25f, cg = m.kind == 8 ? 1.8f : 0.6f, cb = m.kind == 8 ? 0.8f : 1.9f;   // NRG — синий
        { Rail rl; memcpy(rl.a, muzzleP, 12); for (int k = 0; k < 3; k++) rl.b[k] = eye[k] + fwd[k] * len; rl.life = rl.maxLife = 0.6f; rails.push_back(rl); }
        for (float t = 1.f; t < std::min(len, 30.f); t += 2.5f) {   // упрощённая спираль rail_trace_helx — редкие искры вдоль луча
            float q[3] = {muzzleP[0] + fwd[0] * t, muzzleP[1] + fwd[1] * t, muzzleP[2] + fwd[2] * t};
            glow(q, 0.1f, cr, cg, cb, 0.4f, 0.5f);
        }
        if (tw < range) {
            float q[3] = {eye[0] + fwd[0] * tw, eye[1] + fwd[1] * tw, eye[2] + fwd[2] * tw};
            glow(q, 0.3f, cr, cg, cb, 0.3f, 0.6f);
            at(snd.laserImpact, q, 0.6f, 40);
        }
        break;
    }
    }
}

void Game::updateProjectiles(Level& lvl, const float* eye, float dt) {
    const Collision& col = lvl.col;
#ifdef HR_PC
    {   // HR_GRENTEST=1: каждые 0.2 с граната гранатомёта из глаз в случайную сторону вниз-вбок; итог — в лог (провалы под пол)
        static int on = -1; static float acc = 0, gz0 = 0; static int nShot = 0, nOk = 0, nFell = 0;
        if (on < 0) on = getenv("HR_GRENTEST") ? 1 : 0;
        if (on && nShot < 300) {
            acc += dt;
            if (acc > 0.2f) {
                acc = 0;
                Projectile pr; memcpy(pr.pos, eye, 12);
                float an = frand() * 6.2832f, el = -0.15f - frand() * 0.9f, c = cosf(el);
                float d[3] = {cosf(an) * c, sinf(an) * c, sinf(el)};
                float sp = 6.f + frand() * 9.f;
                for (int k = 0; k < 3; k++) pr.vel[k] = d[k] * sp;
                pr.mode = 2; pr.ttl = 4.f; pr.test = true;
                float gn; if (!lvl.col.groundBelow(eye[0], eye[1], eye[2], eye[2] - 5.f, gz0, gn)) gz0 = eye[2] - 1.7f;
                projs.push_back(pr); nShot++;
            }
        }
        for (auto& p : projs) if (p.test && p.ttl - dt <= 0) {   // взорвётся в этом кадре: где лежит
            float gz, gn;
            bool g = lvl.col.groundBelow(p.pos[0], p.pos[1], p.pos[2] + 0.3f, p.pos[2] - 30.f, gz, gn);
            bool fell = p.pos[2] < gz0 - 3.f && (!g || p.pos[2] - gz > 0.5f);
            if (!g || p.pos[2] - gz > 0.5f || p.pos[2] < gz0 - 3.f) nFell += fell; else nOk++;
            if (fell) LOGI("grentest: ПРОВАЛ у %.2f %.2f %.2f (пол игрока %.2f, пол под ней %s %.2f)", p.pos[0], p.pos[1], p.pos[2], gz0, g ? "есть" : "нет", g ? gz : 0.f);
            p.test = false;
            if ((nOk + nFell) % 50 == 0) LOGI("grentest: выпущено %d, легли %d, провалились %d", nShot, nOk, nFell);
        }
    }
#endif
    for (auto& r : rails) r.life -= dt;
    rails.erase(std::remove_if(rails.begin(), rails.end(), [](const Rail& r) { return r.life <= 0; }), rails.end());
    for (size_t i = 0; i < projs.size();) {
        Projectile& p = projs[i];
        const WeaponMode& m = modes[p.mode / 16][p.mode % 16];
        bool boom = false;
        p.ttl -= dt;
        bool nrgGren = m.kind == 2 && p.mode / 16 == 1;
        if (m.kind == 9) {   // proj_plasma_railgun: доворачивает к цели (RotateSpeed 3.5..4.5), сквозь стены, пока цель жива
            if (p.target >= 0 && (p.target >= (int)enemies.size() || enemies[p.target].state == 4 || enemies[p.target].gone)) { p.target = -1; p.ttl = std::min(p.ttl, 5.f); }
            float sp = sqrtf(p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] + p.vel[2] * p.vel[2]);
            if (p.target >= 0 && sp > 1e-3f) {
                const Enemy& e = enemies[p.target];
                float to[3] = {e.body.pos[0] - p.pos[0], e.body.pos[1] - p.pos[1], e.body.pos[2] + defs[e.def].height * 0.55f + (defs[e.def].fly ? 2.6f * 0 : 0) - p.pos[2]};
                float tl = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
                if (tl > 1e-3f) {
                    float k = std::min(1.f, 4.f * std::min(1.f, p.age / 0.3f + 0.2f) * dt);
                    for (int q = 0; q < 3; q++) p.vel[q] += (to[q] / tl * sp - p.vel[q]) * k;
                    float nl = sqrtf(p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] + p.vel[2] * p.vel[2]);
                    for (int q = 0; q < 3; q++) p.vel[q] *= sp / nl;
                }
            }
            float v[3] = {p.vel[0] * dt, p.vel[1] * dt, p.vel[2] * dt}, l = sp * dt, bt = 0, t = 0;
            float d[3] = {sp > 1e-3f ? p.vel[0] / sp : 1, sp > 1e-3f ? p.vel[1] / sp : 0, sp > 1e-3f ? p.vel[2] / sp : 0};
            int e = rayEnemies(p.pos, d, l + 0.3f, bt);
            bool wall = p.target < 0 && col.raycast(p.pos, d, l, t);   // без цели взрывается о стену (ExplodeOnHit)
            if (e >= 0 && (!wall || bt < t)) { for (int q = 0; q < 3; q++) p.pos[q] += d[q] * bt; boom = true; }
            else if (wall) { for (int q = 0; q < 3; q++) p.pos[q] += d[q] * std::max(0.f, t - 0.05f); boom = true; }
            else for (int q = 0; q < 3; q++) p.pos[q] += v[q];
            if (p.ttl <= 0) boom = true;
            if (boom) {
                at(snd.plasmaImpact, p.pos, 0.6f, 40);
                explode(lvl, p.pos, m.splash, m.radius, 0.4f, 1.3f, 1.8f);
                projs.erase(projs.begin() + i);
                continue;
            }
            p.age += dt;
            i++;
            continue;
        }
        if (nrgGren && p.stuck) {   // plasma_grenade_electricity: лежит и бьёт током всё в 5 м (Rays 12, RayDmgPerSec 3.5), потом взрыв
            p.zap -= dt;
            if (p.zap <= 0) {
                p.zap = 0.12f;
                int n = 0;
                for (size_t q = 0; q < enemies.size() && n < 4; q++) {
                    Enemy& en = enemies[q];
                    if (en.state == 4 || en.gone) continue;
                    float c[3] = {en.body.pos[0], en.body.pos[1], en.body.pos[2] + defs[en.def].height * 0.5f};
                    float dd = sqrtf((c[0] - p.pos[0]) * (c[0] - p.pos[0]) + (c[1] - p.pos[1]) * (c[1] - p.pos[1]) + (c[2] - p.pos[2]) * (c[2] - p.pos[2]));
                    if (dd > 5.f) continue;
                    Arc A; memcpy(A.a, p.pos, 12); memcpy(A.b, c, 12); A.b[2] += (frand() - 0.5f) * 0.5f;
                    A.life = A.maxLife = 0.1f + frand() * 0.08f; A.env = false; A.seed = rand(); arcs.push_back(A);
                    damageEnemy(lvl, (int)q, 1.6f * DMG, nullptr, false);
                    n++;
                }
                for (size_t q = 0; q < phys.size() && frand() < 0.3f; q++) {
                    PhysObj& o = phys[q];
                    if (o.dead) continue;
                    float dd = sqrtf((o.pos[0] - p.pos[0]) * (o.pos[0] - p.pos[0]) + (o.pos[1] - p.pos[1]) * (o.pos[1] - p.pos[1]) + (o.pos[2] - p.pos[2]) * (o.pos[2] - p.pos[2]));
                    if (dd > 5.f) continue;
                    Arc A; memcpy(A.a, p.pos, 12); memcpy(A.b, o.pos, 12); A.life = A.maxLife = 0.12f; A.env = false; A.seed = rand(); arcs.push_back(A);
                    float dir[3] = {(o.pos[0] - p.pos[0]) / std::max(dd, 0.1f), (o.pos[1] - p.pos[1]) / std::max(dd, 0.1f), (o.pos[2] - p.pos[2]) / std::max(dd, 0.1f)};
                    hitPhys(lvl, (int)q, 1.f * DMG, dir, 0.1f);
                    break;
                }
                for (int r2 = 0; r2 < 4 - std::min(n, 2); r2++) {   // в окружение: RangeEnv 1..4 м, вниз и в стороны
                    float an = frand() * 6.2832f, rr = 1.f + frand() * 3.f;
                    float d[3] = {cosf(an) * rr, sinf(an) * rr, -0.4f - frand() * 1.2f}, dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    for (float& x : d) x /= dl;
                    float st[3] = {p.pos[0], p.pos[1], p.pos[2] + 0.1f}, tw = 4.5f;
                    bool hw = col.raycast(st, d, 4.5f, tw);
                    Arc A; memcpy(A.a, p.pos, 12);
                    for (int k = 0; k < 3; k++) A.b[k] = st[k] + d[k] * (hw ? tw : 1.5f);
                    A.life = A.maxLife = 0.12f + frand() * 0.12f; A.env = true; A.seed = rand(); arcs.push_back(A);
                }
                glow(p.pos, 0.35f, 0.5f, 1.1f, 1.8f, 0.12f, 0.5f);
            }
        }
        if (!p.stuck) {
            p.vel[2] -= m.gravity * dt;
            float v[3] = {p.vel[0] * dt, p.vel[1] * dt, p.vel[2] * dt};
            float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > 1e-5f) {
                float d[3] = {v[0] / l, v[1] / l, v[2] / l}, t;
                // враги на пути
                float bt; int e = rayEnemies(p.pos, d, l + 0.2f, bt);
                bool wall = col.raycast(p.pos, d, l, t);
                int wallPhys = wall && col.lastBox >= 0 ? physByBox(col.lastBox) : -1;   // закреплённый предмет — по коробке
                {   // физические предметы на пути (бочки, баллоны): прямое попадание наносит урон — взрывные срабатывают
                    float pt; int pi = rayPhys(p.pos, d, l + 0.1f, pt);
                    if (pi < 0 && wallPhys >= 0) { pi = wallPhys; pt = t; }
                    if (pi >= 0 && (!wall || pt < t) && (e < 0 || pt < bt)) {
                        hitPhys(lvl, pi, std::max(1.f, m.damage) * DMG, d, 0.25f + m.damage * 0.05f);
                        wall = true; t = pt; e = -1;   // дальше — как удар о стену
                    }
                }
                if (e >= 0 && (!wall || bt < t)) {
                    for (int k = 0; k < 3; k++) p.pos[k] += d[k] * bt;
                    if (m.kind == 5) { float hp3[3]; memcpy(hp3, p.pos, 12); damageEnemy(lvl, e, m.damage * DMG, hp3, false); at(snd.plasmaImpact, p.pos, 0.4f, 30); projs.erase(projs.begin() + i); continue; }
                    if (m.kind == 4) { p.stuck = true; p.ttl = std::min(p.ttl, 1.0f); at(snd.stickyArm, p.pos, 0.6f); }
                    else if (nrgGren) { p.stuck = true; p.ttl = 4.f; at(sElStart, p.pos, 0.7f, 30); }
                    else boom = true;
                } else if (wall) {
                    float hn[3] = {col.hitN[0], col.hitN[1], col.hitN[2]};   // нормаль поверхности (к снаряду)
                    if (m.kind == 2 && !nrgGren) {   // граната: точка касания + отступ по нормали (не назад по лучу — иначе
                        // при пологом падении остаётся в миллиметрах над полом и следующий луч стартует из-под него)
                        for (int k = 0; k < 3; k++) p.pos[k] += d[k] * t + hn[k] * 0.06f;
                    } else for (int k = 0; k < 3; k++) p.pos[k] += d[k] * std::max(0.f, t - 0.05f);
                    if (m.kind == 5) { glow(p.pos, 0.2f, 0.4f, 1.2f, 1.8f, 0.15f, 0.4f); at(snd.plasmaImpact, p.pos, 0.35f, 30); projs.erase(projs.begin() + i); continue; }
                    if (nrgGren) { p.stuck = true; p.ttl = 4.f; at(sElStart, p.pos, 0.7f, 30); }   // plasma_grenade_stickable
                    else if (m.kind == 2) {   // граната отскакивает по нормали: упругость 0.35, трение 0.6
                        float vn = p.vel[0] * hn[0] + p.vel[1] * hn[1] + p.vel[2] * hn[2];
                        if (vn < 0) for (int k = 0; k < 3; k++) { float vt = p.vel[k] - vn * hn[k]; p.vel[k] = vt * 0.6f - vn * 0.35f * hn[k]; }
                        float sp = sqrtf(p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] + p.vel[2] * p.vel[2]);
                        if (hn[2] > 0.6f && sp < 1.2f) { p.stuck = true; p.vel[0] = p.vel[1] = p.vel[2] = 0; }   // легла на пол — лежит до взрыва
                        if (p.bounces++ < 4 && sp > 0.8f) at(snd.bounce, p.pos, 0.5f, 30);
                    } else if (m.kind == 4) { p.stuck = true; p.ttl = std::min(p.ttl, 1.0f); at(snd.stickyArm, p.pos, 0.6f); }
                    else boom = true;
                } else {
                    float z0 = p.pos[2];
                    for (int k = 0; k < 3; k++) p.pos[k] += v[k];
                    // страховка гранаты: луч может проскочить шов между треугольниками — пол под ней выше, чем она сама
                    float gz, gn;
                    if (m.kind == 2 && !nrgGren && v[2] < 0 && col.groundBelow(p.pos[0], p.pos[1], z0 + 0.05f, p.pos[2] - 0.02f, gz, gn) && gz > p.pos[2] - 0.02f) {
                        p.pos[2] = gz + 0.06f;
                        p.vel[2] = -p.vel[2] * 0.35f; p.vel[0] *= 0.6f; p.vel[1] *= 0.6f;
                        if (sqrtf(p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] + p.vel[2] * p.vel[2]) < 1.2f) { p.stuck = true; p.vel[0] = p.vel[1] = p.vel[2] = 0; }
                        else if (p.bounces++ < 4) at(snd.bounce, p.pos, 0.5f, 30);
                    }
                }
            }
        }
        if (p.ttl <= 0) boom = true;
        if (boom) {
            bool plasma = p.mode / 16 == 1;
            const Sfx& s = plasma ? snd.explPlasma : m.kind == 3 ? snd.explRocket : snd.explGren;
            at(s, p.pos, 1.0f, 80);
            if (plasma) explode(lvl, p.pos, m.splash, m.radius, 0.4f, 1.3f, 1.8f);
            else explode(lvl, p.pos, m.splash, m.radius, 1.8f, 0.8f, 0.25f);
            projs.erase(projs.begin() + i);
            continue;
        }
        // светящаяся точка снаряда (живёт один кадр)
        p.age += dt;
        if (m.kind == 3 && frand() < 0.7f) {   // дымно-огненный след ракеты
            float q[3] = {p.pos[0] - p.vel[0] * 0.01f, p.pos[1] - p.vel[1] * 0.01f, p.pos[2] - p.vel[2] * 0.01f};
            glow(q, 0.1f, 1.0f, 0.55f, 0.25f, 0.3f, 0.35f);
        }
        i++;
    }
}

static void rotAxis(const float* w, float dt, float* R) {   // R = Rot(w*dt) * R
    float a = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]) * dt;
    if (a < 1e-6f) return;
    float x = w[0] * dt / a, y = w[1] * dt / a, z = w[2] * dt / a, c = cosf(a), s = sinf(a), t = 1 - c;
    float M[9] = {t * x * x + c, t * x * y + s * z, t * x * z - s * y,
                  t * x * y - s * z, t * y * y + c, t * y * z + s * x,
                  t * x * z + s * y, t * y * z - s * x, t * z * z + c};   // по столбцам
    float r[9];
    for (int col = 0; col < 3; col++)
        for (int row = 0; row < 3; row++)
            r[col * 3 + row] = M[row] * R[col * 3] + M[3 + row] * R[col * 3 + 1] + M[6 + row] * R[col * 3 + 2];
    memcpy(R, r, sizeof r);
}

#include "emp.inc"

bool Game::PhysObj::cargoFloor(const Collision& col,float above,float below,float& gz,int& id) const {
    const float base=pos[2]-hz;
    const float reach=std::min(.28f,r*.5f);
    const float offsets[][2]={{0,0},{reach,0},{-reach,0},{0,reach},{0,-reach}};
    bool found=false; gz=base-below; id=-1;
    // The box centre may be over a seam in the row below. Test the footprint
    // against other bodies and the map, excluding only the querying body.
    auto sample=[&](float x,float y) {
        float z,n; int owner=-1;
        if (col.groundBelow(pos[0]+x,pos[1]+y,base+above,gz,z,n,box,&owner) && (!found || z>gz)) {
            gz=z; id=owner; found=true;
        }
    };
    for (auto& f:offsets) sample(f[0],f[1]);
    // Narrow overlaps are common in low3: two tilted crates share only
    // a 19 cm ledge. Probe the projected bottom corners in local axes.
    if (cargo.axis<0) {
        for(int j=0;j<3;++j) if(fabsf(R[3*j+2])<.25f) {
            const float dx=.91f*cargo.half[j]*R[3*j],dy=.91f*cargo.half[j]*R[3*j+1];
            sample(dx,dy); sample(-dx,-dy);
        }
        for (int mask=0;mask<8;++mask) {
            float corner[3]={};
            for(int j=0;j<3;++j) {
                float side=(mask&(1<<j))?cargo.half[j]:-cargo.half[j];
                for(int k=0;k<3;++k) corner[k]+=R[3*j+k]*side;
            }
            if (corner[2]+hz<.12f) sample(corner[0]*.91f,corner[1]*.91f);
        }
    }
    return found;
}

void Game::setPhysics(const std::vector<PhysInfo>& v, Level& lvl) {
    phys.clear();
    empBarrels.clear(); empWaves.clear(); empHits.clear();
    int pinnedN = 0, hung = 0;
    for (auto& pi : v) {
        PhysObj o; o.inst = pi.inst;
        float mn[3], mx[3];
        if (!lvl.instModelBox(pi.inst, mn, mx)) { o.dead = true; o.explosive = false; phys.push_back(o); continue; }   // индексы = World::Ent::phys
        for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) o.R[c * 3 + k] = pi.m[c * 4 + k];
        for (int k = 0; k < 3; k++) o.c[k] = (mn[k] + mx[k]) * 0.5f;
        float e[3] = {(mx[0] - mn[0]) * 0.5f, (mx[1] - mn[1]) * 0.5f, (mx[2] - mn[2]) * 0.5f};
        for (int k = 0; k < 3; k++) o.pos[k] = pi.m[12 + k] + pi.m[k] * o.c[0] + pi.m[4 + k] * o.c[1] + pi.m[8 + k] * o.c[2];
        o.hz = fabsf(o.R[2]) * e[0] + fabsf(o.R[5]) * e[1] + fabsf(o.R[8]) * e[2];
        float wx = fabsf(o.R[0]) * e[0] + fabsf(o.R[3]) * e[1] + fabsf(o.R[6]) * e[2];
        float wy = fabsf(o.R[1]) * e[0] + fabsf(o.R[4]) * e[1] + fabsf(o.R[7]) * e[2];
        o.r = std::max(0.12f, std::min(1.2f, std::max(wx, wy)));
        o.mass = std::max(0.3f, pi.mass); o.hp = o.hpMax = pi.hp; o.cdRatio = pi.cdRatio; o.cd = pi.cd;
        o.explosive = pi.explosive; o.sleep = 1.f;
        o.circuitBreak = pi.circuitBreak;
        o.ent = pi.ent; o.pinned = pi.pinned; o.immortal = pi.immortal; o.vehicle = pi.vehicle; o.alarm = pi.alarm; memcpy(o.M0, pi.m, 64);
        o.bE = pi.bE; o.bRE = pi.bRE; o.bP = pi.bP; o.bRP = pi.bRP; o.bF = pi.bF; o.snd = pi.snd;
        if (o.bE <= 0 && o.bP <= 0 && !pi.elec) o.cdRatio = 1000.f;   // без Force — не горит, просто ломается при HP <= 0
        o.elec = pi.elec; o.elecR = pi.elecR; o.elecDps = pi.elecDps; o.elecDelay = pi.elecDelay; o.elecRays = pi.elecRays;
        if (pi.emp) {
            o.empIndex = (int)empBarrels.size();
            empBarrels.push_back(pi);
            o.explosive = true;
            o.elec = false; o.bE = o.bP = o.bF = 0.f; o.cdRatio = 1000.f;
        }
        // крупное (колонны, генераторы, щиты, вывески) стоит на месте, пока цело: в Havok такие тела не сдвинуть выстрелом
        if (!o.pinned && (o.hz > 1.0f || o.r > 0.95f || o.elec)) { o.pinned = true; }
        if (!lvl.instNoSolid(o.inst) && o.cargo.init(lvl.instPath(o.inst),mn,mx)) {
            o.box=o.cargo.addTo(lvl.col,pi.m,mn,mx);
            o.hz=o.cargo.halfHeight(o.R);
            if (o.pinned) ++pinnedN;
        } else if (!o.pinned) {   // висит в воздухе (на стене, под потолком) — в оригинале держится на месте, пока цел
            float gz = 0, gn = 1, bot = o.pos[2] - o.hz;
            if (!lvl.col.groundBelow(o.pos[0], o.pos[1], o.pos[2], bot - 4.f, gz, gn) || bot - gz > 0.3f) { o.pinned = true; hung++; }
        }
        // форма модели, а не её габарит: у кабелей, куч мусора, поддонов коробка по габаритам — невидимая стена
        if (o.pinned && o.box<0 && !lvl.instNoSolid(o.inst)) { o.box = lvl.col.addBox(pi.m, mn, mx); lvl.col.setBoxMesh(o.box, lvl.instColTris(o.inst), pi.m); pinnedN++; }
        phys.push_back(o);
    }
    // All supports must be present before deciding whether an object hangs
    // from a wall. Source layers can list the top box before the bottom row.
    int stacked=0, cargo=0;
    for (auto& o:phys) if (!o.dead && o.cargo.solid) {
        ++cargo;
        if (o.pinned) continue;
        float z;
        if (o.cargoFloor(lvl.col,.24f,.32f,z,o.support)) {
            o.ground=true;
            o.supportRevision=lvl.col.boxRevision(o.support);
            if (o.support>=0) ++stacked;
        } else {
            o.pinned=true; ++hung; ++pinnedN;
        }
    }
    LOGI("physics cargo: bodies=%d supported_on_boxes=%d",cargo,stacked);
    if (!empBarrels.empty()) {
        if ((mix || std::getenv("HR_SMOKE")) && !sEmp.ok()) {
            lib.open(*arch, {"dlc1_comp"});
            sEmp.v = lib.group("dlc1_comp", "emp_barrel_explosion");
        }
        const Pcm* clip = sEmp.ok() ? sEmp.v.front() : nullptr;
        LOGI("EMP: %zu barrels, audio %d, emp_barrel_explosion frames=%zu Hz=%d channels=%d mixer=%d",
             empBarrels.size(), (int)sEmp.ok(), clip ? clip->frames() : size_t(0),
             clip ? clip->rate : 0, clip ? clip->ch : 0, (int)(mix != nullptr));
    }
    LOGI("physics: закреплено %d (висят %d)", pinnedN, hung);
    LOGI("physics: с Force %d, электрических %d", (int)std::count_if(phys.begin(), phys.end(), [](const PhysObj& o) { return o.bE > 0 || o.bP > 0; }), (int)std::count_if(phys.begin(), phys.end(), [](const PhysObj& o) { return o.elec; }));
    LOGI("physics: %zu предметов (%d взрывоопасных)", phys.size(), (int)std::count_if(phys.begin(), phys.end(), [](const PhysObj& o) { return o.explosive; }));

}

int Game::rayPhys(const float* o, const float* d, float maxT, float& bt) const {
    int best = -1; bt = maxT;
    for (size_t i = 0; i < phys.size(); i++) {
        const PhysObj& p = phys[i];
        if (p.dead || p.box >= 0) continue;   // закреплённые — коробкой в Collision::raycast
        float r = std::max(p.r, p.hz) * 0.9f;
        float oc[3] = {p.pos[0] - o[0], p.pos[1] - o[1], p.pos[2] - o[2]};
        float t = oc[0] * d[0] + oc[1] * d[1] + oc[2] * d[2];
        if (t < 0 || t > bt) continue;
        float q2 = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - t * t;
        if (q2 > r * r) continue;
        t -= sqrtf(r * r - q2);
        if (t < bt) { bt = std::max(0.f, t); best = (int)i; }
    }
    return best;
}

void Game::hitPhys(Level& lvl, int i, float dmg, const float* dir, float impulse) {
    PhysObj& o = phys[i];
    if (o.dead) return;
    if (o.ent >= 0 && dmg > 0) worldEv.push_back({o.ent, "OnDamage"});   // толчок без урона (касание) — не OnDamage
    if (o.vehicle) {   // hovers: качается от попаданий, OnDamage -> alarmscript (AlarmTurnOnChance), сигнал 10 раз с мигалками
        o.wob = std::min(1.f, o.wob + 0.3f + dmg * 0.004f); o.wobPh = frand() * 6.f;
        if (o.alarmLeft <= 0 && (o.alarm >= 1.f || frand() < std::max(o.alarm, 0.5f))) { o.alarmLeft = 10; o.alarmT = 0; }
    }
    if (o.immortal) return;
    if (o.elec && o.elecT < 0 && dmg > 0) {   // OnDamage -> electricity.Activate(), через 5 с ApplyDamage(9999)
        o.elecT = 0; o.elecTick = 0;
        float p[3] = {o.pos[0], o.pos[1], o.pos[2]};
        if (sElStart.ok()) at(sElStart, p, 1.f, 40);
    }
    if (!o.pinned) {
        if (dmg>0 && impulse>0) o.impactArmed=true;
        float k = impulse / o.mass;
        for (int j = 0; j < 3; j++) o.vel[j] += dir[j] * k;
        o.w[0] += (frand() - 0.5f) * k * 3; o.w[1] += (frand() - 0.5f) * k * 3; o.w[2] += (frand() - 0.5f) * k * 2;
        o.sleep = 0;
    }
#ifdef HR_PC
    if (getenv("HR_PHYSLOG")) LOGI("physhit %d dmg %.2f hp %.2f/%.2f expl %d pinned %d mass %.1f r %.2f hz %.2f vel %.1f %.1f %.1f", i, dmg, o.hp, o.hpMax, (int)o.explosive, (int)o.pinned, o.mass, o.r, o.hz, o.vel[0], o.vel[1], o.vel[2]);
#endif
    if (o.explosive && o.hp > 0) {
        o.hp -= dmg;
        bool was = o.burn >= 0;
        // Explodable: при уроне >= DamageRatioToCountdown % — загорается и взрывается через DamageCountdown
        if (o.hp <= 0) o.burn = o.burn >= 0 ? std::min(o.burn, o.circuitBreak) : o.circuitBreak;
        else if ((o.hpMax - o.hp) / o.hpMax * 100.f >= o.cdRatio && o.burn < 0) o.burn = std::max(0.05f, o.cd);
        if (!was && o.burn >= 0 && o.ent >= 0 && o.flameFx()) worldEv.push_back({o.ent, "OnStartBurning"});
    }
}

// разрушен физ. предмет: его дочерние блокеры (у стен гаража level2_garage_wall — blocker_000 в Objects шаблона) исчезают вместе с ним;
// в оригинале это DestroySelf по событию, у нас оставалась невидимая стена на месте пролома
void Game::dropChildBlockers(Level& lvl, int ent) {
    if (!wld || ent < 0) return;
    for (auto& E : wld->ents) {
        if (E.parent != ent || E.kind != Ent::Blocker) continue;
        E.active = false; E.destroyed = true;
        if (E.box >= 0) lvl.col.enableBox(E.box, false);
    }
}

void Game::explodePhys(Level& lvl, int i) {
    PhysObj& o = phys[i];
    if (o.dead) return;
    o.dead = true; o.burn = -1; o.alarmLeft = 0;
    // OnBreak — разрушение (ворота гаража: мотор -> SetImmortal(false) + ApplyDamage(9999) родителю -> DestroySelf блокера),
    // OnExplode — взрыв (Force шаблона)
    if (o.ent >= 0) { worldEv.push_back({o.ent, "OnBreak"}); worldEv.push_back({o.ent, "OnExplode"}); }
    float p[3] = {o.pos[0], o.pos[1], o.pos[2]};
    if (wld && o.ent >= 0 && o.ent < (int)wld->ents.size()) LOGI("взрыв: %s (%s) у %.1f %.1f %.1f", wld->ents[o.ent].name.c_str(), wld->ents[o.ent].ext.c_str(), p[0], p[1], p[2]);
    if (o.vehicle) {   // explosion_vehicle: корпус остаётся, подпрыгивает (animpathhover_000..002) и горит (fx_fire_hoover_env)
        o.hop = 0; o.hopDir = frand() < 0.5f ? 1.f : -1.f; o.fireT = 12.f;
        lvl.lightsOff(o.inst);   // фары и габариты гаснут
        if (sExplCar.ok()) at(sExplCar, p, 1.f, 90); else at(snd.explRocket, p, 1.f, 70);
        explode(lvl, p, 250.f / DMG, 8.f, 1.8f, 0.9f, 0.35f, 100.f, 340.f);
        return;
    }
    lvl.setHidden(o.inst, true); lvl.lightsOff(o.inst);
    if (o.box >= 0) lvl.col.enableBox(o.box, false);
    dropChildBlockers(lvl, o.ent);
    if (rainOn) rainMap.clear();
    o.elecT = -1;
    if (o.empIndex >= 0) { detonateEmp(o); return; }
    bool blast = o.bE > 0 || o.bP > 0;
    // звук: SoundExplode / SoundBreak шаблона
    const Sfx* sx = o.snd == 1 ? &sDebris : o.snd == 2 ? &sElExpl : o.snd == 3 ? &sFanExpl : o.snd == 4 || o.snd == 5 ? &sCrash : &snd.explRocket;
    if (!sx->ok() || (!blast && !o.snd)) sx = blast ? &snd.explRocket : &sCrash;
    if (sx->ok()) at(*sx, p, 1.f, blast ? 70 : 45);
    if (blast) {   // Force шаблона: Damage/Range врагам (AcceptByTag enemy) и игроку отдельно
        bool el = o.snd == 2 || o.snd == 3 || o.elec;
        explode(lvl, p, o.bE / DMG, std::max(o.bRE, 1.f), el ? 0.5f : 1.8f, el ? 0.9f : 0.9f, el ? 1.6f : 0.35f, o.bP, o.bF, o.bRP > 0 ? o.bRP : -1.f);
    } else {
        // просто разрушается (колонны low4_pillar — fx_pillar_smoke, лавки, вывески): пыль и обломки, без урона
        float s = std::max(0.35f, std::min(2.5f, (o.hz + o.r) * 0.5f));
        const bool small = s < 1.f;
        const bool crate = wld && o.ent >= 0 && o.ent < (int)wld->ents.size() &&
                           wld->ents[o.ent].chain.find("crate") != std::string::npos;
        for (int i = 0; i < (small ? 6 : 14); i++) {
            Particle q; for (int k = 0; k < 3; k++) q.pos[k] = p[k] + frnd(-o.r, o.r) * (k < 2) + (k == 2 ? frnd(-o.hz, o.hz) : 0);
            q.vel[0] = frnd(-1.2f, 1.2f); q.vel[1] = frnd(-1.2f, 1.2f); q.vel[2] = frnd(0.f, 1.5f);
            q.size = (small ? 0.42f : 0.9f) * s * frnd(0.8f, 1.2f); q.grow = 1.6f * s; q.rot = frnd(0, 6.28f); q.rotV = frnd(-1, 1);
            q.life = q.maxLife = small ? frnd(0.5f, 1.2f) : frnd(2.f, 3.5f);
            q.col[0] = 0.45f; q.col[1] = 0.43f; q.col[2] = 0.4f; q.alpha = 0.55f; q.grav = -0.2f; q.drag = 1.5f;
            q.tex = 4; q.frame = 0; q.add = 0; addPart(q);
        }
        for (int i = 0; i < 16; i++) {
            Particle q; memcpy(q.pos, p, 12); q.pos[2] += frnd(-o.hz, o.hz);
            float a = frnd(0.f, 6.2832f), speed = frnd(1.f, small ? 3.6f : 5.f);
            q.vel[0] = cosf(a) * speed; q.vel[1] = sinf(a) * speed; q.vel[2] = frnd(0.5f, small ? 3.8f : 6.f);
            for (int j = 0; j < 3; ++j) q.vel[j] += o.vel[j] * 0.55f;
            q.size = frnd(0.045f, 0.15f) * s; q.grow = 0; q.rot = frnd(0, 6.28f); q.rotV = frnd(-9, 9); q.life = q.maxLife = frnd(1.2f, 2.2f);
            q.col[0] = 0.37f; q.col[1] = 0.35f; q.col[2] = 0.32f; q.alpha = 1; q.grav = 9.81f; q.drag = 0.3f;
            q.tex = crate && ptex[5] ? 5 : 7; q.frame = (uint8_t)(rand() % (q.tex == 5 ? 25 : 36)); q.add = 0; addPart(q);
        }
        if (o.bF > 0) explode(lvl, p, 0, std::max(o.bRE, 1.5f), 1, 1, 1, 0, o.bF, -1, false);   // force: только толкает предметы
        const float dx=p[0]-lastEye[0], dy=p[1]-lastEye[1], dz=p[2]-lastEye[2];
        shake = std::max(shake, (crate ? .08f : .45f) * std::max(0.f,1.f-sqrtf(dx*dx+dy*dy+dz*dz)/12.f));
    }
}

// электрические предметы (base/electricity.nut): Rays лучей, RangeMax, RayDmgPerSec на луч, не больше 3 лучей в цель;
// без целей — бьёт в окружение (RangeEnvMax, слабая текстура). Через elecDelay — ApplyDamage(9999): взрыв force_electrostuff
void Game::updateElectric(Level& lvl, float dt) {
    for (auto& a : arcs) a.life -= dt;
    arcs.erase(std::remove_if(arcs.begin(), arcs.end(), [](const Arc& a) { return a.life <= 0; }), arcs.end());
    for (size_t i = 0; i < phys.size(); i++) {
        PhysObj& o = phys[i];
        if (o.dead || o.elecT < 0) continue;
        o.elecT += dt; o.elecTick -= dt;
        float src[3] = {o.pos[0], o.pos[1], o.pos[2] + o.hz * 0.4f};
        if (o.elecTick <= 0) {
            o.elecTick = frnd(0.08f, 0.2f);
            int rays = 0;
            for (size_t j = 0; j < enemies.size() && rays < o.elecRays; j++) {
                Enemy& e = enemies[j];
                if (e.state == 4) continue;
                float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + defs[e.def].height * 0.55f};
                float d[3] = {c[0] - src[0], c[1] - src[1], c[2] - src[2]};
                float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (L > o.elecR || L < 0.3f) continue;
                for (float& x : d) x /= L;
                float t;
                if (lvl.col.rayStatic(src, d, L - 0.4f, t)) continue;
                int n = std::min(3, o.elecRays - rays);
                for (int q = 0; q < n; q++) { Arc A; memcpy(A.a, src, 12); memcpy(A.b, c, 12); A.b[2] += frnd(-0.4f, 0.4f); A.life = A.maxLife = frnd(0.12f, 0.3f); A.env = false; A.seed = rand(); arcs.push_back(A); }
                rays += n;
                float hd[3] = {d[0], d[1], d[2]};
                memcpy(e.hitDir, hd, 12); e.hitK = 0.4f;
                damageEnemy(lvl, (int)j, o.elecDps * n * (o.elecTick + 0.02f) * 1.6f, nullptr, false);
            }
            for (int q = rays; q < 2; q++) {   // в окружение
                float d[3] = {frnd(-1, 1), frnd(-1, 1), frnd(-0.8f, 0.6f)};
                float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-4f;
                for (float& x : d) x /= l;
                float t;
                if (!lvl.col.raycast(src, d, 6.f, t)) continue;
                Arc A; memcpy(A.a, src, 12); for (int k = 0; k < 3; k++) A.b[k] = src[k] + d[k] * t;
                A.life = A.maxLife = frnd(0.08f, 0.2f); A.env = true; A.seed = rand(); arcs.push_back(A);
                if (rand() % 3 == 0) { float n[3] = {-d[0], -d[1], -d[2]}; spawnImpact(A.b, n, false, true); }
            }
            if (sElSpark.ok() && rand() % 3 == 0) at(sElSpark, src, 0.8f, 30);
            DynLight Lt; memcpy(Lt.pos, src, 12); Lt.col[0] = 0.6f; Lt.col[1] = 1.0f; Lt.col[2] = 2.2f; Lt.r = 7.f; Lt.life = Lt.maxLife = 0.15f;
            dlights.push_back(Lt);
        }
        if (o.elecT >= o.elecDelay) explodePhys(lvl, (int)i);
    }
}

// fx_explodable_lightning: p_bird_lightning_1 (короткие молнии с мерцающим светом lightsIntensityFlickerSpeed 30)
// и p_steam_electric_loop (искры) — у разбитой лавки с рекламой, пока не взорвётся или не выйдет TimeToLive
void Game::sparkFx(const float* p, float dt) {
    if (!curLvl) return;
    if (frand() < dt * 14) {
        int n = 1 + rand() % 2;
        for (int q = 0; q < n; q++) {
            float d[3] = {frnd(-1, 1), frnd(-1, 1), frnd(-0.9f, 0.5f)};
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-4f;
            for (float& x : d) x /= l;
            float t, L = frnd(0.4f, 1.4f);
            bool hit = curLvl->col.raycast(p, d, L, t);
            Arc A; memcpy(A.a, p, 12); for (int k = 0; k < 3; k++) A.b[k] = p[k] + d[k] * (hit ? t : L);
            A.life = A.maxLife = frnd(0.05f, 0.14f); A.env = true; A.seed = rand(); arcs.push_back(A);
            if (hit && rand() % 2 == 0) { float nn[3] = {-d[0], -d[1], -d[2]}; spawnImpact(A.b, nn, false, true); }
        }
        float up[3] = {frnd(-0.3f, 0.3f), frnd(-0.3f, 0.3f), 1};
        if (rand() % 2 == 0) spawnImpact(p, up, false, true);
        DynLight Lt; memcpy(Lt.pos, p, 12); float f = frnd(0.6f, 1.4f);
        Lt.col[0] = 0.5f * f; Lt.col[1] = 0.85f * f; Lt.col[2] = 2.2f * f; Lt.r = 5.f; Lt.life = Lt.maxLife = 0.08f;
        dlights.push_back(Lt);
        glow(p, 0.35f, 0.6f, 0.85f, 1.6f, 0.08f);
        if (sElSpark.ok() && rand() % 3 == 0) at(sElSpark, p, 0.7f, 22);
    }
}

void Game::updatePhysics(Level& lvl, Player& pl, float dt) {
    const Collision& col = lvl.col;
    for (size_t i = 0; i < phys.size(); i++) {
        PhysObj& o = phys[i];
        if (o.dead && !(o.vehicle && (o.hop >= 0 || o.fireT > 0 || o.moved))) continue;
        if (o.burn >= 0 && !o.dead) {
            o.burn -= dt;
            if (o.flameFx() && frand() < dt * 25) { float q[3] = {o.pos[0] + (frand() - 0.5f) * o.r, o.pos[1] + (frand() - 0.5f) * o.r, o.pos[2] + o.hz}; emitFire(q, 0.25f); }
            if (o.burn <= 0) { explodePhys(lvl, (int)i); continue; }
        }
        if (o.pinned) {   // закреплённый: не падает и не толкается; машины — сигнализация, качание, подскок при взрыве
            if (o.alarmLeft > 0 && !o.dead) {
                o.alarmT -= dt;
                if (o.alarmT <= 0) {
                    o.alarmLeft--;
                    const Pcm* pc = sAlarm.ok() ? sAlarm.pick() : nullptr;
                    if (pc && mix) mix->play3d(pc, o.pos, 0.85f, 50);
                    o.alarmT = pc ? (float)pc->frames() / (float)pc->rate + 0.05f : 0.8f;
                    const float* M = o.M0;   // light1/2 — фары спереди (+Y), light3/4 — красные сзади
                    float fr[3], bk[3];
                    for (int k = 0; k < 3; k++) { fr[k] = M[12 + k] + M[4 + k] * 3.9f + M[8 + k] * 1.1f; bk[k] = M[12 + k] - M[4 + k] * 3.8f + M[8 + k] * 0.8f; }
                    DynLight L; memcpy(L.pos, fr, 12); L.col[0] = 2.2f; L.col[1] = 2.2f; L.col[2] = 1.7f; L.r = 6; L.life = L.maxLife = 0.4f; dlights.push_back(L);
                    memcpy(L.pos, bk, 12); L.col[0] = 2.4f; L.col[1] = 0.1f; L.col[2] = 0.1f; L.r = 4; dlights.push_back(L);
                    glow(fr, 0.9f, 1.6f, 1.6f, 1.3f, 0.4f); glow(bk, 0.7f, 1.8f, 0.1f, 0.1f, 0.4f);
                }
            }
            float ax = 0, ay = 0, dz = 0;
            if (o.wob > 0) { o.wob = std::max(0.f, o.wob - dt * 1.2f); o.wobPh += dt * 20.f; ax = o.wob * 0.03f * sinf(o.wobPh); dz = o.wob * 0.03f * fabsf(sinf(o.wobPh)); }
            if (o.hop >= 0) {
                static const float HZ[7] = {0, .5f, .8f, .5f, 0, .1f, 0}, HA[7] = {0, 5, 8, 5, 0, 1, 0};
                o.hop += dt;
                float u = std::min(5.999f, o.hop / 0.2f); int k = (int)u; float f = u - k;
                dz += HZ[k] + (HZ[k + 1] - HZ[k]) * f; ay += (HA[k] + (HA[k + 1] - HA[k]) * f) * o.hopDir * 0.01745f;
                if (o.hop >= 1.2f) o.hop = -1;
            }
            if (o.fireT > 0) {
                o.fireT -= dt;
                if (frand() < dt * 30) { float q[3] = {o.pos[0] + (frand() - 0.5f) * 2 * o.r, o.pos[1] + (frand() - 0.5f) * 2 * o.r, o.pos[2] + o.hz * 0.6f}; emitFire(q, 0.50f); }
            }
            if (ax != 0 || ay != 0 || dz != 0 || o.moved) {
                float M[16]; memcpy(M, o.M0, 64);
                float ca = cosf(ax), sa = sinf(ax), cb = cosf(ay), sb = sinf(ay);
                for (int k = 0; k < 3; k++) {   // качание вокруг своей X, наклон при подскоке вокруг Y
                    float c0 = o.M0[k], c1 = o.M0[4 + k], c2 = o.M0[8 + k];
                    float n1 = c1 * ca + c2 * sa, n2 = -c1 * sa + c2 * ca;
                    M[k] = c0 * cb - n2 * sb; M[4 + k] = n1; M[8 + k] = c0 * sb + n2 * cb;
                }
                M[14] += dz;
                lvl.moveInstance(o.inst, M);
                o.moved = ax != 0 || ay != 0 || dz != 0;
            }
            continue;
        }
        // A load's support can leave the stack through motion or destruction.
        // Compare revisions for sleeping bodies without a per-frame floor scan.
        if (o.cargo.solid && o.support>=0 && col.boxRevision(o.support)!=o.supportRevision) {
            o.sleep=0; o.ground=false; o.support=-1;
        }
        // Walkable cargo already collides in Player::update. A second radial
        // push here used to throw it sideways as soon as the player landed.
        float dx = o.pos[0] - pl.pos[0], dy = o.pos[1] - pl.pos[1];
        float hd = sqrtf(dx * dx + dy * dy), minD = o.r + Player::radius;
        if (!o.cargo.solid && hd < minD && o.pos[2] + o.hz > pl.pos[2] + 0.1f && o.pos[2] - o.hz < pl.pos[2] + 1.8f) {
            float nx = hd > 1e-3f ? dx / hd : 1, ny = hd > 1e-3f ? dy / hd : 0;
            float push = minD - hd;
            if (o.mass < 4.f) { o.pos[0] += nx * push; o.pos[1] += ny * push; }
            else { pl.pos[0] -= nx * push; pl.pos[1] -= ny * push; }
            float pv = pl.vel[0] * nx + pl.vel[1] * ny;
            if (pv > 0) { float k = std::min(1.f, 1.6f / o.mass); o.vel[0] += nx * pv * k; o.vel[1] += ny * pv * k; o.sleep = 0; }
        }
        if (o.sleep > 0.8f) continue;   // покоится
        o.hitCd -= dt;
        int steps = 1 + (int)(sqrtf(o.vel[0] * o.vel[0] + o.vel[1] * o.vel[1] + o.vel[2] * o.vel[2]) * dt / 0.2f);
        float h = dt / steps;
        for (int st = 0; st < steps; st++) {
            o.vel[2] -= 22.f * h;
            for (int k = 0; k < 3; k++) o.pos[k] += o.vel[k] * h;
            // стены
            float n[3], c[3] = {o.pos[0], o.pos[1], o.pos[2] + std::max(0.f, o.hz - o.r) * 0.5f};
            float r = std::min(o.r, std::max(0.1f, o.hz));
            if (col.pushSphere(c, r, n,o.box) && (!o.cargo.solid || n[2]<.45f)) {
                o.pos[0] += c[0] - o.pos[0] - 0; o.pos[1] = c[1];
                float vn = o.vel[0] * n[0] + o.vel[1] * n[1] + o.vel[2] * n[2];
                if (vn < 0) for (int k = 0; k < 3; k++) o.vel[k] -= 1.35f * vn * n[k];
            }
            // пол
            float gz, gn;
            o.ground = false;
            bool floor=false;
            if (o.vel[2]<=.5f) {
                if (o.cargo.solid) {
                    floor=o.cargoFloor(col,.24f,.05f,gz,o.support);
                    o.supportRevision=col.boxRevision(o.support);
                } else floor=col.groundBelow(o.pos[0], o.pos[1], o.pos[2] + 0.3f, o.pos[2] - o.hz - 0.05f, gz, gn);
            }
            if (floor && o.pos[2]-o.hz<=gz+.02f) {
                o.pos[2] = gz + o.hz;
                if (o.vel[2] < -3.f) {
                    if (o.hitCd <= 0 && snd.impactWall.ok()) { at(snd.impactWall, o.pos, 0.3f, 25); o.hitCd = 0.3f; }
                    o.vel[2] = -o.vel[2] * 0.25f;
                    // Passive movement or a lost support is not an attack.
                    if (o.impactArmed && o.explosive && o.vel[2] > 2.5f) hitPhys(lvl, (int)i, 2.f, o.vel, 0);
                } else o.vel[2] = 0;
                o.impactArmed=false;
                o.ground = true;
                float f = o.cargo.axis>=0 ? 1.f : std::max(0.f, 1.f - 3.5f * h);
                o.vel[0] *= f; o.vel[1] *= f;
            }
        }
        // вращение: на полу предмет не катится шаром — скользит с трением и оседает на ближайшую грань
        // (ось модели, сильнее всего смотрящая вверх/вниз, доворачивается до вертикали); в воздухе — кувыркается и затухает
        bool rolling=o.ground && o.cargo.roll(o.R,o.vel,o.w,dt);
        if (o.ground && !rolling) {
            int kb = 2; float bd = 0;
            for (int k = 0; k < 3; k++) { float d = fabsf(o.R[3 * k + 2]); if (d > bd) { bd = d; kb = k; } }
            float ax[3] = {o.R[3 * kb], o.R[3 * kb + 1], o.R[3 * kb + 2]};
            float sg = ax[2] >= 0 ? 1.f : -1.f;
            float cr[3] = {ax[1] * sg, -ax[0] * sg, 0};   // ось x (0,0,sg): поворот, ставящий ось вертикально
            float sn = sqrtf(cr[0] * cr[0] + cr[1] * cr[1]);
            float ang = asinf(std::min(1.f, sn));
            float tw[3] = {0, 0, o.w[2] * std::max(0.f, 1.f - dt * 6)};
            if (sn > 1e-4f) { tw[0] = cr[0] / sn * ang * 7.f; tw[1] = cr[1] / sn * ang * 7.f; }
            for (int k = 0; k < 3; k++) o.w[k] += (tw[k] - o.w[k]) * std::min(1.f, dt * 10);
            float f = std::max(0.f, 1.f - 4.f * dt);   // трение скольжения сильнее
            o.vel[0] *= f; o.vel[1] *= f;
        } else if (!o.ground) for (float& x : o.w) x *= std::max(0.f, 1.f - dt * 0.5f);
        rotAxis(o.w, dt, o.R);
        if (o.cargo.solid) {
            const float hz=o.cargo.halfHeight(o.R);
            if (o.ground) o.pos[2]+=hz-o.hz;
            o.hz=hz;
        }
        float sp = fabsf(o.vel[0]) + fabsf(o.vel[1]) + fabsf(o.vel[2]) + (fabsf(o.w[0]) + fabsf(o.w[1]) + fabsf(o.w[2])) * 0.2f;
        o.sleep = o.ground && sp < 0.08f ? o.sleep + dt : 0;
        if (o.sleep > 0.8f) { o.vel[0] = o.vel[1] = o.vel[2] = 0; o.w[0] = o.w[1] = o.w[2] = 0; }
        float M[16] = {o.R[0], o.R[1], o.R[2], 0, o.R[3], o.R[4], o.R[5], 0, o.R[6], o.R[7], o.R[8], 0, 0, 0, 0, 1};
        for (int k = 0; k < 3; k++) M[12 + k] = o.pos[k] - (o.R[k] * o.c[0] + o.R[3 + k] * o.c[1] + o.R[6 + k] * o.c[2]);
        lvl.moveInstance(o.inst, M);
        if (o.box>=0) lvl.col.setBox(o.box,M);
    }
}

// ---------- снаряды: модели из data/items, спрайты из fx оружия, свет ----------
void Game::initProjMeshes(const Archives& A, Level& lvl) {
    static const char* mesh[3] = {"data/items/rocket/rocket", "data/items/grenade/frag", "data/items/grenade/sticky"};
    static const int n[3] = {6, 8, 8};
    float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -1000, 1};
    for (int k = 0; k < 3; k++) {
        projPool[k].clear(); projBusy[k].clear();
        for (int i = 0; i < n[k]; i++) {
            int id = lvl.addPropInstance(A, mesh[k], I, false, true);
            if (id < 0) { LOGI("proj mesh missing: %s", mesh[k]); break; }
            projPool[k].push_back(id);
        }
        projBusy[k].assign(projPool[k].size(), false);
    }
    projLvl = &lvl;
    LOGI("proj meshes: rocket %zu, frag %zu, sticky %zu", projPool[0].size(), projPool[1].size(), projPool[2].size());
}

#include "sandbox_weather.inc"

float Game::rainGround(const Level& lvl, float x, float y) {
    const float scale = rainFine ? 2.f : 1.f;
    const int ix = (int)floorf(x * scale), iy = (int)floorf(y * scale);
    const uint64_t k = ((uint64_t)(uint32_t)ix << 32) | (uint32_t)iy;
    auto it = rainMap.find(k);
    if (it != rainMap.end()) return it->second;
    float o[3] = {(ix + 0.5f) / scale, (iy + 0.5f) / scale, rainTop}, d[3] = {0, 0, -1};
    // Imported maps can exceed 200 m in height. Never cache movable sandbox
    // props as permanent roofs when a player carries them through the rain.
    const float limit = sbWeather ? std::max(200.f, rainTop - lvl.bmin[2] + 1.f) : 200.f;
    float t = limit;
    bool hit = sbWeather ? lvl.col.rayStatic(o, d, limit, t) : lvl.col.raycast(o, d, limit, t);
    float gz = hit ? rainTop - t : -1e9f;
    if (rainMap.size() > (sbWeather ? 8192u : 60000u)) rainMap.clear();
    rainMap[k] = gz;
    return gz;
}

bool Game::rainExposed(const Level& lvl, const float* cam) {
    if (!rainEnabled() || !cam || !(cam[2] < rainTop) || !std::isfinite(cam[0]) || !std::isfinite(cam[1])) return false;
    if (rainFine != fxHigh) { rainFine = fxHigh; rainMap.clear(); }
    // Sample the drop cache in a cross. A single narrow ledge or a missed
    // roof triangle should not switch the whole screen between wet and dry.
    const float cell = rainFine ? .5f : 1.f;
    constexpr int offsets[5][2] = {{0,0},{1,0},{-1,0},{0,1},{0,-1}};
    int clear = 0, covered = 0;
    for (const auto& a : offsets) {
        float z = rainGround(lvl, cam[0] + a[0]*cell, cam[1] + a[1]*cell);
        if (z < cam[2]) ++clear; else ++covered;
        if (clear == 3 || covered == 3) break;
    }
    return clear >= 3;
}

void Game::updateRain(const Level& lvl, const float* eye, float dt) {
    if (!rainOn) return;
    if (sbWeather) { updateSandboxWeather(lvl, eye, dt); return; }
    if (!rainTex && arch) { rainTex = loadTex(*arch, "rain_1x16"); splashTex = loadTex(*arch, "rain_splash"); }
    if (rainFine != fxHigh) { rainFine = fxHigh; rainMap.clear(); }
    const size_t want = (size_t)((fxHigh ? 320 : 165) * std::min(3.f, std::max(0.f, rainK)));
    if (drops.size() > want) drops.resize(want);
    const float wind = 0.84f + 0.32f * sinf(1.7f * fxClock) + 0.18f * sinf(3.1f * fxClock);
    auto spawn = [&](Drop& q, bool anyZ) {
        for (int tries = 0; tries < 4; tries++) {
            float an = frand() * 6.2832f, r = 1.f + sqrtf(frand()) * 13.f;
            float x = eye[0] + cosf(an) * r, y = eye[1] + sinf(an) * r, gz = rainGround(lvl, x, y);
            if (gz > eye[2] + 1.f && tries < 3) continue;   // над клеткой крыша выше игрока: там капли не видно
            float top = std::min(rainTop, eye[2] + 9.f);
            q.p[0] = x; q.p[1] = y; q.gz = gz; q.v = 22.f + frand() * 8.f;
            q.vx = wind + frnd(-0.15f, 0.15f); q.vy = 0.42f * wind + frnd(-0.12f, 0.12f);
            if (gz >= top || gz > eye[2] + 1.f) {
                q.v = 0.f; q.p[2] = frnd(0.18f, 0.52f); return; // под крышей повторяем попытку позже
            }
            q.p[2] = anyZ ? std::max(gz, eye[2] - 6.f) + frand() * std::max(0.5f, top - std::max(gz, eye[2] - 6.f)) : top - frand() * 1.5f;
            if (q.p[2] < gz) q.p[2] = gz + 0.1f;
            return;
        }
    };
    if (drops.size() < want) { size_t n = drops.size(); drops.resize(want); for (size_t i = n; i < want; i++) spawn(drops[i], true); }
    for (auto& q : drops) {
        if (q.v == 0.f) { if ((q.p[2] -= dt) <= 0) spawn(q, true); continue; }
        float oldZ = q.p[2];
        q.p[2] -= q.v * dt; q.p[0] += q.vx * dt; q.p[1] += q.vy * dt;
        q.gz = rainGround(lvl, q.p[0], q.p[1]);
        float dx = q.p[0] - eye[0], dy = q.p[1] - eye[1];
        if (q.p[2] <= q.gz) {
            if (oldZ >= q.gz && q.gz > -1e8f && dx * dx + dy * dy < 64.f && splashes.size() < 100 && frand() < 0.5f) {
                float origin[3] = {q.p[0], q.p[1], q.gz + 0.4f}, down[3] = {0, 0, -1}, hit;
                if (lvl.col.raycast(origin, down, 0.8f, hit) && lvl.col.hitN[2] > 0.85f)
                    splashes.push_back({{q.p[0], q.p[1], origin[2] - hit + 0.014f}, 0.18f});
            }
            spawn(q, false);
        } else if (dx * dx + dy * dy > 15.f * 15.f || q.p[2] < eye[2] - 12.f) spawn(q, false);
    }
    {   static float lt = 0; if ((lt += dt) > 3.f) { lt = 0; int vis = 0; for (auto& q : drops) if (q.gz <= eye[2] + 1.f) vis++;
        LOGI("rain: капель %zu, под открытым небом %d, всплесков %zu", drops.size(), vis, splashes.size()); } }
    for (auto& s : splashes) s.life -= dt;
    splashes.erase(std::remove_if(splashes.begin(), splashes.end(), [](const Splash& s) { return s.life <= 0; }), splashes.end());
}

void Game::drawRain(const float* cam) {
    if (!rainOn || !rainTex || drops.empty()) return;
    static std::vector<float> v;
    v.clear();
    auto quad = [&](const float* c, const float* ax, const float* ay) {
        static const int ord[6] = {0, 1, 2, 1, 3, 2};
        for (int k : ord) {
            float dx = (k & 1) ? 1.f : -1.f, dy = (k >> 1) ? 1.f : -1.f;
            for (int j = 0; j < 3; j++) v.push_back(c[j] + ax[j] * dx + ay[j] * dy);
            v.push_back((float)k);
        }
    };
    // p_rain_2x2: rain_1x16 (16 полос в ряд), размер 0.038, растяжение по скорости, цвет -3419164 (203,211,228), альфа 0.5;
    // четыре пачки — по столбцу листа на каждую
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, rainTex);
    glUniform4f(fxCol, 0.8f, 0.83f, 0.9f, 0.55f);
    for (int b = 0; b < 4; b++) {
        v.clear();
        for (size_t i = b; i < drops.size(); i += 4) {
            const Drop& q = drops[i];
            if (q.v == 0.f) continue;
            float dir[3] = {q.vx / q.v, q.vy / q.v, -1.f};
            float to[3] = {q.p[0] - cam[0], q.p[1] - cam[1], q.p[2] - cam[2]};
            float d2 = to[0] * to[0] + to[1] * to[1] + to[2] * to[2];
            if (d2 < 0.3f) continue;
            float sd[3] = {dir[1] * to[2] - dir[2] * to[1], dir[2] * to[0] - dir[0] * to[2], dir[0] * to[1] - dir[1] * to[0]};
            float sl = sqrtf(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]);
            if (sl < 1e-4f) continue;
            float w = 0.038f + sqrtf(d2) * 0.002f;   // вдали чуть шире, чтобы полоса не тоньше пикселя
            float trail = q.v * 0.014f, ax[3], ay[3], mid[3];
            for (int j = 0; j < 3; ++j) { ax[j] = sd[j] * w / sl; ay[j] = dir[j] * trail; mid[j] = q.p[j] - ay[j]; }
            quad(mid, ax, ay);
        }
        if (v.empty()) continue;
        int col = (b * 5 + 2) % 16;
        glUniform4f(fxUV, col / 16.f, 0, 1 / 16.f, 1);
        glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(v.size() / 4));
    }
    glUniform4f(fxUV, 0, 0, 1, 1);
    if (splashTex && !splashes.empty()) {   // всплески на земле: rain_splash лёжа
        v.clear();
        for (auto& s : splashes) {
            float k = 1.f - s.life / 0.18f, r = 0.06f + 0.12f * k;
            float ax[3] = {r, 0, 0}, ay[3] = {0, r, 0};
            quad(s.p, ax, ay);
        }
        glBindTexture(GL_TEXTURE_2D, splashTex);
        glUniform4f(fxCol, 0.8f, 0.85f, 0.95f, 0.5f);
        glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(v.size() / 4));
    }
}

void Game::syncProjMeshes(float dt) {
    if (!projLvl) return;
    for (int k = 0; k < 3; k++) projBusy[k].assign(projPool[k].size(), false);
    for (auto& p : projs) {
        const WeaponMode& m = modes[p.mode / 16][p.mode % 16];
        int want = p.mode / 16 == 1 ? -1 : m.kind == 3 ? 0 : m.kind == 2 ? 1 : m.kind == 4 ? 2 : -1;
        if (want != p.pool) { p.pool = want; p.slot = -1; }
        if (p.pool >= 0 && p.slot >= 0 && p.slot < (int)projBusy[p.pool].size()) projBusy[p.pool][p.slot] = true;
        else p.slot = -1;
    }
    for (auto& p : projs) {
        if (p.pool < 0 || p.slot >= 0) continue;
        for (size_t i = 0; i < projBusy[p.pool].size(); i++) if (!projBusy[p.pool][i]) { projBusy[p.pool][i] = true; p.slot = (int)i; break; }
    }
    for (int k = 0; k < 3; k++)
        for (size_t i = 0; i < projPool[k].size(); i++) if (!projBusy[k][i]) projLvl->setHidden(projPool[k][i], true);
    for (auto& p : projs) {
        if (p.pool < 0 || p.slot < 0) continue;
        float M[16];
        if (p.pool == 0) {   // ракета — носом по скорости (+Y модели)
            float d[3] = {p.vel[0], p.vel[1], p.vel[2]}, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (l < 1e-3f) { d[0] = 1; d[1] = 0; d[2] = 0; l = 1; }
            for (float& x : d) x /= l;
            float x[3] = {d[1], -d[0], 0}; float xl = sqrtf(x[0] * x[0] + x[1] * x[1]);
            if (xl < 1e-3f) { x[0] = 1; x[1] = 0; xl = 1; }
            for (float& v : x) v /= xl;
            float z[3] = {x[1] * d[2] - x[2] * d[1], x[2] * d[0] - x[0] * d[2], x[0] * d[1] - x[1] * d[0]};
            float MM[16] = {x[0], x[1], x[2], 0, d[0], d[1], d[2], 0, z[0], z[1], z[2], 0, p.pos[0], p.pos[1], p.pos[2], 1};
            memcpy(M, MM, 64);
        } else {
            if (!p.stuck) rotAxis(p.w, dt, p.R);
            float MM[16] = {p.R[0], p.R[1], p.R[2], 0, p.R[3], p.R[4], p.R[5], 0, p.R[6], p.R[7], p.R[8], 0, p.pos[0], p.pos[1], p.pos[2], 1};
            memcpy(M, MM, 64);
        }
        int id = projPool[p.pool][p.slot];
        projLvl->moveInstance(id, M);
        projLvl->setHidden(id, false);
    }
}

void Game::fxQuad(const float* c, const float* ax, const float* ay, GLuint tex, float r, float g, float b, float a, int mirror, const float* uv) {
    if (!tex) return;
    if (uv) glUniform4f(fxUV, uv[0], uv[1], uv[2], uv[3]); else glUniform4f(fxUV, 0, 0, 1, 1);
    float q[16];
    for (int ci = 0; ci < 4; ci++) {
        float dx = (ci & 1) ? 1.f : -1.f, dy = (ci >> 1) ? 1.f : -1.f;
        if (mirror & 1) dx = -dx;
        if (mirror & 2) dy = -dy;
        for (int j = 0; j < 3; j++) q[ci * 4 + j] = c[j] + ax[j] * dx + ay[j] * dy;
        q[ci * 4 + 3] = (float)ci;
    }
    glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform4f(fxCol, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void Game::drawWorldFx(const float* VP, const float* cam, const float* R, const float* U) {
    sbDrawn = 0;
    if (!fxProg || (projs.empty() && tracers.empty() && parts.empty() && decals.empty() && eshots.empty() && !wld && arcs.empty() && empWaves.empty() && !rainOn)) return;
    glUseProgram(fxProg);
    glUniformMatrix4fv(fxMVP, 1, GL_FALSE, VP);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glBindVertexArray(fxVao); glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    // следы на стенах: прозрачность, чуть к камере, без записи глубины
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.f, -4.f);
    for (auto& d : decals) {
        float dx = d.pos[0] - cam[0], dy = d.pos[1] - cam[1];
        if (dx * dx + dy * dy > 60.f * 60.f) continue;
        fxQuad(d.pos, d.ax, d.ay, ptex[d.tex], d.col, d.col, d.col, 1.f);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (sbWeather) drawSandboxWeather(VP, cam, R, U);
    else drawRain(cam);
    // частицы: сначала дым/крошка (прозрачность), затем огонь и искры (сложение)
    static const int grid[] = {1, 2, 3, 2, 1, 5, 1, 6, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 4, 1, 1, 1, 2, 1, 2};
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); else glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        for (auto& q : parts) {
            if ((q.add != 0) != (pass == 1)) continue;
            float k = q.life / q.maxLife, x = 1 - k;
            float h = std::max(0.002f, q.size + q.grow * x);
            float a = q.alpha * (x < 0.1f ? x / 0.1f : k > 0.5f ? 1.f : k / 0.5f);
            int gn = grid[q.tex];
            const int frame = q.tex == 24 ? std::min(3, (int)(x * 4.f)) : q.frame;
            float uv[4] = {(frame % gn) / (float)gn, (frame / gn % gn) / (float)gn, 1.f / gn, 1.f / gn};
            if (q.tex == 24) { uv[1] += uv[3]; uv[3] = -uv[3]; }
            float cr = cosf(q.rot) * h, sr = sinf(q.rot) * h, ax[3], ay[3];
            for (int j = 0; j < 3; j++) { ax[j] = R[j] * cr + U[j] * sr; ay[j] = -R[j] * sr + U[j] * cr; }
            if (q.tex == 0) {
                float vx = 0.f, vy = 0.f;
                for (int j = 0; j < 3; ++j) { vx += q.vel[j] * R[j]; vy += q.vel[j] * U[j]; }
                const float speed = sqrtf(vx * vx + vy * vy);
                if (speed > 0.1f) {
                    const float length = h + std::min(h * 6.f, speed * 0.012f);
                    for (int j = 0; j < 3; ++j) {
                        ax[j] = (R[j] * vx + U[j] * vy) * length / speed;
                        ay[j] = (-R[j] * vy + U[j] * vx) * h / speed;
                    }
                }
            }
            if (q.tex == 24) {
                float sway = sinf(fxClock * 8.f + q.pos[2] * 2.5f + q.frame * 1.6f);
                for (int j = 0; j < 3; ++j) {
                    ay[j] = ay[j] * (1.15f + 0.6f * x) + R[j] * h * (0.08f + x * 0.14f) * sway;
                    ax[j] *= 1.f - 0.5f * x;
                }
                a *= 0.93f + 0.07f * sway;
            }
            const float cooling = (q.tex == 1 || q.tex == 24) ? x : 0.f;
            fxQuad(q.pos, ax, ay, ptex[q.tex], q.col[0], q.col[1] * (1.f - 0.53f * cooling),
                   q.col[2] * (1.f - 0.75f * cooling), a, 0, uv);
        }
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    if (!empWaves.empty()) drawEmpWaves();
    drawBeams(cam, R, U);
    auto bill = [&](const float* c, float h, float rot, GLuint tex, float r, float g, float b, float a) {
        float cr = cosf(rot) * h, sr = sinf(rot) * h, ax[3], ay[3];
        for (int j = 0; j < 3; j++) { ax[j] = R[j] * cr + U[j] * sr; ay[j] = -R[j] * sr + U[j] * cr; }
        float bo = tex == wfxTex[0] || tex == wfxTex[1] ? 3.5f : 1.8f;   // текстуры ореолов тёмные: в оригинале HDR
        fxQuad(c, ax, ay, tex, r * bo, g * bo, b * bo, a);
    };
    for (auto& p : projs) {
        const WeaponMode& m = modes[p.mode / 16][p.mode % 16];
        bool plasma = p.mode / 16 == 1;
        float fl = 0.9f + 0.1f * sinf(p.age * 60.f);
        if (m.kind == 9) {   // самонаводящаяся плазма: путь виден сквозь стены (x-ray)
            float near = std::min(1.f, 0.4f + p.age * 4.f);
            if (p.age > 0.15f) glDisable(GL_DEPTH_TEST);   // у ствола — обычной глубиной, дальше путь виден сквозь стены
            bill(p.pos, 0.22f * fl * near, p.age * 9.f, wfxTex[1], 0.5f, 1.f, 0.7f, 0.9f);
            bill(p.pos, 0.08f * near, 0, wfxTex[0], 0.8f, 1.f, 0.9f, 1.f);
            glEnable(GL_DEPTH_TEST);
        } else if (plasma) {   // fx_plasmagun_proj: один шар — голубой ореол и яркое ядро
            bool gren = m.kind == 2;
            float big = gren ? 1.5f : 1.f;
            float pulse = gren && p.stuck ? 0.8f + 0.2f * sinf(p.age * 25.f) : 1.f;
            float near = std::min(1.f, 0.45f + p.age * 6.f);   // у самого ствола меньше — не закрывает пол-экрана
            bill(p.pos, 0.22f * big * pulse * near, p.age * 9.f, wfxTex[1], 0.45f, 0.8f, 1.f, 0.9f * fl);
            bill(p.pos, 0.08f * big * near, 0, wfxTex[0], 0.75f, 0.95f, 1.f, 1.f);
        } else if (m.kind == 3) {   // ракета: flare_g 0.75 (1, .87, .82) + огонь двигателя
            float d[3] = {p.vel[0], p.vel[1], p.vel[2]}, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float tail[3]; for (int k = 0; k < 3; k++) tail[k] = p.pos[k] - (l > 1e-3f ? d[k] / l : 0) * 0.35f;
            bill(tail, 0.375f * fl, p.age * 5.f, wfxTex[0], 1.f, 0.87f, 0.82f, 1.f);
            bill(tail, 0.22f, p.age * 17.f, wfxTex[2], 1.f, 0.7f, 0.4f, 0.9f);
        } else if (m.kind == 2) {   // граната: flare_rail (flare1) 0.5, розово-красный
            bill(p.pos, 0.25f * fl, 0, wfxTex[1], 1.f, 0.75f, 0.76f, 0.9f);
        } else if (m.kind == 4) {   // липкая: жёлтый огонёк, мигает когда прилипла
            float blink = p.stuck ? (sinf(p.ttl * 30) > 0 ? 1.f : 0.25f) : 0.8f;
            bill(p.pos, 0.2f, 0, wfxTex[1], 1.f, 1.f, 0.2f, blink);
        }
    }
    // выстрелы врагов: болт — оранжевый огонёк с полосой, плазма гориллы — голубая молния, ракета, граната
    for (auto& s : eshots) {
        float fl = 0.9f + 0.1f * sinf(s.age * 50.f);
        if (s.kind == 5) {
            bill(s.pos, 0.45f, s.age * 9.f, wfxTex[1], 0.45f, 0.8f, 1.f, 0.9f * fl);
            bill(s.pos, 0.26f, -s.age * 23.f, wfxTex[3], 0.7f, 0.95f, 1.f, 1.f);
        } else if (s.kind == 3) {
            float l = sqrtf(s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]);
            float tail[3]; for (int k = 0; k < 3; k++) tail[k] = s.pos[k] - (l > 1e-3f ? s.vel[k] / l : 0) * 0.3f;
            bill(tail, 0.4f * fl, s.age * 5.f, wfxTex[0], 1.f, 0.87f, 0.82f, 1.f);
            bill(tail, 0.24f, s.age * 17.f, wfxTex[2], 1.f, 0.7f, 0.4f, 0.9f);
        } else if (s.kind == 4) {
            bill(s.pos, 0.3f * fl, 0, wfxTex[1], 1.f, 0.55f, 0.3f, 1.f);
        } else {
            bill(s.pos, 0.2f * fl, s.age * 7.f, wfxTex[0], 1.f, 0.6f, 0.25f, 1.f);
            float l = sqrtf(s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]);
            if (l > 1e-3f) {
                float d[3] = {s.vel[0] / l, s.vel[1] / l, s.vel[2] / l}, c[3], ax[3], ay[3], mid[3];
                float len = std::min(0.6f, s.age * l);
                for (int j = 0; j < 3; j++) { c[j] = s.pos[j] - d[j] * len * 0.5f; ax[j] = d[j] * len * 0.5f; mid[j] = c[j] - cam[j]; }
                float sd[3] = {d[1] * mid[2] - d[2] * mid[1], d[2] * mid[0] - d[0] * mid[2], d[0] * mid[1] - d[1] * mid[0]};
                float sl = sqrtf(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]);
                if (sl > 1e-5f) { for (int j = 0; j < 3; j++) ay[j] = sd[j] / sl * 0.06f; fxQuad(c, ay, ax, wfxTex[4], 2.0f, 1.0f, 0.4f, 1.f); }
            }
        }
    }
    // луч рейлгана: синяя полоса (как в оригинале) от ствола до попадания, гаснет за 0.6 с (fx_railgun_shot / rail_trace)
    for (auto& rl : rails) {
        float k = rl.life / rl.maxLife;
        float d[3] = {rl.b[0] - rl.a[0], rl.b[1] - rl.a[1], rl.b[2] - rl.a[2]};
        float c[3], ax[3], mid[3];
        for (int j = 0; j < 3; j++) { c[j] = (rl.a[j] + rl.b[j]) * 0.5f; ax[j] = d[j] * 0.5f; mid[j] = c[j] - cam[j]; }
        float sd[3] = {d[1] * mid[2] - d[2] * mid[1], d[2] * mid[0] - d[0] * mid[2], d[0] * mid[1] - d[1] * mid[0]};
        float sl = sqrtf(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]);
        if (sl < 1e-5f) continue;
        for (int w = 0; w < 2; w++) {
            float hw = w ? 0.025f : 0.09f + (1 - k) * 0.08f, ay[3];
            for (int j = 0; j < 3; j++) ay[j] = sd[j] / sl * hw;
            if (w) fxQuad(c, ay, ax, wfxTex[4], 1.2f, 1.6f, 2.f, k);
            else fxQuad(c, ay, ax, wfxTex[4], 0.15f, 0.45f, 2.2f, k * 0.9f);
        }
    }
    // следы пуль: вытянутая полоса вдоль выстрела, повёрнутая к камере
    for (auto& t : tracers) {
        float k = t.life / t.maxLife;
        float d[3] = {t.b[0] - t.a[0], t.b[1] - t.a[1], t.b[2] - t.a[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 0.5f) continue;
        // летящий отрезок: голова движется от ствола к цели
        float head = std::min(1.f, (1 - k) * 1.6f + 0.25f), tailT = std::max(0.f, head - 14.f / l);
        // концы не ближе 1 м к камере: иначе отрезок уходит за ближнюю плоскость и проекция растягивает его
        // в полосу через весь экран (выстрел в упор в стену, пуля врага, попавшая в игрока)
        {
            float o[3] = {t.a[0] - cam[0], t.a[1] - cam[1], t.a[2] - cam[2]};
            float A = l * l, B = 2 * (o[0] * d[0] + o[1] * d[1] + o[2] * d[2]), C = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - 1.f;
            float D = B * B - 4 * A * C;
            if (D > 0) {   // участок отрезка внутри сферы 1 м вокруг камеры: [t0, t1]
                float sq = sqrtf(D), t0 = (-B - sq) / (2 * A), t1 = (-B + sq) / (2 * A);
                if (tailT >= t0 && tailT < t1) tailT = t1;
                if (head > t0 && head <= t1) head = t0;
                if (head - tailT < 0.02f || (tailT < t0 && head > t1)) continue;
            }
        }
        float c[3], ax[3], ay[3], mid[3];
        for (int j = 0; j < 3; j++) { c[j] = t.a[j] + d[j] * (head + tailT) * 0.5f; ax[j] = d[j] * (head - tailT) * 0.5f; }
        for (int j = 0; j < 3; j++) mid[j] = c[j] - cam[j];
        float sd[3] = {d[1] * mid[2] - d[2] * mid[1], d[2] * mid[0] - d[0] * mid[2], d[0] * mid[1] - d[1] * mid[0]};
        float sl = sqrtf(sd[0] * sd[0] + sd[1] * sd[1] + sd[2] * sd[2]);
        if (sl < 1e-5f) continue;
        for (int j = 0; j < 3; j++) ay[j] = sd[j] / sl * 0.04f;
        fxQuad(c, ay, ax, wfxTex[4], 1.8f, 1.4f, 0.9f, 0.9f * k);
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

int Game::collectLights(const float* cam, float (*P)[3], float (*C)[3], float* Rr, int maxN) const {
    struct Cand { float score; float p[3], c[3], r; };
    std::vector<Cand> v;
    auto add = [&](const float* p, float r, float g, float b, float rad) {
        float dx = p[0] - cam[0], dy = p[1] - cam[1], dz = p[2] - cam[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > rad + 40.f) return;
        Cand c; memcpy(c.p, p, 12); c.c[0] = r; c.c[1] = g; c.c[2] = b; c.r = rad;
        c.score = (r + g + b) * rad / (1.f + d);
        v.push_back(c);
    };
    for (auto& p : projs) {
        const WeaponMode& m = modes[p.mode / 16][p.mode % 16];
        if (p.mode / 16 == 1) add(p.pos, 0.35f, 0.75f, 1.4f, 4.5f);          // плазма: AttenuationEnd 3.5
        else if (m.kind == 3) add(p.pos, 1.3f, 1.2f, 0.7f, 6.f);             // ракета: pointlight (1, 1, 0.6), Att 4
        else if (m.kind == 2) add(p.pos, 1.2f, 0.2f, 0.27f, 3.f);            // граната: красный, Att 1.5
        else if (m.kind == 4) add(p.pos, 0.9f, 0.9f, 0.f, p.stuck ? 2.5f : 2.f);   // липкая: жёлтый
    }
    for (auto& s : eshots) {
        if (s.kind == 5) add(s.pos, 0.35f, 0.75f, 1.4f, 4.f);
        else if (s.kind == 3) add(s.pos, 1.3f, 1.2f, 0.7f, 6.f);
        else if (s.kind == 4) add(s.pos, 1.2f, 0.5f, 0.2f, 3.f);
        else add(s.pos, 1.2f, 0.6f, 0.2f, 2.5f);
    }
    for (auto& l : dlights) { float k = l.life / l.maxLife; add(l.pos, l.col[0] * k, l.col[1] * k, l.col[2] * k, l.r); }
    std::sort(v.begin(), v.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
    int n = std::min((int)v.size(), maxN);
    for (int i = 0; i < n; i++) { memcpy(P[i], v[i].p, 12); memcpy(C[i], v[i].c, 12); Rr[i] = v[i].r; }
    return n;
}

void Game::playerHit(float dmg, const float* from) {
    hurt = 1;
    if (dmg <= 0) return;
    { static int nlog = 0; if (nlog++ < 60) LOGI("урон игроку %.1f от %.1f %.1f %.1f, здоровье %.0f", dmg, from ? from[0] : 0.f, from ? from[1] : 0.f, from ? from[2] : 0.f, health); }
    float hpLost = dmg / maxHealth();
    bloodBig = hpLost > 0.2f;
    bloodIdx = bloodCounter % 4; bloodCounter += 1 + (rand() % 3);
    bloodMir = rand() % 4;
    bloodLen = bloodBig ? 5.f : 2.f;      // timeline_length: blood_big 5 с, blood_small 2 с
    bloodT = bloodLen;
    bloodA = std::min(1.f, 0.55f + hpLost * 2.f);
    vibMs = std::max(vibMs, std::min(260, (int)(45 + dmg * 4)));
    vibAmp = std::max(vibAmp, std::min(255, (int)(90 + dmg * 6)));
    if (from) { dmgDirAng = atan2f(from[1] - lastEye[1], from[0] - lastEye[0]); dmgDirT = 1.f; }
}

void Game::drawBlood(int W, int H, float yaw) {
    if (!fxProg || (bloodT <= 0 && dmgDirT <= 0)) return;
    glUseProgram(fxProg);
    float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    glUniformMatrix4fv(fxMVP, 1, GL_FALSE, I);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
    glBindVertexArray(fxVao); glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    if (bloodT > 0) {   // кривая alpha: 0 -> 1 к 13% (big) / 36% (small), затем гаснет
        float x = 1.f - bloodT / bloodLen, pk = bloodBig ? 0.13f : 0.36f;
        float a = x < pk ? x / pk : 1.f - (x - pk) / (1.f - pk);
        a = a * a * (3 - 2 * a);
        GLuint t = bloodTex[(bloodBig ? 0 : 4) + bloodIdx];
        float c[3] = {0, 0, 0}, ax[3] = {1.1f, 0, 0}, ay[3] = {0, -1.1f, 0};   // base_size 1.1 — чуть больше экрана
        fxQuad(c, ax, ay, t, 1, 1, 1, std::min(1.f, a * bloodA * (bloodBig ? 1.f : 1.8f)), bloodMir);
    }
    if (dmgDirT > 0 && splatTex) {   // damage_indicator_big: брызги со стороны удара
        float rel = dmgDirAng - yaw;
        while (rel > 3.14159f) rel -= 6.28318f;
        while (rel < -3.14159f) rel += 6.28318f;
        float sx = -sinf(rel), sy = cosf(rel);           // экран: x вправо, y вверх
        float asp = (float)H / W;
        float c[3] = {sx * 0.55f * asp, sy * 0.55f, 0};
        float w = 0.5f, h = 0.15f;                         // base_size (1, 0.3)
        float ax[3] = {-sy * w * asp, sx * w, 0}, ay[3] = {sx * h * asp, sy * h, 0};
        float x = 1.f - dmgDirT, a = x < 0.21f ? x / 0.21f : 1.f - (x - 0.21f) / 0.79f;
        fxQuad(c, ax, ay, splatTex, 1, 1, 1, a);
    }
    glBindVertexArray(0);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
}

// ---------- частицы и следы ----------

void Game::addDecal(const float* p, const float* n, float size, int tex, float col) {
    if (!ptex[tex]) return;
    Decal d; d.tex = (uint8_t)tex; d.col = col;
    float up[3] = {0, 0, 1};
    if (fabsf(n[2]) > 0.9f) { up[0] = 1; up[2] = 0; }
    float ax[3] = {up[1] * n[2] - up[2] * n[1], up[2] * n[0] - up[0] * n[2], up[0] * n[1] - up[1] * n[0]};
    float l = sqrtf(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]); for (float& x : ax) x /= l;
    float ay[3] = {n[1] * ax[2] - n[2] * ax[1], n[2] * ax[0] - n[0] * ax[2], n[0] * ax[1] - n[1] * ax[0]};
    float r = frnd(0, 6.2832f), c = cosf(r) * size * 0.5f, s = sinf(r) * size * 0.5f;
    for (int k = 0; k < 3; k++) { d.ax[k] = ax[k] * c + ay[k] * s; d.ay[k] = -ax[k] * s + ay[k] * c; d.pos[k] = p[k] + n[k] * 0.012f; }
    const size_t MAXD = fxHigh ? 120 : 40;
    if (decals.size() < MAXD) decals.push_back(d); else { decals[decalNext % MAXD] = d; decalNext++; }
}

// fx_w1_gun_concrete_hit: вспышка (p_exp_fireball_small: fire_9), пыль (p_ground_hit_*: smallsmoke),
// крошка (p_debris_wall: debris_wall), искры (spark_mini) + дырка от пули
void Game::emitFire(const float* pos, float size) {
    Particle flame{};
    memcpy(flame.pos, pos, sizeof flame.pos);
    flame.vel[0] = frnd(-0.2f, 0.2f);
    flame.vel[1] = frnd(-0.2f, 0.2f);
    flame.vel[2] = frnd(0.9f, 1.8f);
    flame.grav = -1.7f;
    flame.drag = 0.8f;
    flame.size = size * frnd(0.68f, 1.03f);
    flame.grow = size * 0.64f;
    flame.life = flame.maxLife = frnd(0.42f, 0.66f);
    flame.rot = frnd(-0.35f, 0.35f);
    flame.rotV = frnd(-0.35f, 0.35f);
    flame.col[0] = 1.6f; flame.col[1] = 1.04f; flame.col[2] = 0.7f;
    flame.alpha = 0.85f;
    flame.tex = ptex[24] ? 24 : 1;
    flame.frame = rand() % 4;
    flame.add = 1;
    addPart(flame);

    if (fxHigh && rand() % 3 == 0) {
        Particle ember = flame;
        ember.tex = 0; ember.frame = 0;
        ember.size = frnd(0.009f, 0.024f); ember.grow = -ember.size * 0.7f;
        ember.vel[0] *= 3; ember.vel[1] *= 3; ember.vel[2] *= 2.1f;
        ember.grav = 1.4f; ember.drag = 0.65f;
        ember.life = ember.maxLife = frnd(0.42f, 1.08f);
        ember.col[0] = 2.3f; ember.col[1] = 0.82f; ember.col[2] = 0.16f;
        addPart(ember);
    }

    if (rand() % 4 != 0) return;
    Particle smoke = flame;
    smoke.pos[2] += size * 0.55f;
    smoke.vel[2] *= 0.6f;
    smoke.grow = size * 2.8f;
    smoke.life = smoke.maxLife = frnd(1.2f, 2.1f);
    smoke.col[0] = smoke.col[1] = smoke.col[2] = 0.19f;
    smoke.alpha = 0.44f;
    smoke.tex = 4;
    smoke.frame = 0;
    smoke.add = 0;
    addPart(smoke);
}

void Game::spawnImpact(const float* p, const float* n, bool decal, bool metal) {
    auto P = [&](int tex, int frame, bool add, float size, float grow, float life, float sp, float spread, float grav, float drag,
                 float r, float g, float b, float a) {
        Particle q; memcpy(q.pos, p, 12);
        float d[3];
        for (int k = 0; k < 3; k++) d[k] = n[k] + frnd(-spread, spread);
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1e-3f) l = 1;
        float v = sp * frnd(0.6f, 1.2f);
        for (int k = 0; k < 3; k++) { q.vel[k] = d[k] / l * v; q.pos[k] += n[k] * 0.03f; }
        q.size = size; q.grow = grow; q.rot = frnd(0, 6.28f); q.rotV = frnd(-3, 3); q.life = q.maxLife = life * frnd(0.7f, 1.2f);
        q.col[0] = r; q.col[1] = g; q.col[2] = b; q.alpha = a; q.grav = grav; q.drag = drag;
        q.tex = (uint8_t)tex; q.frame = (uint8_t)frame; q.add = add ? 1 : 0;
        addPart(q);
    };
    P(2, rand() % 9, true, 0.07f, 0.1f, 0.07f, 0.3f, 0.2f, 0, 0, 1.8f, 1.2f, 0.6f, 1.f);              // вспышка попадания
    int ns = metal ? 6 : 3;
    for (int i = 0; i < ns; i++) P(0, 0, true, 0.025f, -0.01f, 0.3f, 7.f, 0.8f, 12.f, 1.f, 2.2f, 1.6f, 0.8f, 1.f);   // искры
    if (!metal) {
        P(3, rand() % 4, false, 0.12f, 0.5f, 0.7f, 0.9f, 0.5f, -0.3f, 2.5f, 0.42f, 0.4f, 0.37f, 0.55f);     // пыль
        for (int i = 0; i < 2; i++) P(5, rand() % 25, false, 0.035f, 0, 0.9f, 4.f, 0.9f, 11.f, 0.5f, 0.45f, 0.43f, 0.4f, 1.f);   // крошка
    }
    if (decal) addDecal(p, n, frnd(0.11f, 0.16f), 9 + rand() % 3, 0.5f);
}

// fx_w1_rocket_hit: огненные шары p_exp_fireball_big_1 (fireball_4, 2x2), искры p_exp_fire (spark_mini),
// обломки p_exp_debris (kamulce), дым (steam), вспышка exp_new3; копоть decals/scorch на полу
void Game::spawnExplosion(const Collision& col, const float* p, float radius, bool plasma) {
    float s = std::max(0.6f, std::min(2.f, radius / 4.f));
    float fr = plasma ? 0.5f : 1.6f, fg = plasma ? 1.2f : 1.15f, fb = plasma ? 1.8f : 0.7f;
    auto P = [&](int tex, int frame, bool add, float size, float grow, float life, float sp, float upB, float grav, float drag,
                 float r, float g, float b, float a) {
        Particle q; memcpy(q.pos, p, 12);
        float d[3] = {frnd(-1, 1), frnd(-1, 1), frnd(-0.4f, 1) + upB};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1e-3f) l = 1;
        float v = sp * frnd(0.4f, 1.f);
        for (int k = 0; k < 3; k++) { q.vel[k] = d[k] / l * v; q.pos[k] += d[k] / l * size * 0.3f; }
        q.size = size * frnd(0.8f, 1.2f); q.grow = grow; q.rot = frnd(0, 6.28f); q.rotV = frnd(-1.5f, 1.5f);
        q.life = q.maxLife = life * frnd(0.75f, 1.2f);
        q.col[0] = r; q.col[1] = g; q.col[2] = b; q.alpha = a; q.grav = grav; q.drag = drag;
        q.tex = (uint8_t)tex; q.frame = (uint8_t)frame; q.add = add ? 1 : 0;
        addPart(q);
    };
    P(6, 0, true, 2.2f * s, 1.5f * s, 0.18f, 0, 0, 0, 0, fr * 1.2f, fg * 1.2f, fb * 1.2f, 1.f);                    // вспышка
    for (int i = 0; i < 9; i++) P(plasma ? 23 : 1, plasma ? 0 : rand() % 4, true, 0.9f * s, 1.6f * s, 0.75f, 5.f * s, 0.3f, -3.f, 3.f, fr, fg, fb, 1.f);   // огненные шары
    for (int i = 0; i < 18; i++) P(0, 0, true, 0.05f, -0.02f, 0.8f, 16.f * s, 0.5f, 14.f, 0.8f, 2.2f, 1.5f, 0.7f, 1.f);         // искры
    if (!plasma) {
        for (int i = 0; i < 10; i++) P(7, rand() % 36, false, 0.08f * s, 0, 1.4f, 11.f * s, 0.8f, 16.f, 0.3f, 0.3f, 0.28f, 0.26f, 1.f);   // обломки
        for (int i = 0; i < 6; i++) P(4, 0, false, 1.0f * s, 2.8f * s, 2.6f, 1.6f, 1.2f, -0.6f, 1.2f, 0.16f, 0.15f, 0.15f, 0.6f);         // дым
    }
    // копоть под взрывом
    float dn[3] = {0, 0, -1}, o[3] = {p[0], p[1], p[2] + 0.4f}, t;
    if (col.raycast(o, dn, 3.5f, t)) {
        float hp[3] = {o[0], o[1], o[2] - t};
        addDecal(hp, col.hitN, std::min(3.5f, 1.6f * s + 0.8f), 8, plasma ? 0.35f : 0.8f);
    }
}

void Game::startLevel(const std::vector<SpawnInfo>& spawns, const std::vector<PickupInfo>& items, const std::vector<PickupInfo>& drops) {
    avatar.reset(); avatarView = 0; avatarExternalItem = false;
    avatarItem.close(mix); avatarItemId.clear(); avatarInventory={}; avatarBolts.clear();
    enemies.clear(); eshots.clear(); escapes.clear();
    empBarrels.clear(); empWaves.clear(); empHits.clear();
#ifdef HR_PC
    empTest = {};
#endif
    phys.clear();
    tracers.clear(); dlights.clear(); bloodT = 0; dmgDirT = 0; recoil = 0;
    parts.clear(); decals.clear(); decalNext = 0; vibMs = vibAmp = 0;
    for (int k = 0; k < 3; k++) { projPool[k].clear(); projBusy[k].clear(); }
    projLvl = nullptr;
    stopSounds();
    projs.clear(); arcs.clear();
    kills = 0; health = maxHealth(); armor = 0; ep1 = ep1Max; ep2 = ep2Max; hurt = 0; picked = 0;
    pickups.clear();
    for (auto& it : items) { Pickup p; p.info = it; p.active = true; pickups.push_back(p); }
    for (auto& it : drops) { Pickup p; p.info = it; p.active = false; pickups.push_back(p); }
    spawnDefs = spawns; worldEv.clear();
    for (auto& s : spawns) if (s.ent < 0) addEnemy(s, s.pos, -1, false);   // остальные — когда World включит их точку
    total = (int)std::count_if(enemies.begin(), enemies.end(), [&](const Enemy& e) { return !defs[e.def].neutral; });
    LOGI("enemies: %d of %zu spawn points; pickups %zu, drop pool %zu", total, spawns.size(), items.size(), drops.size());
}

static float angDiff(float a, float b) {
    float d = fmodf(a - b + 3.14159265f, 6.2831853f);
    if (d < 0) d += 6.2831853f;
    return d - 3.14159265f;
}

// Treasure из шаблонов врагов: в каждой группе выпадает не больше одного предмета
void Game::drop(Level& lvl, const Enemy& e) {
    struct T { const char* item; float p; int group; };
    static const T gorilla[] = {{"hp_small", 0.40f, 1}, {"hp_large", 0.15f, 1}, {"energy_large", 0.4f, 2}, {"energy_1_small", 0.3f, 2}, {"energy_2_small", 0.3f, 2}};
    static const T bird[] = {{"hp_small", 0.20f, 1}, {"energy_1_small", 0.15f, 1}, {"energy_2_small", 0.15f, 1}};
    const T* t = nullptr; int n = 0;
    int dr = defs[e.def].drops;
    if (dr == 2) { t = gorilla; n = 5; } else if (dr == 1) { t = bird; n = 3; }
    for (int g = 1; g <= 2; g++) {
        float r = frand(), acc = 0;
        for (int i = 0; i < n; i++) {
            if (t[i].group != g) continue;
            acc += t[i].p;
            if (r >= acc) continue;
            for (auto& p : pickups) {
                if (p.active || p.info.name != t[i].item || p.info.inst < 0) continue;
                float m[16]; memcpy(m, p.info.m, 64);
                float a = frand() * 6.283f, d = 0.3f + frand() * 0.5f;
                m[12] = e.body.pos[0] + cosf(a) * d; m[13] = e.body.pos[1] + sinf(a) * d; m[14] = e.body.pos[2] + 0.05f;
                memcpy(p.info.m, m, 64);
                lvl.moveInstance(p.info.inst, m); lvl.setHidden(p.info.inst, false);
                p.active = true; p.ttl = 35 + frand() * 10;   // drop_*: TimeToLive 35..45
                break;
            }
            break;
        }
    }
}

void Game::updatePresses(Level& lvl,const float* feet) {
    for (auto& press:wld->presses) {
        if (!press.live) continue;
        const Ent& volume=wld->ents[press.trigger];
        if (!god && health>0 && press.contains(volume,feet)) hurtPlayer(99999.f,&volume.m[12]);
        for (auto& e:enemies) {
            if (e.gone || e.state==4 || e.hp<=0 || !press.contains(volume,e.body.pos)) continue;
            // The factory script bypasses ordinary staged armour damage.
            // Use the common death path to notify the owning spawn group.
            e.hp=0; e.empLeft=0; e.empWake=false;
            finishEnemy(lvl,e,99999.f,true);
        }
        // trigger_killer_instant_000 also checks nearby breakables once,
        // 0.15 s after its activation at 0.2 s.
        if (!press.checkedProps && wld->ents[press.path].t>=.35f) {
            press.checkedProps=true;
            float center[3],zero[3]={};
            for (int k=0;k<3;++k) center[k]=volume.m[12+k]-1.62f*volume.m[k]-1.1f*volume.m[k+4]+volume.m[k+8];
            for (size_t j=0;j<phys.size();++j) {
                const auto& o=phys[j];
                if (o.dead || o.immortal || o.burn>=0) continue;
                float d2=0;
                for (int k=0;k<3;++k) { const float d=o.pos[k]-center[k]; d2+=d*d; }
                if (d2<=2.5f*2.5f) hitPhys(lvl,int(j),99999.f,zero,0);
            }
        }
    }
}

std::string Game::avatarAmmoText(bool english) const {
    if(!avatarAmmoActive()||!avatarInventory.capacity())return {};
    if(infAmmo)return english?"UNLIMITED":"БЕЗ ЛИМИТА";
    std::string text=std::to_string(ammo())+" / "+std::to_string(avatarReserve());
    if(avatarReloading()){
        text+=english?"   RELOADING  ":"   ПЕРЕЗАРЯДКА  ";
        text+=std::to_string(int(100.f*reloadFrac()))+"%";
    }
    return text;
}

bool Game::update(const Archives& A, Level& lvl, Player& pl, const float* eye, const float* fwd, bool fire, float dt) {
    const bool heldInput=fire;
    const bool localItem=avatarExternalItem&&avatarView&&!avatarItemId.empty();
    if(avatarInventory.select(localItem?std::string_view(avatarItemId):std::string_view{})){
        fireHold=0;modeShowT=0;
        if(avatarInventory.active())LOGI("sandbox item: %s clip=%d reserve=%d",avatarItemId.c_str(),ammo(),avatarReserve());
    }
    if (localItem)
        avatarItem.tick(A,avatarItemId,mix,dt,fwd,std::hypot(pl.vel[0],pl.vel[1]));
    else if (avatarItem.active()) avatarItem.deselect(mix);
    if (!escapes.empty() && dt > 0.f) updateEscapes(dt);
    if (!stations.empty()) updateStations(eye,dt);
    for (int k = 0; k < 3; k++) flashlightPos[k] = eye[k] + fwd[k] * 0.38f;
    memcpy(lastPl, pl.pos, 12);
    const Collision& col = lvl.col;
    if (wld && !worldEv.empty()) {   // события предметов и смерти врагов — в объекты уровня (могут появиться новые враги)
        auto ev = std::move(worldEv); worldEv.clear();
        for (auto& e : ev) { if (e.second == "\x01") wld->childDied(e.first); else wld->fire(e.first, e.second); }
    }
    if (wld && !wld->presses.empty() && dt>0) updatePresses(lvl,pl.pos);
    {   // жёсткое приземление: база камеры и ход анимации (DisableFire)
        memcpy(landEye, eye, 12);
        float l = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1]);
        if (l > 1e-3f) { landF[0] = fwd[0] / l; landF[1] = fwd[1] / l; }
        if (landT >= 0) {
            landT += dt;
            if (landT >= (landClip ? std::max(0.5f, clipLen(landClip)) : 0.9f)) landT = -1;
            else fire = false;
        }
    }
    painT -= dt; noAmmoT -= dt;
    hurt = std::max(0.f, hurt - dt * 1.5f);
    muzzle = std::max(0.f, muzzle - dt * 12.f);
    shake = std::max(0.f, shake - dt * 4.f);
    recoil = std::max(0.f, recoil - dt * (3.f + recoil * 6.f));
    fxClock += dt;
    for (auto& q : parts) {
        q.life -= dt;
        if (q.life <= 0 || q.bounces == 3) continue;
        // Интегрирование в середине шага, линейное сопротивление с затуханием.
        float dr = 1.f / (1.f + 0.5f * q.drag * dt), move[3];
        for (int k = 0; k < 3; k++) {
            float v = (q.vel[k] - (k == 2 ? q.grav * dt * 0.5f : 0.f)) * dr;
            move[k] = v * dt;
            q.vel[k] = 2.f * v - q.vel[k];
        }
        q.rot += q.rotV * dt;
        const bool spark = q.tex == 0;
        if (q.tex == 7 || q.tex == 5 || (spark && fxHigh)) {
            // Проверяем весь путь за кадр, чтобы быстрый осколок не прошёл сквозь стену.
            float l = sqrtf(move[0]*move[0] + move[1]*move[1] + move[2]*move[2]);
            if (l > 1e-5f) {
                float dir[3] = {move[0]/l, move[1]/l, move[2]/l}, t;
                if (col.rayStatic(q.pos, dir, l, t)) {
                    const float* n = col.hitN;
                    float vn = std::min(0.f, q.vel[0]*n[0] + q.vel[1]*n[1] + q.vel[2]*n[2]);
                    for (int k = 0; k < 3; ++k) {
                        q.pos[k] += dir[k] * t + n[k] * std::min(0.035f, q.size * 0.35f);
                        q.vel[k] = (q.vel[k] - vn*n[k]) * 0.66f - vn*n[k] * (spark ? 0.48f : 0.34f);
                    }
                    q.rotV *= -0.5f;
                    ++q.bounces;
                    if (spark) q.life = std::min(q.life, 0.1f);
                    if (q.bounces >= 3 || (vn > -0.75f && n[2] > 0.65f)) {
                        if (n[2] < 0.65f || spark) q.life = 0;
                        q.bounces = 3;
                    }
                    continue;
                }
            }
        }
        for (int k = 0; k < 3; ++k) q.pos[k] += move[k];
    }
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Particle& q) { return q.life <= 0; }), parts.end());
    for (auto& t : tracers) t.life -= dt;
    tracers.erase(std::remove_if(tracers.begin(), tracers.end(), [](const Tracer& t) { return t.life <= 0; }), tracers.end());
    for (auto& l : dlights) l.life -= dt;
    dlights.erase(std::remove_if(dlights.begin(), dlights.end(), [](const DynLight& l) { return l.life <= 0; }), dlights.end());
    bloodT = std::max(0.f, bloodT - dt); dmgDirT = std::max(0.f, dmgDirT - dt);
    for (size_t i = 0; i < mfx.size();) { mfx[i].life -= dt; if (mfx[i].life <= 0) mfx.erase(mfx.begin() + i); else i++; }
    hitMark = std::max(0.f, hitMark - dt);
    gunT += dt;

    // ---- стрельба ----
    if (god) { health = maxHealth(); armor = maxArmor(); }
    if (infAmmo) { ep1 = ep1Max; ep2 = ep2Max; }
    memcpy(lastEye, eye, 12);
    fireCd -= dt; lastShot += dt;
    if (lastShot > 0.3f) heat = std::max(0.f, heat - dt * 0.3f);
    modeShowT = std::max(0.f, modeShowT - dt);
    if (switchT > 0) {
        switchT -= dt;
        if (switchT <= 0) { switchT = 0; if (switchClip) { switchClip = nullptr; applyMode(); gunT = 0; } }
    }
    const bool local=avatarAmmoActive();
    if (katana&&!local) { updateKatana(lvl, pl, eye, fwd, fire, dt); fire = false; }
    using ItemEvent=hr::AvatarInventory::Event;
    if(local&&infAmmo&&avatarReloading())avatarItem.cancelReload(mix);
    const auto itemEvent=avatarInventory.tick(dt,heldInput,landT<0&&switchT<=0&&!(vr&&gunAway),
                                              infAmmo,local?avatarItem.reloadLength():0.f);
    if(local){
        modeShowT=0;
        fire=itemEvent==ItemEvent::Fire;
        if(itemEvent==ItemEvent::Reload){
            avatarItem.reload(mix,avatarInventory.duration());
            LOGI("sandbox reload: %s clip=%d reserve=%d seconds=%.3f",avatarItemId.c_str(),ammo(),avatarReserve(),avatarInventory.duration());
        }
    }
    fireHold = fire && switchT <= 0 ? fireHold + dt : 0;
    WeaponMode& wm = mode();
    float& am = ammoRef();
    bool canFire = local || (switchT <= 0 && am >= wm.cost - 1e-3f);
    bool shooting = fire && canFire;
    if (mix) {
        // очередь: петля minigun1, по отпусканию — хвост и automatic_after_fire
        bool loopOn = shooting && wm.kind == 0 && !local;
        if (loopOn && !fireVoice && wm.shot.ok()) fireVoice = mix->play(wm.shot.pick(), 0.55f, 0, true);
        if (!loopOn && fireVoice) {
            mix->stopVoice(fireVoice); fireVoice = 0;
            if (snd.fireTail.ok()) mix->play(snd.fireTail.pick(), 0.5f);
            if (snd.afterFire.ok()) mix->play(snd.afterFire.pick(), 0.4f);
        }
        bool elecOn = shooting && wm.kind == 6 && !local;
        if (elecOn && !elecVoice && snd.elecLoop.ok()) elecVoice = mix->play(snd.elecLoop.pick(), 0.6f, 0, true);
        if (!elecOn && elecVoice) { mix->stopVoice(elecVoice); elecVoice = 0; if (snd.elecStop.ok()) mix->play(snd.elecStop.pick(), 0.5f); }
        if (((fire && switchT <= 0 && !canFire)||itemEvent==ItemEvent::Empty) && noAmmoT <= 0 && snd.noAmmo.ok()) { mix->play(snd.noAmmo.pick(), 0.6f); noAmmoT = 0.6f; }
    }
    if (shooting && (local||fireCd <= 0) && !(vr && gunAway)) {
        if(!local)fireCd = wm.reload;
        fireMode(lvl, vr ? vrAimO : eye, vr ? vrAimD : fwd);
        shotCount++;
    }
    if(!avatarBolts.empty())advanceAvatarBolts(lvl,dt);
    updateProjectiles(lvl, eye, dt);
    updateGunAnim(dt);
    updateRain(lvl, eye, dt);
    {   // сканер M.E.U.: в режиме x-ray — враг ближе всего к прицелу (конус 8°, до 80 м, сквозь стены); прежняя цель держится до 12°
        bool xr = curGun == 1 && modes[curGun][curMode[curGun]].kind == 9;
        int best = -1; float bc = cosf(8.f / 57.2958f);
        {   static float pt = 0; static bool dbg = false; char pv[8] = {0};   // отладка: setprop debug.hr.scan 1 — любой ближайший враг
            if ((pt += dt) > 1.f) { pt = 0; dbg = __system_property_get("debug.hr.scan", pv) > 0 && pv[0] == '1'; }
            if (dbg) bc = -2.f; }
        if (xr) for (size_t i = 0; i < enemies.size(); i++) {
            const Enemy& e = enemies[i];
            if (e.state == 4 || e.gone) continue;
            float v[3] = {e.body.pos[0] - eye[0], e.body.pos[1] - eye[1], e.body.pos[2] + defs[e.def].height * 0.5f - eye[2]};
            float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l < 1e-3f || l > 80.f) continue;
            float c = (v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l;
            if ((int)i == scanIdx) c += cosf(8.f / 57.2958f) - cosf(12.f / 57.2958f);
            if (c > bc) { bc = c; best = (int)i; }
        }
        if (best != scanIdx) { scanIdx = best; scan.t = 0; }
        scan.on = best >= 0;
        if (scan.on) {
            const Enemy& e = enemies[best]; const EnemyDef& df = defs[e.def];
            scan.t += dt;
            std::string n = df.name;
            // EnemyType из скриптов существ (имена в атласе xray: xray_name_<тип>)
            scan.type = n == "bird_saw" ? "bird_saw" : n == "bird_bomb" ? "bird_bomb" : n == "bird_stacker" ? "bird_saw_2"
                      : n == "gorilla" || n == "gorilla_ranged" ? "gorilla_melee" : n == "gorilla_grenadier" ? "gorilla_grenadier" : n == "gorilla_slim" ? "gorilla_slim"
                      : n == "cyborg_light" ? "cyborg_light" : n == "cyborg_shotgun" ? "cyborg_shotgun" : n == "cyborg_heavy" ? "cyborg_heavy" : n == "cyborg_melee" ? "cyborg_melee"
                      : n.rfind("levi", 0) == 0 ? "specter" : "unidentified";
            scan.hp = (int)(std::max(0.f, e.hp) / std::max(1.f, df.hp) * 100.f + 0.5f);
            bool gor = n.rfind("gorilla", 0) == 0;
            scan.shield = gor ? 15 : n == "cyborg_heavy" ? 10 : 0;
            float dx = e.body.pos[0] - eye[0], dy = e.body.pos[1] - eye[1], dz = e.body.pos[2] - eye[2];
            scan.dist = (int)(sqrtf(dx * dx + dy * dy + dz * dz) + 0.5f);
            scan.danger = gor ? 3 : n.rfind("cyborg", 0) == 0 || n.rfind("levi", 0) == 0 ? 2 : 1;
        }
    }
    syncProjMeshes(dt);
    updatePhysics(lvl, pl, dt);
    updateElectric(lvl, dt);
    if (!empHits.empty() || !empWaves.empty()) updateEmp(lvl, dt);
    {   // отладка: setprop debug.hr.pick 1 — что под прицелом (модель, матрица)
        static float pt = 0; char pv[PROP_VALUE_MAX] = {0};
        if ((pt += dt) > 1.5f && __system_property_get("debug.hr.pick", pv) > 0 && pv[0] == '1') {
            pt = 0; std::string nm; int i = lvl.debugPick(eye, fwd, 60, nm);
            static int lt = 0;
            if (++lt % 3 == 0) for (size_t k = 0; k < lvl.lightCount(); k++) {
                const LevelLight& L = lvl.lightAt(k);
                float d = sqrtf((L.pos[0]-eye[0])*(L.pos[0]-eye[0]) + (L.pos[1]-eye[1])*(L.pos[1]-eye[1]) + (L.pos[2]-eye[2])*(L.pos[2]-eye[2]));
                if (d < L.attE + 1) LOGI("pick: свет %zu тип %d %.1f м col(%.2f %.2f %.2f) att %.1f-%.1f tube %.1f pos(%.1f %.1f %.1f) dir(%.2f %.2f %.2f)", k, L.type, d, L.col[0], L.col[1], L.col[2], L.attS, L.attE, L.tube, L.pos[0], L.pos[1], L.pos[2], L.dir[0], L.dir[1], L.dir[2]);
            }
            if (i >= 0) { const float* m = lvl.instM(i);
                LOGI("pick %d %s dyn=%d X(%.2f %.2f %.2f) Y(%.2f %.2f %.2f) Z(%.2f %.2f %.2f) P(%.1f %.1f %.1f)", i, nm.c_str(), (int)lvl.instDyn(i),
                     m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]);
                for (size_t k = 0; k < phys.size(); k++) if (phys[k].inst == i) LOGI("pick: phys %zu pinned=%d moved=%d ent=%d", k, (int)phys[k].pinned, (int)phys[k].moved, phys[k].ent);
            } else { float t = 60; bool h = lvl.col.raycast(eye, fwd, 60, t); LOGI("pick: нет экземпляра, стена %d %.1f м, eye %.1f %.1f %.1f", (int)h, t, eye[0], eye[1], eye[2]); }
        }
    }
    {   // отладка: HR_WALLTEST=1 — взорвать все разрушаемые стены уровня и проверить лучами, что на их месте осталось
        static int wt = -1; static float wT = 0; static std::vector<std::pair<int, std::array<float, 3>>> ws;
        if (wt < 0) wt = getenv("HR_WALLTEST") ? 0 : 99;
        if (wt < 99) {
            wT += dt;
            if (wt == 0 && wT > 3.f) {
                for (size_t i = 0; i < phys.size(); i++) {
                    PhysObj& o = phys[i];
                    if (o.dead || o.ent < 0 || !wld || o.ent >= (int)wld->ents.size()) continue;
                    std::string n = wld->ents[o.ent].name + " " + wld->ents[o.ent].ext; for (auto& ch : n) ch = (char)tolower((unsigned char)ch);
                    if (n.find("wall") == std::string::npos) continue;
                    ws.push_back({(int)i, {o.pos[0], o.pos[1], o.pos[2]}});
                    LOGI("walltest: ломаю %s у %.1f %.1f %.1f pinned %d box %d immortal %d", n.c_str(), o.pos[0], o.pos[1], o.pos[2], (int)o.pinned, o.box, (int)o.immortal);
                    o.immortal = false; explodePhys(lvl, (int)i);
                }
                wt = 1; wT = 0;
            } else if (wt == 1 && wT > 1.f) {
                int bad = 0;
                for (auto& w : ws) {
                    const float* c = w.second.data();
                    for (int k = 0; k < 4; k++) {
                        float d[3] = {k == 0 ? 1.f : k == 1 ? -1.f : 0.f, k == 2 ? 1.f : k == 3 ? -1.f : 0.f, 0};
                        float o3[3] = {c[0] - d[0] * 1.5f, c[1] - d[1] * 1.5f, c[2]}, t;
                        if (!lvl.col.raycast(o3, d, 3.f, t) || t < 0.8f || t > 2.2f) continue;
                        std::string what = lvl.col.lastBox >= 0 ? std::string(lvl.col.boxShaped(lvl.col.lastBox) ? "коробка-форма " : "коробка-ГАБАРИТ ") + std::to_string(lvl.col.lastBox)
                                                                : lvl.hitInfo(lvl.col.lastOwner, lvl.col.lastTag);
                        if (lvl.col.lastBox >= 0) { int pe = physEntByBox(lvl.col.lastBox); if (pe >= 0 && pe < (int)wld->ents.size()) what += " физ. " + wld->ents[pe].name; else if (wld) for (auto& E : wld->ents) if (E.box == lvl.col.lastBox) { what += " ent " + E.name + " (" + E.ext + ") kind " + std::to_string(E.kind); break; } }
                        LOGI("walltest: на месте %s (%.1f %.1f %.1f) dir %d стена %.2f м: %s", wld->ents[phys[w.first].ent].name.c_str(), c[0], c[1], c[2], k, t, what.c_str());
                        bad++; break;
                    }
                }
                LOGI("walltest: стен %zu, на месте осталось препятствие у %d", ws.size(), bad);
                wt = 99;
            }
        }
    }
    {   // отладка: HR_GORETEST=1 — три зомби перед игроком, по одному разрубаются каждые 2 с (кровь и отрыв частей)
        static int gt = -1; static float gT = 0; static std::vector<int> gz;
        if (gt < 0) gt = getenv("HR_GORETEST") ? 0 : 99;
        if (gt < 99) {
            gT += dt;
            if (gt == 0 && gT > 1.f) {
                float f2[3] = {fwd[0], fwd[1], 0}; float l = sqrtf(f2[0] * f2[0] + f2[1] * f2[1]); if (l < 1e-3f) { f2[0] = 1; l = 1; }
                for (int k = 0; k < 3; k++) {
                    SpawnInfo si; si.chain = "zombie"; si.yaw = atan2f(-f2[1], -f2[0]);
                    float side = (k - 1) * 1.3f;
                    float p[3] = {eye[0] + f2[0] / l * 2.6f - f2[1] / l * side, eye[1] + f2[1] / l * 2.6f + f2[0] / l * side, eye[2] - 1.6f};
                    memcpy(si.pos, p, 12);
                    int id = addEnemy(si, p, -1, false) ? (int)enemies.size() - 1 : -1; gz.push_back(id);
                    LOGI("goretest: зомби %d -> %d", k, id);
                }
                gt = 1; gT = 0;
            } else if (gt >= 1 && gt <= 3 && gT > 2.f) {
                int id = gz.size() >= (size_t)gt ? gz[gt - 1] : -1;
                if (id >= 0 && id < (int)enemies.size()) {
                    Enemy& e = enemies[id];
                    float hp3[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 1.2f};
                    cutHit = true; cutDir[0] = fwd[1]; cutDir[1] = -fwd[0]; cutDir[2] = 0.3f;
                    if (gt == 3) cutHit = false;   // третий — сильным ударом (разрыв)
                    damageEnemy(lvl, id, gt == 3 ? 100.f : 1000.f, hp3, true);
                    cutHit = false;
                    LOGI("goretest: удар %d по %d, gib %d", gt, id, (int)e.gib);
                }
                gt++; gT = 0;
            } else if (gt == 4 && gT > 2.f) {
                for (int id : gz) {
                    if (id < 0 || id >= (int)enemies.size() || !enemies[id].rag) continue;
                    const Ragdoll& r = *enemies[id].rag; int np = 0;
                    for (int i = 0; i < r.nb; i++) np += r.sub[i] && r.piece[i] == i;
                    LOGI("goretest: труп %d c=(%.2f %.2f %.2f) кусков %d splitVao %u eye=(%.2f %.2f %.2f)", id, r.c[0], r.c[1], r.c[2], np,
                         enemies[id].splitVao, eye[0], eye[1], eye[2]);
                }
                gt++;
            }
        }
    }
    {   // отладка: setprop debug.hr.levi 1 — пара летунов рядом с игроком (на уровнях без DLC1), 2 — и сбить их через 8 с
        static bool done = false; char pv[PROP_VALUE_MAX] = {0};
        static float killT = -1;
        if (killT >= 0 && (killT += dt) > 8.f) {
            killT = -1;
            for (size_t i = 0; i < enemies.size(); i++) if (defs[enemies[i].def].fly && enemies[i].state != 4) { LOGI("debug: убиваю %s", defs[enemies[i].def].name); damageEnemy(lvl, (int)i, 1000.f, nullptr, true); }
        }
        if (!done && __system_property_get("debug.hr.levi", pv) > 0 && (pv[0] == '1' || pv[0] == '2')) {
            if (pv[0] == '2') killT = 0;
            done = true;
            for (int k = 0; k < 2; k++) {
                SpawnInfo si; si.chain = k ? "levi_fighter" : "levi_gunner"; si.yaw = 0;
                float best = 0, bd[3] = {1, 0, 0};
                for (int q = 0; q < 16; q++) {
                    float an = q * 0.3927f, d[3] = {cosf(an), sinf(an), 0}, t = 30;
                    if (!lvl.col.raycast(eye, d, 30, t)) t = 30;
                    if (t > best && (q & 1) == k) { best = t; memcpy(bd, d, 12); }
                }
                float L = std::min(14.f, best - 2.f);
                float p[3] = {eye[0] + bd[0] * L, eye[1] + bd[1] * L, eye[2] - 0.5f};
                memcpy(si.pos, p, 12);
                LOGI("debug: levi %d -> %d", k, (int)addEnemy(si, p, -1, true));
            }
        }
    }
    {   // бой: проснувшиеся живые враги в 45 м от игрока
        bool fight = hurt > 0.1f || std::any_of(eshots.begin(), eshots.end(), [&](const EnemyShot& shot) {
            const float dx = shot.pos[0] - eye[0], dy = shot.pos[1] - eye[1], dz = shot.pos[2] - eye[2];
            return dx * dx + dy * dy + dz * dz < 24.f * 24.f;
        });
        for (auto& e : enemies) {
            if (fight) break;
            if (e.state == 0 || e.state == 4 || e.gone || e.hp <= 0.f || defs[e.def].neutral) continue;
            float dx = e.body.pos[0] - eye[0], dy = e.body.pos[1] - eye[1], dz = e.body.pos[2] - eye[2];
            if (dx * dx + dy * dy + dz * dz < 45.f * 45.f) { fight = true; break; }
        }
        cmusic.update(dt, fight);
    }

    // ---- враги ----
    bool died = false;
    navBudget = 3;   // поисков пути за кадр
    bool justFired = lastShot <= dt * 1.01f;
    for (auto& e : enemies) {
        const EnemyDef& df = defs[e.def];
        const bool frozen = e.empLeft > 0.f && frozenByEmp(e, dt);
        if (!frozen) {
            e.st += dt; e.animT += dt;
            e.dodgeCd -= dt; e.specCd -= dt; e.tauntCd -= dt; e.hurtT += dt;
        }
        e.flash = std::max(0.f, e.flash - dt * 6);
        float dx = pl.pos[0] - e.body.pos[0], dy = pl.pos[1] - e.body.pos[1], dz = pl.pos[2] - e.body.pos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        float hd = sqrtf(dx * dx + dy * dy);
        float zero[2] = {0, 0};
#include "building_robot.inc"
        if (df.fly) { if (!frozen) updateFlyer(lvl, e, df, eye, dt); continue; }
        if (df.sfx == 1 && e.state != 4 && e.gorilla.stage != GorillaDamage::None && dt > 0.f)
            stepGorilla(lvl, e, dt);
        // Separate batches for the plate, arm and final fragments. Each keeps
        // its own pose, even when the actor changes animation or dies.
        for (auto* batch = e.deb.get(); batch; batch = batch->previous.get()) {
            if (batch->t < 25.f && dt > 0.f) {
                Enemy::Debris& D = *batch;
                D.t += dt;
                for (size_t i = 0; i < D.rest.size(); i++) {
                    if (D.rest[i]) continue;
                    float* p = &D.pos[3 * i]; float* v = &D.vel[3 * i]; float* w = &D.w[3 * i];
                    v[2] -= 14.f * dt;
                    for (int q = 0; q < 3; q++) p[q] += v[q] * dt;
                    float c[3] = {p[0], p[1], p[2]}, n[3];
                    if (col.pushSphere(c, D.radius, n)) {
                        float vn = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
                        if (vn < 0) for (int q = 0; q < 3; q++) v[q] -= 1.4f * vn * n[q];
                        memcpy(p, c, 12);
                    }
                    float gz, gn;
                    if (v[2] <= 0 && col.groundBelow(p[0], p[1], p[2] + 0.3f, p[2] - 0.5f, gz, gn) && p[2] <= gz + D.radius * .5f) {
                        p[2] = gz + D.radius * .5f;
                        if (v[2] < -2.5f) { v[2] = -v[2] * 0.3f; for (int q = 0; q < 3; q++) w[q] *= 0.6f; if (frand() < 0.15f) at(snd.impactWall, p, 0.2f, 20); }
                        else v[2] = 0;
                        v[0] *= 0.85f; v[1] *= 0.85f;
                        if (fabsf(v[0]) + fabsf(v[1]) + fabsf(v[2]) < 0.3f) D.rest[i] = 1;
                    }
                    rotAxis(w, dt, &D.R[9 * i]);
#ifdef HR_PC
                    if (e.gorillaPreview && D.rest.size() == 1 && D.t >= .21f && D.t - dt < .21f)
                        LOGI("gorilla preview: %zu meshes, offset after %.2fs = (%.2f %.2f %.2f)", D.idx.size(), D.t, p[0]-D.c0[0], p[1]-D.c0[1], p[2]-D.c0[2]);
#endif
                }
            }
        }
        if (frozen) continue; // detached pieces keep falling while the robot is disabled
#ifdef HR_PC
        if (e.gorillaPreview && e.state != 4) continue;
#endif
        if (e.hp <= 0.f && df.sfx == 1 && e.state != 4) continue;
        if (e.state == 4) {
            if (e.rag) {
                e.rag->update(col, dt, models[e.model]->sk);
                e.body.pos[0] = e.rag->c[0]; e.body.pos[1] = e.rag->c[1]; e.body.pos[2] = e.rag->c[2] - 0.5f;
            } else if (e.st < 2.f) e.body.update(col, dt, zero, false, false);
            if (df.suicide && !e.boomed && e.boomAt >= 0 && e.st >= e.boomAt) bombBoom(lvl, e);
            continue;
        }
        if (e.state == 7) {
            // Настоящее падение на физическом рэгдолле; после короткой паузы враг встаёт.
            if (e.rag) {
                e.rag->update(col, dt, models[e.model]->sk);
                e.body.pos[0] = e.rag->c[0]; e.body.pos[1] = e.rag->c[1]; e.body.pos[2] = e.rag->c[2] - 0.5f;
            } else e.body.update(col, dt, zero, false, false);
            if (e.st >= 1.2f) {
                e.rag.reset(); e.body.vel[0] = e.body.vel[1] = e.body.vel[2] = 0;
                e.state = 1; e.st = 0; setAnim(e, df.run, true);
            }
            continue;
        }
        if (df.neutral) {
            updateConcreteMixer(e, col, pl.pos, dist, dt);
            continue;
        }
        // видимость: луч от глаз врага до глаз игрока, раз в 0.25 с
        e.seeT -= dt;
        if (e.seeT <= 0 && dist < 45.f) {
            e.seeT = 0.25f + frand() * 0.1f;
            float o[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + df.height * 0.8f};
            float v[3] = {eye[0] - o[0], eye[1] - o[1], eye[2] - o[2]};
            float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (float& x : v) x /= l;
            float t;
            e.sees = !col.raycast(o, v, l, t);
        }
        if (e.plan && e.planI >= 0 && planStep(e, df, col, pl.pos, dist, justFired, dt)) continue;
        if (e.state == 0) {
            if ((e.sees && dist < 35.f) || dist < 6.f) {
                e.state = 1; e.st = 0; setAnim(e, df.run, true);
                at(df.suicide ? snd.bombCount : voice(df.sfx, 0), e.body.pos, 0.8f);
            }
            if (!e.body.onGround && e.st < 3.f) e.body.update(col, dt, zero, false, false);
            continue;
        }
        float want = atan2f(dy, dx);
        const int fam = enemyFam(e.def);
        float steer[2] = {hd > 0.01f ? dx / hd : 0, hd > 0.01f ? dy / hd : 0};
        bool aimHold = df.shot && e.sees && dist < df.fireDist * 0.45f && dist > df.range * 1.3f;
        if (e.state == 1) {
            // реакция на выстрел игрока в свою сторону или на попадание — уворот
            if (e.dodgeCd <= 0 && !df.suicide && fam <= 2 && dist < 28.f && dist > 2.5f) {
                float ex = e.body.pos[0] - eye[0], ey = e.body.pos[1] - eye[1], ez = e.body.pos[2] + df.height * 0.5f - eye[2];
                float el = sqrtf(ex * ex + ey * ey + ez * ez);
                float cosA = el > 0.1f ? (ex * fwd[0] + ey * fwd[1] + ez * fwd[2]) / el : 0;
                bool aimed = justFired && cosA > 0.975f;
                float ch = fam == 2 ? 0.5f : fam == 0 ? 0.4f : 0.22f;
                if ((aimed && frand() < ch) || (e.hurtT < dt * 1.5f && frand() < ch * 0.6f)) {
                    if (tryDodge(e, col)) { at(voice(df.sfx, 1), e.body.pos, 0.5f); continue; }
                    e.dodgeCd = 0.6f;
                }
            }
            if (!aimHold) {
                enemySteer(e, df, col, pl.pos, dt, steer);
                if (!(e.direct && hd < 4.f)) want = atan2f(steer[1], steer[0]);
            }
        }
        float tr = (e.state == 6 ? 6.f * e.turnK : 6.f) * dt;
        if (e.state == 6 && e.spec == 4) tr = 1.3f * dt;   // таран почти не поворачивает
        float turn = std::max(-tr, std::min(tr, angDiff(want, e.yaw)));
        e.yaw += turn;
        if (e.state == 1 && e.sees && !df.suicide) {   // спецатаки и насмешки, как в шаблонах оригинала
            bool clear = e.direct && fabsf(dz) < 1.5f;
            if (e.specCd <= 0 && clear) {
                bool ok = false;
                if (fam == 2 && e.def == 10 && hd > 4.f && hd < 9.f) {   // киборг-рукопашник: прыжок с ударом
                    static const char* J[3] = {"jumpattack1", "jumpattack2", "jumpattack3"};
                    ok = startSpecial(e, 2, J[rand() % 3], 0.5f, true);
                    if (ok) { float sp = (hd - 1.2f) / std::max(0.3f, clipLen(e.clip) * 0.6f); e.procV[0] = std::min(sp, 11.f); }
                } else if (fam == 0 && e.def != 1 && hd > 5.f && hd < 10.f && frand() < 0.5f) {   // птица: большой прыжок
                    ok = startSpecial(e, 2, frand() < 0.5f ? "big_jump_01" : "big_jump_02", 0.6f, true);
                    if (ok) { float sp = (hd - 1.f) / std::max(0.3f, clipLen(e.clip) * 0.7f); e.procV[0] = std::min(sp, 12.f); }
                } else if (fam == 1 && (e.def == 2 || e.def == 6) && hd > 8.f && hd < 22.f) {   // горилла: таран
                    ok = startSpecial(e, 3, "charge_start_03", 1.f, true);
                    if (ok) at(voice(1, 0), e.body.pos, 1.f, 60);
                }
                e.specCd = ok ? (fam == 1 ? 7.f + frand() * 4.f : 4.f + frand() * 3.f) : 1.f;
                if (ok) continue;
            }
            if (e.tauntCd <= 0 && hd > 12.f && frand() < 0.25f * dt && fam <= 2) {
                static const char* T[3][3] = {{"taunt_01", "taunt_02", "taunt_03"}, {"taunt_01", "taunt_02_l", "taunt_02_r"}, {"taunt_01", "taunt_02", "taunt_01"}};
                e.tauntCd = 12.f + frand() * 8.f;
                if (startSpecial(e, 7, T[fam][rand() % 3], 1.f, false)) { at(voice(df.sfx, 0), e.body.pos, 0.7f); continue; }
            }
            if (fam == 2 && e.def == 10 && e.strafeT <= 0 && hd > 5.f && hd < 16.f && e.dodgeCd <= 0 && frand() < 0.6f * dt) {
                if (tryDodge(e, col)) { e.strafeT = 2.f; continue; }   // рывки в сторону на подходе
            }
        }
        if (e.state == 1 && df.shot) {   // стрелки: залп, когда видят игрока; вблизи держат дистанцию и целятся
            e.shotT -= dt;
            if (e.sees && dist < df.fireDist && e.shotT <= 0 && dist > df.range * 1.3f) {
                e.state = 5; e.st = 0; e.burstLeft = df.burst; e.nextShot = 0.3f;
                setAnim(e, df.fire, df.burst > 1);
                e.body.update(col, dt, zero, false, false);
                continue;
            }
            if (aimHold) {
                if (fam == 2) {   // киборги: бег боком с оружием на игрока (left/right_run_aim_forward)
                    e.strafeT -= dt;
                    float c = cosf(e.yaw), s = sinf(e.yaw);
                    float lv[2] = {-s * e.strafeSide, c * e.strafeSide};
                    float o[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.7f}, v3[3] = {lv[0], lv[1], 0}, t;
                    if (e.strafeT <= 0 || col.raycast(o, v3, 1.3f, t)) { e.strafeSide = -e.strafeSide; e.strafeT = 1.2f + frand() * 1.4f; lv[0] = -lv[0]; lv[1] = -lv[1]; }
                    const char* a = e.strafeSide > 0 ? "left_run_aim_forward" : "right_run_aim_forward";
                    if (e.anim != a) setAnim(e, a, true);
                    float sm = e.body.speedMul; e.body.speedMul = sm * 0.6f;
                    e.body.update(col, dt, lv, false, false);
                    e.body.speedMul = sm;
                    continue;
                }
                const char* a = df.aim ? df.aim : df.idle;
                if (e.anim != a) setAnim(e, a, true);
                e.body.update(col, dt, zero, false, false);
                continue;
            }
            if (e.anim != df.run) setAnim(e, df.run, true);
        }
        if (e.state == 1) {
            if (dist < df.range && fabsf(dz) < 2.5f) {
                if (df.suicide) {   // взрыв
                    e.state = 4; e.st = 0; e.hp = 0; kills++;
                    if (e.spawnEnt >= 0) worldEv.push_back({e.spawnEnt, "\x01"});
                    e.hitDir[0] = e.hitDir[1] = 0; e.hitDir[2] = 1; e.hitK = 0;
                    startRagdoll(e);
                    e.boomAt = 0;   // HasSuicided: сразу
                    bombBoom(lvl, e);
                    continue;
                }
                if (fam == 1 && (e.def == 2 || e.def == 6) && e.specCd <= 0 && frand() < 0.35f && startSpecial(e, 6, "stomp_big", 0.3f, false)) {
                    e.specCd = 6.f + frand() * 3.f; at(voice(df.sfx, 1), e.body.pos, 1.f);
                    continue;
                }
                const char* atk = df.attack;
                if (fam == 0 && !df.suicide) { static const char* A[4] = {"saw_attack_01", "saw_attack_02", "saw_attack_03", "saw_attack_04"}; atk = A[rand() % 4]; }
                else if (fam == 1 && e.def != 5) { static const char* A[6] = {"attack_melee_leftfoot_01", "attack_melee_leftfoot_02", "attack_melee_leftfoot_03", "attack_melee_rightfoot_01", "attack_melee_rightfoot_02", "attack_melee_rightfoot_03"}; atk = A[rand() % 6]; }
                else if (fam == 2 && e.def == 10) { static const char* A[6] = {"attack_hook_01", "attack_hook_02", "attack_hook_03", "attack_from_the_top", "attack_by_leg_l", "attack_by_leg_r"}; atk = A[rand() % 6]; }
                else if (fam == 2) { static const char* A[4] = {"attack_kick_l", "attack_kick_r", "attack_by_leg_l", "attack_by_leg_r"}; atk = A[rand() % 4]; }
                e.state = 2; e.st = 0; e.attackDone = false; setAnim(e, atk, false);
                if (!e.clip || e.anim != atk) setAnim(e, df.attack, false);
                e.lockYaw = e.yaw;
                at(voice(df.sfx, 1), e.body.pos, 0.9f);
                e.body.update(col, dt, zero, false, false);
                continue;
            }
            float wish[2] = {steer[0], steer[1]};
            // бежит в сторону, куда уже повернулся
            float c = cosf(e.yaw), s = sinf(e.yaw);
            float k = std::max(0.f, wish[0] * c + wish[1] * s);
            float w2[2] = {c * k, s * k};
            e.body.update(col, dt, w2, false, false);
            if ((df.sfx >= 1 && df.sfx <= 3) && (e.stepT -= dt) <= 0) { e.stepT = df.sfx == 1 ? 0.42f : df.sfx == 3 ? 0.55f : 0.34f; at(voice(df.sfx, 4), e.body.pos, df.sfx == 1 ? 0.6f : 0.35f, 30); }
        } else if (e.state == 2) {
            e.lockYaw = e.yaw;
            if (fam <= 2 && hd > df.radius + 0.9f) rootMotion(e, col, dt); else e.body.update(col, dt, zero, false, false);
            e.rmZ = 0;
            float len = clipLen(e.clip);
            if (!e.attackDone && e.st >= len * df.hitTime) {
                e.attackDone = true;
                if (dist < df.range * 1.4f) hurtPlayer(df.damage, e.body.pos);
            }
            if (e.st >= len) { e.state = 1; e.st = 0; setAnim(e, df.run, true); }
        } else if (e.state == 5) {   // залп
            e.body.update(col, dt, zero, false, false);
            e.nextShot -= dt;
            if (e.burstLeft > 0 && e.nextShot <= 0) {
                float tg[3] = {eye[0], eye[1], eye[2] - 0.3f};
                enemyFire(e, df, tg, col);
                e.burstLeft--; e.nextShot = df.shot == 5 ? 0.2f : 0.14f;
            }
            float len = df.burst > 1 ? 0.35f + df.burst * 0.16f : std::max(0.7f, std::min(1.6f, clipLen(e.clip)));
            if (e.burstLeft <= 0 && e.st >= len) {
                e.state = 1; e.st = 0; e.shotT = df.fireCd * (0.75f + frand() * 0.5f);
                setAnim(e, df.run, true);
            }
        } else if (e.state == 3) {
            e.body.update(col, dt, zero, false, false);
            if (e.st >= std::min(0.6f, clipLen(e.clip))) { e.state = 1; e.st = 0; setAnim(e, df.run, true); }
        } else if (e.state == 6) {   // манёвр
            float len = clipLen(e.clip);
            if (e.spec == 4) {   // таран: бег по прямой, лёгкий доворот
                e.lockYaw = e.yaw;
                float c = cosf(e.yaw), s = sinf(e.yaw), w[2] = {c * 2.4f, s * 2.4f};
                float px = e.body.pos[0], py = e.body.pos[1];
                e.body.update(col, dt, w, false, false);
                float mv = sqrtf((e.body.pos[0] - px) * (e.body.pos[0] - px) + (e.body.pos[1] - py) * (e.body.pos[1] - py));
                if (!e.specHit && hd < df.radius + 1.4f && fabsf(dz) < 2.f) {
                    e.specHit = true; hurtPlayer(df.damage * 1.4f, e.body.pos); shake = std::max(shake, 0.8f);
                    pl.vel[0] += c * 9.f; pl.vel[1] += s * 9.f; pl.vel[2] += 3.f;
                }
                bool wall = e.st > 0.3f && mv < 4.f * dt;
                bool past = (dx * c + dy * s) < -2.f;   // пробежал мимо
                if (wall || past || e.specHit || e.st > 2.6f) {
                    if (wall) { shake = std::max(shake, 0.4f); at(snd.impactWall, e.body.pos, 0.8f, 40); }
                    if (!startSpecial(e, 5, wall ? "charge_03_rebound" : "charge_03_stop", 0.4f, true)) { e.state = 1; e.st = 0; setAnim(e, df.run, true); }
                }
                continue;
            }
            if (e.rootMove) rootMotion(e, col, dt); else e.body.update(col, dt, zero, false, false);
            if (e.spec == 2 && !e.specHit && e.st >= len * 0.6f) {   // удар в прыжке
                e.specHit = true;
                if (dist < df.range * 1.6f) { hurtPlayer(df.damage * 1.3f, e.body.pos); shake = std::max(shake, 0.4f); }
            }
            if (e.spec == 6 && !e.specHit && e.st >= len * 0.45f) {   // топот: волна вокруг
                e.specHit = true; shake = std::max(shake, 0.9f);
                at(snd.impactWall, e.body.pos, 1.f, 50);
                if (dist < 5.5f && fabsf(dz) < 2.f) {
                    hurtPlayer(df.damage * (1.2f - dist / 6.f), e.body.pos);
                    float k = 7.f / std::max(1.f, hd); pl.vel[0] += dx * k; pl.vel[1] += dy * k; pl.vel[2] += 4.f;
                }
            }
            if (e.st >= len) {
                e.rmZ = 0;
                if (e.spec == 3) { if (startSpecial(e, 4, "charge_03", 1.f, false)) e.loop = true; else { e.state = 1; e.st = 0; setAnim(e, df.run, true); } }
                else { e.state = 1; e.st = 0; e.spec = 0; setAnim(e, df.run, true); }
            }
        }
    }
    updateEnemyShots(lvl, pl, dt);
    // враги не заходят внутрь игрока и друг в друга
    for (auto& e : enemies) {
        if (e.state == 4 || e.state == 0 || e.empLeft > 0.f) continue;
        float minD = defs[e.def].radius + Player::radius + 0.15f;
        float dx = e.body.pos[0] - pl.pos[0], dy = e.body.pos[1] - pl.pos[1];
        float d = sqrtf(dx * dx + dy * dy);
        if (d < minD && d > 1e-3f && fabsf(e.body.pos[2] - pl.pos[2]) < 2.f) { e.body.pos[0] = pl.pos[0] + dx / d * minD; e.body.pos[1] = pl.pos[1] + dy / d * minD; }
        for (auto& o : enemies) {
            if (&o == &e || o.state == 4) continue;
            float ox = e.body.pos[0] - o.body.pos[0], oy = e.body.pos[1] - o.body.pos[1];
            float od = sqrtf(ox * ox + oy * oy), md = defs[e.def].radius + defs[o.def].radius;
            if (od < md && od > 1e-3f) { float k = (md - od) * 0.5f / od; e.body.pos[0] += ox * k; e.body.pos[1] += oy * k; }
        }
    }
    // ---- предметы: подбираются, только если что-то дают (pickable.nut) ----
    for (auto& p : pickups) {
        if (!p.active) continue;
        if (p.ttl > 0 && (p.ttl -= dt) <= 0) { p.active = false; lvl.setHidden(p.info.inst, true); continue; }
        const float* m = p.info.m;
        float dx = m[12] - pl.pos[0], dy = m[13] - pl.pos[1], dz = m[14] - pl.pos[2];
        if (dx * dx + dy * dy > 1.3f * 1.3f || dz < -1.0f || dz > 2.0f) continue;
        bool did = false;
        if (p.info.hp > 0 && health < maxHealth()) { health = std::min(maxHealth(), health + p.info.hp); did = true; }
        if(local && avatarInventory.collect(std::max(p.info.ep1,p.info.ep2)))did=true;
        if (p.info.ep1 > 0 && ep1 < ep1Max) { ep1 = std::min(ep1Max, ep1 + p.info.ep1); did = true; }
        if (p.info.ep2 > 0 && ep2 < ep2Max) { ep2 = std::min(ep2Max, ep2 + p.info.ep2); did = true; }
        if (p.info.xp > 0) { xp += p.info.xp; did = true; }
        if (!did) continue;
        p.active = false; picked++;
        lvl.setHidden(p.info.inst, true);
        if (const Sfx* s = pickupSound(p.info.sound)) if (mix && s->ok()) mix->play(s->pick(), 0.8f);
        LOGI("pickup %s: hp %.0f ep1 %.0f ep2 %.0f xp %.0f", p.info.name.c_str(), health, ep1, ep2, xp);
    }
    // ---- шаги и приземление ----
    float hs = sqrtf(pl.vel[0] * pl.vel[0] + pl.vel[1] * pl.vel[1]);
    if (vr && pl.onGround && hs > 1.0f) {
        stepT -= dt * std::min(2.f, hs / 4.5f);
        if (stepT <= 0) { stepT = 0.42f; if (mix && snd.step.ok()) mix->play(snd.step.pick(), 0.25f, 0, false, 0.95f + frand() * 0.1f); }
    }
    if (vr && pl.onGround && !wasGround && mix && snd.land.ok()) mix->play(snd.land.pick(), 0.4f);
    wasGround = pl.onGround;

    if (hurt >= 0.999f && painT <= 0 && health > 0 && mix && snd.pain.ok()) { mix->play(snd.pain.pick(), 0.7f); painT = 0.5f; }
    if (health <= 0) {
        health = 0; died = true;
        stopSounds();
        if (mix && snd.death.ok()) mix->play(snd.death.pick(), 0.8f);
    }
    {   // для журнала: ближайший враг и сколько бодрствует
        float best = 1e9f, bear = 0, bz = 0; int awake = 0; const char* nearName = "-";
        for (auto& e : enemies) {
            if (e.state == 4 || defs[e.def].neutral) continue;
            if (e.state > 0) awake++;
            float dx = e.body.pos[0] - pl.pos[0], dy = e.body.pos[1] - pl.pos[1];
            float d = sqrtf(dx * dx + dy * dy);
            if (d < best) { best = d; bear = atan2f(dy, dx) * 57.3f; bz = e.body.pos[2] - pl.pos[2]; nearName = defs[e.def].name; }
        }
        float pb = 1e9f, pbear = 0; const char* pn = "-";
        for (auto& p : pickups) {
            if (!p.active) continue;
            float dx = p.info.m[12] - pl.pos[0], dy = p.info.m[13] - pl.pos[1], d = sqrtf(dx * dx + dy * dy);
            if (d < pb) { pb = d; pbear = atan2f(dy, dx) * 57.3f; pn = p.info.name.c_str(); }
        }
        char b[256]; snprintf(b, sizeof b, "nearest enemy %s %.1f m bearing %.0f dz %.1f, awake %d, kills %d/%d, hp %.0f ep1 %.1f xp %.0f picked %d; item %s %.1f m bearing %.0f",
                              nearName, best, bear, bz, awake, kills, total, health, ep1, xp, picked, pn, pb, pbear);
        status = b;
    }
    updateAvatar(A, pl, fwd, dt);
    if(vr && avatarView==3 && !avatar.palette.empty()){
        // The steering wheel is off-centre in the jeep. The VR ride passes
        // its fixed driver anchor here independently of headset movement.
        avatar.model[12]=eye[0];avatar.model[13]=eye[1];
    }
    return died;
}

static void enemyMatrix(const Enemy& e, float* m, float tilt) {
    float a = e.yaw + MODEL_YAW, c = cosf(a), s = sinf(a), ct = cosf(tilt), st = sinf(tilt);
    // поворот по рысканью и наклон назад (падение тела без анимации смерти)
    float r[16] = {c, s, 0, 0, -s * ct, c * ct, st, 0, s * st, -c * st, ct, 0, e.body.pos[0], e.body.pos[1], e.body.pos[2] + e.rmZ, 1};
    memcpy(m, r, 64);
}

void Game::prepareTerminalAudio(int language) {
    auto& t = terminalAudio;
    if (!mix || !arch || t.language == language) return;
    if (t.language < 0) {
        lib.open(*arch, {"gui_sfx_comp"});
        auto cue = [&](const char* name) { return lib.get("gui_sfx_comp", std::string("up_machine_")+name+".L"); };
        t.ui[(int)TerminalCue::Enter] = cue("movein");
        t.ui[(int)TerminalCue::Hover] = cue("big_button_hover");
        t.ui[(int)TerminalCue::Accepted] = cue("upgrade_bought");
        t.ui[(int)TerminalCue::Denied] = cue("big_button_locked");
        t.ui[(int)TerminalCue::Leave] = cue("moveout");
        t.idle = cue("idle_door1");
        t.doors[0] = cue("door_open");
        t.doors[1] = cue("door_close");
        for (int i=0; i<4; ++i)
            t.options[i] = lib.get("gui_sfx","up_machine_option"+std::to_string(i+1)+".L");
    }
    // Keep only the three decoded lines. The rest of the 5–7 MB VO bank is unrelated.
    stopTerminalSpeech();
    t.language = language;
    for (auto& line : t.lines) line = Pcm{};
    const char* names[] = {"welcome_to_upgrade_terminal","good_choice_the_1","thank_you_for_using_upgrade_t"};
    int voices = 0;
    for (int lang=language ? 1 : 0; lang<2 && voices<3; ++lang) {
        const std::string path = lang ? "en/placeablevo" : "ru/placeablevo";
        if (!arch->has("data/sound/"+path+".fsb")) continue;
        SoundLib bank;
        bank.open(*arch, {path});
        for (int i=0; i<3; ++i) if (t.lines[i].s.empty()) {
            const Pcm* clip = bank.get(path,names[i]);
            if (clip && clip->rate>0 && clip->frames()) { t.lines[i] = *clip; ++voices; }
        }
    }
    int effects = t.idle ? 1 : 0;
    for (const Pcm* p : t.ui) effects += p != nullptr;
    for (const Pcm* p : t.doors) effects += p != nullptr;
    for (const Pcm* p : t.options) effects += p != nullptr;
    LOGI("terminal: audio %d/12 effects, %d/3 lines (%s)", effects,voices,language ? "en" : "ru");
}

void Game::stopTerminalSpeech() {
    if (mix && terminalAudio.speech) mix->stopVoice(terminalAudio.speech,0.f);
    terminalAudio.speech = 0;
}

void Game::stopTerminalAudio() {
    auto& t = terminalAudio;
    stopTerminalSpeech();
    if (mix) for (int id : {t.hum,t.effect,t.door,t.option}) if (id) mix->stopVoice(id,0.f);
    t.hum = t.effect = t.door = t.option = 0;
    t.open = false;
}

void Game::terminalCue(TerminalCue cue, bool allowSpeech) {
    if (!mix) return;
    auto& t = terminalAudio;
    if (cue == TerminalCue::Enter) {
        if (t.open) return;
        t.open = true;
        t.hum = mix->play(t.idle,.22f,0,true);
    } else if (!t.open) return;
    if (cue == TerminalCue::Leave) {
        t.open = false;
        mix->stopVoice(t.hum);
        t.hum = 0;
    }
    // One UI voice per station, even while the cursor sweeps many choices.
    mix->stopVoice(t.effect);
    t.effect = mix->play(t.ui[(int)cue],cue == TerminalCue::Hover ? .38f : .63f);
    const int line = cue == TerminalCue::Enter ? 0 : cue == TerminalCue::Accepted ? 1 :
                     cue == TerminalCue::Leave ? 2 : -1;
    if (line < 0) return;
    stopTerminalSpeech();
    // Never use the reserved narration slot for the terminal.
    if (allowSpeech && !t.lines[line].s.empty()) t.speech = mix->play(&t.lines[line],.77f);
}

void Game::setSkinProps(const Archives& A, const std::vector<SkinPropInfo>& v, Level& level) {
    stopTerminalAudio();
    skinProps.clear();
    stations.clear(); terminalAction = 0; terminalEnt = -1; lastStationTick = 0;
    int ok = 0;
    for (const SkinPropInfo& si : v) {
        std::string key = lower(si.base);
        auto it = spModels.find(key);
        if (it == spModels.end()) {
            std::unique_ptr<SkinnedModel> sm(new SkinnedModel());
            if (!sm->load(A, si.base)) { LOGI("skinned prop: не загрузилась %s (%s)", si.base.c_str(), sm->error.c_str()); sm.reset(); }
            it = spModels.emplace(key, std::move(sm)).first;
        }
        if (!it->second) continue;
        SkinProp p; p.model = it->second.get(); p.clip = si.anim.empty() ? nullptr : p.model->clip(A, si.anim);
        if (si.terminal) {
            // Both skins use the common upgrade_machine animation directory.
            p.model->dir = "data/items/upgrade_machine/";
            Station station;
            station.prop = skinProps.size();
            station.staticInstance = si.staticInstance;
            const char* names[] = {"close_door","open_door","idle_door","close_door","option_1","option_2","option_3","option_4"};
            int count = 0;
            for (int i=0;i<8;i++) {
                station.clips[i] = p.model->clip(A,names[i]);
                if (i && station.clips[i]) ++count;
            }
            LOGI("terminal: skin ent=%d clips=%d/7 open=%.2fs pos=%.2f %.2f %.2f",
                 si.ent,count,clipLen(station.clips[Station::Opening]),si.m[12],si.m[13],si.m[14]);
            if (si.staticInstance >= 0) {
                if (!station.clips[Station::Opening] || !station.clips[Station::Idle]) continue;
                level.setHidden(si.staticInstance,true);
                level.col.setGroupOn(si.staticInstance,true);
            }
            p.station = (int)stations.size();
            stations.push_back(station);
        }
        memcpy(p.m, si.m, 64); p.t0 = (float)(rand() % 1000) * 0.01f; p.ent = si.ent;
        float lc[3]; for (int k = 0; k < 3; k++) lc[k] = (p.model->bmin[k] + p.model->bmax[k]) * 0.5f;
        for (int k = 0; k < 3; k++) p.c[k] = p.m[k] * lc[0] + p.m[4 + k] * lc[1] + p.m[8 + k] * lc[2] + p.m[12 + k];
        float ex = 0; for (int k = 0; k < 3; k++) ex += (p.model->bmax[k] - p.model->bmin[k]) * (p.model->bmax[k] - p.model->bmin[k]);
        float sc = sqrtf(p.m[0] * p.m[0] + p.m[1] * p.m[1] + p.m[2] * p.m[2]);
        p.r = 0.5f * sqrtf(ex) * (sc > 0 ? sc : 1);
        skinProps.push_back(p); ok++;
    }
    if (!v.empty()) LOGI("skinned props: %d из %zu, моделей %zu", ok, v.size(), spModels.size());
}

void Game::updateStations(const float* eye, float dt) {
    // The terminal pauses simulation. Advance once per update, never per stereo eye.
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (dt <= 0.f && lastStationTick > 0) dt = std::min(.10f,(float)(now - lastStationTick));
    lastStationTick = now;
#ifdef HR_PC
    static const bool test = getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"terminal");
    if (test) dt = 1.f/30.f;
#endif
    const int action = terminalAction; terminalAction = 0;
    for (Station& s : stations) {
        const SkinProp& p = skinProps[s.prop];
        if (wld && p.ent >= 0 && p.ent < (int)wld->ents.size()) {
            const Ent& owner = wld->ents[p.ent];
            const bool visible = !owner.destroyed && owner.visible;
            if (s.staticInstance >= 0 && curLvl) curLvl->col.setGroupOn(s.staticInstance,visible);
            if (!visible) continue;
        }
        const bool selected = terminalEnt >= 0 && p.ent == terminalEnt;
        auto local = [&](int k) {
            const float* v = p.m+k;
            const float len = v[0]*v[0]+v[1]*v[1]+v[2]*v[2];
            return ((eye[0]-p.m[12])*v[0]+(eye[1]-p.m[13])*v[1]+(eye[2]-p.m[14])*v[2])/std::max(.0001f,len);
        };
        const float x=fabsf(local(0)), y=local(4), z=local(8);
        const bool inside = z > -.25f && z < 3.35f;
        const bool enter = selected || (inside && x < 1.5f && y > -3.8f && y < -.8f);
        const bool stay = enter || (inside && x < 2.3f && y > -4.55f && y < -.05f);
        auto play = [&](int state) {
            s.state = state; s.elapsed = 0;
            const Clip* clip = s.clips[state];
            auto& audio = terminalAudio;
            if (mix && (state == Station::Opening || state == Station::Closing)) {
                mix->stopVoice(audio.door);
                audio.door = mix->play3d(audio.doors[state == Station::Closing],p.m+12,.58f,15.f);
            } else if (mix && selected && state >= Station::Option1 && state <= Station::Option4) {
                mix->stopVoice(audio.option);
                audio.option = mix->play(audio.options[state-Station::Option1],.32f);
            }
            if (state != Station::Closed) LOGI("terminal: ent=%d anim=%s",p.ent,clip ? clip->name.c_str() : "missing");
        };
        if (selected && action>=1 && action<=4) s.pending = Station::Option1 + action - 1;
        s.away = stay ? 0.f : std::min(3.f,s.away+dt);
        if (s.state == Station::Closed) {
            if (enter) play(Station::Opening);
            continue;
        }
        s.elapsed += dt;
        if (s.state == Station::Closing) {
            if (enter) {
                float fraction = std::min(1.f,s.elapsed / std::max(.001f,clipLen(s.clips[s.state])));
                play(Station::Opening);
                s.elapsed = (1.f-fraction)*clipLen(s.clips[s.state]);
            } else if (s.elapsed >= clipLen(s.clips[s.state])) play(Station::Closed);
            continue;
        }
        if (s.away > 2.f) { s.pending = 0; play(Station::Closing); continue; }
        if (s.state != Station::Idle && s.elapsed >= clipLen(s.clips[s.state])) play(Station::Idle);
        if (s.pending && s.state != Station::Opening) {
            if (s.clips[s.pending]) play(s.pending);
            s.pending = 0;
        }
    }
}

void Game::drawSkinProps(const float* cam, const float planes[6][4]) {
    static auto t0 = std::chrono::steady_clock::now();
    float now = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    for (const SkinProp& p : skinProps) {
        if (wld && p.ent >= 0 && p.ent < (int)wld->ents.size() && (wld->ents[p.ent].destroyed || !wld->ents[p.ent].visible)) continue;
        bool vis = true;
        for (int i = 0; i < 6 && vis; i++) if (planes[i][0] * p.c[0] + planes[i][1] * p.c[1] + planes[i][2] * p.c[2] + planes[i][3] < -p.r) vis = false;
        float dx = p.c[0] - cam[0], dy = p.c[1] - cam[1];
        if (!vis || dx * dx + dy * dy > 120.f * 120.f) continue;
        SkinnedModel& m = *p.model;
        if (p.station >= 0) {
            const Station& s = stations[p.station];
            const Clip* clip = s.clips[s.state];
            if (clip) clip->sample(s.state == Station::Closed ? clipLen(clip) : s.elapsed, s.state == Station::Idle, m.sk, pose);
            else pose = m.sk.ref;
        } else if (p.clip) p.clip->sample(now + p.t0, true, m.sk, pose); else pose = m.sk.ref;
        skinPalette(m.sk, pose, world, pal);
        rend.draw(m, p.m, pal, 0.f);
    }
}

#include "avatar.inc"

void Game::draw(const Archives& A, const float* VP, const float* cam, const float* fog, float fogD, float fogM, const float planes[6][4]) {
    if (!avatarView && enemies.empty() && escapes.empty() && landT < 0 && skinProps.empty()) return;
    rend.begin(VP, cam, fog, fogD, fogM);
    rend.origin[0] = rend.origin[1] = rend.origin[2] = 0; rend.unlit = false;
    drawSkinProps(cam, planes);
    // The pinned scene moves its bones up to 25 m away from the origin.
    // Do not cull this one actor against the bounds of its spawn point.
    for (const auto& a : escapes) {
        SkinnedModel& model = *models[10];
        a.clip->sample(a.elapsed, a.path >= 0, model.sk, pose);
        skinPalette(model.sk, pose, world, pal);
        float c = cosf(a.angle), s = sinf(a.angle);
        float m[16] = {c,s,0,0,-s,c,0,0,0,0,1,0,a.pos[0],a.pos[1],a.pos[2],1};
        rend.draw(model, m, pal, 0.f);
    }
    drawAvatar(cam);
    for (auto& e : enemies) {
        const EnemyDef& df = defs[e.def];
        if (e.gone) continue;
        float c[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + df.height * 0.5f};
        float r = e.rag ? df.height * 3.f : df.height;   // куски рэгдолла разлетаются
        bool vis = true;
        for (int i = 0; i < 6 && vis; i++) if (planes[i][0] * c[0] + planes[i][1] * c[1] + planes[i][2] * c[2] + planes[i][3] < -r) vis = false;
        float dx = c[0] - cam[0], dy = c[1] - cam[1];
        if (!vis || dx * dx + dy * dy > 90.f * 90.f) continue;
        SkinnedModel& m = *models[e.model];
        for (auto* batch = e.deb.get(); batch; batch = batch->previous.get()) {
            Enemy::Debris& D = *batch;
            static std::vector<float> mats; mats.resize(16 * D.idx.size());
            for (size_t i = 0; i < D.idx.size(); i++) {
                size_t j = D.rest.size() == 1 ? 0 : i;
                const float* Rr = &D.R[9 * j]; const float* p = &D.pos[3 * j]; const float* c0 = &D.c0[3 * j];
                float A[16] = {Rr[0], Rr[1], Rr[2], 0, Rr[3], Rr[4], Rr[5], 0, Rr[6], Rr[7], Rr[8], 0, 0, 0, 0, 1};
                for (int q = 0; q < 3; q++) A[12 + q] = p[q] - (Rr[q] * c0[0] + Rr[3 + q] * c0[1] + Rr[6 + q] * c0[2]);
                mat4Mul(A, D.M0, &mats[16 * i]);
            }
            rend.drawPieces(m, D.pal, mats.data(), D.idx.data(), (int)D.idx.size());
        }
        if (e.rag) {
            float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, e.rag->c[0], e.rag->c[1], e.rag->c[2], 1};
            rend.draw(m, M, e.rag->pal, e.flash * 0.6f, (bool)e.deb, e.splitVao, e.gorilla.detached);
            continue;
        }
        if (e.clip) e.clip->sample(e.animT, e.loop, m.sk, pose); else pose = m.sk.ref;
        skinPalette(m.sk, pose, world, pal);
        float tilt = e.state == 4 && !df.death1 ? std::min(1.45f, e.st * e.st * 4.f) : 0.f;
        float M[16]; enemyMatrix(e, M, tilt);
        if(std::strcmp(df.name,"boss_building_robot")==0){
            std::memset(M,0,sizeof M);M[0]=M[5]=M[10]=M[15]=1.f;
        }
        if (df.fly) M[14] += 2.6f;   // меш levi висит под корнем (кости -3.4..+0.7 м): поднять, чтобы тело было в pos..pos+height
        rend.draw(m, M, pal, e.flash * 0.6f, false, 0, e.gorilla.detached);
        if (curGun == 1 && modes[1][curMode[1]].kind == 9 && e.state != 4) {   // plasma xray: враг виден сквозь стены
            GLint df0 = GL_LESS; glGetIntegerv(GL_DEPTH_FUNC, &df0);
            glDepthFunc(GL_GREATER); glDepthMask(GL_FALSE);
            rend.draw(m, M, pal, 1.f, false, 0, e.gorilla.detached);
            glDepthFunc(df0); glDepthMask(GL_TRUE);
        }
    }
    rend.end();
}

void Game::drawWeapon(const Archives& A, float aspect, const float* eye, const float* fwd, const float* fog) {
    if (!gunsOk[curGun]) return;
    float fwd2[3];
    SkinnedModel& gun = guns[curGun];
    // камера: x — вправо, y — вперёд, z — вверх
    float up0[3] = {0, 0, 1};
    float s[3] = {fwd[1] * up0[2] - fwd[2] * up0[1], fwd[2] * up0[0] - fwd[0] * up0[2], fwd[0] * up0[1] - fwd[1] * up0[0]};
    float sl = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); for (float& v : s) v /= sl;
    float u[3] = {s[1] * fwd[2] - s[2] * fwd[1], s[2] * fwd[0] - s[0] * fwd[2], s[0] * fwd[1] - s[1] * fwd[0]};
    // вид из глаза (в системе камеры, глаз в начале координат) — своя проекция с близкой плоскостью
    float t = 1.f / tanf(gunFov * 3.14159f / 360.f), n = 0.02f, f = 30.f;
    float P[16] = {t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0};
    float V[16] = {s[0], u[0], -fwd[0], 0, s[1], u[1], -fwd[1], 0, s[2], u[2], -fwd[2], 0, 0, 0, 0, 1};
    float VP[16]; mat4Mul(P, V, VP);
    if (vr) {   // VR: оружие в руке (vrGun, мир), проекция глаза относительно точки глаза
        memcpy(VP, vrVPrel, 64);
        for (int k = 0; k < 3; k++) { s[k] = vrGun[k]; fwd2[k] = vrGun[4 + k]; u[k] = vrGun[8 + k]; }
        fwd = fwd2;
    }
    // покачивание при стрельбе
    // положение оружия относительно глаза: вправо, назад, вниз (в модели ствол вдоль +Y, верх — +Z)
    // при смене оружия оно опускается и поднимается
    float lower = 0;
    if (switchT > 0 && !switchClip) lower = sinf(std::min(1.f, switchT / 0.45f) * 3.14159f) * 0.25f;
    const float rc = recoil * recoil;
    const float ox = 0.15f + bob[0], oy = 0.06f - muzzle * 0.015f - rc * 0.06f + bob[1], oz = -0.34f - lower + bob[2] + rc * 0.012f;
    float gf[3], gu[3];   // ствол задирается на отдаче
    { float a = rc * 0.09f, ca = cosf(a), sa = sinf(a); for (int k = 0; k < 3; k++) { gf[k] = fwd[k] * ca + u[k] * sa; gu[k] = u[k] * ca - fwd[k] * sa; } }
    float gs[3] = {s[0], s[1], s[2]};
    if (!vr) {
        const float yawC = cosf(gaitYaw), yawS = sinf(gaitYaw);
        const float rollC = cosf(gaitRoll), rollS = sinf(gaitRoll);
        for (int k = 0; k < 3; ++k) {
            const float tangent = gs[k] * yawC - gf[k] * yawS;
            gf[k] = gf[k] * yawC + gs[k] * yawS;
            gs[k] = tangent * rollC + gu[k] * rollS;
            gu[k] = gu[k] * rollC - tangent * rollS;
        }
    }
    float M[16] = {gs[0], gs[1], gs[2], 0, gf[0], gf[1], gf[2], 0, gu[0], gu[1], gu[2], 0,
                   s[0] * ox + fwd[0] * oy + u[0] * oz, s[1] * ox + fwd[1] * oy + u[1] * oz, s[2] * ox + fwd[2] * oy + u[2] * oz, 1};
    float muzVP[16]; memcpy(muzVP, VP, 64);
    if (vr) {   // ствол откатывается назад вдоль себя; вспышка — у дула в руке
        float kb = -(muzzle * 0.015f + rc * 0.05f);
        for (int k = 0; k < 3; k++) M[12 + k] = vrGun[12 + k] - eye[k] + fwd[k] * kb;
        // частицы вспышки заданы в осях камеры относительно глаза; оружие на ПК стоит в (0.15, 0.06, -0.34)
        float T[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        for (int k = 0; k < 3; k++) T[12 + k] = M[12 + k] - (s[k] * 0.15f + fwd[k] * 0.06f - u[k] * 0.34f);
        mat4Mul(VP, T, muzVP);
    }
    if (landT >= 0) {   // приземление: оружие в правой руке идёт за ней (landGun — в осях камеры)
        float B[16] = {s[0], s[1], s[2], 0, fwd[0], fwd[1], fwd[2], 0, u[0], u[1], u[2], 0, 0, 0, 0, 1}, Bt[16], T1[16], T2[16], T3[16];
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) Bt[4 * j + i] = B[4 * i + j];
        mat4Mul(B, landGun, T1); mat4Mul(T1, Bt, T2); mat4Mul(T2, M, T3); memcpy(M, T3, 64);
    }
    // анимация: переход между режимами, очередь (пока держим), одиночный выстрел, покой
    const Clip* c = gunCur; float ct = gunCt; bool loop = gunLoop;
    if (c) c->sample(ct, loop, gun.sk, pose); else pose = gun.sk.ref;
    if (gunBlend < 1.f && gunFrom.size() == pose.size()) {   // переход между клипами: lerp / nlerp
        float k = gunBlend * gunBlend * (3 - 2 * gunBlend);
        for (size_t i = 0; i < pose.size(); i++) {
            Xform& d = pose[i]; const Xform& f = gunFrom[i];
            for (int j = 0; j < 3; j++) { d.t[j] = f.t[j] + (d.t[j] - f.t[j]) * k; d.s[j] = f.s[j] + (d.s[j] - f.s[j]) * k; }
            float dot = f.q[0] * d.q[0] + f.q[1] * d.q[1] + f.q[2] * d.q[2] + f.q[3] * d.q[3], sg = dot < 0 ? -1.f : 1.f, l = 0;
            for (int j = 0; j < 4; j++) { d.q[j] = f.q[j] + (d.q[j] * sg - f.q[j]) * k; l += d.q[j] * d.q[j]; }
            l = l > 1e-12f ? 1.f / sqrtf(l) : 1.f; for (int j = 0; j < 4; j++) d.q[j] *= l;
        }
    }
    gunLast = pose;
    skinPalette(gun.sk, pose, world, pal);
    if (!vr) glClear(GL_DEPTH_BUFFER_BIT);
    float zero[3] = {0, 0, 0};
    rend.begin(VP, zero, fog, 0.f, 0.f);
    // оружие освещается светом уровня у глаза и вспышкой выстрела (Level::setFlash)
    for (int k = 0; k < 3; k++) rend.origin[k] = eye[k];
    rend.unlit = false; rend.ambBoost = 0.32f;
    const bool displayItem = !avatarExternalItem && avatarView < 2;
    if (hasAvatarViewModel()) avatarItem.draw(aspect,gunFov,curLvl,eye,fwd);
    if (displayItem && katana && !vr) drawKatana(VP, s, fwd, u, eye, fog);
    else if (displayItem && !(vr && gunAway)) { rend.emScale = curGun == 0 ? heat * heat : 1.f; rend.draw(gun, M, pal, 0.f); rend.emScale = 1.f; }
    rend.ambBoost = 0;
    if (displayItem && !(vr && gunAway) && !katana) {
        if (vr) drawMuzzle(muzVP, s, fwd, u);
        else drawMuzzle(muzVP, gs, gf, gu);
    }
    // drawMuzzle переключает шейдер на шейдер эффектов: без возврата устройство HUD рисовалось им же —
    // растянутой бежевой полосой через экран при каждом выстреле
    rend.begin(VP, zero, fog, 0.f, 0.f);
    rend.unlit = true;   // устройство HUD светится само

    // устройство с показателями: item/hud.nut — Position (-0.390, 0.589, -0.185) от глаза
    panelsOk = false;
    if (vr && vrHudShow) {   // VR: устройство на руке — его оси вместо осей камеры
        for (int k = 0; k < 3; k++) { s[k] = vrHud[k]; fwd2[k] = vrHud[4 + k]; u[k] = vrHud[8 + k]; }
        fwd = fwd2;
    }
    if (hudOk && (!vr || vrHudShow)) {
        // Поднято и смещено к центру как на оригинальном HUD: старое положение
        // прятало циферблат у нижнего края окна.
        const float hx = -0.340f, hy = 0.589f, hz = -0.100f;
        float H[16] = {s[0], s[1], s[2], 0, fwd[0], fwd[1], fwd[2], 0, u[0], u[1], u[2], 0,
                       s[0] * hx + fwd[0] * hy + u[0] * hz, s[1] * hx + fwd[1] * hy + u[1] * hz, s[2] * hx + fwd[2] * hy + u[2] * hz, 1};
        if (vr) {   // на руке: меньше, центр модели — в точке vrHud
            float sc = vrHudScale, cc[3];
            for (int k = 0; k < 3; k++) cc[k] = (hudModel.bmin[k] + hudModel.bmax[k]) * 0.5f;
            for (int k = 0; k < 12; k++) if (k % 4 != 3) H[k] *= sc;
            for (int k = 0; k < 3; k++) H[12 + k] = vrHud[12 + k] - eye[k] - (H[k] * cc[0] + H[4 + k] * cc[1] + H[8 + k] * cc[2]);
        }
        if (hudIdle) hudIdle->sample(gunT, true, hudModel.sk, pose); else pose = hudModel.sk.ref;
        skinPalette(hudModel.sk, pose, world, pal);
        rend.draw(hudModel, H, pal, 0);
        rend.unlit = false;
        // панель — плоскость data/meshes/1x1 (X/Z, 1x1 м) на кости, с масштабом Scale из шаблона;
        // разметка (x, y) -> (x - 0.5, 0, y - 0.5)
        // mirror — плоскость на кости смотрит от камеры, разметку отражаем по x
        auto panel = [&](int bone, const float* off, float scale, bool mirror, float* out, float* worldOut) {
            float sx = mirror ? -scale : scale;
            float B[16], T[16], HB[16], HBQ[16], Q[16] = {sx, 0, 0, 0, 0, 0, scale, 0, 0, scale, 0, 0,
                                                     off[0] - 0.5f * sx, off[1], off[2] - 0.5f * scale, 1};
            if (bone >= 0) memcpy(B, &world[16 * bone], 64);
            else { float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; memcpy(B, I, 64); }
            mat4Mul(H, B, HB); mat4Mul(HB, Q, HBQ); mat4Mul(VP, HBQ, T);
            memcpy(out, T, 64);
            if (worldOut) memcpy(worldOut, HBQ, 64);
        };
        const float offBars[3] = {-0.003f, 0.0f, 0.012f};
        float barsW[16];
        panel(boneBars, offBars, 0.17f, false, panelBars, barsW);
        // Цифры остаются в пределах дисплея колец; их независимая привязка к arm02
        // сдвигала и наклоняла панель относительно рамки HUD.
        const float cx = 0.5f, cy = 0.44f, k = 0.105f * (vr ? vrHudScale : 1.f);
        float c[3];
        for (int i = 0; i < 3; i++) c[i] = barsW[i] * cx + barsW[4 + i] * cy + barsW[12 + i] - fwd[i] * 0.012f;
        float Sw[16] = {s[0] * k, s[1] * k, s[2] * k, 0, u[0] * k, u[1] * k, u[2] * k, 0, -fwd[0] * k, -fwd[1] * k, -fwd[2] * k, 0,
                        c[0] - 0.5f * k * (s[0] + u[0]), c[1] - 0.5f * k * (s[1] + u[1]), c[2] - 0.5f * k * (s[2] + u[2]), 1};
        mat4Mul(VP, Sw, panelStats);
        panelsOk = true;
    }
    rend.end();
}

void Game::destroy() {
    stopTerminalAudio();
    cmusic.stop();
    setRain(false, 30.f, 1.f);
    for (GLuint t : {rainTex, splashTex, weatherAtlas}) if (t) glDeleteTextures(1, &t);
    rainTex = splashTex = weatherAtlas = 0;
    if (arcCore) { glDeleteTextures(1, &arcCore); arcCore = 0; }
    for (GLuint& t : fxTex) if (t) { glDeleteTextures(1, &t); t = 0; }
    for (GLuint& t : wfxTex) if (t) { glDeleteTextures(1, &t); t = 0; }
    for (GLuint& t : ptex) if (t) { glDeleteTextures(1, &t); t = 0; }
    for (auto& kv : beamTex) if (kv.second) glDeleteTextures(1, &kv.second);
    beamTex.clear();
    parts.clear(); decals.clear();
    for (GLuint& t : bloodTex) if (t) { glDeleteTextures(1, &t); t = 0; }
    if (splatTex) { glDeleteTextures(1, &splatTex); splatTex = 0; }
    tracers.clear(); dlights.clear();
    if (fxProg) glDeleteProgram(fxProg);
    if (fxVbo) glDeleteBuffers(1, &fxVbo);
    if (fxVao) glDeleteVertexArrays(1, &fxVao);
    fxProg = fxVbo = fxVao = 0; mfx.clear();
    for (auto& m : models) m->destroy();
    models.clear();
    for (int g = 0; g < 2; g++) { guns[g].destroy(); gunsOk[g] = false; }
    projs.clear(); arcs.clear();
    hudModel.destroy(); hudOk = false; panelsOk = false;
    bodyModel.destroy(); bodyOk = false; sword.destroy(); swordOk = false;
    avatarItem.close(mix);avatarInventory={};avatarBolts.clear();
    avatar = {}; avatarView = 0; avatarExternalItem = false;
    rend.destroy();
    gameTexturesReset();
    stopSounds();
    enemies.clear(); defs.clear(); pickups.clear();
}

void Game::loadConcreteMixer(SkinnedModel& model) {
    if (!arch || model.vao || !model.error.empty()) return;
    if (!model.load(*arch, "data/characters/misc/concrete_mixer/concrete_mixer")) {
        LOGI("concrete_mixer: %s", model.error.c_str());
        return;
    }
    // The base version contains all nine opaque meshes. load() already omits xray.
    if (mix || std::getenv("HR_SMOKE")) {
        const char* bank = "character_concretemixer";
        lib.open(*arch, {bank});
        snd.mixerWake.v = lib.group(bank, "character_concretemixer_servo");
        snd.mixerPain.v = lib.group(bank, "character_concretemixer_pain_");
        snd.mixerDeath.v = lib.group(bank, "character_concretemixer_destr");
        snd.mixerStep.v = lib.group(bank, "character_concretemixer_step_");
    }
    LOGI("concrete_mixer: %zu bones, %zu opaque groups, audio %d, samples=%zu mixer=%d",
         model.sk.names.size(), model.groups.size(), (int)snd.mixerStep.ok(),
         snd.mixerStep.v.size()+snd.mixerPain.v.size()+snd.mixerWake.v.size()+snd.mixerDeath.v.size(), (int)(mix != nullptr));
}

void Game::updateConcreteMixer(Enemy& e, const Collision& col, const float* player, float distance, float dt) {
    if (dt <= 0.f) return;
    const auto& df = defs[e.def];
    float move[2] = {};
    if (e.state == 0) { // concrete_mixer.ai: sleeps until WakeUp or OnHit
        if (!e.body.onGround && e.st < 3.f) e.body.update(col, dt, move, false, false);
        return;
    }
    if (e.state == 3 && e.st < std::min(.55f, clipLen(e.clip))) {
        e.body.update(col, dt, move, false, false);
        return;
    }
    e.state = 1;
    const bool fleeing = e.hurtT < 6.f && distance < 30.f;
    if (fleeing) {
        auto p = e.body.pos;
        const float dx = p[0] - player[0], dy = p[1] - player[1];
        const float away = dx*dx + dy*dy > .01f ? atan2f(dy, dx) : e.yaw;
        if ((e.avoidT -= dt) <= 0.f) {
            // Prefer a clear route away from the player. Avoid blindly stepping
            // off a ledge when the straight route is blocked.
            e.avoidT = .15f;
            e.avoidA = 0.f; e.direct = false;
            const float from[3] = {p[0], p[1], p[2] + .65f};
            for (float a : {0.f, .65f, -.65f, 1.28f, -1.28f}) {
                float ang = away + a * e.sideSign;
                float dir[3] = {cosf(ang), sinf(ang), 0.f}, t, z, nz;
                if (col.raycast(from, dir, 1.6f, t)) continue;
                if (!col.groundBelow(p[0] + dir[0]*1.3f, p[1] + dir[1]*1.3f, p[2] + .55f, p[2] - .8f, z, nz)) continue;
                e.avoidA = a * e.sideSign; e.direct = true; break;
            }
        }
        float facing = away + e.avoidA;
        e.yaw += std::clamp(angDiff(facing, e.yaw), -7.f*dt, 7.f*dt);
        if (e.direct) { move[0] = cosf(facing); move[1] = sinf(facing); }
    }
    bool running = fleeing && e.direct;
    const char* clip = running ? df.run : fleeing ? "scared_idle" : "mixing_idle";
    if (!e.anim || strcmp(e.anim, clip) != 0) setAnim(e, clip, true);
    e.body.update(col, dt, move, false, false);
    if (running && e.body.onGround && (e.stepT -= dt) <= 0.f) {
        e.stepT = .25f; at(voice(df.sfx, 4), e.body.pos, .35f, 24);
    }
}

bool Game::addEnemy(const SpawnInfo& s, const float* pos, int spawnEnt, bool awake) {
        const std::string& c = s.chain;
        if (s.escape != SpawnInfo::None || c.compare(0, c.find('|'), "low3b_profesor") == 0) return false;
        int d = -1;
        auto has = [&](const char* k) { return c.find(k) != std::string::npos; };
        // Two ordinary DLC wave templates contain the arena name. Match the
        // complete leaf token, never remap an arbitrary boss by substring.
        const auto end = c.find('|');
        if (c.compare(0, end, "cyborg_boss_arena_1") == 0) d = 7; // extends dlc1_cyborg_light
        else if (c.compare(0, end, "levi_rocket_boss") == 0) d = 14; // extends levi_fighter
        else if (c.compare(0, end, "concrete_mixer") == 0) d = 15;
        else if (c.compare(0,end,"mid1_police_gunship")==0)
            d=std::strcmp(defs.back().name,"mid1_police_gunship")==0 ? int(defs.size())-1 : 13;
        else if (has("boss") || has("dead_") || has("remains") || has("civilian") || has("gunship") || has("carrier")) d = -1;
        else if (has("levi_fighter")) d = 14;
        else if (has("levi")) d = has("levi_worker") ? -1 : 13;   // levi_gunner, dlc_levi, junkyard_levi...
        else if (has("bird_bomb")) d = 1;
        else if (has("stacker")) d = 3;
        else if (has("bird")) d = 0;
        else if (has("grenadier")) d = 5;
        else if (has("gorilla")) {
            if (has("slim")) d = 6;
            else if (has("ranged")) d = 4;
            else d = 2;
        }
        else if (has("cyborg_heavy") || has("heavy")) d = 9;
        else if (has("shotgun")) d = 8;
        else if (has("cyborg_melee") || has("_melee")) d = 10;
        else if (has("cyborg")) d = 7;
        else if (has("trooper") || has("grunt")) d = 11;
        else if (has("zombie")) d = 12;
        if (d >= 0 && defs[d].neutral) {
            loadConcreteMixer(*models[defs[d].model]);
            awake = false; // activating the spawner is different from waking the robot
        }
        if (d < 0 || !models[defs[d].model]->vao) { LOGI("spawn skipped: %s", c.c_str()); return false; }
        Enemy e; e.def = d; e.model = defs[d].model;
        if (d == 12) e.model = 11 + rand() % 3;
        if (!models[e.model]->vao) e.model = defs[d].model;
        e.shotT = 0.5f + frand() * 1.5f;
        memcpy(e.body.pos, pos, 12);
        e.body.speedMul = defs[d].speed;
        e.yaw = s.yaw; e.hp = defs[d].hp;
        setAnim(e, defs[d].idle, true);
        e.animT = frand() * 3;
        e.spawnEnt = spawnEnt;
        if (defs[d].fly) { e.orbit = frand() * 6.283f; e.orbitDir = frand() < 0.5f ? -1.f : 1.f; e.alt = 0.8f + frand() * 2.2f; }
        if (defs[d].neutral) LOGI("world: neutral %s at %.1f %.1f %.1f, hp %.0f", defs[d].name, pos[0], pos[1], pos[2], e.hp);
        else if (awake) LOGI("world: враг %s у %.1f %.1f %.1f", defs[d].name, pos[0], pos[1], pos[2]);
        if (awake) { e.state = 1; e.st = 0; setAnim(e, defs[d].run, true); }
        if (s.plan) buildPlan(e, *s.plan);
        if (awake && e.state == 1) at(voice(defs[d].sfx, 0), e.body.pos, 0.8f);
        enemies.push_back(e);
        return true;
}

// low3b_profesor inherits the trooper mesh through police, but its two
// enabled spawn points run a one-shot scene, never the trooper combat AI.
bool Game::startEscape(const SpawnInfo& s) {
    if (!wld || !arch || s.escape == SpawnInfo::Disabled || s.escape == SpawnInfo::None) return false;
    if (models.size() <= 10 || !models[10]->vao) { LOGI("Novak: trooper mesh unavailable"); return false; }
    for (const auto& a : escapes) if (a.source == s.ent) return false;
    EscapeActor a;
    a.source = s.ent;
    const bool run = s.escape == SpawnInfo::Run;
    const char* name = run ? "run" : "professor_escape_000";
    a.clip = models[10]->clip(*arch, name);
    if (!a.clip || a.clip->frames < 2) { LOGI("Novak: missing clip %s", name); return false; }
    if (run) {
        a.path = wld->named(s.escapePath);
        if (!wld->pathAt(a.path, 0.f, a.pos)) { LOGI("Novak: missing path %s", s.escapePath.c_str()); return false; }
        a.duration = wld->ents[a.path].T.back();
        if (!(a.duration > 0.f)) return false;
        float next[3];
        if (wld->pathAt(a.path, .1f, next)) a.angle = atan2f(next[1]-a.pos[1], next[0]-a.pos[0]) + MODEL_YAW;
        wld->call(a.path, "Activate()");
    } else {
        // profesor_anim pins the actor at the marker with a Z rotation of PI.
        memcpy(a.pos, s.pos, sizeof a.pos);
        a.angle = 3.14159265f;
        a.duration = clipLen(a.clip);
    }
    escapes.push_back(a);
    LOGI("Novak: scene %d path=%s clip=%s duration=%.2f start=(%.2f %.2f %.2f)",
         a.source, s.escapePath.c_str(), name, a.duration, a.pos[0], a.pos[1], a.pos[2]);
    return true;
}

void Game::updateEscapes(float dt) {
    for (auto it = escapes.begin(); it != escapes.end();) {
        auto& a = *it;
        a.elapsed = std::min(a.duration, a.elapsed + dt);
        if (a.path >= 0) {
            float p[3];
            if (!wld || !wld->pathAt(a.path, a.elapsed, p)) a.elapsed = a.duration;
            else {
                float x = p[0] - a.pos[0], y = p[1] - a.pos[1];
                if (x*x + y*y > 1e-8f)
                    a.angle += std::clamp(angDiff(atan2f(y, x) + MODEL_YAW, a.angle), -8.f*dt, 8.f*dt);
                memcpy(a.pos, p, sizeof p);
            }
        }
        if (a.elapsed + .0001f < a.duration) { ++it; continue; }
        LOGI("Novak: scene %d finished after %.2fs at (%.2f %.2f %.2f)",
             a.source, a.elapsed, a.pos[0], a.pos[1], a.pos[2]);
        // DestroySelf releases the spawner's child without any kill, XP or loot.
        if (a.source >= 0) worldEv.emplace_back(a.source, "\x01");
        it = escapes.erase(it);
    }
}

int Game::spawnFrom(int ent) {
    int n = 0, hostiles = 0;
    for (auto& s : spawnDefs) {
        if (s.ent != ent) continue;
        if (s.escape != SpawnInfo::None) {
            if (startEscape(s)) ++n;
            continue;
        }
        for (int k = 0; k < std::max(1, s.count); k++) {
            float p[3] = {s.pos[0], s.pos[1], s.pos[2]};
            if (k) { float a = k * 2.39996f, r = 0.9f * sqrtf((float)k); p[0] += cosf(a) * r; p[1] += sinf(a) * r; }
            if (addEnemy(s, p, ent, true)) {
                ++n;
                if (!defs[enemies.back().def].neutral) ++hostiles;
            }
        }
    }
    total += hostiles;
    if (hostiles) LOGI("world: появилось врагов %d", hostiles);
    return n;
}


// ---- сценарные планы AIGoal (templates/ai/*.ai, GenericPlan): строки литералов байткода -> шаги ----
const char* Game::clipAlias(Enemy& e, const std::string& a) {
    static std::map<std::string, const char*> cache;
    static std::set<std::string> pool;
    const EnemyDef& df = defs[e.def];
    std::string l; for (char c : a) l += (char)tolower((unsigned char)c);
    if (l == "genericrun" || l == "run") return df.run;
    std::string key = std::to_string(e.model) + "|" + l;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    std::vector<std::string> cand;
    if (l == "genericrunstop") cand = {"run_stop"};
    else if (l == "jump") cand = {"jump_fly", "jump", "fly", "jump_start"};
    else if (l == "jumpland") cand = {"jump_finish", "jump_land", "land"};
    else if (l == "sleep") cand = {"idle_to_sleep_01", "idletosleep_01", "to_standby_01", "sleep"};
    else if (l == "wake") cand = {"sleeptoidle_01", "from_standby_01", "sleep_to_idle"};
    else if (l == "walk") cand = {"walk", "casual_walk_look_around"};
    std::string sn;   // StompL -> stomp_l
    for (size_t i = 0; i < a.size(); i++) { char c = a[i]; if (isupper((unsigned char)c) && i) sn += '_'; sn += (char)tolower((unsigned char)c); }
    cand.push_back(sn); cand.push_back(l);
    const char* r = nullptr;
    for (auto& c : cand) if (models[e.model]->clip(*arch, c)) { r = pool.insert(c).first->c_str(); break; }
    cache[key] = r;
    return r;
}

void Game::buildPlan(Enemy& e, const std::vector<std::string>& tok) {
    if (!wld) return;
    auto P = std::make_shared<std::vector<Enemy::PlanStep>>();
    bool loop = false;
    auto low = [](std::string x) { for (auto& c : x) c = (char)tolower((unsigned char)c); return x; };
    int cur = -1;            // шаг, к которому относятся следующие ключи
    std::string execObj;     // QAIGoalExecute.Object (Func "" — включить объект: animpath)
    for (size_t i = 0; i < tok.size(); i++) {
        size_t eq = tok[i].find('=');
        std::string k = tok[i].substr(0, eq), v = tok[i].substr(eq + 1);
        auto add = [&](int kind) { Enemy::PlanStep st; st.kind = kind; P->push_back(st); cur = (int)P->size() - 1; };
        if (k == "LoopPlan") loop = v == "true";
        else if (k == "Class") {
            if (v == "NamedTarget") add(0);
            else if (v == "TriggerableSleep") { add(2); P->back().anim = "Sleep"; }
            else if (v == "PlayAnimation") add(3);
            else if (v == "QAIGoalAnimpathMovement") add(1);
            else if (v == "QAIGoalExecute" || v == "Execute") { cur = -1; execObj.clear(); }
            else if (v == "Move" || v == "SteerTo") {}   // цель NamedTarget
        }
        else if (k == "Template" && v == "gameplay_animjump") { add(1); P->back().anim = "Jump"; P->back().post = "JumpLand"; }
        else if (k == "Object" && cur < 0) execObj = low(v);
        else if (k == "Func" && cur < 0 && v.empty() && !execObj.empty() && execObj != ".") {   // включить путь/объект при старте шага
            Enemy::PlanStep st; st.kind = 4; st.ent = wld->named(execObj); if (st.ent >= 0) P->push_back(st);
            execObj.clear();
        }
        else if (cur >= 0) {
            Enemy::PlanStep& st = (*P)[cur];
            if (k == "ObjectName" || k == "AnimPath") st.ent = wld->named(low(v));
            else if (k == "Animation") st.anim = v;
            else if (k == "PostAnimation") st.post = v;
            else if (k == "Walk") st.walk = v == "true";
        }
    }
    // шаги без цели — выкинуть; путь без ключей анимации — бег
    std::vector<Enemy::PlanStep> ok;
    for (auto& st : *P) {
        if ((st.kind == 0 || st.kind == 1 || st.kind == 4) && st.ent < 0) continue;
        if (st.kind == 1 && (wld->ents[st.ent].T.empty())) continue;
        if (st.kind == 1 && st.anim.empty()) st.anim = "GenericRun";
        if (st.kind == 3 && st.anim.empty()) continue;
        ok.push_back(st);
    }
    P->swap(ok);
    if (P->empty()) return;
    e.plan = P; e.planLoop = loop; e.planI = 0; e.planPh = 0; e.planT = 0;
    if ((*P)[0].kind == 2) e.state = 0;
    std::string d;
    for (auto& st : *P) d += std::string(st.kind == 0 ? "идти " : st.kind == 1 ? "путь " : st.kind == 2 ? "сон " : st.kind == 3 ? "аним " : "вкл ") + (st.ent >= 0 ? wld->ents[st.ent].name : "") + (st.anim.empty() ? "" : "/" + st.anim) + " ";
    LOGI("plan %s: %s%s", defs[e.def].name, d.c_str(), loop ? "(цикл)" : "");
}

void Game::planNext(Enemy& e) {
    e.planI++; e.planPh = 0; e.planT = 0; e.st = 0;
    e.path.clear(); e.replanT = 0;
    if (e.planI >= (int)e.plan->size()) {
        if (e.planLoop && !e.plan->empty()) e.planI = 0;
        else e.planI = -1;
    }
    if (e.planI < 0 && e.state == 0) { e.state = 1; setAnim(e, defs[e.def].run, true); }
}

bool Game::planStep(Enemy& e, const EnemyDef& df, const Collision& col, const float* plPos, float dist, bool justFired, float dt) {
    Enemy::PlanStep& s = (*e.plan)[e.planI];
    float zero[2] = {0, 0};
    bool hurt = e.hurtT < 0.25f;
    if (s.kind == 2 && e.planPh == 1 && (hurt || dist < 4.5f || (justFired && dist < 40.f))) {   // WakeOnFire
        const char* w = clipAlias(e, "wake");
        if (w) { setAnim(e, w, false); e.planPh = 2; e.st = 0; }
        else { e.planI = -1; e.state = 1; e.st = 0; setAnim(e, df.run, true); }
        at(voice(df.sfx, 0), e.body.pos, 0.9f);
        if (e.planI < 0) return false;
    }
    // прерывание: ранен, игрок вплотную; патруль (LoopPlan) — увидел игрока
    if ((s.kind == 0 || s.kind == 3) && (hurt || dist < 4.5f || (e.planLoop && e.sees && dist < 25.f) || (s.kind == 0 && !e.planLoop && e.sees && dist < 8.f))) {
        e.planI = -1; e.path.clear(); e.replanT = 0;
        if (e.state == 0) { e.state = 1; e.st = 0; setAnim(e, df.run, true); }
        return false;
    }
    e.planT += dt;
    if (s.kind == 4) { wld->call(s.ent, "Activate()"); planNext(e); return true; }
    if (s.kind == 0) {
        // точки ставят выше пола (оригинал проецирует на navmesh): цель — на высоте ног врага
        const float* tw = &wld->ents[s.ent].m[12];
        float t[3] = {tw[0], tw[1], fabsf(tw[2] - e.body.pos[2]) < 6.f ? e.body.pos[2] : tw[2]};
        float ddx = t[0] - e.body.pos[0], ddy = t[1] - e.body.pos[1];
        if (ddx * ddx + ddy * ddy < 1.2f * 1.2f || e.planT > 25.f) { planNext(e); return true; }
        e.state = 1;
        float steer[2];
        enemySteer(e, df, col, t, dt, steer);
        float want = atan2f(steer[1], steer[0]);
        e.yaw += std::max(-6.f * dt, std::min(6.f * dt, angDiff(want, e.yaw)));
        const char* an = s.walk ? clipAlias(e, "walk") : df.run;
        if (an && e.anim != an) setAnim(e, an, true);
        float c = cosf(e.yaw), sn = sinf(e.yaw), k = std::max(0.f, steer[0] * c + steer[1] * sn);
        float w2[2] = {c * k, sn * k};
        float sm = e.body.speedMul; if (s.walk) e.body.speedMul = sm * 0.45f;
        e.body.update(col, dt, w2, false, false);
        e.body.speedMul = sm;
        if ((df.sfx >= 1 && df.sfx <= 3) && (e.stepT -= dt) <= 0) { e.stepT = s.walk ? 0.7f : 0.42f; at(voice(df.sfx, 4), e.body.pos, 0.5f, 30); }
        return true;
    }
    if (s.kind == 1) {   // QAIGoalAnimpathMovement: по кривой animpath (прыжок с крыши, пробежка), затем PostAnimation
        const Ent& A = wld->ents[s.ent];
        if (e.planPh == 0) {
            e.state = 1; e.planPh = 1; e.planT = 0;
            const char* an = clipAlias(e, s.anim);
            if (an) setAnim(e, an, true);
            if (s.anim == "Jump") at(voice(df.sfx, 1), e.body.pos, 0.9f);
        }
        if (e.planPh == 1) {
            float p[3];
            float tEnd = A.T.back();
            if (!wld->pathAt(s.ent, std::min(e.planT, tEnd), p)) { planNext(e); return true; }
            float vx = p[0] - e.body.pos[0], vy = p[1] - e.body.pos[1];
            if (vx * vx + vy * vy > 1e-6f) e.yaw += std::max(-8.f * dt, std::min(8.f * dt, angDiff(atan2f(vy, vx), e.yaw)));
            memcpy(e.body.pos, p, 12);
            e.body.vel[0] = vx / std::max(dt, 1e-3f); e.body.vel[1] = vy / std::max(dt, 1e-3f); e.body.vel[2] = 0;
            if (e.planT >= tEnd) {
                e.body.vel[0] = e.body.vel[1] = 0;
                float gz, gn;   // конец пути — на землю (кривая может уйти чуть под пол)
                if (col.groundBelow(p[0], p[1], p[2] + 1.5f, p[2] - 4.f, gz, gn)) e.body.pos[2] = gz + 0.02f;
                e.body.onGround = true;
                const char* po = s.post.empty() ? nullptr : clipAlias(e, s.post);
                if (po) { setAnim(e, po, false); e.planPh = 2; e.st = 0; if (s.post == "JumpLand") { shake = std::max(shake, dist < 12.f ? 0.5f : 0.f); at(snd.impactWall, e.body.pos, 0.7f, 40); } }
                else planNext(e);
            }
            return true;
        }
        e.body.update(col, dt, zero, false, false);
        if (e.st >= std::min(1.2f, clipLen(e.clip))) { planNext(e); if (e.planI < 0 || (*e.plan)[e.planI].kind != 1) setAnim(e, df.run, true); }
        return true;
    }
    if (s.kind == 2) {   // TriggerableSleep: спит, пока не выстрелят рядом / не ударят / не разбудит скрипт
        if (e.planPh == 0) {
            e.state = 0; e.planPh = 1;
            const char* an = clipAlias(e, s.anim);
            if (an) { setAnim(e, an, false); e.animT = clipLen(e.clip); }
        }
        if (e.planPh == 2) {
            e.state = 1;
            if (e.st >= clipLen(e.clip)) { planNext(e); setAnim(e, df.run, true); }
        }
        if (!e.body.onGround || e.planPh == 2) e.body.update(col, dt, zero, false, false);
        return true;
    }
    // анимация на месте (PlayAnimation StompL)
    if (e.planPh == 0) {
        e.planPh = 1; e.st = 0;
        const char* an = clipAlias(e, s.anim);
        if (!an) { planNext(e); return true; }
        setAnim(e, an, false);
    }
    e.body.update(col, dt, zero, false, false);
    if (e.st >= clipLen(e.clip)) { planNext(e); if (e.planI < 0) setAnim(e, df.run, true); }
    return true;
}

void Game::wakeEnemy(Enemy& e) {
    if (e.empLeft > 0.f) { e.empWake = true; return; }
    if (defs[e.def].neutral) {
        e.state = 3; e.st = 0.f; e.hurtT = 0.f;
        setAnim(e, "sleeping_awake", false);
    } else if (e.plan && e.planI >= 0 && (*e.plan)[e.planI].kind == 2 && e.planPh == 1) {
        const char* wa = clipAlias(e, "wake");
        if (wa) { setAnim(e, wa, false); e.planPh = 2; e.st = 0; } else { planNext(e); e.state = 1; setAnim(e, defs[e.def].run, true); }
    } else { e.planI = -1; e.state = 1; e.st = 0; setAnim(e, defs[e.def].run, true); }
    at(voice(defs[e.def].sfx, 0), e.body.pos, 0.9f);
}

void Game::attachWorld(World* w, Level* l) {
    wld = w; curLvl = l;
    if (!w) { stopTerminalAudio(); return; }
    w->spawnCall = [this](int ent) { return spawnFrom(ent); };
    w->shakeCall = [this](float amt, float dist, const float* p) {   // QPhysic.Shake: сила спадает к краю ShakeDistance
        float dx = lastPl[0] - p[0], dy = lastPl[1] - p[1], dz = lastPl[2] - p[2];
        float d = sqrtf(dx * dx + dy * dy + dz * dz), k = 1.f - d / std::max(1.f, dist * 2.f);
        if (k > 0) shake = std::max(shake, amt * k * 0.9f);
    };
    w->wakeCall = [this](int ent) {   // IterateChildren("wakeup") над точкой появления: разбудить её спящих
        for (auto& e : enemies) {
            if (e.spawnEnt != ent || e.state != 0 || e.hp <= 0) continue;
            wakeEnemy(e);
        }
    };
    w->physCall = [this](int i, const std::string& f, float arg) { physFunc(i, f, arg); };
    w->sound = [this](const std::string& n, const float* p) {
        const Sfx* x = n == "screen-touch" || n.find("/screen_touch") != std::string::npos ? &sScreenTouch
                     : n == "elevator-button" || n.find("/elevator_button") != std::string::npos ? &sElevatorButton
                     : n.find("/generic-use") != std::string::npos ? &sBip
                     : n.find("barrier_start") != std::string::npos ? &sBarOn : n.find("barrier_stop") != std::string::npos ? &sBarOff
                     : n.find("holo") != std::string::npos ? &sBip : n.find("gate") != std::string::npos ? &sGate
                     : n.find("explosion_electric") != std::string::npos ? &sElExpl : n.find("electric_start") != std::string::npos ? &sElStart
                     : n.find("zap-sparks") != std::string::npos || n.find("electric-sparks") != std::string::npos ? &sElSpark
                     : n == "lift_start" ? &sLiftStart : n == "lift_stop" ? &sLiftStop : n == "lift_doors" ? &sLiftDoor : nullptr;
        if (x) {
            at(*x, p, 0.8f, 40);
            if (getenv("HR_AUDIO_DEBUG")) LOGI("world sound: %s (%zu samples)", n.c_str(), x->v.size());
        }
    };
}

#ifdef HR_PC
#include "circuit_test.inc"
#include "cargo_test.inc"
#endif
void Game::physFunc(int i, const std::string& f, float arg) {
    if (i < 0 || i >= (int)phys.size() || !curLvl) return;
    PhysObj& o = phys[i];
    if (f == "Fatboy_Detonate" && o.empIndex >= 0) { explodePhys(*curLvl, i); return; }
    if (f == "SetImmortal") o.immortal = arg > 0;
    else if (f == "SetVisible") {
        // Script-hidden cargo on Junkyard must not leave a wall behind.
        if (o.cargo.solid && o.box>=0) curLvl->col.enableBox(o.box,!o.dead && arg>0);
    }
    else if (f == "Pin") {
        if (o.dead) return;
        if (arg > 0 && !o.pinned) {
            o.pinned = true;
            float M[16] = {o.R[0], o.R[1], o.R[2], 0, o.R[3], o.R[4], o.R[5], 0, o.R[6], o.R[7], o.R[8], 0, 0, 0, 0, 1};
            for (int k = 0; k < 3; k++) M[12 + k] = o.pos[k] - (o.R[k] * o.c[0] + o.R[3 + k] * o.c[1] + o.R[6 + k] * o.c[2]);
            memcpy(o.M0, M, 64);
            float mn[3], mx[3];
            if (o.box < 0 && !curLvl->instNoSolid(o.inst) && curLvl->instModelBox(o.inst, mn, mx)) { o.box = curLvl->col.addBox(M, mn, mx); curLvl->col.setBoxMesh(o.box, curLvl->instColTris(o.inst), M); }
            else if (o.box >= 0) { curLvl->col.setBox(o.box, M); curLvl->col.enableBox(o.box, true); }
        } else if (arg <= 0 && o.pinned) {
            o.pinned = false; o.sleep = 0;
            if (!o.cargo.solid) {
                if (o.box >= 0) curLvl->col.enableBox(o.box, false);
                o.box = -1;
            }
        }
    } else if (f == "ApplyDamage") {
        if (o.dead || o.immortal) return;
        o.hp -= arg;
        if (o.explosive && o.hp <= 0 && o.burn < 0) o.burn = 0.05f;
    } else if (f == "DestroySelf") {
        if (o.dead) return;
        o.dead = true;
        curLvl->setHidden(o.inst, true);
        if (o.box >= 0) curLvl->col.enableBox(o.box, false);
        dropChildBlockers(*curLvl, o.ent);
    }
}

// ShotThruDecal (bird.nut, gorilla_melee.nut): пуля проходит сквозь робота и оставляет на стене за ним масло
// decals/decal_oil_1..2 (птицы: Size 1.5, 50 %, до 4 м; гориллы: 3..4, 25 %, до 12 м) + брызги масла из пробоины
void Game::gore(Level& lvl, const float* p, const float* dir, int kind) {
    float d[3] = {dir ? dir[0] : 0, dir ? dir[1] : 0, dir ? dir[2] : 0};
    float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dl < 1e-3f) { d[0] = frnd(-1, 1); d[1] = frnd(-1, 1); d[2] = 0.3f; dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); }
    for (float& x : d) x /= dl;
    // colorBase -14680064 (0x200000) — тёмная кровь; в оригинале HDR и свет, у нас без света — чуть ярче
    const float BR = 0.42f, BG = 0.02f, BB = 0.02f;
    auto P = [&](int tex, int frame, float size, float grow, float life, float sp, float spread, float up, float grav, float drag,
                 float r, float g, float b, float a) {
        Particle q; memcpy(q.pos, p, 12);
        float v3[3] = {d[0] + frnd(-spread, spread), d[1] + frnd(-spread, spread), d[2] + frnd(-spread, spread) + up};
        float l = sqrtf(v3[0] * v3[0] + v3[1] * v3[1] + v3[2] * v3[2]); if (l < 1e-3f) l = 1;
        float v = sp * frnd(0.5f, 1.2f);
        for (int k = 0; k < 3; k++) q.vel[k] = v3[k] / l * v;
        q.size = size * frnd(0.75f, 1.25f); q.grow = grow; q.rot = frnd(0, 6.28f); q.rotV = frnd(-4, 4);
        q.life = q.maxLife = life * frnd(0.8f, 1.2f);
        q.col[0] = r; q.col[1] = g; q.col[2] = b; q.alpha = a; q.grav = grav; q.drag = drag;
        q.tex = (uint8_t)tex; q.frame = (uint8_t)frame; q.add = 0;
        addPart(q);
    };
    // облачко попадания (p_blood_hit_1, 4x4 кадра — берём ранние, где брызги крупнее) и капли (p_splat_blood_2: splat2)
    P(18, rand() % 4, kind ? 0.5f : 0.35f, 0.4f, 0.4f, 0.4f, 0.3f, 0, 0, 2.f, BR, BG, BB, 0.9f);
    int drops = kind == 0 ? 4 : kind == 1 ? 10 : 16;
    for (int i = 0; i < drops; i++) P(16, rand() % 4, kind ? 0.28f : 0.2f, 0.25f, 0.5f, kind ? 4.f : 2.5f, 0.6f, 0.2f, 5.f, 0.5f, BR, BG, BB, 0.95f);
    if (kind >= 1) {
        // струя из обрубка (p_blood_stream, speed 3..5) и длинные брызги (splat_blood_long)
        for (int i = 0; i < 6; i++) P(17, rand() % 4, 0.22f, 0.15f, 0.45f, 4.5f, 0.25f, 0.4f, 9.f, 0.2f, BR, BG, BB, 1.f);
        for (int i = 0; i < 3; i++) P(22, rand() % 4, 0.45f, 0.3f, 0.5f, 3.f, 0.5f, 0.2f, 4.f, 1.f, BR, BG, BB, 0.9f);
        // куски мяса (p_gore_pieces: blood_gore_pieces 2x2, colorBase -7111556, acceleration -8, разлёт во все стороны)
        int pieces = kind == 1 ? 8 : 18;
        for (int i = 0; i < pieces; i++) P(15, rand() % 4, kind == 1 ? 0.07f : 0.09f, 0, 1.4f, kind == 1 ? 3.5f : 6.f, 1.0f, 0.6f, 8.f, 0.3f, 0.58f, 0.49f, 0.49f, 1.f);
        // мелкая взвесь (splat3)
        P(19, 0, 0.35f, 0.7f, 0.8f, 0.6f, 0.4f, 0.2f, 0, 1.5f, BR * 0.8f, BG, BB, 0.6f);
    }
    // следы на стенах и полу (CollisionDecal decals/decal_blood_1, _2)
    int rays = kind == 0 ? 1 : kind == 1 ? 3 : 6;
    for (int i = 0; i < rays; i++) {
        if (kind == 0 && frand() > 0.45f) break;
        float rd[3] = {d[0] + frnd(-0.6f, 0.6f), d[1] + frnd(-0.6f, 0.6f), d[2] + frnd(-0.8f, 0.2f) - (i % 2 ? 0.8f : 0.f)};
        float l = sqrtf(rd[0] * rd[0] + rd[1] * rd[1] + rd[2] * rd[2]); if (l < 1e-3f) continue;
        for (float& x : rd) x /= l;
        float t;
        if (lvl.col.raycast(p, rd, kind == 2 ? 6.f : 4.f, t)) {
            float hp[3] = {p[0] + rd[0] * t, p[1] + rd[1] * t, p[2] + rd[2] * t};
            addDecal(hp, lvl.col.hitN, frnd(0.5f, 1.1f) * (kind == 2 ? 1.4f : 1.f), 20 + rand() % 2, 1.f);
        }
    }
}

void Game::oilHit(Level& lvl, const Enemy& e, const float* p) {
    const EnemyDef& df = defs[e.def];
    float size = 1.5f, prob = 0.5f, range = 4.f;
    if (df.sfx == 1) { size = frnd(3.f, 4.f); prob = 0.25f; range = 12.f; }
    else if (df.sfx >= 2) { size = frnd(1.5f, 2.2f); prob = 0.35f; range = 6.f; }
    const float* d = e.hitDir;
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 0.5f) return;
    int nd = df.sfx == 1 ? 6 : 4;
    for (int i = 0; i < nd; i++) {
        Particle q; memcpy(q.pos, p, 12);
        float v = frnd(2.f, 5.f);
        q.vel[0] = d[0] * v + frnd(-1.2f, 1.2f); q.vel[1] = d[1] * v + frnd(-1.2f, 1.2f); q.vel[2] = d[2] * v + frnd(0.f, 2.f);
        q.size = frnd(0.04f, 0.09f); q.grow = 0.06f; q.rot = frnd(0, 6.28f); q.rotV = frnd(-2, 2);
        q.life = q.maxLife = frnd(0.4f, 0.7f);
        q.col[0] = 0.05f; q.col[1] = 0.045f; q.col[2] = 0.035f; q.alpha = 0.95f; q.grav = 12.f; q.drag = 0.6f;
        q.tex = 3; q.frame = (uint8_t)(rand() % 4); q.add = 0;
        addPart(q);
    }
    if (frand() >= prob) return;
    float t;
    if (lvl.col.raycast(p, d, range, t)) {
        float hp[3] = {p[0] + d[0] * t, p[1] + d[1] * t, p[2] + d[2] * t};
        addDecal(hp, lvl.col.hitN, size, 12 + rand() % 2, 1.f);
    }
}

// лужа масла под погибшим роботом (fx_gorilla_death_exp: p_splat_oil_fake, decal_oil 3..4 м)
// попадание по машине: сноп искр от металла, брызги и капли масла, на земле под машиной — масляное пятно
void Game::carHit(Level& lvl, PhysObj& o, const float* p, const float* n) {
    auto P = [&](int tex, int frame, bool add, float size, float grow, float life, float sp, float spread, float grav, float drag,
                 float r, float g, float b, float a) {
        Particle q; memcpy(q.pos, p, 12);
        float d[3];
        for (int k = 0; k < 3; k++) d[k] = n[k] + frnd(-spread, spread);
        d[2] += 0.25f;
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1e-3f) l = 1;
        float v = sp * frnd(0.5f, 1.2f);
        for (int k = 0; k < 3; k++) { q.vel[k] = d[k] / l * v; q.pos[k] += n[k] * 0.04f; }
        q.size = size; q.grow = grow; q.rot = frnd(0, 6.28f); q.rotV = frnd(-3, 3); q.life = q.maxLife = life * frnd(0.7f, 1.3f);
        q.col[0] = r; q.col[1] = g; q.col[2] = b; q.alpha = a; q.grav = grav; q.drag = drag;
        q.tex = (uint8_t)tex; q.frame = (uint8_t)frame; q.add = add ? 1 : 0;
        addPart(q);
    };
    for (int i = 0; i < 10; i++) P(0, 0, true, 0.03f, -0.015f, 0.45f, 9.f, 1.0f, 14.f, 0.8f, 2.4f, 1.7f, 0.7f, 1.f);   // искры
    P(2, rand() % 9, true, 0.14f, 0.3f, 0.06f, 0.2f, 0.2f, 0, 0, 2.0f, 1.5f, 0.8f, 1.f);                                 // вспышка
    int drops = 3 + rand() % 3;
    for (int i = 0; i < drops; i++) P(5, rand() % 25, false, 0.03f, 0.f, 1.1f, 2.5f, 0.7f, 12.f, 0.3f, 0.05f, 0.04f, 0.03f, 1.f);   // масло
    P(3, rand() % 4, false, 0.1f, 0.35f, 0.6f, 0.5f, 0.4f, -0.2f, 2.f, 0.12f, 0.11f, 0.1f, 0.45f);                        // тёмный дымок
    if (frand() < 0.35f) {   // натекает под машину
        float q[3] = {p[0] + frnd(-0.3f, 0.3f), p[1] + frnd(-0.3f, 0.3f), std::max(p[2] - 0.2f, o.pos[2])};
        oilPool(lvl, q, frnd(0.25f, 0.5f));
    }
}

void Game::oilPool(Level& lvl, const float* p, float size) {
    float o[3] = {p[0], p[1], p[2] + 0.6f}, dn[3] = {0, 0, -1}, t;
    if (lvl.col.raycast(o, dn, 3.f, t)) {
        float hp[3] = {o[0], o[1], o[2] - t};
        addDecal(hp, lvl.col.hitN, size * frnd(0.8f, 1.2f), 12 + rand() % 3, 1.f);
    }
}

// lightning (beam barrier — розовые лучевые перегородки, молнии у электрических предметов): лента вдоль отрезков Verts
// лицом к камере, жилы lightningsNumber с изломами segmentMaxMoveDist, шары fx_barrier_ball на концах
void Game::drawBeams(const float* cam, const float* R, const float* U) {
    const float tt = fxClock;
    if (!arcs.empty()) {   // молнии электрических предметов: sprites/Beam_lightning_gun (_weak — в окружение)
        auto tx = [&](const char* n) { auto it = beamTex.find(n); if (it == beamTex.end()) it = beamTex.emplace(n, loadTex(*arch, n)).first; return it->second; };
        GLuint t0 = tx("Beam_lightning_gun"), t1 = tx("Beam_lightning_gun_weak");
        for (auto& A : arcs) {
            GLuint tex = A.env ? (t1 ? t1 : t0) : t0;
            float d[3] = {A.b[0] - A.a[0], A.b[1] - A.a[1], A.b[2] - A.a[2]};
            float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (L < 0.05f) continue;
            int segs = std::min(fxHigh ? 28 : 14, std::max(3, (int)(L / 0.52f)));
            float al = std::min(1.f, A.life / A.maxLife * 2.f);
            float prev[3]; memcpy(prev, A.a, 12);
            // У каждой дуги своя фаза. Между импульсами изгиб меняется непрерывно.
            float phase = (A.maxLife - A.life) * 24.f + float(A.seed & 255) / 256.f;
            unsigned h = (unsigned)A.seed * 2654435761u + (unsigned)phase * 19349663u;
            unsigned next = h + 19349663u;
            float mix = phase - floorf(phase);
            mix = mix * mix * (3.f - 2.f * mix);
            al *= 0.86f + 0.14f * cosf(phase * 5.f);
            for (int q = 1; q <= segs; q++) {
                float f = (float)q / segs, cur[3];
                for (int k = 0; k < 3; k++) cur[k] = A.a[k] + d[k] * f;
                if (q < segs) for (int k = 0; k < 3; k++) {
                    h = h * 1103515245u + 12345u;
                    next = next * 1103515245u + 12345u;
                    float offset = ((h >> 8) & 1023) * (1.f - mix) + ((next >> 8) & 1023) * mix;
                    cur[k] += (offset / 511.5f - 1.f) * std::min(0.43f, L * 0.09f) * (0.35f + 2.6f*f*(1.f-f));
                }
                float sd[3] = {cur[0] - prev[0], cur[1] - prev[1], cur[2] - prev[2]}, c[3], v[3];
                for (int k = 0; k < 3; k++) { c[k] = (cur[k] + prev[k]) * 0.5f; v[k] = c[k] - cam[k]; }
                float w[3] = {sd[1] * v[2] - sd[2] * v[1], sd[2] * v[0] - sd[0] * v[2], sd[0] * v[1] - sd[1] * v[0]};
                float wl = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
                if (wl > 1e-6f) {
                    float hw = A.env ? 0.085f : 0.15f;
                    float ax[3] = {sd[0] * 0.5f, sd[1] * 0.5f, sd[2] * 0.5f}, ay[3] = {w[0] / wl * hw, w[1] / wl * hw, w[2] / wl * hw};
                    fxQuad(c, ax, ay, tex ? tex : arcCore, 0.24f, 0.6f, 1.35f, al * 0.62f);
                    for (int k = 0; k < 3; ++k) { ax[k] *= 1.09f; ay[k] *= 0.23f; }
                    fxQuad(c, ax, ay, arcCore, 0.73f, 0.91f, 1.18f, al * (A.env ? 0.65f : 0.92f));
                }
                memcpy(prev, cur, 12);
            }
        }
    }
    if (!wld) return;
    for (auto& E : wld->ents) {
        if (E.bpts.empty() || !E.active || E.destroyed || !E.visible) continue;
        float dx = E.m[12] - cam[0], dy = E.m[13] - cam[1];
        if (dx * dx + dy * dy > 70.f * 70.f) continue;
        auto it = beamTex.find(E.btex);
        if (it == beamTex.end()) { std::string n = E.btex; size_t sl = n.find_last_of("\\/"); if (sl != std::string::npos) n = n.substr(sl + 1); it = beamTex.emplace(E.btex, loadTex(*arch, n)).first; }
        GLuint tex = it->second;
        const bool barrier=E.fieldRay();
        if (!tex && barrier) tex=wfxTex[0];
        if (!tex) continue;
        bool bw = E.btex.find("_bw") != std::string::npos;
        float cr = bw ? 1.0f : 1.4f, cg = bw ? 0.35f : 1.4f, cb = bw ? 0.55f : 1.4f;
        size_t n = E.bpts.size() / 3;
        std::vector<float> P(3 * n);
        for (size_t i = 0; i < n; i++) {
            const float* l = &E.bpts[3 * i];
            for (int k = 0; k < 3; k++) P[3 * i + k] = E.m[12 + k] + E.m[k] * l[0] + E.m[4 + k] * l[1] + E.m[8 + k] * l[2];
        }
        for (int s = 0; s < E.bn; s++) {
            float flick = 0.75f + 0.25f * sinf(tt * (13.f + s * 7.f) + (float)(&E - wld->ents.data()));
            for (size_t i = 0; i + 1 < n; i++) {
                float a[3], b[3];
                memcpy(a, &P[3 * i], 12); memcpy(b, &P[3 * i + 3], 12);
                float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (L < 1e-3f) continue;
                int segs = E.bjit > 0.01f ? std::max(1, (int)(L / 0.5f)) : 1;
                float prev[3]; memcpy(prev, a, 12);
                for (int q = 1; q <= segs; q++) {
                    float f = (float)q / segs, cur[3];
                    for (int k = 0; k < 3; k++) cur[k] = a[k] + d[k] * f;
                    if (q < segs && E.bjit > 0.01f) {   // излом молнии, меняется ~15 раз в секунду
                        unsigned h = (unsigned)(q * 73856093u ^ (unsigned)(tt * 15.f) * 19349663u ^ (unsigned)s * 83492791u ^ (unsigned)i * 2654435761u);
                        for (int k = 0; k < 3; k++) { h = h * 1103515245u + 12345u; cur[k] += (((h >> 8) & 1023) / 511.5f - 1.f) * E.bjit * 0.5f; }
                    }
                    float sd[3] = {cur[0] - prev[0], cur[1] - prev[1], cur[2] - prev[2]}, c[3], v[3];
                    for (int k = 0; k < 3; k++) { c[k] = (cur[k] + prev[k]) * 0.5f; v[k] = c[k] - cam[k]; }
                    float w[3] = {sd[1] * v[2] - sd[2] * v[1], sd[2] * v[0] - sd[0] * v[2], sd[0] * v[1] - sd[1] * v[0]};
                    float wl = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
                    if (wl < 1e-6f) { memcpy(prev, cur, 12); continue; }
                    float hw = E.bw * 0.5f * (s ? 0.7f : 1.f);
                    float ax[3] = {sd[0] * 0.5f, sd[1] * 0.5f, sd[2] * 0.5f}, ay[3] = {w[0] / wl * hw, w[1] / wl * hw, w[2] / wl * hw};
                    if (barrier) {
                        const float pulse = .85f + .15f*sinf(tt*5.f + E.m[14]*3.f);
                        if (!s && fxHigh) {
                            float halo[3]={ay[0]*2.7f,ay[1]*2.7f,ay[2]*2.7f};
                            fxQuad(c,ax,halo,tex,1.f,.08f,.23f,.27f*pulse);
                        }
                        fxQuad(c,ax,ay,tex,1.8f*pulse,.32f*pulse,.6f*pulse,.96f);
                        if (!s) {
                            for (float& x : ay) x *= .29f;
                            fxQuad(c,ax,ay,tex,1.9f,1.1f,1.25f,.85f);
                        }
                    } else fxQuad(c, ax, ay, tex, cr * flick, cg * flick, cb * flick, 0.9f);
                    memcpy(prev, cur, 12);
                }
            }
        }
        if (E.bfx && wfxTex[0]) {   // fx_barrier_ball: шары на концах
            for (size_t i : {(size_t)0, n - 1}) {
                float h = 0.16f + 0.03f * sinf(tt * 20.f + i), ax[3], ay[3];
                for (int k = 0; k < 3; k++) { ax[k] = R[k] * h; ay[k] = U[k] * h; }
                fxQuad(&P[3 * i], ax, ay, wfxTex[0], cr * 2.f, cg * 2.f, cb * 2.f, 1.f);
            }
        }
    }
}

// летун levi: AirSpeed 22/20, AirAcceleration ~19 — кружит вокруг игрока на высоте 3.5–6.5 м, держит дистанцию
// (стрелок ближе, ракетчик дальше), стреляет очередями; при гибели (levi_death_corkscrew) падает штопором и взрывается
void Game::updateFlyer(Level& lvl, Enemy& e, const EnemyDef& df, const float* eye, float dt) {
    const Collision& col = lvl.col;
    float* p = e.body.pos; float* v = e.body.vel;
    float c[3] = {p[0], p[1], p[2] + df.height * 0.5f};
    if (e.state == 4) {
        if (e.gone) return;
        v[2] -= 14.f * dt;
        e.spin += dt * 9.f; e.yaw += dt * 7.f;
        for (int k = 0; k < 3; k++) p[k] += v[k] * dt;
        if (rand() % 3 == 0) { float n[3] = {0, 0, 1}; spawnImpact(c, n, false, true); }
        float n[3], cc[3] = {c[0], c[1], c[2]}, gz, gn;
        bool hit = col.pushSphere(cc, 0.9f, n) || (col.groundBelow(p[0], p[1], p[2] + 1.f, p[2] - 1.f, gz, gn) && p[2] <= gz + 0.2f) || e.st > 6.f;
        if (hit) {   // fx_levi_explosion: взрыв, обломки
            e.gone = true;
            LOGI("levi: %s разбился у %.1f %.1f %.1f через %.1f с", df.name, p[0], p[1], p[2], e.st);
            if (sLeviBoom.ok()) at(sLeviBoom, c, 1.f, 80); else at(snd.explRocket, c, 1.f, 80);
            explode(lvl, c, 60.f / DMG, 4.f, 1.8f, 0.9f, 0.35f, 25.f, 200.f);
        }
        return;
    }
    float dx = eye[0] - c[0], dy = eye[1] - c[1], dz = eye[2] - c[2];
    float dist = sqrtf(dx * dx + dy * dy + dz * dz), hd = sqrtf(dx * dx + dy * dy);
    e.seeT -= dt;
    if (e.seeT <= 0 && dist < 60.f) {
        e.seeT = 0.25f + frand() * 0.1f;
        float d[3] = {dx / dist, dy / dist, dz / dist}, t;
        e.sees = !col.raycast(c, d, dist, t);
    }
    if (e.state == 0) {
        if ((e.sees && dist < 45.f) || dist < 25.f) {
            e.state = 1; e.st = 0; setAnim(e, df.run, true);
            at(sLeviEngine.ok() ? sLeviEngine : snd.none, c, 0.9f, 50);
        }
        return;
    }
    // куда лететь: точка на окружности вокруг игрока
    bool gunner = df.shot != 3;
    float R = gunner ? 13.f : 19.f;
    e.orbit += e.orbitDir * dt * (gunner ? 0.45f : 0.3f);
    if (frand() < dt * 0.15f) e.orbitDir = -e.orbitDir;
    float base = atan2f(-dy, -dx);   // с какой стороны от игрока он сейчас
    float a = base + angDiff(e.orbit, base) * 0.15f + e.orbitDir * 0.35f;
    {   // потолок: держаться в метре под ним
        float top[3] = {p[0], p[1], p[2] + df.height}, up[3] = {0, 0, 1}, t;
        if (col.raycast(top, up, 1.5f, t)) e.alt = std::max(-0.6f, e.alt - dt * 3.f);
        else if (e.alt < 0.8f) e.alt += dt * 0.5f;
    }
    float tgt[3] = {eye[0] + cosf(a) * R, eye[1] + sinf(a) * R, eye[2] - 1.2f + e.alt};
    float w[3] = {tgt[0] - p[0], tgt[1] - p[1], tgt[2] - p[2]};
    float wl = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    float sp = std::min(gunner ? 11.f : 10.f, wl * 1.5f);
    float acc = std::min(1.f, dt * 2.5f);
    for (int k = 0; k < 3; k++) v[k] += ((wl > 0.01f ? w[k] / wl * sp : 0) - v[k]) * acc;
    if (e.state == 3) { if (e.st > 0.5f) { e.state = 1; e.st = 0; setAnim(e, df.run, true); } }   // уклон (dodge)
    for (int k = 0; k < 3; k++) p[k] += v[k] * dt;
    {   // стены и пол: скольжение
        float cc[3] = {p[0], p[1], p[2] + df.height * 0.5f}, n[3];
        if (col.pushSphere(cc, df.radius, n)) {
            p[0] = cc[0]; p[1] = cc[1]; p[2] = cc[2] - df.height * 0.5f;
            float vn = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
            if (vn < 0) for (int k = 0; k < 3; k++) v[k] -= vn * n[k];
            if (n[2] < -0.5f) e.alt = std::max(-0.6f, e.alt - 0.5f);
        }
        float gz, gn;
        if (col.groundBelow(p[0], p[1], p[2] + 1.f, p[2] - 3.f, gz, gn) && p[2] < gz + 0.6f) { p[2] = gz + 0.6f; if (v[2] < 0) v[2] = 0; }
    }
    float want = atan2f(dy, dx);
    e.yaw += std::max(-3.f * dt, std::min(3.f * dt, angDiff(want, e.yaw)));
    float hs = sqrtf(v[0] * v[0] + v[1] * v[1]);
    const char* an = hs > 4.f ? df.run : df.idle;
    if (e.state == 1 && e.anim != an) setAnim(e, an, true);
    // стрельба
    if (e.state == 1) {
        e.shotT -= dt;
        if (e.sees && dist < df.fireDist && e.shotT <= 0 && fabsf(angDiff(want, e.yaw)) < 0.5f) { e.state = 5; e.st = 0; e.burstLeft = df.burst; e.nextShot = 0.2f; }
    } else if (e.state == 5) {
        e.nextShot -= dt;
        if (e.burstLeft > 0 && e.nextShot <= 0) {
            float tg[3] = {eye[0], eye[1], eye[2] - 0.3f};
            if (e.sees) enemyFire(e, df, tg, col);
            e.burstLeft--;
            e.nextShot = gunner ? 0.2f : 0.75f * (0.5f + frand());
        }
        if (e.burstLeft <= 0) { e.state = 1; e.st = 0; e.shotT = df.fireCd * (0.8f + frand() * 0.4f); }
    }
    (void)hd;
}

// кнопка в оригинале «Unsafe» (экран button_locked), пока в зоне не перебиты враги — нажать нельзя
void Game::lockButtons(World& w) const {
    for (auto& E : w.ents) {
        if (E.kind != Ent::Button) continue;
        bool lk = false;
        if (E.active && !E.used && !E.destroyed && !E.ignoreUnsafe)
            for (auto& en : enemies) {
                if (en.state == 0 || en.state == 4 || en.hp <= 0 || defs[en.def].neutral) continue;
                float dx = en.body.pos[0] - E.m[12], dy = en.body.pos[1] - E.m[13], dz = en.body.pos[2] - E.m[14];
                if (dx * dx + dy * dy + dz * dz < 30.f * 30.f) { lk = true; break; }
            }
        E.locked = lk;
    }
}

// =====================================================================================================
// Катана в обычной версии: w1_sword_energetic (AnimationSet "Katana"). Клипы тела героя animations/sword/top_*:
// достать (mount1), покой/бег, замах (_start) -> удержание с зарядом (_loop) -> удар (_cut) -> возврат (_back/_stop).
// Урон — DirectDamage 30 в окне sword_swing_start..sword_swing_end клипа удара; заряд до x2 за 1 с
// (f = -A t^2 + B t + 1, A = V/T^2, B = 2V/T, V = 1). Направление — по движению мыши при нажатии,
// иначе случайное, не повторяя прошлое (SimilarAnimation).
// =====================================================================================================
static const char* KDIR[8] = {"d", "r", "l", "u", "dr", "dl", "ul", "ur"};
static const float KDV[8][2] = {{0,-1},{1,0},{-1,0},{0,1},{.7f,-.7f},{-.7f,-.7f},{-.7f,.7f},{.7f,.7f}};   // направление удара на экране (x вправо, y вверх)
static const float CAM_ATT_K[16] = {0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0.03f, 0.1f, 0, 1};

void Game::loadKClip(const Archives& A, KClip& k, const std::string& name) {
    k.c = bodyModel.clip(A, "sword/" + name);
    k.len = k.c ? clipLen(k.c) : 0.5f;
    std::vector<uint8_t> d;
    if (!k.c || !A.read(bodyModel.dir + "animations/sword/" + name + ".nut", d)) return;
    std::string s(d.begin(), d.end());
    auto snd = [&](std::string path) {
        std::string last = path.substr(path.rfind('/') + 1);
        for (auto& ch : last) ch = (char)tolower(ch);
        if (last == "rmb_prepare") last = "rmb_prepare_to_punch";
        else if (last == "clean_sword") last = "samurai_clean_sword";
        else if (last == "show") last = "show_samurai_sword";
        else if (last == "hide") last = "hide_samurai_sword";
        else if (last == "swish") last = "swish_samurai_sword";
        Sfx f;
        for (const char* bank : {"player_upd", "player_comp", "player"}) { f.v = lib.group(bank, last); if (f.ok()) break; }
        return f;
    };
    // события: участок текста до каждого "time = "
    size_t from = 0, p = 0;
    while ((p = s.find("time = ", p)) != std::string::npos) {
        std::string seg = s.substr(from, p - from);
        float t = (float)atof(s.c_str() + p + 7);
        size_t q;
        if ((q = seg.find("Sound = @\"")) != std::string::npos) {
            size_t e = seg.find('"', q + 10);
            GunEv g; g.t = t; g.s = snd(seg.substr(q + 10, e - q - 10)); if (g.s.ok()) k.ev.push_back(g);
        }
        if (seg.find("swing_start\"") != std::string::npos) k.swS = t;
        if (seg.find("swing_endDamage\"") != std::string::npos) k.swE = t;
        else if (seg.find("swing_end\"") != std::string::npos && k.swE < 0) k.swE = t;
        if (seg.find("KatanaSwish") != std::string::npos) k.swish = t;
        p += 7; from = p;
    }
}

void Game::initKatana(const Archives& A) {
    kReady = false;
    if (!bodyOk || !swordOk || boneHead < 0 || boneHand < 0) return;
    loadKClip(A, kIdle, "top_idle_stand_sword");
    loadKClip(A, kRun, "top_run_stand_0_sword");
    loadKClip(A, kMount, "top_idle_stand_sword_mount1");
    loadKClip(A, kReload, "top_idle_stand_sword_reload1");
    for (int i = 0; i < 8; i++) {
        std::string b = std::string("top_sword_") + KDIR[i] + "_attack1_";
        loadKClip(A, kStart[i], b + "start"); loadKClip(A, kLoop[i], b + "loop"); loadKClip(A, kCut[i], b + "cut");
        loadKClip(A, kStop[i], b + "stop"); loadKClip(A, kBack[i], b + "back");
        if (kCut[i].swS < 0) kCut[i].swS = 0.1f;
        if (kCut[i].swE < 0) kCut[i].swE = kCut[i].len * 0.6f;
    }
    loadKClip(A, kFast[0], "top_sword_fast_cut1"); loadKClip(A, kFast[1], "top_sword_fast_cut2");
    auto S = [&](const char* bank, const char* prefix) { Sfx f; f.v = lib.group(bank, prefix); return f; };
    kShow = S("player_upd", "show_samurai_sword");
    kSwish = S("player_upd", "swish_samurai_sword");
    kSwishE = S("player_upd", "swish_light_sabre");
    kHitFlesh = S("player_upd", "hit_samurai_sword");
    kImpMetal = S("player_upd", "sword_impact_metal");
    kImpStone = S("player_upd", "sword_impact_default");
    if (const char* ax = getenv("HR_KAX")) {   // отладка осей: "+x+y+z" — какая ось крепления камеры идёт вправо, вперёд, вверх
        float K[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0}; int r = 0;
        for (const char* c = ax; *c && r < 3; c++) {
            float sg = 1; if (*c == '-' || *c == '+') { sg = *c == '-' ? -1.f : 1.f; c++; }
            if (*c >= 'x' && *c <= 'z') { K[r * 3 + (*c - 'x')] = sg; r++; }
        }
        if (r == 3) memcpy(kAx, K, sizeof(K));
    }
    for (int i = 0; i < 8; i++) LOGI("katana cut %s: len %.3f swing %.3f..%.3f swish %.3f; start %.3f stop %.3f back %.3f", KDIR[i], kCut[i].len, kCut[i].swS, kCut[i].swE, kCut[i].swish, kStart[i].len, kStop[i].len, kBack[i].len);
    for (const KClip* q : {&kIdle, &kMount, &kStart[0], &kLoop[0], &kCut[0], &kBack[0], &kFast[0]})
        if (q->c) LOGI("katana clip %s: frames %d dur %.3f frameDur %.4f len %.3f", q->c->name.c_str(), q->c->frames, q->c->duration, q->c->frameDur, q->len);
    // клипы удара (0.43 с) в оригинале идут медленнее: события замаха в их .nut — в реальном времени, до 0.6–0.76 с
    if (const char* r = getenv("HR_KCUT")) kCutRate = std::max(0.1f, (float)atof(r));
    if (const char* r = getenv("HR_KSPD")) kCutSpeed = std::max(0.1f, (float)atof(r));
    if (const char* r = getenv("HR_KSTS")) kStartSpeed = std::max(0.1f, (float)atof(r));
    LOGI("katana cut rate %.3f (HR_KCUT %s)", kCutRate, getenv("HR_KCUT") ? getenv("HR_KCUT") : "-");
    kReady = kIdle.c && kCut[0].c;
    int nc = 0; for (int i = 0; i < 8; i++) nc += kCut[i].c ? 1 : 0;
    LOGI("katana: idle %s run %s mount %s, cuts %d, cut d window %.2f..%.2f swish %.2f",
         kIdle.c ? "ok" : "-", kRun.c ? "ok" : "-", kMount.c ? "ok" : "-", nc, kCut[0].swS, kCut[0].swE, kCut[0].swish);
    if (kIdle.c) {   // оси camera_attachment в позе покоя — для проверки
        kIdle.c->sample(0, true, bodyModel.sk, pose);
        skinPalette(bodyModel.sk, pose, kWorld, kPal);
        float C[16], Ci[16]; mat4Mul(&kWorld[16 * boneHead], CAM_ATT_K, C); mat4Inverse(C, Ci);
        const float* H = &kWorld[16 * boneHand];
        float hl[3]; for (int q = 0; q < 3; q++) hl[q] = Ci[q] * H[12] + Ci[4 + q] * H[13] + Ci[8 + q] * H[14] + Ci[12 + q];
        LOGI("katana cam: X(%.2f %.2f %.2f) Y(%.2f %.2f %.2f) Z(%.2f %.2f %.2f) P(%.2f %.2f %.2f); hand in cam (%.2f %.2f %.2f)",
             C[0], C[1], C[2], C[4], C[5], C[6], C[8], C[9], C[10], C[12], C[13], C[14], hl[0], hl[1], hl[2]);
    }
}

void Game::kSet(int st, float t) {
    static double clk = 0; (void)clk;
    if (getenv("HR_KLOG")) LOGI("katana state %d -> %d (kT was %.3f, dir %d, rate %.3f)", kState, st, kT, kDir, kCutRate);
    kState = st; kT = t; kPrevT = t - 1e-4f;
}

const Game::KClip* Game::kClipNow(bool& loop) const {
    loop = false;
    switch (kState) {
        case 1: return &kMount;
        case 2: return &kStart[kDir];
        case 3: loop = true; return kLoop[kDir].c ? &kLoop[kDir] : &kStart[kDir];
        case 4: return &kCut[kDir];
        case 5: return kBack[kDir].c ? &kBack[kDir] : &kStop[kDir];
        case 6: return &kReload;
        default: loop = true; return kSpeed > 2.5f && kRun.c ? &kRun : &kIdle;
    }
}

void Game::selectKatana() {
    if (vr || !slotThreeAvailable() || !kReady || katana) return;
    stopSounds();
    katana = true; kSet(kMount.c ? 1 : 0); kIdleT = 0; kCharge = 0; kFirePrev = true;
    kCur = nullptr; kLast.clear(); kBlend = 1;
    switchT = 0; modeShowT = 0;
    if (mix && kShow.ok()) mix->play(kShow.pick(), 0.7f);
}

void Game::cycleWeapon() {
    if (katana) selectWeapon(0);
    else if (curGun == 0 && gunsOk[1]) selectWeapon(1);
    else if (slotThreeAvailable() && kReady && !vr) selectKatana();
    else selectWeapon(1 - curGun);
}

void Game::updateKatana(Level& lvl, const Player& pl, const float* eye, const float* fwd, bool fire, float dt) {
    kSpeed = pl.onGround ? sqrtf(pl.vel[0] * pl.vel[0] + pl.vel[1] * pl.vel[1]) : 0.f;
    {   // движение взгляда (рад): затухает за ~0.15 с
        float yaw = atan2f(fwd[1], fwd[0]), pitch = asinf(std::max(-1.f, std::min(1.f, fwd[2])));
        if (kPrevYaw > 1e8f) { kPrevYaw = yaw; kPrevPitch = pitch; }
        float dy = yaw - kPrevYaw; while (dy > 3.14159f) dy -= 6.28318f; while (dy < -3.14159f) dy += 6.28318f;
        float dk = expf(-dt * 7.f);
        kLook[0] = kLook[0] * dk + dy; kLook[1] = kLook[1] * dk + (pitch - kPrevPitch);
        kPrevYaw = yaw; kPrevPitch = pitch;
    }
    bool press = fire && !kFirePrev;
    kFirePrev = fire;
    kT += dt * (kState == 4 ? kCutSpeed : kState == 2 ? kStartSpeed : 1.f); kIdleT += dt;   // удар: всё (клип+события) в kCutSpeed раз быстрее
    if (getenv("HR_KLOG") && fire != kFirePrevLog) { LOGI("katana fire %d dt %.4f", (int)fire, dt); kFirePrevLog = fire; }
    bool loop; const KClip* k = kClipNow(loop);
    auto pickDir = [&]() {
        float dy = kLook[0], dp = kLook[1], ay = fabsf(dy), ap = fabsf(dp);
        int d = -1;
        if (ay > 0.02f || ap > 0.02f) {
            bool h = ay > 0.02f && ay > ap * 0.45f, v = ap > 0.02f && ap > ay * 0.45f;
            bool right = dy < 0, up = dp > 0;   // рыскание растёт влево: dy < 0 — мышь вправо (AttackR)
            if (h && v) d = up ? (right ? 7 : 6) : (right ? 4 : 5);
            else if (h) d = right ? 1 : 2;
            else d = up ? 3 : 0;
        }
        if (d < 0 || d == kLastDir) {   // случайное, не то же, что в прошлый раз
            int n = 0, c[8]; for (int i = 0; i < 8; i++) if (i != kLastDir && kCut[i].c) c[n++] = i;
            if (d < 0 || frand() < 0.7f) d = n ? c[rand() % n] : 0;
        }
        if (!kCut[d].c) d = 0;
        kDir = d; kLastDir = d;
    };
    auto startAttack = [&]() {
        pickDir(); kCharge = 0; kBonus = 1; kIdleT = 0; kHitE.clear();
        kSet(kStart[kDir].c ? 2 : 4);
    };
    auto startCut = [&]() {
        float t = std::min(kCharge, 1.f);
        kBonus = -t * t + 2.f * t + 1.f;   // V = 1 (x2 при полном заряде), T = 1 с
        kHitE.assign(enemies.size() + 1, 0); kHitP.assign(phys.size() + 1, 0);
        kWallDone = false; kSwished = false;
        kSet(4);
    };
    switch (kState) {
        case 1: if (kT >= k->len) kSet(0); else if (press && kT > k->len * 0.6f) startAttack(); break;
        case 0: case 6:
            if (press || (fire && kState == 0)) startAttack();
            else if (kState == 6 && kT >= k->len) { kSet(0); kIdleT = 0; }
            else if (kState == 0 && kIdleT > 9.f && kReload.c && kSpeed < 0.5f) { kSet(6); kIdleT = 0; }
            break;
        case 2:
            if (kT >= k->len) {
                if (fire && kLoop[kDir].c) { kSet(3); kCharge = 0; }
                else startCut();
            }
            break;
        case 3: kCharge += dt; if (!fire) startCut(); break;
        case 5: if (kT >= k->len) kSet(0); else if (press) startAttack(); break;
    }
    if (kState == 4 && kHitE.empty()) startCut();
    k = kClipNow(loop);
    // звуки событий клипа
    if (mix && k && !loop) for (auto& e : k->ev) if (e.t > kPrevT && e.t <= kT) mix->play(e.s.pick(), 0.6f);
    if (kState == 4) {
        const KClip& c = kCut[kDir];
        if (!kSwished && kT >= (c.swish >= 0 ? c.swish : c.swS)) {
            kSwished = true;
            { kKickD[0] = KDV[kDir][0]; kKickD[1] = KDV[kDir][1]; kKickT = 0; kKickA = 0.11f + 0.1f * (kBonus - 1.f); }
            shake = std::max(shake, 0.22f + 0.18f * (kBonus - 1.f)); vibMs = std::max(vibMs, 35); vibAmp = std::max(vibAmp, 90);   // рывок камеры на взмахе
            if (mix && kSwish.ok()) mix->play(kSwish.pick(), 0.6f, 0, false, 0.95f + 0.1f * frand());
            if (mix && kSwishE.ok()) mix->play(kSwishE.pick(), 0.4f + 0.15f * (kBonus - 1.f));
        }
        if (kT >= c.swS && kT <= c.swE + 0.03f) {   // окно урона: конус перед глазом, BangRange 3 м
            float dmg = 30.f * DMG * kBonus;
            bool any = false;
            if (kHitE.size() < enemies.size()) kHitE.resize(enemies.size(), 0);
            for (size_t i = 0; i < enemies.size(); i++) {
                Enemy& e = enemies[i];
                if (kHitE[i] || e.state == 4 || e.gone) continue;
                const EnemyDef& df = defs[e.def];
                float c3[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + df.height * 0.5f};
                float v[3] = {c3[0] - eye[0], c3[1] - eye[1], c3[2] - eye[2]};
                float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                float reach = 2.6f + std::max(df.radius, 0.3f);
                if (l > reach + df.height * 0.3f || l < 1e-3f) continue;
                float hl = sqrtf(v[0] * v[0] + v[1] * v[1]), fl = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1]);
                float ch = hl > 1e-3f && fl > 1e-3f ? (v[0] * fwd[0] + v[1] * fwd[1]) / (hl * fl) : 1.f;
                if (l > 1.2f && ch < 0.55f) continue;
                float dz = c3[2] - eye[2]; if (dz > 2.2f || dz < -2.5f) continue;
                float o3[3] = {eye[0], eye[1], eye[2]}, dn[3] = {v[0] / l, v[1] / l, v[2] / l}, tw;
                if (l > 0.6f && lvl.col.rayStatic(o3, dn, l - 0.5f, tw)) continue;   // сквозь стены не рубит
                kHitE[i] = 1; any = true;
                float rr = std::min(df.radius * 0.7f, l * 0.5f);
                float hp3[3] = {c3[0] - dn[0] * rr, c3[1] - dn[1] * rr, c3[2] - dn[2] * rr};
                cutHit = true; for (int k = 0; k < 2; k++) cutDir[k] = dn[k] + KDV[kDir][0] * (k ? fwd[0] : -fwd[1]) * 0.6f; cutDir[2] = 0.3f;
                damageEnemy(lvl, (int)i, dmg, hp3, true);
                cutHit = false;
                float nn[3] = {-dn[0], -dn[1], -dn[2]};
                spawnImpact(hp3, nn, false, true);
                if (kHitFlesh.ok()) at(kHitFlesh, hp3, 0.8f);
                shake = std::max(shake, 0.5f + 0.25f * (kBonus - 1.f)); vibMs = std::max(vibMs, 90); vibAmp = std::max(vibAmp, 200);
            }
            if (kHitP.size() < phys.size()) kHitP.resize(phys.size(), 0);
            for (size_t i = 0; i < phys.size(); i++) {
                PhysObj& o = phys[i];
                if (kHitP[i] || o.dead) continue;
                float v[3] = {o.pos[0] - eye[0], o.pos[1] - eye[1], o.pos[2] - eye[2]};
                float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (l > 2.4f + o.r || l < 1e-3f) continue;
                float c = (v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]) / l;
                if (l > o.r + 0.5f && c < 0.5f) continue;
                kHitP[i] = 1; any = true;
                float dn[3] = {v[0] / l, v[1] / l, v[2] / l};
                hitPhys(lvl, (int)i, dmg, dn, 2.5f * kBonus);   // DirectForce 50
                float rr = std::min(o.r * 0.8f, l * 0.5f);
                float hp3[3] = {o.pos[0] - dn[0] * rr, o.pos[1] - dn[1] * rr, o.pos[2] - dn[2] * rr};
                float nn[3] = {-dn[0], -dn[1], -dn[2]};
                spawnImpact(hp3, nn, false, true);
                if (kImpMetal.ok()) at(kImpMetal, hp3, 0.7f);
            }
            if (any) kWallDone = true;
            if (!kWallDone && kT >= (c.swS + c.swE) * 0.5f) {   // стена перед клинком: искры, SoundBlocked
                kWallDone = true;
                float t = 2.2f;
                if (lvl.col.raycast(eye, fwd, 2.2f, t)) {
                    float hp3[3] = {eye[0] + fwd[0] * t, eye[1] + fwd[1] * t, eye[2] + fwd[2] * t};
                    spawnImpact(hp3, lvl.col.hitN, true, true);
                    const Sfx& s = frand() < 0.5f && kImpMetal.ok() ? kImpMetal : kImpStone;
                    if (s.ok()) at(s, hp3, 0.75f);
                    shake = std::max(shake, 0.4f); vibMs = std::max(vibMs, 70); vibAmp = std::max(vibAmp, 170);
                }
            }
        }
        if (kT >= c.len / kCutRate) kSet(5);
        else if (press && kT > c.swE) startAttack();   // следующий удар — не дожидаясь возврата
    }
    {   // камера: на замахе уводится против удара, на взмахе резко рвётся вслед клинку
        float A0 = 0.11f, wind = 0.f;
        if (kState == 2) { float u = std::min(1.f, kT / std::max(0.05f, kStart[kDir].len)); wind = -0.45f * A0 * u * u * (3.f - 2.f * u); }
        else if (kState == 3) wind = -0.45f * A0 * (1.f + 0.4f * std::min(1.f, kCharge));
        else if (kState == 4 && !kSwished) wind = kWindV;   // до взмаха держим отвод
        if (kState == 2 || kState == 3) { kKickD[0] = KDV[kDir][0]; kKickD[1] = KDV[kDir][1]; }
        kWindV += (wind - kWindV) * std::min(1.f, dt * (wind == 0.f ? 30.f : 10.f));
        kKickT += dt; float tau = 0.05f, x = kKickT / tau, f = kWindV + (kKickT < 0.8f ? x * expf(1.f - x) * kKickA : 0.f);
        kickY = -kKickD[0] * f; kickP = kKickD[1] * f * 0.8f; kickR = kKickD[0] * f * 0.6f;
    }
    if (kState == 4 || kState == 2) kIdleT = 0;
    kPrevT = kT;
    // смена клипа — плавный переход из прошлой позы
    k = kClipNow(loop);
    if (k != kCur) { if (kCur && !kLast.empty()) { kFrom = kLast; kBlend = 0; } kCur = k; }
    kBlend = std::min(1.f, kBlend + dt / 0.1f);
}

void Game::drawKatana(const float* VP, const float* s, const float* fwd, const float* u, const float* eye, const float* fog) {
    (void)VP; (void)eye; (void)fog;
    bool loop; const KClip* k = kClipNow(loop);
    float t = loop ? (kState == 0 ? kIdleT : kT) : std::min(kT * (kState == 4 ? kCutRate : 1.f), k->len);
    if (k->c) k->c->sample(t, loop, bodyModel.sk, pose); else pose = bodyModel.sk.ref;
    if (kBlend < 1.f && kFrom.size() == pose.size()) {
        float b = kBlend * kBlend * (3 - 2 * kBlend);
        for (size_t i = 0; i < pose.size(); i++) {
            Xform& d = pose[i]; const Xform& f = kFrom[i];
            for (int j = 0; j < 3; j++) { d.t[j] = f.t[j] + (d.t[j] - f.t[j]) * b; d.s[j] = f.s[j] + (d.s[j] - f.s[j]) * b; }
            float dot = f.q[0] * d.q[0] + f.q[1] * d.q[1] + f.q[2] * d.q[2] + f.q[3] * d.q[3], sg = dot < 0 ? -1.f : 1.f, l = 0;
            for (int j = 0; j < 4; j++) { d.q[j] = f.q[j] + (d.q[j] * sg - f.q[j]) * b; l += d.q[j] * d.q[j]; }
            l = l > 1e-12f ? 1.f / sqrtf(l) : 1.f; for (int j = 0; j < 4; j++) d.q[j] *= l;
        }
    }
    kLast = pose;
    skinPalette(bodyModel.sk, pose, kWorld, kPal);
    float C[16], Ci[16];
    mat4Mul(&kWorld[16 * boneHead], CAM_ATT_K, C);
    mat4Inverse(C, Ci);
    // BK: локальные оси крепления камеры -> мир относительно глаза (вправо s, вперёд fwd, вверх u)
    float BK[16] = {0};
    for (int j = 0; j < 3; j++) for (int c = 0; c < 3; c++) BK[4 * j + c] = kAx[j] * s[c] + kAx[3 + j] * fwd[c] + kAx[6 + j] * u[c];
    for (int c = 0; c < 3; c++) BK[12 + c] = s[c] * bob[0] * 0.5f + fwd[c] * bob[1] * 0.5f + u[c] * bob[2] * 0.5f;
    BK[15] = 1;
    float Mb[16]; mat4Mul(BK, Ci, Mb);
    rend.draw(bodyModel, Mb, kPal, 0.f);
    float Ms[16]; mat4Mul(Mb, &kWorld[16 * boneHand], Ms);
    skinPalette(sword.sk, sword.sk.ref, world, pal);
    rend.draw(sword, Ms, pal, 0.f);
}
