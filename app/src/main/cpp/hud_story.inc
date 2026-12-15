std::string Hud::storyText(Menu& menu, const std::string& id) {
    std::string key = id.compare(0, 4, "LOC:") == 0 ? id.substr(4) : id;
    if (key.empty()) return std::string{};
    // Не показывать на экране отсутствующие ключи, например level2_o1_1_d1.
    const bool literal = id == key && (key.find_first_of(" \t\n") != std::string::npos ||
                          key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos);
    std::string line = menu.text(key, literal ? key.c_str() : "");
    auto replace = [&](const char* token, const std::string& value) {
        for (size_t pos = 0; (pos = line.find(token, pos)) != std::string::npos; pos += value.size())
            line.replace(pos, strlen(token), value);
    };
    replace("\\n", "\n");
    if (line.find("$KEY") == std::string::npos) return line;
    bool en = menu.flags.lang != 0;
#ifdef HR_PC
    const char* names[] = {"$KEY_MOVE_FORWARD$","$KEY_MOVE_BACKWARD$","$KEY_MOVE_LEFT$","$KEY_MOVE_RIGHT$",
                           "$KEY_JUMP$","$KEY_SPRINT$","$KEY_DASH$","$KEY_USE$"};
    for (int k = 0; k < 8; ++k) replace(names[k], menu.controls.keyName(k));
    replace("$KEY_WEAPON_1$", "1"); replace("$KEY_WEAPON_2$", "2");
    replace("$KEY_ATTACK_PRIMARY$", en ? "LMB" : "ЛКМ");
    replace("$KEYS_MOVE$", menu.controls.keyName(0) + "/" + menu.controls.keyName(1) + "/" +
                           menu.controls.keyName(2) + "/" + menu.controls.keyName(3));
#else
    replace("$KEY_MOVE_FORWARD$", en ? "up" : "вверх"); replace("$KEY_MOVE_BACKWARD$", en ? "down" : "вниз");
    replace("$KEY_MOVE_LEFT$", en ? "left" : "влево"); replace("$KEY_MOVE_RIGHT$", en ? "right" : "вправо");
    replace("$KEYS_MOVE$", en ? "left stick" : "левый джойстик");
    replace("$KEY_WEAPON_1$", en ? "switch" : "смены");
    replace("$KEY_WEAPON_2$", en ? "switch" : "смены");
    replace("$KEY_ATTACK_PRIMARY$", en ? "orange circle" : "оранжевый круг");
    replace("$KEY_USE$", en ? "Use" : "Действие");
    replace("$KEY_JUMP$", en ? "Jump" : "Прыжок"); replace("$KEY_SPRINT$", en ? "Sprint" : "Бег");
#endif
    // ПКМ в порте вызывает рывок.
    if (line.find("$KEY_ATTACK_SECONDARY$") != std::string::npos)
        return std::string(en ? "Secondary action is unavailable in this build." : "Дополнительное действие в этой сборке недоступно.");
    // Список целей и архив КПК не имеют привязки в порте.
    if (line.find("$KEY_OBJECTIVES$") != std::string::npos)
        return std::string(en ? "New objectives appear at the top of the screen." : "Новые задания появляются вверху экрана.");
    if (line.find("$KEY_PDA$") != std::string::npos)
        return std::string(en ? "PDA archive is unavailable in this build." : "Архив КПК в этой сборке недоступен.");
    return line;
}

