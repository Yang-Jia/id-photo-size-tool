#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <oleidl.h>

#include <gdiplus.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <string>
#include <unordered_set>
#include <vector>

#include "photo.h"
#include "resource.h"

static const COLORREF kBg = RGB(244, 246, 250);
static const COLORREF kCard = RGB(255, 255, 255);
static const COLORREF kCardBorder = RGB(226, 231, 240);
static const COLORREF kBorder = RGB(206, 214, 227);
static const COLORREF kText = RGB(38, 45, 58);
static const COLORREF kMuted = RGB(122, 132, 148);
static const COLORREF kAccent = RGB(43, 108, 214);
static const COLORREF kAccentHover = RGB(58, 124, 232);
static const COLORREF kAccentDown = RGB(32, 88, 180);
static const COLORREF kDanger = RGB(214, 72, 64);
static const COLORREF kDisabled = RGB(196, 203, 214);
static const COLORREF kGreen = RGB(38, 140, 84);

static const wchar_t* kAppName = L"证件照尺寸调整 · 300 DPI";
static const wchar_t* kRegKey = L"Software\\PhotoSizeTool";

#define WM_APP_CURRENT (WM_APP + 1)
#define WM_APP_ITEMDONE (WM_APP + 2)
#define WM_APP_DONE (WM_APP + 3)

struct Preset {
    const wchar_t* label;
    int w;
    int h;
};

static const Preset kPresets[3] = {
    {L"1寸", 295, 413},
    {L"2寸", 413, 579},
    {L"大2寸", 413, 626},
};

struct Item {
    std::wstring path;
    std::wstring name;
    std::wstring dims;
    std::wstring status;
    int kind;
    bool readable;
    int outW;
    int outH;
    int probedW;
    int probedH;
    std::wstring outPath;
    std::wstring doneKey;
    Item() : kind(0), readable(false), outW(0), outH(0), probedW(0), probedH(0) {}
};

struct Job {
    size_t index;
    std::wstring src;
};

struct WorkerCtx {
    HWND hwnd;
    std::vector<Job> jobs;
    std::wstring outDir;
    std::wstring label;
    std::wstring key;
    int targetW;
    int targetH;
    volatile LONG next;
    volatile LONG done;
    volatile LONG active;
    volatile LONG ok;
    volatile LONG fail;
};

struct BtnInfo {
    HWND hwnd;
    bool hover;
    bool primary;
    bool danger;
};

static HINSTANCE g_inst = NULL;
static HWND g_hwnd = NULL;
static HWND g_list = NULL;
static HWND g_progress = NULL;
static HWND g_status = NULL;
static HWND g_editOut = NULL;
static HWND g_btnBrowse = NULL;
static HWND g_chkSame = NULL;
static HWND g_btnStart = NULL;
static HWND g_btnOpen = NULL;
static HWND g_btnClear = NULL;
static HWND g_btnFiles = NULL;
static HWND g_btnFolder = NULL;
static HWND g_radios[4] = {NULL, NULL, NULL, NULL};
static HWND g_editW = NULL;
static HWND g_editH = NULL;

static HFONT g_font = NULL;
static HFONT g_fontBold = NULL;
static HFONT g_fontSmall = NULL;
static HFONT g_fontTitle = NULL;
static HFONT g_fontDropTitle = NULL;
static HFONT g_fontBtn = NULL;

static HBRUSH g_bgBrush = NULL;
static HBRUSH g_cardBrush = NULL;

static int g_dpi = 96;
static RECT g_dropRect = {0, 0, 0, 0};

static std::vector<Item> g_items;
static std::vector<BtnInfo> g_btns;
static CRITICAL_SECTION g_cs;
static volatile LONG g_cancel = 0;
static bool g_running = false;
static int g_runTotal = 0;
static int g_skipCount = 0;
static std::wstring g_sourceRoot;
static bool g_dragHover = false;
static bool g_mouseHover = false;
static int g_preset = 0;
static std::wstring g_savedOutDir;
static bool g_placeholder = false;
static class FileDropTarget* g_dropTarget = NULL;
static bool g_oleReady = false;
static bool g_updating = false;

static int S(int v) { return MulDiv(v, g_dpi, 96); }

static Gdiplus::Color ToGdip(COLORREF c, BYTE a = 255) {
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

static BtnInfo* FindBtn(HWND h) {
    for (size_t i = 0; i < g_btns.size(); ++i) {
        if (g_btns[i].hwnd == h) return &g_btns[i];
    }
    return NULL;
}

static const wchar_t* PickFace() {
    wchar_t windir[MAX_PATH];
    if (GetWindowsDirectoryW(windir, MAX_PATH) > 0) {
        std::wstring fonts = std::wstring(windir) + L"\\Fonts\\";
        if (FileExistsW(fonts + L"msyh.ttc") || FileExistsW(fonts + L"msyh.ttf")) {
            return L"Microsoft YaHei UI";
        }
        if (FileExistsW(fonts + L"segoeui.ttf")) return L"Segoe UI";
        if (FileExistsW(fonts + L"simsun.ttc") || FileExistsW(fonts + L"simsun.ttf")) {
            return L"SimSun";
        }
        if (FileExistsW(fonts + L"tahoma.ttf")) return L"Tahoma";
    }
    return L"MS Shell Dlg";
}

static HFONT MakeFont(int pt, int weight, const wchar_t* face) {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

static void InitFonts() {
    const wchar_t* face = PickFace();
    g_font = MakeFont(9, FW_NORMAL, face);
    g_fontBold = MakeFont(9, FW_BOLD, face);
    g_fontSmall = MakeFont(9, FW_NORMAL, face);
    g_fontTitle = MakeFont(10, FW_BOLD, face);
    g_fontDropTitle = MakeFont(15, FW_BOLD, face);
    g_fontBtn = MakeFont(9, FW_BOLD, face);
}

static bool IsImageExt(const std::wstring& name) {
    size_t p = name.find_last_of(L'.');
    if (p == std::wstring::npos) return false;
    std::wstring ext = name.substr(p);
    for (size_t i = 0; i < ext.size(); ++i) ext[i] = (wchar_t)towlower(ext[i]);
    return ext == L".jpg" || ext == L".jpeg" || ext == L".png" || ext == L".bmp" ||
           ext == L".gif" || ext == L".tif" || ext == L".tiff";
}

static std::wstring FormatDims(int w, int h) {
    wchar_t buf[64];
    wsprintfW(buf, L"%d × %d", w, h);
    return buf;
}

static std::wstring StatusText(const Item& it) {
    if (it.kind == 1) {
        wchar_t buf[64];
        wsprintfW(buf, L"完成  %d × %d", it.outW, it.outH);
        return buf;
    }
    return it.status;
}

struct WciHash {
    size_t operator()(const std::wstring& s) const {
        size_t h = (size_t)1469598103934665603ULL;
        for (size_t i = 0; i < s.size(); ++i) {
            h ^= (size_t)(unsigned)towlower(s[i]);
            h *= (size_t)1099511628211ULL;
        }
        return h;
    }
};

struct WciEqual {
    bool operator()(const std::wstring& a, const std::wstring& b) const {
        return _wcsicmp(a.c_str(), b.c_str()) == 0;
    }
};

static std::wstring TrimDirPath(std::wstring p) {
    while (p.size() > 3 && (p[p.size() - 1] == L'\\' || p[p.size() - 1] == L'/')) {
        p.erase(p.size() - 1);
    }
    return p;
}

static std::wstring JoinDirPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return name;
    std::wstring r = dir;
    if (r[r.size() - 1] != L'\\' && r[r.size() - 1] != L'/') r += L'\\';
    r += name;
    return r;
}

static bool SameDirPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    return _wcsicmp(TrimDirPath(a).c_str(), TrimDirPath(b).c_str()) == 0;
}

