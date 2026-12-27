#pragma once
#include <windows.h>
#include <cstdio>
#include <string>

namespace LauncherPipe
{
    inline HANDLE Out = nullptr;

    inline void Keep()
    {
        STARTUPINFOW Start{};
        Start.cb = sizeof(Start);
        GetStartupInfoW(&Start);
        const HANDLE Candidates[] = { (Start.dwFlags & STARTF_USESTDHANDLES) ? Start.hStdOutput : nullptr, GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE) };
        for (HANDLE H : Candidates)
            if (H && H != INVALID_HANDLE_VALUE && GetFileType(H) == FILE_TYPE_PIPE
                && DuplicateHandle(GetCurrentProcess(), H, GetCurrentProcess(), &Out, 0, FALSE, DUPLICATE_SAME_ACCESS))
                return;
        Out = nullptr;
    }

    inline std::string Marker()
    {
        char Folder[MAX_PATH] = {};
        const DWORD Size = GetTempPathA(MAX_PATH, Folder);
        return Size && Size < MAX_PATH ? std::string(Folder) + "stark_next_match.txt" : std::string();
    }

    inline bool SayMatchOver()
    {
        static const char Line[] = "\r\nTeamsLeft: 1\r\n";
        DWORD Written = 0;
        if (!Out || !WriteFile(Out, Line, sizeof(Line) - 1, &Written, nullptr) || Written != sizeof(Line) - 1)
            return false;
        FILE* File = nullptr;
        if (!fopen_s(&File, Marker().c_str(), "w") && File)
            fclose(File);
        return true;
    }

    inline bool StartedAgain()
    {
        const std::string Path = Marker();
        WIN32_FILE_ATTRIBUTE_DATA Data{};
        if (!GetFileAttributesExA(Path.c_str(), GetFileExInfoStandard, &Data))
            return false;
        FILETIME Now{};
        GetSystemTimeAsFileTime(&Now);
        const ULONGLONG Age = (((ULONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime) - (((ULONGLONG)Data.ftLastWriteTime.dwHighDateTime << 32) | Data.ftLastWriteTime.dwLowDateTime);
        DeleteFileA(Path.c_str());
        return Age < 180ull * 10000000ull;
    }
}
