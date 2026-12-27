struct FRankedTotal { int Points = 0, Games = 0, Wins = 0, Elims = 0; };
struct FRankedMatch
{
    int Kills = 0, Places = 0, Points = 0, NextSend = 0;
    bool bCounted = false, bGreeted = false;
    std::string Name, Summary;
    int Elims = 0, Place = 0, SeenAt = 0, ShowAt = 0, HoldAt = 0, OverAt = 0, DiedAt = 0;
};
struct FRankedBest { int Points = 0, Elims = 0, Place = 0; };
static std::map<std::pair<int, std::string>, FRankedTotal> RankedTotals;
static std::map<void*, FRankedMatch> RankedMatches;
static const char* RankedNames[2] = { "Arena", "Tournament" };

static int RankedMode() { return FConfiguration::RankedMode == 1 ? 1 : 0; }

static std::string PointsFolder() { return std::string(ServerConsole::LogFolder()) + "\\Points"; }
static std::string PointsFile(int Mode) { return PointsFolder() + "\\" + RankedNames[Mode] + ".txt"; }

static bool ReadPoints(const std::string& Path, int Mode)
{
    FILE* File = nullptr;
    if (fopen_s(&File, Path.c_str(), "r") || !File)
        return false;
    char Line[512];
    while (fgets(Line, sizeof(Line), File))
    {
        int M = Mode, Name = 0;
        const char* From = Line;
        if (Mode < 0)
        {
            int Used = 0;
            if (sscanf_s(Line, "%d %n", &M, &Used) < 1 || Used <= 0 || M != -1 - Mode)
                continue;
            From += Used;
        }
        FRankedTotal T;
        if (sscanf_s(From, "%d %d %d %d %n", &T.Points, &T.Games, &T.Wins, &T.Elims, &Name) < 4 || Name <= 0)
            continue;
        std::string Who(From + Name);
        while (!Who.empty() && (Who.back() == '\n' || Who.back() == '\r'))
            Who.pop_back();
        if (!Who.empty())
            RankedTotals[{ M, Who }] = T;
    }
    fclose(File);
    return true;
}

static void LoadRanked()
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    for (int Mode = 0; Mode < 2; Mode++)
        if (!ReadPoints(PointsFile(Mode), Mode))
            ReadPoints(std::string(ServerConsole::LogFolder()) + "\\Ranked points.txt", -1 - Mode);
    ServerConsole::Say("Points are saved in: %s", PointsFolder().c_str());
}

static void SaveRanked()
{
    CreateDirectoryA(PointsFolder().c_str(), nullptr);
    const int Mode = RankedMode();
    const std::string Path = PointsFile(Mode), Fresh = Path + ".new";
    FILE* File = nullptr;
    if (fopen_s(&File, Fresh.c_str(), "w") || !File)
    {
        ServerConsole::SayOnce("nosave", "The points could NOT be saved in %s", Path.c_str());
        return;
    }
    fprintf(File, "%8s %6s %5s %6s  %s\n", "Points", "Games", "Wins", "Elims", "Player");
    for (auto& R : RankedTotals)
        if (R.first.first == Mode)
            fprintf(File, "%8d %6d %5d %6d  %s\n", R.second.Points, R.second.Games, R.second.Wins, R.second.Elims, R.first.second.c_str());
    fclose(File);
    if (!MoveFileExA(Fresh.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING))
        ServerConsole::SayOnce("nosave", "The points could NOT be saved in %s", Path.c_str());
}

static void SendPoints(AFortPlayerStateAthena* PS, const FRankedTotal& Total, const FRankedMatch& Match, int Won, const char* Why)
{
    char Text[256];
    snprintf(Text, sizeof(Text), "STARK|%d|%d|%d|%d|%s", RankedMode(), Total.Points, Match.Points, Won, Why);
    const std::string Plain(Text);
    const std::wstring Wide(Plain.begin(), Plain.end());
    ((AFortPlayerControllerAthena*)PS->Owner)->ClientMessage(FString(Wide.c_str()), FName(), 5.f);
}

