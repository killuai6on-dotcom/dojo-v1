// «Додзё» - 2D-файтинг для Nintendo Switch: вдвоём на разделённых джойконах или против бота
#include <SDL.h>
#include <SDL_ttf.h>
#include <switch.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

static SDL_Renderer* ren;
static TTF_Font* fonts[3];
struct Col { Uint8 r, g, b; };
static void color(Col c) { SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255); }
static void rect(int x, int y, int w, int h, Col c) { color(c); SDL_Rect r = {x, y, w, h}; SDL_RenderFillRect(ren, &r); }
static void disc(float x, float y, float rad, Col c) {
    color(c);
    for (int dy = -(int)rad; dy <= (int)rad; dy++) {
        int dx = (int)std::sqrt(rad * rad - dy * dy);
        SDL_RenderDrawLine(ren, (int)x - dx, (int)y + dy, (int)x + dx, (int)y + dy);
    }
}
static void text(const std::string& s, int size, Col c, int x, int y, bool center = true) {
    if (s.empty()) return;
    SDL_Surface* sf = TTF_RenderUTF8_Blended(fonts[size], s.c_str(), {c.r, c.g, c.b, 255});
    if (!sf) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(ren, sf);
    SDL_Rect d = {center ? x - sf->w / 2 : x, y - sf->h / 2, sf->w, sf->h};
    SDL_RenderCopy(ren, t, nullptr, &d);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(sf);
}

// ---------------------------------------------------------------- звук
static SDL_AudioDeviceID audio;
static void sound(int freq, int ms, float noise) {
    static Sint16 buf[24000];
    int n = std::min(24000, 48 * ms);
    for (int i = 0; i < n; i++) {
        float t = i / 48000.0f, k = 1.0f - (float)i / n;
        float v = std::sin(t * 6.283f * freq) * (1 - noise) + (std::rand() % 2001 - 1000) / 1000.0f * noise;
        buf[i] = (Sint16)(v * k * k * 11000);
    }
    if (!audio) return;
    SDL_ClearQueuedAudio(audio);
    SDL_QueueAudio(audio, buf, n * 2);
}

// ---------------------------------------------------------------- бойцы
struct Hero {
    const char *name, *special;
    float speed, scale;
    int hp;
    Col skin, hair, top, pants, belt;
    bool jacket;
};
static const Hero HEROES[2] = {
    {"Энди Хуг", "Какато гэри", 1.7f, 1.04f, 100, {232, 182, 142}, {214, 176, 92}, {242, 242, 236}, {242, 242, 236}, {18, 18, 20}, true},
    {"Фёдор Емельяненко", "Бросок", 1.35f, 1.0f, 112, {224, 170, 134}, {150, 110, 78}, {224, 170, 134}, {24, 24, 28}, {176, 30, 36}, false},
};

// Поза: пары x,y (вперёд, вверх от пола): голова, шея, таз, колено1, стопа1, колено2, стопа2, локоть1, кулак1, локоть2, кулак2
struct Pose { float p[22]; };
static const Pose IDLE   = {{2,66, 0,57, -2,34,  9,18, 13,0, -10,18, -15,0,  10,44, 17,56,  2,43, 10,54}};
static const Pose STEP   = {{3,65, 1,56, 0,34,   6,17, 4,0,  -4,19, -3,2,    11,43, 17,55,  3,42, 10,53}};
static const Pose PUNCH  = {{7,65, 5,56, 0,34,  11,18, 15,0, -9,18, -15,0,   21,54, 36,55,  1,43, 9,52}};
static const Pose KICK   = {{-9,63, -7,55, -2,35, 16,38, 38,40, -6,18, -8,0, 3,45, 12,53, -14,45, -8,52}};
static const Pose AXE_UP = {{-12,62, -9,54, -1,35, 12,58, 22,84, -4,18, -5,0, 0,45, 10,52, -18,44, -14,36}};
static const Pose AXE_DN = {{-6,64, -4,55, 1,35, 19,39, 36,23, -4,18, -6,0,  4,44, 13,50, -15,46, -12,38}};
static const Pose GRAB   = {{15,58, 11,50, 0,31, 12,18, 17,0, -10,17, -18,0, 22,46, 35,42, 20,40, 33,34}};
static const Pose BLOCK  = {{-2,64, -3,55, -4,33, 8,18, 11,0, -11,17, -15,0, 9,48, 9,65,   6,44, 7,61}};
static const Pose HURT   = {{-11,62, -8,54, -2,33, 7,18, 11,0, -11,17, -15,0, -2,43, 6,40, -17,44, -20,34}};
static const Pose DOWN   = {{-38,7, -29,7, -6,7,  8,14, 22,3,  7,6, 30,3,    -30,2, -38,2, -18,3, -8,2}};
static const Pose JUMP   = {{3,66, 1,57, -1,36, 11,28, 6,13, -5,23, -13,13,  10,46, 17,58,  1,45, 9,57}};

