// Input methods, dictation, the emoji panel and the touch keyboard, through the Text Services Framework: input.blood.
// Plain typing does not come this way: it is WM_CHAR, in `Node::message`.
//
// A node that shows text of its own is a `Typed` and has a `Typing`. It says when it gets and loses the focus (`focus`),
// when its text or selection changed by anything but `type` (`changed`), and when the text moved on the screen
// (`placed`). What an input method does comes as one `type` for each of its steps. On the UI thread.
#pragma once
#include "blood_input.h"
#include <memory>

namespace vein::text {

/// A part of what is being composed, and the line the input method wants under it.
struct Clause {
    enum Line : uint8_t { NONE, SOLID, DOTTED, DASHED, WAVY };
    uint32_t at = 0, length = 0; // in the whole text
    Line line = DOTTED;
    bool bold = false;           // the one being converted
    std::optional<D2D1_COLOR_F> ink, back, rule;
};
/// One step of an input method. Places are in the whole text; `from`, `to` and the composed range count after the change.
struct Composed {
    uint32_t at = 0, length = 0; // what goes
    std::wstring text;           // and what comes in its place; both can be nothing
    uint32_t from = 0, to = 0;   // the selection, with the caret at `to`, which can be the lesser
    bool composing = false;      // the text from `start` on is not final yet
    uint32_t start = 0, count = 0;
    std::vector<Clause> clauses;
};
/// A text that input methods type in.
class Typed {
public:
    virtual ~Typed() = default;
    struct Shown {
        std::wstring text;  // all of it, or the paragraph around the caret where there is much
        uint32_t base = 0;  // where that begins in the whole
        uint32_t from = 0, to = 0; // the selection, in the whole
        bool backwards = false;    // the caret is at `from`
    };
    virtual Shown shown() = 0;
    virtual void type(const Composed &c) = 0;
    /// A stretch of the text and the box it shows in, in the window's points.
    virtual Rect boxOf(uint32_t from, uint32_t to) = 0;
    virtual Rect box() = 0;
    /// The place nearest to a point of the window.
    virtual uint32_t placeOf(Point inWindow) = 0;
    virtual Window *shownIn() = 0;
    /// What may go in: everything; letters only, for one that hides them (its `shown` then hides them too); or nothing.
    enum class Takes { All, Letters, Nothing };
    virtual Takes takes() { return Takes::All; }
    /// What it is for, an `InputScope` of InputScope.h; IS_DEFAULT is 0.
    virtual int scope() { return 0; }
};

extern "C" {
IUnknown *VeinTypingMake(TypedTextCalls *who); // the caller releases it
void VeinTypingClose(IUnknown *typing);
void VeinTypingFocus(IUnknown *typing, bool on);
void VeinTypingChanged(IUnknown *typing);
void VeinTypingPlaced(IUnknown *typing);
bool VeinTypingComposing(IUnknown *typing);
void VeinTypingFinish(IUnknown *typing);
void VeinTypingRenewed(IUnknown *typing);
void VeinTypingMessage(IUnknown *typing, uint32_t msg);
void VeinTypingFollow(bool moved);
bool VeinTypingEats(const MSG *m);
}

/// Lets the input method have a key before anything else does. For the loop, with each message it got: true when that was all
/// there is to do with it.
inline bool eats(const MSG &m) { return VeinTypingEats(&m); }

class Typing {
public:
    explicit Typing(Typed &client) : asked(client) { code.Attach(VeinTypingMake(&asked)); }
    ~Typing() { VeinTypingClose(code.Get()); }
    Typing(const Typing &) = delete;
    /// It has the keyboard, or no longer has it, which ends what is being composed.
    void focus(bool on) { VeinTypingFocus(code.Get(), on); }
    void changed() { VeinTypingChanged(code.Get()); }
    void placed() { VeinTypingPlaced(code.Get()); }
    bool composing() const { return VeinTypingComposing(code.Get()); }
    /// What is composed stays as it is, and is final. For a press elsewhere in the text, or before the text is replaced.
    void finish() { VeinTypingFinish(code.Get()); }
    /// `takes` answers something else now.
    void renewed() { VeinTypingRenewed(code.Get()); }
    /// For `Node::message`, where there is no framework: puts the system's own composition window at the caret. It never
    /// uses a message.
    void message(UINT msg) { VeinTypingMessage(code.Get(), msg); }
    /// Looks whether the text with the focus is somewhere else now; called when something scrolled or a batch is in. `moved`: the window did.
    static void follow(bool moved = false) { VeinTypingFollow(moved); }
private:
    /// Hands on to `Typed` what Blood asks. flat_input.cpp has the two that turn one struct into the other.
    struct Asked final : Standing<TypedTextCalls> {
        Typed &t;
        Typed::Shown last; // what `shown` lent
        explicit Asked(Typed &t) : t(t) {}
        void STDMETHODCALLTYPE shown(ShownGiven *out) override;
        void STDMETHODCALLTYPE type(const ComposedGiven *c) override;
        void STDMETHODCALLTYPE boxOf(uint32_t from, uint32_t to, Rect *out) override { *out = t.boxOf(from, to); }
        void STDMETHODCALLTYPE box(Rect *out) override { *out = t.box(); }
        uint32_t STDMETHODCALLTYPE placeOf(plain::Point p) override { return t.placeOf(p); }
        Window *STDMETHODCALLTYPE shownIn() override { return t.shownIn(); }
        uint32_t STDMETHODCALLTYPE takes() override { return uint32_t(t.takes()); }
        int32_t STDMETHODCALLTYPE scope() override { return t.scope(); }
    } asked;
    Com<IUnknown> code;
};
}
