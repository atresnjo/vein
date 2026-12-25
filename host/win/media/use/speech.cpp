// Speech recognition with Windows' own dictation: mobile's `listen_speech`, `stop_speech` and `allow.speech`.
#include "../media.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Media.SpeechRecognition.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::media {
namespace {
namespace speech = winrt::Windows::Media::SpeechRecognition;
using winrt::Windows::Foundation::AsyncStatus;

constexpr const char *REFUSED = "speech recognition is not allowed";
constexpr HRESULT NOT_ACCEPTED = HRESULT(0x80045509); // the user did not turn on online speech recognition

/// Dictation goes through Microsoft's servers, which the user turns on once for all apps.
uint32_t allowedNow() {
    DWORD v = 0, n = sizeof v;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\InputPersonalization", L"AllowInputPersonalization", RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS && !v) return ALLOW_RESTRICTED;
    n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Speech_OneCore\\Settings\\OnlineSpeechPrivacy", L"HasAccepted", RRF_RT_REG_DWORD, nullptr, &v, &n) != ERROR_SUCCESS) return ALLOW_NOT_ASKED;
    return v ? ALLOW_GRANTED : ALLOW_DENIED;
}

std::string wordsOf(speech::SpeechRecognitionResultStatus s) {
    using S = speech::SpeechRecognitionResultStatus;
    switch (s) {
    // It ends by itself when nobody speaks for a while.
    case S::Success: case S::TimeoutExceeded: case S::UserCanceled: case S::PauseLimitExceeded: return "";
    case S::TopicLanguageNotSupported: return "speech recognition does not know this language";
    case S::GrammarLanguageMismatch: return "speech recognition does not know this language";
    case S::AudioQualityFailure: return "the microphone's sound is too poor to be understood";
    case S::NetworkFailure: return "speech recognition needs the internet";
    case S::MicrophoneUnavailable: return "there is no microphone";
    default: return "speech recognition is not available";
    }
}

/// One session. What Windows tells comes on its threads and is taken to the main one, where the state is.
class Hearing : public std::enable_shared_from_this<Hearing> {
    uint32_t slot;
    bool interim, over = false, stops = false, began = false;
    std::string done, told; // the words that are final, and all of them as they were told last
    speech::SpeechRecognizer from{nullptr};

    void tellAll(const std::string &more, bool last) {
        std::string all = done;
        if (!more.empty()) all += (all.empty() ? "" : " ") + more;
        if (!last && (!interim || all == told)) return;
        told = all;
        Bytes b;
        b.u32(last);
        b.str(all);
        emit(slot, ON_HEARD, 0, b);
    }
    /// Not here: letting go of one waits until it is quiet.
    void close() {
        if (from) sys::aside([r = std::exchange(from, nullptr)] { try { r.Close(); } catch (const winrt::hresult_error &) {} });
    }
    void end(const std::string &why) {
        if (std::exchange(over, true)) return;
        const auto keep = shared_from_this();
        if (current() == keep) current() = nullptr;
        close();
        if (!slot) return;
        if (began && !done.empty()) tellAll({}, true);
        if (slot) emit(slot, ON_HEARD_END, 0, why);
    }
    static std::string words(const winrt::hresult_error &e) {
        if (e.code() == NOT_ACCEPTED) return REFUSED;
        if (e.code() == E_ACCESSDENIED) return "the microphone is not allowed";
        const std::string s = narrow(e.message());
        return s.empty() ? media::said(e.code()) : s;
    }
    template <class F> void main(F f) { post([me = weak_from_this(), f = std::move(f)] { if (const auto h = me.lock(); h && !h->over) f(*h); }); }