static std::wstring SourceRootForRun() {
    if (!g_sourceRoot.empty()) return TrimDirPath(g_sourceRoot);
    if (!g_items.empty()) return DirectoryOf(g_items[0].path);
    return std::wstring();
}

static std::wstring ResolveOutputDir(bool same, const std::wstring& chosen) {
    std::wstring base = SourceRootForRun();
    std::wstring sub = L"处理后的照片";
    if (same) {
        return base.empty() ? sub : JoinDirPath(base, sub);
    }
    if (SameDirPath(chosen, base)) return JoinDirPath(chosen, sub);
    return chosen;
}

/* ---------------- drawing helpers ---------------- */

static void AddRoundedPath(Gdiplus::GraphicsPath& p, Gdiplus::RectF r, Gdiplus::REAL rad) {
    Gdiplus::REAL d = rad * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

static void RoundedFill(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::REAL rad,
                        Gdiplus::Color fill, Gdiplus::Color border, Gdiplus::REAL bw) {
    Gdiplus::GraphicsPath p;
    AddRoundedPath(p, r, rad);
    Gdiplus::SolidBrush brush(fill);
    g.FillPath(&brush, &p);
    if (bw > 0.0f) {
        Gdiplus::Pen pen(border, bw);
        g.DrawPath(&pen, &p);
    }
}

static void TextOutRect(HDC dc, const std::wstring& s, RECT r, HFONT f, COLORREF c, UINT flags) {
    HFONT old = (HFONT)SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s.c_str(), (int)s.size(), &r, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void PaintDropZoneIcon(Gdiplus::Graphics& g, Gdiplus::RectF dz, bool hover) {
    Gdiplus::REAL iw = (Gdiplus::REAL)S(46);
    Gdiplus::REAL ih = (Gdiplus::REAL)S(36);
    Gdiplus::REAL ix = dz.X + (dz.Width - iw) / 2.0f;
    Gdiplus::REAL iy = dz.Y + (Gdiplus::REAL)S(24);
    Gdiplus::Color accent = ToGdip(hover ? kAccent : RGB(96, 128, 176));
    Gdiplus::Pen pen(accent, (Gdiplus::REAL)std::max(1, S(2)));
    Gdiplus::GraphicsPath frame;
    AddRoundedPath(frame, Gdiplus::RectF(ix, iy, iw, ih), (Gdiplus::REAL)S(4));
    g.DrawPath(&pen, &frame);

    Gdiplus::SolidBrush brush(accent);
    Gdiplus::REAL sun = (Gdiplus::REAL)S(3);
    g.FillEllipse(&brush, ix + (Gdiplus::REAL)S(7), iy + (Gdiplus::REAL)S(7), sun * 2, sun * 2);

    Gdiplus::PointF pts[4];
    pts[0] = Gdiplus::PointF(ix + (Gdiplus::REAL)S(4), iy + ih - (Gdiplus::REAL)S(5));
    pts[1] = Gdiplus::PointF(ix + iw * 0.36f, iy + ih * 0.42f);
    pts[2] = Gdiplus::PointF(ix + iw * 0.58f, iy + ih * 0.66f);
    pts[3] = Gdiplus::PointF(ix + iw * 0.90f, iy + ih * 0.30f);
    g.DrawLines(&pen, pts, 4);
}

static void PaintWindow(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, g_bgBrush);

    bool hover = g_dragHover || g_mouseHover;

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

        Gdiplus::RectF card((Gdiplus::REAL)S(20), (Gdiplus::REAL)S(420), (Gdiplus::REAL)S(740),
                            (Gdiplus::REAL)S(146));
        RoundedFill(g, card, (Gdiplus::REAL)S(10), ToGdip(kCard), ToGdip(kCardBorder), 1.0f);

        Gdiplus::RectF dz((Gdiplus::REAL)g_dropRect.left, (Gdiplus::REAL)g_dropRect.top,
                          (Gdiplus::REAL)(g_dropRect.right - g_dropRect.left),
                          (Gdiplus::REAL)(g_dropRect.bottom - g_dropRect.top));
        Gdiplus::Color fill = hover ? ToGdip(RGB(236, 244, 255)) : ToGdip(kCard);
        Gdiplus::Color border = hover ? ToGdip(kAccent) : ToGdip(RGB(211, 221, 236));
        RoundedFill(g, dz, (Gdiplus::REAL)S(12), fill, border, hover ? (Gdiplus::REAL)S(2) : 1.0f);

        PaintDropZoneIcon(g, dz, hover);
    }

    SetBkMode(mem, TRANSPARENT);

    RECT tr;
    tr.left = g_dropRect.left;
    tr.right = g_dropRect.right;
    tr.top = g_dropRect.top + S(70);
    tr.bottom = tr.top + S(28);
    TextOutRect(mem, L"将照片拖拽到此处", tr, g_fontDropTitle, hover ? kAccent : kText,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    tr.top = g_dropRect.top + S(102);
    tr.bottom = tr.top + S(22);
    TextOutRect(mem, L"支持 JPG / PNG / BMP / GIF / TIFF，可拖入文件或文件夹", tr, g_font,
                hover ? RGB(52, 110, 196) : kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT cr;
    cr.left = S(36);
    cr.top = S(428);
    cr.right = S(760);
    cr.bottom = S(450);
    TextOutRect(mem, L"尺寸（固定 300 DPI，按中心裁剪）", cr, g_fontTitle, kText,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);

    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

static void DrawOwnButton(DRAWITEMSTRUCT* dis) {
    BtnInfo* b = FindBtn(dis->hwndItem);
    bool primary = b ? b->primary : false;
    bool danger = b ? b->danger : false;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool hover = b ? b->hover : false;

    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;

    COLORREF fill, border, textColor;
    if (primary) {
        fill = disabled ? kDisabled : (pressed ? kAccentDown : (hover ? kAccentHover : kAccent));
        border = fill;
        textColor = RGB(255, 255, 255);
    } else if (danger) {
        fill = disabled ? kBg : (pressed ? RGB(250, 231, 230) : (hover ? RGB(253, 240, 239) : kCard));
        border = disabled ? kDisabled : kDanger;
        textColor = disabled ? kMuted : kDanger;
    } else {
        fill = disabled ? kBg : (pressed ? RGB(228, 236, 248) : (hover ? RGB(241, 246, 254) : kCard));
        border = disabled ? kDisabled : kBorder;
        textColor = disabled ? kMuted : (hover ? kAccent : kText);
    }

    {
        Gdiplus::Graphics g(dis->hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::RectF r(0.5f, 0.5f, (Gdiplus::REAL)w - 1.0f, (Gdiplus::REAL)h - 1.0f);
        RoundedFill(g, r, (Gdiplus::REAL)S(6), ToGdip(fill), ToGdip(border), 1.0f);
    }

    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, textColor);
    HFONT old = (HFONT)SelectObject(dis->hDC, g_fontBtn);
    wchar_t text[64];
    GetWindowTextW(dis->hwndItem, text, 64);
    RECT tr = dis->rcItem;
    DrawTextW(dis->hDC, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dis->hDC, old);

    if ((dis->itemState & ODS_FOCUS) && !disabled) {
        RECT fr = dis->rcItem;
        InflateRect(&fr, -4, -4);
        DrawFocusRect(dis->hDC, &fr);
    }
}

/* ---------------- buttons ---------------- */

static LRESULT CALLBACK BtnSubclassProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC oldProc = (WNDPROC)GetPropW(h, L"PhotoSizeOldProc");
    switch (msg) {
    case WM_MOUSEMOVE: {
        BtnInfo* b = FindBtn(h);
        if (b && !b->hover) {
            b->hover = true;
            InvalidateRect(h, NULL, TRUE);
        }
        TRACKMOUSEEVENT tme;
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = h;
        tme.dwHoverTime = 0;
        TrackMouseEvent(&tme);
        break;
    }
    case WM_MOUSELEAVE: {
        BtnInfo* b = FindBtn(h);
        if (b && b->hover) {
            b->hover = false;
            InvalidateRect(h, NULL, TRUE);
        }
        break;
    }
    case WM_NCDESTROY:
        RemovePropW(h, L"PhotoSizeOldProc");
        break;
    }
    return CallWindowProcW(oldProc, h, msg, wParam, lParam);
}

static void TrackButton(HWND h, bool primary, bool danger) {
    BtnInfo b;
    b.hwnd = h;
    b.hover = false;
    b.primary = primary;
    b.danger = danger;
    g_btns.push_back(b);
    SetPropW(h, L"PhotoSizeOldProc",
             (HANDLE)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)BtnSubclassProc));
}