enum Move { NONE, M_PUNCH, M_KICK, M_SPECIAL };
struct Fighter {
    int hero, hp, wins = 0;
    float x, y = 0, vy = 0;
    int face = 1, move = NONE, t = 0, stun = 0, down = 0, cool = 0, anim = 0;
    bool block = false, hitDone = false, walking = false;
    Pose pose = IDLE;
};
struct Input { float x = 0; bool up = false, block = false, punch = false, kick = false, special = false; };
struct Timing { int start, active, rec, dmg, reach; };
static Timing timing(const Fighter& f) {
    if (f.move == M_PUNCH) return {6, 5, 11, 6, 40};
    if (f.move == M_KICK) return {11, 6, 17, 10, 44};
    if (f.hero == 0) return {24, 8, 24, 22, 44}; // какато: долгий замах, пробивает блок
    return {14, 8, 30, 22, 39};                  // бросок: блок не спасает
}

static Fighter F[2];
static float shake = 0;

static void update(Fighter& a, Fighter& b, const Input& in) {
    if (a.cool > 0) a.cool--;
    a.anim++;
    if (a.y > 0 || a.vy > 0) { a.y += a.vy; a.vy -= 0.34f; if (a.y <= 0) a.y = a.vy = 0; }
    a.walking = a.block = false;
    if (a.hp <= 0) return;
    if (a.down > 0) { a.down--; return; }
    if (a.stun > 0) { a.stun--; return; }
    if (a.move == NONE) {
        a.face = b.x >= a.x ? 1 : -1;
        if (in.punch) a.move = M_PUNCH;
        else if (in.kick) a.move = M_KICK;
        else if (in.special && a.cool == 0 && a.y == 0) { a.move = M_SPECIAL; a.cool = 240; sound(330, 180, 0.1f); }
        if (a.move) { a.t = 0; a.hitDone = false; return; }
        a.block = a.y == 0 && in.block;
        if (!a.block && std::fabs(in.x) > 0.35f) { a.x += (in.x > 0 ? 1 : -1) * HEROES[a.hero].speed; a.walking = true; }
        if (in.up && a.y == 0 && !a.block) a.vy = 5.2f;
    } else {
        Timing m = timing(a);
        a.t++;
        bool throwing = a.move == M_SPECIAL && a.hero == 1;
        if (throwing && a.t < m.start && std::fabs(b.x - a.x) > 24) a.x += a.face * 2.2f; // рывок
        float dist = (b.x - a.x) * a.face;
        if (!a.hitDone && a.t >= m.start && a.t < m.start + m.active && dist > -4 && dist < m.reach &&
            std::fabs(a.y - b.y) < 32 && b.down == 0 && b.hp > 0) {
            a.hitDone = true;
            bool guarded = b.block && a.move != M_SPECIAL;
            b.hp = std::max(0, b.hp - (guarded ? 1 : m.dmg));
            b.move = NONE;
            b.stun = guarded ? 8 : 18;
            b.x += a.face * (guarded ? 5 : 9);
            if (!guarded && a.move == M_SPECIAL) { b.down = 55; b.stun = 0; shake = 8; }
            sound(guarded ? 500 : 110, a.move == M_SPECIAL ? 260 : 90, guarded ? 0.15f : 0.7f);
        }
        if (a.t >= m.start + m.active + m.rec) a.move = NONE;
    }
    a.x = std::max(20.0f, std::min(300.0f, a.x));
}

