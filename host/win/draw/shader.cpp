// Shaders as effects of Direct2D: their programs, one frame of one, and the fill of a node (facet 207).
#include "shader.h"
#include "looks.h"
#include "../system/system.h"
#include <d2d1effectauthor.h>
#include <d2d1effecthelpers.h>
#include <d2d1effects.h>
#include <d3dcompiler.h>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include <windowsx.h>

namespace vein::art {

// ---- Programs

static std::string compiled(const std::string &source, uint32_t reads) {
    // It is part of Windows; nothing else in the app needs it.
    using Compile = decltype(&D3DCompile);
    static const Compile compile = [] {
        HMODULE lib = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return lib ? reinterpret_cast<Compile>(reinterpret_cast<void *>(GetProcAddress(lib, "D3DCompile"))) : nullptr;
    }();
    if (!compile) { log("a shader did not compile: d3dcompiler_47.dll is missing"); return {}; }
    const std::string text = translated(source, reads);
    Com<ID3DBlob> code, errors;
    const HRESULT hr = compile(text.data(), text.size(), "shader", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr) || !code) {
        std::string why = errors ? std::string(static_cast<const char *>(errors->GetBufferPointer()), errors->GetBufferSize()) : std::string();
        while (!why.empty() && (why.back() == 0 || why.back() == '\n' || why.back() == '\r')) why.pop_back();
        if (why.empty()) { char s[32]; snprintf(s, sizeof s, "0x%08lx", hr); why = s; }
        log("a shader did not compile: %s", why.c_str());
        return {};
    }
    return {static_cast<const char *>(code->GetBufferPointer()), code->GetBufferSize()};
}

/// One that is compiled now, by a thread or by who cannot wait for it.
struct Compiling {
    std::mutex lock;
    std::condition_variable done;
    bool ready = false;
    std::string code;
    std::vector<std::function<void()>> later; // the main thread's
};
static auto &programs() { static auto &all = *new std::unordered_map<std::string, std::unique_ptr<Program>>; return all; }
static auto &underWay() { static auto &all = *new std::unordered_map<std::string, std::shared_ptr<Compiling>>; return all; }

static uint32_t readsOf(std::string_view s) {
    static const char *const NAMES[] = {"sample_content", "sample_backdrop", "sample_from", "sample_to"};
    uint32_t reads = 0;
    for (int i = 0; i < 4; i++) if (s.find(NAMES[i]) != s.npos) reads |= 1u << i;
    return reads;
}
static const Program *settled(const std::string &source, std::string code) {
    auto &one = programs()[source];
    if (!one) {
        one = std::make_unique<Program>();
        one->code = std::move(code);
        one->reads = readsOf(source);
        one->timed = source.find("vein.time") != source.npos;
        CoCreateGuid(&one->id);
    }
    const Program *p = one.get();
    if (auto it = underWay().find(source); it != underWay().end()) {
        auto job = std::move(it->second);
        underWay().erase(it);
        for (auto &fn : job->later) fn();
    }
    return p;
}
const Program *programOf(std::string_view given, std::function<void()> later) {
    if (given.empty()) return nullptr;
    const std::string source(given);
    if (auto it = programs().find(source); it != programs().end()) return it->second.get();
    auto it = underWay().find(source);
    if (!later) {
        if (it == underWay().end()) return settled(source, compiled(source, readsOf(source)));
        auto job = it->second;
        std::unique_lock hold(job->lock);
        job->done.wait(hold, [&] { return job->ready; });
        std::string code = job->code;
        hold.unlock();
        return settled(source, std::move(code));
    }
    if (it != underWay().end()) { it->second->later.push_back(std::move(later)); return nullptr; }
    auto job = std::make_shared<Compiling>();
    job->later.push_back(std::move(later));
    underWay()[source] = job;
    sys::aside([job, source] {
        std::string code = compiled(source, readsOf(source));
        { std::lock_guard hold(job->lock); job->code = std::move(code); job->ready = true; }
        job->done.notify_all();
        post([job, source] { if (auto it = underWay().find(source); it != underWay().end() && it->second == job) settled(source, job->code); });
    });
    return nullptr;
}
std::vector<float> readNumbers(Reader &r) {
    std::vector<float> all;
    for (uint32_t n = std::min(r.u32(), 1024u); n && r.at && r.at < r.end; n--) all.push_back(r.f32());
    return all;
}

