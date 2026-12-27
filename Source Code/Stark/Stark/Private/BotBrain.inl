struct V3
{
    double X = 0.0, Y = 0.0, Z = 0.0;
};

static V3 ToV(const FVector& V) { V3 O; O.X = V.X; O.Y = V.Y; O.Z = V.Z; return O; }
static FVector ToF(const V3& V) { return FVector(V.X, V.Y, V.Z); }
static double Dist2D(const V3& A, const V3& B) { return sqrt((A.X - B.X) * (A.X - B.X) + (A.Y - B.Y) * (A.Y - B.Y)); }
static double Dist3D(const V3& A, const V3& B) { const double D = Dist2D(A, B); return sqrt(D * D + (A.Z - B.Z) * (A.Z - B.Z)); }
static double YawTo(const V3& A, const V3& B) { return atan2(B.Y - A.Y, B.X - A.X) * 57.29577951308232; }
static double WrapYaw(double Yaw) { while (Yaw > 180.0) Yaw -= 360.0; while (Yaw < -180.0) Yaw += 360.0; return Yaw; }
static double Rnd(double Low, double High) { return Low + (High - Low) * ((double)rand() / (double)RAND_MAX); }
static bool Chance(double P) { return Rnd(0.0, 1.0) < P; }
static V3 Ahead(const V3& From, double Yaw, double Distance)
{
    V3 O = From;
    O.X += cos(Yaw / 57.29577951308232) * Distance;
    O.Y += sin(Yaw / 57.29577951308232) * Distance;
    return O;
}

static bool CallWithBool(const UObject* Object, const char* Name, bool Value)
{
    auto Fn = Object ? Object->GetFunction(Name) : nullptr;
    if (!Fn)
        return false;
    uint8 Params[0x100] = {};
    if (Fn->GetPropertiesSize() > (int32)sizeof(Params))
        return false;
    Params[0] = Value ? 1 : 0;
    Object->ProcessEvent(Fn, Params);
    return true;
}

static bool CallWithObject(const UObject* Object, const char* Name, const UObject* Value)
{
    auto Fn = Object ? Object->GetFunction(Name) : nullptr;
    if (!Fn)
        return false;
    alignas(8) uint8 Params[0x100] = {};
    if (Fn->GetPropertiesSize() > (int32)sizeof(Params))
        return false;
    *(const UObject**)Params = Value;
    Object->ProcessEvent(Fn, Params);
    return true;
}

struct FAgent
{
    AFortPlayerStateAthena* PS = nullptr;
    AFortPlayerControllerAthena* Ctrl = nullptr;
    AFortPlayerPawnAthena* Pawn = nullptr;
    V3 Loc;
    float Health = 0.f;
    bool bHuman = false;
    bool bNPC = false;
    bool bInAir = false;
};

static std::vector<FAgent> Agents;
static std::map<void*, int> AgentByPawn;

static void CollectNPCs(std::vector<FAgent>& Out);

static const FAgent* AgentOf(void* Pawn)
{
    auto It = Pawn ? AgentByPawn.find(Pawn) : AgentByPawn.end();
    return It == AgentByPawn.end() ? nullptr : &Agents[(size_t)It->second];
}

static void RefreshAgents(AFortGameStateAthena* GameState)
{
    Agents.clear();
    AgentByPawn.clear();

    for (int i = 0; i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        if (!PS || !PS->HasOwner() || !PS->Owner || NPCs::IsNPC(PS))
            continue;
        FAgent A;
        A.PS = PS;
        A.Ctrl = (AFortPlayerControllerAthena*)PS->Owner;
        A.Pawn = (AFortPlayerPawnAthena*)A.Ctrl->Pawn;
        if (!A.Pawn)
            continue;
        A.Health = A.Pawn->GetHealth();
        if (A.Health <= 0.f)
            continue;
        A.Loc = ToV(A.Pawn->K2_GetActorLocation());
        A.bHuman = !(PS->HasbIsABot() && PS->bIsABot);
        A.bInAir = (A.Pawn->HasbIsSkydiving() && A.Pawn->bIsSkydiving) || (A.Pawn->HasbIsParachuteOpen() && A.Pawn->bIsParachuteOpen);
        Agents.push_back(A);
    }

    CollectNPCs(Agents);

    for (size_t i = 0; i < Agents.size(); i++)
        AgentByPawn[(void*)Agents[i].Pawn] = (int)i;
}

struct FLook
{
    bool bHit = false;
    AActor* Actor = nullptr;
    double Distance = 0.0;
    double NormalZ = 0.0;
    V3 At;
};

static int GTraces = 0;

static FLook LookAlong(AActor* Self, const V3& From, const V3& To)
{
    FLook Out;
    if (!Self || !BotTraceAvailable())
        return Out;

    static int32 ActorOff = -2, PointOff = -2, NormalOff = -2;
    if (ActorOff == -2)
    {
        auto Hit = FindStruct("HitResult");
        ActorOff = Hit ? (int32)Hit->GetOffset("Actor") : -1;
        PointOff = Hit ? (int32)Hit->GetOffset("ImpactPoint") : -1;
        NormalOff = Hit ? (int32)Hit->GetOffset("ImpactNormal") : -1;
        LogLine("[Brain] Trace results: actor %s, point %s, normal %s.", ActorOff >= 0 ? "ok" : "MISSING", PointOff >= 0 ? "ok" : "MISSING",
                NormalOff >= 0 ? "ok" : "MISSING");
    }

    alignas(16) uint8 Buffer[0x400];
    memset(Buffer, 0, sizeof(Buffer));
    const FVector A = ToF(From), B = ToF(To);
    GTraces++;
    Out.bHit = BotTraceGuarded(Self, &A, &B, 0, Buffer);
    if (GTraceFaulted || !Out.bHit)
    {
        Out.bHit = false;
        return Out;
    }

    if (ActorOff >= 0)
        Out.Actor = (AActor*)((FWeakObjectPtr*)(Buffer + ActorOff))->Get();
    if (PointOff >= 0)
    {
        auto P = (float*)(Buffer + PointOff);
        Out.At.X = P[0]; Out.At.Y = P[1]; Out.At.Z = P[2];
        Out.Distance = Dist3D(From, Out.At);
    }
    if (NormalOff >= 0)
        Out.NormalZ = ((float*)(Buffer + NormalOff))[2];
    return Out;
}

static bool IsSolid(const FLook& L)
{
    return L.bHit && L.NormalZ < 0.6 && !AgentOf((void*)L.Actor);
}

static bool GroundBelow(AActor* Self, const V3& From, double Depth, double& OutZ)
{
    V3 End = From;
    End.Z -= Depth;
    const FLook L = LookAlong(Self, From, End);
    if (L.bHit)
        OutZ = L.At.Z;
    return L.bHit;
}

enum class EKind : uint8 { None, Pump, SMG, Pistol, AR, Sniper, Explosive, Heal, Pickaxe, Boss };

struct FItemInfo
{
    EKind Kind = EKind::None;
    double Max = 0.0, Pref = 0.0;
    bool bAuto = false;
    float Interval = 0.3f;
    int Rarity = 0;
    float HealthGain = 0.f, HealthCap = 0.f, ShieldGain = 0.f, ShieldCap = 0.f, UseTime = 0.f;
};

static bool IsGun(EKind K) { return K >= EKind::Pump && K <= EKind::Explosive; }

static const FItemInfo& InfoOf(const UFortItemDefinition* Def)
{
    static std::map<const void*, FItemInfo> Cache;
    static const FItemInfo Nothing;
    if (!Def)
        return Nothing;
    auto Known = Cache.find(Def);
    if (Known != Cache.end())
        return Known->second;

    FItemInfo I;
    const std::string N = BotObjectName((const UObject*)Def);
    auto Has = [&](const char* Text) { return N.find(Text) != std::string::npos; };
    auto Gun = [&](EKind K, double Max, double Pref, bool bAuto, float Interval)
    {
        I.Kind = K; I.Max = Max; I.Pref = Pref; I.bAuto = bAuto; I.Interval = Interval;
    };
    auto Heal = [&](float H, float HCap, float S, float SCap, float Time)
    {
        I.Kind = EKind::Heal; I.HealthGain = H; I.HealthCap = HCap; I.ShieldGain = S; I.ShieldCap = SCap; I.UseTime = Time;
    };

    if (Has("Bandage") && !Has("Bazooka") && !Has("Launcher"))  Heal(15.f, 75.f, 0.f, 0.f, 3.5f);
    else if (Has("Medkit") && !Has("SuperMedkit"))                                     Heal(100.f, 100.f, 0.f, 0.f, 10.f);
    else if (Has("ShieldSmall"))                                Heal(0.f, 0.f, 25.f, 50.f, 2.f);
    else if (N == "Athena_Shields")                             Heal(0.f, 0.f, 50.f, 100.f, 5.f);
    else if (Has("PurpleStuff"))                                Heal(75.f, 100.f, 75.f, 100.f, 10.f);
    else if (N == "Athena_ChillBronco")                         Heal(20.f, 100.f, 20.f, 100.f, 1.f);
    else if (Has("SuperMedkit"))                                Heal(100.f, 100.f, 100.f, 100.f, 15.f);
    else if (Has("Flopper_JellyFish"))                          Heal(20.f, 100.f, 20.f, 100.f, 1.f);
    else if (Has("Flopper_Shield"))                             Heal(0.f, 0.f, 50.f, 100.f, 1.f);
    else if (Has("Flopper_Effective"))                          Heal(100.f, 100.f, 100.f, 100.f, 1.f);
    else if (N == "WID_Athena_Flopper")                         Heal(40.f, 100.f, 0.f, 0.f, 1.f);
    else if (Has("HopFlopper") || Has("FireFlopper") || Has("Flopper_Thermal")) Heal(15.f, 100.f, 0.f, 0.f, 1.f);
    else if (N == "WID_Athena_FlopperSmall")                    Heal(15.f, 75.f, 0.f, 0.f, 1.f);
    else if (Has("Harvest_Pickaxe"))                            I.Kind = EKind::Pickaxe;
    else if (Has("Vertigo_Punch"))                              Gun(EKind::Boss, 1800.0, 900.0, false, 3.f);
    else if (Has("Tapas_SkyStrike"))                            Gun(EKind::Boss, 4000.0, 1500.0, false, 3.f);
    else if (Has("Squash_Whirlwind"))                           Gun(EKind::Boss, 800.0, 400.0, false, 3.f);
    else if (Has("Plum_KineticAbs"))                            Gun(EKind::Boss, 1500.0, 600.0, false, 3.f);
    else if (Has("Grape_BrambleShield"))                        Gun(EKind::Boss, 2500.0, 1000.0, false, 3.f);
    else if (Has("HighTower") || Has("WID_Boss"))               Gun(EKind::Boss, 4500.0, 1200.0, !Has("BallLightning") && !Has("Cannon"), 3.f);
    else if (Has("WID_Shotgun"))                                Gun(EKind::Pump, 2000.0, 350.0, false, Has("Standard") || Has("Pump") ? 1.1f : 0.75f);
    else if (Has("WID_SMG") || Has("PDW") || Has("Pistol_Scavenger") || Has("SMG") || Has("AutoHeavy"))
                                                                Gun(EKind::SMG, 3500.0, 800.0, true, 0.1f);
    else if (Has("HandCannon") || Has("Flintlock"))             Gun(EKind::Pistol, 4500.0, 1100.0, false, Has("Flintlock") ? 2.4f : 1.3f);
    else if (Has("WID_Pistol") || Has("WID_DualPistol"))        Gun(EKind::Pistol, 3500.0, 1000.0, false, 0.28f);
    else if (Has("WID_Assault") || Has("WID_LMG"))              Gun(EKind::AR, 6000.0, 1500.0, !Has("SemiAuto"), 0.3f);
    else if (Has("WID_Sniper"))                                 Gun(EKind::Sniper, 15000.0, 3000.0, false, 2.6f);
    else if (Has("WID_Launcher") || Has("WID_RocketLauncher") || Has("WID_GrenadeLauncher"))
                                                                Gun(EKind::Explosive, 5000.0, 2000.0, false, 2.f);

    if (I.Kind == EKind::None && !Has("Bow") && !Has("FiendHunter"))
        switch (LateGame::KindOf(Def))
        {
        case EArm::Shotgun: Gun(EKind::Pump, 2000.0, 350.0, false, 0.9f); break;
        case EArm::SMG:     Gun(EKind::SMG, 3500.0, 800.0, true, 0.1f); break;
        case EArm::Pistol:  Gun(EKind::Pistol, 3500.0, 1000.0, false, 0.28f); break;
        case EArm::Assault: Gun(EKind::AR, 6000.0, 1500.0, true, 0.3f); break;
        case EArm::Sniper:  Gun(EKind::Sniper, 15000.0, 3000.0, false, 2.6f); break;
        case EArm::Special: Gun(EKind::Explosive, 5000.0, 2000.0, false, 2.f); break;
        default: break;
        }

    if (IsGun(I.Kind) && (Has("Grappler") || Has("Hook_Gun") || Has("Harpoon") || Has("Flare") || Has("Bandage") || Has("Creative") || Has("Prop")))
        I = FItemInfo{};

    if (Def->HasRarity())
        I.Rarity = (int)Def->Rarity;
    return Cache.emplace(Def, I).first->second;
}

struct FLevelProfile
{
    const char* Name;
    double AimError;
    float ReactMin, ReactMax;
    float SwapDelay;
    float HealHealth, HealShield;
    bool bCrouch, bRetreat, bCombo;
    float MatsWanted;
    double BuildPace;
    double WallOnSight, WallOnHit, Ramp, BoxToHeal, BoxClose;
    double Mechanics, ExtraMistakes;
};

static const FLevelProfile Levels[3] = {
    { "beginner", 1.00, 0.60f, 1.20f, 1.60f, 50.f,  0.f, false, false, false,  400.f, 1.6, 0.25, 0.55, 0.35, 0.50, 0.30, 0.45, 0.40 },
    { "good",     0.45, 0.30f, 0.60f, 0.80f, 70.f, 40.f, false, true,  false,  800.f, 1.15, 0.80, 0.85, 0.75, 0.95, 0.70, 0.75, 0.15 },
    { "strong",   0.22, 0.12f, 0.30f, 0.35f, 90.f, 75.f, true,  true,  true,  1200.f, 0.82, 1.00, 1.00, 0.95, 1.00, 0.95, 1.00, 0.00 },
};

struct FTraits { double Aggression, Build, Caution, Tactics, Mechanics, Mistakes; };

enum { Style_Aggressive, Style_Builder, Style_Defensive, Style_Tactical, Style_Competitive, Style_Unpredictable, Style_Count };
static const char* StyleNames[Style_Count] = { "aggressive", "builder", "defensive", "tactical", "competitive", "unpredictable" };
static const FTraits Styles[Style_Count] = {
    { 0.90, 0.50, 0.20, 0.35, 0.55, 0.50 },
    { 0.60, 0.95, 0.40, 0.50, 0.75, 0.40 },
    { 0.25, 0.65, 0.90, 0.50, 0.55, 0.40 },
    { 0.50, 0.50, 0.60, 0.90, 0.60, 0.35 },
    { 0.75, 0.85, 0.55, 0.80, 0.95, 0.15 },
    { 0.60, 0.60, 0.50, 0.50, 0.60, 0.40 },
};

struct FCell { int X = 0, Y = 0, Z = 0; };

struct FMove
{
    bool bGoal = false;
    V3 Goal;
    double Stop = 120.0;
    float Speed = 410.f;
    bool bYaw = false;
    double Yaw = 0.0;

    double Avoid = 0.0;
    int Side = 1;
    float SideUntil = 0.f, NextProbe = 0.f, NextJump = 0.f, JumpedAt = -1.f;
    V3 StuckFrom;
    float StuckAt = 0.f, SideStepUntil = 0.f, IgnoreCliffsUntil = 0.f;
    int StuckStage = 0;
    bool bGaveUp = false;
    TWeakObjectPtr<AActor> Blocker{ -1, 0 };
};

struct FBoxState
{
    bool bActive = false;
    FCell Cell;
    TWeakObjectPtr<ABuildingSMActor> Piece[7];
    bool bTried[7] = {};
    bool bSkip[7] = {};
    float RebuildAt[7] = {};
    int Refusals[7] = {};
    float Since = 0.f, QuietSince = 0.f, NextPiece = 0.f;
    int EditSide = -1;
    float EditUntil = 0.f, NextEdit = 0.f;
    bool bLeaving = false;
    int FromSide = -1;
    float EnterUntil = 0.f;
};

struct FEscape
{
    bool bActive = false;
    int Phase = 0;
    int Side = 0, Storeys = 0;
    FCell Cell;
    V3 Out;
    float Since = 0.f, PhaseAt = 0.f;
};

struct FTake
{
    int Stage = 0;
    FCell Cell;
    int Side = 0;
    float Until = 0.f;
    TWeakObjectPtr<ABuildingSMActor> Wall{ -1, 0 };
};

struct FCrank
{
    bool bActive = false;
    FCell Cell;
    int Side = 0, Turn = 1, Left = 0, Piece = 0;
    float Until = 0.f;
};

struct FLeap
{
    int Tool = 0, Step = 0;
    const UFortItemDefinition* Item = nullptr;
    int Count = 0;
    double Yaw = 0.0, Ground = 0.0;
    float At = 0.f, Next = 0.f, FlyUntil = 0.f, NextRefill = 0.f;
};

struct FHabits
{
    float BodyUntil = 0.f;
    double BodyDrop = 0.0, PeekSide = 1.0, GlanceYaw = 0.0, HealYaw = 0.0;
    float NextStep = 0.f, NextMove = 0.f, MoveBox = 0.f, NextOut = 0.f, OutAt = 0.f, TopUntil = 0.f;
    int OutSide = 0, Crouches = 0;
    bool bBoxUpThere = false;
    FCell TopCell;
    int TopPiece = 0;
    float NextCrouch = 0.f, NextHop = 0.f, NextCover = 0.f, NextWallPeek = 0.f;
    float NextGlance = 0.f, GlanceUntil = 0.f, NextRunHop = 0.f, NextAxe = 0.f, AxeUntil = 0.f, NextRampRun = 0.f;
    V3 StepAt, StillAt;
    float StillSince = 0.f;
};

struct FBrain
{
    FHabits H;
    FLeap Leap;
    bool bScope = false;
    void* Pawn = nullptr;
    int Level = 1;
    int Style = 0;
    bool bUnpredictable = false;
    float NextStyle = 0.f;
    double Own[6] = {};
    FTraits T{};
    float MuteUntil = 0.f;
    bool bPrepared = false;

    bool bNPC = false;
    bool bMelee = false;

    void* Target = nullptr;
    bool bSees = false;
    V3 LastSeen;
    float LastSeenAt = -100.f, NextSearch = 0.f, NextEyes = 0.f, ReactAt = 0.f, TargetSince = 0.f;
    float LastTotal = -1.f, HurtAt = -100.f;
    void* Attacker = nullptr;
    int DamageTotal = 0;
    float NextNoise = 0.f;

    const UFortItemDefinition* Held = nullptr;
    double ErrYaw = 0.0, ErrPitch = 0.0;
    float NextErr = 0.f, NextSwap = 0.f, StopFireAt = 0.f, NextShot = 0.f, ReloadUntil = 0.f, ComboUntil = 0.f;
    bool bFiring = false, bCrouched = false;
    bool bWarn = false;
    float FiredAt = 0.f, WrongSince = -1.f, FacingSince = -1.f, NextLook = 0.f;

    FMove Move;
    double StrafeSide = 1.0, StrafeAngle = 90.0;
    float NextPrepare = 0.f, StrafeUntil = 0.f, FleeUntil = 0.f;
    bool bSprinting = false;

    TWeakObjectPtr<AFortPickupAthena> LootItem{ -1, 0 };
    TWeakObjectPtr<ABuildingContainer> LootChest{ -1, 0 };
    float LootSince = 0.f, OpenAt = 0.f, LandedAt = -1.f, NextFill = 0.f;
    bool bLateKit = false;
    std::map<void*, float> Skip;

    const UFortItemDefinition* Power = nullptr;
    float PowerUntil = 0.f, NextPower = 0.f, NextPumpRoll = 0.f;
    bool bPump = false;

    const UFortItemDefinition* HealItem = nullptr;
    float HealUntil = 0.f, NextHeal = 0.f;
    int HealStep = 0;
    float HealStepAt = 0.f, HealSeen = 0.f, HealBefore = 0.f, HealClick = 0.f, HealAnimAt = 0.f;
    const char* HealSent = "no";
    int HealCount = 0;
    bool bHealByGame = false, bHealShown = false;

    float Mat[3] = {};
    float NextBuild = 0.f, NextBox = 0.f, NextRamp = 0.f;
    int Boxes = 0;
    FBoxState Box;
    int RampLeft = 0, RampSide = 0;
    float RampUntil = 0.f;
    FCell RampCell;
    bool bRampPlaced = false, bRampWall = false;
    FTake Take;
    FCrank Crank;
    float NextTake = 0.f, NextCrank = 0.f, NextPush = 0.f;
    FEscape Esc;
    float NextEscape = 0.f, TrapSince = 0.f;
    V3 TrapAt;

    TWeakObjectPtr<ABuildingSMActor> Guard{ -1, 0 };
    FCell GuardCell;
    int GuardSide = 0;
    float GuardUntil = 0.f, GuardRetryUntil = 0.f, NoWallUntil = 0.f;

    TWeakObjectPtr<ABuildingSMActor> Farm{ -1, 0 };
    V3 FarmAt;
    float FarmUntil = 0.f, NextFarmLook = 0.f;
    float HitAt = 0.f, HitHealth = 0.f, Hidden = 0.f;
    void* HitThing = nullptr;

    TWeakObjectPtr<AActor> Break{ -1, 0 };
    float BreakDone = 0.f, NextSwing = 0.f;

    float NextPlan = 0.f;
    int Task = 0;
    void* Prey = nullptr;

    int Activity = -1;
    float ActivityUntil = 0.f;
    V3 Home;
    bool bEmoting = false;
    float EmoteUntil = 0.f;
};

static std::map<void*, FBrain> Brains;

static struct FBrainStats
{
    int Walls = 0, Ramps = 0, Boxes = 0, Edits = 0, Rebuilds = 0, Heals = 0, Picked = 0, Chests = 0, Broken = 0, GaveUp = 0, Faults = 0, Jumps = 0, TookOff = 0, Restarts = 0, Bursts = 0, Refused = 0, Filled = 0, WallsHeld = 0, WallsLost = 0, Climbs = 0, GotOut = 0, Harvested = 0, Takes = 0, Taken = 0, Cranks = 0, Storeys = 0, Panic = 0, Pushes = 0, BoxHeals = 0, Occupied = 0;
} Stats;

static void ApplyStyle(FBrain& B)
{
    const FTraits& S = Styles[B.Style];
    const FLevelProfile& L = Levels[B.Level];
    auto C = [](double V) { return V < 0.0 ? 0.0 : (V > 1.0 ? 1.0 : V); };
    B.T.Aggression = C(S.Aggression + B.Own[0]);
    B.T.Build      = C(S.Build + B.Own[1]);
    B.T.Caution    = C(S.Caution + B.Own[2]);
    B.T.Tactics    = C(S.Tactics + B.Own[3]);
    B.T.Mechanics  = C((S.Mechanics + B.Own[4]) * L.Mechanics);
    B.T.Mistakes   = C(S.Mistakes + B.Own[5] + L.ExtraMistakes);
}