    /// On a thread that may wait: making one and starting it takes a moment.
    void open(const std::wstring &lang) {
        std::string why;
        try {
            using winrt::Windows::Globalization::Language;
            const speech::SpeechRecognizer r = lang.empty() ? speech::SpeechRecognizer() : speech::SpeechRecognizer(Language(lang));
            r.Constraints().Append(speech::SpeechRecognitionTopicConstraint(speech::SpeechRecognitionScenario::Dictation, L"dictation"));
            const auto status = r.CompileConstraintsAsync().get().Status();
            if (status == speech::SpeechRecognitionResultStatus::Success) {
                const auto session = r.ContinuousRecognitionSession();
                r.HypothesisGenerated([me = weak_from_this()](auto &&, const speech::SpeechRecognitionHypothesisGeneratedEventArgs &e) {
                    if (const auto h = me.lock()) h->main([s = narrow(e.Hypothesis().Text())](Hearing &h) { h.tellAll(s, false); });
                });
                session.ResultGenerated([me = weak_from_this()](auto &&, const speech::SpeechContinuousRecognitionResultGeneratedEventArgs &e) {
                    const auto h = me.lock();
                    if (!h || e.Result().Confidence() == speech::SpeechRecognitionConfidence::Rejected) return;
                    h->main([s = narrow(e.Result().Text())](Hearing &h) {
                        if (s.empty()) return;
                        h.done += (h.done.empty() ? "" : " ") + s;
                        h.tellAll({}, false);
                    });
                });
                session.Completed([me = weak_from_this()](auto &&, const speech::SpeechContinuousRecognitionCompletedEventArgs &e) {
                    if (const auto h = me.lock()) h->main([s = e.Status()](Hearing &h) { h.end(wordsOf(s)); });
                });
                session.StartAsync().get();
                post([me = shared_from_this(), r] {
                    me->from = r;
                    if (me->over) { me->close(); return; }
                    me->began = true;
                    emit(me->slot, ON_HEARD_START);
                    if (me->stops && !me->over) me->halt();
                });
                return;
            }
            why = wordsOf(status);
            r.Close();
        } catch (const winrt::hresult_error &e) { why = words(e); }
        main([why](Hearing &h) { h.end(why); });
    }
public:
    static std::shared_ptr<Hearing> &current() { static auto &one = *new std::shared_ptr<Hearing>; return one; }

    Hearing(uint32_t slot, bool interim) : slot(slot), interim(interim) {}
    void start(const std::wstring &lang) {
        if (const uint32_t a = allowedNow(); a == ALLOW_DENIED || a == ALLOW_RESTRICTED) { end(REFUSED); return; }
        if (const uint32_t a = privacy(L"microphone"); a == ALLOW_DENIED || a == ALLOW_RESTRICTED) { end("the microphone is not allowed"); return; }
        sys::aside([me = shared_from_this(), lang] { me->open(lang); });
    }
    /// Stops listening; what was said until now is still understood, and then `Completed` comes.
    void halt() {
        stops = true;
        if (!from) return;
        try {
            from.ContinuousRecognitionSession().StopAsync().Completed([me = weak_from_this()](auto &&operation, AsyncStatus status) {
                if (status != AsyncStatus::Error) return;
                const std::string why = media::said(operation.ErrorCode());
                if (const auto h = me.lock()) h->main([why](Hearing &h) { h.end(why); });
            });
        } catch (const winrt::hresult_error &e) { end(words(e)); }
    }
    /// Another one begins.
    void replace() { end({}); }
    /// Nobody listens any more.
    void drop() { slot = 0; end({}); }
};

VEIN_LOAD {
    onCall("allow.speech", [](uint32_t request, Reader a) { askPrivacy(request, a.flag(), L"privacy-speech", allowedNow); });
    onCall("mobile.speech.stop", [](uint32_t request, Reader) {
        if (const auto h = Hearing::current()) h->halt();
        reply(request, sys::DONE);
    });
    onSource("mobile.speech", [](uint32_t slot, Reader a) -> Stop {
        const std::wstring lang = wide(a.str());
        // The microphone is one, so a new session ends the one before.
        if (const auto before = Hearing::current()) before->replace();
        const auto h = std::make_shared<Hearing>(slot, a.flag());
        Hearing::current() = h;
        post([h, lang] { if (Hearing::current() == h) h->start(lang); });
        return [h] { h->drop(); };
    });
}

}
}
