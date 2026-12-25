// The updater's work, as desktop/update.blood asks for it: fetching the feed, downloading, and replacing the app. Blood checks
// the signature of the feed; the feed names the archive by its SHA-256; and what is in the archive has to be this app, in the
// version the feed says, by the maker of the one that runs. Only then anything is put in its place.
#include "update.h"
#include "swap.h"
#include "../desktop/desktop.h"
#include "../system/http.h"
#include "../system/settings.h"
#include <atomic>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace vein::update {

enum { ON_UPDATE = 3309 };
enum { GONE_WRONG = 1, STOPPED = 2 };
static const wchar_t *const UPDATES = L"\\updates";

// ---- Words, in the order of `speaks`

using Say = const char *const[11];
static Say SILENT = {"The server is not answering.", "サーバが応答しません。", "服务器没有响应。", "伺服器沒有回應。", "서버가 응답하지 않습니다.", "Der Server antwortet nicht.", "Le serveur ne répond pas.", "El servidor no responde.", "O servidor não está respondendo.", "Сервер не отвечает.", "Il server non risponde."};
static Say ANSWERED = {"The server answered with %ld.", "サーバが %ld を返しました。", "服务器返回了 %ld。", "伺服器回傳了 %ld。", "서버가 %ld(으)로 응답했습니다.", "Der Server hat mit %ld geantwortet.", "Le serveur a répondu %ld.", "El servidor respondió con %ld.", "O servidor respondeu com %ld.", "Сервер ответил кодом %ld.", "Il server ha risposto con %ld."};
static Say OTHER_FILE = {"The download is not what the update feed describes.", "ダウンロードした内容がアップデートフィードの記述と一致しません。", "下载的内容与更新源的描述不符。", "下載的內容與更新來源的描述不符。", "다운로드한 내용이 업데이트 피드의 설명과 다릅니다.", "Der Download entspricht nicht der Beschreibung im Update-Feed.", "Le téléchargement ne correspond pas à la description du flux de mise à jour.", "La descarga no coincide con lo que describe el canal de actualizaciones.", "O download não corresponde ao que o feed de atualização descreve.", "Загруженный файл не соответствует описанию в ленте обновлений.", "Il download non corrisponde a quanto descritto dal feed degli aggiornamenti."};
static Say PACKED = {"The update cannot be unpacked.", "アップデートを展開できません。", "无法解压更新。", "無法解壓縮更新。", "업데이트의 압축을 풀 수 없습니다.", "Das Update kann nicht entpackt werden.", "Impossible de décompresser la mise à jour.", "No se puede descomprimir la actualización.", "Não é possível descompactar a atualização.", "Не удается распаковать обновление.", "Impossibile decomprimere l’aggiornamento."};
static Say NOT_ONE = {"The update does not hold one app.", "アップデートに含まれるアプリが1つではありません。", "更新中包含的不是一个应用。", "更新中包含的不是一個 App。", "업데이트에 앱이 하나만 들어 있지 않습니다.", "Das Update enthält nicht genau eine App.", "La mise à jour ne contient pas une seule app.", "La actualización no contiene una sola app.", "A atualização não contém um único app.", "Обновление содержит не одно приложение.", "L’aggiornamento non contiene una sola app."};
static Say OTHER_APP = {"The update is another app.", "アップデートは別のアプリのものです。", "此更新属于另一个应用。", "此更新屬於另一個 App。", "업데이트가 다른 앱의 것입니다.", "Das Update gehört zu einer anderen App.", "La mise à jour concerne une autre app.", "La actualización es de otra app.", "A atualização é de outro app.", "Обновление предназначено для другого приложения.", "L’aggiornamento è di un’altra app."};
static Say OTHER_VERSION = {"The update is not the version its feed says.", "アップデートのバージョンがフィードの記述と異なります。", "更新的版本与更新源所述不符。", "更新的版本與更新來源所述不符。", "업데이트의 버전이 피드에 적힌 버전과 다릅니다.", "Das Update hat nicht die Version, die im Feed steht.", "La mise à jour n’est pas de la version indiquée par son flux.", "La actualización no es de la versión que indica su canal.", "A atualização não é da versão indicada pelo feed.", "Версия обновления не совпадает с указанной в ленте.", "L’aggiornamento non è della versione indicata dal feed."};
static Say CLOSED = {"The update cannot be opened.", "アップデートを開けません。", "无法打开更新。", "無法打開更新。", "업데이트를 열 수 없습니다.", "Das Update kann nicht geöffnet werden.", "Impossible d’ouvrir la mise à jour.", "No se puede abrir la actualización.", "Não é possível abrir a atualização.", "Не удается открыть обновление.", "Impossibile aprire l’aggiornamento."};
static Say OTHER_MAKER = {"The update is not signed by the maker of this app.", "アップデートはこのアプリの開発元によって署名されていません。", "此更新未经本应用的开发者签名。", "此更新未經此 App 的開發者簽署。", "업데이트가 이 앱의 개발자가 서명한 것이 아닙니다.", "Das Update ist nicht vom Hersteller dieser App signiert.", "La mise à jour n’est pas signée par le développeur de cette app.", "La actualización no está firmada por el desarrollador de esta app.", "A atualização não foi assinada pelo desenvolvedor deste app.", "Обновление не подписано разработчиком этого приложения.", "L’aggiornamento non è firmato dallo sviluppatore di questa app."};
static Say AGAIN = {"The update has to be downloaded again.", "アップデートをもう一度ダウンロードする必要があります。", "需要重新下载更新。", "需要重新下載更新。", "업데이트를 다시 다운로드해야 합니다.", "Das Update muss erneut geladen werden.", "La mise à jour doit être téléchargée à nouveau.", "Hay que volver a descargar la actualización.", "É preciso baixar a atualização novamente.", "Обновление нужно загрузить заново.", "L’aggiornamento deve essere scaricato di nuovo."};