static void TellPoints(AFortPlayerStateAthena* PS, FRankedTotal& Total, FRankedMatch& Match, int Points, const char* Why)
{
    Total.Points += Points;
    Match.Points += Points;
    SaveRanked();
    ServerConsole::Say("%s: %+d %s | %s %d points", SafeNameOf(PS).c_str(), Points, Why, RankedNames[RankedMode()], Total.Points);
    std::string Shown(Why);
    if (!Shown.empty())
        Shown[0] = (char)toupper((unsigned char)Shown[0]);
    SendPoints(PS, Total, Match, Points, Shown.c_str());
}

static std::string MatchesFile() { return PointsFolder() + "\\Matches.txt"; }

static FRankedBest BestSoFar(int Mode, const std::string& Name, std::string* OutLast)
{
    FRankedBest Best;
    FILE* File = nullptr;
    if (fopen_s(&File, MatchesFile().c_str(), "r") || !File)
        return Best;
    char Line[512];
    while (fgets(Line, sizeof(Line), File))
    {
        long long When = 0;
        int M = 0, Place = 0, Elims = 0, Points = 0, Total = 0, At = 0;
        if (sscanf_s(Line, "%lld %d %d %d %d %d %n", &When, &M, &Place, &Elims, &Points, &Total, &At) < 6 || At <= 0)
            continue;
        std::string Who(Line + At);
        while (!Who.empty() && (Who.back() == '\n' || Who.back() == '\r'))
            Who.pop_back();
        if (Who != Name)
            continue;
        if (OutLast)
        {
            OutLast->clear();
            if ((long long)time(nullptr) - When < 300)
            {
                char Text[160];
                snprintf(Text, sizeof(Text), "%d|%d|%d|%d|0", Place, Elims, Points, Total);
                *OutLast = Text;
            }
        }
        if (M != Mode)
            continue;
        Best.Points = (std::max)(Best.Points, Points);
        Best.Elims = (std::max)(Best.Elims, Elims);
        Best.Place = Best.Place ? (std::min)(Best.Place, Place) : Place;
    }
    fclose(File);
    return Best;
}

static void SendSummary(AFortPlayerStateAthena* PS, const std::string& Summary)
{
    const std::string Plain = "STARK|END|" + Summary;
    const std::wstring Wide(Plain.begin(), Plain.end());
    ((AFortPlayerControllerAthena*)PS->Owner)->ClientMessage(FString(Wide.c_str()), FName(), 5.f);
}

static void CountKills(AFortPlayerStateAthena* PS, FRankedTotal& Total, FRankedMatch& Match)
{
    const int Kills = PS->HasKillScore() ? (int)PS->KillScore : 0;
    if (Kills <= Match.Kills)
        return;
    const int New = Kills - Match.Kills;
    Match.Kills = Kills;
    Match.Elims += New;
    Total.Elims += New;
    TellPoints(PS, Total, Match, New * FConfiguration::ElimPoints[RankedMode()], New > 1 ? "eliminations" : "elimination");
}

static void EndOfMatch(FRankedMatch& Match, int Place)
{
    if (!Match.bCounted || Match.OverAt || Place < 1)
        return;
    const int Mode = RankedMode();
    const int Total = RankedTotals[{ Mode, Match.Name }].Points;
    Match.Place = Place;
    Match.OverAt = GStormTick > 0 ? GStormTick : 1;

    const FRankedBest Best = BestSoFar(Mode, Match.Name, nullptr);
    const bool bRecord = Match.Points > Best.Points;
    CreateDirectoryA(PointsFolder().c_str(), nullptr);
    FILE* File = nullptr;
    if (!fopen_s(&File, MatchesFile().c_str(), "a") && File)
    {
        fprintf(File, "%lld %d %d %d %d %d %s\n", (long long)time(nullptr), Mode, Place, Match.Elims, Match.Points, Total, Match.Name.c_str());
        fclose(File);
    }
    char Text[160];
    snprintf(Text, sizeof(Text), "%d|%d|%d|%d|%d", Place, Match.Elims, Match.Points, Total, bRecord ? 1 : 0);
    Match.Summary = Text;
    Match.ShowAt = GStormTick + (Place == 1 ? 120 : 0);

    ServerConsole::Say("");
    ServerConsole::Say("---- End of the match for %s ----", Match.Name.c_str());
    ServerConsole::Say("  Place         %d of %d", Place, (std::max)(PeakAlivePlayers, Place));
    ServerConsole::Say("  Eliminations  %d  (best: %d)", Match.Elims, (std::max)(Best.Elims, Match.Elims));
    ServerConsole::Say("  Points        %+d  (best: %d)%s", Match.Points, (std::max)(Best.Points, Match.Points), bRecord ? "  NEW RECORD" : "");
    ServerConsole::Say("  %s total: %d", RankedNames[Mode], Total);
    ServerConsole::Say("  Best place    %d", Best.Place ? (std::min)(Best.Place, Place) : Place);
    ServerConsole::Say("");
}

