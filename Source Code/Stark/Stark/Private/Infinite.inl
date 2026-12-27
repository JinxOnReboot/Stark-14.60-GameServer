struct FKnownBot { TWeakObjectPtr<AActor> Ctrl{ -1, 0 }, State{ -1, 0 }; std::string Name; int Kills = 0; };
struct FComeback { std::string Name; int Kills = 0; float Due = 0.f; };
struct FAsked { FComeback Who; float At = 0.f; };
struct FGrave { TWeakObjectPtr<AActor> Ctrl{ -1, 0 }, State{ -1, 0 }; float At = 0.f; };
struct FGuest { std::string Name; void* Pawn = nullptr; int Backs = 9, Moves = 9; float NextTell = 0.f, NextStorm = 0.f, SafeSince = -1.f, FirstSeen = 0.f, PawnSince = 0.f, GoneSince = -1.f, NextTry = 0.f; bool bIn = false, bWelcomed = false; };
struct FTown { std::string Name; V3 At; };

static struct FInfiniteState
{
    bool bZone = false;
    V3 From, To;
    double FromSize = 0.0, ToSize = 0.0;
    float Leaves = 0.f, Arrives = 0.f;
    int Trips = 0;
    int SeenShare = 0;
    float CleanAt = 0.f, NextTidy = 0.f, NextBoard = 0.f, NextCount = 0.f, NextLog = 0.f, NextAway = 0.f, EmptySince = -1.f, RestartAt = 0.f;
    bool bWarned = false, bCleaning = false;
    int Spawned = 0, Deaths = 0, Away = 0, Buried = 0, ByHand = 0, Late = 0, Cleanings = 0, Faults = 0;
    int Way = 0;
    std::string Leader;
    float NextLeader = 0.f;
} Inf;

static std::map<void*, FKnownBot> KnownBots;
static std::vector<FComeback> Comebacks;
static std::vector<FAsked> Asked;
static std::vector<FGrave> Graves;
static std::map<void*, FGuest> Guests;
static std::map<void*, int> ShieldedUntil;
static std::vector<TWeakObjectPtr<ABuildingSMActor>> ToClean;
static std::vector<V3> ChestSpots;
static std::vector<FTown> Towns;

static std::string OneField(std::string Text)
{
    for (auto& C : Text)
        if (C == '|' || C == '\n' || C == '\r')
            C = ' ';
    return Text.size() > 24 ? Text.substr(0, 24) : Text;
}

template <typename F>
static void ForEachPlayer(AFortGameStateAthena* GameState, F&& Do)
{
    for (int i = 0; GameState && i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        if (!PS || !PS->HasbIsABot() || PS->bIsABot || NPCs::IsNPC(PS) || !PS->HasOwner() || !PS->Owner || !((AActor*)PS->Owner)->IsA<AFortPlayerControllerAthena>())
            continue;
        Do(PS, (AFortPlayerControllerAthena*)PS->Owner);
    }
}

static void SendTo(AFortPlayerControllerAthena* Player, const std::string& Text)
{
    std::wstring Wide;
    for (const char C : Text)
        Wide += (wchar_t)(unsigned char)C;
    Player->ClientMessage(FString(Wide.c_str()), FName(), 5.f);
}

static void Announce(AFortGameStateAthena* GameState, const char* Key, const std::string& Extra = std::string())
{
    const std::string Text = std::string("STARK|SAY|") + Key + "|" + OneField(Extra);
    ForEachPlayer(GameState, [&](AFortPlayerStateAthena*, AFortPlayerControllerAthena* Player) { SendTo(Player, Text); });
    LogLine("[Infinite] On the screens: %s %s", Key, Extra.c_str());
}

static bool IsInfinite() { return FConfiguration::bInfinite && FConfiguration::bLateGame; }
static bool InfiniteOwnsTheZone() { return Inf.bZone; }

static double InfiniteShare(float Now)
{
    if (Inf.Arrives <= Inf.Leaves)
        return 1.0;
    const double S = (double)(Now - Inf.Leaves) / (double)(Inf.Arrives - Inf.Leaves);
    return S < 0.0 ? 0.0 : S > 1.0 ? 1.0 : S;
}

static void InfiniteRing(float Now, V3& Centre, double& Size)
{
    const double S = InfiniteShare(Now);
    Centre.X = Inf.From.X + (Inf.To.X - Inf.From.X) * S;
    Centre.Y = Inf.From.Y + (Inf.To.Y - Inf.From.Y) * S;
    Centre.Z = Inf.From.Z + (Inf.To.Z - Inf.From.Z) * S;
    Size = Inf.FromSize + (Inf.ToSize - Inf.FromSize) * S;
}

static bool InfiniteCircle(FVector& OutCentre, float& OutRadius)
{
    if (!Inf.bZone)
        return false;
    V3 C;
    double Size = 0.0;
    InfiniteRing((float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()) + 20.f, C, Size);
    OutCentre = ToF(C);
    OutRadius = (float)(Size * 0.95);
    return true;
}

static void FindChestSpots(UWorld* World)
{
    if (!ChestSpots.empty())
        return;
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, ABuildingContainer::StaticClass(), &Found);
    for (int i = 0; i < Found.Num(); i++)
    {
        if (!Found[i] || BotClassName(Found[i]).find("Chest") == std::string::npos)
            continue;
        const V3 At = ToV(Found[i]->K2_GetActorLocation());
        if (fabs(At.X) < 125000.0 && fabs(At.Y) < 125000.0 && At.Z < 12000.0 && At.Z > -12000.0)
            ChestSpots.push_back(At);
    }
    Found.Free();
    LogLine("[Infinite] %zu chest places on the map.", ChestSpots.size());
}

