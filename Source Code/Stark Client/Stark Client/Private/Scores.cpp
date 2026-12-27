#include "pch.h"
#include "../Public/Scores.h"
#include "../Public/FortPlaylistAthena.h"
#include "../../../Stark/Stark/Public/Configuration.h"
#include "../../../Stark/Stark/Public/Grappler.h"
#include "../../../Stark/Stark/Public/AirAim.h"
#include "../../../Stark/Stark/Public/LowGravity.h"
#include "../../../Stark/Stark/Public/VenomGrab.h"
#include <cstdarg>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace Scores
{
    enum { Collapsed = 1, HitTestInvisible = 3 };
    struct FPoint { float X, Y; };
    struct FAnchorPair { FPoint Min, Max; };

    static void (*ClientMessageOG)(UObject*, FFrame&, void*) = nullptr;
    static void (*FinishedOG)(UObject*, FFrame&, void*) = nullptr;
    static TWeakObjectPtr<UObject> Shown{ -1, 0 };
    static TWeakObjectPtr<UObject> ShownWon{ -1, 0 };
    static TWeakObjectPtr<UObject> ShownEnd{ -1, 0 };
    static int ShownMode = -1, Faults = 0;
    static float AlertUntil = 0.f;

    static void Note(const char* Format, ...)
    {
        if (!FConfiguration::bLogFiles)
            return;
        static int Lines = 0;
        static std::string File;
        if (++Lines > 90)
            return;
        if (File.empty())
        {
            char Exe[MAX_PATH] = {};
            GetModuleFileNameA(nullptr, Exe, MAX_PATH);
            std::string Path = Exe, Low = Path;
            for (auto& C : Low)
                C = (char)tolower((unsigned char)C);
            const size_t At = Low.find("\\fortnitegame\\binaries\\");
            if (At == std::string::npos)
                return;
            const std::string Folder = Path.substr(0, At) + "\\FortniteGame\\Content\\Gameserver Logs";
            CreateDirectoryA(Folder.c_str(), nullptr);
            File = Folder + "\\Points on screen.txt";
            FILE* Fresh = nullptr;
            if (!fopen_s(&Fresh, File.c_str(), "w") && Fresh)
                fclose(Fresh);
        }
        FILE* Out = nullptr;
        if (fopen_s(&Out, File.c_str(), "a") || !Out)
            return;
        va_list Args;
        va_start(Args, Format);
        vfprintf(Out, Format, Args);
        va_end(Args);
        fputc('\n', Out);
        fclose(Out);
    }

    static TWeakObjectPtr<UObject> ShownSay{ -1, 0 };
    static TWeakObjectPtr<UObject> ShownBoard{ -1, 0 };

    static UObject* Part(UObject* Widget, const char* Name)
    {
        const uint32 Off = Widget ? Widget->GetOffset(Name) : (uint32)-1;
        return Off == (uint32)-1 ? nullptr : *(UObject**)(__int64(Widget) + Off);
    }

    static void Show(UObject* Widget, uint8 How)
    {
        if (auto Fn = Widget ? Widget->GetFunction("SetVisibility") : nullptr)
            Widget->Call<void>(Fn, How);
    }

    static bool Write(UObject* Block, const std::wstring& Text)
    {
        auto Fn = Block ? Block->GetFunction("SetText") : nullptr;
        if (!Fn)
            return false;
        FText Value = UKismetTextLibrary::Conv_StringToText(FString(Text.c_str()));
        Block->Call<void>(Fn, Value);
        return true;
    }

    static void Finished(UObject* Context, FFrame& Stack, void* Ret)
    {
        if (Context && (Context == Shown.Get() || Context == ShownWon.Get() || Context == ShownEnd.Get() || Context == ShownSay.Get() || Context == ShownBoard.Get()))
        {
            Stack.IncrementCode();
            return;
        }
        if (FinishedOG)
            FinishedOG(Context, Stack, Ret);
    }

    static UObject* Make(UObject* Player, int Mode, bool bWon)
    {
        auto Path = Mode == 1 ? L"/Game/UI/Frontend/Showdown/ShowdownScoringHUD.ShowdownScoringHUD_C" : L"/Game/UI/Competitive/Arena/ArenaScoringHUD.ArenaScoringHUD_C";
        auto Class = FindObject<UClass>(Path);
        auto LibraryClass = FindClass("WidgetBlueprintLibrary");
        auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
        auto Create = Library ? Library->GetFunction("Create") : nullptr;
        if (!Class || !Create)
        {
            Note("The game's points counter is not available (class %s, library %s).", Class ? "ok" : "MISSING", Create ? "ok" : "MISSING");
            return nullptr;
        }
        auto Widget = Library->Call<UObject*>(Create, (UObject*)Player, (UClass*)Class, (UObject*)Player);
        if (!Widget)
        {
            Note("The game refused to create the points counter.");
            return nullptr;
        }
        if (auto Fn = Widget->GetFunction("AddToViewport"))
            Widget->Call<void>(Fn, (int32)1000);
        if (auto Fn = Widget->GetFunction("SetPositionInViewport"))
            Widget->Call<void>(Fn, bWon ? FPoint{ FConfiguration::PointsWonX, FConfiguration::PointsWonY } : FPoint{ FConfiguration::PointsScreenX, FConfiguration::PointsScreenY }, false);
        if (auto Fn = Widget->GetFunction("SetAnchorsInViewport"))
            Widget->Call<void>(Fn, bWon ? FAnchorPair{ { 1.f, 0.5f }, { 1.f, 0.5f } } : FAnchorPair{ { 0.f, 1.f }, { 0.f, 1.f } });
        if (auto Fn = Widget->GetFunction("SetAlignmentInViewport"))
            Widget->Call<void>(Fn, bWon ? FPoint{ 1.f, 0.5f } : FPoint{ 0.f, 1.f });
        if (bWon)
        {
            Show(Part(Widget, "HUDPointCounter"), Collapsed);
            Show(Part(Widget, "CommonBorder_PointsContainer"), Collapsed);
            Show(Widget, HitTestInvisible);
            Note("Message of the points won created: %s.", Part(Widget, "Text_PointCount") ? "ok" : "MISSING");
            return Widget;
        }
        int Boxes = 0;
        auto Box = Part(Widget, "HUDPointCounter");
        for (int i = 0; i < 6 && Box; i++)
        {
            auto Up = Box->GetFunction("GetParent");
            Box = Up ? Box->Call<UObject*>(Up) : nullptr;
            if (auto Fn = Box ? Box->GetFunction("SetRenderTranslation") : nullptr)
            {
                Box->Call<void>(Fn, FPoint{ 0.f, 0.f });
                Boxes++;
            }
        }
        for (auto Name : { "PointCounterContent", "ProgressDefault", "ProgressMobile" })
            if (auto Content = Part(Widget, Name))
                if (auto Fn = Content->GetFunction("SetRenderTranslation"))
                    Content->Call<void>(Fn, FPoint{ 0.f, 0.f });
        Note("Counter placed at %.0f, %.0f from the bottom left corner (%d box(es) set straight).", FConfiguration::PointsScreenX, FConfiguration::PointsScreenY, Boxes);
        Note("Points counter created for %s: counter %s, message %s.", Mode == 1 ? "the Tournament" : "Arena", Part(Widget, "HUDPointCounter") ? "ok" : "MISSING",
             Part(Widget, "Text_PointCount") ? "ok" : "MISSING");
        return Widget;
    }

    static float EndUntil = 0.f;
    static void TakeSummaryAway();

    static void ShowPoints(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        const int Mode = _wtoi(Fields[1].c_str()) == 1 ? 1 : 0;
        const int Won = _wtoi(Fields[4].c_str());
        const float Now = (float)GetTickCount64() / 1000.f;
        if (Now > EndUntil && ShownEnd.Get())
            TakeSummaryAway();

        auto Widget = Shown.Get();
        if (Widget)
        {
            auto Fn = Widget->GetFunction("IsInViewport");
            if (ShownMode != Mode || (Fn && !Widget->Call<bool>(Fn)))
            {
                if (auto Remove = Widget->GetFunction("RemoveFromParent"))
                    Widget->Call<void>(Remove);
                Widget = nullptr;
            }
        }
        if (!Widget)
        {
            static int Tries = 0;
            if (++Tries > 20)
                return;
            Widget = Make(Player, Mode, false);
            Shown = Widget ? TWeakObjectPtr<UObject>(Widget) : TWeakObjectPtr<UObject>(-1, 0);
            ShownMode = Mode;
            if (!Widget)
                return;
            auto Container = Part(Widget, "CommonBorder_PointsContainer");
            Show(Container, Collapsed);
            if (auto Fn = Container ? Container->GetFunction("SetRenderOpacity") : nullptr)
                Container->Call<void>(Fn, 0.f);
        }

        Show(Widget, HitTestInvisible);
        auto Counter = Part(Widget, "HUDPointCounter");
        Show(Counter, HitTestInvisible);
        if (Counter)
        {
            if (auto Fn = Mode == 1 ? Counter->GetFunction("OnPointTextSet") : nullptr)
                Counter->Call<void>(Fn, true);
            Write(Part(Counter, "Text_ScoreValue"), Fields[2]);
            Show(Part(Counter, "Text_DebugId"), Collapsed);
            Show(Part(Counter, "Image_ArenaDivision"), Collapsed);
        }

        Show(Part(Widget, "CommonBorder_PointsContainer"), Collapsed);
        auto Message = ShownWon.Get();
        if (Won != 0)
        {
            static int WonMode = -1, WonTries = 0;
            auto OnScreen = Message ? Message->GetFunction("IsInViewport") : nullptr;
            if (Message && (WonMode != Mode || (OnScreen && !Message->Call<bool>(OnScreen))))
            {
                if (auto Fn = Message->GetFunction("RemoveFromParent"))
                    Message->Call<void>(Fn);
                Message = nullptr;
            }
            if (!Message && ++WonTries <= 20)
            {
                Message = Make(Player, Mode, true);
                ShownWon = Message ? TWeakObjectPtr<UObject>(Message) : TWeakObjectPtr<UObject>(-1, 0);
                WonMode = Mode;
            }
            if (!Message)
                return;
            Write(Part(Message, "Text_PointCount"), (Won > 0 ? L"+" : L"") + Fields[4]);
            Write(Part(Message, "Text_ScoreDesc"), Fields[5].c_str());
            Show(Part(Message, "CommonBorder_PointsContainer"), HitTestInvisible);
            AlertUntil = Now + 3.5f;
            if (auto Fn = Message->GetFunction("OnPointScored"))
                Message->Call<void>(Fn);
            Note("%+d shown, total %S.", Won, Fields[2].c_str());
        }
        else if (Message && Now > AlertUntil)
            Show(Part(Message, "CommonBorder_PointsContainer"), Collapsed);
    }

    static void TakeSummaryAway()
    {
        auto Widget = ShownEnd.Get();
        if (auto Fn = Widget ? Widget->GetFunction("RemoveFromParent") : nullptr)
            Widget->Call<void>(Fn);
        ShownEnd = TWeakObjectPtr<UObject>(-1, 0);
    }

    static void ShowSummary(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        if (Fields[1] == L"HOLD")
        {
            auto Widget = ShownEnd.Get();
            auto Animation = Part(Widget, "ScoreAnimation");
            if (auto Fn = Animation ? Widget->GetFunction("PauseAnimation") : nullptr)
                Widget->Call<float>(Fn, Animation);
            return;
        }
        if (Fields.size() < 7)
            return;
        TakeSummaryAway();
        auto Widget = Make(Player, ShownMode == 1 ? 1 : 0, true);
        if (!Widget)
            return;
        ShownEnd = TWeakObjectPtr<UObject>(Widget);
        if (auto Fn = Widget->GetFunction("SetPositionInViewport"))
            Widget->Call<void>(Fn, FPoint{ 0.f, 0.f }, false);
        if (auto Fn = Widget->GetFunction("SetAnchorsInViewport"))
            Widget->Call<void>(Fn, FAnchorPair{ { 0.5f, 0.24f }, { 0.5f, 0.24f } });
        if (auto Fn = Widget->GetFunction("SetAlignmentInViewport"))
            Widget->Call<void>(Fn, FPoint{ 0.5f, 0.5f });
        const int Elims = _wtoi(Fields[3].c_str());
        Write(Part(Widget, "Text_PointCount"), Fields[2] == L"1" ? std::wstring(L"VICTORY") : L"TOP " + Fields[2]);
        Write(Part(Widget, "Text_ScoreDesc"), std::to_wstring(Elims) + (Elims > 1 ? L" eliminations   " : L" elimination   ") + (Fields[4][0] == L'-' ? L"" : L"+") + Fields[4] + L" points   Total " + Fields[5]
              + (Fields[6] == L"1" ? L"   NEW RECORD" : L""));
        Show(Part(Widget, "CommonBorder_PointsContainer"), HitTestInvisible);
        if (auto Fn = Widget->GetFunction("OnPointScored"))
            Widget->Call<void>(Fn);
        EndUntil = (float)GetTickCount64() / 1000.f + 12.f;
        Note("Summary of the match shown: place %S, %d elimination(s), +%S.", Fields[2].c_str(), Elims, Fields[4].c_str());
    }

    struct FSaid { std::wstring Title, Line; float Until; bool bCanWait; };
    static std::vector<FSaid> ToSay;
    static float SayUntil = 0.f;

    static void NoteBoxes(UObject* Widget)
    {
        static bool bDone = false;
        if (bDone)
            return;
        bDone = true;
        for (auto Which : { "Text_PointCount", "Text_ScoreDesc" })
        {
            std::string Line;
            auto Box = Part(Widget, Which);
            for (int i = 0; i < 8 && Box && Box->Class; i++)
            {
                const auto Class = Box->Class->Name.ToString(), Name = Box->Name.ToString();
                Line += std::string(Class.begin(), Class.end()) + " " + std::string(Name.begin(), Name.end()) + " < ";
                auto Up = Box->GetFunction("GetParent");
                Box = Up ? Box->Call<UObject*>(Up) : nullptr;
            }
            Note("%s: %s", Which, Line.c_str());
        }
    }

    static UObject* MakeHeld(UObject* Player, FPoint Anchor, FPoint Pivot, FPoint Position, float Scale)
    {
        auto Widget = Make(Player, ShownMode == 1 ? 1 : 0, true);
        if (!Widget)
            return nullptr;
        if (auto Fn = Widget->GetFunction("SetPositionInViewport"))
            Widget->Call<void>(Fn, Position, false);
        if (auto Fn = Widget->GetFunction("SetAnchorsInViewport"))
            Widget->Call<void>(Fn, FAnchorPair{ Anchor, Anchor });
        if (auto Fn = Widget->GetFunction("SetAlignmentInViewport"))
            Widget->Call<void>(Fn, Pivot);
        if (auto Fn = Widget->GetFunction("SetRenderTransformPivot"))
            Widget->Call<void>(Fn, Pivot);
        if (auto Fn = Widget->GetFunction("SetRenderScale"))
            Widget->Call<void>(Fn, FPoint{ Scale, Scale });
        auto Animation = Part(Widget, "ScoreAnimation");
        auto Play = Animation ? Widget->GetFunction("PlayAnimation") : nullptr;
        if (Play)
            Widget->Call<UObject*>(Play, Animation, 1.f, (int32)1, (uint8)0, 0.0001f, false);
        NoteBoxes(Widget);
        Note("Held message created at %.2f, %.2f, scale %.2f, animation %s.", Anchor.X, Anchor.Y, Scale, Play ? "ok" : "MISSING");
        return Widget;
    }

    static void OneText(UObject* Widget, const std::wstring& Text, uint8 Side)
    {
        auto Number = Part(Widget, "Text_PointCount"), Block = Part(Widget, "Text_ScoreDesc");
        Write(Number, L"");
        Show(Number, Collapsed);
        if (auto Fn = Block ? Block->GetFunction("SetJustification") : nullptr)
            Block->Call<void>(Fn, Side);
        Write(Block, Text);
    }

    static bool OnTheScreen(UObject* Widget)
    {
        auto Fn = Widget ? Widget->GetFunction("IsInViewport") : nullptr;
        return Widget && (!Fn || Widget->Call<bool>(Fn));
    }

    static void TakeAway(TWeakObjectPtr<UObject>& Which)
    {
        auto Widget = Which.Get();
        if (auto Fn = Widget ? Widget->GetFunction("RemoveFromParent") : nullptr)
            Widget->Call<void>(Fn);
        Which = TWeakObjectPtr<UObject>(-1, 0);
    }

    static std::wstring Place(const std::wstring& Name)
    {
        if (Name.empty() || Name[0] != L'#')
            return Name;
        static const struct { const wchar_t *Code, *Name; } Sides[] = {
            { L"#N", L"the north of the map" },
            { L"#S", L"the south of the map" },
            { L"#E", L"the east of the map" },
            { L"#W", L"the west of the map" },
            { L"#NE", L"the north-east of the map" },
            { L"#NW", L"the north-west of the map" },
            { L"#SE", L"the south-east of the map" },
            { L"#SW", L"the south-west of the map" },
        };
        for (auto& S : Sides)
            if (Name == S.Code)
                return S.Name;
        return L"the middle of the map";
    }

    static void HearSay(const std::vector<std::wstring>& Fields)
    {
        if (Fields.size() < 4)
            return;
        const std::wstring &Key = Fields[2], &More = Fields[3];
        const float Now = (float)GetTickCount64() / 1000.f;
        FSaid S{ L"", L"", Now + 60.f, true };
        if (Key == L"START")
        {
            S.Title = L"INFINITE LATEGAME";
            S.Line = L"Eliminated? You are back in the air after " + More + L" seconds";
        }
        else if (Key == L"ZONE")
        {
            S.Title = L"THE ZONE IS MOVING";
            S.Line = L"Heading for " + Place(More);
        }
        else if (Key == L"CLEANSOON")
        {
            S.Title = L"BIG CLEAN-UP IN 1 MINUTE";
            if (More != L"60")
                S.Title = L"BIG CLEAN-UP IN " + More + L" S";
            S.Line = L"Every item on the ground and every build will disappear";
        }
        else if (Key == L"CLEAN")
        {
            S.Title = L"BIG CLEAN-UP";
            S.Line = L"The chests are full again";
        }
        else if (Key == L"JOIN")
        {
            S.Title = More + (L" JOINS THE MATCH");
            S.Line = L"A bot makes room";
            S.Until = Now + 15.f;
        }
        else if (Key == L"LEAD")
        {
            S.Title = More + (L" TAKES THE LEAD");
            S.Line = L"of the elimination leaderboard";
            S.Until = Now + 12.f;
        }
        else if (Key == L"RULES")
        {
            const int Which = _wtoi(More.c_str());
            S.Title = Which == 1 ? L"ONE SHOT" : Which == 2 ? (L"SOLID GOLD") : Which == 4 ? (L"NO BUILDING") : L"ARSENAL";
            S.Line = Which == 1 ? (L"50 health, low gravity: one bullet is enough")
                   : Which == 4 ? (L"Nobody builds, neither do the bots")
                   : Which == 2 ? (L"Every gun is legendary")
                                : (L"Each elimination changes your gun");
        }
        else if (Key == L"HEADS")
        {
            S.Title = L"HEADSHOTS ONLY";
            S.Line = L"A hit in the body does nothing";
        }
        else if (Key == L"GUN")
        {
            for (size_t i = 0; i < ToSay.size();)
                if (ToSay[i].Title.rfind(L"GUN ", 0) == 0) ToSay.erase(ToSay.begin() + i); else i++;
            S.Title = L"GUN " + More;
            S.Line = L"One elimination, and you get the next one";
            S.Until = Now + 6.f;
        }
        else if (Key == L"ARSENALWON")
        {
            S.Title = More + (L" FINISHES THE ARSENAL");
            S.Line = L"and starts again with the first gun";
            S.Until = Now + 15.f;
        }
        else if (Key == L"RESTART")
        {
            S.Title = L"THE SERVER RESTARTS IN 1 MINUTE";
            S.Line = L"A new match begins right after";
        }
        else
            return;
        ToSay.push_back(S);
        if (ToSay.size() > 6)
            ToSay.erase(ToSay.begin());
    }

    static bool Countdown(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        static TWeakObjectPtr<UObject> Mine{ -1, 0 };
        if (Fields.size() < 4 || Fields[2] != L"BACKIN")
            return false;
        const int Left = _wtoi(Fields[3].c_str());
        const bool bThere = Mine.Get() && Mine.Get() == ShownSay.Get() && OnTheScreen(Mine.Get());
        if (Left <= 0)
        {
            if (bThere)
                TakeAway(ShownSay);
            SayUntil = 0.f;
            return true;
        }
        if (!bThere)
        {
            TakeAway(ShownSay);
            auto Widget = MakeHeld(Player, { 0.5f, FConfiguration::SayHeight }, { 0.5f, 0.5f }, { 0.f, 0.f }, FConfiguration::SayScale);
            if (!Widget)
                return true;
            ShownSay = Mine = TWeakObjectPtr<UObject>(Widget);
        }
        SayUntil = (float)GetTickCount64() / 1000.f + 1.6f;
        OneText(ShownSay.Get(), std::wstring(L"ELIMINATED\nBack in ") + std::to_wstring(Left), 1);
        Show(Part(ShownSay.Get(), "CommonBorder_PointsContainer"), HitTestInvisible);
        return true;
    }

    static void SayNext(UObject* Player)
    {
        const float Now = (float)GetTickCount64() / 1000.f;
        if (Now < SayUntil)
            return;
        while (!ToSay.empty() && Now > ToSay.front().Until)
            ToSay.erase(ToSay.begin());
        if (ToSay.empty())
        {
            if (ShownSay.Get())
                TakeAway(ShownSay);
            return;
        }
        const FSaid S = ToSay.front();
        ToSay.erase(ToSay.begin());
        TakeAway(ShownSay);
        auto Widget = MakeHeld(Player, { 0.5f, FConfiguration::SayHeight }, { 0.5f, 0.5f }, { 0.f, 0.f }, FConfiguration::SayScale);
        if (!Widget)
            return;
        ShownSay = TWeakObjectPtr<UObject>(Widget);
        SayUntil = Now + FConfiguration::SaySeconds;
        OneText(Widget, S.Title + L"\n" + S.Line, 1);
        Show(Part(Widget, "CommonBorder_PointsContainer"), HitTestInvisible);
    }

    static void ShowBoard(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        if (Fields.size() < 6)
            return;
        auto Widget = ShownBoard.Get();
        if (!OnTheScreen(Widget))
        {
            static int Tries = 0;
            TakeAway(ShownBoard);
            if (++Tries > 40)
                return;
            Widget = MakeHeld(Player, { 0.f, 0.f }, { 0.f, 0.f }, { FConfiguration::BoardX, FConfiguration::BoardY }, FConfiguration::BoardScale);
            if (!Widget)
                return;
            ShownBoard = TWeakObjectPtr<UObject>(Widget);
        }
        const int Rank = _wtoi(Fields[2].c_str()), Left = _wtoi(Fields[5].c_str());
        std::wstring Rows = L"ELIMINATIONS\n";
        int Row = 0;
        for (size_t i = 6; i + 1 < Fields.size(); i += 2)
        {
            Row++;
            Rows += (Row == Rank ? L"> " : L"") + std::to_wstring(Row) + L".  " + Fields[i] + L"   " + Fields[i + 1] + L"\n";
        }
        if (Rank > Row)
            Rows += L"> " + std::to_wstring(Rank) + L".  You   " + Fields[3] + L"\n";
        wchar_t Clock[64];
        swprintf_s(Clock, L"New zone in %d:%02d", Left / 60, Left % 60);
        Rows += Clock;
        OneText(Widget, Rows, 0);
        Show(Part(Widget, "CommonBorder_PointsContainer"), HitTestInvisible);
        Show(Widget, HitTestInvisible);
    }

    static void InfiniteGuarded(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        static int InfiniteFaults = 0;
        if (InfiniteFaults > 3)
            return;
        __try
        {
            if (Fields[1] == L"SAY" && Countdown(Player, Fields))
                return;
            if (Fields[1] == L"SAY")
                HearSay(Fields);
            else if (Fields[1] == L"TOP")
                ShowBoard(Player, Fields);
            SayNext(Player);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InfiniteFaults++;
            Note("The announcements or the leaderboard failed (%d).", InfiniteFaults);
        }
    }

    static void ShowSummaryGuarded(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        __try
        {
            ShowSummary(Player, Fields);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            Faults++;
        }
    }

    static void Look()
    {
        static int Looks = 0;
        auto Widget = Shown.Get();
        if (Widget && ++Looks % 5 == 0 && Looks <= 20)
        {
            auto Visible = Widget->GetFunction("IsVisible"), Wanted = Widget->GetFunction("GetDesiredSize");
            auto Counter = Part(Widget, "HUDPointCounter");
            auto CounterVisible = Counter ? Counter->GetFunction("IsVisible") : nullptr;
            const FPoint Size = Wanted ? Widget->Call<FPoint>(Wanted) : FPoint{};
            Note("The counter is %s, its number %s, size %.0f x %.0f.", Visible && Widget->Call<bool>(Visible) ? "visible" : "NOT visible",
                 CounterVisible && Counter->Call<bool>(CounterVisible) ? "visible" : "NOT visible", Size.X, Size.Y);
        }
    }

    struct FSpot { float X, Y, Z; };
    struct alignas(16) FPlace { float Turn[4] = { 0.f, 0.f, 0.f, 1.f }, At[4] = {}, Scale[4] = { 1.f, 1.f, 1.f, 0.f }; };
    struct FColor4 { float R, G, B, A; };
    struct FEdges { float Left, Top, Right, Bottom; };
    struct FBlend { UObject* Object; void* Interface; };
    struct FMark { TWeakObjectPtr<UObject> Pawn{ -1, 0 }, Arrow{ -1, 0 }; std::vector<TWeakObjectPtr<UObject>> Bodies; };
    static std::vector<FMark> MarksShown;
    static TWeakObjectPtr<UObject> RedView{ -1, 0 };
    static TWeakObjectPtr<UObject> RedPaint{ -1, 0 };
    enum { InterrogatedStencil = 13 };

    static void Outline(UObject* Pawn, int Stencil)
    {
        static auto MeshClass = FindClass("SkeletalMeshComponent");
        auto List = Pawn->GetFunction("K2_GetComponentsByClass");
        if (!List || !MeshClass)
            return;
        auto Meshes = Pawn->Call<TArray<UObject*>>(List, (UClass*)MeshClass);
        for (int i = 0; i < Meshes.Num(); i++)
        {
            auto Mesh = Meshes[i];
            if (!Mesh)
                continue;
            if (auto Fn = Mesh->GetFunction("SetCustomDepthStencilValue"))
                Mesh->Call<void>(Fn, (int32)Stencil);
            if (auto Fn = Mesh->GetFunction("SetRenderCustomDepth"))
                Mesh->Call<void>(Fn, Stencil != 0);
        }
        Meshes.Free();
    }

    static UObject* AddPart(UObject* Owner, const char* ClassName, float Height)
    {
        auto Class = FindClass(ClassName);
        auto Fn = Owner->GetFunction("AddComponentByClass");
        FPlace Place;
        Place.At[2] = Height;
        return Class && Fn ? Owner->Call<UObject*>(Fn, (UClass*)Class, false, Place, false) : nullptr;
    }

    static void RemovePart(TWeakObjectPtr<UObject>& Which)
    {
        if (auto Component = Which.Get())
            if (auto Fn = Component->GetFunction("K2_DestroyComponent"))
                Component->Call<void>(Fn, Component);
        Which = TWeakObjectPtr<UObject>(-1, 0);
    }

    static UObject* Arrow(UObject* Player, UObject* Pawn)
    {
        auto Class = FindObject<UClass>(L"/Game/Athena/HUD/LTM/Respawn/RespawnPB_HUD_Marker.RespawnPB_HUD_Marker_C");
        auto LibraryClass = FindClass("WidgetBlueprintLibrary");
        auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
        auto Create = Library ? Library->GetFunction("Create") : nullptr;
        auto Widget = Class && Create ? Library->Call<UObject*>(Create, Player, (UClass*)Class, Player) : nullptr;
        auto Out = Widget ? AddPart(Pawn, "WidgetComponent", 135.f) : nullptr;
        if (!Out)
            return nullptr;
        if (auto Image = Part(Widget, "Image_Indicator"))
        {
            if (auto Fn = Image->GetFunction("SetColorAndOpacity"))
                Image->Call<void>(Fn, FColor4{ 1.f, 0.f, 0.02f, 1.f });
            if (auto Fn = Image->GetFunction("SetBrushSize"))
                Image->Call<void>(Fn, FPoint{ 44.f, 44.f });
            auto Slot = Part(Image, "Slot");
            if (auto Fn = Slot ? Slot->GetFunction("SetPadding") : nullptr)
                Slot->Call<void>(Fn, FEdges{});
        }
        if (auto Fn = Out->GetFunction("SetWidgetSpace"))
            Out->Call<void>(Fn, (uint8)1);
        if (auto Fn = Out->GetFunction("SetDrawAtDesiredSize"))
            Out->Call<void>(Fn, true);
        if (auto Fn = Out->GetFunction("SetPivot"))
            Out->Call<void>(Fn, FPoint{ 0.5f, 1.f });
        if (auto Fn = Out->GetFunction("SetWidget"))
            Out->Call<void>(Fn, Widget);
        return Out;
    }

    static bool HoldStill(UObject* Paint)
    {
        auto Fn = Paint ? Paint->GetFunction("SetScalarParameterValue") : nullptr;
        const float Time = (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
        if (!Fn || Time < 1.f)
            return false;
        Paint->Call<void>(Fn, FName(L"PulseRate"), 0.25f / Time);
        return true;
    }

    struct FWeighted { float Weight; UObject* Object; };
    struct FSwapped { TWeakObjectPtr<UObject> Owner{ -1, 0 }, Original{ -1, 0 }, Copy{ -1, 0 }; float Rate = 0.f; };
    static std::vector<FSwapped> Swapped;

    static TArray<FWeighted>* Effects(UObject* Owner)
    {
        static const uint32 Inside = []
        {
            auto Struct = FindStruct("PostProcessSettings");
            return Struct ? Struct->GetOffset("WeightedBlendables") : (uint32)-1;
        }();
        const uint32 Settings = Owner->GetOffset("Settings");
        return Settings == (uint32)-1 || Inside == (uint32)-1 ? nullptr : (TArray<FWeighted>*)(__int64(Owner) + Settings + Inside);
    }

    static void HoldOutline()
    {
        static auto ComponentClass = FindClass("PostProcessComponent");
        static auto VolumeClass = FindClass("PostProcessVolume");
        static auto DynamicClass = FindClass("MaterialInstanceDynamic");
        static auto InstanceClass = FindClass("MaterialInstance");
        static auto LibraryClass = FindClass("KismetMaterialLibrary");
        auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
        auto Make = Library ? Library->GetFunction("CreateDynamicMaterialInstance") : nullptr;
        std::string Seen;
        int Owners = 0;
        for (int i = 0; i < TUObjectArray::Num(); i++)
        {
            auto Owner = (UObject*)TUObjectArray::GetObjectByIndex(i);
            if (!Owner || !Owner->Class || Owner->IsDefaultObject() || !((ComponentClass && Owner->IsA(ComponentClass)) || (VolumeClass && Owner->IsA(VolumeClass))))
                continue;
            auto List = Effects(Owner);
            if (!List || !List->GetData() || List->Num() <= 0 || List->Num() > 64)
                continue;
            Owners++;
            for (int j = 0; j < List->Num(); j++)
            {
                auto& One = List->GetData()[j];
                if (!One.Object)
                    continue;
                auto Base = One.Object;
                for (int Up = 0; Up < 4 && Base && InstanceClass && Base->IsA(InstanceClass); Up++)
                    Base = Part(Base, "Parent");
                const auto Name = Base ? Base->Name.ToString() : decltype(Base->Name.ToString())();
                if (Seen.find(Name.c_str()) == std::string::npos && Seen.size() < 300)
                    Seen += std::string(" ") + Name.c_str();
                if (Name.find("SkinAndMeshOutline") == Name.npos)
                    continue;
                FSwapped S;
                S.Owner = TWeakObjectPtr<UObject>(Owner);
                S.Original = TWeakObjectPtr<UObject>(One.Object);
                if (DynamicClass && One.Object->IsA(DynamicClass))
                {
                    if (auto Get = One.Object->GetFunction("K2_GetScalarParameterValue"))
                        S.Rate = One.Object->Call<float>(Get, FName(L"PulseRate"));
                }
                else if (auto Copy = Make ? Library->Call<UObject*>(Make, (UObject*)UWorld::GetWorld(), One.Object, FName(), (uint8)0) : nullptr)
                {
                    S.Copy = TWeakObjectPtr<UObject>(Copy);
                    One.Object = Copy;
                }
                else
                    continue;
                Swapped.push_back(S);
            }
        }
        Note("Outline of the game held still in %d place(s), %d looked at. Effects there:%s", (int)Swapped.size(), Owners, Seen.c_str());
    }

    static void FreeOutline()
    {
        for (auto& S : Swapped)
        {
            auto Owner = S.Owner.Get();
            auto Original = S.Original.Get();
            auto Copy = S.Copy.Get();
            if (Original && !Copy)
            {
                if (auto Fn = Original->GetFunction("SetScalarParameterValue"))
                    Original->Call<void>(Fn, FName(L"PulseRate"), S.Rate);
            }
            else if (auto List = Owner && Original ? Effects(Owner) : nullptr)
                for (int j = 0; j < List->Num() && j < 64; j++)
                    if (List->GetData()[j].Object == Copy)
                        List->GetData()[j].Object = Original;
        }
        Swapped.clear();
    }

    static bool HoldRed()
    {
        for (auto& S : Swapped)
            HoldStill(S.Copy.Get() ? S.Copy.Get() : S.Original.Get());
        return HoldStill(RedPaint.Get());
    }

    static void Redden(UObject* Pawn, FMark& Mark)
    {
        static auto MeshClass = FindClass("SkeletalMeshComponent");
        auto List = Pawn->GetFunction("K2_GetComponentsByClass");
        if (!List || !MeshClass)
            return;
        auto Meshes = Pawn->Call<TArray<UObject*>>(List, (UClass*)MeshClass);
        for (int i = 0; i < Meshes.Num() && Mark.Bodies.size() < 8; i++)
        {
            auto Mesh = Meshes[i];
            auto Asset = Part(Mesh, "SkeletalMesh");
            auto Visible = Mesh ? Mesh->GetFunction("IsVisible") : nullptr;
            if (!Asset || !Visible || !Mesh->Call<bool>(Visible))
                continue;
            UObject* Leader = nullptr;
            const uint32 Lead = Mesh->GetOffset("MasterPoseComponent");
            if (Lead != (uint32)-1)
                Leader = ((TWeakObjectPtr<UObject>*)(__int64(Mesh) + Lead))->Get();
            auto Body = AddPart(Pawn, "SkeletalMeshComponent", 0.f);
            if (!Body)
                continue;
            Mark.Bodies.push_back(TWeakObjectPtr<UObject>(Body));
            if (auto Fn = Body->GetFunction("SetRenderInMainPass"))
                Body->Call<void>(Fn, false);
            if (auto Fn = Body->GetFunction("SetCastShadow"))
                Body->Call<void>(Fn, false);
            if (auto Fn = Body->GetFunction("SetCollisionEnabled"))
                Body->Call<void>(Fn, (uint8)0);
            if (auto Fn = Body->GetFunction("K2_AttachToComponent"))
                Body->Call<bool>(Fn, Mesh, FName(), (uint8)2, (uint8)2, (uint8)2, false);
            if (auto Fn = Body->GetFunction("SetSkeletalMesh"))
                Body->Call<void>(Fn, Asset, true);
            if (auto Fn = Body->GetFunction("SetMasterPoseComponent"))
                Body->Call<void>(Fn, Leader ? Leader : Mesh, true);
            if (auto Fn = Body->GetFunction("SetCustomDepthStencilValue"))
                Body->Call<void>(Fn, (int32)InterrogatedStencil);
            if (auto Fn = Body->GetFunction("SetRenderCustomDepth"))
                Body->Call<void>(Fn, true);
        }
        Meshes.Free();
    }

    static int RedUndone = 0;
    static bool StillRed(FMark& Mark)
    {
        for (auto& B : Mark.Bodies)
        {
            auto Body = B.Get();
            const uint32 Offset = Body ? Body->GetOffset("CustomDepthStencilValue") : (uint32)-1;
            if (!Body || (Offset != (uint32)-1 && *(int32*)(__int64(Body) + Offset) != InterrogatedStencil))
                return false;
        }
        return true;
    }

    static bool SeeRed(UObject* Player)
    {
        auto Pawn = Part(Player, "Pawn");
        auto Material = (UObject*)FindObject<UObject>(L"/Game/Creative/Items/Gameplay/Interrogate/M_Interrogate_PP_Stencil.M_Interrogate_PP_Stencil");
        auto Values = (UObject*)FindObject<UObject>(L"/Game/Creative/Items/Gameplay/Interrogate/MPC_Interrogate_StencilOnly.MPC_Interrogate_StencilOnly");
        auto LibraryClass = FindClass("KismetMaterialLibrary");
        auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
        auto SetNumber = Library ? Library->GetFunction("SetScalarParameterValue") : nullptr;
        auto SetPlace = Library ? Library->GetFunction("SetVectorParameterValue") : nullptr;
        auto View = Pawn && Material && Values && SetNumber && SetPlace ? AddPart(Pawn, "PostProcessComponent", 0.f) : nullptr;
        auto Add = View ? View->GetFunction("AddOrUpdateBlendable") : nullptr;
        if (!Add)
            return false;
        UObject* World = UWorld::GetWorld();
        auto Copy = Library->GetFunction("CreateDynamicMaterialInstance");
        if (auto Paint = Copy ? Library->Call<UObject*>(Copy, World, Material, FName(), (uint8)0) : nullptr)
        {
            RedPaint = TWeakObjectPtr<UObject>(Paint);
            Material = Paint;
        }
        FVector At = ((AActor*)Pawn)->K2_GetActorLocation();
        Library->Call<void>(SetPlace, World, Values, FName(L"OriginPositionWS"), FColor4{ (float)At.X, (float)At.Y, (float)At.Z, 0.f });
        const std::pair<const wchar_t*, float> Numbers[] = { { L"Duration", 0.6f }, { L"StencilDuration", FConfiguration::ScanSeconds + 2.f }, { L"Radius", FConfiguration::ScanRadius },
                                                            { L"ActivatedTimestamp", (float)UGameplayStatics::GetTimeSeconds(World) } };
        for (auto& N : Numbers)
            Library->Call<void>(SetNumber, World, Values, FName(N.first), N.second);
        View->Call<void>(Add, FBlend{ Material, (void*)(__int64(Material) + 0x28) }, 1.f);
        RedView = TWeakObjectPtr<UObject>(View);
        return true;
    }

    static void Unmark(FMark& M)
    {
        auto Pawn = M.Pawn.Get();
        if (Pawn && M.Bodies.empty())
            Outline(Pawn, 0);
        for (auto& B : M.Bodies)
            RemovePart(B);
        M.Bodies.clear();
        RemovePart(M.Arrow);
    }

    static void ShowMarks(UObject* Player, const std::wstring& Text)
    {
        std::vector<FSpot> Spots;
        for (const wchar_t* At = Text.c_str(); At && *At;)
        {
            FSpot S{};
            if (swscanf_s(At, L"%f,%f,%f", &S.X, &S.Y, &S.Z) == 3)
                Spots.push_back(S);
            At = wcschr(At, L';');
            if (At)
                At++;
        }
        std::vector<UObject*> Chosen;
        int Seen = 0;
        static auto PawnClass = FindClass("FortPlayerPawn");
        if (!Spots.empty() && PawnClass)
        {
            TArray<AActor*> Found;
            UGameplayStatics::GetAllActorsOfClass(UWorld::GetWorld(), PawnClass, &Found);
            Seen = Found.Num();
            auto Own = Part(Player, "Pawn");
            std::set<int> Taken;
            for (auto& S : Spots)
            {
                int Best = -1;
                float BestD = 600.f * 600.f;
                for (int i = 0; i < Found.Num(); i++)
                {
                    if (!Found[i] || (UObject*)Found[i] == Own || Taken.count(i))
                        continue;
                    FVector P = Found[i]->K2_GetActorLocation();
                    const float X = (float)P.X - S.X, Y = (float)P.Y - S.Y, Z = (float)P.Z - S.Z, D = X * X + Y * Y + Z * Z;
                    if (D < BestD)
                    {
                        BestD = D;
                        Best = i;
                    }
                }
                if (Best >= 0)
                {
                    Taken.insert(Best);
                    Chosen.push_back((UObject*)Found[Best]);
                }
            }
            Found.Free();
        }
        for (size_t i = 0; i < MarksShown.size();)
        {
            auto Pawn = MarksShown[i].Pawn.Get();
            bool bStays = false;
            for (auto C : Chosen)
                bStays |= Pawn && C == Pawn;
            if (bStays)
            {
                i++;
                continue;
            }
            Unmark(MarksShown[i]);
            MarksShown.erase(MarksShown.begin() + i);
        }
        if (Chosen.empty())
        {
            if (RedView.Get())
                Note("The marks are over: the game took the red off %d time(s) meanwhile.", RedUndone);
            RemovePart(RedView);
            FreeOutline();
        }
        bool bRed = RedView.Get() != nullptr;
        if (!Chosen.empty() && !bRed)
        {
            bRed = SeeRed(Player);
            RedUndone = 0;
            FreeOutline();
            HoldOutline();
        }
        const bool bStill = bRed && HoldRed();
        int Arrows = 0, Bodies = 0;
        const size_t Before = MarksShown.size();
        for (auto Pawn : Chosen)
        {
            FMark* Mark = nullptr;
            for (auto& M : MarksShown)
                if (M.Pawn.Get() == Pawn)
                    Mark = &M;
            if (!Mark)
            {
                MarksShown.emplace_back();
                Mark = &MarksShown.back();
                Mark->Pawn = TWeakObjectPtr<UObject>(Pawn);
                if (auto Fresh = Arrow(Player, Pawn))
                    Mark->Arrow = TWeakObjectPtr<UObject>(Fresh);
                Redden(Pawn, *Mark);
            }
            else if (!StillRed(*Mark))
                RedUndone++;
            if (Mark->Bodies.empty())
                Outline(Pawn, InterrogatedStencil);
            Bodies += (int)Mark->Bodies.size();
            Arrows += Mark->Arrow.Get() != nullptr;
        }
        if (MarksShown.size() > Before)
            Note("Shakedown: %d guard(s) sent, %d person(s) known here, %d marked, %d with an arrow, %d body part(s) in red, red view %s, %s.", (int)Spots.size(), Seen, (int)Chosen.size(), Arrows, Bodies, bRed ? "ok" : "MISSING", bStill ? "held still" : "STILL BEATING");
    }

    static void ShowMarksGuarded(UObject* Player, const std::wstring& Text)
    {
        static int MarkFaults = 0;
        if (MarkFaults > 3)
            return;
        __try
        {
            ShowMarks(Player, Text);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            MarkFaults++;
            Note("The marks of the shakedown failed (%d).", MarkFaults);
        }
    }

    static void ShowPointsGuarded(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        __try
        {
            ShowPoints(Player, Fields);
            Look();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            Faults++;
        }
    }

    static void FreeFromVenom(UObject* Player)
    {
        static ULONGLONG Next = 0;
        static UObject* MarkedPawn = nullptr;
        static int MarkFaults = 0;
        const ULONGLONG Now = GetTickCount64();
        if (Now < Next || MarkFaults > 2)
            return;
        Next = Now + 1900;
        __try
        {
            auto Pawn = Part(Player, "Pawn");
            const bool bMarked = Pawn && VenomGrab::IsMarked(Pawn) == 1;
            if (bMarked && MarkedPawn == Pawn)
                Note("The mark that cancels the powers had stayed: %s.", VenomGrab::TakeOff(Pawn) ? "taken off" : "could NOT be taken off");
            MarkedPawn = bMarked ? Pawn : nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            MarkFaults++;
        }
    }

    struct FOldRule { TWeakObjectPtr<UObject> List{ -1, 0 }; uint8 Type; bool bInAir; };
    static std::vector<FOldRule> OldRules;
    static void* ReturnsIn = nullptr;

    static void ForgetReturns()
    {
        for (auto& Old : OldRules)
            if (auto List = (UFortPlaylistAthena*)Old.List.Get())
            {
                List->RespawnType = Old.Type;
                if (List->HasbRespawnInAir())
                    List->bRespawnInAir = Old.bInAir;
            }
        OldRules.clear();
        ReturnsIn = nullptr;
    }

    static void AllowReturns(float Seconds)
    {
        ReturnsIn = (void*)UWorld::GetWorld();
        auto ListClass = FindClass("FortPlaylistAthena");
        for (int i = 0; ListClass && i < TUObjectArray::Num(); i++)
        {
            auto Object = TUObjectArray::GetObjectByIndex(i);
            if (!Object || !Object->IsA((UClass*)ListClass))
                continue;
            auto List = (UFortPlaylistAthena*)Object;
            if (!List->HasRespawnType() || (uint8)List->RespawnType > 0)
                continue;
            OldRules.push_back({ TWeakObjectPtr<UObject>((UObject*)Object), (uint8)List->RespawnType, List->HasbRespawnInAir() && (bool)List->bRespawnInAir });
            List->RespawnType = 1;
            if (List->HasbRespawnInAir())
                List->bRespawnInAir = true;
            if (List->HasRespawnHeight())
            {
                List->RespawnHeight.Curve.CurveTable = nullptr;
                List->RespawnHeight.Curve.RowName = FName();
                List->RespawnHeight.Value = 20000;
            }
            if (List->HasRespawnTime())
            {
                List->RespawnTime.Curve.CurveTable = nullptr;
                List->RespawnTime.Curve.RowName = FName();
                List->RespawnTime.Value = Seconds;
            }
        }
        Note("This game now knows that people come back: %d playlist(s) changed.", (int)OldRules.size());
    }

    static void PutCameraBack(UObject* Player)
    {
        auto Pawn = Part(Player, "Pawn");
        if (!Pawn)
            return;
        const uint32 StateAt = Player->GetOffset("StateName");
        const FName Playing(L"Playing");
        const bool bSpectates = StateAt != (uint32)-1 && ((FName*)(__int64(Player) + StateAt))->ComparisonIndex != Playing.ComparisonIndex;
        if (bSpectates)
        {
            Note("Alive, but the game was in the state '%s'.", ((FName*)(__int64(Player) + StateAt))->ToString().c_str());
            if (auto Fn = Player->GetFunction("ClientGotoState"))
                Player->Call<void>(Fn, FName(L"Playing"));
        }
        if (auto Fn = Player->GetFunction("ClientSpectatorCloseUI"))
            Player->Call<void>(Fn);
        if (auto Fn = Player->GetFunction("ClientSetSpectatorWaiting"))
            Player->Call<void>(Fn, false);
        const FName Screen(L"AthenaGameOverWidget_C");
        for (int i = 0; i < TUObjectArray::Num(); i++)
        {
            auto Object = TUObjectArray::GetObjectByIndex(i);
            if (!Object || !Object->Class || ((UObject*)Object->Class)->Name.ComparisonIndex != Screen.ComparisonIndex)
                continue;
            auto Active = Object->GetFunction("IsActivated");
            auto Close = Object->GetFunction("DeactivateWidget");
            if (Active && Close && Object->Call<bool>(Active))
            {
                Object->Call<void>(Close);
                Note("The eliminated screen was open: closed.");
            }
        }
        auto Look = Player->GetFunction("GetViewTarget");
        auto Turn = Player->GetFunction("SetViewTargetWithBlend");
        auto Seen = Look ? Player->Call<UObject*>(Look) : nullptr;
        if (Turn && Look && Seen != Pawn)
        {
            Player->Call<void>(Turn, Pawn, 0.f, (uint8)0, 0.f, false);
            Note("The camera was on %s: back on the player.", Seen ? Seen->Name.ToString().c_str() : "nothing");
        }
    }

    static bool ReturnsGuarded(UObject* Player, const std::vector<std::wstring>& Fields)
    {
        static int ReturnFaults = 0;
        const bool bRule = Fields[1] == L"RESPAWN", bBack = Fields[1] == L"BACK";
        if (ReturnFaults > 3)
            return bRule || bBack;
        __try
        {
            if (ReturnsIn && ReturnsIn != (void*)UWorld::GetWorld())
                ForgetReturns();
            if (bRule && !ReturnsIn)
                AllowReturns(Fields.size() > 2 ? (float)_wtof(Fields[2].c_str()) : 3.f);
            else if (bBack)
                PutCameraBack(Player);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            ReturnFaults++;
            Note("Coming back: fault %d.", ReturnFaults);
        }
        return bRule || bBack;
    }

    static void AimInTheAirGuarded(UObject* Player)
    {
        static int AimFaults = 0;
        if (AimFaults > 3)
            return;
        __try
        {
            static bool bGravity = false;
            if (!bGravity)
            {
                bGravity = true;
                Note("Low gravity x%.2f, jump x%.2f: %d of 3 numbers.", FConfiguration::OneShotGravity, FConfiguration::OneShotJump, LowGravity::Set(FConfiguration::OneShotGravity, FConfiguration::OneShotJump));
            }
            const uint32 At = Player->GetOffset("AcknowledgedPawn");
            auto Pawn = At == (uint32)-1 ? nullptr : GetFromOffset<UObject*>(Player, At);
            const bool bPerson = Pawn && AirAim::Person(Pawn);
            static int Turn = 0, Said = 0;
            if (Turn++ % 4)
                return;
            const int Count = AirAim::Guns();
            if (++Said <= 3)
                Note("Aiming in the air: person %s, %d gun(s).", !Pawn ? "not there" : bPerson ? "ok" : "NO SWITCH", Count);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            AimFaults++;
        }
    }

    static bool Read(UObject* Context, FFrame& Stack)
    {
        if (Stack.Code || !Stack.Locals)
            return false;
        auto& Text = *(TArray<wchar_t>*)Stack.Locals;
        if (Text.Num() < 7 || Text.Num() > 512 || !Text.GetData() || wcsncmp(Text.GetData(), L"STARK|", 6))
            return false;
        std::vector<std::wstring> Fields(1);
        for (int i = 0; i < Text.Num() && Text.GetData()[i]; i++)
        {
            const wchar_t C = Text.GetData()[i];
            if (C == L'|')
                Fields.emplace_back();
            else
                Fields.back() += C;
        }

        static bool bFar = false;
        if (!bFar)
        {
            bFar = true;
            char Hooks[512] = {};
            const int Changed = Grappler::ReachFurther(FConfiguration::GrapplerFlight, FConfiguration::GrapplerSpeed, Hooks, sizeof(Hooks));
            Note("Grappler reach set on %d hook(s).%s", Changed, Hooks);
        }
        FreeFromVenom(Context);
        if (Fields[1] == L"ONESHOT")
        {
            AimInTheAirGuarded(Context);
            return true;
        }
        if (ReturnsGuarded(Context, Fields))
            return true;
        if (Fields[1] == L"MARKS")
        {
            ShowMarksGuarded(Context, Fields.size() > 2 ? Fields[2] : std::wstring());
            return true;
        }
        InfiniteGuarded(Context, Fields);
        if (Fields[1] == L"SAY" || Fields[1] == L"TOP")
            return true;
        if (Faults > 3)
            return true;
        if (Fields[1] == L"END" || Fields[1] == L"HOLD")
        {
            ShowSummaryGuarded(Context, Fields);
            return true;
        }
        if (Fields.size() < 6)
            return true;
        const int Before = Faults;
        ShowPointsGuarded(Context, Fields);
        if (Faults != Before)
        {
            Note("The points counter failed (%d).", Faults);
            Shown = TWeakObjectPtr<UObject>(-1, 0);
            ShownWon = TWeakObjectPtr<UObject>(-1, 0);
        }
        return true;
    }

    static void ClientMessage(UObject* Context, FFrame& Stack, void* Ret)
    {
        if (Context && Read(Context, Stack))
            return;
        if (ClientMessageOG)
            ClientMessageOG(Context, Stack, Ret);
    }

    void Listen()
    {
        auto PlayerClass = FindClass("PlayerController");
        auto Player = PlayerClass ? PlayerClass->GetDefaultObj() : nullptr;
        auto Message = Player ? Player->GetFunction("ClientMessage") : nullptr;
        if (Message)
            Hooking::ExecHook(Message, ClientMessage, ClientMessageOG);
        auto AlertClass = FindClass("FortHUDScoringAlert");
        auto Alert = AlertClass ? AlertClass->GetDefaultObj() : nullptr;
        auto Done = Alert ? Alert->GetFunction("HandlePointAnimationFinished") : nullptr;
        if (Done)
            Hooking::ExecHook(Done, Finished, FinishedOG);
        Note("Waiting for the points sent by the server: %s, %s.", Message ? "ok" : "MISSING", Done ? "ok" : "MISSING");
    }
}
