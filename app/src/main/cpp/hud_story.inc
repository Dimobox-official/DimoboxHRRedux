// animatix/hud/briefing.aix, animatix/sw/hud/subtitle.aix. Координаты в пикселях от верхнего края.
void Hud::drawStory(int W, int H, Menu& menu, const std::string& title, const std::string& body,
                    const std::string& speaker, float age, float remaining, bool subtitle) {
    if (W <= 0 || H <= 0 || remaining <= 0 || !menu.uiFont().ok()) return;
    Font& font = menu.uiFont();
    const float h = std::min(float(H), W * .95f), pad = .014f * h;
    const float width = subtitle ? std::min(W * .72f, h * 1.15f) : std::min(W * .66f, h * .65f);
    const float portraitH = .124f * h, portraitW = portraitH * 2.f / 3.f;
    auto& l = story;
    if (l.w != W || l.h != H || l.lang != menu.flags.lang || age < l.previousAge ||
        subtitle != l.subtitle || title != l.titleKey || body != l.bodyKey || speaker != l.speaker) {
        l = {};
        l.w = W; l.h = H; l.lang = menu.flags.lang; l.subtitle = subtitle;
        l.titleKey = title; l.bodyKey = body; l.speaker = speaker;
        auto localized = [&](const std::string& id) {
            std::string key = id.compare(0, 4, "LOC:") == 0 ? id.substr(4) : id;
            return key.empty() ? key : menu.text(key, key.c_str());
        };
        l.title = localized(title);
        const std::string portrait = "frame_anim_" + speaker;
        if (!subtitle && frameTex && !speaker.empty() && has((portrait + "_0").c_str())) l.face = portrait;
        l.textWidth = width - 3 * pad - (l.face.empty() ? 0.f : portraitW + pad);
        l.lineH = h * (subtitle ? .041f : .035f) * (menu.uiFontK() > 1.f ? 1.10f : 1.f);
        std::istringstream paragraphs(localized(body));
        std::string paragraph, word;
        while (std::getline(paragraphs, paragraph)) {
            std::istringstream input(paragraph);
            std::string row;
            while (input >> word) {
                if (!row.empty() && font.width(row + " " + word, l.lineH) > l.textWidth) {
                    l.lines.push_back(row);
                    row.clear();
                }
                if (!row.empty()) row += ' ';
                row += word;
            }
            if (!row.empty()) l.lines.push_back(row);
        }
    }
    l.previousAge = age;
    if (l.lines.empty() && l.title.empty() && l.face.empty()) return;
    const float fade = std::max(0.f, std::min({1.f, age / .20f, remaining / .28f}));
    const float alpha = fade * fade * (3.f - 2.f * fade);
    if (alpha <= 0.f) return;
    const int count = (int)l.lines.size();
    // Длинные реплики делятся на страницы, не перекрывая центр и не меняя таймер сценария.
    const int pages = std::max(1, (count + (subtitle ? 2 : 6)) / (subtitle ? 3 : 7));
    const int rows = (count + pages - 1) / pages;
    const float progress = age / (age + remaining);
    const int page = std::min(pages - 1, (int)(progress * pages));
    const int first = page * rows, last = std::min(count, first + rows);
    const float header = subtitle ? 0 : .032f * h;
    const float lineH = l.lineH;
    const float height = header + 2 * pad + std::max(l.face.empty() ? 0.f : portraitH, rows * lineH);
    float w = width;
    if (subtitle) {
        float longest = 0;
        for (int i = first; i < last; ++i) longest = std::max(longest, font.width(l.lines[i],lineH));
        w = std::min(width, longest + 3 * pad);
    }
    const float x = subtitle ? (W - w) * .5f : W - w - 2 * pad + (1 - alpha) * pad * 2;
    const float y = subtitle ? H * .85f - height : H * .067f;
    const float mat[16] = {2.f/W,0,0,0, 0,2.f/H,0,0, 0,0,1,0, -1,-1,0,1};
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const bool hint = speaker.empty() && title.empty();
    if (tex) {
        begin(mat, -1);
        const char* solid = frameTex ? "frame_solid" : "crosshair_4x4_pixel_solid";
        auto rect = [&](float left, float top, float rw, float rh, float r, float g, float b, float a) {
            spriteRect(solid, left + rw * .5f, H - top - rh * .5f, rw, rh, r,g,b, a * alpha);
        };
        if (subtitle) {
            rect(x,y,w,height,.01f,.025f,.034f,.78f);
        } else {
            const float edge = std::max(1.f, h * .002f);
            rect(x,y,w,height,.009f,.041f,.058f,.91f);
            rect(x,y,w,header,.025f,.20f,.255f,.96f);
            rect(x,y,edge,height,.16f,.87f,.95f,.95f);
            rect(x,y + height - edge,w * (1.f - progress),edge,.18f,.82f,.9f,.79f);
            if (frameTex && l.title.empty())
                sprite(hint ? "frame_sign_hint" : "frame_sign_message",
                       x + 1.5f * pad + header * .34f * aspect(hint ? "frame_sign_hint" : "frame_sign_message"),
                       H - y - header * .5f, header * .68f, .65f,.97f,1.f,alpha);
            if (!l.face.empty()) {
                float cx = x + 1.5f * pad + portraitW * .5f, cy = H - y - header - pad - portraitH * .5f;
                sprite("frame_portrait", cx, cy, portraitH * 1.10f, .13f,.61f,.69f,alpha);
                static const int frames[] = {0,2,1,0,3,1,2,0,1,3,0,0};
                const int index = (int)(age * 5.f) % 12;
                const auto face = remaining > .35f ? l.face + "_" + std::to_string(frames[index]) : l.face;
                sprite(face.c_str(),cx,cy,portraitH,1,1,1,alpha);
                sprite("frame_anim_noise",cx,cy,portraitH,1,1,1,alpha * .075f);
                spriteRect("frame_anim_pasy",cx,cy,portraitW,portraitH,1,1,1,alpha * .12f);
            }
        }
    }
    auto text = [&](const std::string& line, float tx, float ty, float size, float available, bool caption) {
        size *= std::min(1.f, available / std::max(1.f,font.width(line,size)));
        if (!tex) font.draw(mat,line,tx+1,H-ty-1,size,0,0,0,alpha,subtitle);
        font.draw(mat,line,tx,H-ty,size,caption ? .58f : .94f,.98f,1.f,alpha,subtitle);
    };
    if (!subtitle && (!l.title.empty() || !frameTex)) {
        const char* fallback = menu.flags.lang ? (hint ? "HINT" : "MESSAGE") : (hint ? "ПОДСКАЗКА" : "СООБЩЕНИЕ");
        text(l.title.empty() ? fallback : l.title, x + 1.5f * pad, y, header, w - 3 * pad, true);
    }
    const float tx = subtitle ? W * .5f : x + w - l.textWidth - 1.5f * pad;
    float ty = y + header + pad;
    for (int i = first; i < last; ++i, ty += lineH) text(l.lines[i],tx,ty,lineH,l.textWidth,false);
    glBindVertexArray(0);
}

void Hud::drawUse(int W, int H, Menu& menu, float cx, float cy, float time) {
    Font& font = menu.uiFont();
    const float mat[16] = {2.f/W,0,0,0, 0,2.f/H,0,0, 0,0,1,0, -1,-1,0,1};
    const float size = std::min(H * .036f, W * .04f);
#ifdef HR_PC
    const char* text = menu.flags.lang ? "E / F    USE" : "E / F    ИСПОЛЬЗОВАТЬ";
#else
    const char* text = menu.flags.lang ? "USE" : "ДЕЙСТВИЕ";
#endif
    const float w = font.width(text,size) + size;
    if (tex) {
        begin(mat,-1);
        const char* solid = frameTex ? "frame_solid" : "crosshair_4x4_pixel_solid";
        spriteRect(solid,cx,H-cy,w,size*1.35f,.01f,.04f,.055f,.87f);
        spriteRect(solid,cx,H-cy-size*.675f,w,size*.065f,.21f,.9f,1,.76f + .2f*sinf(time*4.f));
    }
    font.draw(mat,text,cx,H-cy+size*.5f,size,.76f,1.f,1.f,1.f,1);
}
