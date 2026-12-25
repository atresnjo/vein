// Who holds the computer: Windows Hello, by itself and for secrets only the owner may read.
#include "settings.h"
#include <bcrypt.h>
#include <winbio.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Security.Credentials.h>
#include <winrt/Windows.Security.Credentials.UI.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>
#include <userconsentverifierinterop.h>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace vein::sys {

using namespace winrt::Windows::Security::Credentials;
using namespace winrt::Windows::Security::Credentials::UI;
using winrt::Windows::Security::Cryptography::CryptographicBuffer;

// ---- Bytes

std::string digest(std::string_view s) {
    std::string out(32, 0);
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(s.data())), ULONG(s.size()), reinterpret_cast<PUCHAR>(out.data()), ULONG(out.size()));
    return out;
}
std::string hexed(std::string_view s) {
    std::string out;
    for (char c : s) { out += "0123456789abcdef"[uint8_t(c) >> 4]; out += "0123456789abcdef"[c & 15]; }
    return out;
}
std::string randomBytes(size_t n) {
    std::string out(n, 0);
    BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return out;
}

namespace {
constexpr size_t SALT = 32, NONCE = 12, TAG = 16;

/// AES-256 in GCM mode, which notices when something was changed.
bool crypt(std::string_view key, std::string_view nonce, std::string &tag, std::string_view in, std::string &out, bool closes) {
    BCRYPT_KEY_HANDLE k = nullptr;
    auto bytes = [](std::string_view s) { return reinterpret_cast<PUCHAR>(const_cast<char *>(s.data())); };
    if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(BCRYPT_AES_GCM_ALG_HANDLE, &k, nullptr, 0, bytes(key), ULONG(key.size()), 0))) return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO how;
    BCRYPT_INIT_AUTH_MODE_INFO(how);
    how.pbNonce = bytes(nonce); how.cbNonce = ULONG(nonce.size());
    how.pbTag = bytes(tag); how.cbTag = ULONG(tag.size());
    out.assign(in.size(), 0);
    ULONG n = 0;
    const NTSTATUS s = closes ? BCryptEncrypt(k, bytes(in), ULONG(in.size()), &how, nullptr, 0, bytes(out), ULONG(out.size()), &n, 0)
                              : BCryptDecrypt(k, bytes(in), ULONG(in.size()), &how, nullptr, 0, bytes(out), ULONG(out.size()), &n, 0);
    BCryptDestroyKey(k);
    return BCRYPT_SUCCESS(s) && n == in.size();
}

// ---- Windows Hello

/// Windows shows one question at a time.
std::mutex &asking() { static auto &m = *new std::mutex; return m; }

Failure refused(KeyCredentialStatus s) {
    switch (s) {
        case KeyCredentialStatus::UserCanceled: case KeyCredentialStatus::UserPrefersPassword: return {CANCELLED, "the user called it off"};
        case KeyCredentialStatus::NotFound: return {NOTHING, "Windows Hello was set up anew since this was kept"};
        case KeyCredentialStatus::SecurityDeviceLocked: return {DENIED, "Windows Hello is locked after too many tries"};
        default: return {FAILED, "Windows Hello does not answer"};
    }
}
/// What the user's key of this app signs of `salt`: the same each time, and nobody else can make it.
std::optional<std::string> signedByOwner(std::string_view salt, bool makes, Failure &why) try {
    std::lock_guard turn(asking());
    if (!KeyCredentialManager::IsSupportedAsync().get()) { why = {UNSUPPORTED, "Windows Hello is not set up"}; return std::nullopt; }
    const winrt::hstring name(wide(app().id + ".secrets"));
    // Another process of Windows' asks. Without this it might do so behind our window.
    AllowSetForegroundWindow(ASFW_ANY);
    auto key = KeyCredentialManager::OpenAsync(name).get();
    if (key.Status() == KeyCredentialStatus::NotFound && makes) key = KeyCredentialManager::RequestCreateAsync(name, KeyCredentialCreationOption::FailIfExists).get();
    if (key.Status() != KeyCredentialStatus::Success) { why = refused(key.Status()); return std::nullopt; }
    const auto *from = reinterpret_cast<const uint8_t *>(salt.data());
    const auto what = CryptographicBuffer::CreateFromByteArray(winrt::array_view<const uint8_t>(from, from + salt.size()));
    AllowSetForegroundWindow(ASFW_ANY);
    const auto said = key.Credential().RequestSignAsync(what).get();
    if (said.Status() != KeyCredentialStatus::Success) { why = refused(said.Status()); return std::nullopt; }
    const auto bytes = said.Result();
    return std::string(reinterpret_cast<const char *>(bytes.data()), bytes.Length());
} catch (const winrt::hresult_error &e) { why = failure(DWORD(e.code().value)); return std::nullopt; }
}

std::optional<std::string> lockedToOwner(std::string_view open, Failure &why) {
    const std::string salt = randomBytes(SALT), nonce = randomBytes(NONCE);
    const auto mark = signedByOwner(salt, true, why);
    if (!mark) return std::nullopt;
    std::string tag(TAG, 0), closed;
    if (!crypt(digest(*mark), nonce, tag, open, closed, true)) { why = {FAILED, "the secret cannot be encrypted"}; return std::nullopt; }
    return salt + nonce + tag + closed;
}
std::optional<std::string> openedByOwner(std::string_view locked, Failure &why) {
    if (locked.size() < SALT + NONCE + TAG) { why = {NOTHING, "the secret is damaged"}; return std::nullopt; }
    const auto mark = signedByOwner(locked.substr(0, SALT), false, why);
    if (!mark) return std::nullopt;
    std::string tag(locked.substr(SALT + NONCE, TAG)), open;
    if (crypt(digest(*mark), locked.substr(SALT, NONCE), tag, locked.substr(SALT + NONCE + TAG), open, false)) return open;
    why = refused(KeyCredentialStatus::NotFound);
    return std::nullopt;
}