static void RollCharacter(FBrain& B)
{
    const int L = rand() % 100;
    const int Beginners = (int)FConfiguration::BotBeginnerPercent, Good = (int)FConfiguration::BotGoodPercent;
    B.Level = L < Beginners ? 0 : (L < Beginners + Good ? 1 : 2);

    const int S = rand() % 100;
    B.Style = S < 20 ? Style_Aggressive : S < 40 ? Style_Builder : S < 55 ? Style_Defensive : S < 70 ? Style_Tactical : S < 90 ? Style_Competitive : Style_Unpredictable;
    if (B.Style == Style_Competitive && B.Level == 0)
        B.Level = 1;
    B.bUnpredictable = B.Style == Style_Unpredictable;
    for (double& O : B.Own)
        O = Rnd(-0.2, 0.2);
    ApplyStyle(B);
}

static int AmmoOf(const UFortItemDefinition* Gun, const wchar_t** OutAmmo)
{
    switch (InfoOf(Gun).Kind)
    {
    case EKind::AR:        *OutAmmo = L"AthenaAmmoDataBulletsMedium"; return 60 + rand() % 91;
    case EKind::SMG:
    case EKind::Pistol:    *OutAmmo = L"AthenaAmmoDataBulletsLight";  return 60 + rand() % 91;
    case EKind::Pump:      *OutAmmo = L"AthenaAmmoDataShells";        return 10 + rand() % 21;
    case EKind::Sniper:    *OutAmmo = L"AthenaAmmoDataBulletsHeavy";  return 8 + rand() % 13;
    case EKind::Explosive: *OutAmmo = L"AmmoDataRockets";             return 4 + rand() % 7;
    default: return 0;
    }
}

static float MatsOf(void* Controller, int Material)
{
    auto It = Brains.find(Controller);
    return It == Brains.end() ? 0.f : It->second.Mat[Material];
}

static float AllMats(const FBrain& B) { return B.Mat[0] + B.Mat[1] + B.Mat[2]; }

static void GiveMats(FBrain& B, int Material, float Count)
{
    if (Material >= 0 && Material < 3 && Count > 0.f)
        B.Mat[Material] = (std::min)(999.f, B.Mat[Material] + Count);
}

static int MaterialOf(const UFortItemDefinition* Def)
{
    static std::map<const void*, int> Known;
    auto It = Known.find((const void*)Def);
    if (It == Known.end())
    {
        const std::string N = Def ? BotObjectName((const UObject*)Def) : std::string();
        It = Known.emplace((const void*)Def, N == "WoodItemData" ? 0 : N == "StoneItemData" ? 1 : N == "MetalItemData" ? 2 : -1).first;
    }
    return It->second;
}

struct FNoise { V3 At; float Time; double Radius; void* Source; bool bShot; };
static std::vector<FNoise> Noises;

static void MakeNoise(const V3& At, double Radius, void* SourcePawn, bool bShot, float Now)
{
    if (Noises.size() < 200)
        Noises.push_back({ At, Now, Radius, SourcePawn, bShot });
}

static void ListenToPlayers(float Now)
{
    static std::map<void*, std::pair<void*, int>> Rounds;
    for (auto& A : Agents)
    {
        if (!A.bHuman || !A.Pawn->HasCurrentWeapon() || !A.Pawn->CurrentWeapon)
            continue;
        auto Ammo = WeaponAmmoCount((AActor*)A.Pawn->CurrentWeapon);
        if (!Ammo)
            continue;
        auto& Last = Rounds[(void*)A.Pawn];
        if (Last.first == (void*)A.Pawn->CurrentWeapon && *Ammo < Last.second)
            MakeNoise(A.Loc, 6000.0, (void*)A.Pawn, true, Now);
        Last = { (void*)A.Pawn->CurrentWeapon, *Ammo };
    }
    Noises.erase(std::remove_if(Noises.begin(), Noises.end(), [&](const FNoise& N) { return Now - N.Time > 1.f; }), Noises.end());
}

static AFortPlayerStateAthena* WhoShotTowards(const FVector& Where)
{
    const V3 At = ToV(Where);
    AFortPlayerStateAthena* Best = nullptr;
    double BestOff = 7.0;
    for (auto& N : Noises)
    {
        const FAgent* A = N.bShot ? AgentOf(N.Source) : nullptr;
        if (!A || !A->bHuman)
            continue;
        const FRotator Eyes = A->Ctrl->GetControlRotation();
        const double Flat = (std::max)(1.0, Dist2D(A->Loc, At));
        const double Yaw = fabs(WrapYaw((double)Eyes.Yaw - YawTo(A->Loc, At)));
        const double Pitch = fabs(WrapYaw((double)Eyes.Pitch - atan2(At.Z - A->Loc.Z, Flat) * 57.29577951308232));
        const double Off = (std::max)(Yaw, Pitch * 0.7);
        if (Off < BestOff)
        {
            BestOff = Off;
            Best = A->PS;
        }
    }
    return Best;
}

static UObject* MovementSetOf(const FAgent& A)
{
    static std::map<void*, std::pair<void*, TWeakObjectPtr<UObject>>> Known;
    auto& Entry = Known[(void*)A.Ctrl];
    if (Entry.first == (void*)A.Pawn)
        if (auto Set = Entry.second.Get())
            return Set;

    static UClass* SetClass = nullptr;
    if (!SetClass)
        SetClass = (UClass*)FindClass("FortMovementSet");
    if (!SetClass)
        return nullptr;

    UObject* Found = nullptr;
    const char* From = "";
    if (A.PS && A.PS->HasAbilitySystemComponent() && A.PS->AbilitySystemComponent)
    {
        auto System = (UObject*)A.PS->AbilitySystemComponent;
        static int32 ListOff = (int32)System->GetOffset("SpawnedAttributes");
        if (ListOff >= 0)
        {
            auto& List = GetFromOffset<TArray<UObject*>>(System, (uint32)ListOff);
            for (int i = 0; i < List.Num() && i < 64 && !Found; i++)
                if (List[i] && List[i]->IsA(SetClass))
                    Found = List[i], From = "ability system";
        }
    }
    for (UObject* Owner : { (UObject*)A.Pawn, (UObject*)A.PS })
    {
        if (Found || !Owner)
            continue;
        const int32 Off = (int32)Owner->GetOffset("MovementSet");
        if (Off > 0)
            if (auto Set = GetFromOffset<UObject*>(Owner, (uint32)Off))
                Found = Set, From = "property";
    }
    if (!Found)
        return nullptr;
    Entry = { (void*)A.Pawn, TWeakObjectPtr<UObject>(Found) };
    static bool bSaid = false;
    if (!bSaid)
    {
        bSaid = true;
        LogLine("[Brain] Running speed: movement set found (%s).", From);
    }
    return Found;
}

static void SetBotSpeed(const FAgent& A, float Speed)
{
    if (A.Pawn->HasCharacterMovement() && A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasMaxWalkSpeed())
    {
        float Walk = Speed;
        if (fabsf(A.Pawn->CharacterMovement->MaxWalkSpeed - Speed) > 2.f)
            A.Pawn->CharacterMovement->MaxWalkSpeed = Walk;
    }

    static int32 StyleOff = (int32)((UObject*)A.Pawn)->GetOffset("CurrentMovementStyle");
    if (StyleOff > 0)
    {
        const uint8 Style = Speed >= 500.f ? 3 : 0;
        auto& Current = GetFromOffset<uint8>(A.Pawn, (uint32)StyleOff);
        if (Current != Style)
            Current = Style;
    }

    auto Set = MovementSetOf(A);
    if (!Set || !FFortGameplayAttributeData::HasCurrentValue())
    {
        static bool bSaid = false;
        if (!bSaid && BotHasLanded((void*)A.Pawn))
        {
            bSaid = true;
            LogLine("[Brain] Running speed: movement set NOT FOUND -- this bot keeps the game's own speed.");
        }
        return;
    }
    static int32 Offs[2] = { (int32)Set->GetOffset("RunSpeed"), (int32)Set->GetOffset("SprintSpeed") };
    for (int32 Off : Offs)
    {
        if (Off <= 0)
            continue;
        auto& Value = GetFromOffset<FFortGameplayAttributeData>(Set, (uint32)Off);
        float Wanted = Speed;
        if (fabsf(Value.CurrentValue - Speed) > 2.f)
            Value.CurrentValue = Wanted;
    }
}

static void FaceYaw(const FAgent& A, double Yaw, double Pitch = 0.0)
{
    FRotator Body{};
    Body.Pitch = 0.0; Body.Yaw = Yaw; Body.Roll = 0.0;
    A.Pawn->K2_SetActorRotation(Body, false);
    FRotator Eyes{};
    Eyes.Pitch = Pitch; Eyes.Yaw = Yaw; Eyes.Roll = 0.0;
    ((::AAIController*)A.Ctrl)->SetControlRotation(Eyes);
}

static void Hop(const FAgent& A, FMove& M, float Now)
{
    if (Now < M.NextJump || !A.Pawn->HasCharacterMovement() || !A.Pawn->CharacterMovement)
        return;
    if (A.Pawn->CharacterMovement->HasMovementMode() && A.Pawn->CharacterMovement->MovementMode != 1)
        return;
    M.NextJump = Now + 1.5f;
    M.JumpedAt = Now;
    InvokeNoArgs((UObject*)A.Pawn, "StopJumping");
    InvokeNoArgs((UObject*)A.Pawn, "Jump");
    Stats.Jumps++;
}

static void WatchJump(const FAgent& A, FMove& M, float Now)
{
    if (M.JumpedAt < 0.f)
        return;
    if (Now - M.JumpedAt > 0.4f)
    {
        M.JumpedAt = -1.f;
        InvokeNoArgs((UObject*)A.Pawn, "StopJumping");
    }
    else if (A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasMovementMode() && A.Pawn->CharacterMovement->MovementMode == 3)
    {
        M.JumpedAt = -1.f;
        Stats.TookOff++;
        InvokeNoArgs((UObject*)A.Pawn, "StopJumping");
    }
}

static void Crouch(FBrain& B, const FAgent& A, bool bDown)
{
    if (B.bCrouched == bDown)
        return;
    B.bCrouched = bDown;
    CallWithBool((UObject*)A.Pawn, bDown ? "Crouch" : "UnCrouch", false);
}

static void LetGo(FBrain& B, const FAgent& A)
{
    if (!B.bFiring)
        return;
    B.bFiring = false;
    A.Pawn->PawnStopFire(0);
}

static AFortInventory* BagOf(const FAgent& A)
{
    void* Key = A.PS ? (void*)A.PS : (void*)A.Ctrl;
    if (!Key)
        return nullptr;
    auto It = BotInventories.find(Key);
    if (It != BotInventories.end() && It->second)
        return It->second;
    auto Bag = EnsureBotInventory((AActor*)A.Ctrl);
    if (Bag)
        BotInventories[Key] = Bag;
    return Bag;
}

static UFortWorldItem* FindInBag(AFortInventory* Bag, const UFortItemDefinition* Def)
{
    if (!Bag || !Def)
        return nullptr;
    for (int i = 0; i < Bag->Inventory.ItemInstances.Num(); i++)
    {
        auto Item = Bag->Inventory.ItemInstances[i];
        if (Item && Item->ItemEntry.ItemDefinition == Def)
            return Item;
    }
    return nullptr;
}

template <typename F>
static void ForEachItem(const FAgent& A, F&& Do)
{
    auto Bag = BagOf(A);
    if (!Bag)
        return;
    for (int i = 0; i < Bag->Inventory.ItemInstances.Num(); i++)
    {
        auto Item = Bag->Inventory.ItemInstances[i];
        if (Item && Item->ItemEntry.ItemDefinition)
            Do(Item, InfoOf(Item->ItemEntry.ItemDefinition));
    }
}

static int CountGuns(const FAgent& A)
{
    int N = 0;
    ForEachItem(A, [&](UFortWorldItem*, const FItemInfo& I) { if (IsGun(I.Kind) || I.Kind == EKind::Boss) N++; });
    return N;
}

static int CountHeals(const FAgent& A)
{
    int N = 0;
    ForEachItem(A, [&](UFortWorldItem*, const FItemInfo& I) { if (I.Kind == EKind::Heal) N++; });
    return N;
}

static bool Equip(FBrain& B, const FAgent& A, const UFortItemDefinition* Def)
{
    if (!Def)
        return false;
    if (B.Held == Def && BotIsHoldingAWeapon(A.Pawn))
        return true;
    auto Item = FindInBag(BagOf(A), Def);
    if (!Item)
        return false;
    LetGo(B, A);
    FGuid Guid = Item->ItemEntry.ItemGuid;
    A.Pawn->EquipWeaponDefinition(Def, Guid);
    B.Held = Def;
    B.ReloadUntil = 0.f;

    const FItemInfo& I = InfoOf(Def);
    if (IsGun(I.Kind) || I.Kind == EKind::Boss)
    {
        int Clip = 0;
        if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
            if (auto GunStats = AFortInventory::GetStats(Gun))
                Clip = GunStats->ClipSize;
        BotWeapons[(void*)A.PS] = Def;
        BotWeaponClipSize[(void*)A.PS] = Clip > 0 ? Clip : 30;
        BotFire[A.Pawn] = FBotFireState{};
    }
    return true;
}

static const UFortItemDefinition* PickaxeOf(const FAgent& A)
{
    const UFortItemDefinition* Out = nullptr;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& I) { if (I.Kind == EKind::Pickaxe) Out = Item->ItemEntry.ItemDefinition; });
    return Out;
}

static const UFortItemDefinition* BestGun(const FAgent& A, double Distance, const UFortItemDefinition* Not = nullptr)
{
    const UFortItemDefinition* Best = nullptr;
    double BestScore = -1e9;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& I)
    {
        const UFortItemDefinition* Def = Item->ItemEntry.ItemDefinition;
        if (Def == Not || !(IsGun(I.Kind) || (I.Kind == EKind::Boss && A.bNPC)))
            return;
        double Score = -fabs(Distance - I.Pref) / (I.Pref + 400.0) + I.Rarity * 0.08;
        if (Distance > I.Max)
            Score -= 5.0;
        if (I.Kind == EKind::Pump && Distance < 700.0)
            Score += 0.8;
        if ((I.Kind == EKind::Explosive || I.Kind == EKind::Sniper) && Distance < 900.0)
            Score -= 2.0;
        if (Score > BestScore)
        {
            BestScore = Score;
            Best = Def;
        }
    });
    return Best;
}

static void TakeOne(AFortInventory* Bag, UFortWorldItem* Item)
{
    if (!Bag || !Item)
        return;
    if (Item->ItemEntry.Count > 1)
    {
        int32 Left = Item->ItemEntry.Count - 1;
        Item->ItemEntry.Count = Left;
        Bag->Update(&Item->ItemEntry);
        return;
    }
    FGuid Guid = Item->ItemEntry.ItemGuid;
    Bag->Remove(Guid);
}

#include "Moves.inl"

struct FLootEntry { TWeakObjectPtr<AFortPickupAthena> Pickup; V3 Loc; const UFortItemDefinition* Def; };
struct FChestEntry { TWeakObjectPtr<ABuildingContainer> Chest; V3 Loc; bool bAmmo; };
static std::vector<FLootEntry> LootOnMap;
static std::vector<FChestEntry> ChestsOnMap;
static std::map<void*, std::pair<void*, float>> Claims;
static float NextLootScan = 0.f, NextChestScan = 0.f;

static void ScanLoot(UWorld* World, float Now)
{
    if (Now >= NextChestScan)
    {
        NextChestScan = Now + 25.f;
        ChestsOnMap.clear();
        TArray<AActor*> Found;
        UGameplayStatics::GetAllActorsOfClass(World, ABuildingContainer::StaticClass(), &Found);
        static std::map<const void*, int> KindOfClass;
        for (int i = 0; i < Found.Num(); i++)
        {
            auto Box = (ABuildingContainer*)Found[i];
            if (!Box || Box->bAlreadySearched)
                continue;
            auto Known = KindOfClass.find(Box->Class);
            if (Known == KindOfClass.end())
            {
                const std::string N = BotClassName(Box);
                int Kind = 0;
                if (N.find("Vault") == std::string::npos && N.find("Boss") == std::string::npos)
                    Kind = N.find("Chest") != std::string::npos ? 1 : (N.find("Ammo") != std::string::npos ? 2 : 0);
                Known = KindOfClass.emplace(Box->Class, Kind).first;
            }
            if (Known->second)
                ChestsOnMap.push_back({ TWeakObjectPtr<ABuildingContainer>(Box), ToV(Box->K2_GetActorLocation()), Known->second == 2 });
        }
        static int Said = 0;
        if (++Said <= 3)
            LogLine("[Loot] %d container(s) on the map, %zu unopened chest(s) and ammo box(es) bots can use.", Found.Num(), ChestsOnMap.size());
        Found.Free();
    }

    if (Now >= NextLootScan)
    {
        NextLootScan = Now + 3.f;
        LootOnMap.clear();
        TArray<AActor*> Found;
        UGameplayStatics::GetAllActorsOfClass(World, AFortPickupAthena::StaticClass(), &Found);
        for (int i = 0; i < Found.Num(); i++)
        {
            auto P = (AFortPickupAthena*)Found[i];
            if (!P || P->bPickedUp)
                continue;
            const UFortItemDefinition* Def = P->PrimaryPickupItemEntry.ItemDefinition;
            const FItemInfo& I = InfoOf(Def);
            if (MaterialOf(Def) < 0 && (!(IsGun(I.Kind) || I.Kind == EKind::Heal) || I.Rarity >= 5))
                continue;
            LootOnMap.push_back({ TWeakObjectPtr<AFortPickupAthena>(P), ToV(P->K2_GetActorLocation()), Def });
        }
        Found.Free();
    }
}

static bool Claimed(void* Thing, void* ByWhom, float Now)
{
    auto It = Claims.find(Thing);
    return It != Claims.end() && It->second.first != ByWhom && Now < It->second.second;
}

static bool Skipped(const FBrain& B, void* Thing, float Now)
{
    auto It = B.Skip.find(Thing);
    return It != B.Skip.end() && Now < It->second;
}

static double WantItem(const FAgent& A, const UFortItemDefinition* Def)
{
    const int Material = MaterialOf(Def);
    if (Material < 0 && FConfiguration::Arsenal() && IsGun(InfoOf(Def).Kind))
        return 0.0;
    if (FConfiguration::OneShot() && (Material < 0 ? !LateGame::KillsInOne(Def) : Brains[(void*)A.Ctrl].Mat[Material] >= (float)FConfiguration::OneShotMaterials[Material]))
        return 0.0;
    if (FConfiguration::NoBuild() && Material >= 0)
        return 0.0;
    if (Material >= 0)
    {
        auto It = Brains.find((void*)A.Ctrl);
        return It == Brains.end() || It->second.Mat[Material] > 400.f ? 0.0 : (AllMats(It->second) < 100.f ? 1.5 : 0.5);
    }
    const FItemInfo& I = InfoOf(Def);
    int Guns = 0, Heals = 0, SameWorst = 99;
    bool bSameKind = false, bHasIt = false, bHasClose = false, bHasMid = false;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& Mine)
    {
        if (Item->ItemEntry.ItemDefinition == Def)
            bHasIt = true;
        if (IsGun(Mine.Kind))
        {
            Guns++;
            bHasClose |= Mine.Kind == EKind::Pump || Mine.Kind == EKind::SMG;
            bHasMid |= Mine.Kind == EKind::AR;
            if (Mine.Kind == I.Kind)
            {
                bSameKind = true;
                if (Mine.Rarity < SameWorst)
                    SameWorst = Mine.Rarity;
            }
        }
        else if (Mine.Kind == EKind::Heal)
            Heals++;
    });

    if (I.Kind == EKind::Heal)
        return (bHasIt || Heals < 3) ? (Heals == 0 ? 1.4 : 0.7) : 0.0;
    if (!IsGun(I.Kind) || bHasIt)
        return 0.0;
    if (Guns == 0)
        return 3.0 + I.Rarity * 0.1;
    if (bSameKind)
        return I.Rarity > SameWorst ? 0.8 + (I.Rarity - SameWorst) * 0.2 : 0.0;
    if (Guns >= 3)
        return 0.0;
    double Want = 0.8 + I.Rarity * 0.1;
    if ((I.Kind == EKind::Pump || I.Kind == EKind::SMG) && !bHasClose)
        Want += 0.7;
    if (I.Kind == EKind::AR && !bHasMid)
        Want += 0.6;
    return Want;
}

static bool PickUp(FBrain& B, const FAgent& A, AFortPickupAthena* P)
{
    if (!P || P->bPickedUp)
        return false;
    auto Bag = BagOf(A);
    const UFortItemDefinition* Def = P->PrimaryPickupItemEntry.ItemDefinition;
    if (!Bag || !Def)
        return false;
    const FItemInfo I = InfoOf(Def);
    int32 Count = P->PrimaryPickupItemEntry.Count;
    if (Count < 1)
        Count = 1;
    const int Rounds = P->PrimaryPickupItemEntry.LoadedAmmo;

    if (IsGun(I.Kind))
    {
        UFortWorldItem* Worse = nullptr;
        ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& Mine)
        {
            if (Mine.Kind == I.Kind && Mine.Rarity < I.Rarity)
                Worse = Item;
        });
        if (Worse)
        {
            const UFortItemDefinition* Old = Worse->ItemEntry.ItemDefinition;
            const int OldRounds = Worse->ItemEntry.LoadedAmmo;
            if (B.Held == Old)
            {
                LetGo(B, A);
                B.Held = nullptr;
            }
            FGuid Guid = Worse->ItemEntry.ItemGuid;
            Bag->Remove(Guid);
            AFortInventory::SpawnPickup(ToF(A.Loc), Old, 1, OldRounds, EFortPickupSourceTypeFlag::GetPlayer(), EFortPickupSpawnSource::GetUnset(), A.Pawn);
        }
    }

    auto Same = I.Kind == EKind::Heal ? FindInBag(Bag, Def) : nullptr;
    if (MaterialOf(Def) >= 0)
        GiveMats(B, MaterialOf(Def), (float)Count);
    else if (Same)
    {
        int32 Total = Same->ItemEntry.Count + Count;
        Same->ItemEntry.Count = Total;
        Bag->Update(&Same->ItemEntry);
    }
    else
        Bag->GiveItem(Def, Count, Rounds);

    P->bPickedUp = true;
    P->OnRep_bPickedUp();
    P->K2_DestroyActor();
    Stats.Picked++;
    if (Stats.Picked <= 12)
        LogLine("[Loot] '%s' picked up %s x%d.", SafeNameOf(A.PS).c_str(), BotObjectName((const UObject*)Def).c_str(), (int)Count);
    return true;
}

enum EPiece { Piece_Wall, Piece_Ramp, Piece_Floor, Piece_Cone, Piece_Roof, Piece_Arch, Piece_Brace, Piece_RoofWall, Piece_Count };
static const wchar_t* PieceNames[Piece_Count] = { L"Solid", L"StairW", L"Floor", L"RoofC", L"Floor", L"ArchwayLarge", L"Brace", L"RoofWall" };