// ---- Addresses and files

/// Over https, or from this computer.
static bool isSafe(const sys::Address &a) { return a.secure || a.host == "localhost" || a.host == "127.0.0.1"; }
static std::optional<sys::Address> safe(std::string_view url) {
    auto a = sys::address(url);
    return a && isSafe(*a) ? a : std::nullopt;
}
/// Where a redirect leads. Followed here, so that each address is a safe one.
static std::optional<sys::Address> onward(const sys::Address &from, const sys::Answer &a) {
    if (a.status != 301 && a.status != 302 && a.status != 303 && a.status != 307 && a.status != 308) return std::nullopt;
    auto to = from.to(a.header("Location"));
    return to && isSafe(*to) ? to : std::nullopt;
}
static const int REDIRECTS = 10;

static bool isSum(std::string_view s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == s.npos; }
static std::wstring archiveOf(const std::string &sha) { return cacheFolder() + UPDATES + L"\\" + wide(sha); }
/// Whether the file has `size` bytes, when that is not 0, and that SHA-256. Off the main thread, for it may be large. It stays
/// open in `held`, and nobody else writes to it meanwhile.
static bool matches(const std::wstring &path, const std::string &sha, uint64_t size, sys::Handle *held = nullptr) {
    sys::Handle f(CreateFileW(sys::longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER length;
    if (f.get() == INVALID_HANDLE_VALUE || !GetFileSizeEx(f.get(), &length) || (size && uint64_t(length.QuadPart) != size)) return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) < 0) return false;
    std::string room(1 << 20, 0), sum(32, 0);
    DWORD n = 0;
    bool ok;
    while ((ok = ReadFile(f.get(), room.data(), DWORD(room.size()), &n, nullptr)) && n) BCryptHashData(hash, reinterpret_cast<PUCHAR>(room.data()), n, 0);
    ok = BCryptFinishHash(hash, reinterpret_cast<PUCHAR>(sum.data()), 32, 0) >= 0 && ok;
    BCryptDestroyHash(hash);
    if (!ok || sys::hexed(sum) != sha) return false;
    if (held) *held = std::move(f);
    return true;
}
/// Whether the app's files can be replaced by the user who runs it.
static bool replaceable() {
    if (desk::packaged()) return false;
    const std::wstring at = sys::programFolder() + L"\\" + swap::MARK + std::to_wstring(GetCurrentProcessId()) + L"-try";
    sys::Handle f(CreateFileW(sys::longPath(at).c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE | FILE_ATTRIBUTE_HIDDEN, nullptr));
    return f.get() != INVALID_HANDLE_VALUE;
}

// ---- The feed

