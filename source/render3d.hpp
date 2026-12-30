#pragma once
// Простое 3D поверх SDL2: фигуры из гранёных "труб", плоское освещение, сортировка по глубине
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <vector>
namespace r3 {
struct V { float x, y, z; };
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V norm(V a) { float l = std::sqrt(dot(a, a)); return l > 1e-4f ? a * (1 / l) : V{0, 1, 0}; }
static V lerp(V a, V b, float k) { return a + (b - a) * k; }

struct Tri { SDL_Vertex v[3]; float depth; };
static std::vector<Tri> tris;
static float camX = 160, camD = 260, yaw = 0, shakeX = 0;

static V view(V p) { // камера: поворот вокруг центра боя и лёгкий наклон сверху
    p = p - V{camX, 38, 0};
    float c = std::cos(yaw), s = std::sin(yaw);
    V q = {p.x * c - p.z * s, p.y, p.x * s + p.z * c};
    return {q.x, q.y * 0.99f + q.z * 0.12f, q.z * 0.99f - q.y * 0.12f + camD};
}
static void tri(V a, V b, V c, SDL_Color col, float bias = 0) {
    V p[3] = {view(a), view(b), view(c)};
    Tri t;
    for (int i = 0; i < 3; i++) {
        float z = std::max(20.0f, p[i].z);
        t.v[i] = {{640 + shakeX + p[i].x * 900 / z, 390 - p[i].y * 900 / z}, col, {0, 0}};
    }
    t.depth = (p[0].z + p[1].z + p[2].z) / 3 - bias;
    tris.push_back(t);
}
static SDL_Color lit(SDL_Color c, V n) {
    float k = 0.55f + 0.5f * std::max(0.0f, dot(norm(n), norm({-0.35f, 0.75f, -0.6f})));
    auto f = [k](int v) { return (Uint8)std::min(255, (int)(v * k)); };
    return {f(c.r), f(c.g), f(c.b), 255};
}
// гранёная труба от a до b; radius: ru вдоль hint, rv поперёк
static void tube(V a, V b, float au, float av, float bu, float bv, SDL_Color c, V hint = {0, 0, 1}) {
    V ax = norm(b - a), u = norm(hint - ax * dot(hint, ax)), w = cross(ax, u);
    const int N = 8;
    for (int i = 0; i < N; i++) {
        float t0 = i * 6.2832f / N, t1 = (i + 1) * 6.2832f / N, tm = (t0 + t1) / 2;
        auto ring = [&](V o, float ru, float rv, float t) { return o + u * (std::cos(t) * ru) + w * (std::sin(t) * rv); };
        V p = ring(a, au, av, t0), q = ring(a, au, av, t1), r = ring(b, bu, bv, t1), s = ring(b, bu, bv, t0);
        SDL_Color col = lit(c, u * std::cos(tm) + w * std::sin(tm));
        tri(p, q, r, col);
        tri(p, r, s, col);
        tri(a, p, q, lit(c, ax * -1));
        tri(b, s, r, lit(c, ax));
    }
}
static void limb(V a, V b, float ra, float rb, SDL_Color c) { tube(a, b, ra, ra, rb, rb, c); }
static void ball(V o, float rx, float ry, SDL_Color c) {
    const float k[5] = {-1, -0.65f, 0, 0.65f, 1}, w[5] = {0.3f, 0.78f, 1, 0.78f, 0.3f};
    for (int i = 0; i < 4; i++) tube(o + V{0, k[i] * ry, 0}, o + V{0, k[i + 1] * ry, 0}, rx * w[i], rx * w[i], rx * w[i + 1], rx * w[i + 1], c);
}
static void flush(SDL_Renderer* ren) {
    std::stable_sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return a.depth > b.depth; });
    static std::vector<SDL_Vertex> out;
    out.clear();
    for (auto& t : tris) out.insert(out.end(), t.v, t.v + 3);
    if (!out.empty()) SDL_RenderGeometry(ren, nullptr, out.data(), (int)out.size(), nullptr, 0);
    tris.clear();
}
static void quad(V a, V b, V c, V d, SDL_Color col, float bias = 0) { tri(a, b, c, col, bias); tri(a, c, d, col, bias); }

