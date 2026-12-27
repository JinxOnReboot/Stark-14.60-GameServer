#define GORGER(Folder, Name) L"/LowTower/Hardy/" Folder L"/" Name L"." Name L"_C"
#define GATHERER(Folder, Name) L"/LowTower/Laurel/" Folder L"/" Name L"." Name L"_C"

struct FRobot
{
    TWeakObjectPtr<AActor> Pawn{ -1, 0 };
    void* Key = nullptr;
    void* Leader = nullptr;
    V3 Home, Loc, Wander, StuckFrom;
    float Born = 0.f, ReadyAt = 0.f, NextLook = 0.f, NextTry = 0.f, NextMelee = 0.f, NextShot = 0.f, NextDrones = 0.f, StuckAt = 0.f, SideUntil = 0.f, NextWander = 0.f;
    float DronesAskedAt = 0.f, LastTick = 0.f;
    int DronesBefore = 0, Refused = 0;
    double Side = 0.0, Yaw = 0.0;
    void* Target = nullptr;
    bool bSees = false, bReady = false, bLived = false;
};

struct FRobotLoot { V3 At; float Due; std::set<void*> Before; };

static std::vector<FRobot> Gorgers, Drones;
static std::vector<FRobotLoot> RobotLoot;
static struct { int Arrived = 0, Dead = 0, Beams = 0, Slams = 0, Launches = 0, DronesSeen = 0, DroneShots = 0, Refused = 0, Faults = 0; } RobotStats;
static float NextGorgerAt = -1.f, GorgerAskedAt = -1.f;
static V3 GorgerAskedFor;
static bool bGorgerSecondWay = false;

static UObject* RobotCtrl(AActor* Pawn) { return FieldObject((UObject*)Pawn, "Controller"); }

static float RobotHealth(AActor* Pawn, const char* Which = "GetHealth")
{
    auto Fn = Pawn->GetFunction(Which);
    return Fn ? Pawn->Call<float>(Fn) : 0.f;
}

static UAbilitySystemComponent* RobotAbilities(AActor* Pawn)
{
    auto Out = FieldObject((UObject*)Pawn, "AbilitySystemComponent");
    return (UAbilitySystemComponent*)(Out ? Out : FieldObject((UObject*)Pawn, "AIPawnAbilitySystemComponent"));
}

static bool RobotIsBusy(UAbilitySystemComponent* Abilities)
{
    if (!Abilities)
        return false;
    auto& Items = Abilities->ActivatableAbilities.Items;
    for (int i = 0; i < Items.Num(); i++)
    {
        auto& Spec = Items.Get(i, FGameplayAbilitySpec::Size());
        if (!Spec.Ability || !IsRunning(Spec))
            continue;
        const std::string& N = NameOnce((UObject*)Spec.Ability);
        for (auto Text : { "Ranged", "Melee", "SpawnActors", "Hardy_Spawn", "Laurel_Spawn", "Death", "Despawn", "TeleportOut" })
            if (N.find(Text) != std::string::npos)
                return true;
    }
    return false;
}

static bool RobotUses(UAbilitySystemComponent* Abilities, const wchar_t* Path)
{
    auto Class = FindObject<UClass>(Path);
    auto Fn = Abilities && Class ? Abilities->GetFunction("TryActivateAbilityByClass") : nullptr;
    return Fn && Abilities->Call<bool>(Fn, Class, true);
}

static bool SpawnRobot(const wchar_t* DataPath, const V3& At)
{
    auto World = UWorld::GetWorld();
    auto AISystem = World ? (UAthenaAISystem*)World->AISystem : nullptr;
    auto Class = FindObject<UClass>(DataPath);
    if (!AISystem || !AISystem->AISpawner || !Class)
        return false;
    auto Components = UFortAthenaAISpawnerData::CreateComponentListFromClass(Class, World);
    if (!Components)
        return false;
    FTransform Transform{};
    FVector Where = ToF(At);
    Transform.Translation = Where;
    FVector Scale = FVector(1, 1, 1);
    Transform.Scale3D = Scale;
    return AISystem->AISpawner->RequestSpawn(Components, Transform) >= 0;
}