static UClass* PieceClass(int Material, EPiece Piece)
{
    static UClass* Cache[3][Piece_Count] = {};
    static bool bLooked[3][Piece_Count] = {};
    if (!bLooked[Material][Piece])
    {
        bLooked[Material][Piece] = true;
        static const wchar_t* Folder[3] = { L"Wood", L"Stone", L"Metal" };
        static const wchar_t* Letter[3] = { L"W", L"S", L"M" };
        const std::wstring Name = std::wstring(L"PBWA_") + Letter[Material] + L"1_" + PieceNames[Piece];
        const std::wstring Path = std::wstring(L"/Game/Building/ActorBlueprints/Player/") + Folder[Material] + L"/L1/" + Name + L"." + Name + L"_C";
        Cache[Material][Piece] = const_cast<UClass*>(FindObject<UClass>(Path.c_str()));
        if (!Cache[Material][Piece])
            LogLine("[Build] MISSING %s", std::string(Path.begin(), Path.end()).c_str());
    }
    return Cache[Material][Piece];
}

static const int SideX[4] = { 1, 0, -1, 0 };
static const int SideY[4] = { 0, 1, 0, -1 };

static FCell CellAt(const V3& Loc)
{
    FCell C;
    C.X = (int)floor(Loc.X / 512.0 + 0.5);
    C.Y = (int)floor(Loc.Y / 512.0 + 0.5);
    C.Z = (int)floor((Loc.Z - 90.0 + 96.0) / 384.0);
    return C;
}

static V3 CellCentre(const FCell& C)
{
    V3 O;
    O.X = C.X * 512.0; O.Y = C.Y * 512.0; O.Z = C.Z * 384.0 + 90.0;
    return O;
}

static int SideTowards(const V3& From, const V3& To)
{
    const double X = To.X - From.X, Y = To.Y - From.Y;
    if (fabs(X) >= fabs(Y))
        return X >= 0.0 ? 0 : 2;
    return Y >= 0.0 ? 1 : 3;
}

struct FBuiltPiece { TWeakObjectPtr<ABuildingSMActor> Actor; int Material; void* Owner = nullptr; };
static std::map<std::tuple<int, int, int, int>, FBuiltPiece> BuiltByBots;
static std::vector<TWeakObjectPtr<ABuildingSMActor>> BuildOrder;

static bool PieceStands(const TWeakObjectPtr<ABuildingSMActor>& P)
{
    auto Actor = P.Get();
    return Actor && !(Actor->HasbDestroyed() && Actor->bDestroyed) && !(Actor->HasbActorIsBeingDestroyed() && Actor->bActorIsBeingDestroyed);
}

static std::tuple<int, int, int, int> SlotOf(const FCell& C, EPiece Piece, int Side)
{
    int X = C.X, Y = C.Y, Z = C.Z, Slot = 0;
    if (Piece == Piece_Wall || Piece >= Piece_Arch)
    {
        if (Side == 2) { X--; Side = 0; }
        if (Side == 3) { Y--; Side = 1; }
        Slot = Side;
    }
    else if (Piece == Piece_Floor) Slot = 2;
    else if (Piece == Piece_Roof) { Slot = 2; Z++; }
    else Slot = 3;
    return std::make_tuple(X, Y, Z, Slot);
}

static void PieceTransform(const FCell& C, EPiece Piece, int Side, V3& Loc, double& Yaw)
{
    Loc.X = C.X * 512.0; Loc.Y = C.Y * 512.0; Loc.Z = C.Z * 384.0;
    Yaw = 0.0;
    if (Piece == Piece_Floor || Piece == Piece_Roof || Piece == Piece_Cone)
    {
        Loc.Y -= 256.0;
        if (Piece == Piece_Roof)
            Loc.Z += 384.0;
        return;
    }
    Loc.X += SideX[Side] * 256.0;
    Loc.Y += SideY[Side] * 256.0;
    Yaw = WrapYaw(Side * 90.0 + 90.0);
}

static ABuildingSMActor* SpawnPiece(const FAgent& A, UClass* Class, const V3& At, double Yaw, bool bMirrored)
{
    FVector Loc = ToF(At);
    FRotator Rot{};
    Rot.Pitch = 0.0; Rot.Yaw = Yaw; Rot.Roll = 0.0;
    auto Piece = UWorld::SpawnActorUnfinished<ABuildingSMActor>(Class, Loc, Rot, (AActor*)A.Ctrl);
    if (!Piece)
        return nullptr;
    Piece->InitializeKismetSpawnedBuildingActor(Piece, A.Ctrl, true, nullptr, false);
    UWorld::FinishSpawnActor(Piece, Loc, Rot);
    Piece->CurrentBuildingLevel = 0;
    Piece->OnRep_CurrentBuildingLevel();
    Piece->SetMirrored(bMirrored);
    Piece->bPlayerPlaced = true;
    if (A.PS && A.PS->HasTeamIndex())
        Piece->Team = A.PS->TeamIndex;
    if (Piece->HasTeamIndex())
        Piece->TeamIndex = Piece->Team;
    Piece->ForceNetUpdate();
    return Piece;
}

static bool GameAllowsPiece(UClass* Class, const V3& At, double Yaw)
{
    const uint64_t Address = CantBuild_;
    if (!Address)
        return true;
    struct FFloat3 { float X, Y, Z; };
    FFloat3 Loc{ (float)At.X, (float)At.Y, (float)At.Z }, Rot{ 0.f, (float)Yaw, 0.f };
    TArray<ABuildingSMActor*> InTheWay{};
    char Unused = 0;
    auto CantBuild = (__int64 (*)(UWorld*, const UClass*, FFloat3, FFloat3, bool, TArray<ABuildingSMActor*>*, char*))Address;
    bool bRefused = CantBuild(UWorld::GetWorld(), Class, Loc, Rot, false, &InTheWay, &Unused) != 0;
    for (int i = 0; i < InTheWay.Num() && !bRefused; i++)
        if (InTheWay[i] && InTheWay[i]->bPlayerPlaced && !(InTheWay[i]->HasbDestroyed() && InTheWay[i]->bDestroyed))
        {
            bRefused = true;
            Stats.Occupied++;
        }
    if (!bRefused)
        for (int i = 0; i < InTheWay.Num(); i++)
            if (InTheWay[i])
                InTheWay[i]->K2_DestroyActor();
    InTheWay.Free();
    return !bRefused;
}

static void ForgetOldBuilds()
{
    size_t Max = (size_t)FConfiguration::MaxBotBuilds;
    if (BuildOrder.size() <= Max)
        return;
    auto Oldest = BuildOrder.front();
    BuildOrder.erase(BuildOrder.begin());
    if (PieceStands(Oldest))
        Oldest.Get()->SilentDie(true);
}

static bool WallStandsAt(const FAgent& A, const V3& At, int Side)
{
    for (double Along : { -235.0, 235.0 })
        for (double Up : { 25.0, 360.0 })
        {
            V3 From = At;
            From.X += SideY[Side] * Along - SideX[Side] * 45.0;
            From.Y += SideX[Side] * Along - SideY[Side] * 45.0;
            From.Z += Up;
            V3 To = From;
            To.X += SideX[Side] * 90.0;
            To.Y += SideY[Side] * 90.0;
            const FLook L = LookAlong((AActor*)A.Pawn, From, To);
            if (!L.Actor || !L.Actor->IsA(ABuildingSMActor::StaticClass()))
                continue;
            auto Wall = (ABuildingSMActor*)L.Actor;
            if (!Wall->bPlayerPlaced || (Wall->HasbDestroyed() && Wall->bDestroyed))
                continue;
            const V3 Its = ToV(Wall->K2_GetActorLocation());
            if (Dist2D(Its, At) < 60.0 && fabs(Its.Z - At.Z) < 60.0)
            {
                Stats.Occupied++;
                return true;
            }
        }
    return false;
}

static bool PlayerPieceAt(EPiece Piece, const V3& At)
{
    const bool bWall = Piece == Piece_Wall || Piece >= Piece_Arch;
    const bool bFlat = Piece == Piece_Floor || Piece == Piece_Roof;
    for (size_t i = 0; i < PlayerBuilds.size();)
    {
        if (!PieceStands(PlayerBuilds[i]))
        {
            PlayerBuilds[i] = PlayerBuilds.back();
            PlayerBuilds.pop_back();
            continue;
        }
        auto Its = PlayerBuilds[i++].Get();
        const V3 Where = ToV(Its->K2_GetActorLocation());
        if (Dist2D(Where, At) > 60.0 || fabs(Where.Z - At.Z) > 60.0)
            continue;
        const std::string Name = BotClassName(Its);
        const bool bItsFlat = Name.find("Floor") != std::string::npos || Name.find("Balcony") != std::string::npos;
        const bool bItsFill = Name.find("Stair") != std::string::npos || (Name.find("Roof") != std::string::npos && Name.find("RoofWall") == std::string::npos);
        if (bWall ? !bItsFlat && !bItsFill : bFlat ? bItsFlat : bItsFill)
            return true;
    }
    return false;
}

static ABuildingSMActor* Build(FBrain& B, const FAgent& A, const FCell& C, EPiece Piece, int Side, float Now)
{
    if (!FConfiguration::bBotsBuild || B.bNPC)
        return nullptr;
    const auto Slot = SlotOf(C, Piece, Side);
    auto Known = BuiltByBots.find(Slot);
    if (Known != BuiltByBots.end() && PieceStands(Known->second.Actor))
        return Known->second.Actor.Get();
    int Material = -1;
    double Best = 0.0;
    for (int m = 0; m < 3; m++)
    {
        const double Score = B.Mat[m] < 10.f ? 0.0 : B.Mat[m] * Rnd(0.5, 1.0);
        if (Score > Best)
        {
            Best = Score;
            Material = m;
        }
    }
    if (Material < 0)
        return nullptr;
    UClass* Class = PieceClass(Material, Piece);
    if (!Class)
        return nullptr;
    V3 At;
    double Yaw = 0.0;
    PieceTransform(C, Piece, Side, At, Yaw);
    if (((Piece == Piece_Wall || Piece >= Piece_Arch) && WallStandsAt(A, At, Side)) || !GameAllowsPiece(Class, At, Yaw))
    {
        Stats.Refused++;
        return nullptr;
    }
    if (PlayerPieceAt(Piece, At))
    {
        Stats.Refused++;
        static int Kept = 0;
        if (++Kept <= 40)
            LogLine("[Wall] '%s' wanted to build over a standing piece of a player at X=%.0f Y=%.0f Z=%.0f: refused.", SafeNameOf(A.PS).c_str(), At.X, At.Y, At.Z);
        return nullptr;
    }
    auto Actor = SpawnPiece(A, Class, At, Yaw, false);
    if (!Actor)
        return nullptr;

    B.Mat[Material] -= 10.f;
    const double Pace = (Piece == Piece_Wall ? FConfiguration::BotWallSeconds : FConfiguration::BotFloorSeconds) * Levels[B.Level].BuildPace * Rnd(0.85, 1.15);
    B.NextBuild = (std::max)(B.NextBuild, Now - 0.034f) + (float)Pace;
    BuiltByBots[Slot] = { TWeakObjectPtr<ABuildingSMActor>(Actor), Material, (void*)A.Ctrl };
    BuildOrder.push_back(TWeakObjectPtr<ABuildingSMActor>(Actor));
    ForgetOldBuilds();
    MakeNoise(A.Loc, 2500.0, (void*)A.Pawn, false, Now);
    if (Piece == Piece_Wall) Stats.Walls++;
    if (Piece == Piece_Ramp) Stats.Ramps++;

    static int Said = 0;
    if (++Said <= 12)
        LogLine("[Build] '%s' placed %s at X=%.0f Y=%.0f Z=%.0f yaw=%.0f (compare with [BUILD-LOG] of your own pieces).", SafeNameOf(A.PS).c_str(),
                BotObjectName(Class).c_str(), At.X, At.Y, At.Z, Yaw);
    return Actor;
}

static ABuildingSMActor* Reshape(FBrain& B, const FAgent& A, const FCell& C, int Side, EPiece Shape)
{
    const auto Slot = SlotOf(C, Piece_Wall, Side);
    auto Known = BuiltByBots.find(Slot);
    if (Known == BuiltByBots.end() || !PieceStands(Known->second.Actor) || Known->second.Owner != (void*)A.Ctrl)
        return nullptr;
    UClass* Class = PieceClass(Known->second.Material, Shape);
    if (!Class)
        return nullptr;
    V3 At;
    double Yaw = 0.0;
    PieceTransform(C, Piece_Wall, Side, At, Yaw);
    auto Old = Known->second.Actor.Get();
    auto New = SpawnPiece(A, Class, At, Yaw, Chance(0.5));
    if (!New)
        return nullptr;
    Old->SilentDie(true);
    Known->second.Actor = TWeakObjectPtr<ABuildingSMActor>(New);
    BuildOrder.push_back(TWeakObjectPtr<ABuildingSMActor>(New));
    if (Shape != Piece_Wall)
        Stats.Edits++;
    return New;
}

static void WallTowards(FBrain& B, const FAgent& A, const V3& Threat, float Now)
{
    if (Now < B.NextBuild || Now < B.NoWallUntil)
        return;
    const FCell Cell = CellAt(A.Loc);
    const int Side = SideTowards(A.Loc, Threat);
    if (auto Wall = Build(B, A, Cell, Piece_Wall, Side, Now))
    {
        B.Guard = TWeakObjectPtr<ABuildingSMActor>(Wall);
        B.GuardCell = Cell;
        B.GuardSide = Side;
        B.GuardUntil = Now + 10.f;
        B.GuardRetryUntil = 0.f;
    }
}

static void TickGuard(FBrain& B, const FAgent& A, float Now)
{
    if (Now >= B.GuardUntil || B.Box.bActive)
        return;
    const FCell Cell = CellAt(A.Loc);
    if (Cell.X != B.GuardCell.X || Cell.Y != B.GuardCell.Y || Cell.Z != B.GuardCell.Z)
    {
        B.GuardUntil = 0.f;
        return;
    }
    if (B.GuardRetryUntil <= 0.f)
    {
        if (PieceStands(B.Guard))
            return;
        if (AllMats(B) < 10.f || FConfiguration::OneShot() || !Chance(FConfiguration::BotHoldWallChance))
        {
            B.GuardUntil = 0.f;
            B.NoWallUntil = Now + (float)(B.Level == 2 ? Rnd(0.6, 1.1) : Rnd(0.9, 1.8));
            B.NextBox = (std::max)(B.NextBox, B.NoWallUntil);
            Stats.WallsLost++;
            return;
        }
        B.GuardRetryUntil = Now + 0.5f;
    }
    if (auto Wall = Build(B, A, B.GuardCell, Piece_Wall, B.GuardSide, Now))
    {
        B.Guard = TWeakObjectPtr<ABuildingSMActor>(Wall);
        B.GuardRetryUntil = 0.f;
        Stats.WallsHeld++;
    }
    else if (Now > B.GuardRetryUntil)
        B.GuardUntil = 0.f;
}

static FCell ConeCell(const FCell& Box)
{
    FCell C = Box;
    C.Z++;
    return C;
}

static bool SomebodyIn(const FCell& C)
{
    for (auto& O : Agents)
    {
        const FCell At = CellAt(O.Loc);
        if (O.Health > 0.f && At.X == C.X && At.Y == C.Y && At.Z == C.Z)
            return true;
    }
    return false;
}

static void ClearCone(const FCell& C)
{
    auto Known = BuiltByBots.find(SlotOf(C, Piece_Cone, 0));
    if (Known == BuiltByBots.end() || !PieceStands(Known->second.Actor))
        return;
    auto Actor = Known->second.Actor.Get();
    if (BotObjectName((const UObject*)Actor->Class).find("RoofC") != std::string::npos)
        Actor->SilentDie(true);
}

static bool StartBox(FBrain& B, const FAgent& A, float Now)
{
    if (!FConfiguration::bBotsBuild || B.bNPC || B.Box.bActive || Now < B.NextBox || AllMats(B) < 40.f || FConfiguration::OneShot())
        return false;
    if (B.Boxes >= (B.Level == 2 ? 20 : 8) + (int)(B.T.Build * 20.0))
        return false;
    B.Boxes++;
    B.H.OutAt = 0.f;
    B.Box = FBoxState{};
    B.Box.bActive = true;
    B.Box.Cell = CellAt(A.Loc);
    ClearCone(B.Box.Cell);
    B.Box.Since = B.Box.QuietSince = Now;
    B.Box.NextEdit = Now + (float)Rnd(1.0, 2.0);
    B.RampLeft = 0;
    B.Crank.bActive = false;
    B.Box.bSkip[6] = Chance(B.Level == 0 ? 0.5 : B.T.Mistakes * 0.2);
    B.Box.bSkip[4] = Chance(B.Level == 0 ? 0.3 : B.T.Mistakes * 0.1);
    Stats.Boxes++;
    return true;
}

static void EndBox(FBrain& B, float Now)
{
    B.Box.bActive = false;
    B.NextBox = Now + (float)Rnd(3.5, 7.0);
}

static int ProbeAhead(const FAgent& A, double Yaw, FLook* What = nullptr)
{
    const double Feet = A.Loc.Z - 90.0;
    auto Cast = [&](double Height, double Shift)
    {
        V3 From = Ahead(A.Loc, Yaw + 90.0, Shift);
        From.Z = Feet + Height;
        const FLook L = LookAlong((AActor*)A.Pawn, From, Ahead(From, Yaw, 220.0));
        if (IsSolid(L) && What)
            *What = L;
        return IsSolid(L);
    };
    const bool bLow = Cast(55.0, 0.0);
    const bool bMid = Cast(120.0, -32.0) || Cast(120.0, 32.0);
    if (!bLow && !bMid)
        return 0;
    if (!Cast(175.0, 0.0) && !Cast(175.0, 32.0))
        return 1;
    return 2;
}

static int ProbeStep(const FAgent& A, const FMove& M, double Yaw, float Now, FLook* What = nullptr)
{
    const int Front = ProbeAhead(A, Yaw, What);
    if (Front != 0 || !FConfiguration::bFallDamage || Now < M.IgnoreCliffsUntil)
        return Front;
    double Ground = 0.0;
    return GroundBelow((AActor*)A.Pawn, Ahead(A.Loc, Yaw, 200.0), 1090.0, Ground) ? 0 : 2;
}

static void StartBreak(FBrain& B, const FAgent& A, AActor* Thing, float Now)
{
    if ((B.bNPC && !B.bMelee) || !Thing || B.Break.Get() || !Thing->IsA(ABuildingSMActor::StaticClass()))
        return;
    auto Piece = (ABuildingSMActor*)Thing;
    const float Health = Piece->GetHealth();
    if (!(Health > 0.f) || Health > 3000.f)
        return;
    if (Thing->IsA(ABuildingContainer::StaticClass()))
        return;
    float Need = Health / 110.f;
    if (B.bMelee) Need *= 0.4f;
    if (Need < 0.8f) Need = 0.8f;
    if (Need > 5.f) Need = 5.f;
    B.Break = TWeakObjectPtr<AActor>(Thing);
    B.BreakDone = Now + Need;
    B.NextSwing = Now;
}

static bool StartEscape(FBrain& B, const FAgent& A, float Now);

static bool Steer(FBrain& B, const FAgent& A, float Now, bool bFaceTravel)
{
    FMove& M = B.Move;
    WatchJump(A, M, Now);
    double Want;
    if (M.bYaw)
        Want = M.Yaw;
    else
    {
        if (!M.bGoal || Dist2D(A.Loc, M.Goal) <= M.Stop)
        {
            M.StuckFrom = A.Loc;
            M.StuckAt = Now;
            return M.bGoal;
        }
        Want = YawTo(A.Loc, M.Goal);
    }
    if (Now < M.SideStepUntil)
        Want += 90.0 * M.Side;

    if (Now >= M.NextProbe)
    {
        M.NextProbe = Now + 0.15f;
        FLook What;
        const int Front = ProbeStep(A, M, Want, Now, &What);
        if (Front == 0)
        {
            if (Now >= M.SideUntil)
                M.Avoid = 0.0;
            else if (M.Avoid != 0.0 && ProbeStep(A, M, Want + M.Avoid * 0.5, Now) == 0)
                M.Avoid = 0.0;
        }
        else if (Front == 1)
        {
            M.Avoid = 0.0;
            double Pace = 0.0;
            if (A.Pawn->HasCharacterMovement() && A.Pawn->CharacterMovement)
            {
                const V3 V = ToV(A.Pawn->CharacterMovement->Velocity);
                Pace = sqrt(V.X * V.X + V.Y * V.Y);
            }
            if (What.Distance < 120.0 && Pace < 200.0)
                Hop(A, M, Now);
        }
        else
        {
            M.Blocker = TWeakObjectPtr<AActor>(What.Actor);
            bool bFound = false;
            for (int Try = 0; Try < 2 && !bFound; Try++)
            {
                const int Side = Try == 0 ? M.Side : -M.Side;
                if (Try == 1 && Now < M.SideUntil && M.Avoid != 0.0)
                    break;
                for (double Angle : { 40.0, 75.0, 105.0 })
                {
                    if (ProbeStep(A, M, Want + Angle * Side, Now) != 0)
                        continue;
                    if (Side != M.Side || Now >= M.SideUntil)
                        M.SideUntil = Now + 5.f;
                    M.Side = Side;
                    M.Avoid = Angle * Side;
                    bFound = true;
                    break;
                }
            }
            if (!bFound)
                M.Avoid = 105.0 * M.Side;
        }
    }

    const double Yaw = WrapYaw(Want + M.Avoid);
    FVector Dir = ToF(Ahead(V3{}, Yaw, 1.0));
    A.Pawn->AddMovementInput(Dir, 1.f, true);
    if (bFaceTravel)
        FaceYaw(A, Now < B.H.GlanceUntil ? WrapYaw(Yaw + B.H.GlanceYaw) : Yaw);

    if (M.StuckAt <= 0.f)
    {
        M.StuckAt = Now;
        M.StuckFrom = A.Loc;
    }
    if (Now - M.StuckAt >= 1.f)
    {
        if (Dist3D(A.Loc, M.StuckFrom) < 60.0)
        {
            M.StuckStage++;
            if (M.StuckStage == 1)
            {
                M.Side = -M.Side;
                M.SideUntil = Now + 5.f;
                M.Avoid = 75.0 * M.Side;
                M.NextJump = 0.f;
                if (ProbeAhead(A, Want) == 1)
                    Hop(A, M, Now);
            }
            else if (M.StuckStage == 2 && !B.bNPC)
            {
                auto Blocker = M.Blocker.Get();
                if (Blocker && Blocker->IsA(ABuildingSMActor::StaticClass()) && (AllMats(B) < 20.f || Chance(0.6)))
                    StartBreak(B, A, Blocker, Now);
                if (!B.Break.Get())
                    StartEscape(B, A, Now);
            }
            else
            {
                M.SideStepUntil = Now + 3.f;
                M.Side = -M.Side;
                M.StuckStage = 0;
                M.IgnoreCliffsUntil = Now + 4.f;
                M.bGaveUp = true;
                Stats.GaveUp++;
            }
        }
        else
            M.StuckStage = 0;
        M.StuckAt = Now;
        M.StuckFrom = A.Loc;
    }
    return false;
}

