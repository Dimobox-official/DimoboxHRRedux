// Sandbox precipitation. The campaign keeps its archive sprites and scripted
// rain volumes. Simulate once per tick, then project the same world positions
// for either eye, including free flight and third-person views.
void Game::setRain(bool on, float top, float density) {
    rainOn = on;
    rainTop = top;
    rainK = density;
    sbWeather = sbDrawn = 0;
    sbWeatherTime = 0;
    drops.clear();
    splashes.clear();
    rainMap.clear();
}

void Game::setSandboxWeather(int mode, float top, float density) {
    if (mode < 0 || mode > 3) mode = 0;
    density = std::clamp(density, 0.f, 1.5f);
    if (!(density > 0)) { mode = 0; density = 0; }
    if (!std::isfinite(top)) top = 64.f;
    if (sbWeather != mode || rainTop != top || (mode == 0 && rainOn)) {
        setRain(mode != 0, top, density);
        sbWeather = mode;
    }
    rainK = density; // A density slider should not restart all the particles.
}

void Game::updateSandboxWeather(const Level& lvl, const float* eye, float dt) {
    if (!eye || !std::isfinite(eye[0]) || !std::isfinite(eye[1]) || !std::isfinite(eye[2])) return;
    if (rainFine != fxHigh) { rainFine = fxHigh; rainMap.clear(); }
    const bool snow = sbWeather == 2, storm = sbWeather == 3;
    dt = std::clamp(dt, 0.f, 0.1f);
    sbWeatherTime += dt;
    const float t = sbWeatherTime;
    const float gust = .40f * sinf(.87f * t) + .21f * sinf(2.16f * t);
    const float windX = snow ? .57f + gust : (storm ? 4.7f : 1.5f) * (1.f + .62f * gust);
    const float windY = .33f * windX + .35f * sinf(.63f * t);
    const size_t count = size_t((fxHigh ? 520 : 270) * rainK * (storm ? 1.28f : 1.f));
    const size_t old = drops.size();
    drops.resize(count);
    for (auto& s : splashes) s.life -= dt;
    splashes.erase(std::remove_if(splashes.begin(), splashes.end(),
        [](const Splash& s) { return s.life <= 0; }), splashes.end());

    // Avoid perturbing gameplay RNG and keep a local, bounded particle volume.
    // One in three particles is close enough to give a strong parallax cue.
    auto random = [&]() {
        weatherSeed ^= weatherSeed << 13;
        weatherSeed ^= weatherSeed >> 17;
        weatherSeed ^= weatherSeed << 5;
        return float(weatherSeed >> 8) * (1.f / 16777216.f);
    };
    for (size_t i = 0; i < count; ++i) {
        Drop& q = drops[i];
        const bool nearLayer = i % 3 == 0;
        const float radius = nearLayer ? 5.5f : 15.f;
        const float top = std::min(rainTop, eye[2] + (nearLayer ? 4.5f : 9.f));
        const float bottom = eye[2] - (nearLayer ? 3.5f : 9.f);
        bool reseed = i >= old;
        if (!reseed && q.v == 0) {
            if ((q.p[2] -= dt) > 0) continue; // Back off under a roof.
            reseed = true;
        }
        if (!reseed) {
            // Different phases and flutter rates keep snow from moving as a sheet.
            q.vx = windX;
            q.vy = windY;
            if (snow) {
                q.phase += dt * (1.45f + 1.8f * q.size);
                q.vx += .38f * sinf(q.phase);
                q.vy += .46f * cosf(q.phase * .81f);
            }
            const float dx = q.p[0] - eye[0], dy = q.p[1] - eye[1];
            const float d2 = dx*dx + dy*dy, prev = q.p[2];
            q.p[0] += q.vx * dt;
            q.p[1] += q.vy * dt;
            q.p[2] -= q.v * dt;
            // Recheck the cached roof column as wind carries the particle.
            q.gz = rainGround(lvl, q.p[0], q.p[1]);
            reseed = d2 > (radius + 1.f) * (radius + 1.f) || q.p[2] > top + 1.f || prev < q.gz;
            if (!reseed && q.p[2] > q.gz && q.p[2] > bottom) continue;
            if (!snow && !reseed && q.p[2] <= q.gz && d2 < 64.f &&
                splashes.size() < (fxHigh ? 52u : 26u) && random() < .52f) {
                // Refine the cell height at impact so rings don't hang off edges.
                float z, nz;
                if (lvl.col.groundBelow(q.p[0], q.p[1], q.gz + .35f, q.gz - .35f, z, nz) && nz > .88f)
                    splashes.push_back({{q.p[0], q.p[1], z + .012f}, .22f});
            }
        }
        const float angle = random() * 6.2831853f;
        const float r = sqrtf(.5f + random() * (radius * radius - .5f));
        q.p[0] = eye[0] + r * cosf(angle);
        q.p[1] = eye[1] + r * sinf(angle);
        q.gz = rainGround(lvl, q.p[0], q.p[1]);
        const float low = std::max(bottom, q.gz + .045f);
        if (low >= top || q.gz >= eye[2] + 1.2f) {
            q.v = 0; q.p[2] = .18f + .35f * random();
            continue;
        }
        q.p[2] = top - random() * (reseed ? top - low : std::min(1.2f, top - low));
        q.size = random();
        q.phase = 6.2831853f * random();
        q.v = snow ? .78f + 1.28f * random() : (storm ? 23.f : 16.f) + 6.f * random();
        q.vx = windX; q.vy = windY;
    }
}

