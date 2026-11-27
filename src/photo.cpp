#include "photo.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <objidl.h>
#include <gdiplus.h>

using namespace Gdiplus;

static ULONG_PTR g_token = 0;
static bool g_gdiplus = false;
static bool g_haveJpeg = false;
static CLSID g_jpegClsid;

static bool FileExistsWImpl(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool FileExistsW(const std::wstring& path) {
    return FileExistsWImpl(path);
}

std::wstring FileNameOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? path : path.substr(p + 1);
}

std::wstring DirectoryOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    if (p == std::wstring::npos) return L".";
    if (p == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, p);
}

std::wstring StripExtension(const std::wstring& name) {
    size_t p = name.find_last_of(L'.');
    if (p == std::wstring::npos || p == 0) return name;
    return name.substr(0, p);
}

bool EnsureDirectory(const std::wstring& dir) {
    if (dir.empty()) return false;
    if (FileExistsWImpl(dir)) return true;

    std::wstring p = dir;
    while (p.size() > 3 && (p[p.size() - 1] == L'\\' || p[p.size() - 1] == L'/')) {
        p.erase(p.size() - 1);
    }
    if (p.empty()) return false;

    size_t start = 0;
    if (p.size() >= 2 && p[1] == L':') {
        start = 3;
    } else if (p.size() >= 2 && (p[0] == L'\\' || p[0] == L'/') &&
               (p[1] == L'\\' || p[1] == L'/')) {
        size_t a = p.find_first_of(L"\\/", 2);
        if (a == std::wstring::npos) {
            CreateDirectoryW(p.c_str(), NULL);
            return GetLastError() == ERROR_ALREADY_EXISTS || FileExistsWImpl(p);
        }
        size_t b = p.find_first_of(L"\\/", a + 1);
        start = (b == std::wstring::npos) ? p.size() : b + 1;
    }

    for (size_t i = start; i < p.size(); ++i) {
        if (p[i] == L'\\' || p[i] == L'/') {
            if (i > 0) {
                std::wstring sub = p.substr(0, i);
                CreateDirectoryW(sub.c_str(), NULL);
            }
        }
    }
    if (CreateDirectoryW(p.c_str(), NULL)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS || FileExistsWImpl(p);
}

static bool FindEncoder(const WCHAR* mime, CLSID* clsid) {
    UINT num = 0, size = 0;
    if (GetImageEncodersSize(&num, &size) != Ok || size == 0) return false;
    std::vector<BYTE> buf(size);
    ImageCodecInfo* info = (ImageCodecInfo*)&buf[0];
    if (GetImageEncoders(num, size, info) != Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, mime) == 0) {
            *clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

bool PhotoInit() {
    GdiplusStartupInput input;
    g_gdiplus = (GdiplusStartup(&g_token, &input, NULL) == Ok);
    if (!g_gdiplus) return false;
    g_haveJpeg = FindEncoder(L"image/jpeg", &g_jpegClsid);
    return g_haveJpeg;
}

void PhotoShutdown() {
    if (g_gdiplus) {
        GdiplusShutdown(g_token);
        g_gdiplus = false;
    }
}

static UINT ReadOrientation(Bitmap* bmp) {
    UINT sz = bmp->GetPropertyItemSize(0x0112);
    if (sz == 0) return 1;
    std::vector<BYTE> buf(sz);
    PropertyItem* item = (PropertyItem*)&buf[0];
    if (bmp->GetPropertyItem(0x0112, sz, item) != Ok) return 1;
    if (item->type != 3 || item->length < 2 || item->value == NULL) return 1;
    SHORT v = *(SHORT*)item->value;
    if (v < 1 || v > 8) return 1;
    return (UINT)v;
}

static RotateFlipType OrientationToRotateFlip(UINT o) {
    switch (o) {
    case 2: return RotateNoneFlipX;
    case 3: return Rotate180FlipNone;
    case 4: return RotateNoneFlipY;
    case 5: return Rotate90FlipX;
    case 6: return Rotate90FlipNone;
    case 7: return Rotate270FlipX;
    case 8: return Rotate270FlipNone;
    default: return RotateNoneFlipNone;
    }
}

static Bitmap* LoadOriented(const std::wstring& path, std::wstring* err) {
    Bitmap* raw = Bitmap::FromFile(path.c_str(), FALSE);
    if (raw == NULL) {
        *err = L"无法打开图片";
        return NULL;
    }
    if (raw->GetLastStatus() != Ok) {
        delete raw;
        *err = L"无法打开图片";
        return NULL;
    }
    int w = (int)raw->GetWidth();
    int h = (int)raw->GetHeight();
    if (w <= 0 || h <= 0 || w > 20000 || h > 20000 ||
        (double)w * (double)h > 90000000.0) {
        delete raw;
        *err = L"图片分辨率过高";
        return NULL;
    }

    UINT orient = ReadOrientation(raw);
    if (orient == 1) return raw;

    Bitmap* img = new Bitmap(w, h, PixelFormat32bppARGB);
    if (img == NULL || img->GetLastStatus() != Ok) {
        delete img;
        delete raw;
        *err = L"内存不足";
        return NULL;
    }
    {
        Graphics g(img);
        g.SetCompositingMode(CompositingModeSourceCopy);
        g.DrawImage(raw, Rect(0, 0, w, h), 0, 0, w, h, UnitPixel);
    }

    delete raw;

    RotateFlipType rt = OrientationToRotateFlip(orient);
    if (rt != RotateNoneFlipNone) {
        img->RotateFlip(rt);
        if (img->GetLastStatus() != Ok) {
            delete img;
            *err = L"图片旋转失败";
            return NULL;
        }
    }
    return img;
}

bool ProbeImageSize(const std::wstring& path, int* w, int* h) {
    if (!g_gdiplus) return false;
    Bitmap* bmp = Bitmap::FromFile(path.c_str(), FALSE);
    if (bmp == NULL) return false;
    if (bmp->GetLastStatus() != Ok) {
        delete bmp;
        return false;
    }
    int iw = (int)bmp->GetWidth();
    int ih = (int)bmp->GetHeight();
    UINT orient = ReadOrientation(bmp);
    delete bmp;
    if (iw <= 0 || ih <= 0) return false;
    if (orient >= 5) std::swap(iw, ih);
    *w = iw;
    *h = ih;
    return true;
}

static Bitmap* MakePadded(Bitmap* src, int pad) {
    int w = (int)src->GetWidth();
    int h = (int)src->GetHeight();
    if (pad < 1) pad = 1;
    Bitmap* out = new Bitmap(w + pad * 2, h + pad * 2, PixelFormat32bppARGB);
    if (out == NULL || out->GetLastStatus() != Ok) {
        delete out;
        return NULL;
    }
    Graphics g(out);
    g.SetCompositingMode(CompositingModeSourceCopy);
    g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.DrawImage(src, Rect(pad, pad, w, h), 0, 0, w, h, UnitPixel);
    g.DrawImage(src, Rect(0, pad, pad, h), 0, 0, 1, h, UnitPixel);
    g.DrawImage(src, Rect(pad + w, pad, pad, h), w - 1, 0, 1, h, UnitPixel);
    g.DrawImage(src, Rect(pad, 0, w, pad), 0, 0, w, 1, UnitPixel);
    g.DrawImage(src, Rect(pad, pad + h, w, pad), 0, h - 1, w, 1, UnitPixel);
    g.DrawImage(src, Rect(0, 0, pad, pad), 0, 0, 1, 1, UnitPixel);
    g.DrawImage(src, Rect(pad + w, 0, pad, pad), w - 1, 0, 1, 1, UnitPixel);
    g.DrawImage(src, Rect(0, pad + h, pad, pad), 0, h - 1, 1, 1, UnitPixel);
    g.DrawImage(src, Rect(pad + w, pad + h, pad, pad), w - 1, h - 1, 1, 1, UnitPixel);
    return out;
}

static bool ScalePadded(Bitmap* src, int tw, int th, InterpolationMode mode, bool exact,
                        Bitmap** out) {
    const int pad = 4;
    Bitmap* padded = MakePadded(src, pad);
    if (padded == NULL) return false;
    Bitmap* dst = new Bitmap(tw, th, PixelFormat32bppARGB);
    if (dst == NULL || dst->GetLastStatus() != Ok) {
        delete dst;
        delete padded;
        return false;
    }
    {
        Graphics g(dst);
        g.SetCompositingMode(CompositingModeSourceCopy);
        g.SetInterpolationMode(mode);
        g.SetPixelOffsetMode(exact ? PixelOffsetModeHalf : PixelOffsetModeHighQuality);
        ImageAttributes attr;
        attr.SetWrapMode(WrapModeClamp);
        g.DrawImage(padded, Rect(0, 0, tw, th), pad, pad, (int)src->GetWidth(),
                    (int)src->GetHeight(), UnitPixel, &attr);
    }
    delete padded;
    *out = dst;
    return true;
}
static void ComputeCropRect(int sw, int sh, int tw, int th, int* cx, int* cy, int* cw,
                            int* ch) {
    double targetRatio = (double)tw / (double)th;
    double srcRatio = (double)sw / (double)sh;
    if (srcRatio > targetRatio) {
        *ch = sh;
        *cw = (int)((double)sh * targetRatio + 0.5);
        if (*cw < 1) *cw = 1;
        if (*cw > sw) *cw = sw;
        *cx = (sw - *cw) / 2;
        *cy = 0;
    } else {
        *cw = sw;
        *ch = (int)((double)sw / targetRatio + 0.5);
        if (*ch < 1) *ch = 1;
        if (*ch > sh) *ch = sh;
        *cx = 0;
        *cy = (sh - *ch) / 2;
    }
}

static bool ResampleAreaBox(Bitmap* src, int cx, int cy, int cw, int ch, Bitmap* dst, int tw,
                            int th) {
    PixelFormat pf = src->GetPixelFormat();
    Bitmap* work = src;
    Bitmap* converted = NULL;
    if (pf != PixelFormat24bppRGB && pf != PixelFormat32bppARGB) {
        int w = (int)src->GetWidth();
        int h = (int)src->GetHeight();
        converted = new Bitmap(w, h, PixelFormat32bppARGB);
        if (converted == NULL || converted->GetLastStatus() != Ok) {
            delete converted;
            return false;
        }
        {
            Graphics g(converted);
            g.SetCompositingMode(CompositingModeSourceCopy);
            g.DrawImage(src, Rect(0, 0, w, h), 0, 0, w, h, UnitPixel);
        }
        work = converted;
        pf = PixelFormat32bppARGB;
    }

    BitmapData sd;
    ZeroMemory(&sd, sizeof(sd));
    Rect srcRect(0, 0, (INT)work->GetWidth(), (INT)work->GetHeight());
    if (work->LockBits(&srcRect, ImageLockModeRead, pf, &sd) != Ok) {
        delete converted;
        return false;
    }

    BitmapData dd;
    ZeroMemory(&dd, sizeof(dd));
    Rect dstRect(0, 0, tw, th);
    if (dst->LockBits(&dstRect, ImageLockModeWrite, PixelFormat24bppRGB, &dd) != Ok) {
        work->UnlockBits(&sd);
        delete converted;
        return false;
    }

    const int bpp = (pf == PixelFormat32bppARGB) ? 4 : 3;
    const BYTE* sbase = (const BYTE*)sd.Scan0;
    const int sstride = sd.Stride;
    BYTE* dbase = (BYTE*)dd.Scan0;
    const int dstride = dd.Stride;
    for (int y = 0; y < th; ++y) {
        double fy0 = (double)cy + (double)y * (double)ch / (double)th;
        double fy1 = (double)cy + (double)(y + 1) * (double)ch / (double)th;
        int iy0 = (int)std::floor(fy0);
        int iy1 = (int)std::ceil(fy1);
        if (iy0 < cy) iy0 = cy;
        if (iy1 > cy + ch) iy1 = cy + ch;
        BYTE* drow = dbase + (size_t)y * dstride;
        for (int x = 0; x < tw; ++x) {
            double fx0 = (double)cx + (double)x * (double)cw / (double)tw;
            double fx1 = (double)cx + (double)(x + 1) * (double)cw / (double)tw;
            int ix0 = (int)std::floor(fx0);
            int ix1 = (int)std::ceil(fx1);
            if (ix0 < cx) ix0 = cx;
            if (ix1 > cx + cw) ix1 = cx + cw;

            double sr = 0.0, sg = 0.0, sb = 0.0, sa = 0.0, wsum = 0.0;
            for (int sy = iy0; sy < iy1; ++sy) {
                double wy;
                if (iy1 - iy0 == 1) {
                    wy = fy1 - fy0;
                } else if (sy == iy0) {
                    wy = std::min(fy1, (double)sy + 1.0) - fy0;
                } else if (sy == iy1 - 1) {
                    wy = fy1 - std::max(fy0, (double)sy);
                } else {
                    wy = 1.0;
                }
                const BYTE* row = sbase + (size_t)sy * sstride;
                for (int sx = ix0; sx < ix1; ++sx) {
                    double wx;
                    if (ix1 - ix0 == 1) {
                        wx = fx1 - fx0;
                    } else if (sx == ix0) {
                        wx = std::min(fx1, (double)sx + 1.0) - fx0;
                    } else if (sx == ix1 - 1) {
                        wx = fx1 - std::max(fx0, (double)sx);
                    } else {
                        wx = 1.0;
                    }
                    double w = wx * wy;
                    wsum += w;
                    const BYTE* p = row + (size_t)sx * bpp;
                    if (bpp == 4) {
                        double a = (double)p[3];
                        sa += a * w;
                        sr += (double)p[2] * a * w;
                        sg += (double)p[1] * a * w;
                        sb += (double)p[0] * a * w;
                    } else {
                        sb += (double)p[0] * w;
                        sg += (double)p[1] * w;
                        sr += (double)p[2] * w;
                    }
                }
            }
            if (wsum < 1e-9) wsum = 1.0;
            double rr, gg, bb;
            if (bpp == 4) {
                rr = (sr + (wsum - sa) * 255.0) / wsum;
                gg = (sg + (wsum - sa) * 255.0) / wsum;
                bb = (sb + (wsum - sa) * 255.0) / wsum;
            } else {
                rr = sr / wsum;
                gg = sg / wsum;
                bb = sb / wsum;
            }
            int ir = (int)(rr + 0.5);
            int ig = (int)(gg + 0.5);
            int ib = (int)(bb + 0.5);
            if (ir < 0) ir = 0;
            if (ir > 255) ir = 255;
            if (ig < 0) ig = 0;
            if (ig > 255) ig = 255;
            if (ib < 0) ib = 0;
            if (ib > 255) ib = 255;
            BYTE* dp = drow + (size_t)x * 3;
            dp[0] = (BYTE)ib;
            dp[1] = (BYTE)ig;
            dp[2] = (BYTE)ir;
        }
    }

    dst->UnlockBits(&dd);
    work->UnlockBits(&sd);
    delete converted;
    return true;
}

static bool DoResize(Bitmap* img, int tw, int th, Bitmap** outBmp, std::wstring* err) {
    int sw = (int)img->GetWidth();
    int sh = (int)img->GetHeight();

    double targetRatio = (double)tw / (double)th;
    double srcRatio = (double)sw / (double)sh;

    int cw, ch, cx, cy;
    if (srcRatio > targetRatio) {
        ch = sh;
        cw = (int)((double)sh * targetRatio + 0.5);
        if (cw < 1) cw = 1;
        if (cw > sw) cw = sw;
        cx = (sw - cw) / 2;
        cy = 0;
    } else {
        cw = sw;
        ch = (int)((double)sw / targetRatio + 0.5);
        if (ch < 1) ch = 1;
        if (ch > sh) ch = sh;
        cx = 0;
        cy = (sh - ch) / 2;
    }

    Bitmap* cur = img;
    Bitmap* owned = NULL;

    if (cw != sw || ch != sh) {
        Bitmap* c = new Bitmap(cw, ch, PixelFormat32bppARGB);
        if (c == NULL || c->GetLastStatus() != Ok) {
            delete c;
            *err = L"内存不足";
            return false;
        }
        Graphics g(c);
        g.SetCompositingMode(CompositingModeSourceCopy);
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        ImageAttributes cropAttr;
        cropAttr.SetWrapMode(WrapModeClamp);
        g.DrawImage(img, Rect(0, 0, cw, ch), cx, cy, cw, ch, UnitPixel, &cropAttr);
        owned = c;
        cur = c;
    }

    while ((int)cur->GetWidth() > tw * 2 && (int)cur->GetHeight() > th * 2) {
        int nw = (int)cur->GetWidth() / 2;
        int nh = (int)cur->GetHeight() / 2;
        if (nw < tw) nw = tw;
        if (nh < th) nh = th;
        Bitmap* n = NULL;
        if (!ScalePadded(cur, nw, nh, InterpolationModeHighQualityBilinear, false, &n)) {
            delete owned;
            *err = L"内存不足";
            return false;
        }
        delete owned;
        owned = n;
        cur = n;
    }

    Bitmap* res = new Bitmap(tw, th, PixelFormat24bppRGB);
    if (res == NULL || res->GetLastStatus() != Ok) {
        delete res;
        delete owned;
        *err = L"内存不足";
        return false;
    }
    {
        Graphics g(res);
        g.SetCompositingMode(CompositingModeSourceCopy);
        g.Clear(Color(255, 255, 255));
        g.SetCompositingMode(CompositingModeSourceOver);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.SetSmoothingMode(SmoothingModeHighQuality);
        g.SetCompositingQuality(CompositingQualityHighQuality);
        int cw2 = (int)cur->GetWidth();
        int ch2 = (int)cur->GetHeight();
        if (cw2 == tw && ch2 == th) {
            g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            g.DrawImage(cur, Rect(0, 0, tw, th), 0, 0, cw2, ch2, UnitPixel);
        } else {
            const int pad = 4;
            Bitmap* padded = MakePadded(cur, pad);
            if (padded == NULL) {
                delete res;
                delete owned;
                *err = L"内存不足";
                return false;
            }
            ImageAttributes finalAttr;
            finalAttr.SetWrapMode(WrapModeClamp);
            g.DrawImage(padded, Rect(0, 0, tw, th), pad, pad, cw2, ch2, UnitPixel, &finalAttr);
            delete padded;
        }
    }
    delete owned;
    res->SetResolution(300.0f, 300.0f);
    *outBmp = res;
    return true;
}

static std::wstring UniquePath(const std::wstring& dir, const std::wstring& stem,
                               const std::wstring& label) {
    std::wstring base = dir;
    if (!base.empty() && base[base.size() - 1] != L'\\' && base[base.size() - 1] != L'/') {
        base += L'\\';
    }
    base += stem + L"_" + label;
    for (int i = 1; i < 100000; ++i) {
        std::wstring p;
        if (i == 1) {
            p = base + L".jpg";
        } else {
            wchar_t num[32];
            wsprintfW(num, L"(%d)", i);
            p = base + num + L".jpg";
        }
        HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return p;
        }
        DWORD err = GetLastError();
        if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) {
            return p;
        }
    }
    return base + L".jpg";
}