static bool SpawnRobotDirectly(const wchar_t* PawnPath, const wchar_t* TreePath, const V3& At)
{
    auto LibraryClass = FindClass("AIBlueprintHelperLibrary");
    auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
    auto Fn = Library ? Library->GetFunction("SpawnAIFromClass") : nullptr;
    auto Class = FindObject<UClass>(PawnPath);
    if (!Fn || !Class)
        return false;
    return Library->Call<UObject*>(Fn, (UObject*)UWorld::GetWorld(), Class, FindObject<UObject>(TreePath), ToF(At), FRotator{}, true, (AActor*)nullptr) != nullptr;
}

static AActor* AnyWitness()
{
    for (auto& A : Agents)
        if (!A.bInAir)
            return (AActor*)A.Pawn;
    return nullptr;
}

static bool OpenSpotNear(AActor* Self, const V3& Around, double Spread, V3& Out)
{
    for (int Try = 0; Try < 12; Try++)
    {
        V3 At = Ahead(Around, Rnd(0.0, 360.0), Rnd(300.0, Spread)), High = At, Low = At;
        High.Z += 6000.0;
        Low.Z -= 4000.0;
        const FLook Ground = LookAlong(Self, High, Low);
        if (!Ground.bHit || Ground.NormalZ < 0.93 || (Ground.Actor && Ground.Actor->IsA(ABuildingSMActor::StaticClass())))
            continue;
        V3 Middle = Ground.At;
        Middle.Z += 450.0;
        bool bRoom = true;
        for (int i = 0; i < 4 && bRoom; i++)
            bRoom = !IsSolid(LookAlong(Self, Middle, Ahead(Middle, i * 90.0, 450.0)));
        if (!bRoom)
            continue;
        Out = Ground.At;
        return true;
    }
    return false;
}

static bool PickGorgerPlace(UWorld* World, V3& Out)
{
    auto Self = AnyWitness();
    if (!Self)
        return false;
    static std::vector<V3> Places;
    static bool bLooked = false;
    if (!bLooked)
    {
        bLooked = true;
        if (auto Volumes = FindClass("FortAthenaLivingWorldVolume"))
        {
            TArray<AActor*> Found;
            UGameplayStatics::GetAllActorsOfClass(World, Volumes, &Found);
            for (int i = 0; i < Found.Num(); i++)
                if (Found[i] && BotObjectName((UObject*)Found[i]).find("Hardy") != std::string::npos)
                    Places.push_back(ToV(Found[i]->K2_GetActorLocation()));
            Found.Free();
        }
        LogLine("[Gorger] %zu of the game's own landing places are on this map%s.", Places.size(), Places.empty() ? ": they come down around the chests instead" : "");
    }

    FVector CentreF{};
    float Radius = 0.f;
    const bool bZone = GetSafeZoneCircle((AFortGameMode*)World->AuthorityGameMode, CentreF, Radius);
    const V3 Centre = ToV(CentreF);
    for (int Try = 0; Try < 10; Try++)
    {
        V3 Around;
        if (!Places.empty() && Try < 6)
            Around = Places[rand() % Places.size()];
        else if (!ChestsOnMap.empty())
            Around = ChestsOnMap[rand() % ChestsOnMap.size()].Loc;
        else
            continue;
        if (bZone && Dist2D(Around, Centre) > Radius * 0.85)
            continue;
        bool bTaken = false;
        for (auto& G : Gorgers)
            bTaken |= Dist2D(G.Loc, Around) < 20000.0;
        if (!bTaken && OpenSpotNear(Self, Around, 4500.0, Out))
            return true;
    }
    return false;
}