static void FindTowns(UWorld* World)
{
    static const struct { const char* Name; double X, Y; } Known[] = {
        { "Catty Corner", -73135, 79127 }, { "Doom's Domain", 65784, -17025 }, { "Lazy Lake", -47605, 53727 }, { "Misty Meadows", -87446, 26504 },
        { "Salty Springs", 14101, -23914 }, { "Slurpy Swamp", -66314, -47032 }, { "Stark Industries", 28201, 46094 }, { "The Authority", 5473, 4887 },
        { "Weeping Woods", -28135, -33323 },
    };
    static const struct { const char* Tag; const char* Name; } Tags[] = {
        { "beachybluffs", "Craggy Cliffs" }, { "dirtydocks", "Dirty Docks" }, { "hollyhedges", "Holly Hedges" }, { "powerplant", "Steamy Stacks" },
        { "retailrow", "Retail Row" }, { "sunnyshores", "Sweaty Sands" }, { "coralcove", "Coral Castle" }, { "atlantis", "Coral Castle" },
    };
    if (!Towns.empty())
        return;
    for (auto& K : Known)
    {
        FTown T;
        T.Name = K.Name;
        T.At.X = K.X;
        T.At.Y = K.Y;
        Towns.push_back(T);
    }
    static auto VolumeClass = FindClass("FortPoiVolume");
    TArray<AActor*> Found;
    if (VolumeClass)
        UGameplayStatics::GetAllActorsOfClass(World, VolumeClass, &Found);
    int Read = 0;
    for (int i = 0; i < Found.Num(); i++)
    {
        auto Poi = (AFortPoiVolume*)Found[i];
        auto Bounds = Poi ? Poi->GetFunction("GetActorBounds") : nullptr;
        if (!Bounds || !Poi->HasLocationTags())
            continue;
        std::string All;
        for (int t = 0; t < Poi->LocationTags.GameplayTags.Num(); t++)
        {
            const auto One = Poi->LocationTags.GameplayTags.Get(t, FGameplayTag::Size()).TagName.ToString();
            for (const char* C = One.c_str(); *C; C++)
                All += (char)tolower((unsigned char)*C);
            All += ' ';
        }
        for (auto& T : Tags)
        {
            if (All.find(T.Tag) == std::string::npos)
                continue;
            struct { bool bOnlyColliding = false; float Origin[3] = {}, Extent[3] = {}; bool bChildren = false; uint8 Room[32] = {}; } P;
            Poi->ProcessEvent(Bounds, &P);
            if (fabs(P.Origin[0]) + fabs(P.Origin[1]) < 5000.f || fabs(P.Origin[0]) > 125000.f || fabs(P.Origin[1]) > 125000.f)
                break;
            FTown New;
            New.Name = T.Name;
            New.At.X = P.Origin[0];
            New.At.Y = P.Origin[1];
            Towns.push_back(New);
            Read++;
            LogLine("[Infinite] %s is at X=%.0f Y=%.0f.", T.Name, New.At.X, New.At.Y);
            break;
        }
    }
    Found.Free();
    LogLine("[Infinite] %zu towns known (%d read from the map).", Towns.size(), Read);
}

static std::string PlaceName(const V3& At)
{
    const FTown* Best = nullptr;
    double Least = 20000.0;
    for (auto& T : Towns)
        if (Dist2D(T.At, At) < Least)
        {
            Least = Dist2D(T.At, At);
            Best = &T;
        }
    if (Best)
        return Best->Name;
    std::string Side = "#";
    if (At.X > 25000.0) Side += "N";
    if (At.X < -25000.0) Side += "S";
    if (At.Y > 25000.0) Side += "E";
    if (At.Y < -25000.0) Side += "W";
    return Side.size() > 1 ? Side : "#C";
}

static double WantedSize()
{
    const double Size = (double)FConfiguration::InfiniteZoneSmallest + (double)FConfiguration::InfiniteZonePerPlayer * FConfiguration::AutoFillTargetPlayerCount;
    return (std::min)(Size, (double)FConfiguration::InfiniteZoneLargest) * (double)FConfiguration::ZoneScale;
}

static std::vector<float> ChestSeen;
static void TickSeenPlaces(float Now)
{
    static float Next = 0.f;
    if (Now < Next || ChestSpots.empty())
        return;
    Next = Now + 5.f;
    if (ChestSeen.size() != ChestSpots.size())
        ChestSeen.assign(ChestSpots.size(), -1e6f);
    V3 Centre;
    double Size = 0.0;
    InfiniteRing(Now, Centre, Size);
    int Never = 0;
    for (size_t i = 0; i < ChestSpots.size(); i++)
    {
        if (Dist2D(ChestSpots[i], Centre) < Size * 0.9)
            ChestSeen[i] = Now;
        Never += ChestSeen[i] < 0.f;
    }
    Inf.SeenShare = 100 - (int)(100 * (size_t)Never / ChestSpots.size());
}

static bool PickPlace(const V3& From, double Size, float Now, V3& Out)
{
    if (ChestSpots.empty())
        return false;
    double Best = -1.0;
    int Good = 0;
    for (int Try = 0; Try < 400 && Good < 40; Try++)
    {
        const V3& At = ChestSpots[(size_t)(((unsigned)rand() * 32768u + (unsigned)rand()) % ChestSpots.size())];
        const double Way = Dist2D(From, At);
        if (Way < FConfiguration::InfiniteTripShortest || Way > FConfiguration::InfiniteTripLongest)
            continue;
        int Around = 0;
        for (auto& C : ChestSpots)
            Around += Dist2D(C, At) < Size * 0.8;
        if (Around < 5)
            continue;
        Good++;
        double Score = 0.0;
        for (size_t i = 0; i < ChestSpots.size(); i++)
        {
            const double Along = std::clamp(((ChestSpots[i].X - From.X) * (At.X - From.X) + (ChestSpots[i].Y - From.Y) * (At.Y - From.Y)) / (Way * Way), 0.0, 1.0);
            V3 Foot;
            Foot.X = From.X + (At.X - From.X) * Along;
            Foot.Y = From.Y + (At.Y - From.Y) * Along;
            if (Dist2D(ChestSpots[i], Foot) < Size * 0.9)
                Score += i < ChestSeen.size() ? (std::min)((double)(Now - ChestSeen[i]) / 5400.0, 1.0) : 1.0;
        }
        Score *= Rnd(0.85, 1.0);
        if (Score > Best)
        {
            Best = Score;
            Out = At;
        }
    }
    return Best >= 0.0;
}

