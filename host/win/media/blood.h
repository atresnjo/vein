// What the media files in Blood use of system/, which is C++ still, and what C++ and Blood media views do for each other until
// all of them are Blood.
#pragma once
#include "../blood.h"
#include "../drop/clipboard.h"

namespace vein {

/// The method of `media::Doer`, for a node made in Blood: an object with `NodeCalls` that has this too. It answers `request`, once.
MIDL_INTERFACE("6b1f0a52-3c1e-4d0c-9a51-7d1be5a10031") DoerCalls : public IUnknown {
    virtual void STDMETHODCALLTYPE act(Node *n, uint32_t op, plain::Reader args, uint32_t request) = 0;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wreturn-type-c-linkage"
extern "C" {
/// `sys::readFile`. Any thread.
plain::Reader VeinMediaRead(const char *path, uint64_t length, bool *there);
/// `sys::writeFile`. Any thread.
bool VeinMediaWrite(const char *path, uint64_t length, const uint8_t *bytes, uint64_t size);
/// `sys::disk().run`.
void VeinMediaDisk(void (*f)(uint64_t data), uint64_t data);
/// Gets a web address whole. `end` comes once, on the main thread and never from within this call: the status and the bytes, or
/// -1 and the words for why there are none.
uint64_t VeinMediaFetch(const char *address, uint64_t length, const char *accept, uint64_t size, void (*end)(int32_t status, plain::Reader body, IUnknown *data), IUnknown *data);
/// Nothing comes any more.
void VeinMediaDrop(uint64_t fetch);
/// `IXAudio2::CreateSourceVoice` for a wave format of any length, at an address; Blood would hand on the first part of it alone.
/// `told` is an `IXAudio2VoiceCallback`, and what comes back an `IXAudio2SourceVoice` or 0.
uint64_t VeinMediaVoice(IUnknown *engine, uint64_t format, uint64_t told, int32_t *hr);
/// `menu::isOpen` and `access::nameOf`.
bool VeinMenuIsOpen();
plain::Reader VeinNameOf(Node *n);

/// Where the user is, in degrees, and within how many meters: `f` hears it on the main thread, never from within this call, each time
/// it changes. 0 when it cannot be watched now. It asks nobody whether it may. In use/map_here.cpp, so only for the map.
uint64_t VeinMapHere(void (*f)(double lat, double lon, double unsure, IUnknown *data), IUnknown *data);
/// Nothing comes any more, and `data` is let go of.
void VeinMapHereEnd(uint64_t watch);

// ---- What use/camera.blood needs of WinRT. The bodies are in use/camera_scan.cpp, which only an app with the camera has. For a thread that
// may wait and has COM; `hr` is how it went.

/// The cameras that are on: of each its id, its `Panel` and whether it is the usual one.
plain::Reader VeinCameras(int32_t *hr);
/// Windows' scanner that looks through this camera, for `VeinScannerClose`; 0 when there is none.
uint64_t VeinScannerFind(const char *camera, uint64_t length, int32_t *hr);
/// Windows' numbers for the kinds of codes: those of `CODES` in camera.blood, UPC-A, and then all that this scanner knows.
plain::Reader VeinScannerKinds(uint64_t scanner, int32_t *hr);
/// Looks for these kinds. `read` is told of each code each time it is read, on threads of Windows', several at once: its kind and its
/// bytes. S_FALSE when the scanner is not to be had.
int32_t VeinScannerStart(uint64_t scanner, const uint32_t *kinds, uint64_t count, void (*read)(uint32_t kind, plain::Reader label, IUnknown *data), IUnknown *data);
void VeinScannerClose(uint64_t scanner);

/// `sys::realPath`: a path without links in it; the same one when there is no such file.
plain::Reader VeinMediaRealPath(const char *path, uint64_t length);
/// `sys::moveOver`.
bool VeinMediaMoveOver(const char *from, uint64_t length, const char *to, uint64_t size);
/// What a drag holds, for a web page: a copy with its files, its text and its HTML, which the caller releases; null when there is
/// no memory for it.
IDataObject *VeinMediaCarried(board::Held *what);
}
#pragma clang diagnostic pop
}