static void ChooseRobotTarget(FRobot& R, AActor* Pawn, double Reach, float Now)
{
    if (Now < R.NextLook)
        return;
    R.NextLook = Now + 0.4f + (float)Rnd(0.0, 0.1);
    const FAgent* Best = nullptr;
    double BestD = 1e18;
    bool bBestSeen = false;
    for (auto& T : Agents)
    {
        if (T.bNPC || T.bInAir || T.Health <= 0.f || IsKnocked(T.Pawn) || (T.bHuman && !BotCombatIsOpen()))
            continue;
        double D = Dist3D(R.Loc, T.Loc);
        if (D > Reach)
            continue;
        if (T.bHuman) D *= 0.7;
        if ((void*)T.Pawn == R.Target) D *= 0.6;
        if (D >= BestD * 1.5)
            continue;
        V3 Eyes = R.Loc;
        Eyes.Z += 60.0;
        const FLook L = LookAlong(Pawn, Eyes, T.Loc);
        const bool bSeen = !L.bHit || (void*)L.Actor == (void*)T.Pawn;
        if (!bSeen) D *= 1.5;
        if (D < BestD)
        {
            BestD = D;
            Best = &T;
            bBestSeen = bSeen;
        }
    }
    R.Target = Best ? (void*)Best->Pawn : nullptr;
    R.bSees = Best && bBestSeen;
    if (auto Ctrl = RobotCtrl(Pawn))
        if (auto Fn = Ctrl->GetFunction("SetGoalActor"))
            Ctrl->Call<void>(Fn, (AActor*)(Best ? Best->Pawn : nullptr));
}

static double TurnRobot(FRobot& R, AActor* Pawn, const V3& At, double PerSecond, float Delta)
{
    const double Off = WrapYaw(YawTo(R.Loc, At) - R.Yaw), Step = PerSecond * Delta;
    R.Yaw = WrapYaw(R.Yaw + (std::max)(-Step, (std::min)(Step, Off)));
    FRotator Body{};
    Body.Yaw = R.Yaw;
    Pawn->K2_SetActorRotation(Body, false);
    if (auto Ctrl = RobotCtrl(Pawn))
    {
        FRotator Eyes{};
        Eyes.Yaw = R.Yaw;
        Eyes.Pitch = atan2(At.Z - R.Loc.Z, (std::max)(1.0, Dist2D(R.Loc, At))) * 57.29577951308232;
        ((::AAIController*)Ctrl)->SetControlRotation(Eyes);
    }
    return fabs(WrapYaw(YawTo(R.Loc, At) - R.Yaw));
}

static void PushRobot(FRobot& R, AActor* Pawn, double Yaw, double Height, bool bBreaks, float Now)
{
    auto Self = (AFortPlayerPawnAthena*)Pawn;
    if (Now - R.StuckAt > 1.2f)
    {
        if (Dist3D(R.Loc, R.StuckFrom) < 70.0)
        {
            const FLook L = LookAlong(Pawn, R.Loc, Ahead(R.Loc, Yaw, 500.0));
            if (bBreaks && L.bHit && L.Actor && L.Actor->IsA(ABuildingSMActor::StaticClass()))
                ((ABuildingSMActor*)L.Actor)->SilentDie(true);
            else
            {
                R.Side = (rand() % 2 ? 1.0 : -1.0) * Rnd(50.0, 110.0);
                R.SideUntil = Now + (float)Rnd(1.0, 2.2);
            }
        }
        R.StuckAt = Now;
        R.StuckFrom = R.Loc;
    }
    if (Now < R.SideUntil)
        Yaw += R.Side;
    FVector Dir = ToF(Ahead(V3{}, Yaw, 1.0));
    auto Legs = Self->HasCharacterMovement() ? Self->CharacterMovement : nullptr;
    if (Legs && Legs->HasMovementMode() && Legs->MovementMode == 5)
    {
        double Ground = 0.0;
        if (GroundBelow(Pawn, R.Loc, 2500.0, Ground))
            Dir.Z = (float)(std::max)(-1.0, (std::min)(1.0, (Ground + Height - R.Loc.Z) / 200.0));
        else
            Dir.Z = -0.6f;
    }
    Self->AddMovementInput(Dir, 1.f, true);
}