// ---- The effect

/// What the head in hlsl.blood reads. Places are in pixels.
struct Built {
    float turn[4], move[4], back[4], from[4];
    float w, h, time, scale;
    float x, y, pressed, progress;
    float overflow, dots, none[2];
    float numbers[1024];
};
static_assert(sizeof(Built) == 28 * 4 + 4096);
/// The one property of the effect. Places are in points, for only the effect knows how many pixels they have where it runs.
struct Job {
    const Program *program;
    Matrix at;
    Rect area; // what it covers
    Built built;
};

template <int INPUTS> class Shaded final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK make(IUnknown **out) { *out = static_cast<ID2D1EffectImpl *>(new (std::nothrow) Shaded); return *out ? S_OK : E_OUTOFMEMORY; }
    HRESULT set(const BYTE *data, UINT32 size) {
        if (size != sizeof(Job)) return E_INVALIDARG;
        memcpy(&job, data, size);
        return S_OK;
    }
    HRESULT get(BYTE *data, UINT32 size, UINT32 *real) const {
        if (real) *real = sizeof(Job);
        if (!data || !size) return S_OK;
        if (size < sizeof(Job)) return E_NOT_SUFFICIENT_BUFFER;
        memcpy(data, &job, sizeof job);
        return S_OK;
    }

    IFACEMETHODIMP Initialize(ID2D1EffectContext *c, ID2D1TransformGraph *graph) noexcept override { context = c; return graph->SetSingleTransformNode(this); }
    IFACEMETHODIMP PrepareForRender(D2D1_CHANGE_TYPE) noexcept override {
        if (!info || !job.program || job.program->code.empty()) return E_FAIL;
        const std::string &code = job.program->code;
        HRESULT hr = context->LoadPixelShader(job.program->id, reinterpret_cast<const BYTE *>(code.data()), UINT32(code.size()));
        if (SUCCEEDED(hr)) hr = info->SetPixelShader(job.program->id);
        if (FAILED(hr)) return hr;
        float dots, down;
        context->GetDpi(&dots, &down);
        Matrix at = times(job.at, D2D1::Matrix3x2F::Scale(dots / 96, down / 96)), from = at;
        if (!back(from)) return E_FAIL;
        Built b = job.built;
        const float turn[4] = {at._11, at._12, at._21, at._22}, other[4] = {from._11, from._12, from._21, from._22};
        memcpy(b.turn, turn, sizeof turn); memcpy(b.back, other, sizeof other);
        b.move[0] = at._31; b.move[1] = at._32; b.from[0] = from._31; b.from[1] = from._32;
        b.dots = stretch(at);
        return info->SetPixelShaderConstantBuffer(reinterpret_cast<const BYTE *>(&b), sizeof b);
    }
    IFACEMETHODIMP SetGraph(ID2D1TransformGraph *) noexcept override { return E_NOTIMPL; }

    IFACEMETHODIMP SetDrawInfo(ID2D1DrawInfo *i) noexcept override { info = i; return S_OK; }
    IFACEMETHODIMP_(UINT32) GetInputCount() const noexcept override { return INPUTS; }
    IFACEMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L *, D2D1_RECT_L *in, UINT32 n) const noexcept override {
        // It may look anywhere in them.
        D2D1_RECT_L all = pixels();
        all.left--; all.top--; all.right++; all.bottom++;
        for (UINT32 i = 0; i < n; i++) in[i] = all;
        return S_OK;
    }
    IFACEMETHODIMP MapInputRectsToOutputRect(const D2D1_RECT_L *, const D2D1_RECT_L *, UINT32, D2D1_RECT_L *out, D2D1_RECT_L *opaque) noexcept override { *out = pixels(); *opaque = {}; return S_OK; }
    IFACEMETHODIMP MapInvalidRect(UINT32, D2D1_RECT_L, D2D1_RECT_L *out) const noexcept override { *out = pixels(); return S_OK; }

    IFACEMETHODIMP_(ULONG) AddRef() noexcept override { return ++count; }
    IFACEMETHODIMP_(ULONG) Release() noexcept override { const ULONG left = --count; if (!left) delete this; return left; }
    IFACEMETHODIMP QueryInterface(REFIID id, void **out) noexcept override {
        *out = nullptr;
        if (id == __uuidof(ID2D1EffectImpl)) *out = static_cast<ID2D1EffectImpl *>(this);
        else if (id == __uuidof(ID2D1DrawTransform)) *out = static_cast<ID2D1DrawTransform *>(this);
        else if (id == __uuidof(ID2D1Transform)) *out = static_cast<ID2D1Transform *>(this);
        else if (id == __uuidof(ID2D1TransformNode)) *out = static_cast<ID2D1TransformNode *>(this);
        else if (id == __uuidof(IUnknown)) *out = static_cast<IUnknown *>(static_cast<ID2D1EffectImpl *>(this));
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
private:
    virtual ~Shaded() = default;
    D2D1_RECT_L pixels() const {
        float x = 96, y = 96;
        if (context) context->GetDpi(&x, &y);
        auto whole = [](float v) { return LONG(std::clamp(v, -32768.f, 32768.f)); };
        return {whole(std::floor(job.area.x * x / 96)), whole(std::floor(job.area.y * y / 96)), whole(std::ceil((job.area.x + job.area.w) * x / 96)), whole(std::ceil((job.area.y + job.area.h) * y / 96))};
    }
    Job job{};
    Com<ID2D1EffectContext> context;
    Com<ID2D1DrawInfo> info;
    std::atomic<ULONG> count{1};
};

