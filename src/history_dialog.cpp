#include "history_dialog.h"
#include "crypto_util.h"
#include "i18n.h"
#include "resource.h"
#include "win7_compat.h"
#include <commctrl.h>
#include <shellapi.h>
#include <cstdio>

namespace ols {

namespace {
constexpr wchar_t kHistoryClassName[] = L"OpenLightshotHistoryWnd";
constexpr int IDC_HIST_LIST = 3001;
constexpr int IDC_HIST_COPY = 3002;
constexpr int IDC_HIST_OPEN = 3003;
constexpr int IDC_HIST_CLEAR = 3004;
constexpr int IDC_HIST_CLOSE = 3005;
} // namespace

HistoryDialog::~HistoryDialog() {
    Close();
}

void HistoryDialog::Open(HINSTANCE hInst, HWND ownerHwnd, const std::string& lang) {
    lang_ = lang;
    if (hwnd_) {
        PopulateList();
        SetForegroundWindow(hwnd_);
        return;
    }

    hInst_ = hInst;
    ownerHwnd_ = ownerHwnd;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst_;
    wc.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kHistoryClassName;
    RegisterClassExW(&wc);

    dpi_ = GetSystemDpiCompat();
    int w = ScaleDpi(780, dpi_);
    int h = ScaleDpi(420, dpi_);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = (wa.left + wa.right - w) / 2;
    int y = (wa.top + wa.bottom - h) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kHistoryClassName,
        LText(lang_, L"OpenLightshot — Yükleme Geçmişi", L"OpenLightshot — Upload History"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        x, y, w, h,
        ownerHwnd,
        nullptr,
        hInst_,
        this);

    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void HistoryDialog::Close() {
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    if (font_) { DeleteObject(font_); font_ = nullptr; }
}

void HistoryDialog::CreateControls() {
    dpi_ = GetWindowDpiCompat(hwnd_);
    font_ = CreateUiFont(dpi_, 9, false);
    auto S = [&](int v) { return ScaleDpi(v, dpi_); };

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int m = S(12);
    int btnH = S(28);
    int listH = ch - m * 3 - btnH;

    listView_ = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        WC_LISTVIEWW,
        L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        m, m, cw - m * 2, listH,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_HIST_LIST)), hInst_, nullptr);
    SendMessageW(listView_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    ListView_SetExtendedListViewStyle(listView_, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = S(130); col.pszText = const_cast<LPWSTR>(L"Tarih");
    ListView_InsertColumn(listView_, 0, &col);
    col.cx = S(180); col.pszText = const_cast<LPWSTR>(L"Dosya Adı");
    ListView_InsertColumn(listView_, 1, &col);
    col.cx = S(80);  col.pszText = const_cast<LPWSTR>(L"Boyut");
    ListView_InsertColumn(listView_, 2, &col);
    col.cx = S(95);  col.pszText = const_cast<LPWSTR>(L"Erişim");
    ListView_InsertColumn(listView_, 3, &col);
    col.cx = S(260); col.pszText = const_cast<LPWSTR>(L"Link");
    ListView_InsertColumn(listView_, 4, &col);

    int by = ch - m - btnH;
    auto mkBtn = [&](const wchar_t* txt, int x, int w, int id) -> HWND {
        HWND b = CreateWindowExW(0, L"BUTTON", txt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            x, by, w, btnH, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return b;
    };

    btnCopy_ = mkBtn(L"Linki Kopyala", m, S(110), IDC_HIST_COPY);
    btnOpen_ = mkBtn(L"Tarayıcıda Aç", m + S(118), S(115), IDC_HIST_OPEN);
    btnClear_ = mkBtn(L"Geçmişi Temizle", m + S(241), S(120), IDC_HIST_CLEAR);
    btnClose_ = mkBtn(L"Kapat", cw - m - S(90), S(90), IDC_HIST_CLOSE);

    PopulateList();
}

void HistoryDialog::PopulateList() {
    if (!listView_) return;
    ListView_DeleteAllItems(listView_);
    LoadHistory(entries_);

    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        std::wstring wTime = Utf8ToWide(e.timestampIso);
        std::wstring wName = Utf8ToWide(e.fileName);
        wchar_t dimBuf[32];
        swprintf(dimBuf, 32, L"%d × %d", e.width, e.height);
        std::wstring wUrl = Utf8ToWide(e.url);

        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = const_cast<LPWSTR>(wTime.c_str());
        int row = ListView_InsertItem(listView_, &item);
        ListView_SetItemText(listView_, row, 1, const_cast<LPWSTR>(wName.c_str()));
        ListView_SetItemText(listView_, row, 2, dimBuf);
        const wchar_t* accessText = (e.shareMode == "private") ? L"Kilitli (Özel)" : L"Kilitsiz (Açık)";
        ListView_SetItemText(listView_, row, 3, const_cast<LPWSTR>(accessText));
        ListView_SetItemText(listView_, row, 4, const_cast<LPWSTR>(wUrl.c_str()));
    }
}

int HistoryDialog::GetSelectedIndex() const {
    if (!listView_) return -1;
    return ListView_GetNextItem(listView_, -1, LVNI_SELECTED);
}

LRESULT CALLBACK HistoryDialog::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    HistoryDialog* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<HistoryDialog*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<HistoryDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT HistoryDialog::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        CreateControls();
        return 0;
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lParam);
        if (nm && nm->idFrom == IDC_HIST_LIST && nm->code == NM_DBLCLK) {
            int idx = GetSelectedIndex();
            if (idx >= 0 && static_cast<size_t>(idx) < entries_.size()) {
                ShellExecuteW(nullptr, L"open", Utf8ToWide(entries_[idx].url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return 0;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_HIST_COPY) {
            int idx = GetSelectedIndex();
            if (idx >= 0 && static_cast<size_t>(idx) < entries_.size()) {
                SetClipboardTextUtf8(hwnd_, entries_[idx].url);
            }
            return 0;
        }
        if (id == IDC_HIST_OPEN) {
            int idx = GetSelectedIndex();
            if (idx >= 0 && static_cast<size_t>(idx) < entries_.size()) {
                ShellExecuteW(nullptr, L"open", Utf8ToWide(entries_[idx].url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return 0;
        }
        if (id == IDC_HIST_CLEAR) {
            if (MessageBoxW(hwnd_, L"Yükleme geçmişi temizlensin mi?", L"OpenLightshot", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                ClearHistory();
                PopulateList();
            }
            return 0;
        }
        if (id == IDC_HIST_CLOSE) {
            Close();
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        Close();
        return 0;
    case WM_DESTROY:
        hwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace ols