PhotoResult ProcessPhoto(const std::wstring& srcPath, const std::wstring& outDir, int targetW,
                         int targetH, const std::wstring& label) {
    PhotoResult r;
    if (!g_gdiplus || !g_haveJpeg) {
        r.error = L"GDI+ 初始化失败";
        return r;
    }
    if (targetW < 1 || targetH < 1) {
        r.error = L"目标尺寸无效";
        return r;
    }

    std::wstring err;
    Bitmap* img = LoadOriented(srcPath, &err);
    if (img == NULL) {
        r.error = err;
        return r;
    }

    int sw = (int)img->GetWidth();
    int sh = (int)img->GetHeight();
    r.srcW = sw;
    r.srcH = sh;

    int cx = 0, cy = 0, cw = 0, ch = 0;
    ComputeCropRect(sw, sh, targetW, targetH, &cx, &cy, &cw, &ch);

    Bitmap* outBmp = NULL;
    if (cw >= targetW && ch >= targetH) {
        outBmp = new Bitmap(targetW, targetH, PixelFormat24bppRGB);
        if (outBmp == NULL || outBmp->GetLastStatus() != Ok) {
            delete outBmp;
            outBmp = NULL;
        } else if (!ResampleAreaBox(img, cx, cy, cw, ch, outBmp, targetW, targetH)) {
            delete outBmp;
            outBmp = NULL;
        } else {
            outBmp->SetResolution(300.0f, 300.0f);
        }
    }
    if (outBmp == NULL) {
        std::wstring err2;
        if (!DoResize(img, targetW, targetH, &outBmp, &err2)) {
            delete img;
            r.error = err2;
            return r;
        }
    }
    delete img;

    if (!EnsureDirectory(outDir)) {
        delete outBmp;
        r.error = L"无法创建输出目录";
        return r;
    }

    std::wstring outPath = UniquePath(outDir, StripExtension(FileNameOf(srcPath)), label);

    EncoderParameters ep;
    ep.Count = 1;
    LONG quality = 95;
    ep.Parameter[0].Guid = EncoderQuality;
    ep.Parameter[0].Type = EncoderParameterValueTypeLong;
    ep.Parameter[0].NumberOfValues = 1;
    ep.Parameter[0].Value = &quality;

    Status st = outBmp->Save(outPath.c_str(), &g_jpegClsid, &ep);
    if (st != Ok) {
        DeleteFileW(outPath.c_str());
        delete outBmp;
        r.error = L"保存失败（目录不可写或文件被占用）";
        return r;
    }
    delete outBmp;

    r.ok = true;
    r.outPath = outPath;
    r.outW = targetW;
    r.outH = targetH;
    return r;
}