static Pose target(const Fighter& a) {
    if (a.hp <= 0 || a.down > 0) return DOWN;
    if (a.stun > 0) return a.block ? BLOCK : HURT;
    if (a.move) {
        Timing m = timing(a);
        if (a.move == M_PUNCH) return a.t >= m.start - 2 && a.t < m.start + m.active + 3 ? PUNCH : IDLE;
        if (a.move == M_KICK) return a.t >= m.start - 3 && a.t < m.start + m.active + 4 ? KICK : STEP;
        if (a.hero == 1) return a.t < m.start + m.active + 12 ? GRAB : IDLE;
        return a.t < m.start ? AXE_UP : a.t < m.start + m.active + 10 ? AXE_DN : IDLE;
    }
    if (a.block) return BLOCK;
    if (a.y > 0) return JUMP;
    if (a.walking) return (a.anim / 9) % 2 ? STEP : IDLE;
    Pose p = IDLE; // дыхание
    float s = std::sin(a.anim * 0.08f);
    for (int i : {1, 3, 17, 21}) p.p[i] += s;
    return p;
}

static void drawFighter(Fighter& a) {
    const Hero& h = HEROES[a.hero];
    Pose to = target(a);
    float blend = a.move ? 0.45f : 0.3f;
    for (int i = 0; i < 22; i++) a.pose.p[i] += (to.p[i] - a.pose.p[i]) * blend;
    auto X = [&](int j) { return a.x + a.face * a.pose.p[j * 2] * h.scale; };
    auto Y = [&](int j) { return 158 - a.y - a.pose.p[j * 2 + 1] * h.scale; };
    auto limb = [&](int i, int j, float r, Col c) { // толстая линия с тёмным контуром
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k <= 12; k++)
                disc(X(i) + (X(j) - X(i)) * k / 12, Y(i) + (Y(j) - Y(i)) * k / 12, pass ? r : r + 1, pass ? c : Col{30, 22, 24});
    };
    rect((int)a.x - 16, 157, 32, 3, {60, 40, 34});
    Col arm2 = {(Uint8)(h.skin.r - 30), (Uint8)(h.skin.g - 28), (Uint8)(h.skin.b - 24)};
    Col leg2 = {(Uint8)(h.pants.r * 4 / 5), (Uint8)(h.pants.g * 4 / 5), (Uint8)(h.pants.b * 4 / 5)};
    // дальняя рука и нога
    limb(1, 9, 3, arm2); limb(9, 10, 3, arm2);
    limb(2, 5, 4.5f, leg2); limb(5, 6, 3.5f, leg2);
    limb(1, 2, 7, h.top); // корпус: кимоно без рукавов или голый торс
    limb(2, 3, 5, h.pants); limb(3, 4, 4, h.pants);
    disc(X(4), Y(4), 3, h.skin);
    disc(X(6), Y(6), 3, arm2);
    if (h.jacket) { // ворот кимоно и чёрный пояс с концами
        color({150, 150, 146});
        SDL_RenderDrawLine(ren, (int)X(1) - 3 * a.face, (int)Y(1), (int)X(2) + 3 * a.face, (int)Y(2) - 6);
        SDL_RenderDrawLine(ren, (int)X(1) + 4 * a.face, (int)Y(1) + 1, (int)X(2) - a.face, (int)Y(2) - 9);
    }
    rect((int)X(2) - 7, (int)Y(2) - 4, 15, 4, h.belt);
    if (h.jacket) { rect((int)X(2) + 2 * a.face, (int)Y(2), 2, 9, h.belt); rect((int)X(2) + 5 * a.face, (int)Y(2), 2, 7, h.belt); }
    // голова
    disc(X(0), Y(0), 8, {30, 22, 24});
    disc(X(0), Y(0), 7, h.skin);
    rect((int)X(0) - 6, (int)Y(0) - 8, 13, a.hero == 0 ? 4 : 3, h.hair);
    rect((int)X(0) - (a.face > 0 ? 7 : -4), (int)Y(0) - 6, 3, 6, h.hair);
    rect((int)X(0) + 3 * a.face, (int)Y(0) - 2, 2, 2, {30, 22, 24});
    // ближняя рука
    limb(1, 7, 3.5f, h.skin); limb(7, 8, 3, h.skin);
    disc(X(8), Y(8), 3.5f, h.skin);
}