// ---- The services

namespace {
/// What there is to look with, and what the user showed Windows of themselves: bits of WINBIO_TYPE_*.
struct Senses { ULONG there = 0, known = 0; };
Senses senses() {
    Senses s;
    // Editions of Windows without it have no such library.
    static const HMODULE bio = LoadLibraryExW(L"winbio.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!bio) return s;
    static const auto units = reinterpret_cast<decltype(&WinBioEnumBiometricUnits)>(reinterpret_cast<void *>(GetProcAddress(bio, "WinBioEnumBiometricUnits")));
    static const auto letGo = reinterpret_cast<decltype(&WinBioFree)>(reinterpret_cast<void *>(GetProcAddress(bio, "WinBioFree")));
    static const auto enrolled = reinterpret_cast<decltype(&WinBioGetEnrolledFactors)>(reinterpret_cast<void *>(GetProcAddress(bio, "WinBioGetEnrolledFactors")));
    if (units && letGo) for (ULONG type : {WINBIO_TYPE_FINGERPRINT, WINBIO_TYPE_FACIAL_FEATURES}) {
        WINBIO_UNIT_SCHEMA *all = nullptr;
        SIZE_T n = 0;
        if (SUCCEEDED(units(type, &all, &n)) && n) s.there |= type;
        if (all) letGo(all);
    }
    HANDLE token = nullptr;
    if (!enrolled || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return s;
    Handle held(token);
    alignas(TOKEN_USER) BYTE room[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof room;
    if (!GetTokenInformation(token, TokenUser, room, size, &size)) return s;
    const PSID sid = reinterpret_cast<TOKEN_USER *>(room)->User.Sid;
    WINBIO_IDENTITY who{};
    who.Type = WINBIO_ID_TYPE_SID;
    who.Value.AccountSid.Size = GetLengthSid(sid);
    if (who.Value.AccountSid.Size > sizeof who.Value.AccountSid.Data) return s;
    memcpy(who.Value.AccountSid.Data, sid, who.Value.AccountSid.Size);
    WINBIO_BIOMETRIC_TYPE known = 0;
    if (SUCCEEDED(enrolled(&who, &known))) s.known = known & (WINBIO_TYPE_FINGERPRINT | WINBIO_TYPE_FACIAL_FEATURES);
    s.there |= s.known;
    return s;
}
bool helloReady() {
    try { return UserConsentVerifier::CheckAvailabilityAsync().get() == UserConsentVerifierAvailability::Available; }
    catch (const winrt::hresult_error &) { return false; }
}
void biometry(uint32_t request) {
    const Senses s = senses();
    const bool ready = helloReady();
    Bytes b;
    b.u32(s.there & WINBIO_TYPE_FINGERPRINT ? 1 : s.there & WINBIO_TYPE_FACIAL_FEATURES ? 2 : 0);
    b.u32(ready && s.known);
    b.u32(ready); // Hello always has a PIN
    answer(request, DONE, b.b);
}
void confirm(uint32_t request, const std::string &reason, bool passcode, HWND over) try {
    const Failure none{UNSUPPORTED, "Windows Hello is not set up"};
    // The user can choose the PIN each time. Without a face or a finger there would be nothing else.
    if (!passcode && !senses().known) { answer(request, none); return; }
    const winrt::hstring why(wide(reason.empty() ? app().name : reason));
    using Result = UserConsentVerificationResult;
    Result said;
    {
        std::lock_guard turn(asking());
        if (over && IsWindow(over)) {
            winrt::Windows::Foundation::IAsyncOperation<Result> op{nullptr};
            auto by = winrt::get_activation_factory<UserConsentVerifier, IUserConsentVerifierInterop>();
            winrt::check_hresult(by->RequestVerificationForWindowAsync(over, static_cast<HSTRING>(winrt::get_abi(why)), winrt::guid_of<decltype(op)>(), winrt::put_abi(op)));
            said = op.get();
        } else {
            AllowSetForegroundWindow(ASFW_ANY);
            said = UserConsentVerifier::RequestVerificationAsync(why).get();
        }
    }
    switch (said) {
        case Result::Verified: answer(request, DONE); break;
        case Result::Canceled: answer(request, CANCELLED, "the user called it off"); break;
        case Result::RetriesExhausted: answer(request, DENIED, "too many tries"); break;
        case Result::DeviceBusy: answer(request, FAILED, "Windows Hello is busy"); break;
        case Result::DisabledByPolicy: answer(request, UNSUPPORTED, "Windows Hello is turned off by who manages this computer"); break;
        default: answer(request, none);
    }
} catch (const winrt::hresult_error &e) { answer(request, failure(DWORD(e.code().value))); }
}

VEIN_LOAD {
    onCall("biometry", [](uint32_t request, Reader) { aside([=] { biometry(request); }); });
    onCall("biometry.confirm", [](uint32_t request, Reader r) {
        std::string reason(r.str());
        const bool passcode = r.flag();
        aside([=, over = owner()] { confirm(request, reason, passcode, over); });
    });
}
}
