#include "pch.h"
#include "../Public/LauncherPipe.h"
#include "../Public/ServerConsole.h"
#include "../Public/Configuration.h"
#include "../Public/SettingsWindow.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <direct.h>
#include <io.h>

FGameInfo& GameInfo()
{
    static const std::vector<FChoice> OffOn{ { "Off", 0 }, { "On", 1 } };
    static FGameInfo Info{ "14.60", "STARK", { 214, 44, 54 }, true,
        { { "gorgers", ETab::Bots, "Gorgers", "The big robots of Galactus and their drones", OffOn, 1 },
          { "powers", ETab::Customs, "Mythic power at the start", "Thor, Doom, Iron Man, Venom...",
            { { "Nobody", 0 }, { "LateGame", 1 }, { "Always", 2 } }, 1 } } };
    return Info;
}

namespace ServerConsole
{
    static HANDLE GConsole = INVALID_HANDLE_VALUE;
    static std::string GLogFolder;
    static std::string GLogFile;
    static std::set<std::string> GAlreadySaid;
    static bool GStarted = false;

    static CRITICAL_SECTION GLock;
    static bool GLockReady = false;

    struct FLine
    {
        FLine()
        {
            if (GLockReady)
                EnterCriticalSection(&GLock);
        }

        ~FLine()
        {
            if (GLockReady)
                LeaveCriticalSection(&GLock);
        }
    };

    static std::string BuildRoot()
    {
        char ExePath[MAX_PATH] = {};

        if (!GetModuleFileNameA(nullptr, ExePath, MAX_PATH))
            return std::string();

        std::string Path = ExePath;

        for (auto& Ch : Path)
        {
            if (Ch == '/')
                Ch = '\\';
        }

        std::string Lowered = Path;
        for (auto& Ch : Lowered)
            Ch = (char)tolower((unsigned char)Ch);

        const size_t Marker = Lowered.find("\\fortnitegame\\binaries\\");

        if (Marker != std::string::npos)
            return Path.substr(0, Marker);

        const size_t LastSlash = Path.find_last_of('\\');

        if (LastSlash == std::string::npos)
            return std::string();

        return Path.substr(0, LastSlash);
    }

    static void MakeFolders(const std::string& Folder)
    {
        std::string Partial;

        for (size_t i = 0; i < Folder.size(); i++)
        {
            Partial += Folder[i];

            if ((Folder[i] == '\\' || Folder[i] == '/') && Partial.size() > 3)
                _mkdir(Partial.c_str());
        }

        _mkdir(Folder.c_str());
    }

    const char* LogFolder()
    {
        return GLogFolder.c_str();
    }

    static void TakeOldSaves(const std::string& Old)
    {
        for (const char* Name : { "Settings.txt", "Custom weapons.txt", "Ranked points.txt" })
            CopyFileA((Old + "\\" + Name).c_str(), (GLogFolder + "\\" + Name).c_str(), TRUE);

        WIN32_FIND_DATAA Found{};
        const HANDLE Search = FindFirstFileA((Old + "\\Points\\*.txt").c_str(), &Found);
        if (Search == INVALID_HANDLE_VALUE)
            return;
        MakeFolders(GLogFolder + "\\Points");
        do
            CopyFileA((Old + "\\Points\\" + Found.cFileName).c_str(), (GLogFolder + "\\Points\\" + Found.cFileName).c_str(), TRUE);
        while (FindNextFileA(Search, &Found));
        FindClose(Search);
    }