static void WriteZone(AFortGameMode* GameMode)
{
    auto Ring = GameMode->SafeZoneIndicator;
    FVector From = ToF(Inf.From), To = ToF(Inf.To);
    float FromSize = (float)Inf.FromSize, ToSize = (float)Inf.ToSize;
    if (Ring->HasLastCenter()) Ring->LastCenter = From;
    if (Ring->HasLastRadius()) Ring->LastRadius = FromSize;
    if (Ring->HasPreviousCenter()) Ring->PreviousCenter = From;
    if (Ring->HasPreviousRadius()) Ring->PreviousRadius = FromSize;
    if (Ring->HasNextCenter()) Ring->NextCenter = To;
    if (Ring->HasNextRadius()) Ring->NextRadius = ToSize;
    if (Ring->HasNextNextCenter()) Ring->NextNextCenter = To;
    if (Ring->HasNextNextRadius()) Ring->NextNextRadius = ToSize;
    if (Ring->HasSafeZoneStartShrinkTime()) Ring->SafeZoneStartShrinkTime = Inf.Leaves;
    if (Ring->HasSafeZoneFinishShrinkTime()) Ring->SafeZoneFinishShrinkTime = Inf.Arrives;
    Ring->ForceNetUpdate();
}

static void NextTrip(AFortGameMode* GameMode, AFortGameStateAthena* GameState, float Now)
{
    V3 Here;
    double Size = 0.0;
    InfiniteRing(Now, Here, Size);
    V3 There;
    const double Wanted = WantedSize();
    if (!PickPlace(Here, Wanted, Now, There))
    {
        There.X = -Here.X * 0.7;
        There.Y = -Here.Y * 0.7;
    }
    Inf.From = Here;
    Inf.FromSize = Size;
    Inf.To = There;
    Inf.ToSize = Wanted;
    Inf.Leaves = Now;
    const float Minutes = FConfiguration::InfiniteZoneMinutes / (float)(std::max)(FConfiguration::InfiniteZoneSteps, 1);
    Inf.Arrives = Now + Minutes * 60.f;
    Inf.Trips++;
    WriteZone(GameMode);
    const std::string Name = PlaceName(There);
    LogLine("[Infinite] Trip %d of the zone: X=%.0f Y=%.0f -> X=%.0f Y=%.0f (%s), %.0f m in %.1f min, radius %.0f m. %d%% of the map seen so far.", Inf.Trips, Here.X, Here.Y, There.X, There.Y, Name.c_str(),
            Dist2D(Here, There) / 100.0, Minutes, Wanted / 100.0, Inf.SeenShare);
    Announce(GameState, "ZONE", Name);
}

static bool GNextTripNow = false;
bool InfiniteZone(bool bNext)
{
    if (Inf.bZone && bNext)
        GNextTripNow = true;
    return Inf.bZone;
}

