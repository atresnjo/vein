// Short sounds and Windows' voice: `sound.*` and `speech.*` of system/sound.blood. Sounds are read whole with Media Foundation
// and played with XAudio2; the voice is SAPI's.
#include "media.h"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <sapi.h>
#include <sperror.h>
#include <xaudio2.h>
#include <cmath>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "sapi.lib")
#pragma comment(lib, "xaudio2.lib")

namespace vein::media {
namespace {

// ---- Sounds

/// A sound read whole, in the form XAudio2 plays.
struct Clip {
    std::string format; // a WAVEFORMATEX with what follows it
    std::string samples;
    const WAVEFORMATEX *wave() const { return reinterpret_cast<const WAVEFORMATEX *>(format.data()); }
};

/// Reads a file whole. For a thread that may wait.
std::shared_ptr<Clip> readSound(const std::wstring &path, HRESULT &hr) {
    const DWORD FIRST = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    Com<IMFSourceReader> r;
    Com<IMFMediaType> want, got;
    if (FAILED(hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &r))) return nullptr;
    r->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(hr = r->SetStreamSelection(FIRST, TRUE)) || FAILED(hr = MFCreateMediaType(&want))) return nullptr;
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    WAVEFORMATEX *f = nullptr;
    UINT32 size = 0;
    if (FAILED(hr = r->SetCurrentMediaType(FIRST, nullptr, want.Get())) || FAILED(hr = r->GetCurrentMediaType(FIRST, &got))
        || FAILED(hr = MFCreateWaveFormatExFromMFMediaType(got.Get(), &f, &size))) return nullptr;
    auto clip = std::make_shared<Clip>();
    clip->format.assign(reinterpret_cast<const char *>(f), size);
    CoTaskMemFree(f);
    for (DWORD flags = 0; !(flags & MF_SOURCE_READERF_ENDOFSTREAM);) {
        Com<IMFSample> s;
        Com<IMFMediaBuffer> b;
        BYTE *at;
        DWORD n;
        if (FAILED(hr = r->ReadSample(FIRST, 0, nullptr, &flags, nullptr, &s))) return nullptr;
        if (flags & MF_SOURCE_READERF_ERROR) { hr = E_FAIL; return nullptr; }
        if (!s || FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&at, nullptr, &n))) continue;
        clip->samples.append(reinterpret_cast<const char *>(at), n);
        b->Unlock();
        if (clip->samples.size() > XAUDIO2_MAX_BUFFER_BYTES) { hr = MF_E_BUFFERTOOSMALL; return nullptr; }
    }
    if (clip->samples.empty()) { hr = MF_E_INVALID_FORMAT; return nullptr; }
    return clip;
}

/// One play of a clip. It hears that it is over on XAudio2's thread.
struct Play final : IXAudio2VoiceCallback {
    IXAudio2SourceVoice *voice = nullptr;
    std::shared_ptr<Clip> clip; // the voice reads it while it plays
    uint64_t number = 0;
    /// Lets go of it: its voice waits for what it is calling, and calls no more.
    ~Play() { if (voice) voice->DestroyVoice(); }
    void STDMETHODCALLTYPE OnStreamEnd() noexcept override;
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) noexcept override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() noexcept override {}
    void STDMETHODCALLTYPE OnBufferStart(void *) noexcept override {}
    void STDMETHODCALLTYPE OnBufferEnd(void *) noexcept override {}
    void STDMETHODCALLTYPE OnLoopEnd(void *) noexcept override {}
    void STDMETHODCALLTYPE OnVoiceError(void *, HRESULT) noexcept override {}
};

class Sounds final : IXAudio2EngineCallback {
    /// Who waits for a file that is being read: to play it, or to hear that it is ready.
    struct Waits { bool play; float volume, rate; uint32_t request; };
    std::map<std::string, std::shared_ptr<Clip>> read;
    std::map<std::string, std::vector<Waits>> waiting;
    std::map<std::string, std::deque<std::unique_ptr<Play>>> playing;
    Com<IXAudio2> engine;
    IXAudio2MasteringVoice *master = nullptr;
    uint64_t number = 0;
    bool lost = false; // what it plays on went; made again at the next play

    void STDMETHODCALLTYPE OnProcessingPassStart() noexcept override {}
    void STDMETHODCALLTYPE OnProcessingPassEnd() noexcept override {}
    void STDMETHODCALLTYPE OnCriticalError(HRESULT) noexcept override { post([this] { lost = true; }); }

