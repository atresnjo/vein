// Adapted from other work and changed; see THIRD_PARTY.md.
//
// Video and sound with Media Foundation's media engine: `video` and `audio` of native/media.blood. The engine decodes on the
// graphics device of the host and hands over a picture before each composition, which is drawn like any other content: cut,
// turned and covered. The controls, the small floating window and the full screen are drawn here too.
#include "../media.h"
#include "../../access/access.h"
#include "../../overlay/menu.h"
#include "../../overlay/words.h"
#include <audiosessiontypes.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfmediaengine.h>
#include <mmdeviceapi.h>
#include <cmath>
#include <wrl/implements.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "user32.lib")

namespace vein::media {
namespace {

enum { P_PAUSED = 1, P_MUTED = 2, P_REPEAT = 4, P_CONTROLS = 8, P_FLOATING = 16, P_BACKGROUND = 32 };

constexpr float BAR = 44, BUTTON = 36, TIMES = 92;
constexpr double PATIENCE = 3000; // how long a paused video waits for the picture it asked for

// ---- Words. A column for each language, in the order of `speaks()`.

enum Say { PLAY, PAUSE, MUTE, UNMUTE, FLOATS, POSITION };
const char *say(Say w) {
    static const char *const ALL[][11] = {
        {"Play", "再生", "播放", "播放", "재생", "Wiedergeben", "Lire", "Reproducir", "Reproduzir", "Воспроизвести", "Riproduci"},
        {"Pause", "一時停止", "暂停", "暫停", "일시 정지", "Pause", "Pause", "Pausar", "Pausar", "Пауза", "Pausa"},
        {"Mute", "ミュート", "静音", "靜音", "음소거", "Stummschalten", "Couper le son", "Silenciar", "Silenciar", "Выключить звук", "Disattiva audio"},
        {"Unmute", "ミュート解除", "取消静音", "取消靜音", "음소거 해제", "Ton einschalten", "Rétablir le son", "Activar sonido", "Ativar som", "Включить звук", "Attiva audio"},
        {"Small window", "小さいウィンドウ", "小窗口", "小視窗", "작은 창", "Kleines Fenster", "Petite fenêtre", "Ventana pequeña", "Janela pequena", "Маленькое окно", "Finestra piccola"},
        {"Position", "再生位置", "播放位置", "播放位置", "재생 위치", "Position", "Position", "Posición", "Posição", "Позиция", "Posizione"},
    };
    const uint32_t l = speaks();
    return ALL[w][l < 11 ? l : 0];
}

double finite(double n) { return std::isfinite(n) && n > 0 ? n : 0; }
/// `m:ss`, and `h:mm:ss` from an hour on.
std::wstring clock(double secs) {
    const auto all = uint64_t(finite(secs));
    wchar_t s[40];
    if (all >= 3600) swprintf(s, 40, L"%llu:%02llu:%02llu", all / 3600, all / 60 % 60, all % 60);
    else swprintf(s, 40, L"%llu:%02llu", all / 60, all % 60);
    return s;
}

// ---- The engine

/// The graphics device as the engine takes it. After a device loss it gets the new one.
HRESULT sharedDevice(Com<IMFDXGIDeviceManager> &out) {
    static Com<IMFDXGIDeviceManager> &manager = *new Com<IMFDXGIDeviceManager>;
    static UINT token;
    static uint32_t has;
    HRESULT hr = S_OK;
    if (!manager && FAILED(hr = MFCreateDXGIDeviceManager(&token, &manager))) return hr;
    if (has != gfx().generation) {
        if (FAILED(hr = manager->ResetDevice(gfx().d3d, token))) return hr;
        has = gfx().generation;
    }
    out = manager;
    return hr;
}

/// Hears of the engine on its threads, and says it on the main one.
class Notify final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFMediaEngineNotify> {
public:
    using Told = std::function<void(DWORD event, DWORD_PTR a, DWORD b)>;
    explicit Notify(Told told) : told(std::move(told)) {}
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR a, DWORD b) override {
        // The engine waits for this one.
        if (event == MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE) SetEvent(reinterpret_cast<HANDLE>(a));
        else post([told = told, event, a, b] { told(event, a, b); });
        return S_OK;
    }
private:
    Told told;
};

HRESULT makeEngine(bool sound, Notify::Told told, Com<IMFMediaEngine> &out) {
    Com<IMFAttributes> how;
    Com<IMFMediaEngineClassFactory> factory;
    HRESULT hr;
    if (FAILED(hr = MFCreateAttributes(&how, 5))) return hr;
    how->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, Microsoft::WRL::Make<Notify>(std::move(told)).Get());
    how->SetUINT32(MF_MEDIA_ENGINE_AUDIO_CATEGORY, AudioCategory_Media);
    how->SetUINT32(MF_MEDIA_ENGINE_AUDIO_ENDPOINT_ROLE, eMultimedia);
    if (!sound) {
        Com<IMFDXGIDeviceManager> device;
        if (FAILED(hr = sharedDevice(device))) return hr;
        how->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, device.Get());
        how->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    }
    if (FAILED(hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return hr;
    return factory->CreateInstance(sound ? MF_MEDIA_ENGINE_AUDIOONLY : 0, how.Get(), &out);
}

std::string wrong(DWORD code, HRESULT hr) {
    if (hr == MF_E_CANNOT_CREATE_SINK) return "there is nothing to play sound on";
    const char *what = code == MF_MEDIA_ENGINE_ERR_ABORTED ? "loading was given up"
        : code == MF_MEDIA_ENGINE_ERR_NETWORK ? "the network failed while it was loading"
        : code == MF_MEDIA_ENGINE_ERR_DECODE ? "it cannot be decoded"
        : code == MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED ? "it was not found, or its format is not supported"
        : code == MF_MEDIA_ENGINE_ERR_ENCRYPTED ? "it is encrypted" : "it cannot be played";
    return hr ? std::string(what) + ": " + said(hr) : what;
}

// ---- Drawing

IDWriteTextFormat *lettering(bool symbols) {
    static Com<IDWriteTextFormat> &text = *new Com<IDWriteTextFormat>, &icons = *new Com<IDWriteTextFormat>;
    Com<IDWriteTextFormat> &f = symbols ? icons : text;
    if (!f && SUCCEEDED(gfx().dwrite->CreateTextFormat(symbols ? L"Segoe Fluent Icons" : L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                       DWRITE_FONT_STRETCH_NORMAL, symbols ? 16.f : 12.f, L"", &f))) {
        f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return f.Get();
}
void write(Draw &d, std::wstring_view s, Rect r, float alpha, bool symbols) {
    if (auto *f = lettering(symbols)) d.dc->DrawTextW(s.data(), UINT32(s.size()), f, r.d2d(), brush(D2D1::ColorF(1, 1, 1, alpha)));
}

class Player;

/// The controls over a picture: a bar at the bottom that shows while the pointer is there, the keyboard is, or it is paused.
/// It draws what `look` noted, so that a picture stays the same until it is drawn anew.
class Controls {
public:
    enum Part : uint32_t { NONE, TOGGLE, TRACK, SOUND, SMALL, WHOLE, PICTURE };
    Controls(Player &p, Node &on, bool little) : of(p), on(on), little(little) {}
    void draw(Draw &d, Size s);
    bool press(const Press &p, Size s);
    /// Notes how things are now; true while it is on its way to another look.
    bool look();
    Rect place(Part part, Size s) const;
    std::vector<access::Piece> pieces(Size s) const;
    void about(uint32_t part, access::About &a) const;
    void show() { until = now() + 2500; }
    bool dragging() const { return held == TRACK; }
    uint32_t drags(Point p, Size s) const { return offered && part(p, s) == TRACK ? 1 : 0; }
    bool offered = false; // there are controls at all
private:
    Part part(Point p, Size s) const;
    Player &of;
    Node &on;
    bool little;            // in the floating window: play and what leads back
    bool inside = false, moved = false, bare = false; // `bare`: a finger came while there were no controls
    Part held = NONE, over = NONE;
    double until = 0, seen = 0;
    // As it is drawn
    float alpha = 0;
    double time = 0, length = 0;
    bool plays = false, silent = false;
};

/// The floating window, or the full screen: a panel of its own with the picture in it.
class Screen final : public Node, public access::Speaks {
public:
    Screen(Player &p, bool whole) : of(p), whole(whole), controls(p, *this, !whole) { controls.offered = true; }
    void draw(Draw &d) override;
    float reach() override { return 0; }
    bool hits(Point) override { return true; }
    bool press(const Press &p) override;
    uint32_t drags(Point p) override { return whole ? controls.drags(p, {drawn.w, drawn.h}) : 3; }
    uint32_t cursor(Point) override { return 0; }
    void axAbout(uint32_t part, access::About &a) override;
    std::vector<access::Piece> axPieces(uint32_t part) override { return part ? std::vector<access::Piece>{} : controls.pieces({drawn.w, drawn.h}); }
    Rect axPlace(uint32_t part) override { return controls.place(Controls::Part(part), {drawn.w, drawn.h}); }
    bool axPress(uint32_t part) override;
    bool axSet(uint32_t part, double to) override;

    Player &of;
    const bool whole;
    Controls controls;
    Window *panel = nullptr;
private:
    enum { NOTHING, MOVES, SIZES } drag = NOTHING;
    POINT from{};
    RECT was{};
};
/// The video that has the full screen, or null.
Player *&onWhole() { static Player *one; return one; }

// ---- A video or a sound

class Player final : public Doer, public access::Speaks {
public:
    explicit Player(bool sound) : sound(sound), controls(*this, *this, false) {}
    ~Player() override { close(); shut(); }

    void args(Reader a) override;
    void act(uint32_t op, Reader a, uint32_t request) override;
    void gone() override { leave(); close(); stopFrames(std::exchange(ticket, 0)); }
    void draw(Draw &d) override;
    float reach() override { return 0; }
    bool hits(Point p) override { return (controls.offered && !screen && p.x >= 0 && p.y >= 0 && p.x < frame.w && p.y < frame.h) || Node::hits(p); }
    bool press(const Press &p) override { return controls.offered && !screen && controls.press(p, {drawn.w, drawn.h}); }
    uint32_t drags(Point p) override { return screen ? 0 : controls.drags(p, {drawn.w, drawn.h}); }
    bool focusable() override { return controls.offered; }
    void focus(bool on, Focused how) override { keyed = on && how != Focused::Clicked; controls.show(); pump(); redraw(); }
    bool key(const Key &k) override { return controls.offered && command(k); }
    void axAbout(uint32_t part, access::About &a) override { if (part) controls.about(part, a); else if (!sound) a.role = controls.offered ? access::R_GROUP : access::R_IMAGE; }
    std::vector<access::Piece> axPieces(uint32_t part) override { return part || !controls.offered || screen ? std::vector<access::Piece>{} : controls.pieces({drawn.w, drawn.h}); }
    Rect axPlace(uint32_t part) override { return controls.place(Controls::Part(part), {drawn.w, drawn.h}); }
    bool axPress(uint32_t part) override { return controls.offered && part && push(Controls::Part(part)); }
    bool axSet(uint32_t part, double to) override { if (part != Controls::TRACK) return false; seek(to); return true; }

    // What the controls ask and do
    bool playing() const { return engine && !failed && !engine->IsPaused() && !engine->IsEnded(); }
    bool muted() const { return (flags & P_MUTED ? 1 : 0) != hushed; }
    double time() const { return aim >= 0 ? aim : engine ? finite(engine->GetCurrentTime()) : 0; }
    double length() const { return engine ? finite(engine->GetDuration()) : 0; }
    bool mayFloat() const { return flags & P_FLOATING; }
    bool inWhole() const { return screen && screen->whole; }
    bool hasKeys() const { return keyed; }
    void toggle();
    void seek(double secs);
    bool push(Controls::Part part);
    bool command(const Key &k);
    void enter(bool whole);
    void leave();
    /// The picture is another, or what lies over it.
    void repaint() { if (screen) screen->redraw(); else redraw(); }
    void pump();
    void paint(Draw &d, Size s, uint32_t how);
    Size picture() const { return natural; }
    const bool sound;

private:
    void open(double at);
    void close();
    void shut() { if (sleepless) { CloseHandle(sleepless); sleepless = nullptr; } }
    void apply(bool turned);
    void heard(DWORD event, DWORD_PTR a, DWORD b);
    void changed();
    void waits(bool on) { if (std::exchange(waiting, on) != on) emit(slot, ON_PLAY_WAIT, on); }
    void fail(const std::string &why) { failed = true; waits(false); emit(slot, ON_MEDIA_FAIL, 0, why); }
    void tellTime();
    void clockwork();
    bool tick(double ms);
    bool transfer();
    void setPoster(std::string from);
    void awake(bool on);

    std::string url, poster;
    uint32_t flags = 0, fit = 0, each = 0;
    float volume = 1, rate = 1;
    bool given = false;

    Com<IMFMediaEngine> engine;
    uint64_t serial = 0;       // of what is open: what the engine says of an earlier one is late
    uint32_t openedOn = 0;     // the graphics devices it was opened with
    bool loaded = false, failed = false, waiting = false, played = false, hushed = false, keyed = false, told = false;
    double resume = 0;         // where to go on once it is loaded
    double aim = -1;           // where a seek goes that is on its way
    Size natural{};

    Com<ID3D11Texture2D> texture;
    Com<ID2D1Bitmap1> bitmap;
    UINT broad = 0, high = 0;
    bool filled = false;
    std::shared_ptr<Still> cover;
    Stop covering;

    Ticket ticket = 0;
    double wants = 0;          // waits for a picture until then, though it is paused
    Timer timer = 0;
    HANDLE sleepless = nullptr;
    bool lit = false;

    Controls controls;
    Screen *screen = nullptr;
};

void Player::args(Reader a) {
    keep(a.str());
    std::string from(a.str()), picture(a.str());
    const uint32_t f = a.u32(), had = flags;
    volume = std::clamp(a.f32(), 0.f, 1.f);
    const float before = rate;
    rate = a.f32();
    const uint32_t way = a.u32(), ms = a.u32();
    const bool fresh = !given || from != url;
    given = true;
    flags = f;
    if (std::exchange(fit, way) != way) repaint();
    if ((f ^ had) & P_MUTED) hushed = false;
    if (picture != poster) setPoster(std::move(picture));
    if (std::exchange(controls.offered, !sound && f & P_CONTROLS) != controls.offered) { redraw(); pump(); }
    if (fresh) { url = std::move(from); told = false; open(0); }
    else if (engine) apply(((f ^ had) & P_PAUSED) || before != rate);
    if (fresh || ms != each) { each = ms; clockwork(); }
    if (screen && !screen->whole && !(f & P_FLOATING)) leave();
}
void Player::open(double at) {
    close();
    filled = false;
    resume = at;
    repaint();
    if (url.empty()) return;
    // Blood hears of what goes wrong once it knows of the view.
    const auto later = [this](std::string why) { post([me = Ref(this), n = serial, why = std::move(why)] { if (auto *p = static_cast<Player *>(me.get()); p && p->serial == n) p->fail(why); }); };
    const std::wstring where = link(url);
    if (where.empty()) { later("outside the app's folders"); return; }
    if (!ready()) { later(NO_MEDIA); return; }
    // An engine on new devices cannot draw into a picture of the old ones.
    if (openedOn != gfx().generation) { texture = nullptr; bitmap = nullptr; }
    openedOn = gfx().generation;
    HRESULT hr = makeEngine(sound, [me = Ref(this), n = serial](DWORD event, DWORD_PTR a, DWORD b) {
        if (auto *p = static_cast<Player *>(me.get()); p && p->serial == n) p->heard(event, a, b);
    }, engine);
    if (SUCCEEDED(hr)) {
        apply(true);
        const BSTR source = SysAllocStringLen(where.data(), UINT(where.size()));
        hr = engine->SetSource(source);
        SysFreeString(source);
    }
    if (FAILED(hr)) { engine = nullptr; later(said(hr)); return; }
    wants = now() + PATIENCE;
}
/// The last picture stays.
void Player::close() {
    serial++;
    if (const auto e = std::exchange(engine, nullptr)) { e->Pause(); e->Shutdown(); }
    loaded = failed = waiting = played = false;
    aim = -1;
    clockwork(); // no time is told any more
    awake(false);
}
/// Has the engine do as the app said; `turned` when it says to play or to pause anew. Otherwise what the user did with the
/// controls stays.
void Player::apply(bool turned) {
    engine->SetMuted(muted());
    engine->SetVolume(volume);
    engine->SetLoop(FALSE); // the app hears of each round
    if (rate > 0) { engine->SetDefaultPlaybackRate(rate); engine->SetPlaybackRate(rate); }
    if (!turned) { repaint(); return; }
    const bool on = !(flags & P_PAUSED) && rate > 0;
    if (on && !failed) { engine->Play(); played = true; } else { engine->Pause(); played = false; }
    if (on && !loaded && !failed) post([me = Ref(this), n = serial] { if (auto *p = static_cast<Player *>(me.get()); p && p->serial == n && !p->loaded && p->playing()) p->waits(true); });
    controls.show();
    changed();
}
void Player::heard(DWORD event, DWORD_PTR a, DWORD b) {
    if (!engine) return;
    switch (event) {
        case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA: {
            if (std::exchange(loaded, true) || failed) return;
            DWORD w = 0, h = 0, across = 0, down = 0;
            if (!sound && SUCCEEDED(engine->GetNativeVideoSize(&w, &h)) && w && h) {
                // Its points need not be square.
                engine->GetVideoAspectRatio(&across, &down);
                natural = {across && down ? std::round(float(h) * float(across) / float(down)) : float(w), float(h)};
            } else natural = {};
            if (const double to = std::exchange(resume, 0); to > 0) engine->SetCurrentTime(to);
            wants = now() + PATIENCE;
            // Opened again after the graphics devices were lost, it is the same to the app.
            if (!std::exchange(told, true)) {
                Bytes size;
                size.f32(natural.w);
                size.f32(natural.h);
                emit(slot, ON_PLAY_LOAD, float(length()), size);
            }
            break;
        }
        case MF_MEDIA_ENGINE_EVENT_PLAYING: case MF_MEDIA_ENGINE_EVENT_CANPLAY: case MF_MEDIA_ENGINE_EVENT_BUFFERINGENDED:
            if (loaded) waits(false);
            break;
        case MF_MEDIA_ENGINE_EVENT_WAITING: case MF_MEDIA_ENGINE_EVENT_BUFFERINGSTARTED:
            if (playing()) waits(true);
            break;
        case MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY: wants = now() + PATIENCE; break;
        case MF_MEDIA_ENGINE_EVENT_SEEKED:
            if (engine->IsSeeking()) return; // a later one is on its way
            aim = -1;
            wants = now() + PATIENCE;
            tellTime();
            break;
        case MF_MEDIA_ENGINE_EVENT_PAUSE: tellTime(); break;
        case MF_MEDIA_ENGINE_EVENT_PLAY: case MF_MEDIA_ENGINE_EVENT_DURATIONCHANGE: case MF_MEDIA_ENGINE_EVENT_VOLUMECHANGE: break;
        case MF_MEDIA_ENGINE_EVENT_ENDED:
            tellTime();
            emit(slot, ON_PLAY_END);
            if (flags & P_REPEAT && !(flags & P_PAUSED) && engine) { engine->SetCurrentTime(0); engine->Play(); }
            break;
        case MF_MEDIA_ENGINE_EVENT_ERROR:
            if (!failed) fail(wrong(DWORD(a), HRESULT(b)));
            break;
        default: return;
    }
    changed();
}
/// It plays or stopped: the app hears of what it did not ask for itself.
void Player::changed() {
    const bool on = playing();
    if (on != played) {
        played = on;
        if (!on) waits(false);
        controls.show();
        if (on == !!(flags & P_PAUSED)) post([me = Ref(this), on] { if (auto *p = static_cast<Player *>(me.get()); p && p->played == on) emit(p->slot, ON_PLAY_STATE, on); });
        access::changed(this);
    }
    clockwork();
    awake(on && !sound && natural.w > 0);
    pump();
    repaint();
}
void Player::tellTime() {
    if (!loaded || !each) return;
    Bytes b;
    b.f32(float(length()));
    emit(slot, ON_PLAY_TIME, float(time()), b);
}
void Player::clockwork() {
    const bool on = each && playing();
    if (!on || !timer) {
        if (timer) cancel(std::exchange(timer, 0));
        if (on) timer = every(std::max(each, 16u), [me = Ref(this), ms = each] {
            auto *p = static_cast<Player *>(me.get());
            if (!p) return;
            if (p->each != ms) { cancel(std::exchange(p->timer, 0)); p->clockwork(); }
            else if (p->playing() && !p->waiting) p->tellTime();
        });
    }
}
/// The screen stays on while a picture moves.
void Player::awake(bool on) {
    if (on == lit) return;
    if (on && !sleepless) {
        REASON_CONTEXT why{};
        why.Version = POWER_REQUEST_CONTEXT_VERSION;
        why.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        why.Reason.SimpleReasonString = const_cast<LPWSTR>(L"A video is playing");
        sleepless = PowerCreateRequest(&why);
        if (sleepless == INVALID_HANDLE_VALUE) sleepless = nullptr;
    }
    lit = on;
    if (sleepless) { if (on) PowerSetRequest(sleepless, PowerRequestDisplayRequired); else PowerClearRequest(sleepless, PowerRequestDisplayRequired); }
}

// The picture

void Player::pump() {
    if (sound || ticket) return;
    ticket = frames([me = Ref(this)](double ms) {
        auto *p = static_cast<Player *>(me.get());
        if (!p) return false;
        const bool on = p->tick(ms);
        if (!on) p->ticket = 0;
        return on;
    });
}
bool Player::tick(double ms) {
    LONGLONG when;
    if (engine && openedOn == gfx().generation && engine->OnVideoStreamTick(&when) == S_OK) {
        // Where nobody sees it, it is not worth copying.
        const Window *w = window();
        const bool seen = screen || (w && w->open() && seenOf(*this).w > 0);
        if ((seen || ms < wants) && transfer()) { wants = 0; repaint(); }
    }
    const bool moves = (screen ? screen->controls : controls).look();
    return playing() || moves || ms < wants;
}
bool Player::transfer() {
    DWORD w = 0, h = 0;
    if (FAILED(engine->GetNativeVideoSize(&w, &h)) || !w || !h) return false;
    if (!texture || broad != w || high != h) {
        filled = false;
        texture = nullptr;
        bitmap = nullptr;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w; d.Height = h;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        Com<IDXGISurface> surface;
        const auto how = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        HRESULT hr = gfx().d3d->CreateTexture2D(&d, nullptr, &texture);
        if (SUCCEEDED(hr)) hr = texture.As(&surface);
        if (SUCCEEDED(hr)) hr = gfx().dc->CreateBitmapFromDxgiSurface(surface.Get(), how, &bitmap);
        if (FAILED(hr)) { texture = nullptr; log("a picture of the video: %s", said(hr).c_str()); return false; }
        broad = w;
        high = h;
    }
    const RECT all{0, 0, LONG(w), LONG(h)};
    const MFARGB black{0, 0, 0, 255};
    if (FAILED(engine->TransferVideoFrame(texture.Get(), nullptr, &all, &black))) return false;
    return filled = true;
}
void Player::setPoster(std::string from) {
    poster = std::move(from);
    if (covering) covering();
    covering = nullptr;
    cover = nullptr;
    repaint();
    if (!poster.empty() && !sound) covering = load(poster, [me = Ref(this)](std::shared_ptr<Still> s, const std::string &why) {
        auto *p = static_cast<Player *>(me.get());
        if (!p) return;
        p->covering = nullptr;
        if (!s) log("the poster %s: %s", p->poster.c_str(), why.c_str());
        p->cover = std::move(s);
        p->repaint();
    });
}
/// The picture, or the poster until there is one, in a box; what goes over its edges is left out.
void Player::paint(Draw &d, Size s, uint32_t how) {
    if (engine && openedOn != gfx().generation) {
        // The devices it decodes on are gone: it is opened anew where it was.
        texture = nullptr; bitmap = nullptr; filled = false;
        post([me = Ref(this)] {
            auto *p = static_cast<Player *>(me.get());
            if (!p || !p->engine || p->openedOn == gfx().generation) return;
            const bool on = p->playing();
            p->open(p->time());
            if (p->engine && on != p->playing()) { if (on) p->engine->Play(); else p->engine->Pause(); p->played = on; }
            p->pump();
        });
    }
    ID2D1Bitmap *b = filled ? bitmap.Get() : cover ? cover->on(d.dc) : nullptr;
    if (!b || s.w <= 0 || s.h <= 0) return;
    const D2D1_SIZE_F px = b->GetSize();
    const Size as = filled && natural.w > 0 ? natural : Size{px.width, px.height};
    const Rect to = fitted(as.w, as.h, s, how);
    const float l = std::max(to.x, 0.f), t = std::max(to.y, 0.f), r = std::min(to.x + to.w, s.w), u = std::min(to.y + to.h, s.h);
    if (r <= l || u <= t) return;
    const float kx = px.width / to.w, ky = px.height / to.h;
    const D2D1_RECT_F from{(l - to.x) * kx, (t - to.y) * ky, (r - to.x) * kx, (u - to.y) * ky};
    d.dc->DrawBitmap(b, D2D1::RectF(l, t, r, u), 1, kx > d.scale ? D2D1_INTERPOLATION_MODE_MULTI_SAMPLE_LINEAR : D2D1_INTERPOLATION_MODE_LINEAR, from);
}
void Player::draw(Draw &d) {
    if (sound) return;
    const Size s{drawn.w, drawn.h};
    if (screen) {
        // It is somewhere else for now.
        d.dc->FillRectangle({0, 0, s.w, s.h}, brush(D2D1::ColorF(0, 0, 0, 0.8f)));
        if (!screen->whole) write(d, L"\uE8A7", {0, 0, s.w, s.h}, 0.6f, true);
        return;
    }
    paint(d, s, fit);
    controls.draw(d, s);
}

// What the user does

void Player::toggle() {
    if (!engine || failed) return;
    if (playing()) engine->Pause();
    else {
        if (engine->IsEnded()) engine->SetCurrentTime(0);
        engine->Play();
    }
    changed();
}
void Player::seek(double secs) {
    if (!engine) return;
    if (!loaded) { resume = finite(secs); return; }
    const double all = length();
    aim = all > 0 ? std::min(finite(secs), all) : finite(secs);
    if (FAILED(engine->SetCurrentTime(aim))) aim = -1;
    wants = now() + PATIENCE;
    pump();
    repaint();
}
bool Player::push(Controls::Part part) {
    switch (part) {
        case Controls::TOGGLE: toggle(); break;
        case Controls::SOUND:
            hushed = !hushed;
            if (engine) engine->SetMuted(muted());
            pump();
            break;
        case Controls::SMALL: if (screen && !screen->whole) leave(); else enter(false); break;
        case Controls::WHOLE: if (inWhole()) leave(); else enter(true); break;
        default: return false;
    }
    return true;
}
bool Player::command(const Key &k) {
    if (!k.down || k.mods) return false;
    if (k.vk == VK_SPACE) { if (!k.repeat) toggle(); }
    else if (k.vk == VK_LEFT) seek(time() - 5);
    else if (k.vk == VK_RIGHT) seek(time() + 5);
    else if (k.vk == VK_ESCAPE && inWhole()) leave();
    else return false;
    (screen ? screen->controls : controls).show();
    return true;
}
void Player::act(uint32_t op, Reader a, uint32_t request) {
    if (op == 1) seek(a.f32());
    else if (op == 2) {
        const bool on = a.flag();
        if (on && mayFloat() && (!screen || screen->whole)) enter(false);
        else if (!on && screen && !screen->whole) leave();
    }
    reply(request, sys::DONE);
}

// In a window of its own

void Player::enter(bool whole) {
    if (sound) return;
    leave();
    const Window *w = window();
    MONITORINFO m{sizeof m};
    const HMONITOR on = MonitorFromWindow(w ? w->hwnd() : nullptr, MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoW(on, &m)) return;
    const float k = w ? hostOf(window()) ? hostOf(window())->scale() : w->scale() : 1;
    RECT to = m.rcMonitor;
    if (!whole) {
        const float ratio = natural.w > 0 && natural.h > 0 ? natural.h / natural.w : 9.f / 16;
        const float across = ratio > 1 ? 240 / ratio : 360, down = across * ratio;
        to = {m.rcWork.right - LONG((across + 24) * k), m.rcWork.bottom - LONG((down + 24) * k), 0, 0};
        to.right = to.left + LONG(across * k);
        to.bottom = to.top + LONG(down * k);
    }
    screen = new Screen(*this, whole);
    screen->panel = openPanel(nullptr, false, false);
    putIn(screen, screen->panel->root());
    seat(screen);
    screen->setFrame({0, 0, float(to.right - to.left) / k, float(to.bottom - to.top) / k}, false);
    if (!whole) {
        const DWORD round = DWMWCP_ROUND;
        DwmSetWindowAttribute(screen->panel->hwnd(), DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof round);
    }
    placePanel(screen->panel, to, k);
    screen->controls.show();
    if (whole) onWhole() = this; else emit(slot, ON_PLAY_FLOAT, 1);
    redraw();
    pump();
}
void Player::leave() {
    Screen *was = std::exchange(screen, nullptr);
    if (!was) return;
    const bool whole = was->whole;
    if (onWhole() == this) onWhole() = nullptr;
    Window *panel = was->panel;
    hidePanel(panel);
    putAway(was);
    closePanel(panel);
    if (!whole) emit(slot, ON_PLAY_FLOAT, 0);
    controls.show();
    redraw();
    pump();
}

// ---- The controls

/// Where a part of the bar is; an empty one is not there. Narrow ones do without what matters less.
Rect Controls::place(Part part, Size s) const {
    if (!offered || s.w < BUTTON + 16 || s.h < BAR) return {};
    if (little) {
        if (part == TOGGLE) return {s.w / 2 - 24, s.h / 2 - 24, 48, 48};
        if (part == SMALL) return {s.w - BUTTON - 4, 4, BUTTON, BUTTON};
        return {};
    }
    const float y = s.h - BAR + (BAR - BUTTON) / 2;
    float right = s.w - 4;
    if (part == TOGGLE) return {4, y, BUTTON, BUTTON};
    for (Part one : {WHOLE, SMALL, SOUND}) {
        if (one == SMALL && !of.mayFloat()) continue;
        if (right - BUTTON < BUTTON + 48) { if (one == part) return {}; continue; }
        right -= BUTTON;
        if (one == part) return {right, y, BUTTON, BUTTON};
    }
    if (part != TRACK) return {};
    if (right - TIMES > BUTTON + 80) right -= TIMES;
    return {BUTTON + 14, y, right - 8 - (BUTTON + 14), BUTTON};
}
Controls::Part Controls::part(Point p, Size s) const {
    for (Part one : {TOGGLE, SOUND, SMALL, WHOLE}) if (place(one, s).contains(p)) return one;
    if (Rect r = place(TRACK, s); r.w > 0 && Rect{r.x - 8, r.y, r.w + 16, r.h}.contains(p)) return TRACK;
    return !little && p.y >= s.h - BAR ? NONE : PICTURE;
}
bool Controls::look() {
    const double ms = now();
    const bool show = offered && (dragging() || until > ms || !of.playing() || (of.hasKeys() && !little));
    const float step = seen > 0 ? float(std::clamp(ms - seen, 1.0, 64.0)) / 150 : 1.f;
    const float to = show ? 1.f : 0.f, next = reduceMotion() ? to : alpha < to ? std::min(alpha + step, to) : std::max(alpha - step, to);
    seen = ms;
    const double at = of.time(), all = of.length();
    const bool on = of.playing(), hush = of.muted();
    const bool other = next != alpha || on != plays || hush != silent || (next > 0 && (std::abs(at - time) > 0.1 || all != length));
    if (other) { alpha = next; time = at; length = all; plays = on; silent = hush; this->on.redraw(); }
    const bool goes = next != to || until > ms;
    if (!goes) seen = 0;
    return goes;
}
void Controls::draw(Draw &d, Size s) {
    if (!offered || alpha <= 0) return;
    const auto white = [&](float a) { return brush(D2D1::ColorF(1, 1, 1, a * alpha)); };
    const auto button = [&](Part one, const wchar_t *symbol) {
        const Rect r = place(one, s);
        if (r.w <= 0) return;
        if (little) d.dc->FillRoundedRectangle({r.d2d(), r.w / 2, r.w / 2}, brush(D2D1::ColorF(0, 0, 0, 0.55f * alpha)));
        if (over == one) d.dc->FillRoundedRectangle({r.d2d(), little ? r.w / 2 : 4, little ? r.w / 2 : 4}, white(held == one ? 0.08f : 0.14f));
        write(d, symbol, r, alpha, true);
    };
    if (little) d.dc->FillRectangle({0, 0, s.w, s.h}, brush(D2D1::ColorF(0, 0, 0, 0.25f * alpha)));
    else if (s.h >= BAR) d.dc->FillRectangle({0, s.h - BAR, s.w, s.h}, brush(D2D1::ColorF(0, 0, 0, 0.6f * alpha)));
    button(TOGGLE, plays ? L"\uE769" : L"\uE768");
    button(SOUND, silent ? L"\uE74F" : L"\uE767");
    button(SMALL, little ? L"\uE73F" : L"\uE8A7");
    button(WHOLE, of.inWhole() ? L"\uE73F" : L"\uE740");
    const Rect r = place(TRACK, s);
    if (r.w <= 0) return;
    const float y = r.y + r.h / 2, x = r.x + r.w * float(length > 0 ? std::clamp(time / length, 0.0, 1.0) : 0);
    d.dc->FillRoundedRectangle({{r.x, y - 2, r.x + r.w, y + 2}, 2, 2}, white(0.35f));
    d.dc->FillRoundedRectangle({{r.x, y - 2, x, y + 2}, 2, 2}, white(1));
    if (length > 0) { const float big = dragging() || over == TRACK ? 7.f : 5.f; d.dc->FillEllipse({{x, y}, big, big}, white(1)); }
    if (const Rect sound = place(SOUND, s); sound.x - (r.x + r.w) > TIMES)
        write(d, clock(time) + (length > 0 ? L" / " + clock(length) : L""), {r.x + r.w + 8, r.y, TIMES, r.h}, alpha, false);
}
bool Controls::press(const Press &p, Size s) {
    const auto seekTo = [&] {
        const Rect r = place(TRACK, s);
        if (const double all = of.length(); all > 0 && r.w > 0) of.seek(all * std::clamp((p.at.x - r.x) / r.w, 0.f, 1.f));
    };
    if (p.phase == P_WHEEL) return false;
    if (p.phase == P_LEAVE) { inside = false; over = NONE; until = std::min(until, now() + 300); of.pump(); on.redraw(); return true; }
    if (p.phase == P_DOWN) bare = p.hand && alpha < 0.5f;
    if (p.phase != P_CANCEL) show();
    const Part one = part(p.at, s);
    if (p.phase == P_HOVER || p.phase == P_UP) { inside = true; if (std::exchange(over, one) != one) on.redraw(); }
    of.pump();
    switch (p.phase) {
        case P_HOVER: return true;
        case P_DOWN:
            if (p.button) return false;
            held = one;
            moved = false;
            if (bare) held = PICTURE; // it brings them, and does nothing else
            else if (one == TRACK) seekTo();
            // The second click of two takes back what the first did.
            if (one == PICTURE && p.clicks == 2 && !little) { of.toggle(); of.push(WHOLE); held = NONE; }
            break;
        case P_MOVE: if (held == TRACK) seekTo(); break;
        case P_UP: {
            const Part was = std::exchange(held, NONE);
            if (std::exchange(bare, false)) return true;
            if (was == one && was == PICTURE && !little) of.toggle();
            else if (was == one && was != TRACK) of.push(one); // it may be gone after this
            return true;
        }
        case P_CANCEL: held = NONE; break;
    }
    on.redraw();
    return true;
}
std::vector<access::Piece> Controls::pieces(Size s) const {
    std::vector<access::Piece> all;
    for (Part one : {TOGGLE, TRACK, SOUND, SMALL, WHOLE}) if (place(one, s).w > 0) all.push_back({one, nullptr});
    return all;
}
void Controls::about(uint32_t part, access::About &a) const {
    a.role = access::R_BUTTON;
    a.presses = true;
    switch (part) {
        case TOGGLE: a.name = say(of.playing() ? PAUSE : PLAY); break;
        case SOUND: a.name = say(of.muted() ? UNMUTE : MUTE); break;
        case SMALL: a.name = little ? words::own(words::Close) : say(FLOATS); break;
        case WHOLE: a.name = words::own(words::FullScreen); a.checked = of.inWhole() ? 2 : 1; break;
        case TRACK:
            a.role = access::R_SLIDER;
            a.presses = false;
            a.name = say(POSITION);
            a.value = narrow(clock(of.time()) + L" / " + clock(of.length()));
            a.max = float(of.length());
            a.now = float(of.time());
            a.step = 5;
            a.sets = true;
            break;
    }
}

// ---- A window of its own

void Screen::draw(Draw &d) {
    const Size s{drawn.w, drawn.h};
    d.dc->FillRectangle({0, 0, s.w, s.h}, brush(D2D1::ColorF(0, 0, 0)));
    of.paint(d, s, 0);
    controls.draw(d, s);
}
void Screen::axAbout(uint32_t part, access::About &a) {
    if (part) controls.about(part, a);
    else { a.role = access::R_GROUP; a.name = access::nameOf(&of); if (a.name.empty()) a.name = say(FLOATS); }
}
bool Screen::axPress(uint32_t part) { return part && of.push(Controls::Part(part)); }
bool Screen::axSet(uint32_t part, double to) { if (part != Controls::TRACK) return false; of.seek(to); return true; }
/// The floating one is moved by its picture and sized by its lower right corner.
bool Screen::press(const Press &p) {
    const Size s{drawn.w, drawn.h};
    if (!whole && panel) {
        const float k = panel->scale();
        const POINT at = pointerAt();
        if (p.phase == P_DOWN && !p.button && !controls.place(Controls::TOGGLE, s).contains(p.at) && !controls.place(Controls::SMALL, s).contains(p.at)) {
            drag = p.at.x > s.w - 18 && p.at.y > s.h - 18 ? SIZES : MOVES;
            from = at;
            GetWindowRect(panel->hwnd(), &was);
            return true;
        }
        if (p.phase == P_MOVE && drag != NOTHING) {
            RECT to = was;
            if (drag == MOVES) OffsetRect(&to, at.x - from.x, at.y - from.y);
            else {
                const float ratio = float(was.bottom - was.top) / float(std::max(1L, was.right - was.left));
                const float across = std::clamp(float(was.right - was.left + at.x - from.x), 180 * k, 1600 * k);
                to.right = to.left + LONG(across);
                to.bottom = to.top + LONG(across * ratio);
                setFrame({0, 0, float(to.right - to.left) / k, float(to.bottom - to.top) / k}, false);
            }
            placePanel(panel, to, k);
            return true;
        }
        if (p.phase & (P_UP | P_CANCEL) && drag != NOTHING) { drag = NOTHING; return true; }
    }
    return controls.press(p, s);
}

VEIN_LOAD {
    onNative("video", [] { return new Player(false); }, [](Reader, float w) { return Size{w, std::round(w * 9 / 16)}; });
    onNative("audio", [] { return new Player(true); }, [](Reader, float) { return Size{}; });
    // The keyboard stays with the window below the full screen; that ends when the user goes to another program.
    hooks().key = [](Window &, const Key &k) { return onWhole() && onWhole()->command(k); };
    // Escape before anything below can take it for itself, such as a dialog the picture is in.
    hooks().message = [](Window &, UINT msg, WPARAM wp, LPARAM, LRESULT &result) {
        if (msg != WM_KEYDOWN || wp != VK_ESCAPE || !onWhole() || menu::isOpen() || !onWhole()->command({VK_ESCAPE, 0, true, false, mods(), "esc"})) return false;
        result = 0;
        return true;
    };
    hooks().focused = [](Window &) {
        if (onWhole()) after(100, [] {
            DWORD whose = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &whose);
            if (onWhole() && whose != GetCurrentProcessId()) onWhole()->leave();
        });
    };
}

}
}
