// Runtime glue between the sandbox camera, the shared skin renderer and the
// authored player animation set. No controller or visibility state is saved.
void Game::updateAvatar(const Archives& A, const Player& pl, const float* fwd, float dt) {
    if (!avatarView || !bodyOk) {
        if (!avatar.pose.empty()) avatar.reset();
        return;
    }
    if (!avatar.bound) {
        avatar.bind(bodyModel.sk, [&](const std::string& name) { return bodyModel.clip(A,name); });
        LOGI("avatar: bones=%zu idle=%d directions=%d jump=%d land=%d seat=%d",
            bodyModel.sk.names.size(),int(avatar.idle!=nullptr),
            int(std::count_if(std::begin(avatar.run),std::end(avatar.run),[](const Clip* c){return c!=nullptr;})),
            int(avatar.jump!=nullptr),int(avatar.land!=nullptr),int(avatar.seat!=nullptr));
    }
    bool loop = false;
    const Clip* action = nullptr;
    float t = 0;
    if (katana && kReady && !avatarExternalItem && avatarView != 3) {
        const KClip* k = kClipNow(loop);
        if (k) {
            action = k->c;
            t = loop ? (kState==0 ? kIdleT : kT) : std::min(kT*(kState==4 ? kCutRate : 1.f), k->len);
        }
    }
    avatar.step(bodyModel.sk,pl.pos,pl.vel,fwd,pl.onGround,dt,avatarView,curGun,
                action,t,loop,avatarHand);
}

void Game::drawAvatar(const float* cam) {
    if (!bodyOk || avatarView == 0 || avatar.palette.empty()) return;
    const float dx=cam[0]-avatar.model[12], dy=cam[1]-avatar.model[13];
    const float dz=cam[2]-(avatar.model[14]+1.f);
    const bool legs = avatarView==1 || (dx*dx+dy*dy<.11f && fabsf(dz)<1.15f);
    // The existing first-person sword clips already draw the whole suit.
    if (legs && katana && !vr && !avatarExternalItem && avatarView==1) return;
    const float ambient = rend.ambBoost;
    rend.ambBoost = .13f;
    rend.draw(bodyModel, avatar.model, avatar.palette, 0, false, 0, 0,
              legs ? SkinnedModel::Legs : SkinnedModel::FullAvatar);
    rend.ambBoost = ambient;
    if (legs || avatarView==3 || avatarExternalItem) return;
    if (katana && swordOk && boneHand>=0) {
        float item[16]; mat4Mul(avatar.model, &avatar.world[16*boneHand], item);
        skinPalette(sword.sk, sword.sk.ref, world, pal);
        rend.draw(sword, item, pal);
    } else if (gunsOk[curGun]) {
        SkinnedModel& gun = guns[curGun];
        float item[16]; std::memcpy(item,avatarHand,sizeof item);
        // Same grip coordinates as the VR hand in vrplay.inc. Keep the
        // animated wrist transform instead of anchoring a mesh to the camera.
        const float y = (curGun==0 ? .13f : .16f) + .035f*recoil;
        const float z = curGun==0 ? .11f : .10f;
        for (int k=0;k<3;++k) item[12+k] -= y*item[4+k] + z*item[8+k];
        if (gunCur) gunCur->sample(gunCt,gunLoop,gun.sk,pose);
        else pose = gun.sk.ref;
        gunLast = pose;
        skinPalette(gun.sk,pose,world,pal);
        rend.emScale = curGun==0 ? heat*heat : 1.f;
        rend.draw(gun,item,pal);
        rend.emScale = 1.f;
    }
}