// animatix/hud/briefing.aix, animatix/sw/hud/subtitle.aix. Координаты в пикселях от верхнего края.
void Hud::drawStory(int W, int H, Menu& menu, const std::string& title, const std::string& body,
                    const std::string& speaker, float age, float remaining, bool subtitle, bool hint, bool left) {
    if (W <= 0 || H <= 0 || remaining <= 0 || !menu.uiFont().ok()) return;
    Font& font = menu.uiFont();
    const float h = std::min(float(H), W * .95f), pad = .014f * h;
    const float width = subtitle ? std::min(W * .72f, h * 1.15f) :
        std::min(W * (left ? .42f : .50f), h * (left ? .49f : .58f));
    const float portraitH = .1125f * h, portraitW = portraitH * 2.f / 3.f;
    auto& l = left ? previewHint : story;
    if (l.w != W || l.h != H || l.lang != menu.flags.lang || age < l.previousAge ||
        subtitle != l.subtitle || title != l.titleKey || body != l.bodyKey || speaker != l.speaker) {
        l = {};
        l.w = W; l.h = H; l.lang = menu.flags.lang; l.subtitle = subtitle;
        l.titleKey = title; l.bodyKey = body; l.speaker = speaker;
        const bool objective = title.rfind("UI_message_objective_",0) == 0;
        l.title = storyText(menu,title);
        if (objective) l.title = l.title.substr(0,l.title.find_first_of("\n%"));
        const std::string portrait = "frame_anim_" + speaker;
        if (!subtitle && frameTex && !speaker.empty() && has((portrait + "_0").c_str())) l.face = portrait;
        l.textWidth = width - 3 * pad - (l.face.empty() ? 0.f : portraitW + pad);
        l.lineH = h * (subtitle ? .041f : .035f) * (menu.uiFontK() > 1.f ? 1.10f : 1.f);
        const auto message = storyText(menu,body);
        if (message.empty() && l.title.empty()) l.face.clear();
        std::istringstream paragraphs(message);
        std::string paragraph, word;
        while (std::getline(paragraphs, paragraph)) {
            std::istringstream input(paragraph);
            std::string row;
            while (input >> word) {
                if (!row.empty() && font.width(row + " " + word, l.lineH) > l.textWidth) {
                    l.lines.push_back(row);
                    row.clear();
                }
                // Длинные слова и строки без пробелов делим только по границам UTF-8.
                while (font.width(word,l.lineH) > l.textWidth && word.size() > 1) {
                    size_t cut = 0;
                    while (cut < word.size()) {
                        size_t next = cut + 1;
                        while (next < word.size() && (word[next] & 0xC0) == 0x80) ++next;
                        if (cut && font.width(word.substr(0,next),l.lineH) > l.textWidth) break;
                        cut = next;
                    }
                    if (cut == word.size()) break;
                    l.lines.push_back(word.substr(0,cut));
                    word.erase(0,cut);
                }
                if (!row.empty()) row += ' ';
                row += word;
            }
            if (!row.empty()) l.lines.push_back(row);
        }
        float widest = font.width(l.title, .032f * h) + (frameTex && !l.title.empty() ? .15f*h : 0.f);
        for (const auto& line : l.lines) widest = std::max(widest, font.width(line, l.lineH));
        const float space = width - l.textWidth;
        l.width = std::min(width, std::max((l.face.empty() ? .34f : .46f) * h, widest + space + pad * .5f));
        l.textWidth = l.width - space;
    }
    l.previousAge = age;
    if (l.lines.empty() && l.title.empty() && l.face.empty()) return;
    const float fade = std::max(0.f, std::min({1.f, age / .20f, remaining / .28f}));
    const float alpha = fade * fade * (3.f - 2.f * fade);
    if (alpha <= 0.f) return;
    const int count = (int)l.lines.size();
    // Длинные реплики делятся на страницы, не перекрывая центр и не меняя таймер сценария.
    const int perPage = subtitle ? 3 : 6;
    const int pages = std::max(1, (count + perPage - 1) / perPage);
    const int rows = (count + pages - 1) / pages;
    const float progress = age / (age + remaining);
    const int page = std::min(pages - 1, (int)(progress * pages));
    const int first = page * rows, last = std::min(count, first + rows);
    const float header = subtitle ? 0 : .034f * h;
    const float lineH = l.lineH;
    const float height = std::max(!subtitle && frameTex ? (l.face.empty() ? .165f : .21f)*h : 0.f,
                                  header + 2 * pad + std::max(l.face.empty() ? 0.f : portraitH, rows * lineH));
    float w = l.width;
    if (subtitle) {
        float longest = 0;
        for (int i = first; i < last; ++i) longest = std::max(longest, font.width(l.lines[i],lineH));
        w = std::min(width, longest + 3 * pad);
    }
    float x = subtitle ? (W - w) * .5f : left ? 2 * pad : W - w - 2 * pad + (1 - alpha) * pad * 2;
    float y = subtitle ? H * .85f - height : H * .032f;
#ifndef HR_PC
    // Угловые кнопки управления занимают первые 0,176 высоты экрана.
    if (!subtitle && !menu.flags.cardboard) {
        if (left) y = H * .20f;
        else x -= std::min(H * .182f,std::max(0.f,x-W*.46f));
    }
#endif
    const float mat[16] = {2.f/W,0,0,0, 0,2.f/H,0,0, 0,0,1,0, -1,-1,0,1};
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    const float fh = height * 1.06f, fw = fh / 219.f;
    const float notch = std::min(w*.42f,163.f*fw);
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
            rect(x + edge,y + edge,w - 2*edge,height - 2*edge,.005f,.023f,.031f,.91f);
            if (frameTex) {
                // Оригинальная сборная рамка. При изменении ширины растёт только центральная вставка.
                const float cy = H - y - height*.5f;
                auto piece = [&](const char* name, float start, float length) {
                    spriteRect(name,start + length*.5f,cy,length,fh,.16f,.87f,.96f,alpha);
                };
                piece("frame_fabularna_left",x - 13*fw,18*fw);
                piece("frame_fabularna_wciecie",x + 5*fw,notch);
                piece("frame_fabularna_center",x + 5*fw + notch,w - notch - 10*fw);
                piece("frame_fabularna_right",x + w - 5*fw,12*fw);
                // Вырез в верхней планке занимает 140 из 163 текселей, высота 24 из 219.
                const char* cap = hint ? "frame_sign_hint" : "frame_sign_message";
                const float capH = std::min(19.f * fw, notch * .78f / aspect(cap));
                sprite(cap,x + 5*fw + .52f*notch,H - y - 12.f*fw,capH,.48f,.94f,1.f,alpha);
                if (page + 1 < pages)
                    sprite("frame_text_arrows_down",x + w*.5f,H - y - height, .011f*h,.4f,.94f,1.f,alpha);
            } else rect(x,y,edge,height,.16f,.87f,.95f,.95f);
            if (!l.face.empty()) {
                float cx = x + 1.5f * pad + portraitW * .5f, cy = H - y - (height + header) * .5f;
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
        const float indent = frameTex ? 5*fw + notch + pad : 1.5f*pad;
        text(l.title.empty() ? fallback : l.title, x + indent, y + .25f*pad, header, w - indent - 1.5f*pad, true);
    }
    const float tx = subtitle ? W * .5f : x + w - l.textWidth - 1.5f * pad;
    float ty = y + header + pad + std::max(0.f,height - header - 2*pad - (last-first)*lineH)*.5f;
    for (int i = first; i < last; ++i, ty += lineH) text(l.lines[i],tx,ty,lineH,l.textWidth,false);
    glBindVertexArray(0);
}