static void TickInfiniteZone(UWorld* World, AFortGameMode* GameMode, AFortGameStateAthena* GameState, float Now)
{
    if (!GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
        return;
    auto Ring = GameMode->SafeZoneIndicator;
    if (!Inf.bZone)
    {
        if (!GameMode->HasSafeZonePhase() || GameMode->SafeZonePhase < FConfiguration::LateGameZone)
            return;
        FindChestSpots(World);
        FindTowns(World);
        V3 Centre;
        double Unused = 0.0;
        if (!LateGameCircle(Centre, Unused))
            Centre = ToV(Ring->NextCenter);
        const uint32 SizeAt = ((UObject*)Ring)->GetOffset("Radius");
        double Size = SizeAt != (uint32)-1 ? (double)GetFromOffset<float>(Ring, SizeAt) : 0.0;
        if (!(Size > 1000.0) || Size > 400000.0)
            Size = Ring->HasLastRadius() ? (double)(float)Ring->LastRadius : 60000.0;
        Inf.bZone = true;
        Inf.From = Ring->HasLastCenter() ? ToV(Ring->LastCenter) : Centre;
        if (Dist2D(Inf.From, Centre) > 200000.0)
            Inf.From = Centre;
        Inf.FromSize = Size;
        Inf.To = Centre;
        Inf.ToSize = WantedSize();
        Inf.Leaves = Now;
        Inf.Arrives = Now + 60.f;
        Inf.CleanAt = Now + FConfiguration::InfiniteCleanMinutes * 60.f;
        WriteZone(GameMode);
        LogLine("[Infinite] The zone is ours: radius %.0f m, closing to %.0f m around X=%.0f Y=%.0f in 60 s.", Size / 100.0, Inf.ToSize / 100.0, Centre.X, Centre.Y);
        Announce(GameState, "START", std::to_string((int)FConfiguration::InfiniteRespawnSeconds));
        return;
    }
    TickSeenPlaces(Now);
    if (Now > Inf.Arrives - 1.5f || GNextTripNow)
    {
        GNextTripNow = false;
        NextTrip(GameMode, GameState, Now);
    }
    else if (UFortGameStateComponent_BattleRoyaleGamePhaseLogic::bPausedZone)
    {
        V3 Here;
        double Size = 0.0;
        InfiniteRing(Now, Here, Size);
        const float Left = Inf.Arrives - Now;
        Inf.From = Here;
        Inf.FromSize = Size;
        Inf.Leaves = Now;
        Inf.Arrives = Now + Left + 0.05f;
    }
    else if (fabsf((float)Ring->SafeZoneFinishShrinkTime - Inf.Arrives) > 0.5f || fabsf((float)Ring->SafeZoneStartShrinkTime - Inf.Leaves) > 0.5f || fabsf((float)Ring->NextRadius - (float)Inf.ToSize) > 10.f)
        WriteZone(GameMode);
}

static V3 InfiniteLanding(AActor* Self)
{
    V3 Centre;
    double Size = 0.0;
    if (Inf.bZone)
        InfiniteRing((float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()) + 25.f, Centre, Size);
    else if (!LateGameCircle(Centre, Size))
        Size = 15000.0;
    for (size_t i = 0; !Self && i < Agents.size(); i++)
        if (Agents[i].Health > 0.f)
            Self = (AActor*)Agents[i].Pawn;
    V3 Best = Centre;
    double BestRoom = -1.0;
    for (int Try = 0; Try < 16; Try++)
    {
        V3 At = Ahead(Centre, Rnd(0.0, 360.0), Size * 0.85 * sqrt(Rnd(0.0, 1.0)));
        double Room = 15000.0;
        for (auto& A : Agents)
            if (A.Health > 0.f)
                Room = (std::min)(Room, Dist2D(A.Loc, At));
        if (Room <= BestRoom)
            continue;
        V3 High = At;
        High.Z = 16000.0;
        double Ground = 0.0;
        if (!Self || !GroundBelow(Self, High, 24000.0, Ground))
            continue;
        bool bLand = ChestSpots.empty();
        for (auto& C : ChestSpots)
            if (Dist2D(C, At) < 9000.0 && fabs(C.Z - Ground) < 3000.0)
            {
                bLand = true;
                break;
            }
        if (!bLand)
            continue;
        At.Z = Ground;
        Best = At;
        BestRoom = Room;
    }
    return Best;
}

FVector InfiniteSky(AActor* Self)
{
    V3 At = InfiniteLanding(Self);
    At.Z = (std::max)(At.Z, -4000.0) + FConfiguration::InfiniteRespawnHeight;
    return ToF(At);
}

static V3 InfinitePlayerLanding(AActor* Self)
{
    V3 Aim;
    double Size = 15000.0;
    if (Inf.bZone)
    {
        InfiniteRing((float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()) + 25.f, Aim, Size);
        const double Way = Dist2D(Aim, Inf.To), Step = (std::min)(Way, Size * 0.45);
        if (Way > 1.0)
            Aim = Ahead(Aim, YawTo(Aim, Inf.To), Step);
    }
    else
        LateGameCircle(Aim, Size);
    for (size_t i = 0; !Self && i < Agents.size(); i++)
        if (Agents[i].Health > 0.f)
            Self = (AActor*)Agents[i].Pawn;
    V3 Fallback = Aim;
    bool bFallback = false;
    for (int Ring = 0; Self && Ring <= 6; Ring++)
        for (int Turn = 0; Turn < (Ring ? 8 : 1); Turn++)
        {
            V3 At = Ahead(Aim, Turn * 45.0 + Ring * 20.0, Size * 0.07 * Ring), High = At;
            High.Z = 16000.0;
            double Ground = 0.0;
            if (!GroundBelow(Self, High, 24000.0, Ground))
                continue;
            At.Z = Ground;
            bool bLand = ChestSpots.empty(), bFree = true;
            for (size_t i = 0; !bLand && i < ChestSpots.size(); i++)
                bLand = Dist2D(ChestSpots[i], At) < 9000.0 && fabs(ChestSpots[i].Z - Ground) < 3000.0;
            if (!bLand)
                continue;
            if (!bFallback)
                Fallback = At;
            bFallback = true;
            for (auto& A : Agents)
                if (A.Health > 0.f && !A.bHuman && Dist2D(A.Loc, At) < 2500.0)
                    bFree = false;
            if (bFree)
                return At;
        }
    return Fallback;
}

bool InfiniteReturn(AActor* Self, FVector& Out)
{
    if (!IsInfinite() || !bBusDeparted)
        return false;
    V3 At = InfinitePlayerLanding(Self), Centre;
    double Size = 0.0;
    if (Inf.bZone)
        InfiniteRing((float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()), Centre, Size);
    LogLine("[Infinite] A player comes back at X=%.0f Y=%.0f: %.0f m from the middle of the zone (radius %.0f m), %.0f m from the middle of the next one.", At.X, At.Y,
            Dist2D(At, Centre) / 100.0, Size / 100.0, Dist2D(At, Inf.To) / 100.0);
    At.Z = (std::max)(At.Z, -4000.0) + FConfiguration::InfiniteRespawnHeight;
    Out = ToF(At);
    return true;
}

bool InfiniteOn() { return IsInfinite(); }

static void InfiniteNames(std::set<std::string>& Out)
{
    for (auto& C : Comebacks)
        Out.insert(C.Name);
    for (auto& A : Asked)
        Out.insert(A.Who.Name);
}

static void NoStormInside(AFortPlayerStateAthena* PS, AFortPlayerPawnAthena* Pawn, FGuest& G, float Now)
{
    if (!Inf.bZone || Now < G.NextStorm)
        return;
    G.NextStorm = Now + 0.25f;
    V3 Centre;
    double Size = 0.0;
    InfiniteRing(Now, Centre, Size);
    const double Away = Dist2D(ToV(Pawn->K2_GetActorLocation()), Centre);
    if (Away > Size * 0.98)
    {
        G.SafeSince = -1.f;
        return;
    }
    if (G.SafeSince < 0.f)
        G.SafeSince = Now;
    if (Now - G.SafeSince < 0.7f && Now - G.PawnSince > 3.f)
        return;
    const bool bOutside = Pawn->HasbIsInsideSafeZone() && !Pawn->bIsInsideSafeZone, bStorm = Pawn->HasbIsInAnyStorm() && Pawn->bIsInAnyStorm;
    const int Taken = RemoveEffectsNamed(AbilitiesOf(PS), "OutsideSafeZone");
    if (!bOutside && !bStorm && !Taken)
        return;
    G.NextStorm = Now + 1.f;
    if (bStorm)
    {
        Pawn->bIsInAnyStorm = false;
        Pawn->OnRep_IsInAnyStorm();
    }
    if (bOutside)
    {
        Pawn->bIsInsideSafeZone = true;
        Pawn->OnRep_IsInsideSafeZone();
    }
    static int Said = 0;
    if (++Said <= 60)
        LogLine("[Infinite] '%s' is in the zone (%.0f m from the middle, radius %.0f m) but the storm still held him: effects %d, outside %d, storm %d, %.1f s after coming back. Taken off.", G.Name.c_str(), Away / 100.0,
                Size / 100.0, Taken, (int)bOutside, (int)bStorm, Now - G.PawnSince);
}

static bool InfiniteShields(void* Pawn, bool bInAir)
{
    auto It = ShieldedUntil.find(Pawn);
    if (It == ShieldedUntil.end() || GStormTick > It->second)
        return false;
    if (bInAir)
        It->second = GStormTick + (int)(FConfiguration::InfiniteShieldSeconds * 30.f);
    return true;
}

static void ShieldNewPawn(void* Pawn)
{
    if (Pawn && !ShieldedUntil.count(Pawn))
        ShieldedUntil[Pawn] = GStormTick + (int)(FConfiguration::InfiniteShieldSeconds * 30.f);
}

static void InfiniteBotDied(void* Ctrl)
{
    if (!IsInfinite())
        return;
    const float Now = (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
    auto Known = KnownBots.find(Ctrl);
    FComeback Back;
    FGrave Grave;
    if (Known != KnownBots.end())
    {
        Back.Name = Known->second.Name;
        Back.Kills = Known->second.Kills;
        Grave.Ctrl = Known->second.Ctrl;
        Grave.State = Known->second.State;
        KnownBots.erase(Known);
    }
    Back.Due = Now + FConfiguration::InfiniteRespawnSeconds;
    Comebacks.push_back(Back);
    Grave.At = Now + 20.f;
    Graves.push_back(Grave);
    Inf.Deaths++;
}

static std::string InfiniteArrival(AFortPlayerStateAthena* PS)
{
    if (!IsInfinite() || !bBusDeparted || Asked.empty())
        return std::string();
    const FComeback Who = Asked.front().Who;
    Asked.erase(Asked.begin());
    Inf.Spawned++;
    if (Who.Kills > 0 && PS->HasKillScore())
    {
        int32 Kills = Who.Kills;
        PS->KillScore = Kills;
        PS->OnRep_Kills();
    }
    return Who.Name;
}

static bool AskForBotAt(FVector At)
{
    auto World = UWorld::GetWorld();
    auto AISystem = World ? (UAthenaAISystem*)World->AISystem : nullptr;
    auto Spawner = AISystem ? AISystem->AISpawner : nullptr;
    auto DataClass = FindObject<UClass>(L"/Game/Athena/AI/Phoebe/BP_AISpawnerData_Phoebe.BP_AISpawnerData_Phoebe_C");
    if (!Spawner || !DataClass)
        return false;
    auto List = UFortAthenaAISpawnerData::CreateComponentListFromClass(DataClass, World);
    if (!List)
        return false;
    FTransform Transform{};
    Transform.Translation = At;
    FVector Scale = FVector(1, 1, 1);
    Transform.Scale3D = Scale;
    return Spawner->RequestSpawn(List, Transform) >= 0;
}

static bool DestroyQuietly(AActor* Actor)
{
    __try
    {
        Actor->K2_DestroyActor();
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Inf.Faults++;
        return false;
    }
}

static void ForgetController(AFortGameMode* GameMode, void* Ctrl)
{
    for (int j = GameMode->AlivePlayers.Num() - 1; j >= 0; j--)
        if ((void*)GameMode->AlivePlayers[j] == Ctrl)
            GameMode->AlivePlayers.Remove(j);
    SeenAliveBots.erase(Ctrl);
    Brains.erase(Ctrl);
}

static void TickGraves(AFortGameMode* GameMode, float Now)
{
    int Done = 0;
    for (size_t i = 0; i < Graves.size() && Done < 2;)
    {
        if (Now < Graves[i].At)
        {
            i++;
            continue;
        }
        const FGrave G = Graves[i];
        Graves.erase(Graves.begin() + i);
        Done++;
        auto Ctrl = G.Ctrl.Get();
        if (Ctrl)
            ForgetController(GameMode, (void*)Ctrl);
        if (!FConfiguration::bInfiniteBuryBots || Inf.Faults > 3)
            continue;
        auto Bag = Ctrl ? (AActor*)((::AFortAthenaAIBotController*)Ctrl)->Inventory : nullptr;
        if (Ctrl)
        {
            if (auto Pawn = (AActor*)((AFortPlayerControllerAthena*)Ctrl)->Pawn)
                DestroyQuietly(Pawn);
            DestroyQuietly(Ctrl);
        }
        if (Bag)
            DestroyQuietly(Bag);
        if (auto State = G.State.Get())
            DestroyQuietly(State);
        Inf.Buried++;
    }
}

static bool SendOneAway(AFortGameMode* GameMode, float Now)
{
    const FAgent* Best = nullptr;
    double BestD = -1.0;
    for (auto& A : Agents)
    {
        if (A.bHuman || A.bNPC || A.Health <= 0.f || EliminatedBots.count((void*)A.Ctrl))
            continue;
        double Least = 1e8;
        for (auto& H : Agents)
            if (H.bHuman && H.Health > 0.f)
                Least = (std::min)(Least, Dist2D(A.Loc, H.Loc));
        if (Least > BestD)
        {
            BestD = Least;
            Best = &A;
        }
    }
    if (!Best)
        return false;
    void* Ctrl = (void*)Best->Ctrl;
    auto Pawn = (AActor*)Best->Pawn;
    EliminatedBots.insert(Ctrl);
    LootAlreadyDropped.insert(Ctrl);
    FGrave Grave;
    auto Known = KnownBots.find(Ctrl);
    LogLine("[Infinite] '%s' makes room for a player (%.0f m from the nearest one).", Known != KnownBots.end() ? Known->second.Name.c_str() : "a bot", BestD / 100.0);
    if (Known != KnownBots.end())
    {
        Grave.Ctrl = Known->second.Ctrl;
        Grave.State = Known->second.State;
        KnownBots.erase(Known);
    }
    else
        Grave.Ctrl = TWeakObjectPtr<AActor>((AActor*)Best->Ctrl);
    Grave.At = Now + 2.f;
    Graves.push_back(Grave);
    SeenAliveBots.erase(Ctrl);
    DestroyQuietly(Pawn);
    Inf.Away++;
    return true;
}

static void TickComebacks(AFortGameMode* GameMode, AFortGameStateAthena* GameState, float Now, int Players)
{
    int Alive = 0;
    AActor* Someone = nullptr;
    for (int i = 0; i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS) || !PS->HasOwner() || !PS->Owner)
            continue;
        auto Ctrl = (AFortPlayerControllerAthena*)PS->Owner;
        if (EliminatedBots.count((void*)Ctrl) || !Ctrl->Pawn || ((AFortPlayerPawnAthena*)Ctrl->Pawn)->GetHealth() <= 0.f)
            continue;
        Alive++;
        Someone = (AActor*)Ctrl->Pawn;
        auto& Known = KnownBots[(void*)Ctrl];
        if (!Known.Ctrl.Get())
        {
            Known.Ctrl = TWeakObjectPtr<AActor>((AActor*)Ctrl);
            Known.State = TWeakObjectPtr<AActor>((AActor*)PS);
        }
        if (Known.Name.empty())
            Known.Name = SafeNameOf(PS);
        Known.Kills = PS->HasKillScore() ? (int)PS->KillScore : 0;
    }

    for (size_t i = 0; i < Asked.size();)
    {
        if (Now - Asked[i].At < 12.f)
        {
            i++;
            continue;
        }
        Asked[i].Who.Due = Now;
        Comebacks.push_back(Asked[i].Who);
        Asked.erase(Asked.begin() + i);
        if (++Inf.Late == 5 && Inf.Spawned == 0)
        {
            Inf.Way = 1 - Inf.Way;
            Inf.Late = 0;
            LogLine("[Infinite] No bot came back that way: trying %s.", Inf.Way ? "from the first island" : "from the sky");
        }
    }

    const int Wanted = (std::max)(0, FConfiguration::AutoFillTargetPlayerCount - Players);
    if (Alive + (int)Asked.size() > Wanted)
    {
        if (!Comebacks.empty())
            Comebacks.erase(Comebacks.begin());
        else if (Now >= Inf.NextAway && SendOneAway(GameMode, Now))
            Inf.NextAway = Now + 1.5f;
        return;
    }
    while (Alive + (int)(Asked.size() + Comebacks.size()) > Wanted && !Comebacks.empty())
        Comebacks.pop_back();
    if (Alive + (int)(Asked.size() + Comebacks.size()) < Wanted && Now >= Inf.NextCount)
    {
        Inf.NextCount = Now + 1.f;
        FComeback New;
        New.Due = Now + 1.f;
        Comebacks.push_back(New);
    }
    for (int Rounds = 0; Rounds < 2; Rounds++)
    {
        size_t Ready = Comebacks.size();
        for (size_t i = 0; i < Comebacks.size() && Ready == Comebacks.size(); i++)
            if (Now >= Comebacks[i].Due)
                Ready = i;
        if (Ready == Comebacks.size() || Asked.size() >= 8)
            break;
        if (!Someone)
            ForEachPlayer(GameState, [&](AFortPlayerStateAthena*, AFortPlayerControllerAthena* P) { if (P->Pawn) Someone = (AActor*)P->Pawn; });
        const bool bAsked = Inf.Way == 0 ? AskForBotAt(InfiniteSky(Someone)) : SpawnBots(FVector(0, 0, 0), 1) > 0;
        if (!bAsked)
        {
            Comebacks[Ready].Due = Now + 2.f;
            break;
        }
        FAsked A;
        A.Who = Comebacks[Ready];
        A.At = Now;
        Asked.push_back(A);
        Comebacks.erase(Comebacks.begin() + Ready);
    }
}