    HRESULT output() {
        if (lost) close();
        if (engine) return S_OK;
        HRESULT hr = XAudio2Create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(hr)) return hr;
        engine->RegisterForCallbacks(this);
        hr = engine->CreateMasteringVoice(&master, XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects);
        if (FAILED(hr)) close();
        return hr;
    }
    void start(const std::string &file, const std::shared_ptr<Clip> &clip, float volume, float rate) {
        HRESULT hr = output();
        if (FAILED(hr)) { log("cannot play %s: %s", file.c_str(), said(hr).c_str()); return; }
        auto &all = playing[file];
        if (all.size() == 32) all.pop_front();
        auto p = std::make_unique<Play>();
        p->clip = clip;
        p->number = ++number;
        XAUDIO2_BUFFER b{};
        b.Flags = XAUDIO2_END_OF_STREAM;
        b.AudioBytes = UINT32(clip->samples.size());
        b.pAudioData = reinterpret_cast<const BYTE *>(clip->samples.data());
        engine->StartEngine();
        if (SUCCEEDED(hr = engine->CreateSourceVoice(&p->voice, clip->wave(), 0, 2.0f, p.get()))) {
            p->voice->SetVolume(std::clamp(volume, 0.0f, 1.0f));
            p->voice->SetFrequencyRatio(std::clamp(rate, 0.5f, 2.0f));
            if (SUCCEEDED(hr = p->voice->SubmitSourceBuffer(&b))) hr = p->voice->Start(0);
        }
        if (SUCCEEDED(hr)) { all.push_back(std::move(p)); return; }
        log("cannot play %s: %s", file.c_str(), said(hr).c_str());
        lost = true;
    }
    void rest() { if (engine && playing.empty()) engine->StopEngine(); }
    void got(const std::string &file, const std::shared_ptr<Clip> &clip, int32_t status, const std::string &why) {
        auto it = waiting.find(file);
        if (it == waiting.end()) return;
        const auto all = std::move(it->second);
        waiting.erase(it);
        if (clip) read[file] = clip;
        for (const Waits &w : all) {
            if (!w.play) reply(w.request, clip ? int32_t(sys::DONE) : status, why);
            else if (clip) start(file, clip, w.volume, w.rate);
            else log("cannot play %s: %s", file.c_str(), why.c_str());
        }
    }
    void want(const std::string &file, Waits w) {
        if (auto it = read.find(file); it != read.end()) {
            if (w.play) start(file, std::shared_ptr(it->second), w.volume, w.rate); else reply(w.request, sys::DONE);
            return;
        }
        auto &all = waiting[file];
        all.push_back(w);
        if (all.size() > 1) return;
        const std::wstring path = pathOf(file);
        sys::aside([this, file, path] {
            std::shared_ptr<Clip> clip;
            int32_t status = sys::FAILED;
            std::string why;
            if (path.empty()) { status = sys::DENIED; why = "outside the app's folders"; }
            else if (GetFileAttributesW(sys::longPath(path).c_str()) == INVALID_FILE_ATTRIBUTES) { const auto f = sys::failureNow(); status = f.outcome; why = f.words; }
            else if (!ready()) { status = sys::UNSUPPORTED; why = NO_MEDIA; }
            else { HRESULT hr = S_OK; clip = readSound(path, hr); if (!clip) why = said(hr); }
            post([=, this] { got(file, clip, status, why); });
        });
    }
public:
    void play(const std::string &file, float volume, float rate) { want(file, {true, volume, rate, 0}); }
    void load(const std::string &file, uint32_t request) { want(file, {false, 0, 0, request}); }
    void over(uint64_t which) {
        for (auto i = playing.begin(); i != playing.end(); ++i) {
            auto &all = i->second;
            const auto at = std::find_if(all.begin(), all.end(), [&](auto &p) { return p->number == which; });
            if (at == all.end()) continue;
            all.erase(at);
            if (all.empty()) playing.erase(i);
            break;
        }
        rest();
    }
    void stop(const std::string &file) {
        for (auto &[name, all] : waiting) if (file.empty() || name == file) std::erase_if(all, [](const Waits &w) { return w.play; });
        // One nobody waits for any more is read again when it is asked for.
        std::erase_if(waiting, [](auto &one) { return one.second.empty(); });
        if (file.empty()) { playing.clear(); read.clear(); } else { playing.erase(file); read.erase(file); }
        rest();
    }
    void close() {
        playing.clear();
        if (master) master->DestroyVoice();
        master = nullptr;
        if (engine) engine->UnregisterForCallbacks(this);
        engine = nullptr;
        lost = false;
    }
};
Sounds &sounds() { static auto &one = *new Sounds; return one; }

