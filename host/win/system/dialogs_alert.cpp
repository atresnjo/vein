// Alerts: the system's task dialog, and one of our own when there is something to type, which that one cannot have.
#include "dialogs.h"
#include <commctrl.h>
#include <windowsx.h>
#include <cmath>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")

namespace vein::sys {

namespace {

enum { FIELD = 1, HIDDEN = 2, REQUIRED = 4, ALONE = 8 };
struct Alert {
    std::wstring app, title, about, text, hint, check;
    std::vector<std::wstring> buttons;
    uint32_t tone = 0, flags = 0;
    int cancel = -1; // the button Escape presses
    bool mirrored = false;
};
struct Answer { int button = -1; bool checked = false; std::wstring text; };
enum { FIRST = 100, TYPED = 50, CHECKED = 51 };
int idOf(const Alert &a, int i) { return i == a.cancel ? IDCANCEL : FIRST + i; }
int buttonOf(const Alert &a, int id) { return id == IDCANCEL ? a.cancel : id >= FIRST && id < FIRST + int(a.buttons.size()) ? id - FIRST : -1; }
/// A `&` would underline the letter after it.
std::wstring plainly(const std::wstring &s) {
    std::wstring all;
    for (wchar_t c : s) { all += c; if (c == L'&') all += c; }
    return all;
}

// ---- The system's

HRESULT CALLBACK opened(HWND h, UINT what, WPARAM, LPARAM, LONG_PTR) {
    if (what == TDN_CREATED) SetForegroundWindow(h);
    return S_OK;
}
Answer showTask(HWND over, const Alert &a) {
    std::vector<std::wstring> titles;
    std::vector<TASKDIALOG_BUTTON> buttons;
    for (auto &b : a.buttons) titles.push_back(plainly(b));
    for (size_t i = 0; i < titles.size(); i++) buttons.push_back({idOf(a, int(i)), titles[i].c_str()});
    TASKDIALOGCONFIG c{};
    c.cbSize = sizeof c;
    c.hwndParent = over;
    c.dwFlags = TDF_SIZE_TO_CONTENT | (a.cancel >= 0 ? TDF_ALLOW_DIALOG_CANCELLATION : 0) | (over && !(a.flags & ALONE) ? TDF_POSITION_RELATIVE_TO_WINDOW : 0) | (a.mirrored ? TDF_RTL_LAYOUT : 0);
    c.pszWindowTitle = a.app.c_str();
    c.pszMainIcon = a.tone == 2 ? TD_ERROR_ICON : a.tone == 1 ? TD_WARNING_ICON : nullptr;
    c.pszMainInstruction = a.title.empty() ? nullptr : a.title.c_str();
    c.pszContent = a.about.empty() ? nullptr : a.about.c_str();
    c.cButtons = UINT(buttons.size());
    c.pButtons = buttons.data();
    c.nDefaultButton = idOf(a, 0);
    c.pszVerificationText = a.check.empty() ? nullptr : a.check.c_str();
    c.pfCallback = opened;
    int pressed = 0;
    BOOL checked = FALSE;
    Answer said;
    if (HRESULT hr = TaskDialogIndirect(&c, &pressed, nullptr, &checked); FAILED(hr)) { log("an alert did not open: 0x%08lx", hr); return said; }
    said.button = buttonOf(a, pressed);
    said.checked = checked;
    return said;
}

// ---- With a field

/// Laid out as the system's: icon, title and words on top, then the field and the checkbox, the buttons in a strip below.
class Asks {
public:
    Asks(HWND over, const Alert &a) : over(over), a(a) {}
    Answer run() {
        alignas(4) struct { DLGTEMPLATE t; WORD menu, look, title; } none{}; // where Windows wants it
        none.t.style = WS_POPUP | WS_CAPTION | DS_MODALFRAME | (a.cancel >= 0 ? WS_SYSMENU : 0);
        none.t.dwExtendedStyle = a.mirrored ? WS_EX_LAYOUTRTL : 0;
        if (DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &none.t, over, proc, reinterpret_cast<LPARAM>(this)) == -1) log("an alert did not open: %s", failureNow().words.c_str());
        for (HFONT f : {plain, big}) if (f) DeleteObject(f);
        return said;
    }

private:
    HWND over, dialog = nullptr, icon = nullptr, title = nullptr, about = nullptr, field = nullptr, check = nullptr;
    const Alert &a;
    std::vector<HWND> buttons;
    HFONT plain = nullptr, big = nullptr;
    int strip = 0; // where the buttons' part begins
    Answer said;

