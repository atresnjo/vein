// What the media files in Blood use of system/, which is C++ still, and what C++ and Blood media views do for each other until
// all of them are Blood.
#pragma once
#include "../blood.h"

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
/// `ID2D1DeviceContext::DrawBitmap` without a perspective, which Blood's own always has.
void VeinMediaDraw(ID2D1DeviceContext *dc, ID2D1Bitmap *bitmap, const D2D1_RECT_F *to, uint32_t interpolation, const D2D1_RECT_F *from);
/// `menu::isOpen` and `access::nameOf`.
bool VeinMenuIsOpen();
plain::Reader VeinNameOf(Node *n);

/// Where the user is, in degrees, and within how many meters: `f` hears it on the main thread, never from within this call, each time
/// it changes. 0 when it cannot be watched now. It asks nobody whether it may. In use/map_here.cpp, so only for the map.
uint64_t VeinMapHere(void (*f)(double lat, double lon, double unsure, IUnknown *data), IUnknown *data);
/// Nothing comes any more, and `data` is let go of.
void VeinMapHereEnd(uint64_t watch);
}
#pragma clang diagnostic pop
}
