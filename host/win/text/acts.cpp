// What the menus of texts have, and what comes from the clipboard that is no text.
#include "field.h"
#include "../drop/clipboard.h"
#include "../overlay/words.h"
#include <objbase.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace vein::text {

std::vector<menu::Item> actItems(Node &n, Acts &a) {
    struct One { Act act; const char *symbol; words::Own word; const char *chord; };
    static const One ALL[] = {
        {Act::Undo, "arrow.uturn.backward", words::Undo, "cmd+z"}, {Act::Redo, "arrow.uturn.forward", words::Redo, "cmd+y"},
        {Act::Cut, "scissors", words::Cut, "cmd+x"}, {Act::Copy, "doc.on.doc", words::Copy, "cmd+c"}, {Act::Paste, "doc.on.clipboard", words::Paste, "cmd+v"},
        {Act::Delete, "trash", words::Delete, "forward"}, {Act::SelectAll, "", words::SelectAll, "cmd+a"},
    };
    std::vector<menu::Item> items;
    for (const One &one : ALL) {
        if (one.act == Act::Cut || one.act == Act::SelectAll) items.push_back(menu::line());
        const std::string title = *one.symbol ? std::string(one.symbol) + "|" + words::own(one.word) : words::own(one.word);
        items.push_back(menu::item(title, one.chord, [me = Ref(&n), act = one.act] { if (auto *a = dynamic_cast<Acts *>(me.get())) a->act(act); }));
        items.back().off = !a.can(one.act);
    }
    return items;
}
void actMenu(Node &n, Acts &a, Point at, bool byKey, std::vector<menu::Item> before) {
    Window *w = n.window();
    if (!w) return;
    auto items = actItems(n, a);
    if (!before.empty()) before.push_back(menu::line());
    items.insert(items.begin(), std::make_move_iterator(before.begin()), std::make_move_iterator(before.end()));
    menu::tidy(items);
    const Matrix m = n.toWindow();
    const POINT p = w->screen({at.x * m._11 + at.y * m._21 + m._31, at.x * m._12 + at.y * m._22 + m._32});
    menu::Where where;
    where.over = w;
    where.anchor = {p.x, p.y, p.x, p.y};
    where.byKey = byKey;
    menu::open(std::move(items), std::move(where));
}

void hidePointer() {
    BOOL hides = FALSE;
    SystemParametersInfoW(SPI_GETMOUSEVANISH, 0, &hides, 0);
    if (hides) SetCursor(nullptr);
}

/// A picture of the clipboard as the bytes of a PNG, whatever kind of file it is.
static std::string pngOf(const std::string &file) {
    IWICImagingFactory *wic = gfx().wic;
    Com<IWICStream> in;
    Com<IWICBitmapDecoder> decoder;
    Com<IWICBitmapFrameDecode> frame;
    Com<IStream> out;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> to;
    if (FAILED(wic->CreateStream(&in)) || FAILED(in->InitializeFromMemory(reinterpret_cast<BYTE *>(const_cast<char *>(file.data())), DWORD(file.size())))
        || FAILED(wic->CreateDecoderFromStream(in.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame))
        || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || FAILED(encoder->Initialize(out.Get(), WICBitmapEncoderNoCache))
        || FAILED(encoder->CreateNewFrame(&to, nullptr)) || FAILED(to->Initialize(nullptr)) || FAILED(to->WriteSource(frame.Get(), nullptr)) || FAILED(to->Commit()) || FAILED(encoder->Commit())) return {};
    HGLOBAL h = nullptr;
    STATSTG size{};
    if (FAILED(GetHGlobalFromStream(out.Get(), &h)) || FAILED(out->Stat(&size, STATFLAG_NONAME))) return {};
    std::string png;
    if (const void *p = GlobalLock(h)) { png.assign(static_cast<const char *>(p), size_t(size.cbSize.QuadPart)); GlobalUnlock(h); }
    return png;
}
std::vector<std::string> pastedFiles() {
    std::vector<std::string> all;
    std::string picture;
    {
        board::Now now;
        if (!now) return all;
        for (auto &f : now.files()) all.push_back(narrow(f));
        if (!all.empty() || now.has(CF_UNICODETEXT)) return all;
        if (auto png = now.data("public.png")) picture = std::move(*png);
        else for (const char *kind : {"com.microsoft.bmp", "public.tiff", "public.jpeg", "com.compuserve.gif"}) if (auto file = now.data(kind)) { picture = pngOf(*file); if (!picture.empty()) break; }
    }
    if (picture.empty()) return all;
    wchar_t folder[MAX_PATH + 1], name[40];
    GUID id;
    if (!GetTempPathW(MAX_PATH + 1, folder) || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40)) return all;
    const std::wstring path = std::wstring(folder) + std::wstring(name + 1, 36) + L".png";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { log("a pasted picture could not be written: %lu", GetLastError()); return all; }
    DWORD wrote = 0;
    const bool ok = WriteFile(f, picture.data(), DWORD(picture.size()), &wrote, nullptr) && wrote == picture.size();
    CloseHandle(f);
    if (ok) all.push_back(narrow(path)); else DeleteFileW(path.c_str());
    return all;
}
}
