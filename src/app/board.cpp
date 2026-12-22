#include "board.h"

#include <algorithm>
#include <cmath>

namespace kk {
namespace {

struct Draw {
    ImDrawList* d;
    Surface& s;
    const BoardView& v;

    ImU32 col(Color c, float a = 1) const { return IM_COL32(c.r, c.g, c.b, int(255 * a * v.opacity)); }
    float snap(float x) const { return std::round(x * s.px) / s.px; } // to a whole pixel
    int pixels(float x) const { return int(std::lround(x * s.px)); }
    ImVec2 at(double x, double y) const { return {snap(v.at.x + float(x) * v.scale), snap(v.at.y + float(y) * v.scale)}; }

    static bool isRect(const std::vector<Point>& o, Rect r) {
        if (o.size() != 4) return false;
        bool corner[4] = {};
        for (auto& p : o) {
            if ((p.x != r.x && p.x != r.x + r.w) || (p.y != r.y && p.y != r.y + r.h)) return false;
            corner[(p.x != r.x) + 2 * (p.y != r.y)] = true;
        }
        return corner[0] && corner[1] && corner[2] && corner[3];
    }

    static bool convex(const std::vector<ImVec2>& p) {
        int sign = 0;
        for (size_t i = 0, n = p.size(); i < n; ++i) {
            ImVec2 a = p[i], b = p[(i + 1) % n], c = p[(i + 2) % n];
            float z = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
            int now = (z > 0) - (z < 0);
            if (now && sign && now != sign) return false;
            if (now) sign = now;
        }
        return true;
    }

    void shape(const Element& e, const Look& k) {
        Rect r = e.bounds();
        ImVec2 a = at(r.x, r.y), b = at(r.x + r.w, r.y + r.h);
        float line = k.showOutline && k.outlineWidth > 0 ? std::max(1 / s.px, snap(float(k.outlineWidth) * v.scale)) : 0;

        fs::path file = findImage(v.root, v.category, v.keyboard, k.image);
        SDL_Texture* image = s.images->get(file, pixels(b.x - a.x), pixels(b.y - a.y));
        if (image) d->AddImage(ImTextureID(intptr_t(image)), a, b, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, int(255 * v.opacity)));

        if (isRect(e.outline, r)) { // whole pixels: no soft edges
            if (!image) d->AddRectFilled(a, b, col(k.background));
            if (line > 0) {
                float o = std::floor(line * s.px / 2) / s.px, i = line - o;
                ImU32 c = col(k.outline);
                d->AddRectFilled({a.x - o, a.y - o}, {b.x + i, a.y + i}, c);
                d->AddRectFilled({a.x - o, b.y - o}, {b.x + i, b.y + i}, c);
                d->AddRectFilled({a.x - o, a.y + i}, {a.x + i, b.y - o}, c);
                d->AddRectFilled({b.x - o, a.y + i}, {b.x + i, b.y - o}, c);
            }
            return;
        }
        std::vector<ImVec2> p;
        float area = 0;
        for (auto& q : e.outline) {
            ImVec2 n{v.at.x + float(q.x) * v.scale, v.at.y + float(q.y) * v.scale};
            if (p.empty() || p.back().x != n.x || p.back().y != n.y) p.push_back(n);
        }
        while (p.size() > 1 && p.front().x == p.back().x && p.front().y == p.back().y) p.pop_back();
        if (p.size() < 3) return;
        for (size_t i = 0; i < p.size(); ++i) {
            auto &m = p[i], &n = p[(i + 1) % p.size()];
            area += m.x * n.y - n.x * m.y;
        }
        if (area < 0) std::reverse(p.begin(), p.end()); // the soft edge must be on the outside
        if (!image) {
            if (convex(p)) d->AddConvexPolyFilled(p.data(), int(p.size()), col(k.background));
            else d->AddConcavePolyFilled(p.data(), int(p.size()), col(k.background));
        }
        if (line > 0) d->AddPolyline(p.data(), int(p.size()), col(k.outline), line, ImDrawFlags_Closed);
    }

    void text(const std::string& t, Point center, const Look& k) {
        if (t.empty()) return;
        float em = k.font.size * 96 / 72 * v.scale;
        if (em < 4) return; // a smudge
        auto face = s.fonts->get(k.font);
        s.fonts->need(face, t);
        float size = em * face.emToSize;
        std::vector<std::string> lines(1);
        for (char c : t)
            if (c == '\n') lines.emplace_back();
            else if (c != '\r') lines.back() += c;
        float y = v.at.y + float(center.y) * v.scale - size * float(lines.size()) / 2;
        for (auto& l : lines) {
            float w = face.font->CalcTextSizeA(size, FLT_MAX, 0, l.data(), l.data() + l.size()).x;
            ImVec2 p{snap(v.at.x + float(center.x) * v.scale - w / 2), snap(y)};
            d->AddText(face.font, size, p, col(k.text), l.data(), l.data() + l.size());
            float thick = std::max(1 / s.px, snap(em / 14));
            if (k.font.style & 4) d->AddRectFilled({p.x, p.y + size * 0.88f}, {p.x + w, p.y + size * 0.88f + thick}, col(k.text));
            if (k.font.style & 8) d->AddRectFilled({p.x, p.y + size * 0.55f}, {p.x + w, p.y + size * 0.55f + thick}, col(k.text));
            y += size;
        }
    }

