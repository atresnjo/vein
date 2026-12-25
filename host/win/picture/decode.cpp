// Files into pixels, on a worker: bitmaps through Windows' codecs at the size they are wanted, animations put together
// frame by frame, a page of a PDF, and SVG.
#include "inside.h"
#include <shcore.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>
#include <array>
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shcore.lib")

namespace vein::pics {

double factor(Size own, float scale, const Want &w) {
    if (own.w <= 0 || own.h <= 0) return 1;
    const double natural = w.screen / scale;
    if (w.px.w <= 0 || w.px.h <= 0) return natural;
    const double x = w.px.w / own.w, y = w.px.h / own.h;
    switch (w.fit) {
        case FIT: return std::min(x, y);
        case CENTER: return natural;
        case SHRINK: return std::min(natural, std::min(x, y));
    }
    return std::max(x, y);
}

// ---- Bytes

static uint8_t byteAt(std::string_view f, size_t i) { return i < f.size() ? uint8_t(f[i]) : 0; }
static uint32_t big(std::string_view f, size_t i) { return uint32_t(byteAt(f, i)) << 24 | uint32_t(byteAt(f, i + 1)) << 16 | uint32_t(byteAt(f, i + 2)) << 8 | byteAt(f, i + 3); }
static uint32_t low(std::string_view f, size_t i, int bytes) { uint32_t n = 0; for (int k = 0; k < bytes; k++) n |= uint32_t(byteAt(f, i + k)) << (8 * k); return n; }
static bool begins(std::string_view f, std::string_view with, size_t at = 0) { return f.size() >= at + with.size() && f.substr(at, with.size()) == with; }

/// What DEFLATE packed. Nothing when it is damaged or longer than `most`.
std::optional<std::string> inflated(std::string_view in, size_t most) {
    static const uint16_t LENGTHS[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t LENGTH_BITS[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t BACK[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    size_t at = 0;
    uint32_t held = 0, have = 0;
    bool bad = false;
    auto bits = [&](uint32_t n) {
        while (have < n) { if (at >= in.size()) { bad = true; return 0u; } held |= uint32_t(uint8_t(in[at++])) << have; have += 8; }
        const uint32_t v = held & ((1u << n) - 1);
        held >>= n; have -= n;
        return v;
    };
    // A code's words by their lengths, then in the order of what they stand for.
    struct Code { uint16_t count[16] = {}, word[288] = {}; };
    auto build = [](Code &c, const uint8_t *lengths, int n) {
        for (int i = 0; i < n; i++) c.count[lengths[i]]++;
        c.count[0] = 0;
        uint16_t from[16] = {};
        for (int i = 1; i < 15; i++) from[i + 1] = uint16_t(from[i] + c.count[i]);
        for (int i = 0; i < n; i++) if (lengths[i]) c.word[from[lengths[i]]++] = uint16_t(i);
    };
    auto next = [&](const Code &c) -> int {
        int code = 0, first = 0, index = 0;
        for (int n = 1; n < 16 && !bad; n++) {
            code |= int(bits(1));
            if (code - c.count[n] < first) return c.word[index + (code - first)];
            index += c.count[n];
            first = (first + c.count[n]) << 1;
            code <<= 1;
        }
        bad = true;
        return 0;
    };
    std::string out;
    for (bool last = false; !last && !bad;) {
        last = bits(1);
        const uint32_t kind = bits(2);
        if (kind == 3) return {};
        if (kind == 0) {
            held = have = 0;
            const uint32_t n = low(in, at, 2);
            at += 4;
            if (at + n > in.size() || out.size() + n > most) return {};
            out.append(in.substr(at, n));
            at += n;
            continue;
        }
        Code words, backs;
        uint8_t lengths[320] = {};
        if (kind == 1) {
            for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            build(words, lengths, 288);
            for (int i = 0; i < 30; i++) lengths[i] = 5;
            build(backs, lengths, 30);
        } else {
            static const uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            const int nw = int(bits(5)) + 257, nb = int(bits(5)) + 1, nc = int(bits(4)) + 4;
            if (bad || nw > 286 || nb > 30) return {};
            for (int i = 0; i < nc; i++) lengths[ORDER[i]] = uint8_t(bits(3));
            Code all;
            build(all, lengths, 19);
            memset(lengths, 0, sizeof lengths);
            for (int i = 0; i < nw + nb && !bad;) {
                const int w = next(all);
                if (w < 16) { lengths[i++] = uint8_t(w); continue; }
                const uint8_t value = w == 16 && i ? lengths[i - 1] : 0;
                int times = w == 16 ? 3 + int(bits(2)) : w == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
                if (i + times > nw + nb) return {};
                while (times--) lengths[i++] = value;
            }
            build(words, lengths, nw);
            build(backs, lengths + nw, nb);
        }
        while (!bad) {
            const int w = next(words);
            if (w == 256) break;
            if (w < 256) { if (out.size() >= most) return {}; out.push_back(char(w)); continue; }
            if (w > 285) return {};
            const uint32_t n = LENGTHS[w - 257] + bits(LENGTH_BITS[w - 257]);
            const int b = next(backs);
            if (b > 29) return {};
            const size_t back = BACK[b] + bits(b < 2 ? 0 : uint32_t(b / 2 - 1));
            if (bad || back > out.size() || out.size() + n > most) return {};
            for (uint32_t i = 0; i < n; i++) out.push_back(out[out.size() - back]);
        }
    }
    if (bad) return {};
    return out;
}

static bool isPdf(std::string_view f) { return begins(f, "%PDF-"); }
/// The XML of an SVG file, inflated when it is gzipped (`.svgz`); nothing for anything else.
static std::optional<std::string> svgOf(std::string_view f) {
    std::string open;
    if (f.size() > 18 && begins(f, "\x1f\x8b\x08")) {
        const uint8_t flags = byteAt(f, 3);
        size_t at = 10;
        if (flags & 4) at += 2 + low(f, at, 2);
        for (int one : {8, 16}) if (flags & one) { while (at < f.size() && f[at]) at++; at++; }
        if (flags & 2) at += 2;
        if (at >= f.size() - 8) return {};
        auto all = inflated(f.substr(at, f.size() - 8 - at), 64 << 20);
        if (!all) return {};
        open = std::move(*all);
        f = open;
    }
    std::string_view head = f.substr(0, 4096);
    std::string narrowed;
    if (begins(f, "\xFF\xFE") || begins(f, "\xFE\xFF")) { // UTF-16: every other byte says enough
        for (size_t i = begins(f, "\xFF\xFE") ? 2 : 3; i < head.size(); i += 2) narrowed += head[i];
        head = narrowed;
    } else if (begins(f, "\xEF\xBB\xBF")) head.remove_prefix(3);
    while (!head.empty() && (head[0] == ' ' || head[0] == '\t' || head[0] == '\r' || head[0] == '\n')) head.remove_prefix(1);
    if (head.empty() || head[0] != '<' || sys::lower(head).find("<svg") == std::string::npos) return {};
    return open.empty() ? std::string(f) : std::move(open);
}

// ---- One picture of a file

/// How a pixel format is made up: whether it can be clear, and whether its numbers stand in a palette.
static bool plain(IWICBitmapSource *s) {
    WICPixelFormatGUID id;
    Com<IWICComponentInfo> info;
    Com<IWICPixelFormatInfo2> about;
    BOOL clear = TRUE;
    WICPixelFormatNumericRepresentation how = WICPixelFormatNumericRepresentationIndexed;
    UINT bits = 0;
    if (FAILED(s->GetPixelFormat(&id)) || FAILED(codecs()->CreateComponentInfo(id, &info)) || FAILED(info.As(&about))) return false;
    about->SupportsTransparency(&clear);
    about->GetNumericRepresentation(&how);
    about->GetBitsPerPixel(&bits);
    return !clear && how != WICPixelFormatNumericRepresentationIndexed && bits >= 8;
}
static Com<IWICBitmapSource> resized(Com<IWICBitmapSource> s, uint32_t w, uint32_t h) {
    UINT ow = 0, oh = 0;
    s->GetSize(&ow, &oh);
    if (ow == w && oh == h) return s;
    // A codec that can decode at a part of the size (JPEG) is asked to by the scaler.
    Com<IWICBitmapScaler> by;
    if (FAILED(codecs()->CreateBitmapScaler(&by)) || FAILED(by->Initialize(s.Get(), w, h, WICBitmapInterpolationModeFant))) return nullptr;
    return by;
}
/// Its colors as sRGB, by the profile in the file. What Windows cannot turn stays as it is.
static Com<IWICBitmapSource> matched(Com<IWICBitmapSource> s, IWICBitmapFrameDecode *frame) {
    UINT n = 0;
    if (FAILED(frame->GetColorContexts(0, nullptr, &n)) || !n || n > 16) return s;
    std::vector<Com<IWICColorContext>> all(n);
    std::vector<IWICColorContext *> raw;
    for (auto &one : all) { if (FAILED(codecs()->CreateColorContext(&one))) return s; raw.push_back(one.Get()); }
    if (FAILED(frame->GetColorContexts(n, raw.data(), &n))) return s;
    IWICColorContext *from = nullptr;
    for (auto *one : raw) {
        WICColorContextType type;
        UINT v = 0;
        if (FAILED(one->GetType(&type))) continue;
        if (type == WICColorContextProfile) {
            if (FAILED(one->GetProfileBytes(0, nullptr, &v)) || v < 128 || v > 16 << 20) continue;
            std::string bytes(v, 0), letters;
            if (FAILED(one->GetProfileBytes(v, reinterpret_cast<BYTE *>(bytes.data()), &v))) continue;
            // Its name is written in letters of one or two bytes.
            for (char c : bytes) if (c) letters += c;
            if (letters.find("sRGB IEC61966") != std::string::npos || letters.find("sRGB built-in") != std::string::npos) return s;
            from = one;
            break;
        }
        if (type == WICColorContextExifColorSpace && SUCCEEDED(one->GetExifColorSpace(&v)) && v == 2 && !from) from = one; // Adobe RGB
    }
    Com<IWICColorContext> to;
    if (!from || FAILED(codecs()->CreateColorContext(&to)) || FAILED(to->InitializeFromExifColorSpace(1))) return s;
    auto turn = [&](IWICBitmapSource *what) -> Com<IWICBitmapSource> {
        Com<IWICColorTransform> t;
        if (FAILED(codecs()->CreateColorTransformer(&t)) || FAILED(t->Initialize(what, from, to.Get(), GUID_WICPixelFormat32bppBGRA))) return nullptr;
        return t;
    };
    if (auto done = turn(s.Get())) return done;
    Com<IWICBitmapSource> open;
    if (SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, s.Get(), &open))) if (auto done = turn(open.Get())) return done;
    return s;
}
/// A frame as it lies in the file, at a size of its own.
static std::shared_ptr<Pixels> frameOf(IWICBitmapFrameDecode *frame, uint32_t w, uint32_t h) {
    UINT ow = 0, oh = 0;
    if (FAILED(frame->GetSize(&ow, &oh))) return nullptr;
    Com<IWICBitmapSource> s = frame;
    const bool smaller = w != ow || h != oh;
    if (smaller && plain(frame)) {
        if (auto less = resized(s, w, h)) if (auto done = read(matched(less, frame).Get())) return done;
        return nullptr;
    }
    s = matched(s, frame);
    if (!smaller) return read(s.Get());
    // Colors under clear pixels must not bleed into the others.
    Com<IWICBitmapSource> pre;
    if (FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, s.Get(), &pre))) return nullptr;
    auto less = resized(pre, w, h);
    return less ? read(less.Get()) : nullptr;
}
static uint32_t orientationOf(IWICBitmapFrameDecode *frame) {
    Com<IWICMetadataQueryReader> q;
    if (FAILED(frame->GetMetadataQueryReader(&q))) return 1;
    for (const wchar_t *name : {L"System.Photo.Orientation", L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}", L"/exif/{ushort=274}", L"/eXIf/{ushort=274}"}) {
        PROPVARIANT v;
        PropVariantInit(&v);
        uint32_t o = 0;
        if (SUCCEEDED(q->GetMetadataByName(name, &v)) && v.vt == VT_UI2) o = v.uiVal;
        PropVariantClear(&v);
        if (o >= 1 && o <= 8) return o;
    }
    return 1;
}
static Com<IWICBitmapDecoder> decoderOf(std::string_view file) {
    Com<IWICBitmapDecoder> d;
    auto s = streamOf(file);
    if (s) codecs()->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &d);
    return d;
}