static int TickGuests(AFortGameMode* GameMode, AFortGameStateAthena* GameState, float Now)
{
    int Players = 0;
    ForEachPlayer(GameState, [&](AFortPlayerStateAthena* PS, AFortPlayerControllerAthena* Player)
    {
        Players++;
        auto& G = Guests[(void*)PS];
        if (G.FirstSeen <= 0.f)
        {
            G.FirstSeen = Now;
            G.bIn = Now - BusStartedTime < 5.f;
        }
        if (G.Name.empty())
            G.Name = SafeNameOf(PS);

        if (PS->HasTeamIndex())
            for (int i = 0; i < GameState->PlayerArray.Num(); i++)
            {
                auto Other = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
                if (!Other || Other == PS || !Other->HasbIsABot() || !Other->bIsABot || NPCs::IsNPC(Other) || (uint8)Other->TeamIndex != (uint8)PS->TeamIndex)
                    continue;
                uint8 Team = AllocateFreeTeam(GameState);
                Other->TeamIndex = Team;
                if (Other->HasSquadId())
                {
                    Other->SquadId = Team;
                    Other->OnRep_SquadId();
                }
            }

        auto Pawn = (AFortPlayerPawnAthena*)Player->Pawn;
        const bool bLives = Pawn && Pawn->GetHealth() > 0.f;
        if (Now >= G.NextTell)
        {
            G.NextTell = Now + 8.f;
            SendTo(Player, "STARK|RESPAWN|" + std::to_string((int)FConfiguration::InfiniteRespawnSeconds));
        }
        if (!G.bWelcomed && !G.bIn && !G.Name.empty() && Now - G.FirstSeen > 4.f)
        {
            G.bWelcomed = true;
            Announce(GameState, "JOIN", G.Name);
        }
        if (Now - BusStartedTime < 25.f && G.bIn)
            return;

        if (bLives)
        {
            G.GoneSince = -1.f;
            if (G.Pawn != (void*)Pawn)
            {
                G.Moves = G.Pawn && G.bIn ? 0 : 9;
                G.Pawn = (void*)Pawn;
                G.PawnSince = Now;
                G.Backs = 0;
            }
            static const float BackAt[] = { 0.6f, 1.6f, 3.5f, 6.f };
            if (G.Backs < 4 && Now - G.PawnSince > BackAt[G.Backs])
            {
                G.Backs++;
                SendTo(Player, "STARK|BACK");
            }
            if (Inf.bZone && G.Moves < 3 && Now - G.PawnSince > 0.25f + 0.6f * G.Moves)
            {
                V3 Centre;
                double Size = 0.0;
                InfiniteRing(Now, Centre, Size);
                const V3 At = ToV(Pawn->K2_GetActorLocation());
                const double Away = Dist2D(At, Centre);
                LogLine("[Infinite] '%s' is back, check %d: X=%.0f Y=%.0f Z=%.0f, %.0f m from the middle of the zone, radius %.0f m.", G.Name.c_str(), ++G.Moves, At.X, At.Y, At.Z, Away / 100.0, Size / 100.0);
                if (Away > Size * 0.8)
                {
                    FVector Sky{};
                    InfiniteReturn((AActor*)Pawn, Sky);
                    const bool bMoved = Pawn->K2_TeleportTo(Sky, Pawn->K2_GetActorRotation());
                    if (!bMoved)
                        Pawn->K2_SetActorLocation(Sky, false, (void*)nullptr, true);
                    Pawn->BeginSkydiving(false);
                    LogLine("[Infinite] Out of the zone: moved to X=%.0f Y=%.0f.", (double)Sky.X, (double)Sky.Y);
                }
            }
            if (G.bIn)
                NoStormInside(PS, Pawn, G, Now);
            if (!G.bIn && Now - G.PawnSince > 3.f && Now >= G.NextTry)
            {
                G.NextTry = Now + 5.f;
                V3 Centre;
                double Size = 0.0;
                InfiniteRing(Now, Centre, Size);
                if (Dist2D(ToV(Pawn->K2_GetActorLocation()), Centre) > Size * 1.6)
                {
                    FVector Sky{};
                    InfiniteReturn((AActor*)Pawn, Sky);
                    if (!Pawn->K2_TeleportTo(Sky, Pawn->K2_GetActorRotation()))
                        Pawn->K2_SetActorLocation(Sky, false, (void*)nullptr, true);
                    Pawn->BeginSkydiving(false);
                    ShieldedUntil[(void*)Pawn] = GStormTick + (int)(FConfiguration::InfiniteShieldSeconds * 30.f);
                }
                AFortPlayerControllerAthena::GiveLateKit(Player);
                Pawn->SetShield(100.f);
                G.bIn = true;
                LogLine("[Infinite] '%s' has joined and drops above the zone.", G.Name.c_str());
            }
            return;
        }
        if (G.GoneSince < 0.f)
            G.GoneSince = Now;
        const FEnd End = Ends[(void*)PS];
        if (End.bByHand)
        {
            const int Left = (std::max)(0, (int)ceilf(End.Since + FConfiguration::InfiniteRespawnSeconds + 0.9f - Now));
            if (Left != End.Said)
            {
                Ends[(void*)PS].Said = Left;
                SendTo(Player, "STARK|SAY|BACKIN|" + std::to_string(Left));
            }
        }
        const float Patience = FConfiguration::InfiniteRespawnSeconds + (End.bByHand ? 0.9f : G.bIn ? 3.5f : 5.f);
        if (Now - G.GoneSince > Patience && Now >= G.NextTry)
        {
            G.NextTry = Now + 6.f;
            Inf.ByHand++;
            LogLine("[Infinite] The game did not bring '%s' back: done by the server.", G.Name.c_str());
            AActor* Someone = Agents.empty() ? nullptr : (AActor*)Agents[0].Pawn;
            FVector Sky{};
            if (InfiniteReturn(Someone, Sky))
                AFortPlayerControllerAthena::ComeBack(Player, Sky);
        }
    });
    return Players;
}