static void GoTo(FBrain& B, const V3& Goal, double Stop)
{
    B.Move.bGoal = true;
    B.Move.bYaw = false;
    B.Move.Goal = Goal;
    B.Move.Stop = Stop;
}

static bool GivesMaterials(ABuildingSMActor* Piece)
{
    if (Piece->bPlayerPlaced || (Piece->HasbAllowResourceDrop() && !Piece->bAllowResourceDrop) || (int)(EFortResourceType)Piece->ResourceType > 2)
        return false;
    return Piece->ResourceYield() > 0.f;
}

static bool HurtPiece(ABuildingSMActor* Piece, float Damage)
{
    const float Before = Piece->GetHealth();
    auto Fn = Piece->GetFunction("SetHealth");
    if (!Fn || Before - Damage <= 0.f)
        return false;
    if (auto Wake = Piece->GetFunction("FlushNetDormancy"))
        Piece->Call<void>(Wake);
    Piece->Call<void>(Fn, Before - Damage);
    Piece->ForceNetUpdate();
    return Piece->GetHealth() < Before - 1.f;
}

static bool SwingAt(FBrain& B, const FAgent& A, ABuildingSMActor* Piece, float Now)
{
    if (Piece->HasbDestroyed() && Piece->bDestroyed)
        return true;
    if (B.HitThing != (void*)Piece)
    {
        B.HitThing = (void*)Piece;
        B.HitAt = 0.f;
        B.Hidden = 0.f;
    }
    if (auto Axe = PickaxeOf(A))
        Equip(B, A, Axe);

    if (B.HitAt > 0.f && Now >= B.HitAt)
    {
        B.HitAt = 0.f;
        float Damage = !Piece->bPlayerPlaced && Chance(0.25 + 0.55 * B.T.Mechanics) ? 100.f : 50.f;
        const float Health = Piece->GetHealth();
        const float Real = (std::min)(Damage, Health - B.Hidden);
        if (GivesMaterials(Piece) && Real > 0.f)
        {
            const float Count = roundf(Piece->ResourceYield() * Real * FConfiguration::HarvestMultiplier * FConfiguration::BotHarvestMultiplier);
            GiveMats(B, (int)(EFortResourceType)Piece->ResourceType, Count);
            Stats.Harvested += (int)Count;
            static int Said = 0;
            if (Count > 0.f && ++Said <= 15)
                LogLine("[Farm] '%s' hits %s (health %.0f): +%.0f, now wood %.0f, stone %.0f, metal %.0f.", SafeNameOf(A.PS).c_str(), BotClassName(Piece).c_str(), Health, Count,
                        B.Mat[0], B.Mat[1], B.Mat[2]);
        }
        const char* How = "its own swing";
        if (Health >= B.HitHealth - 1.f)
        {
            How = "damage asked for";
            auto Statics = (UObject*)UGameplayStatics::GetDefaultObj();
            if (auto Fn = Statics ? Statics->GetFunction("ApplyDamage") : nullptr)
                Statics->Call<float>(Fn, (AActor*)Piece, Damage, (AActor*)A.Ctrl, (AActor*)A.Pawn->CurrentWeapon, (UClass*)nullptr);
            if ((Piece->HasbDestroyed() && Piece->bDestroyed) || Piece->GetHealth() <= 0.f)
                return true;
            if (Piece->GetHealth() >= Health - 1.f)
            {
                const bool bSeen = HurtPiece(Piece, Damage);
                How = bSeen ? "taken from its health" : "counted here";
                if (!bSeen)
                    B.Hidden += Damage;
                if (!bSeen && B.Hidden >= Health)
                {
                    Piece->SilentDie(true);
                    return true;
                }
            }
        }
        static int Hits = 0, BuiltHits = 0;
        if (Piece->bPlayerPlaced ? ++BuiltHits <= 40 : ++Hits <= 5)
            LogLine("[Farm] Pickaxe damage of bots: %s%s, health %.0f -> %.0f.", How, Piece->bPlayerPlaced ? " (built by somebody)" : "", Health, Piece->GetHealth());
        MakeNoise(A.Loc, 1500.0, (void*)A.Pawn, false, Now);
    }
    if (Now >= B.NextSwing)
    {
        B.NextSwing = Now + 0.6f;
        LetGo(B, A);
        A.Pawn->PawnStartFire(0);
        B.bFiring = true;
        B.HitAt = Now + 0.5f;
        B.HitHealth = Piece->GetHealth();
    }
    return false;
}

static bool TickBreak(FBrain& B, const FAgent& A, float Now)
{
    auto Thing = B.Break.Get();
    if (!Thing)
        return false;
    auto Piece = (ABuildingSMActor*)Thing;
    auto Stop = [&]()
    {
        B.Break = TWeakObjectPtr<AActor>(-1, 0);
        LetGo(B, A);
    };
    if ((Piece->HasbDestroyed() && Piece->bDestroyed) || Now > B.BreakDone + (B.bNPC ? 1.f : 6.f))
    {
        Stop();
        return false;
    }
    FaceYaw(A, YawTo(A.Loc, B.Move.bGoal ? B.Move.Goal : ToV(Thing->K2_GetActorLocation())));
    bool bGone = false;
    if (B.bNPC)
    {
        if (Now >= B.NextSwing)
        {
            B.NextSwing = Now + 0.6f;
            LetGo(B, A);
            A.Pawn->PawnStartFire(0);
            B.bFiring = true;
        }
        if (Now >= B.BreakDone)
        {
            Piece->SilentDie(true);
            bGone = true;
        }
    }
    else
        bGone = SwingAt(B, A, Piece, Now);
    if (bGone)
    {
        Stop();
        B.Move.StuckStage = 0;
        Stats.Broken++;
        MakeNoise(A.Loc, 2500.0, (void*)A.Pawn, false, Now);
    }
    return true;
}

static bool PlanFarm(FBrain& B, const FAgent& A, double Reach, float Now)
{
    if (Now < B.NextFarmLook || !PickaxeOf(A))
        return false;
    B.NextFarmLook = Now + 1.5f;
    ABuildingSMActor* Best = nullptr;
    V3 BestAt;
    double BestScore = 0.0;
    const double First = Rnd(0.0, 360.0);
    V3 From = A.Loc;
    From.Z += 10.0;
    for (int i = 0; i < 12; i++)
    {
        const FLook L = LookAlong((AActor*)A.Pawn, From, Ahead(From, First + i * 30.0, Reach));
        if (!L.bHit || !L.Actor || !L.Actor->IsA(ABuildingSMActor::StaticClass()) || L.Actor->IsA(ABuildingContainer::StaticClass()) || Skipped(B, (void*)L.Actor, Now) ||
            Claimed((void*)L.Actor, (void*)A.Ctrl, Now))
            continue;
        auto Piece = (ABuildingSMActor*)L.Actor;
        const float Health = Piece->GetHealth();
        if (Health < 20.f || Health > 3000.f || !GivesMaterials(Piece))
            continue;
        const int Type = (int)(EFortResourceType)Piece->ResourceType;
        const double Score = Piece->ResourceYield() * 75.0 * (B.Mat[Type] < 100.f ? 1.4 : B.Mat[Type] > 600.f ? 0.4 : 1.0) / (600.0 + L.Distance);
        if (Score > BestScore)
        {
            BestScore = Score;
            Best = Piece;
            BestAt = L.At;
        }
    }
    if (!Best)
        return false;
    B.Farm = TWeakObjectPtr<ABuildingSMActor>(Best);
    B.FarmAt = BestAt;
    B.FarmUntil = Now + 25.f;
    Claims[(void*)Best] = { (void*)A.Ctrl, Now + 25.f };
    B.Move.bGaveUp = false;
    GoTo(B, BestAt, 100.0);
    B.Task = 4;
    return true;
}

static void TickFarm(FBrain& B, const FAgent& A, float Now)
{
    if (B.Task != 4)
        return;
    auto Piece = B.Farm.Get();
    const double Flat = Dist2D(A.Loc, B.FarmAt);
    const bool bFailed = B.Move.bGaveUp || Now > B.FarmUntil || (Flat < 200.0 && fabs(A.Loc.Z - B.FarmAt.Z) > 300.0);
    if (!Piece || bFailed)
    {
        if (Piece)
            B.Skip[(void*)Piece] = Now + 60.f;
        B.Farm = TWeakObjectPtr<ABuildingSMActor>(-1, 0);
        B.Move.bGaveUp = false;
        B.Task = 0;
        B.Move.bGoal = false;
        B.NextPlan = B.NextFarmLook = 0.f;
        return;
    }
    if (Flat > 230.0)
    {
        GoTo(B, B.FarmAt, 100.0);
        return;
    }
    B.Move.bGoal = false;
    const double Yaw = YawTo(A.Loc, B.FarmAt);
    FaceYaw(A, Yaw);
    if (Flat > 110.0)
    {
        FVector Dir = ToF(Ahead(V3{}, Yaw, 1.0));
        A.Pawn->AddMovementInput(Dir, 1.f, true);
    }
    if (Flat < 190.0 && SwingAt(B, A, Piece, Now))
    {
        LetGo(B, A);
        B.Farm = TWeakObjectPtr<ABuildingSMActor>(-1, 0);
        B.Task = 0;
        B.NextPlan = B.NextFarmLook = 0.f;
    }
}

static V3 OnRamp(const FCell& C, int Side, double Along)
{
    V3 P = CellCentre(C);
    P.X += SideX[Side] * Along;
    P.Y += SideY[Side] * Along;
    P.Z = C.Z * 384.0 + (Along + 256.0) * 0.75;
    return P;
}

static double AlongRamp(const FCell& C, int Side, const V3& Loc)
{
    const V3 P = CellCentre(C);
    return (Loc.X - P.X) * SideX[Side] + (Loc.Y - P.Y) * SideY[Side];
}

static bool RoomForRamp(const FAgent& A, const FCell& C, int Side)
{
    V3 Foot = OnRamp(C, Side, -200.0), Top = OnRamp(C, Side, 215.0);
    Foot.Z += 130.0;
    Top.Z += 130.0;
    V3 Head = A.Loc;
    Head.Z = (std::max)(Head.Z + 40.0, OnRamp(C, Side, (std::min)(200.0, (std::max)(-200.0, AlongRamp(C, Side, A.Loc)))).Z + 130.0);
    return !IsSolid(LookAlong((AActor*)A.Pawn, A.Loc, Head)) && !IsSolid(LookAlong((AActor*)A.Pawn, Head, Top)) &&
           (OnRamp(C, Side, -200.0).Z < A.Loc.Z - 90.0 || !IsSolid(LookAlong((AActor*)A.Pawn, Head, Foot)));
}

static bool PickRampSide(const FBrain& B, const FAgent& A, const FCell& C, int& Out)
{
    const int First = B.Move.bGoal ? SideTowards(A.Loc, B.Move.Goal) : rand() % 4;
    for (int Turn : { 0, 1, 3, 2 })
        if (RoomForRamp(A, C, (First + Turn) % 4))
        {
            Out = (First + Turn) % 4;
            return true;
        }
    return false;
}

static void EndEscape(FBrain& B, const FAgent& A, bool bOut, float Now)
{
    B.Esc.bActive = false;
    B.NextEscape = Now + (bOut ? 4.f : 8.f);
    B.Move.StuckStage = 0;
    B.Move.StuckAt = Now;
    B.Move.StuckFrom = A.Loc;
    B.Move.Avoid = 0.0;
    B.Move.IgnoreCliffsUntil = Now + 2.f;
    B.TrapAt = A.Loc;
    B.TrapSince = Now;
    if (bOut)
        Stats.GotOut++;
}

static bool BreakCeiling(FBrain& B, const FAgent& A, float Now)
{
    V3 Up = A.Loc;
    Up.Z += 420.0;
    const FLook L = LookAlong((AActor*)A.Pawn, A.Loc, Up);
    if (L.bHit)
        StartBreak(B, A, L.Actor, Now);
    return B.Break.Get() != nullptr;
}

static bool StartEscape(FBrain& B, const FAgent& A, float Now)
{
    if (FConfiguration::NoBuild() && !B.bNPC && Now >= B.NextEscape)
    {
        B.NextEscape = Now + 3.f;
        return LeapOut(B, A, Now) || BreakCeiling(B, A, Now);
    }
    if (!FConfiguration::bBotsBuild || B.bNPC || B.Esc.bActive || B.Box.bActive || Now < B.NextEscape || AllMats(B) < 20.f)
        return false;
    const FCell Cell = CellAt(A.Loc);
    int Side = 0;
    if (!PickRampSide(B, A, Cell, Side))
    {
        B.NextEscape = Now + 3.f;
        return BreakCeiling(B, A, Now);
    }
    B.Esc = FEscape{};
    B.Esc.bActive = true;
    B.Esc.Cell = Cell;
    B.Esc.Side = Side;
    B.Esc.Since = B.Esc.PhaseAt = Now;
    B.RampLeft = 0;
    Stats.Climbs++;
    static int Said = 0;
    if (++Said <= 15)
        LogLine("[Climb] '%s' is blocked at X=%.0f Y=%.0f Z=%.0f: stairs (%.0f materials).", SafeNameOf(A.PS).c_str(), A.Loc.X, A.Loc.Y, A.Loc.Z, AllMats(B));
    return true;
}

static bool TickEscape(FBrain& B, const FAgent& A, float Now)
{
    FEscape& E = B.Esc;
    if (!E.bActive)
        return false;
    if (Now - E.PhaseAt > 3.f || Now - E.Since > 25.f)
    {
        EndEscape(B, A, false, Now);
        return false;
    }
    auto Next = [&](int Phase) { E.Phase = Phase; E.PhaseAt = Now; };
    auto Walk = [&](const V3& To)
    {
        const double Yaw = YawTo(A.Loc, To);
        FVector Dir = ToF(Ahead(V3{}, Yaw, 1.0));
        A.Pawn->AddMovementInput(Dir, 1.f, true);
        if (!B.Target || !B.bSees)
            FaceYaw(A, Yaw);
    };
    const double Feet = A.Loc.Z - 90.0, Base = E.Cell.Z * 384.0;

    if (E.Phase == 0)
    {
        const double Start = (std::min)(150.0, (std::max)(-205.0, (Feet - Base) / 0.75 - 256.0));
        const V3 Foot = OnRamp(E.Cell, E.Side, Start);
        if (Dist2D(A.Loc, Foot) > 45.0 && Now - E.PhaseAt < 0.8f)
        {
            Walk(Foot);
            return true;
        }
        if (Now < B.NextBuild)
            return true;
        if (!Build(B, A, E.Cell, Piece_Ramp, E.Side, Now))
        {
            EndEscape(B, A, false, Now);
            return false;
        }
        const double Along = AlongRamp(E.Cell, E.Side, A.Loc);
        if (fabs(Along) < 256.0 && Feet < OnRamp(E.Cell, E.Side, Along).Z + 5.0)
        {
            V3 On = A.Loc;
            On.Z = OnRamp(E.Cell, E.Side, Along).Z + 100.0;
            A.Pawn->K2_SetActorLocation(ToF(On), false, (void*)nullptr, true);
        }
        E.Storeys++;
        Next(1);
        return true;
    }
    if (E.Phase == 1)
    {
        if (AlongRamp(E.Cell, E.Side, A.Loc) > 175.0 && Feet > Base + 270.0)
            Next(2);
        else
            Walk(OnRamp(E.Cell, E.Side, 235.0));
        return true;
    }
    if (E.Phase == 2)
    {
        if (Now - E.PhaseAt < 0.12f)
            return true;
        const int Wanted = B.Move.bGoal ? SideTowards(A.Loc, B.Move.Goal) : E.Side;
        for (int Turn : { 0, 1, 3, 2 })
        {
            const int Side = (Wanted + Turn) % 4;
            if (Side == (E.Side + 2) % 4)
                continue;
            V3 Low = A.Loc, High = A.Loc, LowTo = A.Loc, HighTo = A.Loc;
            Low.Z -= 30.0; High.Z += 60.0;
            LowTo = Low; HighTo = High;
            LowTo.X += SideX[Side] * 400.0; LowTo.Y += SideY[Side] * 400.0;
            HighTo.X += SideX[Side] * 400.0; HighTo.Y += SideY[Side] * 400.0;
            if (IsSolid(LookAlong((AActor*)A.Pawn, Low, LowTo)) || IsSolid(LookAlong((AActor*)A.Pawn, High, HighTo)))
                continue;
            double Ground = 0.0;
            if (!GroundBelow((AActor*)A.Pawn, HighTo, 700.0, Ground))
            {
                if (Side != E.Side)
                    continue;
                FCell Beyond = E.Cell;
                Beyond.X += SideX[Side]; Beyond.Y += SideY[Side]; Beyond.Z++;
                if (Now < B.NextBuild)
                    return true;
                if (!Build(B, A, Beyond, Piece_Floor, 0, Now))
                    continue;
            }
            E.Out = LowTo;
            Next(3);
            return true;
        }
        FCell Above = E.Cell;
        Above.Z++;
        FCell Beyond = Above;
        Beyond.X += SideX[E.Side]; Beyond.Y += SideY[E.Side];
        const int Back = (E.Side + 2) % 4;
        const bool bBack = RoomForRamp(A, Above, Back);
        if (E.Storeys >= 6 || AllMats(B) < 10.f || (!bBack && !RoomForRamp(A, Beyond, E.Side)))
        {
            EndEscape(B, A, false, Now);
            BreakCeiling(B, A, Now);
            return false;
        }
        E.Cell = bBack ? Above : Beyond;
        E.Side = bBack ? Back : E.Side;
        Next(0);
        return true;
    }
    if (Dist2D(A.Loc, E.Out) < 90.0 || Now - E.PhaseAt > 1.6f)
    {
        EndEscape(B, A, true, Now);
        return false;
    }
    Walk(E.Out);
    return true;
}

static void WatchTrap(FBrain& B, const FAgent& A, bool bBusy, float Now)
{
    if (bBusy || !(B.Move.bGoal || B.Move.bYaw) || (B.Move.bGoal && Dist2D(A.Loc, B.Move.Goal) < 350.0 && fabs(A.Loc.Z - B.Move.Goal.Z) < 250.0) || (B.Target && B.bSees) ||
        Dist3D(A.Loc, B.TrapAt) > 450.0 || B.TrapSince <= 0.f)
    {
        B.TrapAt = A.Loc;
        B.TrapSince = Now;
        return;
    }
    if (Now - B.TrapSince < 6.f)
        return;
    B.TrapSince = Now;
    if (StartEscape(B, A, Now) || B.Break.Get())
        return;
    B.NextFarmLook = 0.f;
    if (AllMats(B) < 60.f && PlanFarm(B, A, 900.0, Now))
        return;
    B.Move.bGaveUp = true;
}

static void HabitsAfterAKill(FBrain& B, float Now);
static bool AimsAtTheBody(const FBrain& B, bool bHuman, float Now);

static bool Sees(const FAgent& A, const FAgent& T, double Range)
{
    if (T.bInAir && T.Loc.Z - A.Loc.Z > 4000.0)
        return false;
    if (Dist3D(A.Loc, T.Loc) > Range)
        return false;
    if (A.bNPC)
    {
        FVector Front = A.Pawn->GetActorForwardVector();
        const double Facing = atan2((double)Front.Y, (double)Front.X) * 57.29577951308232;
        if (Dist3D(A.Loc, T.Loc) > 250.0 && fabs(WrapYaw(YawTo(A.Loc, T.Loc) - Facing)) > 60.0)
            return false;
    }
    else if (!(FConfiguration::OneShot() && T.bHuman && Dist3D(A.Loc, T.Loc) < FConfiguration::OneShotNoticed) && !BotIsLookingAt(A.Pawn, ToF(A.Loc), ToF(T.Loc)))
        return false;
    return BotHasLineOfSight((::AAIController*)A.Ctrl, (AActor*)T.Pawn);
}

static bool IsHacked(void* Pawn);

static int FightRoom = 0;
static std::map<void*, int> AttackersOf;

static void PaceFights(float Now)
{
    AttackersOf.clear();
    if (!FConfiguration::bLateGame)
        return;
    static float Since = -1.f;
    static int Total = 0;
    int Alive = 0, Fighting = 0;
    for (auto& A : Agents)
    {
        if (A.bHuman || A.bNPC)
            continue;
        Alive++;
        auto It = Brains.find((void*)A.Ctrl);
        if (It == Brains.end())
            continue;
        if (Since < 0.f && It->second.LandedAt >= 0.f)
            Since = Now;
        if (const FAgent* T = AgentOf(It->second.Target))
        {
            if (T->bHuman)
                AttackersOf[(void*)T->Pawn]++;
            else if (!T->bNPC)
                Fighting++;
        }
    }
    FightRoom = 0;
    Total = (std::max)(Total, Alive);
    const float Time = Since < 0.f ? 0.f : Now - Since - FConfiguration::LateGameCalmSeconds;
    if (Time <= 0.f)
        return;
    if (Time >= FConfiguration::LateGameFightSeconds || InfiniteOn())
    {
        FightRoom = 1000;
        return;
    }
    const double Wanted = Total * (1.0 - (1.0 - FConfiguration::LateGameLeft) * Time / FConfiguration::LateGameFightSeconds);
    FightRoom = (std::max)(0, (int)((Alive - Wanted) * 2.0) - Fighting);
}

static bool MayStart(const FBrain& B, const FAgent& A, const FAgent& T)
{
    if (!FConfiguration::bLateGame || B.Target == (void*)T.Pawn)
        return true;
    if (T.bHuman)
    {
        auto Known = AttackersOf.find((void*)T.Pawn);
        return Known == AttackersOf.end() || Known->second < FConfiguration::LateGameAttackers || B.Attacker == (void*)T.Pawn || Dist3D(A.Loc, T.Loc) < (FConfiguration::OneShot() ? FConfiguration::OneShotInHisFace : (double)FConfiguration::CloseRange);
    }
    if (FightRoom > 0)
        return true;
    auto Other = Brains.find((void*)T.Ctrl);
    return Other != Brains.end() && Other->second.Target == (void*)A.Pawn;
}

static bool WouldFight(const FBrain& B, const FAgent& A, const FAgent& T)
{
    if (T.Pawn == A.Pawn)
        return false;
    if ((A.bNPC || T.bNPC) && A.PS && T.PS && A.PS->HasTeamIndex() && (uint8)A.PS->TeamIndex == (uint8)T.PS->TeamIndex)
        return false;
    if (B.bNPC)
        return !T.bNPC || IsHacked((void*)A.Pawn) || IsHacked((void*)T.Pawn);
    if (T.bNPC)
        return true;
    if (A.PS && T.PS && A.PS->HasTeamIndex() && (uint8)A.PS->TeamIndex == (uint8)T.PS->TeamIndex)
        return false;
    return (T.bHuman ? FConfiguration::bBotsFightRealPlayers : FConfiguration::bBotsFightEachOther) && MayStart(B, A, T);
}