void STDMETHODCALLTYPE Play::OnStreamEnd() noexcept { post([which = number] { sounds().over(which); }); }

// ---- The voice

struct Voice {
    Com<ISpObjectToken> token;
    std::wstring id, name, language;
    bool better;
};
std::wstring attribute(ISpObjectToken *t, const wchar_t *name) {
    Com<ISpDataKey> a;
    wchar_t *v = nullptr;
    if (FAILED(t->OpenKey(SPTOKENKEY_ATTRIBUTES, &a)) || FAILED(a->GetStringValue(name, &v))) return {};
    return sys::CoString(v).get();
}
/// The newer voices of Windows, which SAPI can speak with too, then its own.
std::vector<Voice> voices() {
    std::vector<Voice> all;
    for (const bool newer : {true, false}) {
        const wchar_t *place = newer ? L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices" : SPCAT_VOICES;
        Com<ISpObjectTokenCategory> c;
        Com<IEnumSpObjectTokens> e;
        if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&c))) || FAILED(c->SetId(place, FALSE)) || FAILED(c->EnumTokens(nullptr, nullptr, &e))) continue;
        for (Com<ISpObjectToken> t; e->Next(1, t.ReleaseAndGetAddressOf(), nullptr) == S_OK;) {
            wchar_t *id = nullptr;
            if (FAILED(t->GetId(&id))) continue;
            Voice v{t, sys::CoString(id).get(), attribute(t.Get(), L"Name"), {}, newer};
            id = nullptr; // it was let go of above
            if (v.name.empty()) t->GetStringValue(nullptr, &id), v.name = id ? sys::CoString(id).get() : L"";
            // Its languages as numbers in hexadecimal, the voice's own first.
            wchar_t tag[LOCALE_NAME_MAX_LENGTH];
            if (const LCID lcid = wcstoul(attribute(t.Get(), L"Language").c_str(), nullptr, 16); lcid && LCIDToLocaleName(lcid, tag, LOCALE_NAME_MAX_LENGTH, 0)) v.language = tag;
            if (std::none_of(all.begin(), all.end(), [&](const Voice &o) { return o.name == v.name && o.language == v.language; })) all.push_back(std::move(v));
        }
    }
    return all;
}
/// By its id, or the first that speaks the language. None is the user's own.
Com<ISpObjectToken> voiceNamed(const std::wstring &name) {
    Com<ISpObjectToken> t;
    if (name.empty()) return t;
    if (name.find(L'\\') != name.npos) {
        if (FAILED(CoCreateInstance(CLSID_SpObjectToken, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&t))) || FAILED(t->SetId(nullptr, name.c_str(), FALSE))) t = nullptr;
        return t;
    }
    for (const Voice &v : voices()) {
        if (_wcsnicmp(v.language.c_str(), name.c_str(), name.size())) continue;
        if (v.language.size() == name.size() || v.language[name.size()] == L'-') return v.token;
    }
    return t;
}

/// Texts are read one after the other, each with its own voice, speed and pitch.
class Speaker {
    struct Text { std::wstring words, voice; float rate, pitch, volume; uint32_t request; };
    Com<ISpVoice> voice;
    std::deque<Text> waiting; // the first is being read
    bool speaking = false, held = false;
    ULONG stream = 0;