void Hud::drawUse(int W, int H, Menu& menu, float cx, float cy, float time) {
    Font& font = menu.uiFont();
    const float mat[16] = {2.f/W,0,0,0, 0,2.f/H,0,0, 0,0,1,0, -1,-1,0,1};
    const float size = std::min(H * .036f, W * .04f);
#ifdef HR_PC
    const std::string useLabel = menu.controls.keyName(7) + (menu.flags.lang ? "    USE" : "    ИСПОЛЬЗОВАТЬ");
    const char* text = useLabel.c_str();
#else
    const char* text = menu.flags.lang ? "USE" : "ДЕЙСТВИЕ";
#endif
    const float w = font.width(text,size) + size;
    if (tex) {
        begin(mat,-1);
        const char* solid = frameTex ? "frame_solid" : "crosshair_4x4_pixel_solid";
        spriteRect(solid,cx,H-cy,w,size*1.35f,.01f,.04f,.055f,.87f);
        if (frameTex) {
            const float edge = size * .14f;
            spriteRect("frame_text_left",cx-w*.5f,H-cy,edge,size*1.50f,.24f,.90f,1.f,1.f);
            spriteRect("frame_text_center",cx,H-cy,w-edge,size*1.50f,.24f,.90f,1.f,1.f);
            spriteRect("frame_text_right",cx+w*.5f,H-cy,edge,size*1.50f,.24f,.90f,1.f,1.f);
        }
        spriteRect(solid,cx,H-cy-size*.675f,w,size*.065f,.21f,.9f,1,.76f + .2f*sinf(time*4.f));
    }
    font.draw(mat,text,cx,H-cy+size*.5f,size,.76f,1.f,1.f,1.f,1);
}
