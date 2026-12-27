#include "pch.h"
#include "../Public/CrashReporter.h"
#include "../../../Public/ServerConsole.h"
#include "../../../Public/Configuration.h"
#include <TlHelp32.h>
#include <sstream>
#include <winternl.h>
#pragma comment(lib, "ntdll.lib")

void FreezeOtherThreads()
{
    auto thrHandle = GetCurrentThread();
    auto currentThr = GetThreadId(thrHandle);
    auto currentPrc = GetProcessIdOfThread(thrHandle);
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (h != INVALID_HANDLE_VALUE)
    {
        THREADENTRY32 te;
        te.dwSize = sizeof(te);
        if (Thread32First(h, &te))
        {
            do
            {
                if (te.dwSize >= FIELD_OFFSET(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID))
                {
                    if (te.th32ThreadID != currentThr && te.th32OwnerProcessID == currentPrc)
                    {
                        auto thr = OpenThread(THREAD_ALL_ACCESS, false, te.th32ThreadID);

                        if (thr != INVALID_HANDLE_VALUE)
                        {
                            SuspendThread(thr);
                            CloseHandle(thr);
                        }
                    }
                }
                te.dwSize = sizeof(te);
            }
            while (Thread32Next(h, &te));
        }
        CloseHandle(h);
    }
}

DWORD FormatNtStatus(NTSTATUS nsCode, TCHAR** ppszMessage)
{
    HMODULE ntdll = LoadLibraryA("ntdll.dll");

    if (ntdll == NULL)
        return 0;

    DWORD outLen = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_HMODULE, ntdll, RtlNtStatusToDosError(nsCode), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                  (LPSTR)ppszMessage, 0, NULL);

    FreeLibrary(ntdll);

    return outLen;
}

static thread_local int GGuardDepth = 0;

static volatile long GRecoveredNullCalls = 0;

void FCrashReporter::EnterGuardedSection()
{
    ++GGuardDepth;
}

void FCrashReporter::LeaveGuardedSection()
{
    if (GGuardDepth > 0)
        --GGuardDepth;
}

int FCrashReporter::GetRecoveredNullCallCount()
{
    return (int)GRecoveredNullCalls;
}

static bool ReadPointerSafely(DWORD64 Address, DWORD64& OutValue)
{
    if (Address < 0x10000 || (Address & 7) != 0)
        return false;

    MEMORY_BASIC_INFORMATION Info{};

    if (VirtualQuery((LPCVOID)Address, &Info, sizeof(Info)) != sizeof(Info))
        return false;

    if (Info.State != MEM_COMMIT)
        return false;

    if (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD))
        return false;

    OutValue = *(DWORD64*)Address;
    return true;
}

extern "C" IMAGE_DOS_HEADER __ImageBase;
static char GShortPath[MAX_PATH] = {};
static volatile ULONGLONG GLastBeat = 0;
static volatile DWORD GGameThread = 0;

static void AddText(char* Buffer, int& At, int Max, const char* Text)
{
    while (*Text && At < Max - 1)
        Buffer[At++] = *Text++;
}

static void AddNumber(char* Buffer, int& At, int Max, DWORD64 Value)
{
    char Digits[17];
    int N = 0;
    do
        Digits[N++] = "0123456789ABCDEF"[Value & 15];
    while ((Value >>= 4) && N < 16);
    AddText(Buffer, At, Max, "0x");
    while (N && At < Max - 1)
        Buffer[At++] = Digits[--N];
}

