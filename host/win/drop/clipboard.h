// The clipboard, and what a drag carries, for every part of the host. On the main thread.
#pragma once
#include "../host.h"
#include <optional>

namespace vein::board {

/// The text on it, with "\n" at the end of a line; nothing when it holds none, or another app keeps it to itself.
std::optional<std::string> text();
/// Whether there is text, found without reading it: whether to offer Paste.
bool hasText();
/// Puts text on it in place of all that was there. False when another app keeps it to itself; `GetLastError` says more.
bool copy(std::string_view text);

/// One thing in several formats. Files go alone: with one, the rest is left out.
struct Clip {
    std::string text, html;                                 // a piece of HTML, without the page around it
    std::string image;                                      // a file of a picture: PNG, JPEG, GIF, WebP, HEIC and others
    std::vector<std::pair<std::string, std::string>> data;  // bytes by the name of their type, as in `Held::data`
    std::vector<std::wstring> files;                        // whole paths
};
bool copy(const Clip &c);

/// A picture as a file, `kind` its type, such as `public.png`, with its size in pixels.
struct Picture { uint32_t w = 0, h = 0; std::string kind, bytes; };

/// What is on the clipboard or in a drag. Types have one name on every system: `public.utf8-plain-text`, `public.html`,
/// `public.rtf`, `public.url`, `public.png`, `public.jpeg`, `com.compuserve.gif`, `public.tiff`, `com.microsoft.bmp` and
/// `public.file-url` stand for the formats of Windows; any other name is one of an app's own.
class Held {
public:
    virtual ~Held() = default;
    /// By a format of Windows, and its bytes as Windows keeps them.
    virtual bool has(UINT format) = 0;
    virtual std::optional<std::string> bytes(UINT format) = 0;
    virtual std::vector<UINT> formats() = 0;

    bool has(std::string_view kind);
    std::optional<std::string> data(std::string_view kind);
    /// As `board::text`, and the piece of HTML that was copied, without the page around it.
    std::optional<std::string> text();
    std::optional<std::string> html();
    std::vector<std::wstring> files();
    /// Whether there is a picture. One that is only beside files does not count: it is their icon.
    bool hasPicture();
    /// Reads the picture, and answers who makes it into a file; null when there is none. What it answers may run on any thread
    /// that has COM, as `sys::aside` does, once this is gone too: a large one takes a while.
    std::function<std::optional<Picture>()> picture();
    std::vector<std::string> kinds();
};
/// The clipboard, open for as long as this lives: for no longer than reading takes, for no other app gets in.
class Now final : public Held {
public:
    Now();
    ~Now() override;
    Now(const Now &) = delete;
    Now &operator=(const Now &) = delete;
    explicit operator bool() const { return on; }
    using Held::has;
    bool has(UINT format) override;
    std::optional<std::string> bytes(UINT format) override;
    std::vector<UINT> formats() override;
private:
    bool on;
};

/// The format of Windows a type goes by.
UINT formatOf(std::string_view kind);
/// A clip as Windows wants it, the best format first.
std::vector<std::pair<UINT, std::string>> written(const Clip &c);
/// Bytes as memory to be given away, or null.
HGLOBAL memory(std::string_view bytes);
std::optional<std::string> bytesOf(HGLOBAL h);
/// A picture's file in the formats other apps take. pictures.cpp
std::vector<std::pair<UINT, std::string>> pictured(const std::string &file);
/// A file of what `CF_DIB` holds, empty when it is none.
std::string bmpOf(std::string_view dib);

}