static bool StartRobot(FRobot& R, AActor* Pawn, const wchar_t* SetPath, const char* What, float MinHealth)
{
    auto Self = (AFortPlayerPawnAthena*)Pawn;
    auto Abilities = RobotAbilities(Pawn);
    int Has = Abilities ? Abilities->ActivatableAbilities.Items.Num() : 0;
    bool bGiven = false;
    if (Abilities && Has < 3)
        if (auto Set = FindObject<UFortAbilitySet>(SetPath))
        {
            Abilities->GiveAbilitySet(Set);
            Has = Abilities->ActivatableAbilities.Items.Num();
            bGiven = true;
        }
    float Max = RobotHealth(Pawn, "GetMaxHealth");
    if (Max < MinHealth)
    {
        Max = MinHealth;
        if (auto Fn = Pawn->GetFunction("SetMaxHealth")) Pawn->Call<void>(Fn, Max);
        if (auto Fn = Pawn->GetFunction("SetHealth")) Pawn->Call<void>(Fn, Max);
    }
    if (auto Fn = Pawn->GetFunction("SetActorHiddenInGame"))
        Pawn->Call<void>(Fn, false);
    auto Legs = Self->HasCharacterMovement() ? Self->CharacterMovement : nullptr;
    if (Legs && Legs->HasMovementMode() && Legs->MovementMode == 0)
    {
        uint8 Walking = 1, Custom = 0;
        Legs->SetMovementMode(Walking, Custom);
    }
    R.Yaw = Pawn->K2_GetActorRotation().Yaw;
    static std::map<std::string, int> Said;
    if (++Said[What] <= 4)
        LogLine("[Gorger] %s ready at X=%.0f Y=%.0f Z=%.0f: health %.0f, %d abilities%s, controller %s, movement mode %d.", What, R.Loc.X, R.Loc.Y, R.Loc.Z, RobotHealth(Pawn), Has,
                bGiven ? " (given here)" : "", RobotCtrl(Pawn) ? "yes" : "NO", Legs && Legs->HasMovementMode() ? (int)Legs->MovementMode : -1);
    return true;
}

static int DronesOf(const FRobot& G)
{
    int N = 0;
    for (auto& D : Drones)
        N += D.Leader == G.Key;
    return N;
}

static void TickGorger(FRobot& R, AActor* Pawn, float Now)
{
    const float Delta = (std::min)(0.2f, Now - R.LastTick);
    R.LastTick = Now;
    if (Now < R.ReadyAt)
        return;
    if (!R.bReady)
        R.bReady = StartRobot(R, Pawn, L"/LowTower/Hardy/Abilities/GAS_Hardy.GAS_Hardy", "Gorger", FConfiguration::GorgerHealth);

    ChooseRobotTarget(R, Pawn, 9000.0, Now);
    auto Abilities = RobotAbilities(Pawn);
    const FAgent* T = AgentOf(R.Target);

    if (R.DronesAskedAt > 0.f && Now - R.DronesAskedAt > 4.f)
    {
        R.DronesAskedAt = 0.f;
        if (DronesOf(R) <= R.DronesBefore)
            for (int i = 0; i < 2; i++)
            {
                V3 At = Ahead(R.Loc, R.Yaw + (i ? 90.0 : -90.0), 500.0);
                At.Z += 150.0;
                SpawnRobot(L"/LowTower/AISpawnerData/Laurel/BP_AISpawnerData_LowTower_Laurel.BP_AISpawnerData_LowTower_Laurel_C", At);
            }
    }

    if (RobotIsBusy(Abilities))
    {
        if (T)
            TurnRobot(R, Pawn, T->Loc, 45.0, Delta);
        R.StuckAt = Now;
        R.StuckFrom = R.Loc;
        return;
    }
    if (T)
    {
        const double Off = TurnRobot(R, Pawn, T->Loc, 110.0, Delta), Flat = Dist2D(R.Loc, T->Loc);
        if (Now >= R.NextTry)
        {
            R.NextTry = Now + 0.5f;
            if (Flat < 750.0 && Now >= R.NextMelee && RobotUses(Abilities, GORGER("Abilities", "GA_NPC_Hardy_Melee")))
            {
                R.NextMelee = Now + 5.f;
                RobotStats.Slams++;
                return;
            }
            if (Now >= R.NextDrones && !DronesOf(R))
            {
                R.NextDrones = Now + 5.f;
                R.DronesBefore = DronesOf(R);
                if (RobotUses(Abilities, GORGER("Abilities", "GA_NPC_Hardy_SpawnActors")))
                {
                    R.NextDrones = Now + 25.f;
                    R.DronesAskedAt = Now;
                    RobotStats.Launches++;
                    return;
                }
                if (++R.Refused >= 3)
                {
                    R.Refused = 0;
                    R.NextDrones = Now + 25.f;
                    R.DronesAskedAt = Now - 4.f;
                }
            }
            if (R.bSees && Off < 20.0 && Now >= R.NextShot)
            {
                if (RobotUses(Abilities, GORGER("Abilities", "GA_NPC_Hardy_Ranged")))
                {
                    R.NextShot = Now + (float)Rnd(5.0, 8.0);
                    RobotStats.Beams++;
                    return;
                }
                RobotStats.Refused++;
            }
        }
        if (Flat > 3200.0 || !R.bSees)
            PushRobot(R, Pawn, YawTo(R.Loc, T->Loc), 450.0, true, Now);
        else if (Flat < 500.0)
            PushRobot(R, Pawn, YawTo(T->Loc, R.Loc), 450.0, true, Now);
        else
        {
            R.StuckAt = Now;
            R.StuckFrom = R.Loc;
        }
        return;
    }
    if (Now >= R.NextWander || Dist2D(R.Loc, R.Wander) < 250.0)
    {
        R.NextWander = Now + (float)Rnd(12.0, 25.0);
        R.Wander = Ahead(R.Home, Rnd(0.0, 360.0), Rnd(800.0, 4000.0));
    }
    if (TurnRobot(R, Pawn, R.Wander, 60.0, Delta) < 60.0)
        PushRobot(R, Pawn, YawTo(R.Loc, R.Wander), 450.0, true, Now);
}

