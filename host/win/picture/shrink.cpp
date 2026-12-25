// Services about pictures that are not shown: made smaller, told what they are, and drawn from a canvas.
#include "inside.h"

namespace vein::pics {

static const uint64_t MOST_BYTES = 134217728, SCALED = 268435456, WHOLE = 67108864;
static const uint32_t MOST_WAIT = 32;

/// One after the other on a worker: each may take 256 MB. For the main thread.
class Line {
public:
    void add(std::function<void()> what) { all.push_back(std::move(what)); if (!busy) next(); }
private:
    std::deque<std::function<void()>> all;
    bool busy = false;
    void next() {
        if (!(busy = !all.empty())) return;
        auto what = std::move(all.front());
        all.pop_front();
        work(true, [this, what = std::move(what)] { what(); post([this] { next(); }); });
    }
};
static Line &bench() { static auto &l = *new Line; return l; }
static uint32_t waiting; // the main thread's

static void done(uint32_t request, int32_t status, std::string body) { post([=] { waiting--; if (request) reply(request, status, body); }); }
static void failed(uint32_t request, std::string words, int32_t how = sys::FAILED) { done(request, how, std::move(words)); }
static std::string tooLarge(uint64_t n) { return std::to_string(n) + " bytes are more than a picture may have: " + std::to_string(MOST_BYTES); }
static std::string outside(std::string_view path) { return "outside the app's folders: " + std::string(path); }

using With = std::function<void(const std::string &bytes)>;
/// Finds the bytes a call names, reading a file after what was asked of files before, and works on them in turn.
static void begin(uint32_t request, bool isFile, std::string_view what, With then) {
    const std::wstring path = isFile ? sys::fileOf(what) : std::wstring();
    if (isFile && path.empty()) return reply(request, sys::DENIED, outside(what));
    if (waiting >= MOST_WAIT) return reply(request, sys::FAILED, std::to_string(MOST_WAIT) + " pictures are waiting already");
    waiting++;
    auto bytes = std::make_shared<std::string>();
    auto run = [=] { bench().add([=] { then(*bytes); }); };
    if (!isFile) {
        if (what.size() > MOST_BYTES) return failed(request, tooLarge(what.size()));
        *bytes = what;
        return run();
    }
    sys::disk().run([=] {
        WIN32_FILE_ATTRIBUTE_DATA about;
        if (GetFileAttributesExW(sys::longPath(path).c_str(), GetFileExInfoStandard, &about))
            if (const uint64_t n = uint64_t(about.nFileSizeHigh) << 32 | about.nFileSizeLow; n > MOST_BYTES) return failed(request, tooLarge(n));
        auto all = sys::readFile(path);
        if (!all) {
            const auto f = sys::failureNow();
            return failed(request, f.words.empty() ? "the file cannot be read" : f.words, f.outcome == sys::DONE ? int32_t(sys::FAILED) : f.outcome);
        }
        *bytes = std::move(*all);
        post(run);
    });
}

struct Shrink { uint32_t w, h; Format format; float quality; std::wstring to; };
static void shrink(uint32_t request, const Shrink &how, const std::string &bytes) {
    std::string why;
    const auto head = headOf(bytes, why);
    if (!head) return failed(request, why);
    const uint64_t most = head->lossy ? SCALED : WHOLE;
    if (uint64_t(head->w) * head->h > most)
        return failed(request, std::to_string(head->w) + " × " + std::to_string(head->h) + " pixels are more than such a picture may have: " + std::to_string(most));
    const auto p = shrunk(bytes, std::min({1.0, how.w ? double(how.w) / head->w : 1.0, how.h ? double(how.h) / head->h : 1.0}), why);
    if (!p) return failed(request, why);
    const Format format = how.format == JPEG_OR_PNG ? opaque(*p) ? JPEG : PNG : how.format;
    HRESULT hr = S_OK;
    std::string file = encoded(*p, format, how.quality >= 0 ? how.quality : 0, &hr);
    if (file.empty()) {
        const bool none = format == HEIC && (hr == WINCODEC_ERR_COMPONENTNOTFOUND || hr == WINCODEC_ERR_COMPONENTINITIALIZEFAILURE || hr == REGDB_E_CLASSNOTREG || hr == HRESULT(0xC00D5212)); // no HEVC encoder
        return none ? failed(request, "this system cannot write HEIC", sys::UNSUPPORTED) : failed(request, "the picture could not be encoded");
    }
    Bytes b;
    b.u32(p->w); b.u32(p->h);
    sys::put64(b, file.size());
    b.str(format == PNG ? "image/png" : format == JPEG ? "image/jpeg" : "image/heic");
    if (how.to.empty()) { b.str(file); return done(request, sys::DONE, std::move(b.b)); }
    b.str({});
    sys::disk().run([=, to = how.to, file = std::move(file)] {
        if (sys::makeFolder(sys::folderOf(to)) && sys::writeFile(to, file)) return done(request, sys::DONE, b.b);
        const auto f = sys::failureNow();
        failed(request, f.words.empty() ? "the file cannot be written" : f.words, f.outcome == sys::DONE ? int32_t(sys::FAILED) : f.outcome);
    });
}
static void kind(uint32_t request, const std::string &bytes) {
    std::string why;
    const auto head = headOf(bytes, why);
    if (!head) return failed(request, why);
    Bytes b;
    b.u32(head->w); b.u32(head->h); b.u32(head->frames); b.u32(head->moves);
    b.str(head->mime); b.str(head->extension);
    done(request, sys::DONE, std::move(b.b));
}

// ---- A canvas drawn into a picture

/// draw/canvas.blood: draws the operations of a canvas into `d`, whose `dc` belongs to `gfx().d2d` and is not the shared one, `size`
/// points large. Colors are `argb(color, dark)`; there is no window (`d.window` is null). Without `kept` it waits for pictures.
extern "C" void VeinArtCanvas(Draw *d, const uint8_t *ops, uint64_t length, plain::Size size, int32_t dark, IUnknown *kept);

static std::string brief(float n) { char s[32]; snprintf(s, sizeof s, "%g", double(n)); return s; }
static uint32_t beingDrawn;
static void paint(uint32_t request, Reader r) {
    const uint32_t MOST = 16;
    const float SIDE = 16384;
    const float w = r.f32(), h = r.f32();
    float scale = r.f32();
    const bool dark = r.flag(), isJpeg = r.flag();
    const float quality = r.f32();
    if (scale == 0) scale = front() ? front()->scale() : float(GetDpiForSystem()) / 96;
    if (!(std::isfinite(w) && std::isfinite(h) && std::isfinite(scale) && w > 0 && h > 0 && scale > 0))
        return reply(request, sys::FAILED, "a picture of " + brief(w) + " × " + brief(h) + " points at " + brief(scale) + " pixels a point has no size");
    const double across = std::ceil(double(w) * scale), down = std::ceil(double(h) * scale);
    if (across > SIDE || down > SIDE || across * down > double(WHOLE))
        return reply(request, sys::FAILED, std::to_string(uint64_t(across)) + " × " + std::to_string(uint64_t(down)) + " pixels are more than a picture may have: 16384 a side, " + std::to_string(WHOLE) + " in all");
    if (beingDrawn >= MOST) return reply(request, sys::FAILED, std::to_string(MOST) + " pictures are being drawn already");
    beingDrawn++;
    // The device is the main thread's, and so is the drawing; each has a round of its own, and the files are made elsewhere.
    post([=, ops = std::string(reinterpret_cast<const char *>(r.at), r.at && r.at < r.end ? size_t(r.end - r.at) : 0)] {
        const auto p = drawn({w, h}, scale, [&](Draw &d) { VeinArtCanvas(&d, reinterpret_cast<const uint8_t *>(ops.data()), ops.size(), {w, h}, dark, nullptr); });
        if (!p) {
            beingDrawn--;
            return reply(request, sys::FAILED, "no memory for " + std::to_string(uint64_t(across)) + " × " + std::to_string(uint64_t(down)) + " pixels");
        }
        bench().add([=] {
            std::string file = encoded(*p, isJpeg ? JPEG : PNG, quality);
            post([=, file = std::move(file)] {
                beingDrawn--;
                if (file.empty()) reply(request, sys::FAILED, "the picture could not be encoded"); else reply(request, sys::DONE, file);
            });
        });
    });
}

VEIN_LOAD {
    onCall("picture.shrink", [](uint32_t request, Reader r) {
        const bool isFile = r.flag();
        const auto from = r.str();
        Shrink how{};
        how.w = r.u32(); how.h = r.u32();
        how.format = Format(std::min(r.u32(), uint32_t(JPEG_OR_PNG)));
        how.quality = r.f32();
        const auto to = r.str();
        if (!to.empty() && (how.to = sys::fileOf(to)).empty()) return reply(request, sys::DENIED, outside(to));
        begin(request, isFile, from, [=](const std::string &bytes) { shrink(request, how, bytes); });
    });
    onCall("picture.kind", [](uint32_t request, Reader r) {
        const bool isFile = r.flag();
        begin(request, isFile, r.str(), [=](const std::string &bytes) { kind(request, bytes); });
    });
    onCall("picture", paint);
}
}