void PlayerDied(AFortPlayerStateAthena* PS)
{
    DeathToldAt[(void*)PS] = GStormTick;
    auto Known = RankedMatches.find((void*)PS);
    if (!PS || Known == RankedMatches.end() || !Known->second.bCounted || Known->second.OverAt || !PS->HasOwner() || !PS->Owner)
        return;
    auto& Match = Known->second;
    if (Match.DiedAt && GStormTick - Match.DiedAt < 30)
        return;
    Match.DiedAt = GStormTick > 0 ? GStormTick : 1;
    auto& Total = RankedTotals[{ RankedMode(), Match.Name }];
    CountKills(PS, Total, Match);
    const int Lost = (std::min)(FConfiguration::DeathPoints, Total.Points);
    if (Lost > 0)
        TellPoints(PS, Total, Match, -Lost, "death");
}

void PlayerIsOut(AFortPlayerStateAthena* PS, int Place)
{
    auto Known = RankedMatches.find((void*)PS);
    if (!PS || Known == RankedMatches.end() || !Known->second.bCounted || Known->second.OverAt || !PS->HasOwner() || !PS->Owner)
        return;
    CountKills(PS, RankedTotals[{ RankedMode(), Known->second.Name }], Known->second);
    EndOfMatch(Known->second, Place);
    SendSummary(PS, Known->second.Summary);
    Known->second.ShowAt = 0;
    Known->second.HoldAt = GStormTick + 30;
}

