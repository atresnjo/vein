// What scrolls itself, a text area, a list of a control: a finger rolls it as a wheel does, and it goes on as a scroll view does.
#include "touch.h"
#include <algorithm>
#include <cmath>

namespace vein::touch {

static struct {
    Ref on;
    Point at, speed; // points a second
    float left[2] = {}; // of the wheel's whole numbers
    Ticket ticket = 0;
    double last = 0;
} roll;

static bool tell(Point by) {
    Node *n = roll.on.get();
    if (!n) return false;
    Press p{P_WHEEL, roll.at, by, 0, 0, 0};
    p.hand = HAND_FINGER;
    // As many points as a notch of three lines.
    const float raw[2] = {-by.x * 1.2f + roll.left[0], by.y * 1.2f + roll.left[1]};
    for (int i : {0, 1}) { p.wheel[i] = int(raw[i]); roll.left[i] = raw[i] - float(p.wheel[i]); }
    return n->press(p);
}
static void stop() { if (roll.ticket) stopFrames(roll.ticket); roll.ticket = 0; }
bool rollHalt(Node *n) {
    Node *on = roll.on.get();
    if (!roll.ticket || !on || !isIn(n, on)) return false;
    const bool fast = std::hypot(roll.speed.x, roll.speed.y) > 40;
    stop();
    return fast;
}
void rollBegin(Node *n, Point at) {
    stop();
    roll.on = Ref(n);
    roll.at = at;
    roll.left[0] = roll.left[1] = 0;
}
void rollBy(Point by) {
    const uint32_t ways = roll.on.get() ? roll.on.get()->rolls() : 0;
    tell({ways & 1 ? by.x : 0, ways & 2 ? by.y : 0});
}
void rollEnd(Point speed) {
    Node *n = roll.on.get();
    const uint32_t ways = n ? n->rolls() : 0;
    roll.speed = {ways & 1 ? speed.x : 0, ways & 2 ? speed.y : 0};
    if (std::hypot(roll.speed.x, roll.speed.y) <= 50) return;
    roll.last = now();
    roll.ticket = frames([](double ms) {
        const float t = float(std::clamp(ms - roll.last, 0.0, 50.0)), k = std::pow(0.998f, t), far_ = (k - 1) / (std::log(0.998f) * 1000);
        roll.last = ms;
        const Point by{roll.speed.x * far_, roll.speed.y * far_};
        roll.speed = {roll.speed.x * k, roll.speed.y * k};
        const Ticket mine = roll.ticket;
        const bool goes = tell(by) && std::hypot(roll.speed.x, roll.speed.y) > 10;
        if (roll.ticket != mine) return false;
        if (!goes) roll.ticket = 0;
        return goes;
    });
}
}