static void TickDrone(FRobot& R, AActor* Pawn, float Now)
{
    const float Delta = (std::min)(0.2f, Now - R.LastTick);
    R.LastTick = Now;
    if (Now < R.ReadyAt)
        return;
    if (!R.bReady)
        R.bReady = StartRobot(R, Pawn, L"/LowTower/Laurel/Abilities/GAS_Laurel.GAS_Laurel", "Gatherer", FConfiguration::DroneHealth);
    ChooseRobotTarget(R, Pawn, 5000.0, Now);
    const FRobot* Leader = nullptr;
    for (auto& G : Gorgers)
        if (G.Key == R.Leader)
            Leader = &G;
    if (const FAgent* T = AgentOf(R.Target))
    {
        const double Off = TurnRobot(R, Pawn, T->Loc, 260.0, Delta), Flat = Dist2D(R.Loc, T->Loc);
        if (R.bSees && Off < 20.0 && Flat < 2800.0 && Now >= R.NextShot)
        {
            R.NextShot = Now + 0.6f;
            auto Abilities = RobotAbilities(Pawn);
            if (RobotUses(Abilities, GATHERER("Abilities", "GA_NPC_Laurel_Ranged")) || RobotUses(Abilities, GATHERER("Abilities", "GA_NPC_Laurel_Ranged_CheapFlyingMode")))
            {
                R.NextShot = Now + (float)Rnd(2.0, 3.5);
                RobotStats.DroneShots++;
            }
            else
                RobotStats.Refused++;
        }
        const double Way = YawTo(R.Loc, T->Loc);
        PushRobot(R, Pawn, Flat > 1300.0 ? Way : Flat < 600.0 ? Way + 180.0 : Way + (((size_t)R.Key >> 8) & 1 ? 90.0 : -90.0), 380.0, false, Now);
        return;
    }
    if (Leader && Dist2D(R.Loc, Leader->Loc) > 900.0)
        R.Wander = Leader->Loc;
    else if (Now >= R.NextWander)
    {
        R.NextWander = Now + (float)Rnd(4.0, 9.0);
        R.Wander = Ahead(Leader ? Leader->Loc : R.Home, Rnd(0.0, 360.0), Rnd(300.0, 1200.0));
    }
    if (Dist2D(R.Loc, R.Wander) > 120.0)
    {
        TurnRobot(R, Pawn, R.Wander, 180.0, Delta);
        PushRobot(R, Pawn, YawTo(R.Loc, R.Wander), 380.0, false, Now);
    }
}

static void PickupsNear(UWorld* World, const V3& At, std::set<void*>& Out)
{
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, AFortPickupAthena::StaticClass(), &Found);
    for (int i = 0; i < Found.Num(); i++)
        if (Found[i] && Dist3D(ToV(Found[i]->K2_GetActorLocation()), At) < 2500.0)
            Out.insert((void*)Found[i]);
    Found.Free();
}