static int CollectStack(CONTEXT& Context, DWORD64* Out, int Max)
{
    int N = 0;
    __try
    {
        while (N < Max && Context.Rip)
        {
            Out[N++] = Context.Rip;
            DWORD64 Base = 0;
            if (auto Entry = RtlLookupFunctionEntry(Context.Rip, &Base, nullptr))
            {
                void* Handler = nullptr;
                DWORD64 Frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, Base, Context.Rip, Entry, &Context, &Handler, &Frame, nullptr);
            }
            else
            {
                Context.Rip = *(DWORD64*)Context.Rsp;
                Context.Rsp += 8;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return N;
}

static void WriteShortReport(const char* What, DWORD64 Code, DWORD64 Address, const DWORD64* Stack, int Count)
{
    static char Text[8192];
    int At = 0;
    SYSTEMTIME T;
    GetLocalTime(&T);
    const int Parts[] = { T.wHour, T.wMinute, T.wSecond };
    for (int i = 0; i < 3; i++)
    {
        const char Two[] = { (char)('0' + Parts[i] / 10), (char)('0' + Parts[i] % 10), i < 2 ? ':' : ' ', 0 };
        AddText(Text, At, sizeof(Text), Two);
    }
    AddText(Text, At, sizeof(Text), What);
    AddText(Text, At, sizeof(Text), " code ");
    AddNumber(Text, At, sizeof(Text), Code);
    AddText(Text, At, sizeof(Text), " address ");
    AddNumber(Text, At, sizeof(Text), Address);
    AddText(Text, At, sizeof(Text), "\r\n");
    const DWORD64 Game = (DWORD64)GetModuleHandleW(nullptr);
    for (int i = 0; i < Count; i++)
    {
        DWORD64 Base = 0;
        RtlPcToFileHeader((void*)Stack[i], (void**)&Base);
        AddText(Text, At, sizeof(Text), !Base ? "  ? " : Base == Game ? "  game+" : Base == (DWORD64)&__ImageBase ? "  Stark+" : "  other+");
        AddNumber(Text, At, sizeof(Text), Stack[i] - Base);
        AddText(Text, At, sizeof(Text), "\r\n");
    }
    if constexpr (!FConfiguration::bLogFiles)
        return;
    HANDLE File = CreateFileA(GShortPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE)
        return;
    DWORD Written = 0;
    WriteFile(File, Text, (DWORD)At, &Written, nullptr);
    FlushFileBuffers(File);
    CloseHandle(File);
}

void FCrashReporter::Beat()
{
    if (!GGameThread)
    {
        ULONG Kept = 0x10000;
        SetThreadStackGuarantee(&Kept);
        GGameThread = GetCurrentThreadId();
    }
    GLastBeat = GetTickCount64();
}

static DWORD WINAPI WatchTheGameThread(void*)
{
    bool bSaid = false;
    for (;;)
    {
        Sleep(2000);
        const ULONGLONG Last = GLastBeat;
        if (!Last || GetTickCount64() - Last < 15000)
        {
            bSaid = false;
            continue;
        }
        if (bSaid)
            continue;
        bSaid = true;
        HANDLE Thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, false, GGameThread);
        if (!Thread)
        {
            WriteShortReport("The game thread is gone.", 0, 0, nullptr, 0);
            continue;
        }
        static DWORD64 Stack[64];
        int Count = 0;
        CONTEXT Context{};
        Context.ContextFlags = CONTEXT_FULL;
        if (SuspendThread(Thread) != (DWORD)-1)
        {
            if (GetThreadContext(Thread, &Context))
                Count = CollectStack(Context, Stack, 64);
            ResumeThread(Thread);
        }
        CloseHandle(Thread);
        WriteShortReport("No tick for 15 s (stuck, or the match is over).", 0, 0, Stack, Count);
    }
}

static void DumpCode(const CONTEXT& At, const DWORD64* Stack, int Count)
{
    static volatile long Told = 0;
    if (InterlockedIncrement(&Told) > 6)
        return;
    printf("[CrashReporter] rax %llX rbx %llX rcx %llX rdx %llX rsi %llX rdi %llX rbp %llX rsp %llX r8 %llX r9 %llX r10 %llX r11 %llX r12 %llX r13 %llX r14 %llX r15 %llX\n", At.Rax, At.Rbx, At.Rcx, At.Rdx, At.Rsi,
           At.Rdi, At.Rbp, At.Rsp, At.R8, At.R9, At.R10, At.R11, At.R12, At.R13, At.R14, At.R15);
    const DWORD64 Base = (DWORD64)GetModuleHandleW(nullptr);
    for (int i = 0; i < Count && i < 5; i++)
    {
        const DWORD64 From = Stack[i] - 160;
        MEMORY_BASIC_INFORMATION Info{};
        if (VirtualQuery((LPCVOID)From, &Info, sizeof(Info)) != sizeof(Info) || Info.State != MEM_COMMIT || (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD | PAGE_EXECUTE)) ||
            From + 208 > (DWORD64)Info.BaseAddress + Info.RegionSize)
            continue;
        char Text[208 * 2 + 1];
        for (int b = 0; b < 208; b++)
        {
            Text[b * 2] = "0123456789ABCDEF"[((const BYTE*)From)[b] >> 4];
            Text[b * 2 + 1] = "0123456789ABCDEF"[((const BYTE*)From)[b] & 15];
        }
        Text[208 * 2] = 0;
        printf("[CrashReporter] code from +0x%llX: %s\n", From - Base, Text);
    }
}