static void TakeTarget(FBrain& B, const FAgent& T, float Now)
{
    if (B.Target == (void*)T.Pawn)
        return;
    const FLevelProfile& L = Levels[B.Level];
    if (T.bHuman)
        AttackersOf[(void*)T.Pawn]++;
    else if (!T.bNPC && !B.bNPC)
        FightRoom--;
    B.Target = (void*)T.Pawn;
    B.TargetSince = Now;
    B.ReactAt = Now + (float)Rnd(L.ReactMin, L.ReactMax);
    if (FConfiguration::OneShot() && T.bHuman)
        B.ReactAt += (float)Rnd(FConfiguration::OneShotReactMin, FConfiguration::OneShotReactMax) * (B.Level == 2 ? 0.7f : B.Level == 1 ? 1.f : 1.5f);
    B.LastSeen = T.Loc;
    B.LastSeenAt = Now;
    B.NextErr = 0.f;
    BotCombatTarget[(AFortPlayerPawnAthena*)B.Pawn] = T.Pawn;
}

static void DropTarget(FBrain& B, const FAgent& A)
{
    B.Target = nullptr;
    B.bSees = false;
    LetGo(B, A);
    Scope(B, A, false);
    BotStopAiming((::AAIController*)A.Ctrl);
    BotCombatTarget[A.Pawn] = nullptr;
    Crouch(B, A, false);
}

static void TickEyes(FBrain& B, const FAgent& A, float Now, double Range, double KeepSeconds)
{
    const FAgent* Current = AgentOf(B.Target);
    if (B.Target && !Current)
    {
        const bool bMine = Now - B.LastSeenAt < 2.f && B.bSees;
        DropTarget(B, A);
        if (bMine)
            HabitsAfterAKill(B, Now);
        if (bMine && !B.bNPC && Now - B.HurtAt > 4.f && Chance(0.12))
            B.EmoteUntil = Now + 3.5f;
    }

    if (Current && Now >= B.NextEyes)
    {
        B.NextEyes = Now + 0.2f;
        B.bSees = Dist3D(A.Loc, Current->Loc) < Range * 1.2 && BotHasLineOfSight((::AAIController*)A.Ctrl, (AActor*)Current->Pawn);
    }
    if (Current && B.bSees)
    {
        B.LastSeen = Current->Loc;
        B.LastSeenAt = Now;
    }
    else if (Current && Now - B.LastSeenAt > KeepSeconds)
        DropTarget(B, A);

    if (Now < B.NextSearch)
        return;
    B.NextSearch = Now + 0.5f + (float)Rnd(0.0, 0.1);

    std::vector<std::pair<double, const FAgent*>> Near;
    for (auto& T : Agents)
    {
        if (!WouldFight(B, A, T))
            continue;
        double D = Dist3D(A.Loc, T.Loc);
        if (D > Range)
            continue;
        if (T.Pawn == B.Attacker && Now - B.HurtAt < 5.f) D *= 0.6;
        if (T.Pawn == B.Target) D *= 0.75;
        if (T.bNPC) D *= 1.6;
        if (FConfiguration::OneShot() && T.bHuman && D < FConfiguration::OneShotInHisFace) D *= 0.45;
        Near.push_back({ D, &T });
    }
    std::sort(Near.begin(), Near.end(), [](const auto& L, const auto& R) { return L.first < R.first; });
    int Looked = 0;
    for (auto& N : Near)
    {
        if (N.second->Pawn == B.Target && B.bSees)
            break;
        if (++Looked > 6)
            break;
        if (Sees(A, *N.second, Range))
        {
            TakeTarget(B, *N.second, Now);
            B.bSees = true;
            break;
        }
    }
}

static void AimAt(FBrain& B, const FAgent& A, const V3& Point, AFortPlayerPawnAthena* Target, bool bBody, float Now)
{
    const double Flat = Dist2D(A.Loc, Point);
    const double Distance = Flat > 1.0 ? Flat : 1.0;
    const double Yaw = YawTo(A.Loc, Point);
    const double Pitch = atan2(Point.Z - (A.Loc.Z + 60.0), Distance) * 57.29577951308232;

    if (Now >= B.NextErr)
    {
        B.NextErr = Now + 0.3f;
        const double Max = (double)FConfiguration::BotLongRangeAimErrorDegrees * Levels[B.Level].AimError * (bBody && Now < B.H.BodyUntil ? 1.8 : 1.0);
        B.ErrYaw = Rnd(-Max, Max);
        B.ErrPitch = Rnd(-Max, Max) * (double)FConfiguration::BotAimErrorPitchScale;
    }
    const double HalfWide = atan2(45.0, Distance) * 57.29577951308232, HalfTall = atan2(85.0, Distance) * 57.29577951308232;
    const double Beside = B.bWarn ? (B.ErrYaw < 0.0 ? -1.0 : 1.0) * (HalfWide * 2.2 + 0.8) : 0.0;
    const bool bOn = Target && !B.bWarn && fabs(B.ErrYaw) <= HalfWide && fabs(B.ErrPitch) <= HalfTall;
    if (bBody)
    {
        double Side = B.ErrYaw, Up = B.ErrPitch;
        const bool bGood = fabs(Side) <= HalfWide && fabs(Up) <= HalfTall;
        if (bGood)
        {
            Side *= 0.4;
            Up = -fabs(Up) * 0.25;
        }
        else if (fabs(Side) < HalfWide * 2.5)
        {
            if (fabs(Up) > HalfTall)
                Side = (Side < 0.0 ? -1.0 : 1.0) * HalfWide * 2.5;
            Up = -fabs(Up) * 0.25;
        }
        if (B.bWarn)
        {
            Side = Beside;
            Up = 0.0;
        }
        FVector Eyes = ToF(A.Loc);
        Eyes.Z = Eyes.Z + 60.f;
        FaceYaw(A, WrapYaw(Yaw + Side), Pitch + Up);
        BotAimAt((::AAIController*)A.Ctrl, nullptr, Eyes, Yaw + Side, Pitch + Up, Distance);
        return;
    }
    const double ErrYaw = B.bWarn ? Beside : B.ErrYaw;
    FaceYaw(A, WrapYaw(Yaw + ErrYaw), Pitch + B.ErrPitch);
    FVector From = ToF(A.Loc);
    if (InfoOf(B.Held).Kind == EKind::Sniper)
        From.Z = From.Z + 60.f;
    BotAimAt((::AAIController*)A.Ctrl, bOn ? Target : nullptr, From, Yaw + ErrYaw, Pitch + B.ErrPitch, Distance);
}

static void Shoot(FBrain& B, const FAgent& A, const FAgent& T, double Distance, float Now)
{
    const FItemInfo& I = InfoOf(B.Held);
    FBotFireState& Fire = BotFire[A.Pawn];

    if (B.ReloadUntil > 0.f)
    {
        LetGo(B, A);
        if (Now < B.ReloadUntil)
            return;
        B.ReloadUntil = 0.f;
        FinishBotReload(A.Pawn, (void*)A.PS);
        Fire.RoundsSinceReload = 0;
        Fire.LastSeenAmmo = -1;
    }
    if (I.Kind != EKind::Boss && BotNeedsToReload(A.Pawn, (void*)A.PS, Fire))
    {
        LetGo(B, A);
        B.ReloadUntil = Now + (I.Kind == EKind::Pump ? 3.f : 2.2f);
        if (BotIsHoldingAWeapon(A.Pawn))
            SetWeaponReloadingFlag((AActor*)A.Pawn->CurrentWeapon, true);
        GReloadsStarted++;
        return;
    }

    const bool bSees = B.bSees || (FConfiguration::OneShot() && T.bHuman && Now - B.LastSeenAt < 1.2f && Distance < FConfiguration::OneShotInHisFace);
    if (!bSees || Distance > I.Max || (Now < B.ReactAt && !B.bWarn) || (T.bHuman && !BotCombatIsOpen()))
    {
        LetGo(B, A);
        return;
    }
    if (B.bFiring)
    {
        if (Now >= B.StopFireAt)
        {
            LetGo(B, A);
            B.NextShot = Now + (I.bAuto ? (float)Rnd(0.2, 0.55) : I.Interval * (float)Rnd(0.95, 1.3));
            if (I.Kind == EKind::Pump && Levels[B.Level].bCombo && Distance < 900.0)
                B.ComboUntil = Now + 0.9f;
        }
        return;
    }
    if (Now < B.NextShot || !BotIsHoldingAWeapon(A.Pawn))
        return;
    if (A.Loc.Z - T.Loc.Z > 150.0 && A.Loc.Z - T.Loc.Z > Dist2D(A.Loc, T.Loc) * 1.8 && AimsAtTheBody(B, T.bHuman, Now) && !B.bWarn)
        return;

    A.Pawn->PawnStartFire(0);
    B.bFiring = true;
    B.FiredAt = Now;
    const float Burst = I.bAuto ? (float)Rnd(0.4, 1.2) : (I.Kind == EKind::Boss ? 1.6f : 0.08f);
    B.StopFireAt = Now + Burst;
    Fire.RoundsSinceReload += I.bAuto ? (int)(Burst / 0.12f) : 1;
    Stats.Bursts++;
    GCombatBurstsFired++;
    MakeNoise(A.Loc, 6000.0, (void*)A.Pawn, true, Now);
    ShotAtBy[(void*)T.Ctrl] = { (void*)A.PS, GStormTick };
}

static bool LooksBusy(const FAgent& T, float Now)
{
    auto Other = Brains.find((void*)T.Ctrl);
    if (Other != Brains.end())
        return Other->second.HealItem || Other->second.ReloadUntil > Now;
    if (!T.Pawn->HasCurrentWeapon() || !T.Pawn->CurrentWeapon)
        return false;
    auto Gun = (AFortWeapon*)T.Pawn->CurrentWeapon;
    return Gun->HasWeaponData() && InfoOf(Gun->WeaponData).Kind == EKind::Heal;
}

static bool Surrounded(const FBrain& B, const FAgent& A)
{
    const FAgent* T = AgentOf(B.Target);
    if (!T || !B.Attacker || B.Attacker == B.Target)
        return false;
    const FAgent* O = AgentOf(B.Attacker);
    return O && Dist2D(A.Loc, O->Loc) < 5000.0 && fabs(WrapYaw(YawTo(A.Loc, T->Loc) - YawTo(A.Loc, O->Loc))) > 100.0;
}

static const UFortItemDefinition* BestHeal(const FAgent& A, float Health, float Shield, bool bQuick)
{
    const UFortItemDefinition* Best = nullptr;
    float BestScore = 0.f;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& I)
    {
        if (I.Kind != EKind::Heal)
            return;
        auto Gain = [](float Now, float Add, float Cap) { const float To = (std::min)(Now + Add, Cap); return To > Now ? To - Now : 0.f; };
        const float G = Gain(Health, I.HealthGain, I.HealthCap) + Gain(Shield, I.ShieldGain, I.ShieldCap);
        const float Score = bQuick ? G / (I.UseTime + 0.5f) : G;
        if (G > 4.f && Score > BestScore)
        {
            BestScore = Score;
            Best = Item->ItemEntry.ItemDefinition;
        }
    });
    return Best;
}

static bool HealIsRunning(const FAgent& A);
static bool HealOtherWay(const FAgent& A);
static std::string AnimationName(const FAgent& A);
static const char* ShowAnimation(const FAgent& A);
static float AnimationTime(const FAgent& A);
static void KeepMontagesGoing(const FAgent& A);

static int CountInBag(const FAgent& A, const UFortItemDefinition* Def)
{
    auto Item = FindInBag(BagOf(A), Def);
    return Item ? (int)Item->ItemEntry.Count : 0;
}

static void UseHeal(FBrain& B, const FAgent& A, float Now)
{
    KeepMontagesGoing(A);
    if (B.HealStep >= 1)
    {
        const char* Sent = ShowAnimation(A);
        if (Sent)
            B.HealSent = Sent;
        B.HealAnimAt = (std::max)(B.HealAnimAt, AnimationTime(A));
    }
    if (BotObjectName((const UObject*)B.HealItem).find("ChillBronco") != std::string::npos && B.HealStep < 3)
        FaceYaw(A, A.Pawn->K2_GetActorRotation().Yaw, -85.0);
    if (B.HealStep >= 1 && !B.bHealShown && HealIsRunning(A))
    {
        B.bHealShown = true;
        static int Said = 0;
        if (++Said <= 20)
            LogLine("[Heal] '%s' uses %s: animation '%s'%s.", SafeNameOf(A.PS).c_str(), BotObjectName((const UObject*)B.HealItem).c_str(), AnimationName(A).c_str(), B.HealStep == 3 ? " (asked the other way)" : "");
    }
    if (Now < B.HealStepAt)
        return;
    if (B.HealStep == 0)
    {
        if (!BotIsHoldingAWeapon(A.Pawn))
        {
            B.HealStepAt = Now + 0.1f;
            return;
        }
        if (auto Charges = WeaponAmmoCount((AActor*)A.Pawn->CurrentWeapon))
            if (*Charges <= 0)
                *Charges = 1;
        A.Pawn->PawnStartFire(0);
        B.HealStep = 1;
        B.HealClick = Now;
        B.HealStepAt = Now + 0.2f;
        B.HealUntil = Now + InfoOf(B.HealItem).UseTime + 0.25f;
    }
    else if (B.HealStep == 1)
    {
        A.Pawn->PawnStopFire(0);
        B.HealStep = 2;
        B.HealStepAt = Now + 0.25f;
    }
    else if (B.HealStep == 2)
    {
        B.HealStep = 4;
        if (!B.bHealShown && !B.bHealByGame)
        {
            const bool bAsked = HealOtherWay(A);
            B.HealStep = 3;
            B.HealStepAt = Now + 0.4f;
            static int Said = 0;
            if (++Said <= 20)
                LogLine("[Heal] '%s': %s did not start with the click, asked the other way: %s.", SafeNameOf(A.PS).c_str(), BotObjectName((const UObject*)B.HealItem).c_str(), bAsked ? "accepted" : "refused");
        }
    }
    else if (B.HealStep == 3)
        B.HealStep = 4;
}

static void StopHeal(FBrain& B, const FAgent& A, float Now)
{
    if (B.HealStep == 1)
        A.Pawn->PawnStopFire(0);
    B.HealItem = nullptr;
    B.Held = nullptr;
    B.NextHeal = Now + 1.5f;
}

static bool TickHeal(FBrain& B, const FAgent& A, float Now)
{
    const FAgent* T = AgentOf(B.Target);
    const bool bDanger = T && B.bSees && Dist3D(A.Loc, T->Loc) < 6000.0;

    if (B.HealItem)
    {
        if ((bDanger && !B.Box.bActive) || (Now - B.HurtAt < 0.3f && !B.Box.bActive))
        {
            StopHeal(B, A, Now);
            return false;
        }
        UseHeal(B, A, Now);
        const float Total = A.Health + A.Pawn->GetShield();
        if (Total > B.HealSeen + 4.f && !B.bHealByGame)
        {
            B.bHealByGame = true;
            B.HealUntil = (std::max)(Now + 0.15f, B.HealClick + InfoOf(B.HealItem).UseTime + 0.1f);
        }
        B.HealSeen = Total;
        if (B.HealStep == 0 && Now - B.HealBefore > 2.f)
        {
            StopHeal(B, A, Now);
            return false;
        }
        if (B.HealStep == 0 || Now < B.HealUntil)
            return true;

        const FItemInfo I = InfoOf(B.HealItem);
        float Health = A.Health, Shield = A.Pawn->GetShield();
        if (!B.bHealByGame && I.HealthGain > 0.f && Health < I.HealthCap)
        {
            Health = (std::min)(Health + I.HealthGain, I.HealthCap);
            A.Pawn->SetHealth(Health);
        }
        if (!B.bHealByGame && I.ShieldGain > 0.f && Shield < I.ShieldCap)
        {
            Shield = (std::min)(Shield + I.ShieldGain, I.ShieldCap);
            A.Pawn->SetShield(Shield);
        }
        auto Bag = BagOf(A);
        const bool bTaken = CountInBag(A, B.HealItem) < B.HealCount;
        if (!bTaken)
            TakeOne(Bag, FindInBag(Bag, B.HealItem));
        static int Said = 0;
        if (++Said <= 30)
            LogLine("[Heal] '%s' has used %s: %d -> %d left (taken by %s), health and shield %.0f (given by %s), animation %s, played %.1f s, sent to the players by %s, %.1f s in all.", SafeNameOf(A.PS).c_str(), BotObjectName((const UObject*)B.HealItem).c_str(),
                    B.HealCount, CountInBag(A, B.HealItem), bTaken ? "the game" : "us", Health + Shield, B.bHealByGame ? "the game" : "us", B.bHealShown ? "seen" : "NOT seen", B.HealAnimAt, B.HealSent, Now - B.HealBefore);
        B.LastTotal = Health + Shield;
        B.HealItem = nullptr;
        B.Held = nullptr;
        B.NextHeal = Now + (float)Rnd(0.5, 0.9);
        Stats.Heals++;
        Stats.BoxHeals += B.Box.bActive;
        return false;
    }

    if (Now < B.NextHeal || (bDanger && !B.Box.bActive) || B.Break.Get())
        return false;
    B.NextHeal = Now + 0.5f;
    const FLevelProfile& L = Levels[B.Level];
    const float Shield = A.Pawn->GetShield();
    if (FConfiguration::OneShot() && A.Health >= FConfiguration::FullHealth() - 1.f)
        return false;
    if (A.Health >= L.HealHealth && Shield >= L.HealShield)
        return false;
    auto Item = BestHeal(A, A.Health, Shield, (T && Now - B.LastSeenAt < 6.f) || Now - B.HurtAt < 6.f);
    if (!Item)
        return false;
    if (Now - B.HurtAt < 12.f && !B.Box.bActive && Chance(L.BoxToHeal) && StartBox(B, A, Now))
    {
        B.NextHeal = Now + 0.7f;
        return false;
    }
    if (!Equip(B, A, Item))
        return false;
    B.HealItem = Item;
    B.HealUntil = Now + InfoOf(Item).UseTime + 1.f;
    B.HealStep = 0;
    B.HealStepAt = Now + 0.3f;
    B.HealBefore = Now;
    B.HealSeen = A.Health + Shield;
    B.HealCount = CountInBag(A, Item);
    B.bHealByGame = B.bHealShown = false;
    B.HealClick = B.HealAnimAt = 0.f;
    B.HealSent = "nobody";
    KeepMontagesGoing(A);
    Crouch(B, A, false);
    return true;
}

static void TickPain(FBrain& B, const FAgent& A, float Now)
{
    const float Total = A.Health + A.Pawn->GetShield();
    const float Lost = B.LastTotal >= 0.f ? B.LastTotal - Total : 0.f;
    B.LastTotal = Total;

    if (A.Pawn->HasDamagers())
    {
        int Sum = 0;
        auto& Damagers = A.Pawn->Damagers;
        for (int d = 0; d < Damagers.Num() && Damagers.GetData(); d++)
            Sum += Damagers.Get(d, DamagerInfoSize()).DamageAmount;
        const bool bSomebody = Sum != B.DamageTotal;
        B.DamageTotal = Sum;
        if (!bSomebody)
            return;
    }
    if (Lost < 1.f)
        return;

    auto Who = BotLastDamager.find((void*)A.Ctrl);
    const FAgent* From = nullptr;
    if (Who != BotLastDamager.end() && Who->second.first && GStormTick - Who->second.second < 30)
        for (auto& X : Agents)
            if ((void*)X.PS == Who->second.first)
                From = &X;
    if (!From || From->Pawn == A.Pawn)
        return;

    const bool bFirst = Now - B.HurtAt > 2.f;
    B.HurtAt = Now;
    B.Attacker = (void*)From->Pawn;
    B.EmoteUntil = 0.f;
    if (!B.Target && WouldFight(B, A, *From))
        TakeTarget(B, *From, Now);
    if (B.bNPC)
        return;

    const FLevelProfile& L = Levels[B.Level];
    if (Chance(L.WallOnHit * (bFirst ? 0.6 + 0.4 * B.T.Build : B.Level == 2 ? 0.7 : 0.35)))
        WallTowards(B, A, From->Loc, Now);
    B.StrafeUntil = 0.f;
    if (CountGuns(A) == 0)
    {
        B.FleeUntil = Now + 4.f;
        B.Move.Yaw = WrapYaw(YawTo(From->Loc, A.Loc) + Rnd(-35.0, 35.0));
    }
}

static bool StartRamp(FBrain& B, const FAgent& A, const V3& Towards, int Storeys, float Now);
#include "Habits.inl"