static bool RobotIsGone(FRobot& R, bool bGorger, float Now)
{
    auto Pawn = R.Pawn.Get();
    const float Health = Pawn ? RobotHealth(Pawn) : 0.f;
    R.bLived |= Health > 0.f;
    if (Pawn && (Health > 0.f || (bGorger && !R.bLived)))
    {
        R.Loc = ToV(Pawn->K2_GetActorLocation());
        return false;
    }
    if (!bGorger)
        return true;
    LogLine("[Gorger] A Gorger %s at X=%.0f Y=%.0f Z=%.0f, %.0f s after it came down.", Pawn ? "was destroyed" : "left", R.Loc.X, R.Loc.Y, R.Loc.Z, Now - R.Born);
    if (Pawn)
    {
        RobotStats.Dead++;
        FRobotLoot L;
        L.At = R.Loc;
        L.Due = Now + 6.f;
        PickupsNear(UWorld::GetWorld(), R.Loc, L.Before);
        RobotLoot.push_back(L);
    }
    return true;
}

static void FindRobots(UWorld* World, float Now)
{
    static auto AIPawns = FindClass("FortAIPawn");
    if (!AIPawns)
        return;
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, AIPawns, &Found);
    static std::set<const void*> Buried;
    for (int i = 0; i < Found.Num(); i++)
    {
        auto Pawn = Found[i];
        if (!Pawn)
            continue;
        const std::string N = BotClassName(Pawn);
        const bool bGorger = N.find("Pawn_Hardy") != std::string::npos;
        if (!bGorger && N.find("Pawn_Laurel") == std::string::npos)
            continue;
        auto& List = bGorger ? Gorgers : Drones;
        bool bKnown = false;
        for (auto& R : List)
            bKnown |= R.Pawn.Get() == Pawn;
        if (bKnown || RobotHealth(Pawn) <= 0.f)
            continue;
        FRobot R;
        R.Pawn = TWeakObjectPtr<AActor>(Pawn);
        R.Key = (void*)Pawn;
        R.Loc = R.Home = R.Wander = R.StuckFrom = ToV(Pawn->K2_GetActorLocation());
        R.Born = R.LastTick = R.StuckAt = Now;
        R.ReadyAt = Now + (bGorger ? 7.f : 1.5f);
        R.NextShot = R.ReadyAt + 1.f;
        R.NextDrones = R.ReadyAt + (float)Rnd(4.0, 9.0);
        if (bGorger)
        {
            RobotStats.Arrived++;
            GorgerAskedAt = -1.f;
            LogLine("[Gorger] A Gorger comes down at X=%.0f Y=%.0f Z=%.0f.", R.Loc.X, R.Loc.Y, R.Loc.Z);
        }
        else
        {
            RobotStats.DronesSeen++;
            double Best = 4000.0;
            for (auto& G : Gorgers)
                if (Dist3D(G.Loc, R.Loc) < Best)
                {
                    Best = Dist3D(G.Loc, R.Loc);
                    R.Leader = G.Key;
                }
        }
        List.push_back(R);
    }
    Found.Free();
}

static void CallGorgers(UWorld* World, float Now)
{
    if (GorgerAskedAt >= 0.f)
    {
        if (Now - GorgerAskedAt < 12.f)
            return;
        if (!bGorgerSecondWay)
        {
            bGorgerSecondWay = true;
            LogLine("[Gorger] The game's spawner did not deliver one: trying the other way.");
            GorgerAskedAt = SpawnRobotDirectly(GORGER("Pawns", "NPC_Pawn_Hardy_Parent"), L"/LowTower/Hardy/Behavior/BT_Hardy.BT_Hardy", GorgerAskedFor) ? Now : -1.f;
            if (GorgerAskedAt >= 0.f)
                return;
        }
        LogLine("[Gorger] It could NOT be created.");
        GorgerAskedAt = -1.f;
        NextGorgerAt = Now + 60.f;
        return;
    }
    if (NextGorgerAt < 0.f)
        NextGorgerAt = Now + FConfiguration::GorgerFirstSeconds;
    if (Now < NextGorgerAt || (int)Gorgers.size() >= FConfiguration::GorgersAtOnce || RobotStats.Arrived >= FConfiguration::GorgersPerMatch)
        return;
    V3 At;
    if (!PickGorgerPlace(World, At))
    {
        NextGorgerAt = Now + 2.f;
        return;
    }
    At.Z += 420.0;
    GorgerAskedFor = At;
    GorgerAskedAt = Now;
    NextGorgerAt = Now + (RobotStats.Arrived + 1 < FConfiguration::GorgersAtOnce ? 15.f : FConfiguration::GorgerAgainSeconds);
    const bool bAsked = bGorgerSecondWay ? SpawnRobotDirectly(GORGER("Pawns", "NPC_Pawn_Hardy_Parent"), L"/LowTower/Hardy/Behavior/BT_Hardy.BT_Hardy", At)
                                         : SpawnRobot(L"/LowTower/AISpawnerData/Hardy/BP_AISpawnerData_LowTower_Hardy.BP_AISpawnerData_LowTower_Hardy_C", At);
    LogLine("[Gorger] Asked for one at X=%.0f Y=%.0f Z=%.0f: %s.", At.X, At.Y, At.Z, bAsked ? "accepted" : "REFUSED");
    if (!bAsked)
        GorgerAskedAt = Now - 12.f;
}

