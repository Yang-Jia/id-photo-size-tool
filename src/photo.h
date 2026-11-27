#pragma once

#include <windows.h>
#include <string>

bool PhotoInit();
void PhotoShutdown();

struct PhotoResult {
    bool ok;
    bool cancelled;
    std::wstring error;
    std::wstring outPath;
    int outW;
    int outH;
    int srcW;
    int srcH;
    PhotoResult() : ok(false), cancelled(false), outW(0), outH(0), srcW(0), srcH(0) {}
};

bool ProbeImageSize(const std::wstring& path, int* w, int* h);
PhotoResult ProcessPhoto(const std::wstring& srcPath, const std::wstring& outDir,
                         int targetW, int targetH, const std::wstring& label);
bool EnsureDirectory(const std::wstring& dir);
std::wstring FileNameOf(const std::wstring& path);
std::wstring DirectoryOf(const std::wstring& path);
std::wstring StripExtension(const std::wstring& name);
bool FileExistsW(const std::wstring& path);