static void SetStartButton(bool running) {
    BtnInfo* b = FindBtn(g_btnStart);
    if (b) {
        b->primary = !running;
        b->danger = running;
    }
    SetWindowTextW(g_btnStart, running ? L"取消" : L"开始处理");
    InvalidateRect(g_btnStart, NULL, TRUE);
}

/* ---------------- list ---------------- */

static void SetRowStatus(int row) {
    if (row < 0 || row >= (int)g_items.size()) return;
    EnterCriticalSection(&g_cs);
    std::wstring st = StatusText(g_items[row]);
    std::wstring dims = g_items[row].dims;
    LeaveCriticalSection(&g_cs);
    ListView_SetItemText(g_list, row, 1, (LPWSTR)dims.c_str());
    ListView_SetItemText(g_list, row, 2, (LPWSTR)st.c_str());
}

static void RebuildList() {
    ListView_DeleteAllItems(g_list);
    for (int i = 0; i < (int)g_items.size(); ++i) {
        LVITEMW lv;
        ZeroMemory(&lv, sizeof(lv));
        lv.mask = LVIF_TEXT | LVIF_PARAM;
        lv.iItem = i;
        lv.pszText = (LPWSTR)g_items[i].name.c_str();
        lv.lParam = i;
        ListView_InsertItem(g_list, &lv);
        ListView_SetItemText(g_list, i, 1, (LPWSTR)g_items[i].dims.c_str());
        std::wstring st = StatusText(g_items[i]);
        ListView_SetItemText(g_list, i, 2, (LPWSTR)st.c_str());
    }
}

struct AddEntry {
    std::wstring path;
    bool probe;
};

static void CollectFolderImages(const std::wstring& dir, int depth, std::vector<AddEntry>& out,
                                std::unordered_set<std::wstring, WciHash, WciEqual>& seen) {
    if (depth > 64) return;
    std::wstring pattern = JoinDirPath(dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = JoinDirPath(dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (_wcsicmp(fd.cFileName, L"处理后的照片") == 0) continue;
            CollectFolderImages(full, depth + 1, out, seen);
        } else {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (!IsImageExt(fd.cFileName)) continue;
            if (seen.insert(full).second) {
                AddEntry e;
                e.path = full;
                e.probe = false;
                out.push_back(e);
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void AddPaths(const std::vector<std::wstring>& paths) {
    if (g_running) return;
    if (paths.empty()) return;

    std::unordered_set<std::wstring, WciHash, WciEqual> seen;
    for (size_t i = 0; i < g_items.size(); ++i) seen.insert(g_items[i].path);

    std::vector<AddEntry> entries;
    int folders = 0;
    int skipped = 0;
    for (size_t i = 0; i < paths.size(); ++i) {
        const std::wstring& p = paths[i];
        DWORD attr = GetFileAttributesW(p.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            ++skipped;
            continue;
        }
        if (attr & FILE_ATTRIBUTE_DIRECTORY) {
            ++folders;
            if (g_sourceRoot.empty()) g_sourceRoot = TrimDirPath(p);
            CollectFolderImages(TrimDirPath(p), 0, entries, seen);
        } else {
            if (!IsImageExt(FileNameOf(p))) {
                ++skipped;
                continue;
            }
            if (!seen.insert(p).second) {
                ++skipped;
                continue;
            }
            if (g_sourceRoot.empty()) g_sourceRoot = DirectoryOf(p);
            AddEntry e;
            e.path = p;
            e.probe = true;
            entries.push_back(e);
        }
    }

    if (entries.empty()) {
        if (skipped > 0) {
            SetWindowTextW(g_status, L"未添加照片（已跳过重复、非图片或无法访问的项目）");
        } else {
            SetWindowTextW(g_status, L"未找到可添加的照片");
        }
        return;
    }

    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    int added = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const std::wstring& p = entries[i].path;
        Item it;
        it.path = p;
        it.name = FileNameOf(p);
        if (entries[i].probe) {
            int iw = 0, ih = 0;
            if (ProbeImageSize(p, &iw, &ih)) {
                it.dims = FormatDims(iw, ih);
                it.probedW = iw;
                it.probedH = ih;
                it.readable = true;
                it.status = L"待处理";
                it.kind = 0;
            } else {
                it.dims = L"—";
                it.readable = false;
                it.status = L"无法读取";
                it.kind = 2;
            }
        } else {
            it.dims = L"—";
            it.readable = true;
            it.status = L"待处理";
            it.kind = 0;
        }
        g_items.push_back(it);
        int row = (int)g_items.size() - 1;
        LVITEMW lv;
        ZeroMemory(&lv, sizeof(lv));
        lv.mask = LVIF_TEXT | LVIF_PARAM;
        lv.iItem = row;
        lv.pszText = (LPWSTR)g_items[row].name.c_str();
        lv.lParam = row;
        ListView_InsertItem(g_list, &lv);
        ListView_SetItemText(g_list, row, 1, (LPWSTR)g_items[row].dims.c_str());
        ListView_SetItemText(g_list, row, 2, (LPWSTR)g_items[row].status.c_str());
        ++added;
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, NULL, TRUE);
    if (added > 0) ListView_EnsureVisible(g_list, (int)g_items.size() - 1, FALSE);

    wchar_t msg[256];
    if (folders > 0) {
        wsprintfW(msg, L"已添加 %d 张（%d 个文件夹），共 %d 张", added, folders,
                  (int)g_items.size());
    } else {
        wsprintfW(msg, L"已添加 %d 张，共 %d 张照片", added, (int)g_items.size());
    }
    SetWindowTextW(g_status, msg);
}

static void DeleteSelectedItems() {
    if (g_running) return;
    std::vector<int> sel;
    int i = -1;
    while ((i = ListView_GetNextItem(g_list, i, LVNI_SELECTED)) != -1) sel.push_back(i);
    if (sel.empty()) return;
    for (int k = (int)sel.size() - 1; k >= 0; --k) {
        if (sel[k] >= 0 && sel[k] < (int)g_items.size()) {
            g_items.erase(g_items.begin() + sel[k]);
        }
    }
    if (g_items.empty()) g_sourceRoot.clear();
    RebuildList();
    wchar_t msg[96];
    wsprintfW(msg, L"共 %d 张照片", (int)g_items.size());
    SetWindowTextW(g_status, msg);
}

static void RevealPath(const std::wstring& path) {
    std::wstring cmd = L"/select,\"" + path + L"\"";
    ShellExecuteW(g_hwnd, L"open", L"explorer.exe", cmd.c_str(), NULL, SW_SHOWNORMAL);
}

/* ---------------- settings / folder pickers ---------------- */

static std::wstring DesktopOutputDir() {
    wchar_t p[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY | CSIDL_FLAG_CREATE, NULL,
                                   SHGFP_TYPE_CURRENT, p))) {
        return std::wstring(p) + L"\\证件照输出";
    }
    return L"证件照输出";
}

static bool PickFolder(HWND owner, std::wstring& out) {
    wchar_t buf[MAX_PATH];
    buf[0] = 0;
    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = owner;
    bi.pszDisplayName = buf;
    bi.lpszTitle = L"选择输出目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl == NULL) return false;
    wchar_t path[MAX_PATH];
    path[0] = 0;
    bool ok = SHGetPathFromIDListW(pidl, path) != FALSE;
    CoTaskMemFree(pidl);
    if (ok) out = path;
    return ok;
}

static void ChooseImageFiles() {
    if (g_running) return;
    std::vector<wchar_t> buf(65536);
    buf[0] = 0;
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter =
        L"图片文件\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff\0所有文件\0*.*\0\0";
    ofn.lpstrFile = &buf[0];
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;

    std::vector<std::wstring> files;
    const wchar_t* p = &buf[0];
    std::wstring dir = p;
    p += dir.size() + 1;
    if (*p == 0) {
        files.push_back(dir);
    } else {
        while (*p) {
            std::wstring name = p;
            files.push_back(dir + L"\\" + name);
            p += name.size() + 1;
        }
    }
    AddPaths(files);
}

static void LoadSettings(std::wstring& outDir, DWORD& same, DWORD& preset, DWORD& cw, DWORD& ch) {
    outDir = DesktopOutputDir();
    same = 1;
    preset = 0;
    cw = 295;
    ch = 413;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    DWORD type = 0, size = 0, val = 0;
    size = sizeof(val);
    if (RegQueryValueExW(k, L"SameAsSource", NULL, &type, (LPBYTE)&val, &size) == ERROR_SUCCESS &&
        type == REG_DWORD) {
        same = val ? 1 : 0;
    }
    size = sizeof(val);
    if (RegQueryValueExW(k, L"Preset", NULL, &type, (LPBYTE)&val, &size) == ERROR_SUCCESS &&
        type == REG_DWORD) {
        preset = val;
    }
    size = sizeof(val);
    if (RegQueryValueExW(k, L"CustW", NULL, &type, (LPBYTE)&val, &size) == ERROR_SUCCESS &&
        type == REG_DWORD && val > 0) {
        cw = val;
    }
    size = sizeof(val);
    if (RegQueryValueExW(k, L"CustH", NULL, &type, (LPBYTE)&val, &size) == ERROR_SUCCESS &&
        type == REG_DWORD && val > 0) {
        ch = val;
    }
    wchar_t buf[1024];
    size = sizeof(buf);
    if (RegQueryValueExW(k, L"OutDir", NULL, &type, (LPBYTE)buf, &size) == ERROR_SUCCESS &&
        type == REG_SZ && buf[0]) {
        outDir = buf;
    }
    RegCloseKey(k);
}

static void SaveSettings() {
    HKEY k;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) !=
        ERROR_SUCCESS) {
        return;
    }
    DWORD d = 0;
    bool same = SendMessageW(g_chkSame, BM_GETCHECK, 0, 0) == BST_CHECKED;
    d = same ? 1 : 0;
    RegSetValueExW(k, L"SameAsSource", 0, REG_DWORD, (const BYTE*)&d, sizeof(d));
    if (!same) {
        wchar_t b[1024];
        GetWindowTextW(g_editOut, b, 1024);
        RegSetValueExW(k, L"OutDir", 0, REG_SZ, (const BYTE*)b,
                       (DWORD)((wcslen(b) + 1) * sizeof(wchar_t)));
    }
    d = (DWORD)g_preset;
    RegSetValueExW(k, L"Preset", 0, REG_DWORD, (const BYTE*)&d, sizeof(d));
    wchar_t bw[16], bh[16];
    GetWindowTextW(g_editW, bw, 16);
    GetWindowTextW(g_editH, bh, 16);
    d = (DWORD)_wtoi(bw);
    RegSetValueExW(k, L"CustW", 0, REG_DWORD, (const BYTE*)&d, sizeof(d));
    d = (DWORD)_wtoi(bh);
    RegSetValueExW(k, L"CustH", 0, REG_DWORD, (const BYTE*)&d, sizeof(d));
    RegCloseKey(k);
}