static void RemovePickups(UWorld* World, size_t Keep, double AwayFromPlayers)
{
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, AFortPickupAthena::StaticClass(), &Found);
    if ((size_t)Found.Num() > Keep)
    {
        std::vector<std::pair<double, AActor*>> Far;
        for (int i = 0; i < Found.Num(); i++)
        {
            if (!Found[i])
                continue;
            const V3 At = ToV(Found[i]->K2_GetActorLocation());
            double Least = 1e9;
            for (auto& A : Agents)
                if (A.bHuman)
                    Least = (std::min)(Least, Dist2D(A.Loc, At));
            if (Least >= AwayFromPlayers)
                Far.push_back({ Least, Found[i] });
        }
        std::sort(Far.begin(), Far.end(), [](const auto& L, const auto& R) { return L.first > R.first; });
        const size_t Many = (std::min)(Far.size(), (size_t)Found.Num() - Keep);
        for (size_t i = 0; i < Many; i++)
            DestroyQuietly(Far[i].second);
        if (Many)
            LogLine("[Infinite] %zu item(s) taken off the ground, %d were there.", Many, Found.Num());
    }
    Found.Free();
    LootOnMap.clear();
    NextLootScan = 0.f;
}

static void FillChests(UWorld* World)
{
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, ABuildingContainer::StaticClass(), &Found);
    int Filled = 0;
    for (int i = 0; i < Found.Num(); i++)
    {
        auto Box = (ABuildingContainer*)Found[i];
        if (!Box || !Box->bAlreadySearched || (Box->HasbDestroyed() && Box->bDestroyed))
            continue;
        const std::string N = BotClassName(Box);
        if (N.find("Vault") != std::string::npos || N.find("Boss") != std::string::npos || (N.find("Chest") == std::string::npos && N.find("Ammo") == std::string::npos))
            continue;
        Box->bAlreadySearched = false;
        Box->OnRep_bAlreadySearched();
        Box->ForceNetUpdate();
        Filled++;
    }
    Found.Free();
    NextChestScan = 0.f;
    LogLine("[Infinite] %d chest(s) and ammo box(es) filled again.", Filled);
}