    void Start()
    {
        if (GStarted)
            return;

        GStarted = true;

        InitializeCriticalSection(&GLock);
        GLockReady = true;

        GConsole = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CONSOLE_TEXTMODE_BUFFER, nullptr);
        if (GConsole != INVALID_HANDLE_VALUE)
        {
            CONSOLE_SCREEN_BUFFER_INFO Info{};
            if (GetConsoleScreenBufferInfo(GConsole, &Info))
                SetConsoleScreenBufferSize(GConsole, { Info.dwSize.X, (SHORT)(Info.dwSize.Y > 500 ? Info.dwSize.Y : 500) });
            if (!SetConsoleActiveScreenBuffer(GConsole))
            {
                CloseHandle(GConsole);
                GConsole = INVALID_HANDLE_VALUE;
            }
        }
        if (GConsole == INVALID_HANDLE_VALUE)
            GConsole = CreateFileA("CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

        const std::string Root = BuildRoot();

        if (Root.empty())
            return;

        GLogFolder = Root + "\\FortniteGame\\Content\\" + (FConfiguration::bLogFiles ? "Gameserver Logs" : "Stark");
        MakeFolders(GLogFolder);
        if constexpr (!FConfiguration::bLogFiles)
        {
            TakeOldSaves(Root + "\\FortniteGame\\Content\\Gameserver Logs");
            FILE* Nowhere = nullptr;
            freopen_s(&Nowhere, "NUL", "w", stdout);
            freopen_s(&Nowhere, "NUL", "w", stderr);
            return;
        }

        SYSTEMTIME Time{};
        GetLocalTime(&Time);

        char Name[MAX_PATH] = {};
        sprintf_s(Name, sizeof(Name), "%s\\Gameserver %04d-%02d-%02d %02d-%02d-%02d.log",
                  GLogFolder.c_str(), Time.wYear, Time.wMonth, Time.wDay,
                  Time.wHour, Time.wMinute, Time.wSecond);

        GLogFile = Name;

        FILE* Redirected = nullptr;

        FILE* Shared = _fsopen(GLogFile.c_str(), "w", 0x20 );
        bool bShared = false;
        if (Shared && freopen_s(&Redirected, "NUL", "w", stdout) == 0 && Redirected)
            bShared = _dup2(_fileno(Shared), _fileno(stdout)) == 0;
        if (Shared)
            fclose(Shared);
        if (bShared || (freopen_s(&Redirected, GLogFile.c_str(), "w", stdout) == 0 && Redirected))
        {
            setvbuf(stdout, nullptr, _IOLBF, 8192);

            const int OutFd = _fileno(stdout);
            const int ErrFd = _fileno(stderr);

            if (OutFd >= 0 && ErrFd >= 0)
                _dup2(OutFd, ErrFd);

            setvbuf(stderr, nullptr, _IONBF, 0);
        }
    }