    void mouse(const Element& e) {
        const MouseStyle& m = v.style->mouseLook(e.id);
        ImVec2 c{v.at.x + float(e.center.x) * v.scale, v.at.y + float(e.center.y) * v.scale};
        float r = float(e.radius) * v.scale;
        double vx = v.state ? v.state->speedX() : 0, vy = v.state ? v.state->speedY() : 0;
        double speed = std::hypot(vx, vy);
        if (v.mousePointer == 0) {
            float dot = std::max(2.f, 5 * v.scale), reach = r - dot;
            double k = v.mouseSensitivity / 50.0 * reach, x = vx * k, y = vy * k, far = std::hypot(x, y);
            if (far > reach) x *= reach / far, y *= reach / far;
            d->AddCircleFilled(c, r, col(m.outer), 0);
            // At rest it has the colour of the disc, as in the first version.
            if (speed * v.mouseSensitivity / 50 > 0.02) d->AddCircleFilled({c.x + float(x), c.y + float(y)}, dot, col(m.inner), 0);
            return;
        }
        // The pointer of the original NohBoard.
        float small = r / 5, length = float(std::min(1.0, v.mouseSensitivity / 100.0 * speed)) * r, t = length / r;
        auto mix = [&](uint8_t a, uint8_t b) { return uint8_t(a * (1 - t) + b * t); };
        Color tip{mix(m.inner.r, m.outer.r), mix(m.inner.g, m.outer.g), mix(m.inner.b, m.outer.b)};
        d->AddCircle(c, r, col(m.inner), 0, std::max(1.f, float(m.outlineWidth) * v.scale));
        if (length >= 1) {
            float angle = float(std::atan2(vy, vx)), half = 10 * 3.14159265f / 180;
            d->PathLineTo(c);
            d->PathArcTo(c, length, angle - half, angle + half, 8);
            int from = d->VtxBuffer.Size;
            d->PathFillConvex(IM_COL32_WHITE);
            for (int i = from; i < d->VtxBuffer.Size; ++i) { // from the colour in the middle to the one at the edge
                auto& p = d->VtxBuffer[i];
                float f = std::clamp(std::hypot(p.pos.x - c.x, p.pos.y - c.y) / length, 0.f, 1.f);
                auto b = [&](uint8_t x, uint8_t y) { return int(x * (1 - f) + y * f); };
                int a = int(p.col >> IM_COL32_A_SHIFT);
                p.col = IM_COL32(b(m.inner.r, tip.r), b(m.inner.g, tip.g), b(m.inner.b, tip.b), int(a * v.opacity));
            }
            d->AddCircleFilled({c.x + std::cos(angle) * r, c.y + std::sin(angle) * r}, small, col(tip), 0);
        }
        d->AddCircleFilled(c, small, col(m.inner), 0);
    }

    void run() {
        const Layout& l = *v.layout;
        ImVec2 a = at(0, 0), b = at(l.width, l.height);
        if (v.background) {
            d->AddRectFilled(a, b, col(v.style->background));
            fs::path file = findImage(v.root, v.category, v.keyboard, v.style->backgroundImage);
            if (SDL_Texture* t = s.images->get(file, pixels(b.x - a.x), pixels(b.y - a.y)))
                d->AddImage(ImTextureID(intptr_t(t)), a, b, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, int(255 * v.opacity)));
        }
        for (auto& e : l.elements) {
            if (e.kind == Kind::MouseSpeed) {
                mouse(e);
                continue;
            }
            const Look& k = v.style->look(e.id, v.state && v.state->pressed(e, l));
            shape(e, k);
            // The first version ignored the text place of mouse buttons and the wheel, so files made
            // with it can have one that is far off. Then the text belongs in the middle.
            Point t = e.textPos;
            if (e.kind != Kind::Key)
                if (Rect r = e.bounds(); !r.contains(t)) t = {r.x + r.w / 2, r.y + r.h / 2};
            if (e.kind == Kind::Scroll && v.scrollCount && v.state) {
                int n = 0;
                for (int c : e.codes) n += v.state->scrollCount(c);
                if (n) {
                    text(std::to_string(n), t, k);
                    continue;
                }
            }
            text(v.state ? v.state->textOf(e) : e.text, t, k);
        }
    }
};

} // namespace

void drawBoard(ImDrawList* d, Surface& s, const BoardView& v) {
    if (v.layout && v.style) Draw{d, s, v}.run();
}

void elementPath(ImDrawList* d, const Element& e, ImVec2 at, float k) {
    d->PathClear();
    if (e.kind == Kind::MouseSpeed) {
        d->PathArcTo({at.x + float(e.center.x) * k, at.y + float(e.center.y) * k}, float(e.radius) * k, 0, 6.2831853f, 64);
        return;
    }
    for (auto& p : e.outline) d->PathLineTo({at.x + float(p.x) * k, at.y + float(p.y) * k});
}

} // namespace kk