static bool TickBox(FBrain& B, const FAgent& A, float Now)
{
    FBoxState& X = B.Box;
    if (!X.bActive)
        return false;
    const FAgent* T = AgentOf(B.Target);
    const V3 Centre = CellCentre(X.Cell);
    if ((Dist2D(A.Loc, Centre) > 420.0 && !(Now < X.EnterUntil && Dist2D(A.Loc, Centre) < 900.0)) || fabs(A.Loc.Z - Centre.Z) > 380.0 || Now - X.Since > 60.f)
    {
        EndBox(B, Now);
        return false;
    }

    const bool bThreat = (T && Now - B.LastSeenAt < 4.f && Dist3D(A.Loc, T->Loc) < 6000.0) || Now - B.HurtAt < 4.f;
    if (bThreat || B.HealItem)
        X.QuietSince = Now;

    const V3 Threat = T ? T->Loc : Ahead(A.Loc, 0.0, 500.0);
    const int Facing = SideTowards(Centre, Threat);
    const int Order[7] = { Facing, (Facing + 1) % 4, (Facing + 3) % 4, (Facing + 2) % 4, 5, 4, 6 };
    if (!X.bLeaving)
    {
        for (int Slot : Order)
        {
            if (X.bSkip[Slot] || Slot == X.EditSide || PieceStands(X.Piece[Slot]))
                continue;
            if (X.bTried[Slot] && X.RebuildAt[Slot] == 0.f)
            {
                X.Refusals[Slot] = 0;
                if (Chance(FConfiguration::BotHoldWallChance))
                {
                    X.RebuildAt[Slot] = Now;
                    B.NextBuild = Now;
                    if (Slot < 4) Stats.WallsHeld++;
                }
                else
                {
                    X.RebuildAt[Slot] = Now + (float)(B.Level == 2 ? Rnd(0.5, 1.1) : B.Level == 1 ? Rnd(0.7, 1.5) : Rnd(1.2, 2.5));
                    if (Slot < 4) Stats.WallsLost++;
                    continue;
                }
            }
            if (Now < X.RebuildAt[Slot] || Now < B.NextBuild)
                continue;
            const EPiece Kind = Slot < 4 ? Piece_Wall : Slot == 4 ? Piece_Floor : Slot == 5 ? Piece_Roof : Piece_Cone;
            if (Kind == Piece_Cone && SomebodyIn(ConeCell(X.Cell)))
            {
                X.RebuildAt[Slot] = Now + 1.f;
                continue;
            }
            auto Piece = Build(B, A, Kind == Piece_Cone ? ConeCell(X.Cell) : X.Cell, Kind, Slot < 4 ? Slot : 0, Now);
            if (Piece)
            {
                X.Piece[Slot] = TWeakObjectPtr<ABuildingSMActor>(Piece);
                if (X.bTried[Slot])
                    Stats.Rebuilds++;
                X.bTried[Slot] = true;
                X.RebuildAt[Slot] = 0.f;
            }
            else if (AllMats(B) < 10.f)
                break;
            else if (X.bTried[Slot] && ++X.Refusals[Slot] < 12)
                X.RebuildAt[Slot] = Now + 0.03f;
            else
                X.bSkip[Slot] = true;
            break;
        }
    }

    if (X.EditSide >= 0 && !X.bLeaving)
    {
        if (Now >= X.EditUntil || B.HealItem)
        {
            if (auto Closed = Reshape(B, A, X.Cell, X.EditSide, Piece_Wall))
                X.Piece[X.EditSide] = TWeakObjectPtr<ABuildingSMActor>(Closed);
            X.EditSide = -1;
            X.NextEdit = Now + (float)(B.Level == 2 ? Rnd(0.35, 0.95) : Rnd(1.1, 2.4)) + (float)B.T.Mistakes * 0.7f;
        }
    }
    else if (T && !B.HealItem && B.H.OutAt <= 0.f && Now >= X.NextEdit && CountGuns(A) > 0 && Dist3D(A.Loc, T->Loc) < 1800.0 && A.Health > 35.f && PieceStands(X.Piece[Facing]))
    {
        X.NextEdit = Now + 1.f;
        if (!Chance(B.T.Mistakes * 0.4))
        {
            const EPiece Shape = T->Loc.Z - A.Loc.Z > 200.0 ? Piece_RoofWall : (Chance(0.5) ? Piece_Arch : Piece_Brace);
            if (auto Open = Reshape(B, A, X.Cell, Facing, Shape))
            {
                X.Piece[Facing] = TWeakObjectPtr<ABuildingSMActor>(Open);
                X.EditSide = Facing;
                X.EditUntil = Now + (float)Rnd(0.8, 1.5);
                B.NextEyes = 0.f;
                B.ReactAt = Now + (float)(B.Level == 2 ? Rnd(0.05, 0.18) : B.Level == 1 ? Rnd(0.15, 0.4) : Rnd(0.3, 0.7));
                if (InfoOf(B.Held).Kind != EKind::Pump)
                    B.ReactAt += (float)Rnd(0.12, 0.3);
                AfterEdit(B, Now);
                if (B.Level == 2 && Chance(0.18))
                {
                    X.EditUntil = Now + (float)Rnd(0.18, 0.3);
                    B.ReactAt = Now + 0.6f;
                    Did(Habit_FakeEdit);
                }
            }
        }
    }

    if (T && !X.bLeaving && !B.HealItem && X.EditSide < 0 && B.Take.Stage == 0 && Now >= B.NextPush && Now - B.LastSeenAt > 1.5f && Now - X.Since > 2.f
        && A.Health + A.Pawn->GetShield() > 110.f && Dist3D(A.Loc, T->Loc) < 1600.0)
    {
        B.NextPush = Now + 1.f;
        if (PieceStands(X.Piece[Facing]) && Chance(0.25 + 0.6 * B.T.Aggression) && Reshape(B, A, X.Cell, Facing, Piece_Arch))
        {
            Stats.Pushes++;
            X.bLeaving = true;
            EndBox(B, Now);
            B.NextBox = Now + 1.5f;
            GoTo(B, T->Loc, 200.0);
            return false;
        }
    }

    if (!X.bLeaving && Now - X.QuietSince > 5.f + (float)B.T.Caution)
    {
        X.bLeaving = true;
        const int Out = B.Move.bGoal ? SideTowards(Centre, B.Move.Goal) : Facing;
        if (PieceStands(X.Piece[Out]))
            Reshape(B, A, X.Cell, Out, Piece_Arch);
        EndBox(B, Now);
        return false;
    }

    if (HabitsInABox(B, A, T, Centre, Facing, Now))
        return B.Box.bActive;
    B.Move.bYaw = false;
    if (X.FromSide >= 0)
    {
        B.Move.bGoal = false;
        const double DX = A.Loc.X - Centre.X, DY = A.Loc.Y - Centre.Y;
        const double Along = DX * SideX[X.FromSide] + DY * SideY[X.FromSide], Aside = DX * SideY[X.FromSide] + DY * SideX[X.FromSide];
        V3 To = Centre;
        if (Along > 290.0 && fabs(Aside) > 45.0)
        {
            To.X += SideX[X.FromSide] * Along;
            To.Y += SideY[X.FromSide] * Along;
        }
        StepTo(A, To, 20.0);
    }
    else if (Dist2D(A.Loc, Centre) > 230.0)
        GoTo(B, Centre, 50.0);
    else
    {
        B.Move.bGoal = false;
        StepTo(A, B.H.StepAt, 25.0);
    }
    return true;
}

static bool StartRamp(FBrain& B, const FAgent& A, const V3& Towards, int Storeys, float Now)
{
    if (!FConfiguration::bBotsBuild || B.bNPC || AllMats(B) < (FConfiguration::OneShot() ? 10.f : 20.f * Storeys) || Now < B.NextRamp)
        return false;
    B.NextRamp = Now + (float)(FConfiguration::OneShot() ? Rnd(18.0, 35.0) : Rnd(4.0, 8.0));
    B.RampLeft = FConfiguration::OneShot() ? 1 : Storeys > 4 ? 4 : Storeys;
    B.RampSide = SideTowards(A.Loc, Towards);
    B.RampCell = CellAt(A.Loc);
    B.RampCell.X += SideX[B.RampSide];
    B.RampCell.Y += SideY[B.RampSide];
    B.bRampPlaced = false;
    B.RampUntil = Now + 2.5f;
    return true;
}

static bool TickRamp(FBrain& B, const FAgent& A, float Now)
{
    if (B.RampLeft <= 0)
        return false;
    if (Now > B.RampUntil)
    {
        B.RampLeft = 0;
        return false;
    }
    if (!B.bRampPlaced)
    {
        if (Now < B.NextBuild)
            return true;
        if (!Build(B, A, B.RampCell, Piece_Ramp, B.RampSide, Now))
        {
            B.RampLeft = 0;
            return false;
        }
        B.bRampWall = Chance(0.4 + B.T.Mechanics * 0.6);
        B.bRampPlaced = true;
    }
    else if (B.bRampWall && Now >= B.NextBuild)
    {
        B.bRampWall = false;
        Build(B, A, B.RampCell, Piece_Wall, B.RampSide, Now);
        if (B.Level > 0 && AllMats(B) > 60.f && Chance(0.25 + 0.5 * B.T.Mechanics))
        {
            Build(B, A, B.RampCell, Piece_Floor, 0, Now);
            Did(Habit_RampFloor);
        }
        if (B.Level == 2 && B.Target && AllMats(B) > 200.f && Chance(0.45 * B.T.Mechanics))
        {
            FCell Beside = B.RampCell;
            const int S = (B.RampSide + (Chance(0.5) ? 1 : 3)) % 4;
            Beside.X += SideX[S];
            Beside.Y += SideY[S];
            if (!SomebodyIn(Beside) && Build(B, A, Beside, Piece_Ramp, B.RampSide, Now))
                Did(Habit_DoubleRamp);
        }
    }
    const V3 Centre = CellCentre(B.RampCell);
    V3 Top = Centre;
    Top.X += SideX[B.RampSide] * 300.0;
    Top.Y += SideY[B.RampSide] * 300.0;
    GoTo(B, Top, 60.0);
    const double Along = (A.Loc.X - Centre.X) * SideX[B.RampSide] + (A.Loc.Y - Centre.Y) * SideY[B.RampSide];
    if (Along > 130.0 && A.Loc.Z - 90.0 > B.RampCell.Z * 384.0 + 170.0)
    {
        B.RampLeft--;
        B.RampCell.X += SideX[B.RampSide];
        B.RampCell.Y += SideY[B.RampSide];
        B.RampCell.Z++;
        B.bRampPlaced = false;
        B.RampUntil = Now + 2.5f;
    }
    return true;
}

static bool StartCrank(FBrain& B, const FAgent& A, const V3& Threat, float Now)
{
    if (!FConfiguration::bBotsBuild || B.bNPC || B.Crank.bActive || Now < B.NextCrank || Now < B.NoWallUntil || AllMats(B) < 120.f)
        return false;
    B.NextCrank = Now + (float)Rnd(5.0, 11.0);
    double Ground = 0.0;
    if (!GroundBelow((AActor*)A.Pawn, A.Loc, 550.0, Ground))
        return false;
    const FCell Here = CellAt(A.Loc);
    const int Face = SideTowards(A.Loc, Threat), Turn = Chance(0.5) ? 1 : 3;
    for (int Side : { (Face + 4 - Turn) % 4, Face, (Face + Turn) % 4 })
    {
        FCell C = Here;
        C.X += SideX[Side];
        C.Y += SideY[Side];
        if (!RoomForRamp(A, C, Side))
            continue;
        B.Crank = FCrank{};
        B.Crank.bActive = true;
        B.Crank.Cell = C;
        B.Crank.Side = Side;
        B.Crank.Turn = Turn;
        B.Crank.Left = FConfiguration::BotCrankStoreys;
        B.Crank.Until = Now + 3.5f;
        B.RampLeft = 0;
        Stats.Cranks++;
        return true;
    }
    return false;
}

static bool TickCrank(FBrain& B, const FAgent& A, float Now)
{
    FCrank& K = B.Crank;
    if (!K.bActive)
        return false;
    auto End = [&]() { K.bActive = false; B.NextBox = (std::min)(B.NextBox, Now); return false; };
    if (Now > K.Until || AllMats(B) < 10.f)
        return End();

    const int Next = (K.Side + K.Turn) % 4;
    FCell Landing = K.Cell;
    Landing.X += SideX[K.Side];
    Landing.Y += SideY[K.Side];
    Landing.Z++;
    if (K.Piece < 5 && Now >= B.NextBuild)
    {
        ABuildingSMActor* Placed = nullptr;
        switch (K.Piece)
        {
        case 0: Placed = Build(B, A, K.Cell, Piece_Ramp, K.Side, Now); break;
        case 1: Placed = Build(B, A, K.Cell, Piece_Wall, K.Side, Now); break;
        case 2: Placed = Build(B, A, Landing, Piece_Floor, 0, Now); break;
        case 3: Placed = Build(B, A, Landing, Piece_Wall, K.Side, Now); break;
        case 4: Placed = Build(B, A, Landing, Piece_Wall, (Next + 2) % 4, Now); break;
        }
        if (!Placed && K.Piece == 0)
            return End();
        K.Piece++;
    }
    if (K.Piece == 0)
        return true;

    const V3 Goal = CellCentre(Landing);
    GoTo(B, Goal, 60.0);
    if (Dist2D(A.Loc, Goal) < 130.0 && fabs(A.Loc.Z - Goal.Z) < 130.0)
    {
        Stats.Storeys++;
        const FAgent* T = AgentOf(B.Target);
        if (--K.Left <= 0 || (T && A.Loc.Z - T->Loc.Z > 600.0))
            return End();
        FCell Up = Landing;
        Up.X += SideX[Next];
        Up.Y += SideY[Next];
        if (!RoomForRamp(A, Up, Next))
            return End();
        K.Cell = Up;
        K.Side = Next;
        K.Piece = 0;
        K.Until = Now + 3.5f;
    }
    return true;
}

static bool WallPlace(ABuildingSMActor* Piece, FCell& Cell, int& Side)
{
    const std::string Name = BotClassName((const UObject*)Piece);
    if (Name.find("PBWA") == std::string::npos || Name.find("Floor") != std::string::npos || Name.find("RoofC") != std::string::npos || Name.find("Stair") != std::string::npos
        || Name.find("Balcony") != std::string::npos)
        return false;
    const V3 At = ToV(((AActor*)Piece)->K2_GetActorLocation());
    const double X = At.X / 512.0, Y = At.Y / 512.0;
    const bool bHalfX = fabs(X - floor(X) - 0.5) < 0.1, bHalfY = fabs(Y - floor(Y) - 0.5) < 0.1;
    if (bHalfX == bHalfY)
        return false;
    Side = bHalfX ? 0 : 1;
    Cell.X = bHalfX ? (int)floor(X) : (int)floor(X + 0.5);
    Cell.Y = bHalfY ? (int)floor(Y) : (int)floor(Y + 0.5);
    Cell.Z = (int)floor(At.Z / 384.0 + 0.5);
    return true;
}

static void TryTake(FBrain& B, const FAgent& A, const FAgent& T, float Now)
{
    if (B.bNPC || FConfiguration::OneShot() || B.Take.Stage != 0 || Now < B.NextTake || B.Break.Get())
        return;
    B.NextTake = Now + 0.4f;
    V3 Eyes = A.Loc;
    Eyes.Z += 40.0;
    const FLook W = LookAlong((AActor*)A.Pawn, Eyes, T.Loc);
    if (!IsSolid(W) || W.Distance > 300.0 || !W.Actor || !W.Actor->IsA(ABuildingSMActor::StaticClass()))
        return;
    auto Piece = (ABuildingSMActor*)W.Actor;
    const bool bBuilt = Piece->bPlayerPlaced;
    if (bBuilt && Piece->HasTeamIndex() && A.PS && A.PS->HasTeamIndex() && (int)Piece->TeamIndex == (int)(uint8)A.PS->TeamIndex)
        return;
    FTake New;
    const bool bWall = bBuilt && AllMats(B) >= 10.f && WallPlace(Piece, New.Cell, New.Side);
    StartBreak(B, A, W.Actor, Now);
    if (!bWall || !B.Break.Get())
        return;
    New.Stage = 1;
    New.Until = Now + 8.f;
    New.Wall = TWeakObjectPtr<ABuildingSMActor>(Piece);
    B.Take = New;
    Stats.Takes++;
}

static void TickTake(FBrain& B, const FAgent& A, float Now)
{
    FTake& W = B.Take;
    if (W.Stage == 0)
        return;
    auto End = [&](float Wait) { W.Stage = 0; B.NextTake = Now + Wait; };
    if (!B.Target || Dist2D(A.Loc, CellCentre(W.Cell)) > 1000.0)
    {
        if (W.Stage == 1)
            B.Break = TWeakObjectPtr<AActor>(-1, 0);
        return End(1.f);
    }
    if (W.Stage == 1)
    {
        if (!PieceStands(W.Wall))
        {
            W.Stage = 2;
            W.Until = Now + 0.6f;
            B.Break = TWeakObjectPtr<AActor>(-1, 0);
            LetGo(B, A);
            B.NextBuild = Now + (float)(B.Level == 2 ? Rnd(0.15, 0.3) : Rnd(0.25, 0.45));
        }
        else if (B.bSees || Now > W.Until || !B.Break.Get())
        {
            B.Break = TWeakObjectPtr<AActor>(-1, 0);
            LetGo(B, A);
            return End(0.5f);
        }
    }
    if (W.Stage == 2)
    {
        if (Now > W.Until)
            return End(0.3f);
        if (Now < B.NextBuild || !Build(B, A, W.Cell, Piece_Wall, W.Side, Now))
            return;
        auto Known = BuiltByBots.find(SlotOf(W.Cell, Piece_Wall, W.Side));
        if (Known == BuiltByBots.end() || Known->second.Owner != (void*)A.Ctrl)
            return End(0.2f);
        Stats.Taken++;
        LogLine("[Wall] '%s' broke a wall and put its own there.", SafeNameOf(A.PS).c_str());
        W.Stage = 3;
        W.Until = Now + (float)(B.Level == 2 ? Rnd(0.08, 0.25) : Rnd(0.2, 0.5));
    }
    else if (W.Stage == 3 && Now >= W.Until)
    {
        if (!Reshape(B, A, W.Cell, W.Side, Chance(0.5) ? Piece_Arch : Piece_Brace))
            return End(0.3f);
        W.Stage = 4;
        W.Until = Now + (float)Rnd(0.7, 1.2);
        AfterEdit(B, Now);
        B.NextEyes = 0.f;
        B.ReactAt = Now + (float)(B.Level == 2 ? Rnd(0.04, 0.12) : Rnd(0.15, 0.35));
        B.bPump = true;
        B.NextPumpRoll = Now + 1.5f;
        B.NextSwap = 0.f;
    }
    else if (W.Stage == 4 && Now >= W.Until)
    {
        Reshape(B, A, W.Cell, W.Side, Piece_Wall);
        End((float)Rnd(0.3, 0.9));
    }
}

static void TickPanic(FBrain& B, const FAgent& A, float Now)
{
    if (B.bNPC || B.Level == 0 || FConfiguration::OneShot() || B.Box.bActive || Now < B.NoWallUntil || Now - B.HurtAt > 5.f || AllMats(B) < 50.f)
        return;
    if (A.Health + A.Pawn->GetShield() >= FConfiguration::BotPanicHealth || CountHeals(A) == 0)
        return;
    B.NextBox = 0.f;
    if (!StartBox(B, A, Now))
        return;
    Stats.Panic++;
    B.Break = TWeakObjectPtr<AActor>(-1, 0);
    B.Take.Stage = 0;
    LetGo(B, A);
    B.NextHeal = (std::max)(B.NextHeal, Now + 0.7f);
}

static void FightFeet(FBrain& B, const FAgent& A, const FAgent& T, double Distance, float Now)
{
    const FItemInfo& I = InfoOf(B.Held);
    double Pref = I.Pref * (1.3 - 0.6 * B.T.Aggression);
    const bool bHurt = !FConfiguration::OneShot() && A.Health + A.Pawn->GetShield() < 70.f && Levels[B.Level].bRetreat && CountHeals(A) > 0;
    if (LooksBusy(T, Now) && A.Health > FConfiguration::FullHealth() * 0.5f)
        Pref *= 0.4;
    if (bHurt || Surrounded(B, A))
        Pref *= 2.0;

    if (!B.bSees)
    {
        GoTo(B, B.LastSeen, 200.0);
        return;
    }
    if (FConfiguration::Leaping() && !B.bNPC && Distance > Pref * 0.7)
    {
        if (Now >= B.StrafeUntil)
        {
            B.StrafeUntil = Now + (float)Rnd(0.45, 1.3);
            B.StrafeSide = Chance(0.7) ? -B.StrafeSide : B.StrafeSide;
            B.StrafeAngle = Distance > Pref * 1.25 ? Rnd(35.0, 65.0) : Rnd(70.0, 110.0);
        }
        B.Move.bYaw = true;
        B.Move.Yaw = WrapYaw(YawTo(A.Loc, T.Loc) + B.StrafeAngle * B.StrafeSide);
        return;
    }
    if (Distance > Pref * 1.25)
    {
        GoTo(B, T.Loc, Pref);
        return;
    }
    if (Now >= B.StrafeUntil)
    {
        B.StrafeUntil = Now + (float)Rnd(0.6, 1.6);
        B.StrafeSide = Chance(0.5) ? 1.0 : -1.0;
        B.StrafeAngle = Distance < Pref * 0.55 ? Rnd(115.0, 150.0) : (B.T.Tactics > 0.6 && Chance(0.5) ? Rnd(40.0, 75.0) : 90.0);
    }
    B.Move.bYaw = true;
    B.Move.Yaw = WrapYaw(YawTo(A.Loc, T.Loc) + B.StrafeAngle * B.StrafeSide);
}

static const UFortItemDefinition* PumpOf(const FAgent& A)
{
    const UFortItemDefinition* Best = nullptr;
    int Rarity = -1;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& I)
    {
        if (I.Kind == EKind::Pump && I.Rarity > Rarity)
        {
            Rarity = I.Rarity;
            Best = Item->ItemEntry.ItemDefinition;
        }
    });
    return Best;
}

static int GPowersUsed = 0, GPadsGiven = 0;

static void TickFight(FBrain& B, const FAgent& A, bool bBoxed, float Now)
{
    const FAgent* T = AgentOf(B.Target);
    if (!T)
        return;
    const double Distance = Dist3D(A.Loc, T->Loc);
    const FLevelProfile& L = Levels[B.Level];

    const bool bCombo = Now < B.ComboUntil;
    auto Want = bCombo ? BestGun(A, Distance, B.Held && InfoOf(B.Held).Kind == EKind::Pump ? B.Held : nullptr) : BestGun(A, Distance);
    const bool bHoldsGun = IsGun(InfoOf(B.Held).Kind) || InfoOf(B.Held).Kind == EKind::Boss;
    if (!B.bNPC)
    {
        const bool bClose = Distance < FConfiguration::CloseRange;
        if (Now >= B.NextPumpRoll)
        {
            B.NextPumpRoll = Now + 3.f;
            B.bPump = Chance(FConfiguration::ClosePumpShare);
        }
        auto Pump = bClose ? PumpOf(A) : nullptr;
        if (Pump)
        {
            auto Other = BestGun(A, Distance, Pump);
            Want = B.bPump || !Other ? Pump : Other;
        }
        const FItemInfo PowerInfo = B.Power ? InfoOf(B.Power) : FItemInfo{};
        const bool bNear = PowerInfo.Pref < 1000.0;
        const std::string PowerName = B.Power ? BotObjectName((const UObject*)B.Power) : std::string();
        const bool bShield = PowerName.find("Grape_") != std::string::npos || PowerName.find("Plum_") != std::string::npos;
        if (B.Power && B.bSees && !B.bFiring && Now >= B.NextPower && Now >= B.ReactAt && (bNear || bShield || Distance > 500.0) && Distance < (std::min)(PowerInfo.Max, 4000.0)
            && (bNear || bShield || !(Pump && B.bPump)) && (!bShield || A.Health + A.Pawn->GetShield() < 140.f) && !(bBoxed && bShield))
        {
            B.PowerUntil = Now + 3.5f;
            B.NextPower = Now + (float)Rnd(11.0, 18.0);
            GPowersUsed++;
        }
        if (Now < B.PowerUntil && B.Power && FindInBag(BagOf(A), B.Power))
        {
            Want = B.Power;
            if (B.Held != B.Power && !B.bFiring)
                B.NextSwap = 0.f;
        }
    }
    if (!B.bNPC && Want && Want != B.Held && !(B.bFiring && InfoOf(B.Held).Kind == EKind::Boss) && (Now >= B.NextSwap || !bHoldsGun))
    {
        B.NextSwap = Now + L.SwapDelay;
        Equip(B, A, Want);
        B.NextShot = Now + 0.15f + 0.3f * (float)(1.0 - B.T.Mechanics);
    }

    V3 Chest = B.bSees ? T->Loc : B.LastSeen;
    const bool bSniper = !B.bNPC && InfoOf(B.Held).Kind == EKind::Sniper;
    if (bSniper && B.bSees && T->Pawn->HasCharacterMovement() && T->Pawn->CharacterMovement && T->Pawn->CharacterMovement->HasVelocity())
    {
        const V3 Going = ToV(T->Pawn->CharacterMovement->Velocity);
        const double Time = Distance / FConfiguration::SniperBulletSpeed * (B.Level == 2 ? 1.0 : B.Level == 1 ? 0.7 : 0.3);
        Chest.X += Going.X * Time;
        Chest.Y += Going.Y * Time;
    }
    Scope(B, A, bSniper && B.bSees && Distance > 900.0 && B.ReloadUntil <= 0.f && Now > B.NextShot - 0.5f && Now > B.ReactAt - 0.4f);
    const bool bBody = AimsAtTheBody(B, T->bHuman, Now);
    if (bBody)
    {
        Chest.Z -= bSniper ? 5.0 : 15.0 + (std::min)(60.0, Distance * 0.015) + (Now < B.H.BodyUntil ? B.H.BodyDrop * 0.5 : 0.0);
        if (B.bSees && T->bInAir && T->Pawn->HasCharacterMovement() && T->Pawn->CharacterMovement && T->Pawn->CharacterMovement->HasVelocity())
            Chest.Z += (std::max)(-60.0, (std::min)(0.0, ToV(T->Pawn->CharacterMovement->Velocity).Z * 0.05));
    }
    else
        Chest.Z += FConfiguration::bHeadsOnly ? 62.0 : 30.0;
    const bool bAbove = bBody && A.Loc.Z - T->Loc.Z > 150.0 && A.Loc.Z - T->Loc.Z > Dist2D(A.Loc, T->Loc) * 1.8;
    B.bWarn = FConfiguration::OneShot() && !B.bNPC && T->bHuman && Distance < FConfiguration::OneShotInHisFace
           && (bAbove || (Now < B.ReactAt && Now - B.TargetSince > 0.2f + 0.3f * (float)(1.0 - B.T.Mechanics)));
    auto InHand = BotIsHoldingAWeapon(A.Pawn) ? (AFortWeapon*)A.Pawn->CurrentWeapon : nullptr;
    if (B.bNPC || !B.Held || (InHand && InHand->HasWeaponData() && (void*)InHand->WeaponData == (void*)B.Held))
        B.WrongSince = -1.f;
    else if (B.WrongSince < 0.f)
        B.WrongSince = Now;
    else if (Now - B.WrongSince > 0.8f)
    {
        B.WrongSince = -1.f;
        B.Held = nullptr;
        B.NextSwap = 0.f;
        static int Said = 0;
        if (++Said <= 10)
            LogLine("[Idle] '%s' did not have its gun in hand: taken again.", SafeNameOf(A.PS).c_str());
    }
    AimAt(B, A, Chest, B.bSees && !bBody && !bSniper && !FConfiguration::bHeadsOnly ? T->Pawn : nullptr, bBody, Now);
    Shoot(B, A, *T, Distance, Now);

    if (!B.bSees && !B.HealItem && Now - B.LastSeenAt > 0.5f && Distance < 750.0 && A.Health + A.Pawn->GetShield() > 70.f)
        TryTake(B, A, *T, Now);
    if (bBoxed || B.RampLeft > 0 || B.Crank.bActive)
        return;

    FightFeet(B, A, *T, Distance, Now);
    if (!B.bNPC)
        LeapInAFight(B, A, *T, Distance, Now);
    if (!B.bNPC)
        HabitsInAFight(B, A, *T, Distance, Now);

    Crouch(B, A, L.bCrouch && B.bSees && Distance > 1800.0 && B.bFiring);

    if (B.bNPC || Now < B.NextBuild)
        return;

    if (B.Level > 0 && !FConfiguration::OneShot() && Distance > 350.0 && Distance < 2600.0 && Now >= B.NextCrank && B.Take.Stage == 0)
    {
        const bool bAbove = T->Loc.Z - A.Loc.Z > 150.0;
        if (!Chance((bAbove ? 0.75 : 0.35) * (0.4 + 0.6 * B.T.Build) * (0.5 + 0.5 * B.T.Mechanics)))
            B.NextCrank = Now + 2.5f;
        else if (StartCrank(B, A, T->Loc, Now))
            return;
    }

    if (Distance < 1300.0 && Now >= B.NextBox && !FConfiguration::OneShot())
    {
        if (Chance(L.BoxClose * (0.4 + 0.6 * B.T.Build)))
            StartBox(B, A, Now);
        else
            B.NextBox = Now + 2.5f;
    }
    else if (Distance > 1200.0 && Distance < 4500.0 && Now >= B.NextRamp && Now - B.TargetSince > 0.4f)
    {
        const bool bHigher = T->Loc.Z - A.Loc.Z > 250.0;
        if (Chance(L.Ramp * (0.4 + 0.6 * B.T.Build)))
            StartRamp(B, A, T->Loc, bHigher || B.T.Build > 0.75 ? 2 + rand() % 3 : 1 + rand() % 2, Now);
        else
            B.NextRamp = Now + 3.f;
    }
}