namespace {
/// The two files of one check.
struct Check {
    uint32_t request;
    std::string got[2], wrong;
    int left = 2;
};
void checked(const std::shared_ptr<Check> &c) {
    if (--c->left) return;
    if (!c->wrong.empty()) { reply(c->request, GONE_WRONG, c->wrong); return; }
    sys::aside([c] {
        const bool may = replaceable();
        Bytes b;
        b.str(c->got[0]);
        b.str(c->got[1]);
        b.str(app().id);
        b.str(app().version.empty() ? "0" : app().version);
#ifdef _M_ARM64
        b.str("windows-aarch64");
#else
        b.str("windows-x86_64");
#endif
        b.u32(may);
        sys::answer(c->request, 0, std::move(b.b));
    });
}
void get(const std::shared_ptr<Check> &c, int which, const sys::Address &at, int hops) {
    sys::Ask ask;
    ask.to = at;
    ask.patience = 30000;
    ask.follow = false;
    ask.whole = true;
    ask.headers = {{"Cache-Control", "no-cache"}};
    auto on = std::make_shared<std::shared_ptr<sys::Fetch>>();
    sys::Fetch::Ear ear;
    ear.end = [=](const sys::Failure *f) {
        const auto me = std::exchange(*on, nullptr);
        if (f) c->wrong = f->words;
        else if (auto to = hops < REDIRECTS ? onward(at, me->answer()) : std::nullopt) { get(c, which, *to, hops + 1); return; }
        else if (me->answer().status != 200) c->wrong = (which ? "The signature of the feed" : "The feed") + (" answered with " + std::to_string(me->answer().status)) + ".";
        else c->got[which] = me->body();
        checked(c);
    };
    sys::Failure why;
    *on = sys::fetch(std::move(ask), std::move(ear), why);
    if (!*on) { c->wrong = why.words; checked(c); }
}
void check(uint32_t request, std::string_view feed) {
    const auto at = safe(feed);
    if (!at) { reply(request, GONE_WRONG, "The update feed has to be at an https address."); return; }
    sys::Address beside = *at;
    beside.path.insert(std::min(beside.path.find('?'), beside.path.size()), ".sig");
    auto c = std::make_shared<Check>();
    c->request = request;
    get(c, 0, *at, 0);
    get(c, 1, beside, 0);
}
}

// ---- Downloading

static uint32_t listening; // the slot of `update progress`
namespace {
/// One file, which goes on where it stopped: after a dropped connection, and also after the app quit.
class Download : public std::enable_shared_from_this<Download> {
public:
    Download(uint32_t request, sys::Address from, std::string sha, uint64_t size) : request(request), from(std::move(from)), sha(std::move(sha)), size(size) {}
    static std::shared_ptr<Download> now;

    void start() {
        sys::makeFolder(cacheFolder() + UPDATES);
        sys::disk().run([me = shared_from_this()] {
            const bool have = matches(archiveOf(me->sha), me->sha, me->size);
            post([me, have] { if (have) me->end(0); else me->go(me->from, 0); });
        });
    }
    void stop() { end(STOPPED); }

private:
    uint32_t request;
    sys::Address from;
    std::string sha;
    uint64_t size, done = 0;
    std::shared_ptr<sys::Fetch> fetch;
    sys::Handle file;
    sys::Later later;
    double told = 0;
    int tries = 0;
    bool over = false, again = false;

