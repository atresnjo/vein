// How a node looks beyond its paint: gradients, shadows, filters, what is behind it, masks and cuts. One decoration does
// all of it, for the order they are drawn in matters.
#pragma once
#include "draw.h"
#include "../motion/motion.h"

namespace vein::art {

/// Draws on the fill of a node and under what is in it, inside its corners: a shader does.
struct Shading {
    virtual ~Shading() = default;
    virtual void draw(Draw &d, Node &n) = 0;
};

struct Looks final : Decor {
    /// One of the node's, made when it has none.
    static Looks &of(Node &n);
    /// Something of it is another now. One with nothing left goes: use no reference to it after that.
    static void changed(Node &n);

    struct Shade {
        float x = 0, y = 0, blur = 0, spread = 0;
        VeinColor color{};
        bool inset = false;
        Com<ID2D1Effect> soft;
        D2D1_COLOR_F ink{};
    };
    struct Filter {
        float blur = 0, brightness = 1, contrast = 1, saturate = 1, gray = 0, sepia = 0, invert = 0, hue = 0;
        float x = 0, y = 0, soft = 0; // the shadow of what is drawn
        VeinColor drop{};
        uint32_t blend = 0;
        bool drops() const { return drop.light | drop.dark; }
        bool colors() const { return brightness != 1 || contrast != 1 || saturate != 1 || gray > 0 || sepia > 0 || invert > 0 || hue != 0; }
        bool any() const { return blur > 0 || colors() || drops() || blend; }
        /// An image in the window's points as it looks through it; `at` is the transform of the node.
        Com<ID2D1Image> through(ID2D1DeviceContext *dc, ID2D1Image *image, const Matrix &at) const;
        float reach() const;
    };
    struct Backdrop {
        uint32_t material = 0, tone = 0, flags = 0, glass = 0;
        float blur = 0;
        VeinColor tint{};
        Com<ID2D1Effect> soft;
        uint32_t generation = 0;
        Com<ID2D1Bitmap1> behind;
        Point corner;
        /// How soft it makes what is behind, in points: glass always does.
        float softness() const { return std::clamp(blur, glass ? 6.f : 0.f, 30.f); }
    };
    struct Mask {
        uint32_t kind = 0; // a gradient, a picture, a drawing
        Ramp ramp;
        std::string what;  // the picture's name, or the operations
        Kept kept;
    };
    struct Cut {
        float to[9] = {}, from[9] = {};
        motion::Number way{1};
        Ticket ticket = 0;
        ~Cut() { if (ticket) stopFrames(ticket); }
        void at(float out[9]) const;
        /// What is left of a box of that size, and its corners.
        Rect in(Size box, float &radius) const;
    };
    std::optional<Ramp> ramp, rim;
    std::vector<Shade> shades;
    std::optional<Filter> filter;
    std::unique_ptr<Backdrop> backdrop;
    std::unique_ptr<Mask> mask;
    std::unique_ptr<Cut> cut;
    std::unique_ptr<Shading> shading;

    bool empty() const { return !ramp && !rim && shades.empty() && !filter && !backdrop && !mask && !cut && !shading; }

    void push(Draw &d, Node &n) override;
    void under(Draw &d, Node &n) override;
    void filled(Draw &d, Node &n) override;
    void over(Draw &d, Node &n) override;
    bool edge(Draw &d, Node &n) override;
    void pop(Draw &d, Node &n) override;
    bool reaches(Node &n, Point p) override;
    float reach(Node &n) override;
    float reads(Node &n) override;
    bool tops(Node &n, Rect part) override;
private:
    void shadows(Draw &d, Node &n, bool inset);

    // What the shadows were made for.
    struct { uint32_t generation = 0; float w = 0, h = 0, corners[4] = {}; bool smooth = false; } made;
    // From push to pop.
    Taking taken;
    bool layered = false;
    bool cutting = false;
};

/// Draws what `push` found behind a node, as its material has it. filter.cpp
void drawBehind(Draw &d, Node &n, Looks::Backdrop &b);
/// Whether the user lets things show through others.
bool seesThrough();

}