// ---- Animations

/// A frame as its file has it: a piece of the whole, laid over what is there or in its place.
struct Cel {
    std::shared_ptr<Pixels> pixels;
    uint32_t x = 0, y = 0;
    double seconds = 0;
    enum { KEEP, CLEAR, BEFORE } then = KEEP; // what happens to its place before the next
    bool over = true;
};
struct Reel {
    uint32_t w = 0, h = 0, count = 0, loops = 0;
    std::function<bool(uint32_t i, Cel &cel)> cel;
};

static uint32_t crc(std::string_view bytes) {
    static const auto table = [] {
        std::array<uint32_t, 256> t;
        for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (char b : bytes) c = table[(c ^ uint8_t(b)) & 255] ^ (c >> 8);
    return ~c;
}
static std::string big(uint32_t n) { return {char(n >> 24), char(n >> 16), char(n >> 8), char(n)}; }
/// An animated PNG: each of its frames is made a PNG of its own, which every Windows reads.
static std::optional<Reel> apng(std::string_view f) {
    if (!begins(f, "\x89PNG\r\n\x1a\n")) return {};
    struct One { uint32_t w, h, x, y; double seconds; uint8_t then, over; std::vector<std::string_view> data; };
    auto frames = std::make_shared<std::vector<One>>();
    auto shared = std::make_shared<std::string>(); // the chunks each frame needs: palette, clear color, profile
    std::string_view head;
    Reel r;
    bool animated = false, data = false;
    for (size_t at = 8; at + 12 <= f.size();) {
        const uint32_t n = big(f, at);
        if (n > f.size() - at - 12) break;
        const std::string_view kind = f.substr(at + 4, 4), body = f.substr(at + 8, n);
        if (kind == "IHDR" && n == 13) { head = body; r.w = big(body, 0); r.h = big(body, 4); }
        else if (kind == "acTL") { animated = true; r.loops = big(body, 4); }
        else if (kind == "fcTL" && n >= 26) {
            const uint32_t num = uint32_t(byteAt(body, 20)) << 8 | byteAt(body, 21), den = uint32_t(byteAt(body, 22)) << 8 | byteAt(body, 23);
            frames->push_back({big(body, 4), big(body, 8), big(body, 12), big(body, 16), double(num) / (den ? den : 100), byteAt(body, 24), byteAt(body, 25), {}});
        } else if (kind == "IDAT") { data = true; if (!frames->empty()) frames->back().data.push_back(body); }
        else if (kind == "fdAT" && n > 4) { if (!frames->empty()) frames->back().data.push_back(body.substr(4)); }
        else if (kind == "IEND") break;
        else if (!data && (kind == "PLTE" || kind == "tRNS" || kind == "gAMA" || kind == "cHRM" || kind == "sRGB" || kind == "iCCP" || kind == "sBIT")) shared->append(f.substr(at, n + 12));
        at += size_t(n) + 12;
    }
    if (!animated || frames->size() < 2 || head.empty()) return {};
    r.count = uint32_t(frames->size());
    r.cel = [=](uint32_t i, Cel &c) {
        const One &one = (*frames)[i];
        std::string png(f.substr(0, 8));
        auto chunk = [&](std::string body) { png += big(uint32_t(body.size() - 4)); png += body; png += big(crc(body)); };
        chunk("IHDR" + big(one.w) + big(one.h) + std::string(head.substr(8)));
        png += *shared;
        std::string all = "IDAT";
        for (auto part : one.data) all += part;
        chunk(std::move(all));
        chunk("IEND");
        auto d = decoderOf(png);
        Com<IWICBitmapFrameDecode> frame;
        if (!d || FAILED(d->GetFrame(0, &frame)) || !(c.pixels = frameOf(frame.Get(), one.w, one.h))) return false;
        c.x = one.x; c.y = one.y; c.seconds = one.seconds;
        // The first one has nothing before it to go back to.
        c.then = one.then == 1 || (one.then == 2 && i == 0) ? Cel::CLEAR : one.then == 2 ? Cel::BEFORE : Cel::KEEP;
        c.over = one.over != 0;
        return true;
    };
    return r;
}
static std::string little(uint32_t n, int bytes) { std::string s; for (int i = 0; i < bytes; i++) s += char(n >> (8 * i)); return s; }
/// An animated WebP, in the same way.
static std::optional<Reel> webp(std::string_view f) {
    if (!begins(f, "RIFF") || !begins(f, "WEBP", 8) || !begins(f, "VP8X", 12)) return {};
    auto frames = std::make_shared<std::vector<std::string_view>>();
    Reel r;
    r.w = low(f, 24, 3) + 1; r.h = low(f, 27, 3) + 1;
    for (size_t at = 12; at + 8 <= f.size();) {
        const size_t n = low(f, at + 4, 4);
        if (n > f.size() - at - 8) break;
        const std::string_view kind = f.substr(at, 4), body = f.substr(at + 8, n);
        if (kind == "ANIM") r.loops = low(body, 4, 2);
        else if (kind == "ANMF" && n > 24) frames->push_back(body);
        at += 8 + n + (n & 1);
    }
    if (frames->empty()) return {};
    r.count = uint32_t(frames->size());
    r.cel = [=](uint32_t i, Cel &c) {
        const std::string_view body = (*frames)[i], inside = body.substr(16);
        const uint32_t w = low(body, 6, 3) + 1, h = low(body, 9, 3) + 1, flags = byteAt(body, 15);
        std::string file = "WEBP";
        if (begins(inside, "ALPH")) file += "VP8X" + little(10, 4) + little(0x10, 4) + little(w - 1, 3) + little(h - 1, 3);
        file += inside;
        if (file.size() & 1) file += '\0';
        file = "RIFF" + little(uint32_t(file.size()), 4) + file;
        auto d = decoderOf(file);
        Com<IWICBitmapFrameDecode> frame;
        if (!d || FAILED(d->GetFrame(0, &frame)) || !(c.pixels = frameOf(frame.Get(), w, h))) return false;
        c.x = low(body, 0, 3) * 2; c.y = low(body, 3, 3) * 2;
        c.seconds = low(body, 12, 3) / 1000.0;
        c.then = flags & 1 ? Cel::CLEAR : Cel::KEEP;
        c.over = !(flags & 2);
        return true;
    };
    return r;
}
static uint32_t number(IWICMetadataQueryReader *q, const wchar_t *name) {
    PROPVARIANT v;
    PropVariantInit(&v);
    uint32_t n = 0;
    if (q && SUCCEEDED(q->GetMetadataByName(name, &v))) n = v.vt == VT_UI1 ? v.bVal : v.vt == VT_UI2 ? v.uiVal : v.vt == VT_UI4 ? v.ulVal : 0;
    PropVariantClear(&v);
    return n;
}
static std::optional<Reel> gif(std::string_view f, IWICBitmapDecoder *d) {
    UINT n = 0;
    if (!begins(f, "GIF8") || FAILED(d->GetFrameCount(&n)) || !n) return {};
    Reel r;
    r.w = low(f, 6, 2); r.h = low(f, 8, 2);
    r.count = n;
    // Once, unless it says how often, 0 for ever.
    r.loops = 1;
    if (size_t at = f.find("NETSCAPE2.0"); at != f.npos && byteAt(f, at + 11) == 3 && byteAt(f, at + 12) == 1) r.loops = low(f, at + 13, 2);
    r.cel = [d = Com<IWICBitmapDecoder>(d)](uint32_t i, Cel &c) {
        Com<IWICBitmapFrameDecode> frame;
        Com<IWICMetadataQueryReader> q;
        UINT w = 0, h = 0;
        if (FAILED(d->GetFrame(i, &frame)) || FAILED(frame->GetSize(&w, &h)) || !(c.pixels = read(frame.Get()))) return false;
        frame->GetMetadataQueryReader(&q);
        c.x = number(q.Get(), L"/imgdesc/Left"); c.y = number(q.Get(), L"/imgdesc/Top");
        c.seconds = number(q.Get(), L"/grctlext/Delay") / 100.0;
        const uint32_t then = number(q.Get(), L"/grctlext/Disposal");
        c.then = then == 2 ? Cel::CLEAR : then == 3 ? Cel::BEFORE : Cel::KEEP;
        c.over = true;
        return true;
    };
    return r;
}
static std::optional<Reel> reelOf(std::string_view f, IWICBitmapDecoder *d) {
    if (auto r = apng(f)) return r;
    if (auto r = webp(f)) return r;
    return gif(f, d);
}

/// Plays a reel frame by frame and keeps what is to be seen, at `w` by `h`. False when not even the first came.
static bool play(const Reel &r, uint32_t most, uint32_t w, uint32_t h, float blur, Pic &into) {
    if (!r.w || !r.h || uint64_t(r.w) * r.h > 64u << 20) return false;
    Pixels canvas(r.w, r.h);
    if (!canvas.bits) return false;
    memset(canvas.bits.get(), 0, canvas.size());
    double total = 0;
    for (uint32_t i = 0; i < std::min(r.count, most); i++) {
        Cel c;
        if (!r.cel(i, c)) break;
        const uint32_t x = std::min(c.x, r.w), y = std::min(c.y, r.h), cw = std::min(c.pixels->w, r.w - x), ch = std::min(c.pixels->h, r.h - y);
        std::unique_ptr<uint8_t[]> before;
        auto place = [&](uint32_t row) { return canvas.bits.get() + canvas.row() * (y + row) + size_t(x) * 4; };
        if (c.then == Cel::BEFORE) {
            before.reset(new (std::nothrow) uint8_t[size_t(cw) * ch * 4 + 1]);
            if (!before) break;
            for (uint32_t row = 0; row < ch; row++) memcpy(before.get() + size_t(cw) * 4 * row, place(row), size_t(cw) * 4);
        }
        for (uint32_t row = 0; row < ch; row++) {
            const uint8_t *from = c.pixels->bits.get() + c.pixels->row() * row;
            uint8_t *to = place(row);
            if (!c.over) { memcpy(to, from, size_t(cw) * 4); continue; }
            for (uint32_t k = 0; k < cw; k++, from += 4, to += 4) {
                const uint32_t a = 255 - from[3];
                if (a == 255) continue;
                for (int j = 0; j < 4; j++) to[j] = uint8_t(std::min(from[j] + (to[j] * a + 127) / 255, 255u));
            }
        }
        std::shared_ptr<Pixels> seen;
        if (w == r.w && h == r.h) {
            seen = std::make_shared<Pixels>(w, h);
            if (seen->bits) memcpy(seen->bits.get(), canvas.bits.get(), canvas.size()); else seen = nullptr;
        } else seen = scaled(canvas, w, h);
        if (!seen) break;
        soften(*seen, blur / 2);
        into.frames.push_back(std::move(seen));
        into.starts.push_back(total);
        total += c.seconds < 0.011 ? 0.1 : c.seconds;
        for (uint32_t row = 0; row < ch; row++) {
            if (c.then == Cel::CLEAR) memset(place(row), 0, size_t(cw) * 4);
            else if (c.then == Cel::BEFORE) memcpy(place(row), before.get() + size_t(cw) * 4 * row, size_t(cw) * 4);
        }
    }
    if (into.frames.empty()) return false;
    if (into.frames.size() > 1) { into.duration = total; into.loops = r.loops; } else into.starts.clear();
    return true;
}

// ---- A file

/// What a file has, opened.
struct Opened {
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame; // the one that stands for the file
    std::optional<Reel> reel;         // when it moves, or its first frame is only a piece of it
    GUID container{};
    UINT count = 0;
    uint32_t orientation = 1;
    uint32_t w = 0, h = 0;            // upright
};
static bool open(std::string_view file, Opened &o) {
    if (!codecs() || !(o.decoder = decoderOf(file)) || FAILED(o.decoder->GetFrameCount(&o.count)) || !o.count) return false;
    o.decoder->GetContainerFormat(&o.container);
    UINT best = 0;
    if (o.container == GUID_ContainerFormatIco) {
        // An icon has the same picture in several sizes.
        uint64_t most = 0;
        for (UINT i = 0; i < std::min(o.count, 64u); i++) {
            Com<IWICBitmapFrameDecode> f;
            UINT w = 0, h = 0;
            if (SUCCEEDED(o.decoder->GetFrame(i, &f)) && SUCCEEDED(f->GetSize(&w, &h)) && uint64_t(w) * h > most) { most = uint64_t(w) * h; best = i; }
        }
    }
    if (o.container == GUID_ContainerFormatPng || o.container == GUID_ContainerFormatWebp || o.container == GUID_ContainerFormatGif) o.reel = reelOf(file, o.decoder.Get());
    if (o.reel) { o.w = o.reel->w; o.h = o.reel->h; return o.w && o.h; }
    UINT w = 0, h = 0;
    if (FAILED(o.decoder->GetFrame(best, &o.frame)) || FAILED(o.frame->GetSize(&w, &h)) || !w || !h) return false;
    // The decoder of HEIF turns them itself.
    if (o.container != GUID_ContainerFormatHeif) o.orientation = orientationOf(o.frame.Get());
    o.w = o.orientation >= 5 ? h : w; o.h = o.orientation >= 5 ? w : h;
    return true;
}
static std::shared_ptr<Pixels> still(Opened &o, uint32_t w, uint32_t h) {
    if (o.reel) {
        Pic one;
        return play(*o.reel, 1, w, h, 0, one) ? std::const_pointer_cast<Pixels>(one.frames[0]) : nullptr;
    }
    const bool lies = o.orientation >= 5;
    return upright(frameOf(o.frame.Get(), lies ? h : w, lies ? w : h), o.orientation);
}

static const char *const UNREADABLE = "This is not a picture this system can read.", *const DAMAGED = "The picture cannot be decoded.";

/// The size a drawing is drawn at, in pixels.
static std::pair<uint32_t, uint32_t> canvasOf(Size own, const Want &w) {
    const double f = std::min(factor(own, 1, w), LONGEST / double(std::max(own.w, own.h)));
    return {uint32_t(std::max(1.0, std::ceil(own.w * f - 1e-4))), uint32_t(std::max(1.0, std::ceil(own.h * f - 1e-4)))};
}
static std::shared_ptr<Pic> drawing(std::shared_ptr<Pixels> p, Size own, float blur) {
    if (!p) return nullptr;
    soften(*p, blur / 2);
    auto pic = std::make_shared<Pic>();
    pic->frames.push_back(std::move(p));
    pic->pixels = own;
    return pic;
}

namespace rt = winrt::Windows;
/// A page, and its size in points as the file has them.
static rt::Data::Pdf::PdfPage pageOf(std::string_view file, uint32_t n, Size &size) {
    rt::Storage::Streams::InMemoryRandomAccessStream s;
    rt::Storage::Streams::DataWriter w(s);
    auto *at = reinterpret_cast<const uint8_t *>(file.data());
    w.WriteBytes(winrt::array_view<const uint8_t>(at, at + file.size()));
    w.StoreAsync().get();
    w.DetachStream();
    s.Seek(0);
    auto doc = rt::Data::Pdf::PdfDocument::LoadFromStreamAsync(s).get();
    if (!doc.PageCount()) return nullptr;
    auto page = doc.GetPage(std::min(n, doc.PageCount() - 1));
    // It counts 96 to an inch, PDF 72.
    size = {page.Size().Width * 0.75f, page.Size().Height * 0.75f};
    return page;
}
static std::shared_ptr<Pic> pdf(std::string_view file, const Want &want) {
    try {
        Size own;
        auto page = pageOf(file, want.page, own);
        if (!page || own.w <= 0 || own.h <= 0) return nullptr;
        const auto [w, h] = canvasOf(own, want);
        rt::Data::Pdf::PdfPageRenderOptions how;
        how.DestinationWidth(w); how.DestinationHeight(h);
        how.BackgroundColor({255, 255, 255, 255});
        how.IsIgnoringHighContrast(true);
        rt::Storage::Streams::InMemoryRandomAccessStream out;
        page.RenderToStreamAsync(out, how).get();
        Com<IStream> s;
        Com<IWICBitmapDecoder> d;
        Com<IWICBitmapFrameDecode> frame;
        if (FAILED(CreateStreamOverRandomAccessStream(reinterpret_cast<IUnknown *>(winrt::get_abi(out)), IID_PPV_ARGS(&s))) || FAILED(codecs()->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &d))
            || FAILED(d->GetFrame(0, &frame))) return nullptr;
        return drawing(read(frame.Get()), own, want.blur);
    } catch (...) { return nullptr; } // a password, or no PDF after all
}