static void TickCleaning(UWorld* World, AFortGameStateAthena* GameState, float Now)
{
    if (!Inf.bZone)
        return;
    if (!Inf.bWarned && Now >= Inf.CleanAt - FConfiguration::InfiniteCleanWarning)
    {
        Inf.bWarned = true;
        Announce(GameState, "CLEANSOON", std::to_string((int)FConfiguration::InfiniteCleanWarning));
    }
    if (Now >= Inf.CleanAt)
    {
        Inf.CleanAt = Now + FConfiguration::InfiniteCleanMinutes * 60.f;
        Inf.bWarned = false;
        Inf.bCleaning = true;
        Inf.Cleanings++;
        ToClean = BuildOrder;
        ToClean.insert(ToClean.end(), PlayerBuilds.begin(), PlayerBuilds.end());
        BuildOrder.clear();
        PlayerBuilds.clear();
        BuiltByBots.clear();
        RemovePickups(World, 0, 0.0);
        FillChests(World);
        Announce(GameState, "CLEAN");
        LogLine("[Infinite] Cleaning number %d: %zu build(s) to take away.", Inf.Cleanings, ToClean.size());
    }
    for (int i = 0; i < 60 && !ToClean.empty(); i++)
    {
        auto Piece = ToClean.back();
        ToClean.pop_back();
        if (PieceStands(Piece))
            Piece.Get()->SilentDie(true);
    }
    if (Inf.bCleaning && ToClean.empty())
        Inf.bCleaning = false;

    if (Now < Inf.NextTidy)
        return;
    Inf.NextTidy = Now + 10.f;
    RemovePickups(World, (size_t)FConfiguration::InfiniteItemsOnGround, 6000.0);
    if (BuildOrder.size() > (size_t)FConfiguration::InfiniteBotBuilds)
    {
        V3 Centre;
        double Size = 0.0;
        InfiniteRing(Now, Centre, Size);
        size_t Left = BuildOrder.size() - (size_t)FConfiguration::InfiniteBotBuilds;
        std::vector<TWeakObjectPtr<ABuildingSMActor>> Kept;
        for (auto& P : BuildOrder)
        {
            if (!PieceStands(P))
                continue;
            bool bGoes = false;
            if (Left > 0)
            {
                const V3 At = ToV(P.Get()->K2_GetActorLocation());
                bGoes = true;
                for (auto& A : Agents)
                    if (Dist2D(A.Loc, At) < (A.bHuman ? 8000.0 : 700.0))
                    {
                        bGoes = false;
                        break;
                    }
            }
            if (bGoes)
            {
                ToClean.push_back(P);
                Left--;
            }
            else
                Kept.push_back(P);
        }
        BuildOrder.swap(Kept);
    }
}