/// One kind for each number of pictures.
static const GUID KINDS[5] = {
    {0x3c1f6a50, 0x0b7e, 0x4d5a, {0x9a, 0x31, 0x52, 0x8e, 0x41, 0xd7, 0x6c, 0x00}},
    {0x3c1f6a50, 0x0b7e, 0x4d5a, {0x9a, 0x31, 0x52, 0x8e, 0x41, 0xd7, 0x6c, 0x01}},
    {0x3c1f6a50, 0x0b7e, 0x4d5a, {0x9a, 0x31, 0x52, 0x8e, 0x41, 0xd7, 0x6c, 0x02}},
    {0x3c1f6a50, 0x0b7e, 0x4d5a, {0x9a, 0x31, 0x52, 0x8e, 0x41, 0xd7, 0x6c, 0x03}},
    {0x3c1f6a50, 0x0b7e, 0x4d5a, {0x9a, 0x31, 0x52, 0x8e, 0x41, 0xd7, 0x6c, 0x04}}};
template <int INPUTS> static HRESULT signUp() {
    std::wstring xml = L"<?xml version='1.0'?><Effect><Property name='DisplayName' type='string' value='Shader'/><Property name='Author' type='string' value='Vein'/>"
        L"<Property name='Category' type='string' value='Shader'/><Property name='Description' type='string' value='A shader of the app'/><Inputs>";
    for (int i = 0; i < INPUTS; i++) xml += L"<Input name='Picture" + std::to_wstring(i) + L"'/>";
    xml += L"</Inputs><Property name='Job' type='blob'><Property name='DisplayName' type='string' value='Job'/></Property></Effect>";
    using One = Shaded<INPUTS>;
    static const D2D1_PROPERTY_BINDING bindings[] = {D2D1_BLOB_TYPE_BINDING(L"Job", &One::set, &One::get)};
    return gfx().d2dFactory->RegisterEffectFromString(KINDS[INPUTS], xml.c_str(), bindings, 1, &One::make);
}
/// The factory stays when a device goes.
static bool signedUp() {
    static const HRESULT hr = [] {
        HRESULT hr = signUp<0>();
        if (SUCCEEDED(hr)) hr = signUp<1>();
        if (SUCCEEDED(hr)) hr = signUp<2>();
        if (SUCCEEDED(hr)) hr = signUp<3>();
        if (SUCCEEDED(hr)) hr = signUp<4>();
        if (FAILED(hr)) log("shaders cannot run: 0x%08lx", hr);
        return hr;
    }();
    return SUCCEEDED(hr);
}