static std::map<void*, int> HuntersOf;

static bool PlanLoot(FBrain& B, const FAgent& A, float Now)
{
    const int Guns = CountGuns(A), Heals = CountHeals(A);
    const bool bReady = Guns >= 3 && Heals >= 2;
    const double Reach = Guns == 0 ? 25000.0 : (bReady ? 2500.0 : 11000.0);
    if (Guns > 0 && B.LandedAt > 0.f && Now - B.LandedAt > 180.f && !bReady && Chance(0.4))
        return false;

    double Best = 1e18;
    AFortPickupAthena* Item = nullptr;
    ABuildingContainer* Chest = nullptr;
    V3 Where;
    for (auto& L : LootOnMap)
    {
        const double D = Dist2D(A.Loc, L.Loc) + fabs(A.Loc.Z - L.Loc.Z) * 2.0;
        if (D > Reach || D >= Best * 4.0)
            continue;
        const double Want = WantItem(A, L.Def);
        if (Want <= 0.0 || D / Want >= Best)
            continue;
        auto P = L.Pickup.Get();
        if (!P || P->bPickedUp || Claimed((void*)P, (void*)A.Ctrl, Now) || Skipped(B, (void*)P, Now))
            continue;
        Best = D / Want;
        Item = P;
        Chest = nullptr;
        Where = L.Loc;
    }
    if (!bReady)
    {
        for (auto& C : ChestsOnMap)
        {
            if (C.bAmmo)
                continue;
            const double D = (Dist2D(A.Loc, C.Loc) + fabs(A.Loc.Z - C.Loc.Z) * 2.0) / (Guns == 0 ? 1.6 : 1.1);
            if (D > Reach || D >= Best)
                continue;
            auto P = C.Chest.Get();
            if (!P || P->bAlreadySearched || Claimed((void*)P, (void*)A.Ctrl, Now) || Skipped(B, (void*)P, Now))
                continue;
            Best = D;
            Chest = P;
            Item = nullptr;
            Where = C.Loc;
        }
    }
    if (!Item && !Chest)
        return false;
    void* Thing = Item ? (void*)Item : (void*)Chest;
    const bool bSame = (Item && B.LootItem.Get() == Item) || (Chest && B.LootChest.Get() == Chest);
    B.LootItem = Item ? TWeakObjectPtr<AFortPickupAthena>(Item) : TWeakObjectPtr<AFortPickupAthena>(-1, 0);
    B.LootChest = Chest ? TWeakObjectPtr<ABuildingContainer>(Chest) : TWeakObjectPtr<ABuildingContainer>(-1, 0);
    if (!bSame)
    {
        B.LootSince = Now;
        B.OpenAt = 0.f;
    }
    Claims[Thing] = { (void*)A.Ctrl, Now + 8.f };
    GoTo(B, Where, Item ? 110.0 : 150.0);
    B.Task = 3;
    return true;
}

static void TickLoot(FBrain& B, const FAgent& A, float Now)
{
    if (B.Task != 3)
        return;
    auto Item = B.LootItem.Get();
    auto Chest = B.LootChest.Get();
    if (!Item && !Chest)
    {
        B.NextPlan = 0.f;
        return;
    }
    const V3 At = ToV(Item ? Item->K2_GetActorLocation() : Chest->K2_GetActorLocation());
    const double Flat = Dist2D(A.Loc, At), High = fabs(A.Loc.Z - At.Z);

    if (B.Move.bGaveUp || Now - B.LootSince > 40.f || (Flat < 130.0 && High > 260.0 && Now - B.LootSince > 6.f))
    {
        B.Skip[Item ? (void*)Item : (void*)Chest] = Now + 90.f;
        B.Move.bGaveUp = false;
        B.LootItem = TWeakObjectPtr<AFortPickupAthena>(-1, 0);
        B.LootChest = TWeakObjectPtr<ABuildingContainer>(-1, 0);
        B.Task = 0;
        B.NextPlan = 0.f;
        return;
    }
    if (Item && Flat < 200.0 && High < 260.0)
    {
        PickUp(B, A, Item);
        B.LootItem = TWeakObjectPtr<AFortPickupAthena>(-1, 0);
        B.NextPlan = Now + 0.3f;
        B.Task = 0;
    }
    else if (Chest && Flat < 230.0 && High < 260.0)
    {
        B.Move.bGoal = false;
        FaceYaw(A, YawTo(A.Loc, At));
        if (B.OpenAt <= 0.f)
            B.OpenAt = Now + 1.1f;
        else if (Now >= B.OpenAt)
        {
            if (!Chest->bAlreadySearched && UFortLootPackage::SpawnLootHook(Chest))
            {
                Stats.Chests++;
                NextLootScan = (std::min)(NextLootScan, Now + 0.7f);
                if (Stats.Chests <= 8)
                    LogLine("[Loot] '%s' opened a chest.", SafeNameOf(A.PS).c_str());
            }
            B.LootChest = TWeakObjectPtr<ABuildingContainer>(-1, 0);
            B.OpenAt = 0.f;
            B.Task = 0;
            B.NextPlan = Now + 1.f;
        }
    }
}

static void FillUp(FBrain& B, const FAgent& A, float Now, bool bAtOnce = false)
{
    if (!bAtOnce && (!FConfiguration::bBotsFillUp || Now < B.NextFill))
        return;
    if (!bAtOnce && B.NextFill <= 0.f)
    {
        B.NextFill = Now + (float)Rnd(45.0, 80.0);
        return;
    }
    B.NextFill = Now + (float)Rnd(20.0, 35.0);
    for (auto& P : Agents)
        if (!bAtOnce && P.bHuman && Dist3D(P.Loc, A.Loc) < 6000.0)
            return;
    auto Bag = BagOf(A);
    if (!Bag)
        return;
    if (FConfiguration::OneShot())
    {
        OneShotKit(B, A, Now);
        return;
    }
    const int Guns = FConfiguration::Arsenal() ? 99 : CountGuns(A), Heals = CountHeals(A);
    static const wchar_t* Close[] = { L"WID_Shotgun_Standard_Athena_UC_Ore_T03", L"WID_Shotgun_Standard_Athena_VR_Ore_T03", L"WID_Pistol_AutoHeavyPDW_Athena_UC_Ore_T03", L"WID_Pistol_AutoHeavyPDW_Athena_R_Ore_T03" };
    static const wchar_t* Mid[] = { L"WID_Assault_Auto_Athena_UC_Ore_T03", L"WID_Assault_Auto_Athena_R_Ore_T03", L"WID_Assault_AutoHigh_Athena_VR_Ore_T03", L"WID_Pistol_SemiAuto_Athena_R_Ore_T03" };
    const wchar_t* Name = L"";
    const UFortItemDefinition *Heal = nullptr, *Any = nullptr;
    int Count = 1;
    if (Guns < 2 || (Guns < 3 && Heals >= 2))
    {
        bool bClose = false;
        ForEachItem(A, [&](UFortWorldItem*, const FItemInfo& I) { bClose |= I.Kind == EKind::Pump || I.Kind == EKind::SMG; });
        const int Roll = rand() % 100;
        Any = bClose ? (Roll < 65 ? LateGame::Draw(EArm::Assault, nullptr, true) : LateGame::DrawThird(nullptr, true)).Item
                     : LateGame::Draw(bAtOnce || Roll < 60 ? EArm::Shotgun : EArm::SMG, nullptr, true).Item;
        if (!Any)
            Name = bClose ? Mid[rand() % 4] : Close[rand() % (bAtOnce ? 2 : 4)];
    }
    else if (Heals < 2)
    {
        const auto Some = LateGame::GetHeal();
        Heal = Some.Item;
        Count = bAtOnce ? (int)Some.Count : (std::max)(1, (int)Some.Count / 2);
    }
    else
        return;
    std::wstring Path(Name);
    if (Path.rfind(L"WID_", 0) == 0)
        Path = L"/Game/Athena/Items/Weapons/" + Path + L"." + Path;
    const UFortItemDefinition* Def = Heal ? Heal : Any ? Any : Path.empty() ? nullptr : FindItemDefByName(Path.c_str());
    if (!Def || WantItem(A, Def) <= 0.0)
        return;
    int Clip = 0;
    if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
        if (auto GunStats = AFortInventory::GetStats(Gun))
            Clip = GunStats->ClipSize;
    if (auto Same = FindInBag(Bag, Def))
    {
        int32 Total = Same->ItemEntry.Count + Count;
        Same->ItemEntry.Count = Total;
        Bag->Update(&Same->ItemEntry);
    }
    else
        Bag->GiveItem(Def, Count, Clip);
    Stats.Filled++;
}

static void PlanNext(FBrain& B, const FAgent& A, AFortGameMode* GameMode, float Now)
{
    if (Now < B.NextPlan)
        return;
    B.NextPlan = Now + (float)Rnd(2.0, 3.0);
    if (B.Task == 3 && (B.LootItem.Get() || B.LootChest.Get()) && B.OpenAt > 0.f)
        return;

    FVector CentreF{};
    float Radius = 0.f;
    const bool bZone = FConfiguration::bBotsFleeTheStorm && GetSafeZoneCircle(GameMode, CentreF, Radius);
    const V3 Centre = ToV(CentreF);
    const bool bInStorm = BotCombatIsOpen() && A.Pawn->HasbIsInsideSafeZone() && !A.Pawn->bIsInsideSafeZone;
    if (bZone)
    {
        const double Out = Dist2D(A.Loc, Centre) - Radius * 0.8;
        bool bGo = bInStorm;
        if (!bGo && Out > 0.0)
        {
            auto Ring = GameMode->SafeZoneIndicator;
            const float Left = Ring && Ring->HasSafeZoneFinishShrinkTime() ? (float)Ring->SafeZoneFinishShrinkTime - Now : 0.f;
            bGo = Left < Out / 400.0 + 25.0 + 40.0 * B.T.Caution;
        }
        if (bGo)
        {
            const uint32 Seed = BotPersonalSeed((void*)A.Pawn);
            const double Spread = 0.15 + (Seed % 50) / 100.0;
            GoTo(B, Ahead(Centre, (double)(Seed % 360), Radius * Spread), 400.0);
            B.Task = 1;
            return;
        }
    }

    if (B.Task == 4 && B.Farm.Get() && Now < B.FarmUntil)
        return;
    const float Mats = FConfiguration::Leaping() ? 10000.f : AllMats(B);
    if (CountGuns(A) > 0 && (Mats < 150.f ? Chance(0.85) : Mats < Levels[B.Level].MatsWanted && Chance(0.45)) && PlanFarm(B, A, 2600.0, Now))
        return;

    const int Guns = CountGuns(A);
    if (Guns > 0 && BotCombatIsOpen() && !(Guns < 2 && !FConfiguration::OneGunOnly() && B.LandedAt > 0.f && Now - B.LandedAt < 60.f) && Chance(0.25 + 0.6 * B.T.Aggression))
    {
        const FAgent* Best = nullptr;
        double BestD = 8000.0 + 12000.0 * B.T.Aggression;
        for (auto& T : Agents)
        {
            if (!T.bHuman || T.bInAir || !WouldFight(B, A, T) || HuntersOf[(void*)T.Pawn] >= FConfiguration::MaxHuntersPerPlayer)
                continue;
            const double D = Dist2D(A.Loc, T.Loc);
            if (D < BestD)
            {
                BestD = D;
                Best = &T;
            }
        }
        if (Best)
        {
            HuntersOf[(void*)Best->Pawn]++;
            B.Prey = (void*)Best->Pawn;
            V3 Near = Ahead(Best->Loc, Rnd(0.0, 360.0), Rnd(500.0, 2500.0));
            GoTo(B, Near, 300.0);
            B.Task = 2;
            return;
        }
    }

    if (PlanLoot(B, A, Now))
        return;

    if (Mats < Levels[B.Level].MatsWanted && PlanFarm(B, A, 2600.0, Now))
        return;

    if (B.Task == 0 && B.Move.bGoal && !B.Move.bGaveUp && Dist2D(A.Loc, B.Move.Goal) > 400.0)
        return;
    B.Move.bGaveUp = false;
    double Yaw = Rnd(0.0, 360.0);
    if (bZone && Chance(0.6))
        Yaw = YawTo(A.Loc, Centre) + Rnd(-60.0, 60.0);
    GoTo(B, Ahead(A.Loc, Yaw, Rnd(3000.0, 8000.0)), 300.0);
    B.Task = 0;
}

static void TickEars(FBrain& B, const FAgent& A, float Now)
{
    if (B.Target || Now < B.NextNoise)
        return;
    for (auto& N : Noises)
    {
        const FAgent* From = AgentOf(N.Source);
        if (N.Source == (void*)A.Pawn || !From || !WouldFight(B, A, *From) || Dist3D(A.Loc, N.At) > N.Radius)
            continue;
        B.NextNoise = Now + (float)Rnd(4.0, 9.0);
        const bool bArmed = CountGuns(A) > 0;
        if (bArmed && N.bShot && Chance(B.T.Aggression * 0.8))
        {
            GoTo(B, Ahead(N.At, Rnd(0.0, 360.0), Rnd(200.0, 900.0)), 300.0);
            B.Task = 2;
            B.NextPlan = Now + 5.f;
        }
        else if (N.bShot && Chance(B.T.Caution * B.T.Build * 0.5))
            WallTowards(B, A, N.At, Now);
        else
        {
            FaceYaw(A, YawTo(A.Loc, N.At));
            B.NextSearch = 0.f;
        }
        return;
    }
}

static const UObject* RandomEmote()
{
    static std::vector<const UObject*> Emotes;
    static bool bLooked = false;
    if (!bLooked)
    {
        bLooked = true;
        for (const wchar_t* Id : { L"EID_DanceMoves", L"EID_Floss", L"EID_TakeTheL", L"EID_Hype", L"EID_Fresh", L"EID_ElectroShuffle", L"EID_Laugh", L"EID_Dab", L"EID_BestMates", L"EID_Robot" })
        {
            const std::wstring Name(Id);
            auto Emote = FindObject((L"/Game/Athena/Items/Cosmetics/Dances/" + Name + L"." + Name).c_str(), UObject::StaticClass());
            if (Emote)
                Emotes.push_back(Emote);
        }
        LogLine("[Emote] %zu dances ready.", Emotes.size());
    }
    return Emotes.empty() ? nullptr : Emotes[(size_t)rand() % Emotes.size()];
}

static void SetDancing(FBrain& B, const FAgent& A, bool bDance)
{
    if (B.bEmoting == bDance)
        return;
    B.bEmoting = bDance;
    if (bDance)
        CallWithObject((UObject*)A.Ctrl, "PlayEmote", RandomEmote());
    else
        CallWithObject((UObject*)A.Ctrl, "StopEmote", nullptr);
}

static void TickWarmup(FBrain& B, const FAgent& A, float Now)
{
    enum { Harvest, Sprint, Dance, Run, Rest };
    if (B.Activity < 0)
        B.Home = A.Loc;
    if (bBusDeparted)
    {
        LetGo(B, A);
        SetDancing(B, A, false);
        B.Move.bGoal = false;
        return;
    }
    if (Now >= B.ActivityUntil)
    {
        LetGo(B, A);
        SetDancing(B, A, false);
        const int R = rand() % 100;
        B.Activity = R < 30 ? Harvest : R < 54 ? Sprint : R < 79 ? Dance : R < 95 ? Run : Rest;
        B.ActivityUntil = Now + (float)Rnd(6.0, 16.0);
        B.Move.bGoal = false;
        if (B.Activity == Harvest)
            if (auto Axe = PickaxeOf(A))
                Equip(B, A, Axe);
        if (B.Activity == Dance)
            SetDancing(B, A, true);
    }
    if (B.Activity == Sprint || B.Activity == Run || B.Activity == Harvest)
    {
        if (!B.Move.bGoal || B.Move.bGaveUp || Dist2D(A.Loc, B.Move.Goal) < 200.0)
        {
            B.Move.bGaveUp = false;
            GoTo(B, Ahead(B.Home, Rnd(0.0, 360.0), Rnd(400.0, 2200.0)), 150.0);
        }
        SetBotSpeed(A, B.Activity == Sprint ? FConfiguration::BotSprintSpeed : FConfiguration::BotRunSpeed);
        Steer(B, A, Now, true);
    }
    if (B.Activity == Harvest && Now >= B.NextSwing)
    {
        B.NextSwing = Now + 0.7f;
        LetGo(B, A);
        A.Pawn->PawnStartFire(0);
        B.bFiring = true;
    }
}

static std::map<void*, V3> LandingSpots;

static AActor* TheBus(AFortGameStateAthena* GameState)
{
    if (GameState->HasAircrafts() && GameState->Aircrafts.Num() > 0 && GameState->Aircrafts[0])
        return (AActor*)GameState->Aircrafts[0];
    if (GameState->HasAircraft() && GameState->Aircraft)
        return (AActor*)GameState->Aircraft;
    return nullptr;
}

static std::vector<V3> SpotsTaken;

static double RoomAround(const V3& At)
{
    double Room = 1e9;
    for (auto& S : SpotsTaken)
        Room = (std::min)(Room, Dist2D(At, S));
    return Room;
}

static V3 ChooseLanding(const V3& Rough)
{
    const FChestEntry* Best = nullptr;
    double BestScore = 1e18;
    for (auto& C : ChestsOnMap)
    {
        if (C.bAmmo || C.Loc.Z > 9000.0)
            continue;
        const double Missing = FConfiguration::BotLandingGap - RoomAround(C.Loc);
        const double Score = Dist2D(C.Loc, Rough) + (Missing > 0.0 ? Missing * 6.0 : 0.0);
        if (Score < BestScore)
        {
            BestScore = Score;
            Best = &C;
        }
    }
    const V3 Spot = Best ? Ahead(Best->Loc, Rnd(0.0, 360.0), Rnd(100.0, 500.0)) : Rough;
    SpotsTaken.push_back(Spot);
    return Spot;
}

static V3 ChooseLateLanding(AActor* Self, const V3& Centre, double Radius)
{
    V3 Best = Centre;
    double BestRoom = -1.0;
    for (int Try = 0; Try < 60; Try++)
    {
        V3 At = Ahead(Centre, Rnd(0.0, 360.0), Radius * sqrt(Rnd(0.0, 1.0)));
        const double Room = (std::min)(RoomAround(At), 1e8);
        if (Room <= BestRoom)
            continue;
        const FChestEntry* Near = nullptr;
        double NearD = 7000.0;
        for (auto& C : ChestsOnMap)
        {
            const double D = Dist2D(C.Loc, At);
            if (D < NearD)
            {
                NearD = D;
                Near = &C;
            }
        }
        if (!Near)
            continue;
        V3 High = At;
        High.Z = 16000.0;
        double Ground = 0.0;
        if (!GroundBelow(Self, High, 24000.0, Ground) || fabs(Ground - Near->Loc.Z) > 2500.0)
            continue;
        At.Z = Ground;
        BestRoom = Room;
        Best = At;
    }
    if (BestRoom < 0.0)
        return ChooseLanding(Ahead(Centre, Rnd(0.0, 360.0), Radius * sqrt(Rnd(0.0, 1.0))));
    SpotsTaken.push_back(Best);
    return Best;
}

static void ReportSpots()
{
    double Sum = 0.0, Least = 1e18;
    for (size_t i = 0; i < SpotsTaken.size(); i++)
    {
        double Room = 1e18;
        for (size_t j = 0; j < SpotsTaken.size(); j++)
            if (i != j)
                Room = (std::min)(Room, Dist2D(SpotsTaken[i], SpotsTaken[j]));
        Sum += Room;
        Least = (std::min)(Least, Room);
    }
    LogLine("[Drop] %zu bots have a landing spot; the nearest neighbour is %.0f m away on average, %.0f m at least.", SpotsTaken.size(), Sum / SpotsTaken.size() / 100.0, Least / 100.0);
}