// ---------------------------------------------------------------- бот
static Input botInput(const Fighter& me, const Fighter& foe, int level) {
    static Input in;
    static int wait = 0;
    if (--wait > 0) { Input h = in; h.punch = h.kick = h.special = h.up = false; return h; }
    wait = 26 - level * 7;
    in = Input();
    float d = std::fabs(foe.x - me.x), dir = foe.x > me.x ? 1.0f : -1.0f;
    int r = std::rand() % 100;
    if (foe.move && d < 55 && r < 20 + level * 22) in.block = true;
    else if (d > 40) { in.x = dir; in.up = r < 5; }
    else if (me.cool == 0 && r < 8 + level * 7) in.special = true;
    else if (r < 40 + level * 10) in.punch = true;
    else if (r < 65 + level * 10) in.kick = true;
    else in.x = -dir;
    return in;
}

// ---------------------------------------------------------------- управление
static PadState pads[2];
static Input readPad(int i, u64& down) {
    padUpdate(&pads[i]);
    down = padGetButtonsDown(&pads[i]);
    u64 held = padGetButtons(&pads[i]);
    u32 style = padGetStyleSet(&pads[i]);
    Input in;
    u64 punch, kick, special, block;
    if (style & HidNpadStyleTag_NpadJoyLeft) { // левый джойкон боком
        HidAnalogStickState s = padGetStickPos(&pads[i], 0);
        in.x = -s.y / 32767.0f;
        in.up = s.x > 18000;
        punch = HidNpadButton_Up; kick = HidNpadButton_Left; special = HidNpadButton_Right; block = HidNpadButton_Down;
    } else if (style & HidNpadStyleTag_NpadJoyRight) { // правый джойкон боком
        HidAnalogStickState s = padGetStickPos(&pads[i], 1);
        in.x = s.y / 32767.0f;
        in.up = s.x < -18000;
        punch = HidNpadButton_B; kick = HidNpadButton_A; special = HidNpadButton_Y; block = HidNpadButton_X;
    } else { // Pro Controller или обе половинки в консоли
        HidAnalogStickState s = padGetStickPos(&pads[i], 0);
        in.x = held & HidNpadButton_Left ? -1 : held & HidNpadButton_Right ? 1 : s.x / 32767.0f;
        in.up = s.y > 18000 || (held & HidNpadButton_Up);
        punch = HidNpadButton_Y; kick = HidNpadButton_B; special = HidNpadButton_X; block = HidNpadButton_A;
    }
    in.punch = down & punch;
    in.kick = down & kick;
    in.special = down & special;
    in.block = held & (block | HidNpadButton_LeftSL | HidNpadButton_LeftSR | HidNpadButton_RightSL | HidNpadButton_RightSR | HidNpadButton_R);
    return in;
}

// ---------------------------------------------------------------- арена и экраны
static void arena() {
    rect(0, 0, 320, 180, {38, 24, 30});
    for (int x = 8; x < 320; x += 52) { rect(x, 22, 40, 82, {214, 202, 176}); rect(x + 19, 22, 2, 82, {96, 62, 44}); rect(x, 62, 40, 2, {96, 62, 44}); }
    rect(0, 104, 320, 8, {86, 52, 36});
    for (int i = 0; i < 42; i++) rect((i * 37) % 320, 92 + i % 3 * 3, 9, 12, {(Uint8)(40 + i % 4 * 14), 30, 38}); // зрители
    rect(0, 112, 320, 68, {168, 118, 72});
    for (int y = 120; y < 180; y += 12) rect(0, y, 320, 1, {136, 92, 56});
    for (int k = 0; k < 3; k++) rect(0, 112 + k * 9, 320, 1, k == 1 ? Col{230, 230, 224} : Col{176, 36, 40}); // канаты
}