static void TickBoard(AFortGameStateAthena* GameState, float Now)
{
    if (Now < Inf.NextBoard)
        return;
    Inf.NextBoard = Now + 2.f;
    struct FRow { std::string Name; int Kills; void* Who; bool bHuman; };
    std::vector<FRow> Rows;
    std::set<std::string> There;
    for (int i = 0; i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        if (!PS || !PS->HasbIsABot() || NPCs::IsNPC(PS) || !PS->HasOwner() || !PS->Owner || (PS->bIsABot && EliminatedBots.count((void*)PS->Owner)))
            continue;
        const std::string Name = OneField(SafeNameOf(PS));
        if (Name.empty())
            continue;
        There.insert(Name);
        Rows.push_back({ Name, PS->HasKillScore() ? (int)PS->KillScore : 0, (void*)PS, !PS->bIsABot });
    }
    for (auto& C : Comebacks)
        if (!C.Name.empty() && There.insert(OneField(C.Name)).second)
            Rows.push_back({ OneField(C.Name), C.Kills, nullptr, false });
    for (auto& A : Asked)
        if (!A.Who.Name.empty() && There.insert(OneField(A.Who.Name)).second)
            Rows.push_back({ OneField(A.Who.Name), A.Who.Kills, nullptr, false });
    if (Rows.empty())
        return;
    std::stable_sort(Rows.begin(), Rows.end(), [](const FRow& L, const FRow& R) { return L.Kills > R.Kills; });

    std::string Top;
    for (size_t i = 0; i < Rows.size() && i < (size_t)FConfiguration::InfiniteBoardRows; i++)
        Top += "|" + Rows[i].Name + "|" + std::to_string(Rows[i].Kills);
    const int Left = (int)(std::max)(0.f, Inf.Arrives - Now);
    ForEachPlayer(GameState, [&](AFortPlayerStateAthena* PS, AFortPlayerControllerAthena* Player)
    {
        int Rank = 0, Kills = 0;
        for (size_t i = 0; i < Rows.size(); i++)
            if (Rows[i].Who == (void*)PS)
            {
                Rank = (int)i + 1;
                Kills = Rows[i].Kills;
            }
        SendTo(Player, "STARK|TOP|" + std::to_string(Rank) + "|" + std::to_string(Kills) + "|" + std::to_string(Rows.size()) + "|" + std::to_string(Left) + Top);
    });

    if (Rows[0].Kills >= 3 && Rows[0].Name != Inf.Leader && (Rows.size() < 2 || Rows[0].Kills > Rows[1].Kills) && Now >= Inf.NextLeader)
    {
        const bool bFirst = Inf.Leader.empty();
        Inf.Leader = Rows[0].Name;
        Inf.NextLeader = Now + 45.f;
        if (Rows[0].bHuman || !bFirst)
            Announce(GameState, "LEAD", Inf.Leader);
    }
}

static const char* InfiniteOver()
{
    const float Now = (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
    if (Inf.RestartAt > 0.f && Now >= Inf.RestartAt)
        return "end";
    if (Inf.EmptySince >= 0.f && Now - Inf.EmptySince > FConfiguration::InfiniteEmptySeconds && bMovedToIsland)
        return "left";
    return nullptr;
}

static void TickInfinite(UWorld* World, AFortGameMode* GameMode, AFortGameStateAthena* GameState, float Now)
{
    if (!IsInfinite() || !bBusDeparted)
        return;
    TickInfiniteZone(World, GameMode, GameState, Now);
    const int Players = TickGuests(GameMode, GameState, Now);
    if (bMovedToIsland)
    {
        TickComebacks(GameMode, GameState, Now, Players);
        MoveSomeBotsToIsland(4);
    }
    TickGraves(GameMode, Now);
    TickCleaning(World, GameState, Now);
    TickBoard(GameState, Now);

    if (Players > 0)
        Inf.EmptySince = -1.f;
    else if (Inf.EmptySince < 0.f)
        Inf.EmptySince = Now;

    const int Things = TUObjectArray::Num(), Most = TUObjectArray::Max();
    static ULONGLONG FreeMb = 100000;
    static float NextMemory = 0.f, LowSince = -1.f, Began = Now;
    if (Now >= NextMemory)
    {
        NextMemory = Now + 10.f;
        MEMORYSTATUSEX Memory{ sizeof(Memory) };
        if (GlobalMemoryStatusEx(&Memory))
            FreeMb = Memory.ullAvailPageFile >> 20;
        if (FreeMb >= (ULONGLONG)FConfiguration::InfiniteFreeMemoryMb)
            LowSince = -1.f;
        else if (LowSince < 0.f)
            LowSince = Now;
    }
    const bool bLowMemory = LowSince >= 0.f && Now - LowSince > FConfiguration::InfiniteLowMemorySeconds;
    const bool bManyThings = Most > 0 && Things > (int)(Most * 0.90);
    if (Inf.RestartAt <= 0.f && (bManyThings || (bLowMemory && Now - Began > FConfiguration::InfiniteLeastMinutes * 60.f)))
    {
        LogLine("[Infinite] This match has to start again: %s (%d things of %d, %llu MB free on the PC).", bManyThings ? "too many things in memory" : "the PC has no memory left", Things, Most, FreeMb);
        Inf.RestartAt = Now + 60.f;
        Announce(GameState, "RESTART", "60");
    }
    if (Now >= Inf.NextLog)
    {
        Inf.NextLog = Now + 30.f;
        LogLine("[Infinite] players %d | bots dead %d, back %d, waiting %zu, asked %zu, sent away %d, taken away %d | players brought back by the server %d | things in memory %d of %d (%.0f%%), %llu MB free on the PC | faults %d",
                Players, Inf.Deaths, Inf.Spawned, Comebacks.size(), Asked.size(), Inf.Away, Inf.Buried, Inf.ByHand, Things, Most, Most > 0 ? 100.0 * Things / Most : 0.0, FreeMb, Inf.Faults);
    }
}