    static void __stdcall told(WPARAM, LPARAM);
    HRESULT make() {
        if (voice) return S_OK;
        HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice));
        if (FAILED(hr)) return hr;
        voice->SetInterest(SPFEI(SPEI_END_INPUT_STREAM), SPFEI(SPEI_END_INPUT_STREAM));
        voice->SetNotifyCallbackFunction(told, 0, 0); // on this thread
        return S_OK;
    }
    static std::wstring escaped(const std::wstring &t) {
        std::wstring s;
        for (wchar_t c : t) {
            if (c == L'<') s += L"&lt;";
            else if (c == L'>') s += L"&gt;";
            else if (c == L'&') s += L"&amp;";
            else if (c >= L' ' || c == L'\n' || c == L'\t' || c == L'\r') s += c;
        }
        return s;
    }
    void next() {
        for (speaking = false; !waiting.empty() && !speaking;) {
            const Text &t = waiting.front();
            voice->SetVoice(voiceNamed(t.voice).Get());
            // 1 is the usual speed, and SAPI's ten steps either way go to three times and a third of it.
            voice->SetRate(std::lround(10 * std::log(std::clamp(t.rate, 0.5f, 2.0f)) / std::log(3.0f)));
            voice->SetVolume(USHORT(std::lround(std::clamp(t.volume, 0.0f, 1.0f) * 100)));
            // Ten steps are about an octave.
            const long pitch = std::lround(10 * std::log2(std::clamp(t.pitch, 0.5f, 2.0f)));
            const std::wstring xml = L"<pitch absmiddle=\"" + std::to_wstring(pitch) + L"\">" + escaped(t.words) + L"</pitch>";
            const HRESULT hr = voice->Speak(xml.c_str(), SPF_ASYNC | SPF_IS_XML, &stream);
            if (SUCCEEDED(hr)) { speaking = true; return; }
            const uint32_t request = t.request;
            waiting.pop_front();
            reply(request, sys::FAILED, hr == SPERR_NOT_FOUND ? "there is nothing to play sound on" : said(hr));
        }
    }
    void heard() {
        SPEVENT e;
        ULONG n;
        while (voice && voice->GetEvents(1, &e, &n) == S_OK && n == 1) {
            const bool ended = e.eEventId == SPEI_END_INPUT_STREAM && speaking && e.ulStreamNum == stream && !waiting.empty();
            if (e.elParamType == SPET_LPARAM_IS_OBJECT || e.elParamType == SPET_LPARAM_IS_TOKEN) { if (e.lParam) reinterpret_cast<IUnknown *>(e.lParam)->Release(); }
            else if (e.elParamType == SPET_LPARAM_IS_POINTER || e.elParamType == SPET_LPARAM_IS_STRING) CoTaskMemFree(reinterpret_cast<void *>(e.lParam));
            if (!ended) continue;
            const uint32_t request = waiting.front().request;
            waiting.pop_front();
            next();
            reply(request, sys::DONE);
        }
    }
public:
    void say(uint32_t request, Reader a) {
        Text t;
        t.words = wide(a.str());
        t.voice = wide(a.str());
        t.rate = a.f32();
        t.pitch = a.f32();
        t.volume = a.f32();
        t.request = request;
        if (const HRESULT hr = make(); FAILED(hr)) { reply(request, sys::UNSUPPORTED, said(hr)); return; }
        waiting.push_back(std::move(t));
        if (!speaking) next();
    }
    void hush() {
        if (!voice) return;
        const auto all = std::exchange(waiting, {});
        speaking = false;
        if (std::exchange(held, false)) voice->Resume();
        voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        for (const Text &t : all) reply(t.request, sys::CANCELLED);
    }
    void hold(bool on) {
        if (!voice || on == held || (on && !speaking)) return;
        held = on;
        if (on) voice->Pause(); else voice->Resume();
    }
    void close() { voice = nullptr; }
};
Speaker &speaker() { static auto &one = *new Speaker; return one; }
void __stdcall Speaker::told(WPARAM, LPARAM) { speaker().heard(); }

VEIN_LOAD {
    onCall("sound.play", [](uint32_t request, Reader a) {
        const std::string file(a.str());
        const float volume = a.f32(), rate = a.f32();
        sounds().play(file, volume, rate);
        reply(request, sys::DONE);
    });
    onCall("sound.load", [](uint32_t request, Reader a) { sounds().load(std::string(a.str()), request); });
    onCall("sound.stop", [](uint32_t request, Reader a) { sounds().stop(std::string(a.str())); reply(request, sys::DONE); });
    onCall("speech.say", [](uint32_t request, Reader a) { speaker().say(request, a); });
    onCall("speech.hush", [](uint32_t request, Reader) { speaker().hush(); reply(request, sys::DONE); });
    onCall("speech.hold", [](uint32_t request, Reader a) { speaker().hold(a.flag()); reply(request, sys::DONE); });
    onCall("speech.voices", [](uint32_t request, Reader) {
        sys::apart([request] { // the first time takes a moment
            Bytes b;
            for (const Voice &v : voices()) {
                b.u32(v.better);
                b.str(narrow(v.id));
                b.str(narrow(v.name));
                b.str(narrow(v.language));
            }
            sys::answer(request, sys::DONE, std::move(b.b));
        });
    });
    atEnd([] { sounds().close(); speaker().close(); });
}

}
}
