#include <windows.h>

typedef LONG NTSTATUS;

struct XP_CLIENT_ID {
    HANDLE UniqueProcess;
    HANDLE UniqueThread;
};

typedef NTSTATUS(__stdcall* NtQueryInformationThreadFn)(HANDLE, ULONG, void*, ULONG, ULONG*);

static DWORD __stdcall XpGetThreadId(HANDLE hThread) {
    if (hThread == NULL) return 0;

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll != NULL) {
        NtQueryInformationThreadFn query =
            (NtQueryInformationThreadFn)GetProcAddress(ntdll, "NtQueryInformationThread");
        if (query != NULL) {
            XP_CLIENT_ID cid;
            cid.UniqueProcess = NULL;
            cid.UniqueThread = NULL;
            NTSTATUS status = query(hThread, 0, &cid, sizeof(cid), NULL);
            if (status >= 0 && cid.UniqueThread != NULL) {
                return (DWORD)(DWORD_PTR)cid.UniqueThread;
            }
        }
    }
    if (hThread == GetCurrentThread()) return GetCurrentThreadId();
    return 0;
}

extern "C" void* XpImpGetThreadId __asm__("__imp__GetThreadId@4") = (void*)&XpGetThreadId;
