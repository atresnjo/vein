// Numbers, lengths, transforms and paths of SVG, after host/ios/svg.blood.
#include "svg.h"

namespace vein::pics::svg {

bool blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static bool digit(char c) { return c >= '0' && c <= '9'; }
Text trim(Text t) {
    while (!t.empty() && blank(t.front())) t.remove_prefix(1);
    while (!t.empty() && blank(t.back())) t.remove_suffix(1);
    return t;
}

void Scan::skip() { while (!end() && (blank(t[at]) || t[at] == ',')) at++; }
bool Scan::number(double &out) {
    skip();
    size_t p = at;
    const size_t e = t.size();
    double sign = 1, v = 0, unit = 1;
    bool any = false;
    if (p < e && (t[p] == '-' || t[p] == '+')) sign = t[p++] == '-' ? -1 : 1;
    for (; p < e && digit(t[p]); p++, any = true) v = v * 10 + (t[p] - '0');
    if (p < e && t[p] == '.') for (p++; p < e && digit(t[p]); p++, any = true) v += (t[p] - '0') * (unit /= 10);
    if (!any) return false;
    // `2em` is no power of ten.
    if (p + 1 < e && (t[p] | 32) == 'e' && (digit(t[p + 1]) || ((t[p + 1] == '-' || t[p + 1] == '+') && p + 2 < e && digit(t[p + 2])))) {
        p++;
        int s = 1, x = 0;
        if (!digit(t[p])) s = t[p++] == '-' ? -1 : 1;
        for (; p < e && digit(t[p]); p++) x = std::min(x * 10 + (t[p] - '0'), 60);
        v *= std::pow(10.0, s * x);
    }
    out = std::clamp(sign * v, -1e9, 1e9);
    at = p;
    return true;
}
bool Scan::flag(bool &out) {
    skip();
    if (now() != '0' && now() != '1') return false;
    out = t[at++] == '1';
    return true;
}
std::vector<double> numbers(Text t, size_t most) {
    std::vector<double> out;
    Scan s{t};
    for (double v; out.size() < most && s.number(v);) out.push_back(v);
    return out;
}
double length(Text t, double whole, double em, double none) {
    Scan s{t};
    double v;
    if (!s.number(v)) return none;
    const Text unit = t.substr(s.at);
    if (!unit.empty() && unit[0] == '%') return v / 100 * whole;
    if (unit.size() < 2) return v;
    const char u[] = {char(unit[0] | 32), char(unit[1] | 32), 0};
    const Text two = u;
    return two == "em" ? v * em : two == "ex" ? v * em / 2 : two == "re" || two == "pc" ? v * 16 : two == "pt" ? v * 4 / 3 : two == "in" ? v * 96 : two == "cm" ? v * 96 / 2.54 : two == "mm" ? v * 96 / 25.4 : v;
}
double share(Text t, double none) { return std::clamp(length(t, 1, 1, none), 0.0, 1.0); }

// ---- Geometry

void Box::add(P p) {
    if (null()) { x = p.x; y = p.y; w = h = 0; return; }
    const double r = std::max(right(), p.x), b = std::max(bottom(), p.y);
    x = std::min(x, p.x); y = std::min(y, p.y);
    w = r - x; h = b - y;
}
Box shared(const Box &a, const Box &b) {
    if (a.null() || b.null()) return {};
    const double x = std::max(a.x, b.x), y = std::max(a.y, b.y), r = std::min(a.right(), b.right()), z = std::min(a.bottom(), b.bottom());
    return r > x && z > y ? Box{x, y, r - x, z - y} : Box{};
}
Box M::box(const Box &r) const {
    Box o;
    if (!r.null()) for (P p : {P{r.x, r.y}, P{r.right(), r.y}, P{r.x, r.bottom()}, P{r.right(), r.bottom()}}) o.add((*this)(p));
    return o;
}
M M::inverse() const {
    const double k = a * d - b * c;
    if (std::abs(k) < 1e-18) return {};
    return {d / k, -b / k, -c / k, a / k, (c * f - d * e) / k, (b * e - a * f) / k};
}
M then(const M &p, const M &q) {
    return {p.a * q.a + p.b * q.c, p.a * q.b + p.b * q.d, p.c * q.a + p.d * q.c, p.c * q.b + p.d * q.d, p.e * q.a + p.f * q.c + q.e, p.e * q.b + p.f * q.d + q.f};
}
M turned(double angle) { const double c = std::cos(angle), s = std::sin(angle); return {c, s, -s, c, 0, 0}; }

M transformOf(Text t) {
    M m;
    Scan s{t};
    while (!s.end()) {
        s.skip();
        const size_t open = t.find('(', s.at);
        if (open == t.npos) break;
        const Text word = trim(t.substr(s.at, open - s.at));
        s.at = open + 1;
        double v[6] = {};
        int k = 0;
        while (!s.end() && s.now() != ')') {
            double x;
            if (!s.number(x)) { if (s.now() != ')') s.at++; continue; }
            if (k < 6) v[k++] = x;
            // px, deg
            while (!s.end() && ((s.now() | 32) >= 'a' && (s.now() | 32) <= 'z')) s.at++;
        }
        s.at++;
        M x;
        const double turn = v[0] * PI / 180;
        if (word == "matrix") { if (k == 6) x = {v[0], v[1], v[2], v[3], v[4], v[5]}; }
        else if (word == "translate") x = moved(v[0], v[1]);
        else if (word == "translateX") x = moved(v[0], 0);
        else if (word == "translateY") x = moved(0, v[0]);
        else if (word == "scale") x = sized(v[0], k > 1 ? v[1] : v[0]);
        else if (word == "scaleX") x = sized(v[0], 1);
        else if (word == "scaleY") x = sized(1, v[0]);
        else if (word == "rotate") x = then(then(moved(-v[1], -v[2]), turned(turn)), moved(v[1], v[2]));
        else if (word == "skewX") x = {1, 0, std::tan(turn), 1, 0, 0};
        else if (word == "skewY") x = {1, std::tan(turn), 0, 1, 0, 0};
        m = then(x, m);
    }
    return m;
}

// ---- Paths

const double ROUND = 0.5522847498307936; // of a quarter circle's curve

void Path::rect(const Box &r, double rx, double ry) {
    if (rx <= 0 || ry <= 0) { move({r.x, r.y}); line({r.right(), r.y}); line({r.right(), r.bottom()}); line({r.x, r.bottom()}); close(); return; }
    const double kx = rx * (1 - ROUND), ky = ry * (1 - ROUND), x = r.x, y = r.y, z = r.right(), b = r.bottom();
    move({x + rx, y});
    line({z - rx, y}); curve({z - kx, y}, {z, y + ky}, {z, y + ry});
    line({z, b - ry}); curve({z, b - ky}, {z - kx, b}, {z - rx, b});
    line({x + rx, b}); curve({x + kx, b}, {x, b - ky}, {x, b - ry});
    line({x, y + ry}); curve({x, y + ky}, {x + kx, y}, {x + rx, y});
    close();
}
void Path::ellipse(P c, double rx, double ry) {
    // From the right and clockwise, where dashes begin.
    const double kx = rx * ROUND, ky = ry * ROUND;
    move({c.x + rx, c.y});
    curve({c.x + rx, c.y + ky}, {c.x + kx, c.y + ry}, {c.x, c.y + ry});
    curve({c.x - kx, c.y + ry}, {c.x - rx, c.y + ky}, {c.x - rx, c.y});
    curve({c.x - rx, c.y - ky}, {c.x - kx, c.y - ry}, {c.x, c.y - ry});
    curve({c.x + kx, c.y - ry}, {c.x + rx, c.y - ky}, {c.x + rx, c.y});
    close();
}
Path Path::through(const M &m) const { Path p = *this; for (auto &one : p.points) one = m(one); return p; }

Box Path::bounds() const {
    Box b;
    P at, begun;
    size_t i = 0;
    for (size_t s = 0; s < steps.size(); s++) switch (steps[s]) {
        // A move that draws nothing covers nothing, unless there is no more to it.
        case MOVE: at = begun = points[i++]; if (s + 1 < steps.size() && steps[s + 1] != MOVE) b.add(at); break;
        case LINE: b.add(at = points[i++]); break;
        case CURVE: {
            const P p[4] = {at, points[i], points[i + 1], points[i + 2]};
            i += 3;
            b.add(p[3]);
            // Where it turns around, for each way.
            for (int way = 0; way < 2; way++) {
                auto of = [&](const P &q) { return way ? q.y : q.x; };
                const double u = of(p[1]) - of(p[0]), v = of(p[2]) - of(p[1]), w = of(p[3]) - of(p[2]);
                const double A = u - 2 * v + w, B = 2 * (v - u), C = u;
                double t[2] = {-1, -1};
                if (std::abs(A) < 1e-12) { if (std::abs(B) > 1e-12) t[0] = -C / B; }
                else if (const double D = B * B - 4 * A * C; D >= 0) { const double q = std::sqrt(D); t[0] = (-B + q) / (2 * A); t[1] = (-B - q) / (2 * A); }
                for (double k : t) if (k > 0 && k < 1) {
                    const double n = 1 - k, f0 = n * n * n, f1 = 3 * n * n * k, f2 = 3 * n * k * k, f3 = k * k * k;
                    b.add({f0 * p[0].x + f1 * p[1].x + f2 * p[2].x + f3 * p[3].x, f0 * p[0].y + f1 * p[1].y + f2 * p[2].y + f3 * p[3].y});
                }
            }
            at = p[3];
            break;
        }
        case CLOSE: at = begun; break;
    }
    return b;
}

Com<ID2D1PathGeometry> Path::geometry(ID2D1Factory *f, bool evenOdd) const {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> k;
    if (FAILED(f->CreatePathGeometry(&g)) || FAILED(g->Open(&k))) return nullptr;
    k->SetFillMode(evenOdd ? D2D1_FILL_MODE_ALTERNATE : D2D1_FILL_MODE_WINDING);
    auto pt = [](P p) { return D2D1_POINT_2F{float(p.x), float(p.y)}; };
    bool open = false;
    P begun;
    size_t i = 0;
    for (uint8_t s : steps) {
        if (s == MOVE) { if (open) k->EndFigure(D2D1_FIGURE_END_OPEN); open = false; begun = points[i++]; continue; }
        if (s == CLOSE) { if (open) k->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; continue; }
        // After a close it goes on from where that figure began.
        if (!open) { k->BeginFigure(pt(begun), D2D1_FIGURE_BEGIN_FILLED); open = true; }
        if (s == LINE) k->AddLine(pt(points[i++]));
        else { k->AddBezier({pt(points[i]), pt(points[i + 1]), pt(points[i + 2])}); i += 3; }
    }
    if (open) k->EndFigure(D2D1_FIGURE_END_OPEN);
    return SUCCEEDED(k->Close()) ? g : nullptr;
}

/// An arc as curves of at most a quarter turn each, by the notes of the SVG specification.
static void arc(Path &p, P a, double rx, double ry, double degrees, bool large, bool sweep, P b) {
    rx = std::abs(rx); ry = std::abs(ry);
    if (a.x == b.x && a.y == b.y) return;
    if (rx < 1e-9 || ry < 1e-9) return p.line(b);
    const double t = degrees * PI / 180, c = std::cos(t), s = std::sin(t), dx = (a.x - b.x) / 2, dy = (a.y - b.y) / 2, x = c * dx + s * dy, y = -s * dx + c * dy;
    if (const double l = x * x / (rx * rx) + y * y / (ry * ry); l > 1) { rx *= std::sqrt(l); ry *= std::sqrt(l); }
    const double d = rx * rx * y * y + ry * ry * x * x;
    const double k = d > 0 ? std::sqrt(std::max(0.0, (rx * rx * ry * ry - d) / d)) * (large == sweep ? -1 : 1) : 0;
    const double cx = k * rx * y / ry, cy = -k * ry * x / rx, from = std::atan2((y - cy) / ry, (x - cx) / rx);
    double by = std::atan2((-y - cy) / ry, (-x - cx) / rx) - from;
    if (sweep && by < 0) by += 2 * PI; else if (!sweep && by > 0) by -= 2 * PI;
    const int n = std::max(1, int(std::ceil(std::abs(by) / (PI / 2) - 1e-6)));
    const double step = by / n, h = 4.0 / 3 * std::tan(step / 4);
    const M m{c * rx, s * rx, -s * ry, c * ry, c * cx - s * cy + (a.x + b.x) / 2, s * cx + c * cy + (a.y + b.y) / 2};
    for (int i = 0; i < n; i++) {
        const double u = from + step * i, v = u + step;
        p.curve(m({std::cos(u) - h * std::sin(u), std::sin(u) + h * std::cos(u)}), m({std::cos(v) + h * std::sin(v), std::sin(v) - h * std::cos(v)}), i == n - 1 ? b : m({std::cos(v), std::sin(v)}));
    }
}

Path pathOf(Text d) {
    Path p;
    Scan s{d};
    P at, begun, last;
    char was = 0, op = 0;
    bool open = false;
    auto pair = [&](P &q) { return s.number(q.x) && s.number(q.y); };
    for (;;) {
        s.skip();
        if (s.end()) break;
        const char c = s.now();
        if ((c | 32) >= 'a' && (c | 32) <= 'z') { op = c; s.at++; }
        else if (!op || op == 'z' || op == 'Z') break;
        else if (op == 'm') op = 'l';
        else if (op == 'M') op = 'L';
        const char k = char(op | 32);
        const P o = op >= 'a' ? at : P{};
        P q, r, e;
        if (k == 'z') { if (open) p.close(); open = false; at = begun; was = k; continue; }
        if (k == 'm') {
            if (!pair(e)) break;
            p.move(begun = at = {o.x + e.x, o.y + e.y});
            open = true;
            was = k;
            continue;
        }
        // A path begins with a move.
        if (!was) break;
        if (!open) { p.move(at); open = true; }
        if (k == 'l') {
            if (!pair(e)) break;
            p.line(at = {o.x + e.x, o.y + e.y});
        } else if (k == 'h' || k == 'v') {
            double v;
            if (!s.number(v)) break;
            (k == 'h' ? at.x : at.y) = (k == 'h' ? o.x : o.y) + v;
            p.line(at);
        } else if (k == 'c' || k == 's') {
            if (k == 'c') { if (!pair(q)) break; q = {q.x + o.x, q.y + o.y}; }
            else q = was == 'c' || was == 's' ? P{2 * at.x - last.x, 2 * at.y - last.y} : at;
            if (!pair(r) || !pair(e)) break;
            last = {o.x + r.x, o.y + r.y};
            p.curve(q, last, at = {o.x + e.x, o.y + e.y});
        } else if (k == 'q' || k == 't') {
            if (k == 'q') { if (!pair(q)) break; q = {q.x + o.x, q.y + o.y}; }
            else q = was == 'q' || was == 't' ? P{2 * at.x - last.x, 2 * at.y - last.y} : at;
            if (!pair(e)) break;
            last = q;
            const P from = at;
            p.quad(from, q, at = {o.x + e.x, o.y + e.y});
        } else if (k == 'a') {
            double rx, ry, turn;
            bool large, sweep;
            if (!s.number(rx) || !s.number(ry) || !s.number(turn) || !s.flag(large) || !s.flag(sweep) || !pair(e)) break;
            e = {e.x + o.x, e.y + o.y};
            arc(p, at, rx, ry, turn, large, sweep, e);
            at = e;
        } else break;
        was = k;
    }
    return p;
}

std::vector<Bend> bends(const Path &p) {
    std::vector<Bend> all;
    auto way = [](P a, P b) { return P{b.x - a.x, b.y - a.y}; };
    auto still = [](P v) { return std::abs(v.x) < 1e-9 && std::abs(v.y) < 1e-9; };
    P begun;
    size_t first = 0, i = 0;
    for (uint8_t s : p.steps) {
        const P from = all.empty() ? P{} : all.back().at;
        if (s == Path::MOVE) { begun = p.points[i++]; first = all.size(); all.push_back({begun, {}, {}}); continue; }
        P out, in, to;
        if (s == Path::LINE) { to = p.points[i++]; in = out = way(from, to); }
        else if (s == Path::CLOSE) { to = begun; in = out = way(from, to); }
        else {
            const P a = p.points[i], b = p.points[i + 1];
            to = p.points[i + 2];
            i += 3;
            out = way(from, a);
            if (still(out)) out = way(from, b);
            if (still(out)) out = way(from, to);
            in = way(b, to);
            if (still(in)) in = way(a, to);
            if (still(in)) in = way(from, to);
        }
        if (!all.empty()) all.back().out = out;
        Bend next{to, in, {}};
        if (s == Path::CLOSE && first < all.size()) { next.out = all[first].out; all[first].in = in; }
        all.push_back(next);
    }
    return all;
}
}

namespace vein::pics {
Com<ID2D1PathGeometry> svgPath(ID2D1Factory *factory, std::string_view d) { return svg::pathOf(d).geometry(factory, false); }
}
