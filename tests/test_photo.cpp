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

static void Check(bool cond, const char* what) {
    if (cond) {
        std::printf("PASS  %s\n", what);
    } else {
        std::printf("FAIL  %s\n", what);
        ++g_fail;
    }
}

static std::wstring TempDir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"TEMP", buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".";
    return std::wstring(buf) + L"\\phototest";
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

static bool SavePng(Bitmap* bmp, const std::wstring& path) {
    CLSID clsid;
    if (!FindEncoderClsid(L"image/png", &clsid)) return false;
    return bmp->Save(path.c_str(), &clsid, NULL) == Ok;
}

static bool SameColor(Color a, Color b, int tol) {
    return abs((int)a.GetR() - (int)b.GetR()) <= tol &&
           abs((int)a.GetG() - (int)b.GetG()) <= tol &&
           abs((int)a.GetB() - (int)b.GetB()) <= tol;
}

static Color Pixel(Bitmap* bmp, int x, int y) {
    Color c;
    bmp->GetPixel(x, y, &c);
    return c;
}

static bool CheckOutput(const std::wstring& path, int w, int h, double dpi) {
    Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Ok) return false;
    bool dims = ((int)bmp.GetWidth() == w) && ((int)bmp.GetHeight() == h);
    bool res = abs(bmp.GetHorizontalResolution() - dpi) < 0.6 &&
               abs(bmp.GetVerticalResolution() - dpi) < 0.6;
    if (!dims)
        std::printf("      got %dx%d, want %dx%d\n", (int)bmp.GetWidth(), (int)bmp.GetHeight(),
                    w, h);
    if (!res)
        std::printf("      got dpi %.2f x %.2f, want %.1f\n", bmp.GetHorizontalResolution(),
                    bmp.GetVerticalResolution(), dpi);
    return dims && res;
}

