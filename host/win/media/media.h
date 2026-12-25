// What the files of this folder share: media views by their key, events, addresses, what the user allows, and pictures that are
// loaded. media.cpp
#pragma once
#include "../system/system.h"
#include <ole2.h>

namespace vein::media {

/// Events, as in native/media.blood and the mobile package.
enum : uint32_t {
    ON_PLAY_LOAD = 3400, ON_PLAY_TIME, ON_PLAY_END, ON_PLAY_WAIT, ON_PLAY_STATE, ON_PLAY_FLOAT, ON_MEDIA_FAIL,
    ON_RECORD_LEVEL = 3410, ON_RECORD_DONE,
    ON_WEB_START = 3420, ON_WEB_LOAD, ON_WEB_STATE, ON_WEB_MESSAGE, ON_WEB_ASK, ON_WEB_GONE, ON_WEB_DOWNLOAD = 5900,
    ON_MAP_MOVE = 3430, ON_MAP_PICK, ON_CAMERA_CODE = 3440,
    ON_LOCATED = 3450, ON_LOCATE_FAIL, ON_MOTION_FAIL = 3471, ON_HEARD_START = 3480, ON_HEARD, ON_HEARD_END,
};
/// What `allow.*` answers, as mobile's `Allowed`.
enum : uint32_t { ALLOW_NOT_ASKED, ALLOW_DENIED, ALLOW_RESTRICTED, ALLOW_GRANTED, ALLOW_LIMITED };

/// A media view that commands reach by its key, through "media.do".
class Doer : public Node {
public:
    ~Doer() override;
    /// It answers `request`, once.
    virtual void act(uint32_t op, Reader a, uint32_t request) = 0;
protected:
    /// What `args` was given as the key. The last one with a key has it.
    void keep(std::string_view key);
private:
    std::string kept;
};

double takeDouble(Reader &r);
void putDouble(Bytes &b, double n);

/// `emit` for a node from any thread, while it is still there.
void tell(Ref node, uint32_t code, float b = 0, std::string body = {});
void unsupported(uint32_t request);
void allowed(uint32_t request, uint32_t allowed);
/// What Windows, its media or COM say of an error.
std::string said(HRESULT hr);

/// Whether this Windows has its media at all, which some editions lack. Starts it the first time. Any thread.
bool ready();
constexpr const char *NO_MEDIA = "this edition of Windows lacks its media features; the Media Feature Pack adds them";

/// "https" of `https://…`, in small letters; "" for a path, also for `C:\…` and the places of files.blood (`temp:`).
std::string schemeOf(std::string_view address);
/// The file an address or a path of files.blood leads to; "" when it is none, or outside of its place.
std::wstring pathOf(std::string_view address);
/// A web address as it is, or the `file:` address of a path; "" for nothing.
std::wstring link(std::string_view address);
/// The `file:` address of a file.
std::wstring linkOf(const std::wstring &file);
/// A new file in the temporary folder.
std::wstring temp(std::wstring_view extension);

/// Whether the user lets programs like this one use the "webcam", the "microphone" or the "location".
uint32_t privacy(const wchar_t *what);
/// Answers an `allow.*` with what `now` says. When `asking` and the user was not asked yet, Windows' page for it opens
/// (`privacy-speech`), and the answer comes once they chose or are back in the app.
void askPrivacy(uint32_t request, bool asking, const wchar_t *page, std::function<uint32_t()> now);

/// A picture that was loaded, in memory, as Direct2D takes it. Any thread makes it, the main thread draws it.
class Still {
public:
    UINT w = 0, h = 0;
    std::vector<uint8_t> pixels; // BGRA, premultiplied
    /// For the shared device context; null when it cannot be made.
    ID2D1Bitmap *on(ID2D1DeviceContext *dc);
private:
    Com<ID2D1Bitmap1> bitmap;
    uint32_t made = 0;
};
using Loaded = std::function<void(std::shared_ptr<Still>, const std::string &why)>;
/// From its bytes; null with the reason in `hr`. Any thread with COM. No side is longer than `most`.
std::shared_ptr<Still> decode(const void *bytes, size_t size, HRESULT &hr, UINT most = 4096);
/// Loads a web address or a file. `then` is told once, on the main thread, unless it is stopped before. `keep` is a file the
/// bytes of a picture from the web are kept in, and read from as long as they are younger than `days`, or when the web has none.
Stop load(const std::string &from, Loaded then, const std::wstring &keep = {}, int days = 0);

/// Where a picture of `w` by `h` goes in a box: 0 all of it shows, 1 it fills the box and is cut, 2 stretched.
Rect fitted(float w, float h, Size box, uint32_t fit);

}