void run(Draw &d, const Frame &f, Com<ID2D1Effect> *kept) {
    if (!f.program || !*f.program || !(f.size.w > 0) || !(f.size.h > 0) || !signedUp()) return;
    const float share = f.share > 0 ? std::min(f.share, 1.f) : 1;
    static Job job; // four thousand bytes
    job = {};
    job.program = f.program;
    job.at = share < 1 ? times(f.at, D2D1::Matrix3x2F::Scale(share, share)) : f.at;
    // Scaled to nothing it shows nothing, and an effect that fails takes the whole frame with it.
    if (Matrix flat = job.at; !back(flat)) return;
    const float o = std::max(f.overflow, 0.f);
    job.area = boxed(job.at, {-o, -o, f.size.w + 2 * o, f.size.h + 2 * o});
    Built &b = job.built;
    b.w = f.size.w; b.h = f.size.h; b.time = f.time; b.scale = d.scale * share;
    b.x = f.pointer.x; b.y = f.pointer.y; b.pressed = f.pressed; b.progress = f.progress;
    b.overflow = o;
    if (f.numbers && !f.numbers->empty()) memcpy(b.numbers, f.numbers->data(), std::min<size_t>(f.numbers->size(), 1024) * 4);

    int inputs = 0;
    for (int i = 0; i < 4; i++) inputs += f.program->asks(i);
    Com<ID2D1Effect> own;
    Com<ID2D1Effect> &e = kept ? *kept : own;
    if (!e && FAILED(d.dc->CreateEffect(KINDS[inputs], &e))) return;
    // One that is missing is a clear one.
    static struct { uint32_t generation = 0; Com<ID2D1Bitmap1> bitmap; } none;
    for (int i = 0, at = 0; i < 4; i++) {
        if (!f.program->asks(i)) continue;
        ID2D1Image *image = f.pictures[i];
        if (!image) {
            if (!none.bitmap || none.generation != gfx().generation) {
                none.bitmap.Reset();
                none.generation = gfx().generation;
                const uint32_t clear = 0;
                d.dc->CreateBitmap({1, 1}, &clear, 4, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &none.bitmap);
            }
            image = none.bitmap.Get();
        }
        if (share < 1 && f.pictures[i]) {
            auto less = effect(d.dc, CLSID_D2D12DAffineTransform, image);
            if (!less) return;
            less->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, D2D1_MATRIX_3X2_F(D2D1::Matrix3x2F::Scale(share, share)));
            e->SetInputEffect(UINT32(at++), less.Get());
        } else e->SetInput(UINT32(at++), image);
    }
    if (FAILED(e->SetValue(0, D2D1_PROPERTY_TYPE_BLOB, reinterpret_cast<const BYTE *>(&job), sizeof job))) return;
    d.dc->SetTransform(PLAIN);
    if (share < 1) {
        auto more = effect(d.dc, CLSID_D2D12DAffineTransform, e.Get());
        if (!more) return;
        more->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, D2D1_MATRIX_3X2_F(D2D1::Matrix3x2F::Scale(1 / share, 1 / share)));
        more->SetValue(D2D1_2DAFFINETRANSFORM_PROP_INTERPOLATION_MODE, D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_LINEAR);
        more->SetValue(D2D1_2DAFFINETRANSFORM_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
        d.dc->DrawImage(more.Get());
    } else d.dc->DrawImage(e.Get());
    // The pictures are not kept for longer than they are looked at.
    if (kept) for (int i = 0; i < inputs; i++) e->SetInput(UINT32(i), nullptr);
}

// ---- The fill of a node

struct Fill final : Shading {
    Ref node;
    std::string source;
    std::vector<float> numbers;
    const Program *program = nullptr;
    Watch watch;
    bool paused = false;
    float fps = 0, share = 1;
    Point pointer{-1, -1};
    bool pressed = false;
    Ticket ticket = 0;
    double drawn = 0;
    Com<ID2D1Effect> kept;
    uint32_t generation = 0;
    const Program *keptFor = nullptr;