int main() {
    GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &gsi, NULL) != Ok) {
        std::printf("FAIL  GdiplusStartup\n");
        return 2;
    }
    if (!PhotoInit()) {
        std::printf("FAIL  PhotoInit\n");
        return 2;
    }

    std::wstring root = TempDir();
    EnsureDirectory(root + L"\\src");
    EnsureDirectory(root + L"\\out");
    std::wstring src = root + L"\\src";

    const std::wstring big = src + L"\\big 4000x3000.jpg";
    {
        Bitmap bmp(4000, 3000, PixelFormat24bppRGB);
        Graphics g(&bmp);
        g.Clear(Color(200, 200, 200));
        SolidBrush red(Color(220, 20, 20));
        SolidBrush green(Color(20, 180, 40));
        SolidBrush blue(Color(30, 40, 200));
        g.FillRectangle(&red, 1750, 1250, 500, 500);
        g.FillRectangle(&green, 0, 0, 4000, 80);
        g.FillRectangle(&blue, 0, 2920, 4000, 80);
        Check(SaveJpeg(&bmp, big), "create 4000x3000 source");
    }

    const std::wstring portrait = src + L"\\portrait 1200x1600.png";
    {
        Bitmap bmp(1200, 1600, PixelFormat24bppRGB);
        Graphics g(&bmp);
        g.Clear(Color(240, 240, 240));
        SolidBrush red(Color(220, 20, 20));
        g.FillRectangle(&red, 550, 750, 100, 100);
        Check(SavePng(&bmp, portrait), "create 1200x1600 png source");
    }

    const std::wstring small = src + L"\\small 120x150.jpg";
    {
        Bitmap bmp(120, 150, PixelFormat24bppRGB);
        Graphics g(&bmp);
        g.Clear(Color(255, 255, 255));
        SolidBrush red(Color(220, 20, 20));
        g.FillRectangle(&red, 0, 0, 60, 75);
        Check(SaveJpeg(&bmp, small), "create small source");
    }

    const std::wstring exifFile = src + L"\\exif rot6.jpg";
    {
        Bitmap bmp(400, 300, PixelFormat24bppRGB);
        Graphics g(&bmp);
        g.Clear(Color(255, 255, 255));
        SolidBrush yellow(Color(255, 235, 0));
        g.FillRectangle(&yellow, 0, 0, 200, 150);
        PropertyItem item;
        ZeroMemory(&item, sizeof(item));
        SHORT orient = 6;
        item.id = 0x0112;
        item.type = 3;
        item.length = sizeof(SHORT);
        item.value = &orient;
        bmp.SetPropertyItem(&item);
        Check(SaveJpeg(&bmp, exifFile), "create EXIF orientation=6 source");
    }

    const std::wstring bad = src + L"\\notanimage.jpg";
    {
        FILE* f = _wfopen(bad.c_str(), L"wb");
        if (f) {
            fputs("this is not an image", f);
            fclose(f);
        }
    }

    std::wstring out = root + L"\\out";
    int w = 0, h = 0;
    Check(ProbeImageSize(big, &w, &h) && w == 4000 && h == 3000, "probe reports 4000x3000");

    PhotoResult r1 = ProcessPhoto(big, out, 295, 413, L"1寸");
    Check(r1.ok, "process 1cun");
    Check(r1.ok && CheckOutput(r1.outPath, 295, 413, 300.0), "1cun dims + 300dpi");
    if (r1.ok) {
        Bitmap bmp(r1.outPath.c_str());
        Check(SameColor(Pixel(&bmp, 147, 206), Color(220, 20, 20), 45),
              "1cun center pixel comes from source center");
        Check(SameColor(Pixel(&bmp, 5, 206), Color(200, 200, 200), 45),
              "1cun left edge cropped from side (center crop)");
        Check(SameColor(Pixel(&bmp, 147, 2), Color(20, 180, 40), 60),
              "1cun top edge keeps source top (no vertical flip)");
        Check(SameColor(Pixel(&bmp, 147, 410), Color(30, 40, 200), 60),
              "1cun bottom edge keeps source bottom");
    }

    PhotoResult r2 = ProcessPhoto(big, out, 413, 579, L"2寸");
    Check(r2.ok && CheckOutput(r2.outPath, 413, 579, 300.0), "2cun dims + 300dpi");

    PhotoResult r3 = ProcessPhoto(big, out, 413, 626, L"大2寸");
    Check(r3.ok && CheckOutput(r3.outPath, 413, 626, 300.0), "big 2cun dims + 300dpi");

    PhotoResult r4 = ProcessPhoto(big, out, 300, 300, L"自定义");
    Check(r4.ok && CheckOutput(r4.outPath, 300, 300, 300.0), "custom 300x300");

    PhotoResult r5 = ProcessPhoto(portrait, out, 295, 413, L"1寸");
    Check(r5.ok && CheckOutput(r5.outPath, 295, 413, 300.0), "portrait PNG -> 1cun");

    PhotoResult r6 = ProcessPhoto(small, out, 295, 413, L"1寸");
    Check(r6.ok && CheckOutput(r6.outPath, 295, 413, 300.0), "small image upscaled to 1cun");

    PhotoResult r7 = ProcessPhoto(exifFile, out, 295, 413, L"1寸");
    Check(r7.ok && CheckOutput(r7.outPath, 295, 413, 300.0), "EXIF rotated image -> 1cun");
    if (r7.ok) {
        Bitmap bmp(r7.outPath.c_str());
        Check(SameColor(Pixel(&bmp, 290, 5), Color(255, 235, 0), 60),
              "EXIF rotation applied (yellow quadrant at top-right)");
        Check(!SameColor(Pixel(&bmp, 5, 5), Color(255, 235, 0), 60),
              "EXIF rotation applied (top-left is not yellow)");
    }

    PhotoResult r8 = ProcessPhoto(big, out, 295, 413, L"1寸");
    std::wstring expectDup = out + L"\\big 4000x3000_1寸(2).jpg";
    Check(r8.ok && FileExistsW(expectDup), "duplicate output name gets (2)");

    std::wstring cn = root + L"\\证件照 测试\\输出 目录";
    PhotoResult r9 = ProcessPhoto(big, cn, 295, 413, L"1寸");
    Check(r9.ok && FileExistsW(r9.outPath), "chinese + spaces output path");

    PhotoResult r10 = ProcessPhoto(bad, out, 295, 413, L"1寸");
    Check(!r10.ok && !r10.error.empty(), "invalid image rejected with message");

    std::printf("---- %s (failures: %d) ----\n", g_fail == 0 ? "ALL PASS" : "FAILED", g_fail);

    PhotoShutdown();
    GdiplusShutdown(token);
    return g_fail == 0 ? 0 : 1;
}
