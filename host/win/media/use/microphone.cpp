// Recording the microphone into an M4A file with Media Foundation: `recorder` of native/media.blood, and `allow.microphone`.
#include "../media.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <cmath>
#include <thread>

#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace vein::media {
namespace {

/// One recording, on a thread of its own.
struct Take {
    Ref view;
    std::wstring path;
    uint32_t quality = 1, every = 0;
    std::atomic<bool> stop{false};
    sys::Handle ended{CreateEventW(nullptr, TRUE, FALSE, nullptr)}; // the file is whole

    void fail(const char *what, HRESULT hr) { tell(view, ON_MEDIA_FAIL, 0, std::string(what) + ": " + said(hr)); }

    /// 16-bit samples: one channel at 44.1 kHz, or as the microphone has them when they cannot be made so here.
    static HRESULT samples(IMFSourceReader *reader, DWORD stream, Com<IMFMediaType> &got) {
        HRESULT hr = E_FAIL;
        for (const bool plain : {true, false}) {
            Com<IMFMediaType> pcm;
            if (FAILED(hr = MFCreateMediaType(&pcm))) return hr;
            pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (plain) {
                pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
                pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
                pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
                pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 88200);
            }
            if (SUCCEEDED(hr = reader->SetCurrentMediaType(stream, nullptr, pcm.Get()))) return reader->GetCurrentMediaType(stream, &got);
        }
        return hr;
    }
    HRESULT open(IMFMediaType *from, Com<IMFSinkWriter> &writer, DWORD &out) {
        Com<IMFAttributes> how;
        Com<IMFMediaType> aac;
        HRESULT hr;
        if (FAILED(hr = MFCreateAttributes(&how, 1)) || FAILED(hr = MFCreateMediaType(&aac))) return hr;
        how->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
        aac->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        aac->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aac->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
        aac->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
        aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, quality == 0 ? 12000 : quality == 2 ? 24000 : 16000);
        if (FAILED(hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, how.Get(), &writer)) || FAILED(hr = writer->AddStream(aac.Get(), &out))
            || FAILED(hr = writer->SetInputMediaType(out, from, nullptr))) return hr;
        return writer->BeginWriting();
    }
    void record(IMFMediaSource *source) {
        const DWORD stream = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        Com<IMFSourceReader> reader;
        Com<IMFSinkWriter> writer;
        Com<IMFMediaType> got;
        DWORD out = 0;
        HRESULT hr;
        if (FAILED(hr = MFCreateSourceReaderFromMediaSource(source, nullptr, &reader)) || FAILED(hr = samples(reader.Get(), stream, got))) { fail("the microphone cannot be read", hr); return; }
        if (FAILED(hr = open(got.Get(), writer, out))) { fail("the recording did not start", hr); return; }
        LONGLONG first = -1, at = 0, told = 0;
        double sum = 0;
        uint64_t count = 0;
        while (!stop) {
            DWORD flags = 0;
            LONGLONG time = 0, length = 0;
            Com<IMFSample> s;
            if (FAILED(hr = reader->ReadSample(stream, 0, nullptr, &flags, &time, &s))) { fail("the microphone stopped", hr); break; }
            if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) { tell(view, ON_MEDIA_FAIL, 0, "the microphone went away"); break; }
            if (!s) continue;
            if (first < 0) first = time;
            s->SetSampleTime(time - first);
            s->GetSampleDuration(&length);
            at = time - first + length;
            Com<IMFMediaBuffer> b;
            BYTE *bytes;
            DWORD n;
            if (every && SUCCEEDED(s->ConvertToContiguousBuffer(&b)) && SUCCEEDED(b->Lock(&bytes, nullptr, &n))) {
                for (DWORD i = 0; i + 1 < n; i += 2) {
                    int16_t one;
                    memcpy(&one, bytes + i, 2);
                    sum += double(one) * one;
                }
                count += n / 2;
                b->Unlock();
            }
            // The level is the mean power since the last one, as an amplitude.
            if (every && count && at - told >= LONGLONG(every) * 10000) {
                Bytes secs;
                secs.f32(float(at / 1e7));
                tell(view, ON_RECORD_LEVEL, float(std::min(1.0, std::sqrt(sum / double(count)) / 32768)), secs.b);
                told = at;
                sum = 0;
                count = 0;
            }
            if (FAILED(hr = writer->WriteSample(out, s.Get()))) { fail("the recording could not be written", hr); break; }
        }
        // Without a single sample there is nothing that could be finished.
        if (first < 0) { writer = nullptr; DeleteFileW(path.c_str()); return; }
        if (SUCCEEDED(hr = writer->Finalize())) tell(view, ON_RECORD_DONE, float(at / 1e7), narrow(path));
        else fail("the recording could not be finished", hr);
    }
    void run() {
        const sys::Apartment com(COINIT_MULTITHREADED);
        Com<IMFAttributes> which;
        Com<IMFMediaSource> source;
        HRESULT hr;
        if (stop) return;
        if (SUCCEEDED(hr = MFCreateAttributes(&which, 2))) {
            which->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_AUDCAP_GUID);
            which->SetUINT32(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_AUDCAP_ROLE, eConsole);
            hr = MFCreateDeviceSource(which.Get(), &source);
        }
        if (FAILED(hr)) { fail("there is no microphone", hr); return; }
        record(source.Get());
        source->Shutdown();
    }
};
auto &takes() { static auto &all = *new std::vector<std::weak_ptr<Take>>; return all; }

class Recorder final : public Node {
    std::wstring path;
    uint32_t quality = 1, every = 0;
    bool on = false;
    std::shared_ptr<Take> take;
    std::thread thread;

    void fail(const char *why) { afterCommit([me = Ref(this), why] { tell(me, ON_MEDIA_FAIL, 0, why); }); }
    void start() {
        if (const uint32_t a = privacy(L"microphone"); a == ALLOW_DENIED || a == ALLOW_RESTRICTED) { fail("the microphone is not allowed"); return; }
        if (path.empty() || !sys::makeFolder(sys::folderOf(path))) { fail("the recording needs a file"); return; }
        if (!ready()) { fail(NO_MEDIA); return; }
        take = std::make_shared<Take>();
        take->view = Ref(this);
        take->path = path;
        take->quality = quality;
        take->every = every;
        std::erase_if(takes(), [](auto &t) { return t.expired(); });
        takes().push_back(take);
        // The one before may be finishing the same file.
        thread = std::thread([t = take, before = std::move(thread)]() mutable {
            if (before.joinable()) before.join();
            t->run();
            SetEvent(t->ended.get());
        });
    }
    /// The thread tells of the file once it is whole.
    void stop() { if (take) take->stop = true; take = nullptr; }
public:
    ~Recorder() override { stop(); if (thread.joinable()) thread.detach(); }
    void args(Reader a) override {
        path = pathOf(a.str());
        const bool now = a.flag();
        quality = a.u32();
        every = a.u32();
        if (now == on) return;
        on = now;
        if (on) start(); else stop();
    }
    void gone() override { stop(); }
};

VEIN_LOAD {
    onNative("recorder", [] { return new Recorder; }, [](Reader, float) { return Size{}; });
    // Windows asks nobody for a program that comes from no store: its settings say yes or no for all of them.
    onCall("allow.microphone", [](uint32_t request, Reader) { allowed(request, privacy(L"microphone")); });
    // What is still recorded becomes a whole file before the app is gone.
    atEnd([] {
        for (auto &t : takes()) if (auto one = t.lock()) one->stop = true;
        for (auto &t : takes()) if (auto one = t.lock()) WaitForSingleObject(one->ended.get(), 3000);
    });
}

}
}