static void TickRobots(UWorld* World, float Now)
{
    static float NextFind = 0.f, NextLog = 0.f;
    if (Now >= NextFind)
    {
        NextFind = Now + 0.5f;
        FindRobots(World, Now);
        CallGorgers(World, Now);
    }
    for (size_t i = 0; i < Gorgers.size();)
        if (RobotIsGone(Gorgers[i], true, Now))
        {
            Gorgers.erase(Gorgers.begin() + i);
            NextGorgerAt = (std::max)(NextGorgerAt, Now + FConfiguration::GorgerAgainSeconds);
        }
        else
        {
            TickGorger(Gorgers[i], Gorgers[i].Pawn.Get(), Now);
            i++;
        }
    for (size_t i = 0; i < Drones.size();)
        if (RobotIsGone(Drones[i], false, Now))
            Drones.erase(Drones.begin() + i);
        else
        {
            TickDrone(Drones[i], Drones[i].Pawn.Get(), Now);
            i++;
        }
    for (size_t i = 0; i < RobotLoot.size();)
    {
        if (Now < RobotLoot[i].Due)
        {
            i++;
            continue;
        }
        std::set<void*> After;
        PickupsNear(World, RobotLoot[i].At, After);
        int New = 0;
        for (auto P : After)
            New += !RobotLoot[i].Before.count(P);
        if (!New)
        {
            FName Group(L"Loot_AthenaGorger");
            V3 At = RobotLoot[i].At;
            At.Z += 50.0;
            UFortLootPackage::SpawnLoot(Group, ToF(At));
            std::set<void*> Again;
            PickupsNear(World, At, Again);
            New = (int)Again.size() - (int)After.size();
            LogLine("[Gorger] Its loot did not fall by itself: %d item(s) dropped here.", New);
        }
        else
            LogLine("[Gorger] Its loot: %d item(s), dropped by the game.", New);
        RobotLoot.erase(RobotLoot.begin() + i);
    }
    if (Now >= NextLog)
    {
        NextLog = Now + 15.f;
        if (RobotStats.Arrived)
            LogLine("[Gorger] on the map %zu, drones %zu | arrived %d, destroyed %d | beams %d, slams %d, drone launches %d, drone shots %d | refused %d | faults %d", Gorgers.size(), Drones.size(),
                    RobotStats.Arrived, RobotStats.Dead, RobotStats.Beams, RobotStats.Slams, RobotStats.Launches, RobotStats.DroneShots, RobotStats.Refused, RobotStats.Faults);
    }
}

static void TickGorgers(UWorld* World, float Now)
{
    if (!FConfiguration::bGorgers || !bBusDeparted || RobotStats.Faults > 20)
        return;
    __try
    {
        TickRobots(World, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        if (++RobotStats.Faults <= 5)
            LogLine("[Gorger] Fault %d.", RobotStats.Faults);
    }
}

void CallGorgerNow()
{
    FConfiguration::GorgersPerMatch = (std::max)((int)FConfiguration::GorgersPerMatch, RobotStats.Arrived + 1);
    FConfiguration::GorgersAtOnce = (std::max)((int)FConfiguration::GorgersAtOnce, (int)Gorgers.size() + 1);
    NextGorgerAt = 0.f;
}
