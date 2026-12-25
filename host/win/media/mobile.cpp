// The mobile package on Windows: "not supported" for what only phones have. What has a meaning here is elsewhere: the camera,
// the place, the microphone and speech in use/, and keeping the screen on, the settings and pages in the system's part.
#include "media.h"

namespace vein::media {
namespace {

/// Tells the listener once, after it is there.
SourceFn once(uint32_t code, std::string body) {
    return [code, body = std::move(body)](uint32_t slot, Reader) -> Stop {
        auto on = std::make_shared<bool>(true);
        post([=] { if (*on) emit(slot, code, 0, body); });
        return [on] { *on = false; };
    };
}

/// The photo picker in a view, which says that there is none.
class PhotosPicker final : public Doer {
    bool told = false;
public:
    void args(Reader a) override {
        keep(a.str());
        if (std::exchange(told, true)) return;
        afterCommit([me = Ref(this)] { tell(me, 5904, 0, "not supported"); });
    }
    void act(uint32_t, Reader, uint32_t request) override { unsupported(request); }
};

VEIN_LOAD {
    onNative("photos_picker", [] { return new PhotosPicker; });
    for (const char *name : {"mobile.photo", "mobile.scan", "mobile.pick", "mobile.save_photo", "mobile.recent", "mobile.thumbnail", "mobile.load_photo", "mobile.change_photos",
                             "mobile.push", "mobile.push_close", "allow.photos", "allow.photos_add", "allow.motion"})
        onCall(name, [](uint32_t request, Reader) { unsupported(request); });
    for (const char *name : {"mobile.status_bar", "mobile.home_indicator", "mobile.turn", "mobile.badge", "mobile.push_show", "mobile.push_show_thread"})
        onCall(name, [](uint32_t request, Reader) { reply(request, sys::DONE); });
    onSource("mobile.motion", once(ON_MOTION_FAIL, "not supported"));
    onSource("mobile.photos", once(5902, "not supported"));
    Bytes nothing, none;
    nothing.f32(0);
    nothing.f32(0);
    onSource("mobile.keyboard", once(0, nothing.b));
    none.u32(1);
    none.str("not supported");
    onSource("mobile.pushed", once(0, none.b));
}

}
}