static std::string NextFile;
static void AskNextMatch(const char* Why)
{
    char Folder[MAX_PATH] = {};
    if (!GetEnvironmentVariableA("LOCALAPPDATA", Folder, MAX_PATH))
        return;
    const std::string Path = std::string(Folder) + "\\Jinxed GameServer";
    if (GetFileAttributesA(Path.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        LogLine("[Next] No Jinxed Reboot on this PC.");
        return;
    }
    char Name[64];
    snprintf(Name, sizeof(Name), "\\match_over_%lu.txt", GetCurrentProcessId());
    FILE* File = nullptr;
    if (!fopen_s(&File, (Path + Name).c_str(), "w") && File)
    {
        fputs(Why, File);
        fclose(File);
        NextFile = Path + Name;
        LogLine("[Next] The launcher is told that the match is over (%s).", Why);
    }
}

static void TickNextMatch(int Alive)
{
    static bool bAsked = false;
    static int OtherWayAt = 0;
    if (OtherWayAt && GStormTick >= OtherWayAt)
    {
        OtherWayAt = 0;
        if (!NextFile.empty() && GetFileAttributesA(NextFile.c_str()) == INVALID_FILE_ATTRIBUTES)
            return;
        if (!NextFile.empty())
            DeleteFileA(NextFile.c_str());
        LogLine("[Next] Nobody reads the file: %s.", LauncherPipe::SayMatchOver() ? "the launcher is told in the output of the server" : "no launcher listens, start the server again by hand");
    }
    if (bAsked || !FConfiguration::bNextMatch || !bBusDeparted)
        return;
    if (InfiniteOn())
    {
        if (const char* Why = InfiniteOver())
        {
            bAsked = true;
            AskNextMatch(Why);
            OtherWayAt = GStormTick + 60;
        }
        return;
    }
    bool bPlayed = false, bWon = false, bHere = false;
    int Last = 0;
    for (auto& M : RankedMatches)
    {
        if (!M.second.bCounted)
            continue;
        bPlayed = true;
        if (!M.second.OverAt)
            return;
        Last = (std::max)(Last, M.second.OverAt);
        bWon |= M.second.Place == 1;
        bHere |= GStormTick - M.second.SeenAt < 30;
    }
    if (!bPlayed || (bHere && GStormTick - Last < (int)(FConfiguration::NextMatchSeconds * 30.f)))
        return;
    bAsked = true;
    AskNextMatch(!bHere ? "left" : bWon ? "end" : "death");
    OtherWayAt = GStormTick + 60;
}

static void TickRanked(AFortGameStateAthena* GameState)
{
    if (!GameState || !GameState->HasPlayerArray())
        return;
    LoadRanked();
    const int Mode = RankedMode();
    const int Alive = bBusDeparted ? SnapshotAlive(GameState, nullptr, nullptr).Total : 0;

    for (int i = 0; i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        if (!PS || !PS->HasbIsABot() || PS->bIsABot || NPCs::IsNPC(PS) || !PS->HasOwner() || !PS->Owner || !((AActor*)PS->Owner)->IsA<AFortPlayerControllerAthena>())
            continue;
        const std::string Name = SafeNameOf(PS);
        if (Name.empty())
            continue;
        auto& Match = RankedMatches[(void*)PS];
        auto& Total = RankedTotals[{ Mode, Name }];
        Match.Name = Name;
        Match.SeenAt = GStormTick;
        if (!Match.bGreeted)
        {
            Match.bGreeted = true;
            BestSoFar(Mode, Name, &Match.Summary);
            if (!Match.Summary.empty())
                Match.ShowAt = GStormTick + 150;
        }
        if (Match.ShowAt && GStormTick >= Match.ShowAt && !Match.Summary.empty())
        {
            Match.ShowAt = 0;
            SendSummary(PS, Match.Summary);
            Match.HoldAt = GStormTick + 30;
        }
        if (Match.HoldAt && GStormTick >= Match.HoldAt)
        {
            Match.HoldAt = 0;
            ((AFortPlayerControllerAthena*)PS->Owner)->ClientMessage(FString(L"STARK|HOLD"), FName(), 5.f);
        }
        if (GStormTick >= Match.NextSend)
        {
            Match.NextSend = GStormTick + 60;
            SendPoints(PS, Total, Match, 0, "");
        }
        if (!bBusDeparted)
            continue;
        if (Match.OverAt)
            continue;
        if (!Match.bCounted)
        {
            Match.bCounted = true;
            Match.Kills = PS->HasKillScore() ? (int)PS->KillScore : 0;
            Total.Games++;
            SaveRanked();
            LogLine("[Ranked] '%s' plays in %s with %d point(s).", Name.c_str(), RankedNames[Mode], Total.Points);
        }
        CountKills(PS, Total, Match);

        auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)PS->Owner)->Pawn;
        if (!Pawn || Pawn->GetHealth() <= 0.f || Alive < 1)
            continue;
        while (!InfiniteOn() && Match.Places < 4 && Alive <= FConfiguration::PlaceAlive[Match.Places])
        {
            const int Place = FConfiguration::PlaceAlive[Match.Places];
            const int Points = FConfiguration::PlacePoints[Mode][Match.Places];
            Match.Places++;
            if (PeakAlivePlayers <= Place)
                continue;
            if (Place == 1)
                Total.Wins++;
            char Why[64];
            snprintf(Why, sizeof(Why), Place == 1 ? "victory" : "top %d", Place);
            TellPoints(PS, Total, Match, Points, Why);
            if (Place == 1)
                EndOfMatch(Match, 1);
        }
    }

    for (auto& M : RankedMatches)
        if (!InfiniteOn() && M.second.bCounted && !M.second.OverAt && GStormTick - M.second.SeenAt > 90)
            EndOfMatch(M.second, Alive + 1);
    TickNextMatch(Alive);
}

bool SetRankedMode(int Mode)
{
    if (bBusDeparted)
        return false;
    FConfiguration::RankedMode = Mode == 1 ? 1 : 0;
    ServerConsole::RememberSettings();
    return true;
}
