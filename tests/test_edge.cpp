#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/photo.h"

using namespace Gdiplus;

static int g_fail = 0;

static std::wstring TempDir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"TEMP", buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".";
    std::wstring d = std::wstring(buf) + L"\\photoedge";
    return d;
}

static bool FindEncoderClsid(const wchar_t* mime, CLSID* clsid) {
    UINT num = 0, size = 0;
    GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    ImageCodecInfo* info = (ImageCodecInfo*)&buf[0];
    GetImageEncoders(num, size, info);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, mime) == 0) {
            *clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

static bool SaveJpeg(Bitmap* bmp, const std::wstring& path) {
    CLSID clsid;
    if (!FindEncoderClsid(L"image/jpeg", &clsid)) return false;
    EncoderParameters ep;
    ep.Count = 1;
    LONG q = 95;
    ep.Parameter[0].Guid = EncoderQuality;
    ep.Parameter[0].Type = EncoderParameterValueTypeLong;
    ep.Parameter[0].NumberOfValues = 1;
    ep.Parameter[0].Value = &q;
    return bmp->Save(path.c_str(), &clsid, &ep) == Ok;
}

static void ScanBorder(const std::wstring& path, int w, int h, const char* tag) {
    Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Ok) {
        std::printf("FAIL  %s: cannot open output\n", tag);
        ++g_fail;
        return;
    }
    const int tol = 12;
    int bad = 0;
    int maxDev = 0;
    Color ref;
    bmp.GetPixel(w / 2, h / 2, &ref);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int dx = std::min(x, w - 1 - x);
            int dy = std::min(y, h - 1 - y);
            if (std::min(dx, dy) > 2) continue;
            Color c;
            bmp.GetPixel(x, y, &c);
            int dev = std::max(std::max(abs((int)c.GetR() - (int)ref.GetR()),
                                        abs((int)c.GetG() - (int)ref.GetG())),
                               abs((int)c.GetB() - (int)ref.GetB()));
            if (dev > maxDev) maxDev = dev;
            if (dev > tol) ++bad;
        }
    }
    int borderPixels = 2 * w + 2 * h - 4;
    std::printf("%s: %dx%d center=%d,%d,%d maxDev=%d bad=%d/%d %s\n", tag, w, h, ref.GetR(),
                ref.GetG(), ref.GetB(), maxDev, bad, borderPixels, bad == 0 ? "PASS" : "EDGE-HALO");
    if (bad != 0) ++g_fail;
}

int main() {
    GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    GdiplusStartup(&token, &gsi, NULL);
    if (!PhotoInit()) return 2;

    std::wstring root = TempDir();
    EnsureDirectory(root);
    std::wstring src = root + L"\\solid.jpg";
    {
        Bitmap bmp(4000, 3000, PixelFormat24bppRGB);
        Graphics g(&bmp);
        SolidBrush brush(Color(30, 90, 200));
        g.FillRectangle(&brush, 0, 0, 4000, 3000);
        if (!SaveJpeg(&bmp, src)) {
            std::printf("FAIL  create source\n");
            return 2;
        }
    }

    std::wstring smallSrc = root + L"\\small.jpg";
    {
        Bitmap bmp(120, 150, PixelFormat24bppRGB);
        Graphics g(&bmp);
        SolidBrush brush(Color(30, 90, 200));
        g.FillRectangle(&brush, 0, 0, 120, 150);
        SaveJpeg(&bmp, smallSrc);
    }
    std::wstring portraitSrc = root + L"\\portrait.jpg";
    {
        Bitmap bmp(1200, 1600, PixelFormat24bppRGB);
        Graphics g(&bmp);
        SolidBrush brush(Color(30, 90, 200));
        g.FillRectangle(&brush, 0, 0, 1200, 1600);
        SaveJpeg(&bmp, portraitSrc);
    }

    std::wstring out = root + L"\\out";
    EnsureDirectory(out);

    struct Case {
        int w, h;
        const char* tag;
    } cases[] = {{295, 413, "1cun"}, {413, 579, "2cun"}, {413, 626, "big2cun"}, {200, 200, "square"}};

    for (int i = 0; i < 4; ++i) {
        PhotoResult r = ProcessPhoto(src, out, cases[i].w, cases[i].h, L"edge");
        if (!r.ok) {
            std::printf("FAIL  process %s: %ls\n", cases[i].tag, r.error.c_str());
            ++g_fail;
            continue;
        }
        ScanBorder(r.outPath, cases[i].w, cases[i].h, cases[i].tag);
    }

    {
        PhotoResult r = ProcessPhoto(smallSrc, out, 295, 413, L"edgeup");
        if (r.ok) ScanBorder(r.outPath, 295, 413, "upscale-small");
        else ++g_fail;
    }
    {
        PhotoResult r = ProcessPhoto(portraitSrc, out, 295, 413, L"edgeport");
        if (r.ok) ScanBorder(r.outPath, 295, 413, "portrait-crop");
        else ++g_fail;
    }

    std::printf("---- %s (failures: %d) ----\n", g_fail == 0 ? "ALL PASS" : "FAILED", g_fail);
    PhotoShutdown();
    GdiplusShutdown(token);
    return g_fail == 0 ? 0 : 1;
}