    HWND add(const wchar_t *kind, const std::wstring &text, DWORD style, int id, DWORD ex = 0) {
        return CreateWindowExW(ex, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, dialog, reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
    }
    void open(HWND h) {
        dialog = h;
        // The layout below follows the screen's scale by itself.
        SetDialogDpiChangeBehavior(h, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        SetWindowTextW(h, a.app.c_str());
        if (a.tone) icon = add(L"STATIC", L"", SS_ICON | SS_REALSIZECONTROL, -1);
        if (!a.title.empty()) title = add(L"STATIC", a.title, SS_NOPREFIX | SS_EDITCONTROL, -1);
        if (!a.about.empty()) about = add(L"STATIC", a.about, SS_NOPREFIX | SS_EDITCONTROL, -1);
        field = add(L"EDIT", a.text, WS_TABSTOP | ES_AUTOHSCROLL | (a.flags & HIDDEN ? ES_PASSWORD : 0), TYPED, WS_EX_CLIENTEDGE);
        SendMessageW(field, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(a.hint.c_str()));
        if (!a.check.empty()) check = add(L"BUTTON", plainly(a.check), WS_TABSTOP | BS_AUTOCHECKBOX, CHECKED);
        for (size_t i = 0; i < a.buttons.size(); i++) buttons.push_back(add(L"BUTTON", plainly(a.buttons[i]), WS_TABSTOP | (i ? BS_PUSHBUTTON : BS_DEFPUSHBUTTON), idOf(a, int(i))));
        SendMessageW(h, DM_SETDEFID, idOf(a, 0), 0);
        typed();
        place(true);
        SetForegroundWindow(h);
        SetFocus(field);
        SendMessageW(field, EM_SETSEL, 0, -1);
    }
    void typed() { if (a.flags & REQUIRED) EnableWindow(buttons[0], GetWindowTextLengthW(field) > 0); }
    SIZE measure(HFONT f, const std::wstring &s, int width) {
        HDC dc = GetDC(dialog);
        HGDIOBJ was = SelectObject(dc, f);
        RECT r{0, 0, width, 0};
        DrawTextW(dc, s.c_str(), -1, &r, DT_CALCRECT | DT_NOPREFIX | (width ? DT_WORDBREAK | DT_EDITCONTROL : DT_SINGLELINE));
        SelectObject(dc, was);
        ReleaseDC(dialog, dc);
        return {r.right, r.bottom};
    }
    void place(bool first) {
        const UINT dpi = GetDpiForWindow(dialog);
        auto px = [&](int n) { return MulDiv(n, int(dpi), 96); };
        for (HFONT f : {std::exchange(plain, nullptr), std::exchange(big, nullptr)}) if (f) DeleteObject(f);
        NONCLIENTMETRICSW m{};
        m.cbSize = sizeof m;
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0, dpi);
        plain = CreateFontIndirectW(&m.lfMessageFont);
        LOGFONTW l = m.lfMessageFont;
        l.lfHeight = MulDiv(l.lfHeight, 4, 3);
        l.lfWeight = FW_SEMIBOLD;
        big = CreateFontIndirectW(&l);

        const int edge = px(16), gap = px(8), line = measure(plain, L"X", 0).cy, high = line + px(11);
        int row = 0;
        std::vector<int> widths;
        for (auto &b : a.buttons) { widths.push_back(std::max(px(80), int(measure(plain, b, 0).cx) + px(28))); row += widths.back() + (widths.size() > 1 ? gap : 0); }
        const int width = std::max(px(400), row + 2 * edge), left = icon ? edge + px(32) + px(12) : edge, room = width - left - edge;
        auto put = [&](HWND h, HFONT f, int x, int y, int w, int t) { SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE); SetWindowPos(h, nullptr, x, y, w, t, SWP_NOZORDER | SWP_NOACTIVATE); };
        if (icon) {
            HICON sign = nullptr;
            LoadIconWithScaleDown(nullptr, a.tone == 2 ? IDI_ERROR : IDI_WARNING, px(32), px(32), &sign);
            if (HICON old = reinterpret_cast<HICON>(SendMessageW(icon, STM_SETICON, reinterpret_cast<WPARAM>(sign), 0))) DestroyIcon(old);
            SetWindowPos(icon, nullptr, edge, edge, px(32), px(32), SWP_NOZORDER | SWP_NOACTIVATE);
        }
        int y = edge;
        if (title) { int t = measure(big, a.title, room).cy; put(title, big, left, y, room, t); y += t + px(10); }
        if (about) { int t = measure(plain, a.about, room).cy; put(about, plain, left, y, room, t); y += t + px(12); }
        if (icon) y = std::max(y, edge + px(32) + px(10));
        put(field, plain, left, y, room, high);
        y += high + px(12);
        if (check) { put(check, plain, left, y, room, line + px(4)); y += line + px(4) + px(12); }
        strip = y + px(4);
        int x = width - edge - row;
        for (size_t i = 0; i < buttons.size(); i++) { put(buttons[i], plain, x, strip + px(12), widths[i], high); x += widths[i] + gap; }
        RECT r{0, 0, width, strip + 2 * px(12) + high};
        AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongW(dialog, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(dialog, GWL_EXSTYLE)), dpi);
        const int w = r.right - r.left, h = r.bottom - r.top;
        if (!first) { SetWindowPos(dialog, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); InvalidateRect(dialog, nullptr, TRUE); return; }
        MONITORINFO s{};
        s.cbSize = sizeof s;
        GetMonitorInfoW(MonitorFromWindow(over ? over : dialog, MONITOR_DEFAULTTONEAREST), &s);
        RECT in = s.rcWork;
        if (over && !(a.flags & ALONE)) GetWindowRect(over, &in);
        const int atX = std::clamp(int(in.left + (in.right - in.left - w) / 2), int(s.rcWork.left), std::max(int(s.rcWork.left), int(s.rcWork.right) - w));
        const int atY = std::clamp(int(in.top + (in.bottom - in.top - h) / 2), int(s.rcWork.top), std::max(int(s.rcWork.top), int(s.rcWork.bottom) - h));
        // On a screen of another scale it hears so, and lays itself out again.
        SetWindowPos(dialog, nullptr, atX, atY, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void end(int button) {
        said.button = button;
        said.checked = check && Button_GetCheck(check) == BST_CHECKED;
        std::wstring s(size_t(GetWindowTextLengthW(field)) + 1, 0);
        s.resize(size_t(GetWindowTextW(field, s.data(), int(s.size()))));
        said.text = s;
        EndDialog(dialog, 1);
    }
    static INT_PTR CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_INITDIALOG) { SetWindowLongPtrW(h, DWLP_USER, l); reinterpret_cast<Asks *>(l)->open(h); return FALSE; } // it chose the focus
        auto *me = reinterpret_cast<Asks *>(GetWindowLongPtrW(h, DWLP_USER));
        if (!me) return FALSE;
        switch (msg) {
            case WM_COMMAND:
                if (LOWORD(w) == TYPED) { if (HIWORD(w) == EN_CHANGE && !me->buttons.empty()) me->typed(); return TRUE; }
                if (HIWORD(w) == BN_CLICKED) if (int b = buttonOf(me->a, LOWORD(w)); b >= 0 && (b || IsWindowEnabled(me->buttons[0]))) me->end(b);
                return TRUE;
            case WM_CTLCOLORSTATIC:
                SetTextColor(HDC(w), GetSysColor(COLOR_WINDOWTEXT));
                SetBkColor(HDC(w), GetSysColor(COLOR_WINDOW));
                return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_WINDOW));
            case WM_ERASEBKGND: {
                RECT r;
                GetClientRect(h, &r);
                RECT top = r, low = r;
                top.bottom = low.top = me->strip;
                FillRect(HDC(w), &top, GetSysColorBrush(COLOR_WINDOW));
                FillRect(HDC(w), &low, GetSysColorBrush(COLOR_BTNFACE));
                SetWindowLongPtrW(h, DWLP_MSGRESULT, 1);
                return TRUE;
            }
            case WM_DPICHANGED: me->place(false); return TRUE;
        }
        return FALSE;
    }
};
}

VEIN_LOAD {
    onCall("alert", [](uint32_t request, Reader r) {
        Alert a;
        a.app = wide(app().name);
        a.title = wide(r.str());
        a.about = wide(r.str());
        for (auto &b : takeList(r)) a.buttons.push_back(wide(b));
        if (a.buttons.empty()) a.buttons.push_back(L"OK");
        a.tone = r.u32();
        const uint32_t cancel = r.u32();
        r.u32(); // The one that destroys something: Windows' dialogs show it as the others.
        a.flags = r.u32();
        a.text = wide(r.str());
        a.hint = wide(r.str());
        a.check = wide(r.str());
        a.cancel = cancel && cancel <= a.buttons.size() ? int(cancel) - 1 : a.buttons.size() == 1 ? 0 : -1;
        a.mirrored = mirrored();
        if (scripted()) { reply(request, 1); return; }
        ask([request, a](HWND over) {
            Answer said = a.flags & FIELD ? Asks(over, a).run() : showTask(over, a);
            Bytes b;
            b.u32(uint32_t(std::max(said.button, 0)));
            b.u32(said.checked);
            b.str(narrow(said.text));
            answer(request, said.button >= 0 ? 0 : 1, std::move(b.b));
        });
    });
}
}