int main(int, char**) {
    romfsInit();
    padConfigureInput(2, HidNpadStyleSet_NpadStandard);
    hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    hidSetNpadJoyAssignmentModeSingleByDefault(HidNpadIdType_No1);
    hidSetNpadJoyAssignmentModeSingleByDefault(HidNpadIdType_No2);
    padInitialize(&pads[0], HidNpadIdType_No1, HidNpadIdType_Handheld);
    padInitialize(&pads[1], HidNpadIdType_No2);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0 || TTF_Init() != 0) return 1;
    SDL_Window* win = SDL_CreateWindow("Dojo", 0, 0, 1280, 720, 0);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    // бой рисуется в 320x180 и растягивается в 4 раза - получается пиксель-арт
    SDL_Texture* pix = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, 320, 180);
    const int sizes[3] = {24, 36, 72};
    for (int i = 0; i < 3; i++) fonts[i] = TTF_OpenFont("romfs:/DejaVuSans.ttf", sizes[i]);
    if (!ren || !pix || !fonts[0] || !fonts[1] || !fonts[2]) return 1;
    SDL_AudioSpec want;
    SDL_zero(want);
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    audio = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (audio) SDL_PauseAudioDevice(audio, 0);

    enum { MENU, SELECT, FIGHT } screen = MENU;
    bool versus = true, paused = false;
    int item = 0, level = 1, pick[2] = {0, 1}, timer = 0, intro = 0, over = 0;
    F[0].x = 100; F[1].x = 220; F[1].hero = 1;
    auto round = [&]() {
        for (int i = 0; i < 2; i++) {
            int w = F[i].wins;
            F[i] = Fighter();
            F[i].wins = w; F[i].hero = pick[i]; F[i].hp = HEROES[pick[i]].hp;
            F[i].x = i ? 220 : 100; F[i].face = i ? -1 : 1;
        }
        timer = 60 * 60; intro = 90; over = 0;
    };
    bool run = true;
    while (run && appletMainLoop()) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_QUIT) run = false;
        u64 d[2];
        Input in[2] = {readPad(0, d[0]), readPad(1, d[1])};
        u64 any = d[0] | d[1];
        static bool held[2] = {false, false};
        int nav[2] = {0, 0}, vert = 0; // шаг стика по горизонтали и вертикали
        for (int i = 0; i < 2; i++) {
            bool tilt = std::fabs(in[i].x) > 0.5f || in[i].up;
            u32 st = padGetStyleSet(&pads[i]);
            HidAnalogStickState s = padGetStickPos(&pads[i], st & HidNpadStyleTag_NpadJoyRight ? 1 : 0);
            float v = st & HidNpadStyleTag_NpadJoyLeft ? s.x : st & HidNpadStyleTag_NpadJoyRight ? -s.x : s.y;
            if (std::fabs(v) > 18000) tilt = true;
            if (tilt && !held[i]) {
                if (std::fabs(v) > 18000) vert = v > 0 ? -1 : 1;
                else nav[i] = in[i].x > 0 ? 1 : -1;
            }
            held[i] = tilt;
        }
        const u64 OK = HidNpadButton_A | HidNpadButton_X | HidNpadButton_Right | HidNpadButton_Down;
        const u64 PAUSE = HidNpadButton_Plus | HidNpadButton_Minus;

        if (screen == MENU) {
            if (any & HidNpadButton_Plus) run = false;
            item = (item + vert + 3) % 3;
            if (item == 2 && (nav[0] || nav[1])) level = (level + nav[0] + nav[1] + 3) % 3;
            if (any & OK) {
                if (item < 2) { versus = item == 0; screen = SELECT; }
                else level = (level + 1) % 3;
            }
        } else if (screen == SELECT) {
            if (nav[0]) pick[0] ^= 1;
            if (nav[1]) pick[versus ? 1 : 0] ^= 1;
            if (any & PAUSE) screen = MENU;
            else if (any & OK) { F[0].wins = F[1].wins = 0; paused = false; round(); screen = FIGHT; }
        } else {
            bool matchOver = F[0].wins == 2 || F[1].wins == 2;
            if (any & PAUSE) paused = !paused;
            else if (paused && (any & HidNpadButton_L)) screen = MENU;
            if (paused) { if (any & OK) screen = MENU; }
            else if (intro > 0) intro--;
            else if (over > 0) {
                Input none;
                update(F[0], F[1], none);
                update(F[1], F[0], none);
                if (--over == 0 && !matchOver) round();
                else if (matchOver && over == 0) { if (any & OK) screen = SELECT; else over = 1; }
            } else {
                if (!versus) in[1] = botInput(F[1], F[0], level);
                update(F[0], F[1], in[0]);
                update(F[1], F[0], in[1]);
                if (F[0].y == 0 && F[1].y == 0 && std::fabs(F[0].x - F[1].x) < 18) { // не проходить насквозь
                    float push = F[0].x < F[1].x ? -1.0f : 1.0f;
                    F[0].x += push; F[1].x -= push;
                }
                if (F[0].hp <= 0 || F[1].hp <= 0 || --timer <= 0) {
                    float a = (float)F[0].hp / HEROES[pick[0]].hp, b = (float)F[1].hp / HEROES[pick[1]].hp;
                    if (a > b) F[0].wins++;
                    else if (b > a) F[1].wins++;
                    over = 150;
                    sound(196, 450, 0.05f);
                }
            }
        }

        SDL_SetRenderTarget(ren, pix);
        arena();
        if (screen == FIGHT) { drawFighter(F[0]); drawFighter(F[1]); }
        if (screen == SELECT)
            for (int i = 0; i < 2; i++) {
                F[i].hero = pick[i]; F[i].x = i ? 230 : 90; F[i].face = i ? -1 : 1;
                F[i].hp = 1; F[i].move = F[i].stun = F[i].down = 0; F[i].y = 0; F[i].anim++;
                drawFighter(F[i]);
            }
        SDL_SetRenderTarget(ren, nullptr);
        SDL_Rect dst = {shake > 0 ? (int)(std::sin(shake * 5) * shake) : 0, 0, 1280, 720};
        if (shake > 0) shake -= 0.5f;
        color({0, 0, 0});
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, pix, nullptr, &dst);

        const Col white = {255, 255, 255}, gold = {255, 206, 80}, dim = {200, 190, 180};
        if (screen == MENU) {
            rect(340, 90, 600, 540, {24, 16, 20});
            text("ДОДЗЁ", 2, gold, 640, 165);
            const char* lv[3] = {"лёгкий", "средний", "сильный"};
            std::string rows[3] = {"Бой вдвоём", "Против бота", std::string("Бот: ") + lv[level]};
            for (int i = 0; i < 3; i++) {
                rect(400, 250 + i * 90, 480, 70, i == item ? Col{160, 34, 40} : Col{52, 36, 42});
                text(rows[i], 1, white, 640, 285 + i * 90);
            }
            text("Для боя вдвоём снимите оба джойкона и держите боком", 0, dim, 640, 550);
            text("Стик - выбор, правая кнопка - ОК, + выход", 0, dim, 640, 590);
        } else if (screen == SELECT) {
            text("Выбор бойца", 2, gold, 640, 70);
            for (int i = 0; i < 2; i++) {
                int x = i ? 920 : 360;
                text(i ? (versus ? "Игрок 2" : "Бот") : "Игрок 1", 0, dim, x, 150);
                text(std::string("< ") + HEROES[pick[i]].name + " >", 1, white, x, 190);
                text(std::string("Приём: ") + HEROES[pick[i]].special, 0, gold, x, 670);
            }
            text("Правая кнопка - в бой", 0, white, 640, 360);
        } else {
            for (int i = 0; i < 2; i++) {
                int x = i ? 710 : 50, w = 520 * std::max(0, F[i].hp) / HEROES[F[i].hero].hp;
                rect(x - 4, 26, 528, 34, {20, 14, 16});
                rect(i ? x : x + 520 - w, 30, w, 26, {230, 170, 40});
                text(HEROES[F[i].hero].name, 0, white, x + 260, 82);
                for (int k = 0; k < 2; k++) rect(i ? x + k * 30 : x + 500 - k * 30, 100, 18, 18, k < F[i].wins ? gold : Col{70, 50, 56});
                text(F[i].cool ? "приём заряжается" : HEROES[F[i].hero].special, 0, F[i].cool ? dim : gold, x + 260, 690);
            }
            text(std::to_string((timer + 59) / 60), 1, white, 640, 44);
            if (intro > 0) text(intro > 30 ? "Приготовились!" : "Хадзимэ!", 2, gold, 640, 250);
            if (over > 0 || paused) {
                std::string msg = paused ? "Пауза" : F[0].hp <= 0 || F[1].hp <= 0 ? "Иппон!" : "Время!";
                if (!paused && (F[0].wins == 2 || F[1].wins == 2)) msg = std::string("Победил ") + HEROES[F[F[1].wins == 2].hero].name + "!";
                text(msg, 2, gold, 640, 250);
                if (paused) text("+ продолжить, правая кнопка - в меню", 0, white, 640, 320);
                else if (over == 1) text("Правая кнопка - дальше", 0, white, 640, 320);
            }
        }
        SDL_RenderPresent(ren);
    }
    hidSetNpadJoyAssignmentModeDual(HidNpadIdType_No1);
    hidSetNpadJoyAssignmentModeDual(HidNpadIdType_No2);
    if (audio) SDL_CloseAudioDevice(audio);
    TTF_Quit();
    SDL_Quit();
    romfsExit();
    return 0;
}