/* ---------------- options state ---------------- */

static void UpdateCustomEdits() {
    bool custom = SendMessageW(g_radios[3], BM_GETCHECK, 0, 0) == BST_CHECKED;
    BOOL en = (custom && !g_running) ? TRUE : FALSE;
    EnableWindow(g_editW, en);
    EnableWindow(g_editH, en);
}

static void UpdateSameState() {
    bool same = SendMessageW(g_chkSame, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (same) {
        if (!g_placeholder) {
            wchar_t b[1024];
            GetWindowTextW(g_editOut, b, 1024);
            if (b[0]) g_savedOutDir = b;
        }
        SetWindowTextW(g_editOut, L"源文件夹\\处理后的照片");
        g_placeholder = true;
    } else {
        SetWindowTextW(g_editOut, g_savedOutDir.c_str());
        g_placeholder = false;
    }
    EnableWindow(g_editOut, (!same && !g_running) ? TRUE : FALSE);
    EnableWindow(g_btnBrowse, (!same && !g_running) ? TRUE : FALSE);
}

static bool GetTargetSize(int* w, int* h, std::wstring* label) {
    int sel = 0;
    for (int i = 0; i < 4; ++i) {
        if (SendMessageW(g_radios[i], BM_GETCHECK, 0, 0) == BST_CHECKED) sel = i;
    }
    g_preset = sel;
    if (sel < 3) {
        *w = kPresets[sel].w;
        *h = kPresets[sel].h;
        *label = kPresets[sel].label;
        return true;
    }
    wchar_t bw[16], bh[16];
    GetWindowTextW(g_editW, bw, 16);
    GetWindowTextW(g_editH, bh, 16);
    int cw = _wtoi(bw);
    int ch = _wtoi(bh);
    if (cw < 1 || ch < 1 || cw > 2000 || ch > 2000) {
        *label = L"自定义";
        return false;
    }
    wchar_t l[64];
    wsprintfW(l, L"%dx%d", cw, ch);
    *label = l;
    *w = cw;
    *h = ch;
    return true;
}

static void SetControlsEnabled(bool en) {
    EnableWindow(g_btnFiles, en ? TRUE : FALSE);
    EnableWindow(g_btnFolder, en ? TRUE : FALSE);
    EnableWindow(g_list, en ? TRUE : FALSE);
    EnableWindow(g_btnClear, en ? TRUE : FALSE);
    for (int i = 0; i < 4; ++i) EnableWindow(g_radios[i], en ? TRUE : FALSE);
    EnableWindow(g_chkSame, en ? TRUE : FALSE);
    UpdateSameState();
    if (!en) {
        EnableWindow(g_editOut, FALSE);
        EnableWindow(g_btnBrowse, FALSE);
    }
    UpdateCustomEdits();
}

/* ---------------- worker ---------------- */

static DWORD WINAPI WorkerProc(LPVOID param) {
    WorkerCtx* ctx = (WorkerCtx*)param;
    for (;;) {
        LONG slot = InterlockedIncrement(&ctx->next) - 1;
        if (slot >= (LONG)ctx->jobs.size()) break;
        if (InterlockedCompareExchange(&g_cancel, 0, 0) == 1) break;

        const Job& job = ctx->jobs[(size_t)slot];
        LONG before = InterlockedCompareExchange(&ctx->done, 0, 0);
        PostMessageW(ctx->hwnd, WM_APP_CURRENT, (WPARAM)job.index, (LPARAM)before);

        PhotoResult r =
            ProcessPhoto(job.src, ctx->outDir, ctx->targetW, ctx->targetH, ctx->label);
        EnterCriticalSection(&g_cs);
        Item& item = g_items[job.index];
        if (r.ok) {
            item.kind = 1;
            item.outW = r.outW;
            item.outH = r.outH;
            if (r.srcW > 0 && r.srcH > 0) {
                item.dims = FormatDims(r.srcW, r.srcH);
                item.probedW = r.srcW;
                item.probedH = r.srcH;
            }
            item.outPath = r.outPath;
            item.status = L"完成";
            item.doneKey = ctx->key;
            InterlockedIncrement(&ctx->ok);
        } else {
            item.kind = 2;
            item.status = r.error;
            InterlockedIncrement(&ctx->fail);
        }
        LeaveCriticalSection(&g_cs);

        LONG after = InterlockedIncrement(&ctx->done);
        PostMessageW(ctx->hwnd, WM_APP_ITEMDONE, (WPARAM)job.index, (LPARAM)after);
    }

    if (InterlockedDecrement(&ctx->active) == 0) {
        int ok = (int)InterlockedCompareExchange(&ctx->ok, 0, 0);
        int fail = (int)InterlockedCompareExchange(&ctx->fail, 0, 0);
        HWND hwnd = ctx->hwnd;
        delete ctx;
        PostMessageW(hwnd, WM_APP_DONE, (WPARAM)ok, (LPARAM)fail);
    }
    return 0;
}

static void FinishRun(int ok, int fail) {
    g_running = false;
    bool cancelled = InterlockedCompareExchange(&g_cancel, 0, 0) == 1;
    SetControlsEnabled(true);
    SetStartButton(false);
    if (!cancelled) SendMessageW(g_progress, PBM_SETPOS, (WPARAM)g_runTotal, 0);

    if (cancelled) {
        EnterCriticalSection(&g_cs);
        for (size_t i = 0; i < g_items.size(); ++i) {
            if (g_items[i].kind == 0) g_items[i].status = L"已取消";
        }
        LeaveCriticalSection(&g_cs);
        for (int i = 0; i < (int)g_items.size(); ++i) SetRowStatus(i);
    }

    wchar_t msg[256];
    if (cancelled) {
        wsprintfW(msg, L"已取消：成功 %d 张，失败 %d 张，跳过 %d 张", ok, fail, g_skipCount);
    } else {
        wsprintfW(msg, L"处理完成：成功 %d 张，失败 %d 张，跳过 %d 张", ok, fail, g_skipCount);
    }
    SetWindowTextW(g_status, msg);

    if (fail > 0 && !cancelled) {
        std::wstring s = L"以下文件未能处理成功：\r\n";
        int cnt = 0;
        EnterCriticalSection(&g_cs);
        for (size_t i = 0; i < g_items.size(); ++i) {
            if (g_items[i].kind == 2) {
                if (cnt < 8) s += L"· " + g_items[i].name + L"：" + g_items[i].status + L"\r\n";
                ++cnt;
            }
        }
        LeaveCriticalSection(&g_cs);
        if (cnt > 8) {
            wchar_t b[64];
            wsprintfW(b, L"…以及另外 %d 个文件\r\n", cnt - 8);
            s += b;
        }
        MessageBoxW(g_hwnd, s.c_str(), L"部分文件未处理成功", MB_ICONWARNING);
    }
}

static void StartProcessing() {
    if (g_running) {
        InterlockedExchange(&g_cancel, 1);
        SetWindowTextW(g_status, L"正在取消…");
        return;
    }
    if (g_items.empty()) {
        MessageBoxW(g_hwnd, L"请先拖入或选择照片。", L"没有照片", MB_ICONINFORMATION);
        return;
    }

    int tw = 0, th = 0;
    std::wstring label;
    if (!GetTargetSize(&tw, &th, &label)) {
        MessageBoxW(g_hwnd, L"自定义像素宽高需为 1–2000 之间的整数。", L"尺寸无效",
                    MB_ICONWARNING);
        return;
    }

    bool same = SendMessageW(g_chkSame, BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring chosen;
    if (!same) {
        wchar_t b[1024];
        GetWindowTextW(g_editOut, b, 1024);
        chosen = b;
        if (chosen.empty()) {
            MessageBoxW(g_hwnd, L"请先选择输出目录。", L"缺少输出目录", MB_ICONWARNING);
            return;
        }
        g_savedOutDir = chosen;
    }

    std::wstring outDir = ResolveOutputDir(same, chosen);
    if (outDir.empty()) {
        MessageBoxW(g_hwnd, L"无法确定输出目录，请先添加照片。", L"输出目录无效",
                    MB_ICONWARNING);
        return;
    }
    if (!EnsureDirectory(outDir)) {
        MessageBoxW(g_hwnd, L"无法创建输出目录，请检查路径与权限。", L"输出目录无效",
                    MB_ICONWARNING);
        return;
    }

    std::wstring key = label + L"|" + FormatDims(tw, th) + L"|" + outDir;

    int pending = 0;
    int skipped = 0;
    EnterCriticalSection(&g_cs);
    for (size_t i = 0; i < g_items.size(); ++i) {
        Item& it = g_items[i];
        bool alreadyDone = it.kind == 1 && it.doneKey == key && !it.outPath.empty() &&
                           FileExistsW(it.outPath);
        if (alreadyDone) {
            ++skipped;
            continue;
        }
        it.kind = 0;
        it.status = L"排队中";
        it.outW = 0;
        it.outH = 0;
        it.outPath.clear();
        ++pending;
    }
    LeaveCriticalSection(&g_cs);

    if (pending == 0) {
        wchar_t msg[192];
        wsprintfW(msg, L"没有需要处理的照片：已完成的 %d 张会自动跳过", skipped);
        SetWindowTextW(g_status, msg);
        return;
    }

    SetWindowTextW(g_status, L"正在读取图片信息…");
    double perJobMB = 96.0;
    for (size_t i = 0; i < g_items.size(); ++i) {
        Item& it = g_items[i];
        if (it.kind != 0) continue;
        if (it.probedW <= 0 || it.probedH <= 0) {
            int iw = 0, ih = 0;
            if (ProbeImageSize(it.path, &iw, &ih)) {
                it.probedW = iw;
                it.probedH = ih;
                it.dims = FormatDims(iw, ih);
            }
        }
        if (it.probedW > 0 && it.probedH > 0) {
            double mb = (double)it.probedW * (double)it.probedH * 10.0 / (1024.0 * 1024.0);
            if (mb > perJobMB) perJobMB = mb;
        }
    }

    for (int i = 0; i < (int)g_items.size(); ++i) SetRowStatus(i);

    WorkerCtx* ctx = new WorkerCtx();
    ctx->hwnd = g_hwnd;
    ctx->outDir = outDir;
    ctx->label = label;
    ctx->key = key;
    ctx->targetW = tw;
    ctx->targetH = th;
    ctx->next = 0;
    ctx->done = 0;
    ctx->active = 0;
    ctx->ok = 0;
    ctx->fail = 0;
    for (size_t i = 0; i < g_items.size(); ++i) {
        if (g_items[i].kind != 0) continue;
        Job job;
        job.index = i;
        job.src = g_items[i].path;
        ctx->jobs.push_back(job);
    }

    InterlockedExchange(&g_cancel, 0);
    g_running = true;
    g_runTotal = pending;
    g_skipCount = skipped;
    SendMessageW(g_progress, PBM_SETRANGE32, 0, (LPARAM)pending);
    SendMessageW(g_progress, PBM_SETPOS, 0, 0);
    SetControlsEnabled(false);
    SetStartButton(true);
    SetWindowTextW(g_status, L"正在处理…");

    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const double budgetMB = 1100.0;
    int byMem = (int)(budgetMB / perJobMB);
    if (byMem < 1) byMem = 1;
    int threads = (int)si.dwNumberOfProcessors;
    if (threads < 2 && pending > 1) threads = 2;
    if (threads > 8) threads = 8;
    if (threads > byMem) threads = byMem;
    if (threads > pending) threads = pending;
    if (threads < 1) threads = 1;

    std::vector<HANDLE> workers;
    workers.reserve((size_t)threads);
    for (int i = 0; i < threads; ++i) {
        HANDLE h = CreateThread(NULL, 0, WorkerProc, ctx, CREATE_SUSPENDED, NULL);
        if (h != NULL) workers.push_back(h);
    }
    if (workers.empty()) {
        delete ctx;
        EnterCriticalSection(&g_cs);
        for (size_t i = 0; i < g_items.size(); ++i) {
            if (g_items[i].kind == 0) {
                g_items[i].kind = 2;
                g_items[i].status = L"无法创建处理线程";
            }
        }
        LeaveCriticalSection(&g_cs);
        FinishRun(0, pending);
        return;
    }
    ctx->active = (LONG)workers.size();
    for (size_t i = 0; i < workers.size(); ++i) {
        ResumeThread(workers[i]);
        CloseHandle(workers[i]);
    }
}

static void OpenOutputDir() {
    bool same = SendMessageW(g_chkSame, BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring chosen;
    if (!same) {
        wchar_t b[1024];
        GetWindowTextW(g_editOut, b, 1024);
        chosen = b;
    }
    std::wstring dir = ResolveOutputDir(same, chosen);
    if (dir.empty()) {
        MessageBoxW(g_hwnd, L"请先选择输出目录或添加照片。", L"提示", MB_ICONINFORMATION);
        return;
    }
    EnsureDirectory(dir);
    ShellExecuteW(g_hwnd, L"open", dir.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

/* ---------------- drag and drop ---------------- */

class FileDropTarget : public IDropTarget {
public:
    FileDropTarget(HWND h) : m_ref(1), m_hwnd(h) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) {
        if (ppv == NULL) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDropTarget)) {
            *ppv = (IDropTarget*)this;
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() { return (ULONG)InterlockedIncrement(&m_ref); }

    ULONG STDMETHODCALLTYPE Release() {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return (ULONG)r;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject*, DWORD, POINTL, DWORD* effect) {
        g_dragHover = true;
        InvalidateRect(g_hwnd, &g_dropRect, FALSE);
        if (effect) *effect = DROPEFFECT_COPY;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) {
        if (effect) *effect = DROPEFFECT_COPY;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() {
        g_dragHover = false;
        InvalidateRect(g_hwnd, &g_dropRect, FALSE);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) {
        g_dragHover = false;
        InvalidateRect(g_hwnd, &g_dropRect, FALSE);
        if (effect) *effect = DROPEFFECT_COPY;
        if (data == NULL) return S_OK;

        FORMATETC fmt;
        fmt.cfFormat = CF_HDROP;
        fmt.ptd = NULL;
        fmt.dwAspect = DVASPECT_CONTENT;
        fmt.lindex = -1;
        fmt.tymed = TYMED_HGLOBAL;

        STGMEDIUM medium;
        if (FAILED(data->GetData(&fmt, &medium))) return S_OK;

        HDROP drop = (HDROP)GlobalLock(medium.hGlobal);
        if (drop != NULL) {
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
            std::vector<std::wstring> files;
            for (UINT i = 0; i < count; ++i) {
                UINT len = DragQueryFileW(drop, i, NULL, 0);
                std::vector<wchar_t> buf(len + 1);
                if (DragQueryFileW(drop, i, &buf[0], len + 1) > 0) {
                    files.push_back(&buf[0]);
                }
            }
            GlobalUnlock(medium.hGlobal);
            AddPaths(files);
        }
        ReleaseStgMedium(&medium);
        return S_OK;
    }

private:
    LONG m_ref;
    HWND m_hwnd;
};

/* ---------------- UI creation ---------------- */

static HWND MakeCtrl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x,
                     int y, int w, int h, int id, HFONT font) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, S(x), S(y), S(w), S(h),
                             parent, (HMENU)(INT_PTR)id, g_inst, NULL);
    if (c != NULL && font != NULL) SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

static void CreateUi(HWND h) {
    g_dropRect.left = S(20);
    g_dropRect.top = S(16);
    g_dropRect.right = S(760);
    g_dropRect.bottom = S(166);

    g_btnFiles = MakeCtrl(h, L"BUTTON", L"选择文件…", BS_OWNERDRAW | WS_TABSTOP, 20, 174, 110, 32,
                          IDC_BTN_FILES, g_fontBtn);
    TrackButton(g_btnFiles, false, false);
    g_btnFolder = MakeCtrl(h, L"BUTTON", L"选择文件夹…", BS_OWNERDRAW | WS_TABSTOP, 138, 174, 124,
                           32, IDC_BTN_FOLDER, g_fontBtn);
    TrackButton(g_btnFolder, false, false);

    MakeCtrl(h, L"STATIC", L"可直接拖入文件夹（自动递归）", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE,
             274, 178, 330, 24, IDC_LBL_HINT, g_font);

    g_list = MakeCtrl(h, WC_LISTVIEWW, L"",
                      LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, 20,
                      214, 740, 196, IDC_LIST, g_font);
    ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(g_list, kCard);
    ListView_SetTextBkColor(g_list, kCard);
    ListView_SetTextColor(g_list, kText);

    LVCOLUMNW col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    col.fmt = LVCFMT_LEFT;
    col.cx = S(378);
    col.pszText = (LPWSTR)L"文件名";
    ListView_InsertColumn(g_list, 0, &col);
    col.cx = S(128);
    col.pszText = (LPWSTR)L"原始尺寸";
    ListView_InsertColumn(g_list, 1, &col);
    col.cx = S(216);
    col.pszText = (LPWSTR)L"状态";
    ListView_InsertColumn(g_list, 2, &col);
    HWND header = ListView_GetHeader(g_list);
    if (header != NULL) SendMessageW(header, WM_SETFONT, (WPARAM)g_fontSmall, TRUE);

    const wchar_t* radioText[4] = {
        L"一寸      25 × 35 mm      295 × 413 px",
        L"二寸      35 × 49 mm      413 × 579 px",
        L"大二寸    35 × 53 mm      413 × 626 px",
        L"自定义",
    };
    int ids[4] = {IDC_RADIO1, IDC_RADIO2, IDC_RADIO3, IDC_RADIO4};
    for (int i = 0; i < 4; ++i) {
        DWORD style = BS_AUTORADIOBUTTON;
        if (i == 0) style |= WS_GROUP | WS_TABSTOP;
        int rw = (i == 3) ? 84 : 300;
        g_radios[i] = MakeCtrl(h, L"BUTTON", radioText[i], style, 36, 452 + i * 26, rw, 24, ids[i],
                               g_font);
    }

    MakeCtrl(h, L"STATIC", L"宽", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, 132, 530, 18, 24,
             IDC_LBL_W, g_font);
    g_editW = MakeCtrl(h, L"EDIT", L"295", WS_BORDER | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL,
                       152, 531, 60, 23, IDC_EDIT_W, g_font);
    SendMessageW(g_editW, EM_SETLIMITTEXT, 4, 0);
    MakeCtrl(h, L"STATIC", L"×", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, 216, 530, 14, 24, IDC_LBL_X,
             g_font);
    g_editH = MakeCtrl(h, L"EDIT", L"413", WS_BORDER | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL,
                       232, 531, 60, 23, IDC_EDIT_H, g_font);
    SendMessageW(g_editH, EM_SETLIMITTEXT, 4, 0);
    MakeCtrl(h, L"STATIC", L"px", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, 296, 530, 24, 24,
             IDC_LBL_PX, g_font);

    MakeCtrl(h, L"STATIC", L"输出目录", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, 20, 578, 64, 28, 0,
             g_font);
    g_editOut = MakeCtrl(h, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 92, 578, 430, 28,
                         IDC_EDIT_OUT, g_font);
    g_btnBrowse = MakeCtrl(h, L"BUTTON", L"浏览…", BS_OWNERDRAW | WS_TABSTOP, 530, 578, 88, 28,
                           IDC_BTN_BROWSE, g_fontBtn);
    TrackButton(g_btnBrowse, false, false);
    g_chkSame = MakeCtrl(h, L"BUTTON", L"存到源文件夹", BS_AUTOCHECKBOX | WS_TABSTOP, 628, 578,
                         136, 28, IDC_CHK_SAME, g_font);

    g_progress = MakeCtrl(h, PROGRESS_CLASSW, L"", 0, 20, 620, 470, 16, IDC_PROGRESS, g_font);
    SendMessageW(g_progress, PBM_SETRANGE32, 0, 100);
    g_status = MakeCtrl(h, L"STATIC", L"就绪 · 拖入照片后点击开始处理",
                        SS_LEFTNOWORDWRAP | SS_CENTERIMAGE | SS_ENDELLIPSIS, 500, 616, 260, 22,
                        IDC_STATUS, g_fontSmall);

    g_btnClear = MakeCtrl(h, L"BUTTON", L"清空列表", BS_OWNERDRAW | WS_TABSTOP, 20, 650, 110, 36,
                          IDC_BTN_CLEAR, g_fontBtn);
    TrackButton(g_btnClear, false, false);
    g_btnOpen = MakeCtrl(h, L"BUTTON", L"打开输出目录", BS_OWNERDRAW | WS_TABSTOP, 480, 650, 140,
                         36, IDC_BTN_OPEN, g_fontBtn);
    TrackButton(g_btnOpen, false, false);
    g_btnStart = MakeCtrl(h, L"BUTTON", L"开始处理", BS_OWNERDRAW | WS_TABSTOP, 630, 650, 130, 36,
                          IDC_BTN_START, g_fontBtn);
    TrackButton(g_btnStart, true, false);

    std::wstring outDir;
    DWORD same = 1, preset = 0, cw = 295, ch = 413;
    LoadSettings(outDir, same, preset, cw, ch);
    g_savedOutDir = outDir;

    g_updating = true;
    wchar_t buf[16];
    wsprintfW(buf, L"%u", (unsigned)cw);
    SetWindowTextW(g_editW, buf);
    wsprintfW(buf, L"%u", (unsigned)ch);
    SetWindowTextW(g_editH, buf);
    SetWindowTextW(g_editOut, outDir.c_str());
    SendMessageW(g_chkSame, BM_SETCHECK, same ? BST_CHECKED : BST_UNCHECKED, 0);
    if (preset > 3) preset = 0;
    SendMessageW(g_radios[preset], BM_SETCHECK, BST_CHECKED, 0);
    g_preset = (int)preset;
    g_updating = false;
    UpdateSameState();
    UpdateCustomEdits();

    DragAcceptFiles(h, TRUE);
    g_dropTarget = new FileDropTarget(h);
    if (g_oleReady) {
        RegisterDragDrop(h, g_dropTarget);
        RegisterDragDrop(g_list, g_dropTarget);
    }
}

/* ---------------- window procedure ---------------- */

static void HandleListNotify(LPARAM lParam, int* handled) {
    NMHDR* nh = (NMHDR*)lParam;
    *handled = 0;
    if (nh->hwndFrom != g_list) return;

    if (nh->code == NM_DBLCLK) {
        int sel = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
        if (sel >= 0 && sel < (int)g_items.size()) RevealPath(g_items[sel].path);
        *handled = 1;
    } else if (nh->code == NM_RCLICK) {
        POINT pt;
        GetCursorPos(&pt);
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"删除选中");
        AppendMenuW(m, MF_STRING, 2, L"打开所在文件夹");
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING, 3, L"清空列表");
        int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd,
                                      NULL);
        DestroyMenu(m);
        if (cmd == 1) {
            DeleteSelectedItems();
        } else if (cmd == 2) {
            int sel = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
            if (sel >= 0 && sel < (int)g_items.size()) RevealPath(g_items[sel].path);
        } else if (cmd == 3) {
            if (!g_running) {
                g_items.clear();
                g_sourceRoot.clear();
                ListView_DeleteAllItems(g_list);
                SetWindowTextW(g_status, L"列表已清空");
            }
        }
        *handled = 1;
    } else if (nh->code == LVN_KEYDOWN) {
        NMLVKEYDOWN* kd = (NMLVKEYDOWN*)lParam;
        if (kd->wVKey == VK_DELETE) {
            DeleteSelectedItems();
            *handled = 1;
        }
    } else if (nh->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lParam;
        if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
            *handled = CDRF_NOTIFYITEMDRAW;
            return;
        }
        if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
            *handled = CDRF_NOTIFYSUBITEMDRAW;
            return;
        }
        if (cd->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
            int idx = (int)cd->nmcd.dwItemSpec;
            cd->clrText = kText;
            if (idx >= 0 && idx < (int)g_items.size()) {
                int kind = g_items[idx].kind;
                if (cd->iSubItem == 2) {
                    cd->clrText = kind == 1 ? kGreen : (kind == 2 ? kDanger : kMuted);
                }
            }
            *handled = CDRF_NEWFONT;
            return;
        }
        *handled = CDRF_DODEFAULT;
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = h;
        CreateUi(h);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        PaintWindow(h);
        return 0;

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
        if (dis->CtlType == ODT_BUTTON) {
            DrawOwnButton(dis);
            return TRUE;
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wParam;
        HWND ctrl = (HWND)lParam;
        SetBkMode(dc, TRANSPARENT);
        int id = GetDlgCtrlID(ctrl);
        if (id == IDC_STATUS || id == IDC_LBL_HINT) {
            SetTextColor(dc, kMuted);
        } else {
            SetTextColor(dc, kText);
        }
        bool onCard = (id == IDC_LBL_W || id == IDC_LBL_X || id == IDC_LBL_PX);
        for (int i = 0; i < 4; ++i) {
            if (ctrl == g_radios[i]) onCard = true;
        }
        return (LRESULT)(onCard ? g_cardBrush : g_bgBrush);
    }

    case WM_CTLCOLORBTN: {
        HDC dc = (HDC)wParam;
        HWND ctrl = (HWND)lParam;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kText);
        bool onCard = false;
        for (int i = 0; i < 4; ++i) {
            if (ctrl == g_radios[i]) onCard = true;
        }
        return (LRESULT)(onCard ? g_cardBrush : g_bgBrush);
    }

    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wParam;
        SetBkColor(dc, kCard);
        SetTextColor(dc, kText);
        return (LRESULT)g_cardBrush;
    }

    case WM_MOUSEMOVE: {
        POINT pt;
        pt.x = GET_X_LPARAM(lParam);
        pt.y = GET_Y_LPARAM(lParam);
        bool inZone = PtInRect(&g_dropRect, pt) != FALSE;
        if (inZone) {
            if (!g_mouseHover) {
                g_mouseHover = true;
                InvalidateRect(h, &g_dropRect, FALSE);
            }
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = h;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
        } else if (g_mouseHover) {
            g_mouseHover = false;
            InvalidateRect(h, &g_dropRect, FALSE);
        }
        break;
    }

    case WM_MOUSELEAVE:
        if (g_mouseHover) {
            g_mouseHover = false;
            InvalidateRect(h, &g_dropRect, FALSE);
        }
        break;

    case WM_DROPFILES: {
        HDROP drop = (HDROP)wParam;
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0);
        std::vector<std::wstring> files;
        for (UINT i = 0; i < count; ++i) {
            UINT len = DragQueryFileW(drop, i, NULL, 0);
            std::vector<wchar_t> buf(len + 1);
            if (DragQueryFileW(drop, i, &buf[0], len + 1) > 0) files.push_back(&buf[0]);
        }
        DragFinish(drop);
        g_dragHover = false;
        InvalidateRect(h, &g_dropRect, FALSE);
        AddPaths(files);
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id >= IDC_RADIO1 && id <= IDC_RADIO4 && code == BN_CLICKED) {
            g_preset = id - IDC_RADIO1;
            UpdateCustomEdits();
            return 0;
        }
        if ((id == IDC_EDIT_W || id == IDC_EDIT_H) && code == EN_SETFOCUS && !g_updating) {
            SendMessageW(g_radios[3], BM_SETCHECK, BST_CHECKED, 0);
            g_preset = 3;
            UpdateCustomEdits();
            return 0;
        }
        switch (id) {
        case IDC_BTN_FILES:
            ChooseImageFiles();
            return 0;
        case IDC_BTN_BROWSE: {
            std::wstring dir;
            if (PickFolder(h, dir)) {
                g_savedOutDir = dir;
                SendMessageW(g_chkSame, BM_SETCHECK, BST_UNCHECKED, 0);
                g_placeholder = false;
                UpdateSameState();
                SetWindowTextW(g_editOut, dir.c_str());
            }
            return 0;
        }
        case IDC_CHK_SAME:
            UpdateSameState();
            return 0;
        case IDC_BTN_CLEAR:
            if (!g_running) {
                g_items.clear();
                g_sourceRoot.clear();
                ListView_DeleteAllItems(g_list);
                SetWindowTextW(g_status, L"列表已清空");
                SendMessageW(g_progress, PBM_SETPOS, 0, 0);
            }
            return 0;
        case IDC_BTN_FOLDER: {
            std::wstring dir;
            if (PickFolder(h, dir)) {
                std::vector<std::wstring> paths;
                paths.push_back(dir);
                AddPaths(paths);
            }
            return 0;
        }
        case IDC_BTN_OPEN:
            OpenOutputDir();
            return 0;
        case IDC_BTN_START:
            StartProcessing();
            return 0;
        }
        break;
    }

    case WM_NOTIFY: {
        int handled = 0;
        HandleListNotify(lParam, &handled);
        if (handled) return handled;
        break;
    }

    case WM_APP_CURRENT: {
        size_t idx = (size_t)wParam;
        int done = (int)lParam;
        EnterCriticalSection(&g_cs);
        std::wstring name = (idx < g_items.size()) ? g_items[idx].name : L"";
        LeaveCriticalSection(&g_cs);
        wchar_t msg[320];
        wsprintfW(msg, L"正在处理 %d/%d：%s", done + 1, g_runTotal, name.c_str());
        SetWindowTextW(g_status, msg);
        SendMessageW(g_progress, PBM_SETPOS, (WPARAM)done, 0);
        return 0;
    }

    case WM_APP_ITEMDONE: {
        int row = (int)wParam;
        SetRowStatus(row);
        int done = (int)lParam;
        if (done > 0) SendMessageW(g_progress, PBM_SETPOS, (WPARAM)done, 0);
        return 0;
    }

    case WM_APP_DONE:
        FinishRun((int)wParam, (int)lParam);
        return 0;

    case WM_CLOSE:
        SaveSettings();
        if (g_running) InterlockedExchange(&g_cancel, 1);
        DestroyWindow(h);
        return 0;

    case WM_DESTROY:
        if (g_dropTarget != NULL) {
            RevokeDragDrop(h);
            if (g_list != NULL) RevokeDragDrop(g_list);
            g_dropTarget->Release();
            g_dropTarget = NULL;
        }
        DragAcceptFiles(h, FALSE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wParam, lParam);
}