static void arena(SDL_Renderer* ren) {
    // прожекторы в тёмном зале
    for (int i = 0; i < 9; i++) {
        float x = 100 + i * 135.0f, y = 190 - (i % 3) * 25.0f;
        quad({x - 160, y, 260}, {x - 154, y + 7, 260}, {x - 148, y, 260}, {x - 154, y - 7, 260}, {255, 236, 205, 255});
    }
    quad({-10, -3, -120}, {330, -3, -120}, {330, -3, 70}, {-10, -3, 70}, {196, 182, 158, 255});
    flush(ren);
    for (float x : {-10.0f, 330.0f}) limb({x, -3, 70}, {x, 46, 70}, 3, 3, {170, 30, 36, 255});
    for (int k = 0; k < 3; k++)
        limb({-10, 14 + k * 14.0f, 70}, {330, 14 + k * 14.0f, 70}, 0.9f, 0.9f, k == 1 ? SDL_Color{225, 225, 220, 255} : SDL_Color{170, 30, 36, 255});
    flush(ren);
}

// p: пары (вперёд, вверх) как в Pose; hero 0 - Хуг, 1 - Фёдор
static void fighter(const float* p, float fx, float fy, int face, int hero) {
    const bool andy = hero == 0;
    const float sc = andy ? 1.04f : 1.0f;
    auto J = [&](int j, float z) { return V{fx + face * p[j * 2] * sc, fy + p[j * 2 + 1] * sc, z}; };
    const SDL_Color skin = andy ? SDL_Color{222, 160, 118, 255} : SDL_Color{232, 178, 144, 255};
    const SDL_Color hair = andy ? SDL_Color{58, 38, 26, 255} : SDL_Color{138, 102, 70, 255};
    const SDL_Color gi = {240, 236, 226, 255}, black = {22, 20, 22, 255}, red = {176, 30, 36, 255}, wrap = {250, 248, 242, 255};
    const SDL_Color pants = andy ? gi : black;
    V head = J(0, 0), neck = J(1, 0), hip = J(2, 0);
    V fr = norm({face * 0.7f, 0, -0.72f}), side = norm(cross({0, 1, 0}, fr)); // корпус и лицо чуть к зрителю
    // ноги: ближняя (z<0) и дальняя
    for (int n = 0; n < 2; n++) {
        float z = n ? 5.5f : -5.5f;
        V h = J(2, z * 0.8f), k = J(n ? 5 : 3, z), f = J(n ? 6 : 4, z);
        limb(h, k, 5.6f, 4.0f, pants);
        limb(k, f, 4.0f, andy ? 3.4f : 2.4f, andy ? gi : skin);
        limb(f, f + V{face * 7.0f, 0, 0}, 2.7f, 1.8f, skin);
    }
    // корпус
    V waist = lerp(hip, neck, 0.2f), chest = lerp(hip, neck, 0.72f);
    tube(hip, waist, 6.5f, 5, 6.2f, 4.6f, pants, side);
    tube(waist, chest, 6.8f, 4.6f, 9.6f, 6.0f, andy ? gi : skin, side);
    tube(chest, neck, 9.6f, 6.0f, 6.5f, 3.6f, andy ? gi : skin, side);
    tube(waist + V{0, -1.6f, 0}, waist + V{0, 1.8f, 0}, 7.2f, 5.4f, 7.2f, 5.4f, andy ? black : red, side);
    auto on = [&](float up, float s, float out) { return lerp(hip, neck, up) + side * s + fr * out; };
    if (andy) {
        quad(on(0.99f, -3.2f, 4.2f), on(0.99f, 3.2f, 4.2f), on(0.62f, 0.4f, 6.2f), on(0.62f, -0.4f, 6.2f), skin, 7); // открытая грудь
        for (float s : {-3.4f, 3.4f}) // отвороты кимоно
            quad(on(1.0f, s, 4.4f), on(1.0f, s * 1.5f, 4.2f), on(0.34f, -s * 0.5f, 6.0f), on(0.34f, -s * 0.1f, 6.0f), {214, 208, 196, 255}, 8);
        for (int k = 0; k < 3; k++) { // чёрная надпись на левой стороне груди
            float u = 0.8f - k * 0.075f;
            quad(on(u, 4.2f, 6.1f), on(u, 6.8f, 5.6f), on(u - 0.035f, 6.4f, 5.7f), on(u - 0.05f, 4.6f, 6.1f), black, 9);
        }
        for (float s : {1.2f, 4.0f}) { // свисающие концы пояса
            V a = on(0.2f, s, 5.8f);
            limb(a, a + V{face * 1.0f, -13, -1}, 1.1f, 1.1f, black);
        }
    }
    limb(neck, lerp(neck, head, 0.6f), 3.3f, 3.0f, skin);
    // голова
    V o = head + V{0, 1, 0};
    ball(o, 5.6f, 7.0f, skin);
    ball(o + V{0, 4.2f, 0} - fr * 1.0f, 5.8f, andy ? 3.8f : 2.9f, hair);
    ball(o - fr * 2.2f + V{0, 1.2f, 0}, 5.0f, 4.6f, hair);
    auto at = [&](float s, float up, float out) { return o + side * s + V{0, up, 0} + fr * out; };
    auto mark = [&](float s, float up, float w, float h, SDL_Color c) {
        quad(at(s - w, up + h, 5.9f), at(s + w, up + h, 5.9f), at(s + w, up - h, 5.9f), at(s - w, up - h, 5.9f), c, 6);
    };
    for (float s : {-2.1f, 2.1f}) {
        mark(s, 1.3f, 1.2f, 0.55f, black);  // глаза
        mark(s, 2.8f, 1.6f, 0.45f, hair);   // брови
    }
    limb(at(0, 1.4f, 5.2f), at(0, -1.4f, 6.8f), 0.7f, 1.2f, skin); // нос
    if (andy) {
        mark(0, -2.4f, 2.7f, 0.75f, hair);                  // усы
        for (float s : {-2.6f, 2.6f}) mark(s, -3.1f, 0.6f, 0.9f, hair);
        mark(0, -5.2f, 2.0f, 0.7f, {150, 104, 80, 255});    // щетина на подбородке
    }
    mark(0, -3.7f, 1.6f, 0.35f, {150, 80, 70, 255});        // рот
    // руки
    for (int n = 0; n < 2; n++) {
        float z = n ? 9.0f : -9.0f;
        V s = J(1, z) + V{0, -2.5f, 0}, e = J(n ? 9 : 7, z * 1.1f), h = J(n ? 10 : 8, z * 0.7f);
        ball(s, 4.0f, 3.8f, andy ? gi : skin);
        limb(s, e, 3.8f, 2.8f, skin);
        limb(e, h, 3.0f, 2.1f, skin);
        if (andy) {
            V cut = lerp(s, e, 0.45f);
            limb(s, cut, 4.5f, 4.2f, gi); // рукав с оборванным краем
            for (int k = 0; k < 4; k++) {
                V a = cut + V{(k - 1.5f) * 1.8f, -2.5f, n ? 3.0f : -3.6f};
                limb(a, a + V{0, -2.6f - k % 2 * 1.5f, 0}, 0.35f, 0.15f, gi);
            }
            limb(lerp(e, h, 0.6f), h, 2.7f, 2.8f, wrap); // бинты
        }
        ball(h, 3.2f, 3.0f, andy ? wrap : skin);
    }
}
}
