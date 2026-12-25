// The apps' shaders: their programs, and one frame of one. shader.cpp
#pragma once
#include "draw.h"
#include "hlsl.h"

namespace vein::art {

/// A shader that compiled, or did not. It lives as long as the app.
struct Program {
    std::string code;     // empty when it did not compile, and the log says why
    GUID id{};
    uint32_t reads = 0;   // the pictures it asks for: `1 << CONTENT` and so on
    bool timed = false;   // it moves by itself
    explicit operator bool() const { return !code.empty(); }
    bool asks(int picture) const { return reads >> picture & 1; }
};
/// The program of an app's source, compiled once. While it compiles elsewhere the answer is null, and `later` hears of it
/// on this thread; without `later` it is waited for. Null for an empty source too.
const Program *programOf(std::string_view source, std::function<void()> later = nullptr);

/// The numbers an app gives with it: how many, and each.
std::vector<float> readNumbers(Reader &r);

/// One frame. Pictures lie in the points of the window, as recordings do; the ones that are missing read as clear.
struct Frame {
    const Program *program = nullptr;
    Matrix at = PLAIN;    // the points of its box to the window's
    Size size;
    float overflow = 0;   // how far beyond the box it draws
    float time = 0, pressed = 0, progress = 0;
    Point pointer{-1, -1};
    float share = 1;      // of the pixels there are
    const std::vector<float> *numbers = nullptr;
    ID2D1Image *pictures[4] = {};
};
/// Draws it with `d.dc`, whose transform is another one after this. `kept` saves making the effect each time.
void run(Draw &d, const Frame &f, Com<ID2D1Effect> *kept = nullptr);

/// The time of a shader, in seconds, which stands still while it is paused.
class Watch {
public:
    void pause(bool on) { if (on != held) { if (on) at = now() - began; else began = now() - at; held = on; } }
    /// With Reduce Motion it stands, too.
    float seconds() const { return float((held || reduceMotion() ? at : now() - began) / 1000); }
private:
    double began = now(), at = 0;
    bool held = false;
};

}