static bool LateGameCircle(V3& Centre, double& Radius)
{
    FVector Ring{};
    float Wide = 0.f;
    if (InfiniteCircle(Ring, Wide))
    {
        Centre = ToV(Ring);
        Radius = Wide;
        return true;
    }
    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!FConfiguration::bLateGame || !GameMode)
        return false;
    if (AFortGameMode::SafeZoneLoc.X != 0 || AFortGameMode::SafeZoneLoc.Y != 0)
        Centre = ToV(AFortGameMode::SafeZoneLoc);
    else if (GameMode->HasSafeZoneLocations() && GameMode->SafeZoneLocations.Num() > FConfiguration::LateGameZone)
        Centre = ToV(GameMode->SafeZoneLocations.Get(FConfiguration::LateGameZone, FVector::Size()));
    else
        return false;
    FVector Now{};
    float Size = 0.f;
    Radius = GetSafeZoneCircle(GameMode, Now, Size) && Size > 2000.f && Size < 100000.f ? Size * 0.92 : 20000.0;
    return true;
}

static V3 InfiniteLanding(AActor* Self);

static bool TimeToJump(UWorld* World, AFortGameStateAthena* GameState, AFortPlayerPawnAthena* Pawn, const FVector& Rough, FVector& OutFrom)
{
    const float Now = (float)UGameplayStatics::GetTimeSeconds(World);
    if (ChestsOnMap.empty())
        ScanLoot(World, Now);
    auto Spot = LandingSpots.find((void*)Pawn);
    if (Spot == LandingSpots.end())
    {
        V3 Aim = ToV(Rough), Centre;
        double Radius = 0.0;
        const bool bLate = LateGameCircle(Centre, Radius);
        Spot = LandingSpots.emplace((void*)Pawn, InfiniteZone(false) ? InfiniteLanding((AActor*)Pawn) : bLate ? ChooseLateLanding((AActor*)Pawn, Centre, Radius) : ChooseLanding(Aim)).first;
        if (SpotsTaken.size() % 30 == 0 && !SpotsTaken.empty() && !InfiniteZone(false))
            ReportSpots();
        static int Said = 0;
        if (bLate && ++Said <= 3)
            LogLine("[Late] A bot lands at X=%.0f Y=%.0f, %.0f from the middle of the zone.", Spot->second.X, Spot->second.Y, Dist2D(Spot->second, Centre));
    }

    auto Bus = FConfiguration::bLateGame ? nullptr : TheBus(GameState);
    if (!Bus)
    {
        FVector Above = ToF(Spot->second);
        Above.Z = InfiniteZone(false) ? (std::max)((double)Above.Z, -4000.0) + FConfiguration::InfiniteRespawnHeight : 15500.0;
        OutFrom = Above;
        return true;
    }

    struct FNearest { double Distance = 1e18; float At = 0.f; int Further = 0; };
    static std::map<void*, FNearest> Nearest;
    static float SinceBus = -1.f;
    if (SinceBus < 0.f)
        SinceBus = Now;

    auto Plane = (AFortAthenaAircraft*)Bus;
    const float Opens = Plane->HasDropStartTime() ? (float)Plane->DropStartTime : 0.f;
    const float Closes = Plane->HasDropEndTime() ? (float)Plane->DropEndTime : 0.f;
    if (Opens > 0.f && Now < Opens + 0.5f && Now - SinceBus < 60.f)
        return false;

    const V3 BusAt = ToV(Bus->K2_GetActorLocation());
    FNearest& N = Nearest[(void*)Pawn];
    const double D = Dist2D(BusAt, Spot->second);
    if (Now - N.At >= 0.2f)
    {
        N.At = Now;
        if (D < N.Distance)
        {
            N.Distance = D;
            N.Further = 0;
        }
        else
            N.Further++;
    }
    const bool bLast = (Closes > Opens && Closes > 0.f && Now > Closes - 1.5f) || Now - SinceBus > 90.f;
    if (N.Further < 2 && D > 1500.0 && !bLast)
        return false;

    V3 From = Ahead(BusAt, Rnd(0.0, 360.0), Rnd(100.0, 500.0));
    From.Z -= 500.0;
    FVector Out = ToF(From);
    OutFrom = Out;
    return true;
}

static void TickAir(FBrain& B, const FAgent& A, float Now)
{
    LetGo(B, A);
    if (!A.Pawn->HasCharacterMovement() || !A.Pawn->CharacterMovement || !A.Pawn->CharacterMovement->HasVelocity())
        return;
    auto Spot = LandingSpots.find((void*)A.Pawn);
    const V3 Goal = Spot != LandingSpots.end() ? Spot->second : A.Loc;

    static std::map<void*, std::pair<float, double>> GroundZ;
    auto& Ground = GroundZ[(void*)A.Pawn];
    if (Now >= Ground.first)
    {
        Ground.first = Now + 0.3f;
        double Z = 0.0;
        Ground.second = GroundBelow((AActor*)A.Pawn, A.Loc, 40000.0, Z) ? Z : (std::min)(Goal.Z, A.Loc.Z - 100.0);
    }
    const double High = A.Loc.Z - 90.0 - Ground.second;
    const double Flat = Dist2D(A.Loc, Goal);
    const bool bOpen = A.Pawn->HasbIsParachuteOpen() && A.Pawn->bIsParachuteOpen;
    FBotGlide& Glide = BotGlides[(void*)A.Pawn];
    if (!bOpen && Glide.OpenTime < 0.f && High < 7000.0 && !PendingParachuteOpen.count((void*)A.Pawn))
        PendingParachuteOpen[(void*)A.Pawn] = Now;

    const double Across = bOpen ? 1500.0 : 2300.0;
    double Down = Flat > 300.0 ? A.Loc.Z - Goal.Z > 0.0 ? (A.Loc.Z - Goal.Z) / (Flat / Across) : 500.0 : 3000.0;
    const double Fastest = High > 9500.0 ? 3000.0 : (High > 3500.0 ? 700.0 + 2300.0 * (High - 3500.0) / 6000.0 : 700.0);
    Down = (std::max)(450.0, (std::min)(Down, bOpen ? (std::min)(Fastest, 900.0) : Fastest));

    V3 V = Flat > 80.0 ? Ahead(V3{}, YawTo(A.Loc, Goal), (std::min)(Across, Flat * 2.0)) : V3{};
    V.Z = -Down;
    FVector Velocity = ToF(V);
    A.Pawn->CharacterMovement->Velocity = Velocity;
    if (Flat > 80.0)
        FaceYaw(A, YawTo(A.Loc, Goal));
}

static void PrepareController(FBrain& B, const FAgent& A, float Now)
{
    if (Now < B.NextPrepare)
        return;
    B.NextPrepare = Now + 2.f;
    auto AI = (::AAIController*)A.Ctrl;
    bool bStopped = false;
    if (AI->HasBrainComponent() && AI->BrainComponent)
    {
        auto Running = AI->BrainComponent->GetFunction("IsRunning");
        auto Stop = AI->BrainComponent->GetFunction("StopLogic");
        if (Stop && (!B.bPrepared || (Running && AI->BrainComponent->Call<bool>(Running))))
        {
            FString Reason(L"Stark");
            AI->BrainComponent->Call<void>(Stop, Reason);
            bStopped = true;
        }
    }
    if (B.bPrepared && !bStopped)
        return;
    if (B.bPrepared)
        Stats.Restarts++;
    B.bPrepared = true;
    SilenceNativeSenses(AI);
    InvokeNoArgs((UObject*)AI, "ResetIgnoreMoveInput");
    InvokeNoArgs((UObject*)AI, "StopMovement");
}

static bool StartsWithPower() { return !FConfiguration::OneGunOnly() && (FConfiguration::StartPower == 2 || (FConfiguration::StartPower == 1 && FConfiguration::bLateGame)); }
static const UFortItemDefinition* PickPower(void* Player, void* Pawn);
static void GivePower(AFortInventory* Bag, const UFortItemDefinition* Def, int Count = 1);
static const UFortItemDefinition* FloorPad(bool bViolet);

static void NoteIdle(FBrain& B, const FAgent& A, float Now);

static void TickBrain(FBrain& B, const FAgent& A, AFortGameMode* GameMode, float Now)
{
    PrepareController(B, A, Now);
    if (B.bUnpredictable && Now >= B.NextStyle)
    {
        B.NextStyle = Now + (float)Rnd(15.0, 40.0);
        B.Style = rand() % Style_Unpredictable;
        ApplyStyle(B);
    }

    if (!BotHasLanded((void*)A.Pawn))
    {
        if (GlidingBots.find((void*)A.Pawn) != GlidingBots.end())
            TickAir(B, A, Now);
        else
            TickWarmup(B, A, Now);
        return;
    }

    if (B.LandedAt < 0.f)
    {
        B.LandedAt = Now;
        B.NextPlan = 0.f;
        B.Move = FMove{};
        B.Held = nullptr;
        B.LastTotal = -1.f;
        LandingSpots.erase((void*)A.Pawn);
        auto Bag = StartsWithPower() && Chance(FConfiguration::StartPowerChance) ? BagOf(A) : nullptr;
        B.Power = Bag ? PickPower(nullptr, nullptr) : nullptr;
        if (B.Power)
        {
            GivePower(Bag, B.Power);
            B.NextPower = Now + (float)Rnd(2.0, 12.0);
        }
        auto Pads = StartsWithPower() && Chance(FConfiguration::StartPadsChance) ? BagOf(A) : nullptr;
        if (Pads)
        {
            GivePower(Pads, FloorPad(false), FConfiguration::StartPadsBlue);
            GivePower(Pads, FloorPad(true), FConfiguration::StartPadsViolet);
            GPadsGiven++;
        }
    }

    if (A.Pawn->HasCharacterMovement() && A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasMovementMode() && A.Pawn->CharacterMovement->MovementMode == 0)
    {
        uint8 Walking = 1, Custom = 0;
        A.Pawn->CharacterMovement->SetMovementMode(Walking, Custom);
    }

    const FLevelProfile& L = Levels[B.Level];

    TickPain(B, A, Now);
    TickGuard(B, A, Now);
    NoteIdle(B, A, Now);

    if (Now < B.EmoteUntil && !B.Target)
    {
        SetDancing(B, A, true);
        B.H.StillSince = 0.f;
        return;
    }
    SetDancing(B, A, false);

    const bool bArmed = CountGuns(A) > 0;
    const bool bOpen = BotCombatIsOpen() && FConfiguration::bBotCombatEnabled;
    if (FConfiguration::OneShot() && !B.bLateKit && !B.bNPC)
    {
        B.bLateKit = true;
        OneShotKit(B, A, Now);
        for (int m = 0; m < 3; m++)
            B.Mat[m] = (float)FConfiguration::OneShotMaterials[m];
    }
    if (FConfiguration::bLateGame && !B.bLateKit && !B.bNPC)
    {
        B.bLateKit = true;
        for (int i = 0; i < 5; i++)
            FillUp(B, A, Now, true);
        for (float& M : B.Mat)
            M = (std::max)(M, FConfiguration::LateGameBotMaterials);
        A.Pawn->SetShield(100.f);
    }
    if (FConfiguration::NoBuild() && !B.bNPC)
        OneShotKit(B, A, Now);
    const bool bHadTarget = B.Target != nullptr;
    if (bOpen)
        TickEyes(B, A, Now, !bArmed ? 2500.0 : FConfiguration::OneShot() ? FConfiguration::OneShotRange : 7000.0, 8.0);
    else if (B.Target)
        DropTarget(B, A);
    const FAgent* T = AgentOf(B.Target);
    if (T && !bHadTarget && Dist3D(A.Loc, T->Loc) > 900.0 && Chance((FConfiguration::OneShot() ? 0.2 : 1.0) * L.WallOnSight * (0.4 + 0.6 * B.T.Build)))
        WallTowards(B, A, T->Loc, Now);

    B.Move.bYaw = false;
    bool bFaceTravel = true;

    const bool bInStorm = bOpen && A.Pawn->HasbIsInsideSafeZone() && !A.Pawn->bIsInsideSafeZone;
    if (bInStorm && B.Box.bActive && !B.bSees)
        EndBox(B, Now);

    if (TickLeap(B, A, Now))
    {
        B.H.StillSince = 0.f;
        return;
    }
    if (T)
        TickPanic(B, A, Now);
    TickTake(B, A, Now);
    if (TickBreak(B, A, Now))
    {
        B.H.StillSince = 0.f;
        return;
    }

    const bool bEscape = TickEscape(B, A, Now);
    if (bEscape || !T)
        B.Crank.bActive = false;
    const bool bRamp = bEscape || TickTower(B, A, Now) || TickCrank(B, A, Now) || TickRamp(B, A, Now);
    const bool bBoxed = !bRamp && TickBox(B, A, Now);
    const bool bHealing = !bRamp && !(bInStorm && !B.Box.bActive) && TickHeal(B, A, Now);

    if (!B.bNPC)
    {
        TickCrouches(B, A, Now);
        NeverStill(B, A, bHealing || B.OpenAt > 0.f || (B.Task == 4 && !B.Move.bGoal) || B.Take.Stage != 0, Now);
    }

    if (bHealing)
    {
        LetGo(B, A);
        Scope(B, A, false);
        BotStopAiming((::AAIController*)A.Ctrl);
        if (!bBoxed)
        {
            HabitsHealing(B, A, Now);
            return;
        }
    }
    else if (!bRamp && !bBoxed && Now < B.FleeUntil && !bArmed)
    {
        B.Move.bYaw = true;
        B.Move.Yaw = WrapYaw(YawTo(T ? T->Loc : B.LastSeen, A.Loc));
    }
    else if (T && bArmed)
    {
        bFaceTravel = false;
        const V3 Escape = B.Move.Goal;
        TickFight(B, A, bBoxed || bRamp, Now);
        if (bInStorm && !bBoxed && !bRamp)
        {
            B.NextPlan = B.Task == 1 ? B.NextPlan : 0.f;
            PlanNext(B, A, GameMode, Now);
            if (B.Task == 1)
                GoTo(B, Dist2D(Escape, B.Move.Goal) < 1.0 ? Escape : B.Move.Goal, 400.0);
        }
    }
    else if (!bRamp && !bBoxed)
    {
        LetGo(B, A);
        TickEars(B, A, Now);
        FillUp(B, A, Now);
        PlanNext(B, A, GameMode, Now);
        TickLoot(B, A, Now);
        TickFarm(B, A, Now);
        Scope(B, A, false);
        if (!B.bNPC)
            LeapOnTheWay(B, A, Now);
        if (!B.bNPC)
            HabitsAtPeace(B, A, bArmed, Now);
        if (B.Task != 4 && bArmed && Now >= B.H.AxeUntil && !(IsGun(InfoOf(B.Held).Kind)) && Now >= B.NextSwap)
        {
            B.NextSwap = Now + 1.f;
            Equip(B, A, BestGun(A, 1200.0));
        }
        else if (!bArmed && !B.Held)
            Equip(B, A, PickaxeOf(A));
    }

    B.bSprinting = !bBoxed && !bRamp && (!T || !bArmed || !B.bSees);
    if (Now < B.FleeUntil || B.Task == 1)
        B.bSprinting = true;
    SetBotSpeed(A, B.Crank.bActive ? FConfiguration::BotCrankSpeed : B.bSprinting ? FConfiguration::BotSprintSpeed : FConfiguration::BotRunSpeed);
    if (!bEscape && (B.Move.bGoal || B.Move.bYaw))
        Steer(B, A, Now, bFaceTravel);
    WatchTrap(B, A, bEscape || bBoxed || bHealing || (B.Task == 4 && !B.Move.bGoal) || B.OpenAt > 0.f, Now);
}

static void NoteIdle(FBrain& B, const FAgent& A, float Now)
{
    enum { None, Elsewhere, Unseen, Reacting, Reloading, Between, Leaping, NoGun, Else, Count };
    static const char* Names[Count] = { "has nobody in mind", "busy with a bot", "does not see him", "reacting", "reloading", "between two bullets", "jumping with an item", "no gun", "something else" };
    static int Whys[Count] = {}, Shooting = 0;
    static float NextSay = 0.f;
    if (!FConfiguration::OneShot() || B.bNPC || Now < B.NextLook)
        return;
    B.NextLook = Now + 0.5f;
    const FAgent* Near = nullptr;
    for (auto& P : Agents)
        if (P.bHuman && Dist3D(P.Loc, A.Loc) < 5000.0 && (!Near || Dist3D(P.Loc, A.Loc) < Dist3D(Near->Loc, A.Loc)))
            Near = &P;
    if (!Near || !BotHasLineOfSight((::AAIController*)A.Ctrl, (AActor*)Near->Pawn))
        B.FacingSince = -1.f;
    else if (B.FacingSince < 0.f)
        B.FacingSince = Now;
    else if (Now - B.FacingSince > 3.5f)
    {
        B.FacingSince = Now;
        if (Now - B.FiredAt < 3.5f)
            Shooting++;
        else
            Whys[!CountGuns(A) ? NoGun : B.Leap.Step ? Leaping : !B.Target ? None : B.Target != (void*)Near->Pawn ? Elsewhere : !B.bSees ? Unseen : B.ReloadUntil > 0.f ? Reloading : Now < B.ReactAt ? Reacting : Now < B.NextShot ? Between : Else]++;
    }
    if (Now < NextSay)
        return;
    NextSay = Now + 30.f;
    std::string Text;
    for (int i = 0; i < Count; i++)
        if (Whys[i])
            Text += std::string(" | ") + Names[i] + " " + std::to_string(Whys[i]);
    LogLine("[Idle] In front of a player for 3.5 s: shot %d time(s), did not:%s.", Shooting, Text.empty() ? " never" : Text.c_str());
}

static void TickBrainGuarded(FBrain& B, const FAgent& A, AFortGameMode* GameMode, float Now)
{
    __try
    {
        TickBrain(B, A, GameMode, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Stats.Faults++;
        B.MuteUntil = Now + 2.f;
    }
}

static void LogBotStatus(float Now)
{
    static float Next = 0.f;
    if (Now < Next)
        return;
    Next = Now + 15.f;
    HuntersOf.clear();

    static std::map<void*, V3> Before;
    int Alive = 0, Down = 0, Armed = 0, Moving = 0, Stuck = 0, Fighting = 0, Boxed = 0, Healing = 0, Levels3[3] = {}, Powered = 0, Close = 0, Pumps = 0;
    double Speed = 0.0;
    for (auto& A : Agents)
    {
        if (A.bHuman || A.bNPC)
            continue;
        Alive++;
        auto It = Brains.find((void*)A.Ctrl);
        if (It == Brains.end())
            continue;
        FBrain& B = It->second;
        Levels3[B.Level]++;
        if (B.LandedAt < 0.f)
            continue;
        Down++;
        if (CountGuns(A) > 0) Armed++;
        if (B.Target) Fighting++;
        if (B.Power) Powered++;
        if (const FAgent* T = AgentOf(B.Target))
            if (Dist3D(A.Loc, T->Loc) < FConfiguration::CloseRange)
            {
                Close++;
                Pumps += InfoOf(B.Held).Kind == EKind::Pump;
            }
        if (B.Box.bActive) Boxed++;
        if (B.HealItem) Healing++;
        auto Was = Before.find((void*)A.Pawn);
        if (Was != Before.end())
        {
            const double D = Dist3D(A.Loc, Was->second);
            Speed += D / 15.0;
            if (D > 300.0) Moving++;
            else if (!B.Box.bActive && !B.HealItem && B.Move.bGoal) Stuck++;
        }
        Before[(void*)A.Pawn] = A.Loc;
    }
    if (!Alive)
        return;
    LogLine("[Bots] alive %d (beginner %d, good %d, strong %d) | landed %d | armed %d | moving %d (avg speed %.0f) | stuck %d | fighting %d | in a box %d | healing %d",
            Alive, Levels3[0], Levels3[1], Levels3[2], Down, Armed, Moving, Moving ? Speed / Moving : 0.0, Stuck, Fighting, Boxed, Healing);
    if (StartsWithPower() || FConfiguration::bLateGame)
        LogLine("[Late] room for %d more bot(s) in a fight | %d with a power | powers used %d | %d started with pads | holding a shotgun %d of %d fighting within 20 m", FightRoom, Powered, GPowersUsed, GPadsGiven, Pumps, Close);
    LogLine("[Bots] totals: picked up %d (+%d found off screen) | chests %d | bursts %d | walls %d | ramps %d | boxes %d | rebuilds %d | edits %d | builds refused %d | heals done %d | broken %d | "
            "walls held %d, lost %d | climbed out %d of %d | materials gathered %d | gave up %d | jumps %d (%d took off) | traces %d | game AI stopped again %d | brain faults %d",
            Stats.Picked, Stats.Filled, Stats.Chests, Stats.Bursts, Stats.Walls, Stats.Ramps, Stats.Boxes, Stats.Rebuilds, Stats.Edits, Stats.Refused, Stats.Heals, Stats.Broken,
            Stats.WallsHeld, Stats.WallsLost, Stats.GotOut, Stats.Climbs, Stats.Harvested, Stats.GaveUp, Stats.Jumps, Stats.TookOff, GTraces, Stats.Restarts, Stats.Faults);
    LogLine("[Fight] walls attacked %d, taken %d | way up started %d, storeys climbed %d | closed in to heal %d, heals in a box %d of %d | pushes %d | stopped by a wall still standing %d", Stats.Takes, Stats.Taken, Stats.Cranks, Stats.Storeys,
            Stats.Panic, Stats.BoxHeals, Stats.Heals, Stats.Pushes, Stats.Occupied);
    GTraces = 0;
}

static void TickBosses(UWorld* World, AFortGameStateAthena* GameState, float Now);

static void TickMovement(UWorld* World, AFortGameStateAthena* GameState, AFortGameMode* GameMode)
{
    const float Now = (float)UGameplayStatics::GetTimeSeconds(World);
    RefreshAgents(GameState);
    ListenToPlayers(Now);
    if (bBusDeparted)
        ScanLoot(World, Now);

    PaceFights(Now);

    for (size_t i = 0; i < Agents.size(); i++)
    {
        const FAgent A = Agents[i];
        if (A.bHuman || A.bNPC)
            continue;
        FBrain& B = Brains[(void*)A.Ctrl];
        if (B.Pawn != (void*)A.Pawn)
        {
            if (!B.Pawn)
            {
                RollCharacter(B);
                static int Said = 0;
                if (++Said <= 10)
                    LogLine("[Brain] New bot: %s, %s (aggression %.2f, build %.2f, mechanics %.2f).", Levels[B.Level].Name, StyleNames[B.Style], B.T.Aggression,
                            B.T.Build, B.T.Mechanics);
            }
            B.Pawn = (void*)A.Pawn;
            B.bPrepared = false;
            B.NextPrepare = 0.f;
        }
        if (Now >= B.MuteUntil)
            TickBrainGuarded(B, A, GameMode, Now);
    }

    TickBosses(World, GameState, Now);
    LogBotStatus(Now);
    LogHabits(Now);
    NoteHits(Now);
}