/* ---------------- entry ---------------- */

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    g_inst = hInstance;

    HDC screen = GetDC(NULL);
    if (screen != NULL) {
        g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(NULL, screen);
    }
    if (g_dpi < 72) g_dpi = 96;

    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int availH = work.bottom - work.top;
    int availW = work.right - work.left;
    int needH = MulDiv(700, g_dpi, 96) + MulDiv(56, g_dpi, 96);
    if (needH > availH && needH > 0) {
        int nd = MulDiv(g_dpi, availH, needH);
        if (nd < 64) nd = 64;
        g_dpi = nd;
    }
    int needW = MulDiv(780, g_dpi, 96) + MulDiv(20, g_dpi, 96);
    if (needW > availW && needW > 0) {
        int nd = MulDiv(g_dpi, availW, needW);
        if (nd < 64) nd = 64;
        g_dpi = nd;
    }

    if (OleInitialize(NULL) == S_OK) g_oleReady = true;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icc);

    if (!PhotoInit()) {
        MessageBoxW(NULL, L"GDI+ 初始化失败，无法运行。", L"错误", MB_ICONERROR);
        if (g_oleReady) OleUninitialize();
        return 1;
    }

    g_bgBrush = CreateSolidBrush(kBg);
    g_cardBrush = CreateSolidBrush(kCard);
    InitializeCriticalSection(&g_cs);
    InitFonts();

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = g_bgBrush;
    wc.lpszClassName = L"PhotoSizeToolWnd";
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);

    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = MulDiv(780, g_dpi, 96);
    rc.bottom = MulDiv(700, g_dpi, 96);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&rc, style, FALSE, WS_EX_CONTROLPARENT);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;
    int x = work.left + (availW - ww) / 2;
    int y = work.top + (availH - wh) / 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;

    HWND hwnd = CreateWindowExW(WS_EX_CONTROLPARENT | WS_EX_APPWINDOW, L"PhotoSizeToolWnd",
                                kAppName, style, x, y, ww, wh, NULL, NULL, hInstance, NULL);
    if (hwnd == NULL) {
        MessageBoxW(NULL, L"窗口创建失败。", L"错误", MB_ICONERROR);
        PhotoShutdown();
        if (g_oleReady) OleUninitialize();
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL) {
        std::vector<std::wstring> files;
        for (int i = 1; i < argc; ++i) files.push_back(argv[i]);
        LocalFree(argv);
        if (!files.empty()) AddPaths(files);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    DeleteCriticalSection(&g_cs);
    if (g_font) DeleteObject(g_font);
    if (g_fontBold) DeleteObject(g_fontBold);
    if (g_fontSmall) DeleteObject(g_fontSmall);
    if (g_fontTitle) DeleteObject(g_fontTitle);
    if (g_fontDropTitle) DeleteObject(g_fontDropTitle);
    if (g_fontBtn) DeleteObject(g_fontBtn);
    if (g_bgBrush) DeleteObject(g_bgBrush);
    if (g_cardBrush) DeleteObject(g_cardBrush);
    PhotoShutdown();
    if (g_oleReady) OleUninitialize();
    return 0;
}