PicRef decode(std::string_view file, const Want &want, float scale, std::string &why) {
    if (isPdf(file)) {
        auto p = pdf(file, want);
        if (!p) why = "The PDF cannot be read.";
        return p;
    }
    if (auto xml = svgOf(file)) {
        std::shared_ptr<Pic> p;
        if (auto svg = Svg::read(*xml)) { const auto [w, h] = canvasOf(svg->size, want); p = drawing(svg->draw(w, h), svg->size, want.blur); }
        if (!p) why = "The SVG cannot be read.";
        return p;
    }
    Opened o;
    if (!open(file, o)) { why = UNREADABLE; return nullptr; }
    const uint32_t frames = want.frames && o.reel ? std::min(o.reel->count, MOST_FRAMES) : 1;
    const Size own{float(o.w), float(o.h)};
    const double side = std::max(o.w, o.h);
    double longest = side * std::min(1.0, factor(own, scale, want));
    // An animation's frames together stay under 192 MiB.
    if (frames > 1) longest = std::min(longest, std::sqrt((192 << 20) / (4.0 * frames)));
    longest = std::min(longest, double(LONGEST));
    auto pic = std::make_shared<Pic>();
    pic->pixels = own;
    pic->scale = scale;
    pic->whole = longest >= side;
    if (!pic->whole) longest = std::ceil(longest);
    const uint32_t w = uint32_t(std::max(1.0, std::round(o.w * longest / side))), h = uint32_t(std::max(1.0, std::round(o.h * longest / side)));
    if (o.reel) { if (!play(*o.reel, frames, w, h, want.blur, *pic)) { why = DAMAGED; return nullptr; } return pic; }
    auto p = still(o, w, h);
    if (!p) { why = DAMAGED; return nullptr; }
    soften(*p, want.blur / 2);
    pic->frames.push_back(std::move(p));
    return pic;
}