    Fill();
    ~Fill() override;
    void set(Node &n, Reader r) {
        source = r.str();
        paused = r.flag();
        fps = r.f32();
        share = r.f32();
        numbers = readNumbers(r);
        watch.pause(paused);
        program = programOf(source, [ref = node, source = source] {
            if (Node *n = ref.get()) if (Fill *f = of(*n); f && f->source == source) { f->program = programOf(source); f->go(); n->redraw(); }
        });
        go();
    }
    static Fill *of(Node &n) { Looks *l = n.get<Looks>(); return l ? static_cast<Fill *>(l->shading.get()) : nullptr; }
    bool moves() const { return program && *program && program->timed && !paused && !reduceMotion(); }
    void go() {
        if (!moves()) { if (ticket) stopFrames(std::exchange(ticket, 0)); return; }
        if (!ticket) ticket = frames([this](double ms) {
            Node *n = node.get();
            if (!n || !moves()) { ticket = 0; return false; }
            // A little early is on time: the next frame would be late.
            if (fps > 0 && ms - drawn < 1000 / fps - 2) return true;
            const Rect seen = seenOf(*n);
            if (seen.w > 0 && seen.h > 0) { drawn = ms; n->redraw(); }
            return true;
        });
    }
    void draw(Draw &d, Node &n) override {
        if (!program || !*program) return;
        if (generation != gfx().generation || keptFor != program) { kept.Reset(); generation = gfx().generation; keptFor = program; }
        Frame f;
        f.program = program;
        f.at = d.at;
        f.size = {n.drawn.w, n.drawn.h};
        f.time = watch.seconds();
        f.pointer = pointer;
        f.pressed = pressed ? 1.f : 0.f;
        f.share = share;
        f.numbers = &numbers;
        const bool round = n.rounded();
        if (round) d.dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), n.outline().Get()), nullptr);
        // One in a picture may be drawn long after this: it has its own.
        run(d, f, d.picture ? nullptr : &kept);
        if (round) d.dc->PopLayer();
        d.dc->SetTransform(d.at);
    }
    void point(Node &n, std::optional<Point> at, bool down) {
        const Point to = at && n.frame.w > 0 && n.frame.h > 0 ? Point{at->x / n.frame.w, at->y / n.frame.h} : Point{-1, -1};
        if (to.x == pointer.x && to.y == pointer.y && down == pressed) return;
        pointer = to;
        pressed = down;
        if (!ticket) n.redraw();
    }
};

/// Those there are, which hear of the pointer without taking it from anyone.
static std::vector<Fill *> &fills() { static auto &all = *new std::vector<Fill *>; return all; }
Fill::Fill() { fills().push_back(this); }
Fill::~Fill() {
    if (ticket) stopFrames(ticket);
    std::erase(fills(), this);
}
/// The mouse is at a point of `w`, or away from it.
static void pointed(Window &w, std::optional<Point> at, uint32_t phase) {
    if (fills().empty()) return;
    Node *under = at ? vein::under(w, *at) : nullptr;
    const std::vector<Fill *> all = fills();
    for (Fill *f : all) {
        Node *n = f->node.get();
        if (!n || n->window() != &w) continue;
        bool in = false;
        Point p;
        if (at) {
            p = n->local(*at);
            const Rect seen = seenOf(*n);
            in = p.x >= 0 && p.y >= 0 && p.x < n->frame.w && p.y < n->frame.h && seen.contains(*at) && (!under || isIn(under, n) || isIn(n, under));
        }
        bool down = f->pressed;
        if (phase == P_DOWN) down = in; else if (phase == P_UP || phase == P_CANCEL || !at) down = false;
        // Held, it is followed beyond the box.
        f->point(*n, in || (at && down) ? std::optional(p) : std::nullopt, down);
    }
}

VEIN_LOAD {
    onFacet(207, [](uint32_t, Node *n, Reader r) {
        if (!n) return;
        if (!r.has()) {
            if (Looks *l = n->get<Looks>()) { l->shading.reset(); Looks::changed(*n); }
            return;
        }
        Looks &l = Looks::of(*n);
        if (!l.shading) {
            auto f = std::make_unique<Fill>();
            f->node = Ref(n);
            l.shading = std::move(f);
        }
        static_cast<Fill &>(*l.shading).set(*n, r);
        n->redraw();
    });
    hooks().pointer = [](Window &w, uint32_t phase, Point at, Node *) { pointed(w, at, phase); };
    hooks().message = [](Window &w, UINT msg, WPARAM, LPARAM l, LRESULT &) {
        if (msg == WM_MOUSEMOVE && !fills().empty()) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ClientToScreen(w.hwnd(), &p);
            pointed(w, w.fromScreen(p), P_HOVER);
        } else if (msg == WM_MOUSELEAVE) pointed(w, std::nullopt, P_LEAVE);
        return false;
    };
}
}