    static void Write(const char* Text)
    {
        if (GConsole == INVALID_HANDLE_VALUE || !Text)
            return;

        wchar_t Wide[4096];
        int Size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Text, -1, Wide, 4096);
        if (Size <= 0)
            Size = MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, 4096);
        DWORD Written = 0;
        if (Size > 1)
            WriteConsoleW(GConsole, Wide, (DWORD)Size - 1, &Written, nullptr);
    }

    static void Put(const char* Format, va_list Args)
    {
        char Buffer[1024];
        va_list Again;
        va_copy(Again, Args);
        vsnprintf(Buffer, sizeof(Buffer), Format, Again);
        va_end(Again);
        Write(Buffer);
        Write("\r\n");

        vsnprintf(Buffer, sizeof(Buffer), Format, Args);
        printf("[console] %s\n", Buffer);
    }

    void Say(const char* Format, ...)
    {
        if (!Format)
            return;

        FLine Line;

        va_list Args;
        va_start(Args, Format);
        Put(Format, Args);
        va_end(Args);
    }

    void SayOnce(const char* Key, const char* Format, ...)
    {
        if (!Key || !Format)
            return;

        FLine Line;

        if (GAlreadySaid.find(Key) != GAlreadySaid.end())
            return;

        GAlreadySaid.insert(Key);

        va_list Args;
        va_start(Args, Format);
        Put(Format, Args);
        va_end(Args);
    }

    static std::string SettingsFile() { return GLogFolder + "\\Settings.txt"; }

    static void ReadSettings()
    {
        if (!GLogFolder.empty())
            MatchSettings::Read(SettingsFile());
    }

    static void WriteSettings()
    {
        if (!GLogFolder.empty())
            MatchSettings::Write(SettingsFile());
    }

    static void UseSettings()
    {
        auto Chosen = MatchSettings::Get;
        const int Match = (int)Chosen("match");
        FConfiguration::RankedMode = (int)Chosen("mode");
        FConfiguration::Rules = (int)Chosen("rules");
        if (FConfiguration::NoBuild())
            FConfiguration::bBotsBuild = false;
        FConfiguration::bLateGame = Match != FullMap;
        FConfiguration::bInfinite = Match == InfiniteLateGame;
        if (FConfiguration::bInfinite)
        {
            FConfiguration::bForceRespawns = true;
            FConfiguration::bJoinInProgress = true;
        }
        FConfiguration::AutoFillTargetPlayerCount = (int)Chosen("players");
        const int Level = (int)Chosen("level");
        FConfiguration::BotBeginnerPercent = Level == 0 ? 60 : Level == 1 ? 10 : 0;
        FConfiguration::BotGoodPercent = Level == 0 ? 30 : Level == 1 ? 30 : 10;
        FConfiguration::bSpawnBossesAndHenchmen = Chosen("bosses") > 0.f && !FConfiguration::OneGunOnly();
        FConfiguration::bHeadsOnly = Chosen("heads") > 0.f;
        FConfiguration::bGorgers = Chosen("gorgers") > 0.f && !FConfiguration::OneGunOnly() && !FConfiguration::bHeadsOnly;
        FConfiguration::StartPower = FConfiguration::bHeadsOnly ? 0 : (int)Chosen("powers");
        FConfiguration::SiphonAmount = (int)Chosen("siphon");
        FConfiguration::ZoneScale = Chosen("zone") / 100.f;
        FConfiguration::bReloadOnKill = Chosen("reload") > 0.f;
        FConfiguration::HarvestMultiplier = Chosen("materials");
        FConfiguration::bInfiniteMats = Chosen("infmats") > 0.f;
        FConfiguration::bInfiniteAmmo = Chosen("infammo") > 0.f;
        FConfiguration::bFallDamage = Chosen("fall") > 0.f;
        FConfiguration::bNextMatch = Chosen("next") > 0.f;
    }

    void RememberSettings()
    {
        MatchSettings::Find("mode")->Now = FConfiguration::RankedMode == 1 ? 1.f : 0.f;
        WriteSettings();
    }

    static size_t Index(const FSetting& S)
    {
        for (size_t i = 0; i < S.Choices.size(); i++)
            if (fabsf(S.Choices[i].Value - S.Now) < 0.01f)
                return i;
        return 0;
    }

    static std::string Shown(const FSetting& S)
    {
        if (S.Choices.empty())
            return std::to_string((int)MatchSettings::Get(S.Key));
        auto& Choice = S.Choices[Index(S)];
        return Choice.Text;
    }

    static void Step(FSetting& S, int Way)
    {
        if (S.Choices.empty())
            S.Now = std::clamp(MatchSettings::Get(S.Key) + (std::max)(5.f, S.Step) * (float)Way, S.Min, strcmp(S.Key, "players") ? S.Max : (float)MatchSettings::MaxPlayers());
        else
            S.Now = S.Choices[(Index(S) + S.Choices.size() + (size_t)Way) % S.Choices.size()].Value;
    }

    static std::string Padded(std::string Text, int Wide)
    {
        for (const char C : Text)
            Wide -= (C & 0xC0) != 0x80;
        return Wide > 0 ? Text.append((size_t)Wide, ' ') : Text;
    }

    static void Draw(COORD Top, int Selected, int Left)
    {
        std::string Text = "  STARK - Fortnite 14.60\r\n\r\n";
        char Line[160];
        for (size_t i = 0; i < MatchSettings::All().size(); i++)
        {
            auto& S = MatchSettings::All()[i];
            Text += std::string((int)i == Selected ? " > " : "   ") + Padded(S.Title, 32)
                  + Padded("< " + ServerConsole::Shown(S) + " >", 38) + "\r\n";
        }
        Text += "\r\n  Up/Down: choose    Left/Right: change    R: usual settings    ENTER: start\r\n\r\n";
        snprintf(Line, sizeof(Line), "  Starts by itself in %d s.   \r\n", Left);
        Text += Line;
        SetConsoleCursorPosition(GConsole, Top);
        Write(Text.c_str());
    }

    void AskSettings()
    {
        ReadSettings();
        const bool bAgain = wcsstr(GetCommandLineW(), L"-jinxedautostart") != nullptr || LauncherPipe::StartedAgain();

        const int Seconds = bAgain ? FConfiguration::MenuSecondsAgain : FConfiguration::MenuSeconds;
        Say("Choose the settings in the window that has just opened (%d s).", Seconds);
        const bool bWindow = SettingsWindow::Ask(Seconds, bAgain);

        HANDLE In = bWindow ? INVALID_HANDLE_VALUE : CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        CONSOLE_SCREEN_BUFFER_INFO Info{};
        if (In != INVALID_HANDLE_VALUE && GConsole != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(GConsole, &Info))
        {
            FlushConsoleInputBuffer(In);
            const COORD Top = Info.dwCursorPosition;
            ULONGLONG Until = GetTickCount64() + (ULONGLONG)Seconds * 1000;
            int Selected = 0, Shown = -1;
            bool bStart = false;
            const int Count = (int)MatchSettings::All().size();
            while (!bStart)
            {
                const ULONGLONG Now = GetTickCount64();
                if (Now >= Until)
                    break;
                const int Left = (int)((Until - Now + 999) / 1000);
                if (Left != Shown)
                {
                    Shown = Left;
                    Draw(Top, Selected, Left);
                }
                if (WaitForSingleObject(In, 100) != WAIT_OBJECT_0)
                    continue;
                INPUT_RECORD Record{};
                DWORD Read = 0;
                if (!ReadConsoleInputA(In, &Record, 1, &Read))
                    break;
                if (!Read || Record.EventType != KEY_EVENT || !Record.Event.KeyEvent.bKeyDown)
                    continue;
                auto& S = MatchSettings::All()[(size_t)Selected];
                bool bKnown = true;
                switch (Record.Event.KeyEvent.wVirtualKeyCode)
                {
                case VK_UP:     Selected = (Selected + Count - 1) % Count; break;
                case VK_DOWN:   Selected = (Selected + 1) % Count; break;
                case VK_LEFT:   Step(S, -1); break;
                case VK_RIGHT:  Step(S, 1); break;
                case 'R':       MatchSettings::Reset(); break;
                case VK_RETURN: bStart = true; break;
                default:        bKnown = false; break;
                }
                if (bKnown && !bStart)
                {
                    Until = GetTickCount64() + 60000;
                    Shown = -1;
                }
            }
            Draw(Top, -1, 0);
            FlushConsoleInputBuffer(In);
        }
        if (In != INVALID_HANDLE_VALUE)
            CloseHandle(In);

        WriteSettings();
        UseSettings();
        for (auto& S : MatchSettings::All())
            printf("[Settings] %s: %s\n", S.Title, Shown(S).c_str());
        Say("");
        std::string Rules = Shown(*MatchSettings::Find("rules"));
        if (FConfiguration::bHeadsOnly)
            Rules += ", Headshots only";
        Say("Game mode: %s, %s, %s.", Shown(*MatchSettings::Find("mode")).c_str(), Shown(*MatchSettings::Find("match")).c_str(), Rules.c_str());
    }
}