Size measure(std::string_view file) {
    Size own;
    if (isPdf(file)) { try { pageOf(file, 0, own); } catch (...) {} return own; }
    if (auto xml = svgOf(file)) { auto svg = Svg::read(*xml); return svg ? svg->size : own; }
    Opened o;
    return open(file, o) ? Size{float(o.w), float(o.h)} : own;
}

std::optional<Head> headOf(std::string_view file, std::string &why) {
    Opened o;
    if (file.empty() || !open(file, o)) { why = file.empty() ? "there are no bytes" : "this is not a picture the system can read"; return {}; }
    Head h;
    h.w = o.w; h.h = o.h;
    h.frames = o.reel ? o.reel->count : o.count;
    // Several pictures in a TIFF, an icon or a burst are not an animation.
    h.moves = o.reel && o.reel->count > 1;
    h.lossy = o.container == GUID_ContainerFormatJpeg || o.container == GUID_ContainerFormatHeif;
    struct { GUID id; const char *mime, *extension; } static const KINDS[] = {
        {GUID_ContainerFormatPng, "image/png", "png"}, {GUID_ContainerFormatJpeg, "image/jpeg", "jpeg"}, {GUID_ContainerFormatGif, "image/gif", "gif"},
        {GUID_ContainerFormatWebp, "image/webp", "webp"}, {GUID_ContainerFormatTiff, "image/tiff", "tiff"}, {GUID_ContainerFormatBmp, "image/bmp", "bmp"},
        {GUID_ContainerFormatIco, "image/vnd.microsoft.icon", "ico"}, {GUID_ContainerFormatDds, "image/vnd.ms-dds", "dds"}, {GUID_ContainerFormatWmp, "image/jxr", "jxr"},
    };
    for (auto &k : KINDS) if (k.id == o.container) { h.mime = k.mime; h.extension = k.extension; }
    if (o.container == GUID_ContainerFormatHeif) {
        const bool av1 = begins(file, "avi", 8);
        h.mime = av1 ? "image/avif" : "image/heic";
        h.extension = av1 ? "avif" : "heic";
    }
    if (h.mime.empty()) {
        // Another codec, a camera's maker's for one, says it itself; the first of each counts.
        Com<IWICBitmapDecoderInfo> info;
        wchar_t words[256] = {};
        UINT n = 0;
        auto first = [&](size_t skip) { std::wstring_view s = words; s = s.substr(std::min(skip, s.size())); return narrow(s.substr(0, s.find(L','))); };
        if (SUCCEEDED(o.decoder->GetDecoderInfo(&info))) {
            if (SUCCEEDED(info->GetMimeTypes(256, words, &n))) h.mime = first(0);
            if (SUCCEEDED(info->GetFileExtensions(256, words, &n))) h.extension = sys::lower(first(1));
        }
    }
    return h;
}
std::shared_ptr<Pixels> shrunk(std::string_view file, double part, std::string &why) {
    Opened o;
    std::shared_ptr<Pixels> p;
    if (open(file, o)) {
        const double side = std::max(o.w, o.h), longest = part < 1 ? std::max(1.0, std::floor(side * part + 1e-6)) : side;
        p = still(o, uint32_t(std::max(1.0, std::floor(o.w * longest / side + 1e-6))), uint32_t(std::max(1.0, std::floor(o.h * longest / side + 1e-6))));
    }
    if (!p) why = "the picture is damaged or cut short";
    return p;
}
PixelsRef decoded(std::string_view file, uint32_t longest, std::string *why) {
    std::string words;
    if (isPdf(file) || svgOf(file)) {
        Want w;
        if (longest) w.px = {float(longest), float(longest)};
        auto p = decode(file, w, 1, words);
        if (!p && why) *why = words;
        return p ? p->frames[0] : nullptr;
    }
    auto head = headOf(file, words);
    std::shared_ptr<Pixels> p;
    if (head && uint64_t(head->w) * head->h > 268435456) { words = "it has too many pixels"; head.reset(); }
    if (head) p = shrunk(file, longest ? double(longest) / std::max(head->w, head->h) : 1, words);
    if (!p && why) *why = words;
    return p;
}
}
