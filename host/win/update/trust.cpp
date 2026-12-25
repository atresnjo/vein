// The signature in a program: whether Windows trusts it, and whose it is.
#include "update.h"
#include <softpub.h>
#include <wintrust.h>
#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")

namespace vein::update {

static std::wstring nameIn(PCCERT_CONTEXT cert, const char *which) {
    std::wstring s(CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, 0, const_cast<char *>(which), nullptr, 0), 0);
    CertGetNameStringW(cert, CERT_NAME_ATTR_TYPE, 0, const_cast<char *>(which), s.data(), DWORD(s.size()));
    while (!s.empty() && !s.back()) s.pop_back();
    return s;
}
/// `revoked`: asks whether a certificate was taken back, all the way up.
static LONG verify(const std::wstring &path, bool revoked, Signer &who, DWORD &why) {
    WINTRUST_FILE_INFO file{sizeof file};
    const std::wstring at = sys::longPath(path);
    file.pcwszFilePath = at.c_str();
    WINTRUST_DATA d{sizeof d};
    d.dwUIChoice = WTD_UI_NONE;
    d.fdwRevocationChecks = revoked ? WTD_REVOKE_WHOLECHAIN : WTD_REVOKE_NONE;
    d.dwUnionChoice = WTD_CHOICE_FILE;
    d.pFile = &file;
    d.dwStateAction = WTD_STATEACTION_VERIFY;
    d.dwProvFlags = WTD_DISABLE_MD2_MD4 | (revoked ? WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT : WTD_REVOCATION_CHECK_NONE);
    GUID how = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const HWND nobody = static_cast<HWND>(INVALID_HANDLE_VALUE);
    const LONG e = WinVerifyTrust(nobody, &how, &d);
    why = GetLastError();
    if (!e) {
        auto *data = WTHelperProvDataFromStateData(d.hWVTStateData);
        auto *signer = data ? WTHelperGetProvSignerFromChain(data, 0, FALSE, 0) : nullptr;
        auto *cert = signer ? WTHelperGetProvCertFromChain(signer, 0) : nullptr;
        if (cert && cert->pCert) who = {TRUSTED, nameIn(cert->pCert, szOID_COMMON_NAME), nameIn(cert->pCert, szOID_ORGANIZATION_NAME), nameIn(cert->pCert, szOID_COUNTRY_NAME)};
    }
    d.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nobody, &how, &d);
    return e;
}
Signer signerOf(const std::wstring &program) {
    Signer who;
    DWORD why = 0;
    LONG e = verify(program, true, who, why);
    // Nobody could be asked about it. What is known to be taken back is refused with another number.
    if (e == CERT_E_REVOCATION_FAILURE || e == CRYPT_E_REVOCATION_OFFLINE || e == CRYPT_E_NO_REVOCATION_CHECK) e = verify(program, false, who, why);
    if (e == TRUST_E_NOSIGNATURE || e == TRUST_E_SUBJECT_FORM_UNKNOWN || e == TRUST_E_PROVIDER_UNKNOWN) {
        // It also says so when it could not look.
        who.trust = e != TRUST_E_NOSIGNATURE || why == DWORD(TRUST_E_NOSIGNATURE) || why == DWORD(TRUST_E_SUBJECT_FORM_UNKNOWN) || why == DWORD(TRUST_E_PROVIDER_UNKNOWN) ? UNSIGNED : REFUSED;
    } else if (who.trust != TRUSTED) {
        who.trust = REFUSED;
        log("the signature of %s does not hold: %s", narrow(sys::nameOf(program)).c_str(), sys::failure(DWORD(e)).words.c_str());
    }
    return who;
}
bool byOurMaker(const std::wstring &path) {
    const Signer theirs = signerOf(path), ours = signerOf(sys::program());
    if (theirs.trust == REFUSED || ours.trust == REFUSED) return false;
    return ours.trust == UNSIGNED || (theirs == ours && !ours.name.empty());
}
}