LONG WINAPI Stark_UnhandledExceptionFilter(LPEXCEPTION_POINTERS ExceptionInfo)
{
    if ((ExceptionInfo->ExceptionRecord->ExceptionCode & 0x80000000) == 0 || (ExceptionInfo->ExceptionRecord->ExceptionCode & 0x30000000) != 0)
        return EXCEPTION_CONTINUE_SEARCH;

    if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ExceptionInfo->ContextRecord->Rip == 0)
    {
        DWORD64 ReturnAddress = 0;

        if (GRecoveredNullCalls < 65536 && ReadPointerSafely(ExceptionInfo->ContextRecord->Rsp, ReturnAddress) && ReturnAddress > 0x10000)
        {
            const long Count = InterlockedIncrement(&GRecoveredNullCalls);

            if (Count <= 20 || (Count % 1000) == 0)
            {
                const DWORD64 Base = (DWORD64)GetModuleHandleW(nullptr);

                printf("[CrashReporter] Stepped over a call to a function this build does not have (caller at +0x%llX). The match carries on. [%ld]\n",
                       (ReturnAddress > Base) ? (ReturnAddress - Base) : ReturnAddress, Count);

                if (Count == 20)
                    printf("[CrashReporter] ...only every thousandth one gets printed from here on.\n");

                fflush(stdout);
            }

            ExceptionInfo->ContextRecord->Rip = ReturnAddress;
            ExceptionInfo->ContextRecord->Rsp += 8;
            ExceptionInfo->ContextRecord->Rax = 0;

            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }

    if (GGuardDepth > 0)
    {
        HMODULE Module = nullptr;
        const DWORD64 At = ExceptionInfo->ContextRecord->Rip;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)At, &Module);
        printf("[CrashReporter] Fault inside a guarded section (Code: 0x%08X, %s+0x%llX) -- handing it to the guard instead of ending the match.\n",
               (unsigned int)ExceptionInfo->ExceptionRecord->ExceptionCode, !Module ? "?" : Module == GetModuleHandleW(nullptr) ? "game" : "module", At - (DWORD64)Module);
        static volatile long Told = 0;
        if (InterlockedIncrement(&Told) <= 10)
        {
            DWORD64 Steps[16] = {};
            CONTEXT Copy = *ExceptionInfo->ContextRecord;
            const int Count = CollectStack(Copy, Steps, 16);
            DumpCode(*ExceptionInfo->ContextRecord, Steps, Count);
            for (int i = 0; i < Count; i++)
            {
                HMODULE Its = nullptr;
                char Name[MAX_PATH] = "?";
                if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)Steps[i], &Its) && Its)
                    GetModuleFileNameA(Its, Name, MAX_PATH);
                const char* Short = strrchr(Name, '\\');
                printf("[CrashReporter]   from %s+0x%llX\n", Short ? Short + 1 : Name, Steps[i] - (DWORD64)Its);
            }
        }
        fflush(stdout);

        return EXCEPTION_CONTINUE_SEARCH;
    }

    {
        static DWORD64 Stack[64];
        static CONTEXT Copy;
        Copy = *ExceptionInfo->ContextRecord;
        const int Count = CollectStack(Copy, Stack, 64);
        auto Record = ExceptionInfo->ExceptionRecord;
        WriteShortReport("Crash.", Record->ExceptionCode, Record->NumberParameters > 1 ? Record->ExceptionInformation[1] : 0, Stack, Count);
        DumpCode(*ExceptionInfo->ContextRecord, Stack, Count);
    }

    FreezeOtherThreads();

    STACKFRAME64 stackFrame{};

    char symName[1024 * sizeof(TCHAR)];
    char symStorage[sizeof(IMAGEHLP_SYMBOL64) + sizeof(symName)];
    auto sym = (IMAGEHLP_SYMBOL64*)symStorage;

    auto currentPrc = GetCurrentProcess();
    auto currentThr = GetCurrentThread();
    DWORD64 displacement = 0;
    stackFrame.AddrPC.Offset = ExceptionInfo->ContextRecord->Rip;
    stackFrame.AddrPC.Mode = AddrModeFlat;
    stackFrame.AddrStack.Offset = ExceptionInfo->ContextRecord->Rsp;
    stackFrame.AddrStack.Mode = AddrModeFlat;
    stackFrame.AddrFrame.Offset = ExceptionInfo->ContextRecord->Rbp;
    stackFrame.AddrFrame.Mode = AddrModeFlat;

    SymCleanup(currentPrc);

    auto InitResult = SymInitialize(currentPrc, nullptr, true);

    if (!InitResult)
        printf("[CrashReporter] Failed to initialize symbol finder!");

    std::stringstream reportStream;

    reportStream << "[CrashReporter] Caught unhandled exception (Code: ";
    char code[9];

    switch (ExceptionInfo->ExceptionRecord->ExceptionCode)
    {
#define NAMED_EX(x)                                                                                                                                                                                                   \
    case x:                                                                                                                                                                                                           \
        reportStream << #x;                                                                                                                                                                                           \
        break;

        NAMED_EX(EXCEPTION_ACCESS_VIOLATION);
        NAMED_EX(EXCEPTION_ARRAY_BOUNDS_EXCEEDED);
        NAMED_EX(EXCEPTION_BREAKPOINT);
        NAMED_EX(EXCEPTION_DATATYPE_MISALIGNMENT);
        NAMED_EX(EXCEPTION_FLT_DENORMAL_OPERAND);
        NAMED_EX(EXCEPTION_FLT_DIVIDE_BY_ZERO);
        NAMED_EX(EXCEPTION_FLT_INEXACT_RESULT);
        NAMED_EX(EXCEPTION_FLT_INVALID_OPERATION);
        NAMED_EX(EXCEPTION_FLT_OVERFLOW);
        NAMED_EX(EXCEPTION_FLT_STACK_CHECK);
        NAMED_EX(EXCEPTION_FLT_UNDERFLOW);
        NAMED_EX(EXCEPTION_ILLEGAL_INSTRUCTION);
        NAMED_EX(EXCEPTION_INT_DIVIDE_BY_ZERO);
        NAMED_EX(EXCEPTION_INT_OVERFLOW);
        NAMED_EX(EXCEPTION_INVALID_DISPOSITION);
        NAMED_EX(EXCEPTION_NONCONTINUABLE_EXCEPTION);
        NAMED_EX(EXCEPTION_PRIV_INSTRUCTION);
        NAMED_EX(EXCEPTION_SINGLE_STEP);
        NAMED_EX(EXCEPTION_STACK_OVERFLOW);

#undef NAMED_EX
    default:
        snprintf(code, 9, "%08x", ExceptionInfo->ExceptionRecord->ExceptionCode);
        reportStream << code;
    }
    reportStream << ")";

    if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
    {
        switch (ExceptionInfo->ExceptionRecord->ExceptionInformation[0])
        {
        case 0:
            reportStream << "\n- Trying to read ";
            break;
        case 1:
            reportStream << "\n- Trying to write ";
            break;
        case 8:
            reportStream << "\n- Trying to execute ";
            break;
        }
        if (ExceptionInfo->ExceptionRecord->ExceptionInformation[1] == 0xFFFFF78000000900)
            return EXCEPTION_CONTINUE_SEARCH;

        char addr[19];
        snprintf(addr, 19, "0x%016llx", ExceptionInfo->ExceptionRecord->ExceptionInformation[1]);
        reportStream << addr;
    }
    reportStream << "\n\n";

    for (int frame = 0;; frame++)
    {
        auto contextCpy = *ExceptionInfo->ContextRecord;
        contextCpy.ContextFlags = CONTEXT_ALL;

        auto result = StackWalk(IMAGE_FILE_MACHINE_AMD64, currentPrc, currentThr, &stackFrame, ExceptionInfo->ContextRecord, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL);

        if (result == false)
            break;

        char addr[19];
        snprintf(addr, 19, "0x%016llx", stackFrame.AddrPC.Offset);
        reportStream << addr;

        auto imageBase = SymGetModuleBase64(currentPrc, stackFrame.AddrPC.Offset);
        if (imageBase)
        {
            char path[1024];
            GetModuleFileNameA(HMODULE(imageBase), path, 1024);

            auto filteredPath = strrchr(path, '\\');

            char offsetStr[19];
            snprintf(offsetStr, 19, "0x%llx", stackFrame.AddrPC.Offset - imageBase);
            reportStream << " (" << (filteredPath ? filteredPath + 1 : path) << "+" << offsetStr << ")";
        }
        reportStream << ": ";

        sym->SizeOfStruct = sizeof(symStorage);
        sym->MaxNameLength = sizeof(symName);

        BOOL SymResult = SymGetSymFromAddr64(currentPrc, (ULONG64)stackFrame.AddrPC.Offset, &displacement, sym);
        if (SymResult == false || imageBase == ImageBase)
            reportStream << "[unknown]\n";
        else
        {
            UnDecorateSymbolName(sym->Name, (PSTR)symName, sizeof(symName), UNDNAME_COMPLETE);

            reportStream << sym->Name << "()";
            IMAGEHLP_LINE64 ImageHelpLine = { 0 };
            ImageHelpLine.SizeOfStruct = sizeof(ImageHelpLine);
            if (SymGetLineFromAddr64(currentPrc, (ULONG64)stackFrame.AddrPC.Offset, (::DWORD*)&displacement, &ImageHelpLine))
            {
                auto filteredName = strrchr(ImageHelpLine.FileName, '\\');
                reportStream << " [" << (filteredName ? filteredName + 1 : ImageHelpLine.FileName) << ":" << ImageHelpLine.LineNumber << "]";
            }
            reportStream << "\n";
        }
    }
    auto reportStr = reportStream.str();
    printf("%s", reportStr.c_str());
    fflush(stdout);

    Memcury::Util::CopyToClipboard(reportStr);
    SymCleanup(currentPrc);
    Sleep(3000);

    TerminateProcess(GetCurrentProcess(), ExceptionInfo->ExceptionRecord->ExceptionCode);

    return EXCEPTION_CONTINUE_EXECUTION;
}

void FCrashReporter::Register()
{
    snprintf(GShortPath, sizeof(GShortPath), "%s\\Last crash.txt", ServerConsole::LogFolder());
    DeleteFileA(GShortPath);
    AddVectoredExceptionHandler(0, Stark_UnhandledExceptionFilter);
    if (HANDLE Thread = CreateThread(nullptr, 0, WatchTheGameThread, nullptr, 0, nullptr))
        CloseHandle(Thread);
}