// One small bilinear atlas. The rain core has a dim blue shoulder for contrast
// against the bright Source sky. Snow uses a soft radial edge. No DDS reads.
static GLuint makeWeatherAtlas() {
    constexpr int n = 32;
    uint8_t pixels[3*n*n*4];
    for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i) {
        const float x = 2.f*i/(n-1) - 1.f, y = 2.f*j/(n-1) - 1.f;
        const float r2 = x*x + y*y;
        auto put = [&](int tile, float brightness, float a) {
            auto* p = pixels + 4*((tile*n + j)*n + i);
            p[0] = uint8_t(242*brightness);
            p[1] = uint8_t(249*brightness);
            p[2] = uint8_t(255*brightness);
            p[3] = uint8_t(255*std::clamp(a, 0.f, 1.f));
        };
        put(0, .35f + .65f*expf(-4.4f*x*x), (1.f-x*x)*(1.f-y*y)*(.86f+.28f*y));
        put(1, 1.f, expf(-2.2f*r2)*std::min(1.f, (1.f-r2)*2.8f));
        put(2, 1.f, 1.f - 7.f*fabsf(sqrtf(r2)-.76f));
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, n, 3*n, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

void Game::drawSandboxWeather(const float* VP, const float* cam, const float* R, const float* U) {
    if (drops.empty()) return;
    if (!weatherAtlas) weatherAtlas = makeWeatherAtlas();
    if (!weatherAtlas) return;
    const bool snow = sbWeather == 2;
    auto& verts = weatherVerts;
    verts.clear();
    verts.reserve(drops.size() * 24);
    auto quad = [&](const float* p, const float* ax, const float* ay) {
        static constexpr int corners[] = {0,1,2,1,3,2};
        for (int c : corners) {
            for (int k = 0; k < 3; ++k)
                verts.push_back(p[k] + (c&1 ? ax[k] : -ax[k]) + (c&2 ? ay[k] : -ay[k]));
            verts.push_back(float(c));
        }
    };
    auto submit = [&](int tile, float opacity) {
        if (verts.empty()) return;
        glBindTexture(GL_TEXTURE_2D, weatherAtlas);
        glUniform4f(fxCol, 1, 1, 1, opacity);
        glUniform4f(fxUV, .5f/32, (tile*32+.5f)/96, 31.f/32, 31.f/96);
        glBufferData(GL_ARRAY_BUFFER, verts.size()*sizeof(float), verts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size()/4));
        if (tile != 2) sbDrawn = int(verts.size()/24);
        verts.clear();
    };
    // Depth test stays on against the map and props. Skip quads entirely
    // outside this eye's frustum before writing to the streamed vertex buffer.
    for (const auto& q : drops) {
        if (q.v == 0) continue;
        auto project = [&](int i) {
            return VP[i]*q.p[0] + VP[i+4]*q.p[1] + VP[i+8]*q.p[2] + VP[i+12];
        };
        const float w = project(3);
        if (w < .44f || fabsf(project(0)) > w || fabsf(project(1)) > w || fabsf(project(2)) > w) continue;
        const float dx=q.p[0]-cam[0], dy=q.p[1]-cam[1], dz=q.p[2]-cam[2];
        const float d = sqrtf(dx*dx + dy*dy + dz*dz);
        float ax[3], ay[3], mid[3];
        if (snow) {
            const float size = .011f + .021f*q.size + .0021f*d;
            for (int k = 0; k < 3; ++k) {
                ax[k] = R[k]*size;
                ay[k] = U[k]*size*(.84f + .28f*q.size);
            }
            quad(q.p, ax, ay);
        } else {
            const float trail = .0065f + .0035f*q.size;
            const float vx = R[0]*q.vx + R[1]*q.vy - R[2]*q.v;
            const float vy = U[0]*q.vx + U[1]*q.vy - U[2]*q.v;
            const float width = (.004f + .00225f*d) / std::max(.01f, sqrtf(vx*vx + vy*vy));
            const float velocity[3] = {q.vx, q.vy, -q.v};
            for (int k = 0; k < 3; ++k) {
                ax[k] = (R[k]*vy - U[k]*vx)*width;
                ay[k] = velocity[k]*trail;
                mid[k] = q.p[k] - ay[k];
            }
            quad(mid, ax, ay);
        }
    }
    submit(snow ? 1 : 0, snow ? .96f : sbWeather == 3 ? .85f : .74f);
    for (const auto& s : splashes) {
        const float r = .04f + .49f*(.22f - s.life);
        const float ax[3] = {r,0,0}, ay[3] = {0,r,0};
        quad(s.p, ax, ay);
    }
    submit(2, .37f);
    glUniform4f(fxUV, 0, 0, 1, 1);
}