    std::wstring part() const { return archiveOf(sha) + L".part"; }
    void go(const sys::Address &at, int hops) {
        if (over) return;
        file.reset();
        file.reset(CreateFileW(sys::longPath(part()).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        LARGE_INTEGER to{}, end_{};
        if (file.get() == INVALID_HANDLE_VALUE || !SetFilePointerEx(file.get(), to, &end_, FILE_END)) { end(GONE_WRONG, sys::failureNow().words); return; }
        done = uint64_t(end_.QuadPart);
        if (size && done >= size) { finish(); return; }
        again = false;
        sys::Ask ask;
        ask.to = at;
        ask.follow = false;
        ask.plain = true;
        if (done) ask.headers = {{"Range", "bytes=" + std::to_string(done) + "-"}};
        sys::Fetch::Ear ear;
        ear.head = [me = shared_from_this(), at, hops] { me->headed(at, hops); };
        ear.part = [me = shared_from_this()](const std::string &bytes, uint64_t got, uint64_t all) { me->came(bytes, got, all); };
        ear.end = [me = shared_from_this()](const sys::Failure *f) { me->ended(f ? f->words : std::string(), f != nullptr); };
        sys::Failure why;
        fetch = sys::fetch(std::move(ask), std::move(ear), why);
        if (!fetch) end(GONE_WRONG, why.words);
    }
    /// Without the fetch that is on now.
    void leave() { if (auto f = std::exchange(fetch, nullptr)) f->drop(); }
    void headed(const sys::Address &at, int hops) {
        const sys::Answer &a = fetch->answer();
        if (auto to = hops < REDIRECTS ? onward(at, a) : std::nullopt) { leave(); post([me = shared_from_this(), to, hops] { me->go(*to, hops + 1); }); return; }
        const uint32_t status = a.status;
        if (status == 200 || status == 416) { // from the start
            LARGE_INTEGER zero{};
            SetFilePointerEx(file.get(), zero, nullptr, FILE_BEGIN);
            SetEndOfFile(file.get());
            done = 0;
        }
        if (status == 200 || status == 206) return;
        leave();
        if (status == 408 || status == 416 || status == 429 || status >= 500) { again = true; ended({}, true); return; }
        std::string words = ANSWERED[speaks()];
        words.replace(words.find("%ld"), 3, std::to_string(status));
        end(GONE_WRONG, words);
    }
    void came(const std::string &bytes, uint64_t got, uint64_t all) {
        if (over || !fetch) return;
        DWORD n = 0;
        if (!WriteFile(file.get(), bytes.data(), DWORD(bytes.size()), &n, nullptr) || n != bytes.size()) { end(GONE_WRONG, sys::failureNow().words); return; }
        done += n;
        if (n) tries = 0;
        if (size && done > size) { leave(); finish(); return; }
        if (now_() - told > 100) { told = now_(); tell(size ? size : all ? done - got + all : 0); }
    }
    void ended(const std::string &words, bool failed) {
        if (over) return;
        fetch = nullptr;
        if (!failed) { finish(); return; }
        if (++tries > 5) { end(GONE_WRONG, again ? SILENT[speaks()] : words); return; }
        later = sys::Later(uint32_t(1000 << tries) / 2, [me = shared_from_this()] { me->go(me->from, 0); });
    }
    void tell(uint64_t all) const {
        if (!listening) return;
        Bytes b;
        sys::put64(b, done);
        sys::put64(b, all);
        emit(listening, ON_UPDATE, 0, b);
    }
    void finish() {
        fetch = nullptr;
        file.reset();
        tell(done);
        sys::disk().run([me = shared_from_this(), tongue = speaks()] {
            const std::wstring at = me->part();
            std::string wrong;
            if (!matches(at, me->sha, me->size)) { DeleteFileW(sys::longPath(at).c_str()); wrong = OTHER_FILE[tongue]; }
            else if (!sys::moveOver(at, archiveOf(me->sha))) wrong = sys::failureNow().words;
            post([me, wrong] { me->end(wrong.empty() ? 0 : GONE_WRONG, wrong); });
        });
    }
    void end(int32_t status, const std::string &words = {}) {
        if (std::exchange(over, true)) return;
        const auto me = shared_from_this();
        later.stop();
        leave();
        file.reset();
        if (now == me) now = nullptr;
        reply(request, status, words);
    }
    static double now_() { return vein::now(); }
};
std::shared_ptr<Download> Download::now;
}

// ---- Installing

namespace {
/// An update that was unpacked and found right: what is in `fresh` takes the app's place.
struct Ready { std::wstring shop, fresh; };
std::optional<Ready> waiting; // for the app to quit

WORD machineOf(const std::wstring &program) {
    sys::Handle f(CreateFileW(sys::longPath(program).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    IMAGE_DOS_HEADER dos{};
    struct { DWORD mark; IMAGE_FILE_HEADER file; } pe{};
    DWORD n = 0;
    if (f.get() == INVALID_HANDLE_VALUE || !ReadFile(f.get(), &dos, sizeof dos, &n, nullptr) || n != sizeof dos || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    LARGE_INTEGER at;
    at.QuadPart = dos.e_lfanew;
    if (!SetFilePointerEx(f.get(), at, nullptr, FILE_BEGIN) || !ReadFile(f.get(), &pe, sizeof pe, &n, nullptr) || n != sizeof pe || pe.mark != IMAGE_NT_SIGNATURE) return 0;
    return pe.file.Machine;
}
#ifdef _M_ARM64
const WORD MACHINE = IMAGE_FILE_MACHINE_ARM64;
#else
const WORD MACHINE = IMAGE_FILE_MACHINE_AMD64;
#endif

/// Unpacks the archive in a workshop and looks at everything about it. What is wrong, or "".
std::string prepare(const std::string &sha, uint64_t size, const std::string &version, uint32_t tongue, Ready &r) {
    const std::wstring archive = archiveOf(sha), folder = sys::programFolder();
    r.shop = swap::workshop(folder);
    if (r.shop.empty()) return sys::failureNow().words;
    // The one that is unpacked is the one that is looked at: nobody writes to it in between.
    const std::wstring copy = r.shop + L"\\a";
    if (!CopyFileW(sys::longPath(archive).c_str(), sys::longPath(copy).c_str(), TRUE)) return AGAIN[tongue];
    sys::Handle held;
    if (!isSum(sha) || !matches(copy, sha, size, &held)) return AGAIN[tongue];
    if (!swap::unpack(r.shop)) return PACKED[tongue];
    held.reset();
    DeleteFileW(sys::longPath(copy).c_str());

    // One folder, with one program in it that has the settings of an app.
    const auto top = swap::namesIn(r.shop + L"\\new");
    if (top.size() != 1 || !swap::isFolder(r.shop + L"\\new\\" + top[0])) return NOT_ONE[tongue];
    r.fresh = r.shop + L"\\new\\" + top[0];
    std::wstring program, id, says;
    for (auto &name : swap::namesIn(r.fresh)) {
        if (name.size() < 5 || CompareStringOrdinal(name.c_str() + name.size() - 4, 4, L".exe", 4, TRUE) != CSTR_EQUAL) continue;
        const swap::Opened one(r.fresh + L"\\" + name);
        if (one.setting("id").empty()) continue;
        if (!program.empty()) return NOT_ONE[tongue];
        program = name;
        id = wide(one.setting("id"));
        says = wide(one.setting("version"));
    }
    if (program.empty()) return NOT_ONE[tongue];
    if (id != wide(app().id)) return OTHER_APP[tongue];
    if (says != wide(version)) return OTHER_VERSION[tongue];
    if (machineOf(r.fresh + L"\\" + program) != MACHINE) return CLOSED[tongue];
    if (!byOurMaker(r.fresh + L"\\" + program)) return OTHER_MAKER[tongue];
    // Shortcuts and Windows know the one that runs by its name.
    const std::wstring ours = sys::nameOf(sys::program());
    if (program != ours && !MoveFileExW(sys::longPath(r.fresh + L"\\" + program).c_str(), sys::longPath(r.fresh + L"\\" + ours).c_str(), 0)) return sys::failureNow().words;
    return {};
}
DWORD putInPlace(const Ready &r) {
    const DWORD e = swap::replace(sys::programFolder(), r.fresh, r.shop + L"\\old");
    if (e) swap::erase(r.shop);
    // What runs still goes at a later start.
    else swap::erase(r.shop + L"\\new");
    return e;
}
void install(uint32_t request, Reader a) {
    const std::string sha = sys::lower(a.str());
    const uint64_t size = sys::take64(a);
    const std::string version(a.str());
    const bool atQuit = a.flag();
    static bool busy;
    if (std::exchange(busy, true)) { reply(request, GONE_WRONG, "An update is being installed."); return; }
    if (waiting) { const Ready old = *std::exchange(waiting, std::nullopt); swap::erase(old.shop); }
    sys::apart([=, tongue = speaks()] {
        Ready r;
        const std::string wrong = desk::packaged() ? std::string("Windows itself updates this app.") : prepare(sha, size, version, tongue, r);
        if (!wrong.empty() && !r.shop.empty()) swap::erase(r.shop);
        post([=] {
            busy = false;
            if (!wrong.empty()) { reply(request, GONE_WRONG, wrong); return; }
            if (atQuit) { waiting = r; reply(request, 0); return; }
            if (DWORD e = putInPlace(r)) { reply(request, GONE_WRONG, sys::failure(e).words); return; }
            DeleteFileW(sys::longPath(archiveOf(sha)).c_str());
            if (desk::startNext()) quit(); else reply(request, 0);
        });
    });
}
}

VEIN_LOAD {
    onSource("update progress", [](uint32_t slot, Reader) -> Stop { listening = slot; return [slot] { if (listening == slot) listening = 0; }; });
    onCall("update check", [](uint32_t request, Reader r) { check(request, r.str()); });
    onCall("update download", [](uint32_t request, Reader r) {
        if (auto was = Download::now) was->stop();
        const auto from = safe(r.str());
        const std::string sha = sys::lower(r.str());
        const uint64_t size = sys::take64(r);
        if (!from || !isSum(sha)) { reply(request, GONE_WRONG, "The update has to be at an https address."); return; }
        Download::now = std::make_shared<Download>(request, *from, sha, size);
        Download::now->start();
    });
    onCall("update stop", [](uint32_t, Reader) { if (auto one = Download::now) one->stop(); });
    onCall("update install", install);
    atLaunch([] {
        if (!scripted() && !desk::packaged()) sys::aside([] { swap::tidy(sys::programFolder()); refreshSetup(); });
        return true;
    });
    atEnd([] {
        if (!waiting) return;
        if (DWORD e = putInPlace(*waiting)) log("the update could not be put in place: %s", sys::failure(e).words.c_str());
        waiting.reset();
    });
}
}
