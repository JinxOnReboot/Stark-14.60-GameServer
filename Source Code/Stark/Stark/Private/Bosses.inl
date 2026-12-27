#include "../Public/BossPatrols.h"

struct FUnitSpec
{
    const char* Name;
    const wchar_t* Data;
    const wchar_t* File;
    const wchar_t* Outfit;
    const wchar_t* Guns[2];
    const wchar_t* Drops[3];
    float Health, Shield;
    bool bBoss, bMelee;
    const wchar_t* ExtraParts[3] = {};
};

#define GUN(N) L"/Game/Athena/Items/Weapons/" N L"." N
#define CID(N) L"/Game/Athena/Items/Cosmetics/Characters/" N L"." N
#define DOOM_GAUNTLETS L"/HighTower/Items/Date/ChainLightning/CoreBR/WID_HighTower_Date_ChainLightning_CoreBR.WID_HighTower_Date_ChainLightning_CoreBR"
#define DOOM_BOMB L"/HighTower/Items/Date/BallLightning/CoreBR/WID_HighTower_Date_BallLightning_CoreBR.WID_HighTower_Date_BallLightning_CoreBR"
#define IRON_REPULSORS L"/HighTower/Items/Tomato/Repulsors/CoreBR/WID_HighTower_Tomato_Repulsor_CoreBR.WID_HighTower_Tomato_Repulsor_CoreBR"
#define IRON_CANNON L"/HighTower/Items/Tomato/RepulsorCannon/CoreBR/WID_HighTower_Tomato_RepulsorCannon_CoreBR.WID_HighTower_Tomato_RepulsorCannon_CoreBR"
#define STARK_RIFLE L"/HighTower/Items/Tomato/Tomato_Rifle/WID_Assault_Stark_Athena_R_Ore_T03.WID_Assault_Stark_Athena_R_Ore_T03"
#define WOLVERINE_CLAWS L"/Gasket/Items/Weapons/WID_Harvest_Pickaxe_HightowerWasabi1H_NPC.WID_Harvest_Pickaxe_HightowerWasabi1H_NPC"
#define SHADOW_SMG L"/Game/Athena/Items/Weapons/Boss/WID_Boss_GhostMidas.WID_Boss_GhostMidas"
#define SHADOW_GUARD CID(L"CID_NPC_Athena_Commando_M_HenchmanGood")
#define DOOM_GUARD CID(L"CID_NPC_Athena_Commando_M_HightowerHenchman_Date")
#define STARK_GUARD CID(L"CID_NPC_Athena_Commando_M_HightowerHenchman")
#define PART(F, N) L"/Game/Characters/CharacterParts/" F N L"." N
#define IRON_ARMOUR L"/Game/Athena/Heroes/Meshes/Bodies/CP_Athena_Body_M_HightowerTomato.CP_Athena_Body_M_HightowerTomato"
#define KEYCARD(N) L"/Game/Athena/Items/Gameplay/Keycards/" N L"." N

enum { Unit_Doom, Unit_IronMan, Unit_Wolverine, Unit_DoomAR, Unit_DoomSMG, Unit_DoomShotgun, Unit_DoomSniper, Unit_DoomVault, Unit_Stark,
       Unit_Midas, Unit_ShadowAR, Unit_ShadowSMG, Unit_ShadowShotgun };

static const FUnitSpec UnitSpecs[] = {
    { "Doctor Doom", L"DateAlpha", nullptr, CID(L"CID_846_Athena_Commando_M_HightowerDate"), { DOOM_GAUNTLETS, DOOM_BOMB },
      { DOOM_GAUNTLETS, DOOM_BOMB, KEYCARD(L"AGID_Athena_Keycard_Date") }, 500.f, 500.f, true, false,
      { PART(L"Backpacks/", L"CP_Backpack_HightowerCape") } },
    { "Iron Man", L"TomatoAlpha", nullptr, CID(L"CID_843_Athena_Commando_M_HightowerTomato_Casual"), { IRON_REPULSORS, IRON_CANNON },
      { IRON_REPULSORS, IRON_CANNON, KEYCARD(L"AGID_Athena_Keycard_Tomato") }, 500.f, 500.f, true, false,
      { IRON_ARMOUR, PART(L"FaceAccessories/", L"CP_M_MED_HightowerTomato_FaceAcc"), PART(L"Male/Medium/Heads/", L"CP_Athena_Head_M_EmptyHead") } },
    { "Wolverine", L"Wasabi", nullptr, CID(L"CID_841_Athena_Commando_M_HightowerWasabi"), { WOLVERINE_CLAWS, nullptr },
      { nullptr, nullptr, nullptr }, 700.f, 200.f, true, true },
    { "Doom henchman", L"Date_AR", nullptr, DOOM_GUARD, { GUN(L"WID_Assault_Auto_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Doom henchman", L"Date_SMG", nullptr, DOOM_GUARD, { GUN(L"WID_Pistol_AutoHeavyPDW_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Doom henchman", L"Date_Shotgun", nullptr, DOOM_GUARD, { GUN(L"WID_Shotgun_Standard_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Doom henchman", L"Date_Sniper", nullptr, DOOM_GUARD, { GUN(L"WID_Sniper_BoltAction_Scope_Athena_R_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Doom vault guard", L"Date_VaultGuard", nullptr, DOOM_GUARD, { GUN(L"WID_Assault_AutoHigh_Athena_VR_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Stark robot", L"Tomato", nullptr, STARK_GUARD, { STARK_RIFLE, nullptr }, {}, 150.f, 0.f, false, false },
    { "Shadow Midas", L"MangAlpha", nullptr, CID(L"CID_NPC_Athena_Commando_M_CatBurglar_Ghost"), { SHADOW_SMG, nullptr },
      { SHADOW_SMG, nullptr, nullptr }, 500.f, 500.f, true, false },
    { "Shadow guard", L"Mang_AR", nullptr, SHADOW_GUARD, { GUN(L"WID_Assault_SemiAuto_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Shadow guard", L"Mang_SMG", nullptr, SHADOW_GUARD, { GUN(L"WID_Pistol_AutoHeavySuppressed_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
    { "Shadow guard", L"Mang_Shotgun", nullptr, SHADOW_GUARD, { GUN(L"WID_Shotgun_Standard_Athena_UC_Ore_T03"), nullptr }, {}, 150.f, 0.f, false, false },
};

struct FRoute { int Unit; const FPatrolPoint* Points; int Count; };
#define ROUTE(U, P) { U, P, (int)(sizeof(P) / sizeof(P[0])) }

static const FRoute BossRoutes[] = {
    ROUTE(Unit_Doom, Patrol_DateALpha), ROUTE(Unit_IronMan, Patrol_TomatoAlpha), ROUTE(Unit_Wolverine, Patrol_Wasabi_Weeping),
    ROUTE(Unit_Midas, Patrol_Agency_Midas),
};
static const FRoute DoomGuardRoutes[] = {
    ROUTE(Unit_DoomVault, Patrol_Date_VaultGuard1), ROUTE(Unit_DoomVault, Patrol_Date_VaultGuard2), ROUTE(Unit_DoomAR, Patrol_Date_07),
    ROUTE(Unit_DoomShotgun, Patrol_DateMainHouse), ROUTE(Unit_DoomSMG, Patrol_Date_Statue), ROUTE(Unit_DoomAR, Patrol_Date_01),
    ROUTE(Unit_DoomSniper, Patrol_Date_06), ROUTE(Unit_DoomSMG, Patrol_Date_Street01), ROUTE(Unit_DoomShotgun, Patrol_Date_Street02),
    ROUTE(Unit_DoomAR, Patrol_Date_03), ROUTE(Unit_DoomAR, Patrol_Date_04), ROUTE(Unit_DoomSMG, Patrol_Date_05), ROUTE(Unit_DoomAR, Patrol_Date_02),
};
static const FRoute StarkGuardRoutes[] = {
    ROUTE(Unit_Stark, Patrol_TomatoAlpha_Robotics), ROUTE(Unit_Stark, Patrol_Tomato_3rdFloor), ROUTE(Unit_Stark, Patrol_Tomato_1stFloor),
    ROUTE(Unit_Stark, Patrol_Tomato_Outside02), ROUTE(Unit_Stark, Patrol_Tomato_CtrlTower), ROUTE(Unit_Stark, Patrol_Tomato_Hangar01),
    ROUTE(Unit_Stark, Patrol_Tomato_Outside03), ROUTE(Unit_Stark, Patrol_Tomato_Parking01), ROUTE(Unit_Stark, Patrol_Tomato_Hangar02),
    ROUTE(Unit_Stark, Patrol_Tomato_Parking02), ROUTE(Unit_Stark, Patrol_Tomato_Outside01),
};

static const FRoute ShadowGuardRoutes[] = {
    ROUTE(Unit_ShadowAR, Patrol_Agency_FrontYard), ROUTE(Unit_ShadowSMG, Patrol_Agency_Gate), ROUTE(Unit_ShadowShotgun, Patrol_Agency_Hall),
    ROUTE(Unit_ShadowSMG, Patrol_Agency_WestHall), ROUTE(Unit_ShadowAR, Patrol_Agency_Wing), ROUTE(Unit_ShadowAR, Patrol_Agency_SouthHall),
    ROUTE(Unit_ShadowShotgun, Patrol_Agency_Offices), ROUTE(Unit_ShadowSMG, Patrol_Agency_WestYard),
};

struct FUnit
{
    FRoute Route{};
    int State = 0;
    bool bStandIn = false;
    float AskedAt = 0.f;
    TWeakObjectPtr<AFortPlayerPawnAthena> Pawn{ -1, 0 };
    AFortPlayerControllerAthena* Ctrl = nullptr;
    V3 LastLoc;
    float ReadyAt = 0.f;
    bool bReady = false;
    float NextDress = 0.f;
    int DressTries = 0;

    int Next = 0;
    float WaitUntil = 0.f, LookAt = 0.f;
    float SearchUntil = 0.f;
    V3 SearchAt;
    float LastHealth = 0.f, LastShield = 0.f, MaxHealth = 0.f;
    float SpecialUntil = 0.f, NextSpecial = 0.f;
    float FiredFor = 0.f;
    bool bMythicWorks = false, bUseRifle = false;
    float NextArm = 0.f;
    float NextLeap = 0.f, LeapUntil = 0.f;

    float ZeroSince = 0.f;
    bool bDown = false;
    float DownAt = 0.f, DownHurtAt = 0.f, DownHealth = 0.f, NextGetUp = 0.f;
    int TimesUp = 0;
    bool bHacked = false, bHackedUp = false;
    uint8 OwnTeam = 0;
    TWeakObjectPtr<AFortPlayerPawnAthena> Master{ -1, 0 };
};

static std::vector<FUnit> Units;
static int GBossFaults = 0;

static const FUnitSpec& SpecOf(const FUnit& U) { return UnitSpecs[U.Route.Unit]; }

static V3 PointOf(const FUnit& U, int Index)
{
    const FPatrolPoint& P = U.Route.Points[Index % U.Route.Count];
    V3 O;
    O.X = P.X; O.Y = P.Y; O.Z = P.Z;
    return O;
}

static bool IsHacked(void* Pawn)
{
    for (auto& U : Units)
        if (U.bHacked && U.State == 2 && (void*)U.Pawn.Get() == Pawn)
            return true;
    return false;
}

static AFortPlayerStateAthena* StateOf(AFortPlayerControllerAthena* Ctrl)
{
    return Ctrl ? (AFortPlayerStateAthena*)Ctrl->PlayerState : nullptr;
}

static void CollectNPCs(std::vector<FAgent>& Out)
{
    for (auto& U : Units)
    {
        if (U.State != 2)
            continue;
        auto Pawn = U.Pawn.Get();
        if (!Pawn || !U.bReady)
            continue;
        FAgent A;
        A.Pawn = Pawn;
        A.Ctrl = U.Ctrl;
        A.PS = StateOf(U.Ctrl);
        A.Health = Pawn->GetHealth();
        if (A.Health <= 0.f)
            continue;
        A.Loc = ToV(Pawn->K2_GetActorLocation());
        A.bNPC = true;
        Out.push_back(A);
    }
}

static void FillUnits()
{
    if (!Units.empty())
        return;
    auto Add = [](const FRoute& R) { FUnit U; U.Route = R; Units.push_back(U); };
    for (auto& R : BossRoutes)
        Add(R);
    const int PerBase = FConfiguration::HenchmenPerPOI;
    int N = 0;
    for (auto& R : DoomGuardRoutes)
        if (N++ < PerBase) Add(R);
    N = 0;
    for (auto& R : StarkGuardRoutes)
        if (N++ < PerBase) Add(R);
    N = 0;
    for (auto& R : ShadowGuardRoutes)
        if (N++ < PerBase) Add(R);
    if ((int)Units.size() > FConfiguration::MaxNPCs)
        Units.resize((size_t)(std::max)(0, (int)FConfiguration::MaxNPCs));
}

static bool AskFor(FUnit& U, float Now)
{
    auto World = UWorld::GetWorld();
    auto AISystem = World ? (UAthenaAISystem*)World->AISystem : nullptr;
    if (!AISystem || !AISystem->AISpawner)
        return false;
    const FUnitSpec& S = SpecOf(U);

    std::wstring Path;
    if (U.bStandIn)
        Path = L"/Game/Athena/AI/Phoebe/BP_AISpawnerData_Phoebe.BP_AISpawnerData_Phoebe_C";
    else
    {
        const std::wstring File = std::wstring(L"BP_AIBotSpawnerData_Gasket_") + (S.File ? S.File : S.Data);
        Path = std::wstring(L"/Gasket/AISpawnerData/") + S.Data + L"/" + File + L"." + File + L"_C";
    }
    auto Class = FindObject<UClass>(Path.c_str());
    if (!Class)
    {
        LogLine("[Boss] %s: spawner data %s NOT FOUND.", S.Name, std::string(Path.begin(), Path.end()).c_str());
        return false;
    }
    auto Components = UFortAthenaAISpawnerData::CreateComponentListFromClass(Class, World);
    if (!Components)
        return false;

    FTransform Transform{};
    FVector At = ToF(PointOf(U, 0));
    At.Z = At.Z + 60.0;
    Transform.Translation = At;
    FVector Scale = FVector(1, 1, 1);
    Transform.Scale3D = Scale;
    U.State = 1;
    U.AskedAt = Now;
    return AISystem->AISpawner->RequestSpawn(Components, Transform) >= 0;
}

static bool AskForRaw(FUnit& U, float Now)
{
    return AskFor(U, Now);
}

static bool AskForGuarded(FUnit& U, float Now)
{
    __try
    {
        return AskForRaw(U, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        GBossFaults++;
        return false;
    }
}

static void NextTry(FUnit& U)
{
    if (!U.bStandIn && FConfiguration::bBossStandIns)
    {
        U.bStandIn = true;
        U.State = 0;
        LogLine("[Boss] %s: the game did not deliver it -- a bot in the same outfit takes its place.", SpecOf(U).Name);
        return;
    }
    U.State = 4;
    LogLine("[Boss] %s: could not be created.", SpecOf(U).Name);
}

static void ClaimArrivals(UWorld* World, float Now)
{
    TArray<AActor*> Pawns;
    UGameplayStatics::GetAllActorsOfClass(World, AFortPlayerPawnAthena::StaticClass(), &Pawns);
    for (int i = 0; i < Pawns.Num(); i++)
    {
        auto Pawn = (AFortPlayerPawnAthena*)Pawns[i];
        if (!Pawn || NPCs::IsNPC(Pawn) || !Pawn->Controller)
            continue;
        auto Ctrl = (AFortPlayerControllerAthena*)Pawn->Controller;
        if (((AActor*)Ctrl)->IsA<AFortPlayerControllerAthena>() || Brains.count((void*)Ctrl))
            continue;
        const V3 At = ToV(Pawn->K2_GetActorLocation());
        FUnit* Mine = nullptr;
        double Best = 900.0;
        for (auto& U : Units)
        {
            if (U.State != 1)
                continue;
            const double D = Dist3D(At, PointOf(U, 0));
            if (D < Best)
            {
                Best = D;
                Mine = &U;
            }
        }
        if (!Mine)
            continue;
        NPCs::Mark(Pawn);
        NPCs::Mark(Ctrl);
        if (auto PS = StateOf(Ctrl))
            NPCs::Mark(PS);
        Mine->State = 2;
        Mine->Pawn = TWeakObjectPtr<AFortPlayerPawnAthena>(Pawn);
        Mine->Ctrl = Ctrl;
        Mine->LastLoc = At;
        Mine->ReadyAt = Now + 1.f;
    }
    Pawns.Free();
}

static void SpawnBosses()
{
    if (!FConfiguration::bSpawnBossesAndHenchmen || !bBusDeparted)
        return;
    auto World = UWorld::GetWorld();
    if (!World || !World->GameState || !World->AuthorityGameMode)
        return;
    const float Now = (float)UGameplayStatics::GetTimeSeconds(World);
    if (Units.empty())
    {
        FillUnits();
        LogLine("[Boss] Creating %zu boss(es) and guard(s).", Units.size());
    }

    static float NextAsk = 0.f;
    bool bWaiting = false;
    for (auto& U : Units)
    {
        if (U.State == 1)
        {
            if (Now - U.AskedAt > 12.f)
                NextTry(U);
            else
                bWaiting = true;
        }
    }
    if (Now >= NextAsk)
    {
        for (auto& U : Units)
        {
            if (U.State != 0)
                continue;
            NextAsk = Now + 0.4f;
            if (!AskForGuarded(U, Now))
                NextTry(U);
            else
                bWaiting = true;
            break;
        }
    }
    if (bWaiting)
        ClaimArrivals(World, Now);

    auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
    for (auto& U : Units)
        if (U.State == 2 && U.Pawn.Get())
            if (auto PS = StateOf(U.Ctrl))
                NPCs::Mark(PS);
    if (GameMode->HasAlivePlayers())
        for (int i = GameMode->AlivePlayers.Num() - 1; i >= 0; i--)
            if (NPCs::IsNPC(GameMode->AlivePlayers[i]))
                GameMode->AlivePlayers.Remove(i);
}

static UCustomCharacterPart** PartsOf(AFortPlayerStateAthena* PS)
{
    return PS && PS->HasCharacterData() ? (UCustomCharacterPart**)((uint8_t*)&PS->CharacterData + 0x08) : nullptr;
}

static int DressUnit(AFortPlayerPawnAthena* Pawn, AFortPlayerStateAthena* PS, const FUnitSpec& S)
{
    UCustomCharacterPart* Chosen[6] = {};
    auto Take = [&](const UCustomCharacterPart* Part)
    {
        if (Part && (int)Part->CharacterPartType < 6)
            Chosen[(int)Part->CharacterPartType] = const_cast<UCustomCharacterPart*>(Part);
    };

    auto Character = FindObject<UAthenaCharacterItemDefinition>(S.Outfit);
    auto Hero = Character ? Character->HeroDefinition : nullptr;
    if (Hero && Hero->HasSpecializations())
        for (int h = 0; h < Hero->Specializations.Num(); h++)
            if (auto Spec = (UFortHeroSpecialization*)Hero->Specializations[h].Get())
                for (int i = 0; i < Spec->CharacterParts.Num(); i++)
                    Take((UCustomCharacterPart*)Spec->CharacterParts[i].Get());
    for (auto Path : S.ExtraParts)
        if (Path)
            Take(FindObject<UCustomCharacterPart>(Path));

    int Worn = 0;
    for (int i = 0; i < 6; i++)
    {
        if (!Chosen[i])
            continue;
        Worn++;
        uint8 Type = (uint8)i;
        Pawn->ServerChoosePart(Type, Chosen[i]);
    }
    if (!Worn)
        return 0;

    if (auto Parts = PartsOf(PS))
    {
        for (int i = 0; i < 6; i++)
            Parts[i] = Chosen[i];
        auto Library = (UObject*)FindObject<UObject>(L"/Script/FortniteGame.Default__FortKismetLibrary");
        if (Library)
            if (auto Fn = Library->GetFunction("UpdatePlayerCustomCharacterPartsVisualization"))
                Library->Call<void>(Fn, PS);
        PS->OnRep_CharacterData();
        PS->ForceNetUpdate();
    }
    return Worn;
}

static void SetMaxima(AFortPlayerPawnAthena* Pawn, float Health, float Shield)
{
    float H = Health, S = Shield;
    Pawn->SetMaxHealth(H);
    Pawn->SetHealth(H);
    if (auto Fn = Pawn->GetFunction("SetMaxShield"))
        Pawn->Call<void>(Fn, S);
    Pawn->SetShield(S);
}

static void KeepGuardHealth(FUnit& U, AFortPlayerPawnAthena* Pawn, bool bFresh)
{
    if (SpecOf(U).bBoss)
        return;
    float Full = FConfiguration::GuardHealth, None = 0.f;
    if (fabsf(Pawn->GetMaxHealth() - Full) > 0.5f)
    {
        float Health = bFresh ? Full : (std::min)(Pawn->GetHealth(), Full);
        Pawn->SetMaxHealth(Full);
        Pawn->SetHealth(Health);
    }
    else if (bFresh && Pawn->GetHealth() < Full)
        Pawn->SetHealth(Full);
    if (Pawn->GetShield() > 0.f)
        Pawn->SetShield(None);
    U.MaxHealth = Full;
}

static void PrepareUnit(FUnit& U, AFortPlayerPawnAthena* Pawn, AFortGameStateAthena* GameState, AFortGameMode* GameMode, float Now)
{
    U.bReady = true;
    const FUnitSpec& S = SpecOf(U);
    auto PS = StateOf(U.Ctrl);

    FAgent A;
    A.Pawn = Pawn;
    A.Ctrl = U.Ctrl;
    A.PS = PS;
    A.bNPC = true;

    static uint8 Team = 0;
    if (!Team)
        Team = AllocateFreeTeam(GameState);
    if (PS && PS->HasTeamIndex())
    {
        uint8 Value = Team;
        PS->TeamIndex = Value;
        U.OwnTeam = Value;
        if (PS->HasSquadId())
        {
            PS->SquadId = Value;
            PS->OnRep_SquadId();
        }
    }

    const float NativeMax = Pawn->GetMaxHealth();
    if (U.bStandIn || (S.bBoss && NativeMax <= 100.5f && Pawn->GetShield() <= 100.5f))
        SetMaxima(Pawn, S.Health * FConfiguration::BossHealthScale, S.Shield * FConfiguration::BossHealthScale);
    if (!S.bBoss)
    {
        if (auto Fn = Pawn->GetFunction("SetMaxShield"))
            Pawn->Call<void>(Fn, 0.f);
        KeepGuardHealth(U, Pawn, true);
    }

    if (U.bStandIn && PS)
    {
        const std::string Name(S.Name);
        const std::wstring Wide(Name.begin(), Name.end());
        GameMode->ChangeName(U.Ctrl, FString(Wide.c_str()), true);
        PS->OnRep_PlayerName();
    }

    const int Worn = DressUnit(Pawn, PS, S);
    U.NextDress = Now + 2.f;

    auto Bag = BagOf(A);
    int Missing = 0;
    for (auto Path : S.Guns)
    {
        if (!Path)
            continue;
        auto Def = FindItemDefByName(Path);
        if (!Def)
            Missing++;
        else if (Bag && !FindInBag(Bag, Def))
        {
            int Clip = 30;
            if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
                if (auto GunStats = AFortInventory::GetStats(Gun))
                    Clip = GunStats->ClipSize;
            Bag->GiveItem(Def, 1, Clip);
        }
    }
    if (S.bBoss && !S.bMelee && Bag)
        if (auto Rifle = FindItemDefByName(GUN(L"WID_Assault_AutoHigh_Athena_SR_Ore_T03")))
            Bag->GiveItem(Rifle, 1, 30);

    FBrain& B = Brains[(void*)U.Ctrl];
    B = FBrain{};
    B.Pawn = (void*)Pawn;
    B.bNPC = true;
    B.bMelee = S.bMelee;
    B.Level = S.bBoss ? 2 : 1;
    B.Style = Style_Aggressive;
    ApplyStyle(B);
    B.LandedAt = Now;

    U.LastHealth = Pawn->GetHealth();
    U.LastShield = Pawn->GetShield();
    U.MaxHealth = Pawn->GetMaxHealth();
    U.NextSpecial = Now + 8.f;
    LogLine("[Boss] %s is on its round%s: health %.0f, shield %.0f, controller %s, player state %s, %d outfit part(s), %d missing item(s).", S.Name, U.bStandIn ? " (stand-in)" : "", U.LastHealth,
            U.LastShield, BotClassName((UObject*)U.Ctrl).c_str(), PS ? "yes" : "NO", Worn, Missing);
}

static void DropUnitLoot(FUnit& U)
{
    const FUnitSpec& S = SpecOf(U);
    auto AlreadyThere = [&](const UFortItemDefinition* Def)
    {
        TArray<AActor*> Found;
        UGameplayStatics::GetAllActorsOfClass(UWorld::GetWorld(), AFortPickupAthena::StaticClass(), &Found);
        bool bThere = false;
        for (int i = 0; i < Found.Num() && !bThere; i++)
        {
            auto P = (AFortPickupAthena*)Found[i];
            bThere = P && P->PrimaryPickupItemEntry.ItemDefinition == Def && Dist3D(ToV(P->K2_GetActorLocation()), U.LastLoc) < 1500.0;
        }
        Found.Free();
        return bThere;
    };
    int Dropped = 0;
    auto Drop = [&](const wchar_t* Path, int Count, bool bOnlyOne = false)
    {
        auto Def = Path ? FindItemDefByName(Path) : nullptr;
        if (!Def || (bOnlyOne && AlreadyThere(Def)))
            return;
        int Clip = 0;
        if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
            if (auto GunStats = AFortInventory::GetStats(Gun))
                Clip = GunStats->ClipSize;
        V3 At = Ahead(U.LastLoc, Rnd(0.0, 360.0), Rnd(40.0, 130.0));
        At.Z += 80.0;
        AFortInventory::SpawnPickup(ToF(At), Def, Count, Clip, EFortPickupSourceTypeFlag::GetAI(), EFortPickupSpawnSource::GetNPCElimination());
        Dropped++;
    };
    for (auto Path : S.Drops)
        Drop(Path, 1, true);
    if (!S.bBoss)
        Drop(S.Guns[0], 1);
    if (S.bMelee)
        Drop(L"/HighTower/Items/Wasabi/Claws/CoreBR/WID_HighTower_Wasabi_Claws_CoreBR.WID_HighTower_Wasabi_Claws_CoreBR", 1, true);
    Drop(L"AthenaAmmoDataBulletsMedium", S.bBoss ? 60 : 20);
    Drop(L"Athena_ShieldSmall", S.bBoss ? 6 : 2);
    LogLine("[Boss] %s is down -- %d item(s) dropped at X=%.0f Y=%.0f Z=%.0f.", S.Name, Dropped, U.LastLoc.X, U.LastLoc.Y, U.LastLoc.Z);
}

static void ReadDamage(FUnit& U, const FAgent& A, bool& bNew)
{
    bNew = false;
    if (!A.Pawn->HasDamagers())
        return;
    auto& Damagers = A.Pawn->Damagers;
    if (Damagers.Num() <= 0 || !Damagers.GetData())
        return;
    int Total = 0;
    if (auto Last = WhoJustHurt((void*)A.Ctrl, A.PS, A.Pawn, Total))
    {
        bNew = true;
        BotLastDamager[(void*)A.Ctrl] = { (void*)Last, GStormTick };
    }
}

static bool HasHurt(const FAgent& A, const FAgent& T)
{
    if (!A.PS || !T.Pawn->HasDamagers())
        return false;
    auto& Damagers = T.Pawn->Damagers;
    for (int d = 0; d < Damagers.Num() && Damagers.GetData(); d++)
        if (ResolveDamagerState(Damagers.Get(d, DamagerInfoSize()).DamageCauser) == A.PS)
            return true;
    return false;
}

static void PickBossWeapon(FUnit& U, FBrain& B, const FAgent& A, const FAgent& T, float Now)
{
    const FUnitSpec& S = SpecOf(U);
    if (!S.bBoss)
    {
        if (auto Gun = FindItemDefByName(S.Guns[0]))
            Equip(B, A, Gun);
        return;
    }
    static float LastTick = 0.f, Delta = 0.f;
    if (Now != LastTick)
    {
        Delta = Now - LastTick;
        LastTick = Now;
    }
    if (!U.bMythicWorks && !U.bUseRifle)
    {
        if (B.bFiring && B.bSees && Delta < 1.f)
            U.FiredFor += Delta;
        if (HasHurt(A, T))
            U.bMythicWorks = true;
        else if (U.FiredFor > 10.f)
        {
            U.bUseRifle = true;
            LogLine("[Boss] %s: ten seconds of fire without a hit -- it takes its rifle.", S.Name);
        }
    }
    if (U.bUseRifle)
    {
        Equip(B, A, FindItemDefByName(GUN(L"WID_Assault_AutoHigh_Athena_SR_Ore_T03")));
        return;
    }
    if (S.Guns[1] && Now >= U.NextSpecial && !B.bFiring && Dist3D(A.Loc, T.Loc) > 500.0)
    {
        U.SpecialUntil = Now + 3.f;
        U.NextSpecial = Now + (float)Rnd(9.0, 15.0);
    }
    auto Want = FindItemDefByName(Now < U.SpecialUntil ? S.Guns[1] : S.Guns[0]);
    if (Want && Want != B.Held && !B.bFiring)
    {
        Equip(B, A, Want);
        B.NextShot = Now + 0.4f;
    }
}

static bool LeapAt(FUnit& U, FBrain& B, const FAgent& A, const FAgent& T, float Now)
{
    auto Legs = A.Pawn->CharacterMovement;
    if (Now < U.NextLeap || !Legs || !Legs->HasMovementMode() || Legs->MovementMode != 1)
        return false;
    const double Flat = Dist2D(A.Loc, T.Loc), High = T.Loc.Z - A.Loc.Z;
    if (Flat > 2600.0 || High > (double)FConfiguration::WolverineLeapHeight || Dist3D(A.Loc, T.Loc) < 280.0)
        return false;

    double Gravity = 980.0;
    if (auto Fn = Legs->GetFunction("GetGravityZ"))
        Gravity = fabs((double)Legs->Call<float>(Fn));
    if (!(Gravity > 100.0 && Gravity < 10000.0))
        Gravity = 980.0;

    const double Apex = (std::max)(High, 0.0) + 200.0;
    V3 Head = A.Loc, Above = A.Loc;
    Head.Z += 100.0;
    Above.Z += Apex;
    const FLook Roof = LookAlong((AActor*)A.Pawn, Head, Above);
    if (Roof.bHit && !AgentOf((void*)Roof.Actor))
    {
        U.NextLeap = Now + 0.5f;
        StartBreak(B, A, Roof.Actor, Now);
        return false;
    }

    const double Up = sqrt(2.0 * Gravity * Apex);
    const double Time = Up / Gravity + sqrt(2.0 * (Apex - High) / Gravity);
    const double Forward = (std::min)(2600.0, (std::max)(0.0, Flat - 80.0) / Time);
    const V3 Way = Ahead(V3{}, YawTo(A.Loc, T.Loc), Forward);
    LetGo(B, A);
    FaceYaw(A, YawTo(A.Loc, T.Loc));
    A.Pawn->LaunchCharacterJump(FVector(Way.X, Way.Y, Up), true, true, true, true);
    U.LeapUntil = Now + (float)Time + 0.3f;
    U.NextLeap = Now + (float)Time + (float)Rnd(2.5, 4.0);
    B.Move.bGaveUp = false;
    static int Said = 0;
    if (++Said <= 20)
        LogLine("[Boss] Wolverine leaps at '%s': %.1f m away, %.1f m higher.", SafeNameOf(T.PS).c_str(), Flat / 100.0, High / 100.0);
    return true;
}

static void Claw(FBrain& B, const FAgent& A, const FAgent& T, float Now)
{
    FaceYaw(A, YawTo(A.Loc, T.Loc), atan2(T.Loc.Z - A.Loc.Z, (std::max)(1.0, Dist2D(A.Loc, T.Loc))) * 57.29577951308232);
    if (Now < B.NextSwing)
        return;
    B.NextSwing = Now + 0.55f;
    LetGo(B, A);
    A.Pawn->PawnStartFire(0);
    B.bFiring = true;
}

static bool MeleeFight(FUnit& U, FBrain& B, const FAgent& A, const FAgent& T, float Now)
{
    const double Distance = Dist3D(A.Loc, T.Loc), Flat = Dist2D(A.Loc, T.Loc), High = T.Loc.Z - A.Loc.Z;
    if (Now < U.LeapUntil)
    {
        const bool bFlying = A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasMovementMode() && A.Pawn->CharacterMovement->MovementMode == 3;
        if (bFlying)
        {
            const double Left = (std::max)(0.15, (double)(U.LeapUntil - 0.3f - Now));
            const V3 Way = Ahead(V3{}, YawTo(A.Loc, T.Loc), (std::min)(2600.0, (std::max)(0.0, Flat - 60.0) / Left));
            FVector Velocity = A.Pawn->CharacterMovement->Velocity;
            Velocity.X = Way.X;
            Velocity.Y = Way.Y;
            A.Pawn->CharacterMovement->Velocity = Velocity;
            if (Distance < 300.0)
                Claw(B, A, T, Now);
            else
                FaceYaw(A, YawTo(A.Loc, T.Loc));
            return true;
        }
        if (Now > U.LeapUntil - 0.3f)
            U.LeapUntil = 0.f;
    }

    if (TickBreak(B, A, Now))
        return true;
    if (auto Claws = FindItemDefByName(WOLVERINE_CLAWS))
        Equip(B, A, Claws);
    GoTo(B, B.bSees ? T.Loc : B.LastSeen, 90.0);
    if (Distance < 260.0 && B.bSees)
    {
        Claw(B, A, T, Now);
        return false;
    }
    LetGo(B, A);

    const bool bStuck = B.Move.bGaveUp;
    if ((High > 150.0 || bStuck || (Flat > 700.0 && Chance(0.01))) && LeapAt(U, B, A, T, Now))
        return true;

    if (Now >= B.NextNoise && Flat < 900.0)
    {
        B.NextNoise = Now + 0.4f;
        V3 Eyes = A.Loc, To = T.Loc;
        Eyes.Z += 40.0;
        if (High > 200.0 && Flat > 150.0)
            To.Z = Eyes.Z;
        const FLook W = LookAlong((AActor*)A.Pawn, Eyes, To);
        if (IsSolid(W) && W.Distance < 260.0)
            StartBreak(B, A, W.Actor, Now);
    }
    return false;
}

static void TickUnit(FUnit& U, FBrain& B, const FAgent& A, float Now)
{
    const FUnitSpec& S = SpecOf(U);
    PrepareController(B, A, Now);
    U.LastLoc = A.Loc;

    if (U.NextDress > 0.f && Now >= U.NextDress)
    {
        auto Parts = PartsOf(A.PS);
        const bool bDressed = Parts && Parts[1];
        U.NextDress = !bDressed && ++U.DressTries < 5 ? Now + 2.f : 0.f;
        if (!bDressed)
        {
            const int Worn = DressUnit(A.Pawn, A.PS, S);
            LogLine("[Boss] %s had lost its outfit -- put back %d part(s) (try %d).", S.Name, Worn, U.DressTries);
        }
    }

    if (A.Pawn->HasCharacterMovement() && A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasMovementMode() && A.Pawn->CharacterMovement->MovementMode == 0)
    {
        uint8 Walking = 1, Custom = 0;
        A.Pawn->CharacterMovement->SetMovementMode(Walking, Custom);
    }

    bool bHit = false;
    ReadDamage(U, A, bHit);
    const float Shield = A.Pawn->GetShield();
    const bool bOutside = A.Pawn->HasbIsInsideSafeZone() && !A.Pawn->bIsInsideSafeZone;
    if (bOutside && !bHit && A.Health < U.LastHealth && Shield >= U.LastShield - 0.1f)
    {
        float Back = U.LastHealth;
        A.Pawn->SetHealth(Back);
        B.LastTotal = Back + Shield;
    }
    else
        TickPain(B, A, Now);
    if (S.bMelee && Now - B.HurtAt > 6.f && A.Pawn->GetHealth() < U.MaxHealth)
    {
        float More = (std::min)(U.MaxHealth, A.Pawn->GetHealth() + FConfiguration::WolverineHealPerSecond / (float)FConfiguration::MaxTickRate);
        A.Pawn->SetHealth(More);
        B.LastTotal = More + Shield;
    }
    U.LastHealth = A.Pawn->GetHealth();
    U.LastShield = Shield;

    auto Master = U.bHacked ? U.Master.Get() : nullptr;
    const V3 MasterAt = Master ? ToV(Master->K2_GetActorLocation()) : V3{};
    double Away = 1e18;
    if (Master)
        Away = Dist2D(A.Loc, MasterAt);
    else if (U.bHacked)
        Away = 0.0;
    else
        for (int i = 0; i < U.Route.Count; i++)
            Away = (std::min)(Away, Dist2D(A.Loc, PointOf(U, i)));
    const double Leash = S.bMelee ? 9000.0 : FConfiguration::BossLeash;
    if (Away > Leash)
    {
        if (B.Target)
            DropTarget(B, A);
        U.SearchUntil = 0.f;
        B.NextSearch = Now + 4.f;
    }

    const bool bHadTarget = B.Target != nullptr;
    const V3 Lost = B.LastSeen;
    TickEyes(B, A, Now, (double)FConfiguration::BossSightRange, S.bMelee ? 15.0 : 6.0);
    if (bHadTarget && !B.Target && AgentByPawn.size() > 1 && Away <= Leash)
    {
        U.SearchAt = Lost;
        U.SearchUntil = Now + 10.f;
    }

    B.Move.bYaw = false;
    const FAgent* T = AgentOf(B.Target);
    if (T)
    {
        U.WaitUntil = 0.f;
        if (S.bMelee)
        {
            if (MeleeFight(U, B, A, *T, Now))
                return;
        }
        else
        {
            PickBossWeapon(U, B, A, *T, Now);
            TickFight(B, A, false, Now);
        }
        SetBotSpeed(A, S.bMelee ? FConfiguration::BotSprintSpeed * 1.1f : FConfiguration::BotRunSpeed);
        if (B.Move.bGoal || B.Move.bYaw)
            Steer(B, A, Now, S.bMelee);
        return;
    }
    LetGo(B, A);

    if (S.bMelee)
        B.Break = TWeakObjectPtr<AActor>(-1, 0);

    if (Now >= U.NextArm && !B.Break.Get())
    {
        U.NextArm = Now + 1.f;
        auto Gun = FindItemDefByName(U.bUseRifle ? GUN(L"WID_Assault_AutoHigh_Athena_SR_Ore_T03") : S.Guns[0]);
        static int Missing = 0;
        if (Gun && !Equip(B, A, Gun) && ++Missing <= 5)
            LogLine("[Boss] %s: its weapon is not in its bag.", S.Name);
    }

    if (Now >= B.NextNoise)
        for (auto& N : Noises)
        {
            const FAgent* From = AgentOf(N.Source);
            if (!N.bShot || !From || From->bNPC || Dist3D(A.Loc, N.At) > 4000.0)
                continue;
            B.NextNoise = Now + 6.f;
            U.SearchAt = N.At;
            U.SearchUntil = Now + 10.f;
            break;
        }

    if (Now < U.SearchUntil)
    {
        if (Dist2D(A.Loc, U.SearchAt) < 250.0 || B.Move.bGaveUp)
        {
            B.Move.bGaveUp = false;
            if (Now >= U.LookAt)
            {
                U.LookAt = Now + 1.2f;
                FaceYaw(A, Rnd(-180.0, 180.0));
            }
            return;
        }
        GoTo(B, U.SearchAt, 200.0);
        SetBotSpeed(A, FConfiguration::BotRunSpeed);
        Steer(B, A, Now, true);
        return;
    }

    if (Master)
    {
        if (B.Move.bGaveUp)
            B.Move.bGaveUp = false;
        if (Away > 450.0)
        {
            GoTo(B, MasterAt, 300.0);
            SetBotSpeed(A, Away > 1200.0 ? FConfiguration::BotSprintSpeed : FConfiguration::BotRunSpeed);
            Steer(B, A, Now, true);
        }
        return;
    }

    if (Now < U.WaitUntil)
    {
        if (Now >= U.LookAt)
        {
            U.LookAt = Now + (float)Rnd(1.5, 3.0);
            FaceYaw(A, Rnd(-180.0, 180.0));
        }
        return;
    }
    const V3 Point = PointOf(U, U.Next);
    if (Dist2D(A.Loc, Point) < 150.0 || B.Move.bGaveUp)
    {
        B.Move.bGaveUp = false;
        U.Next = (U.Next + 1) % U.Route.Count;
        if (U.Route.Count < 2 || Chance(0.35))
            U.WaitUntil = Now + (float)Rnd(2.0, 5.0);
        return;
    }
    GoTo(B, Point, 120.0);
    SetBotSpeed(A, Away > 1500.0 ? FConfiguration::BotRunSpeed : 230.f);
    Steer(B, A, Now, true);
}

static void TickUnitGuarded(FUnit& U, FBrain& B, const FAgent& A, float Now)
{
    __try
    {
        TickUnit(U, B, A, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        GBossFaults++;
        B.MuteUntil = Now + 2.f;
    }
}

static void JoinHacker(FUnit& U, AFortPlayerPawnAthena* Pawn, float Now)
{
    auto Flag = FieldFlag((UObject*)Pawn, "bIsConverted");
    if (U.bHacked || !Flag || !*Flag)
        return;
    U.bHacked = true;
    auto Hacker = (AFortPlayerControllerAthena*)FieldObject((UObject*)Pawn, "HackingPlayer");
    auto HackerState = StateOf(Hacker);
    if (Hacker && Hacker->Pawn)
        U.Master = TWeakObjectPtr<AFortPlayerPawnAthena>((AFortPlayerPawnAthena*)Hacker->Pawn);
    auto PS = StateOf(U.Ctrl);
    if (PS && HackerState && PS->HasTeamIndex() && HackerState->HasTeamIndex())
    {
        uint8 Team = (uint8)HackerState->TeamIndex;
        PS->TeamIndex = Team;
    }
    LogLine("[Boss] %s was hacked by '%s'%s.", SpecOf(U).Name, HackerState ? SafeNameOf(HackerState).c_str() : "?", IsKnocked(Pawn) ? " while on the ground" : "");
}

static void BackInTheFight(FUnit& U, FBrain& B, AFortPlayerPawnAthena* Pawn, float Now)
{
    U.bDown = false;
    U.bHackedUp = U.bHacked;
    U.ZeroSince = 0.f;
    U.LastHealth = Pawn->GetHealth();
    U.LastShield = Pawn->GetShield();
    U.NextArm = Now + 0.5f;
    U.NextDress = Now + 1.f;
    U.LeapUntil = 0.f;
    B.Held = nullptr;
    B.Target = nullptr;
    B.LastTotal = U.LastHealth + U.LastShield;
    B.NextPrepare = 0.f;
    B.MuteUntil = Now + 1.2f;
}

static void TickDown(FUnit& U, FBrain& B, AFortPlayerPawnAthena* Pawn, float Now)
{
    const float Health = Pawn->GetHealth();
    if (!U.bDown)
    {
        U.bDown = true;
        U.DownAt = Now;
        U.DownHurtAt = Now;
        U.DownHealth = Health;
        U.NextGetUp = 0.f;
        if (B.bFiring)
        {
            B.bFiring = false;
            Pawn->PawnStopFire(0);
        }
        B.Target = nullptr;
        BotCombatTarget.erase((void*)Pawn);
        LogLine("[KO] %s is on the ground: it keeps its loot, and gets up in %.0f s if nobody finishes it.", SpecOf(U).Name, FConfiguration::KnockedSeconds);
    }
    U.LastLoc = ToV(Pawn->K2_GetActorLocation());

    if (U.bHackedUp)
        return;

    static std::map<void*, float> NextBleed;
    float& Bleed = NextBleed[(void*)Pawn];
    if (Now >= Bleed && Now - U.DownAt > 0.3f)
    {
        Bleed = Now + 1.f;
        RemoveEffectsNamed(AbilitiesOf(StateOf(U.Ctrl)), "DBNO_Bleed");
    }
    if (Now - U.DownAt < 0.5f)
    {
        U.DownHealth = Health;
        return;
    }
    if (Health < U.DownHealth - 2.f)
        U.DownHurtAt = Now;
    float More = (std::min)((std::max)(Health, 100.f), Health + 100.f / FConfiguration::KnockedSeconds / (float)FConfiguration::MaxTickRate);
    if (Health > 0.f && More > Health && Now - U.DownHurtAt > 1.f)
        Pawn->SetHealth(More);
    U.DownHealth = Pawn->GetHealth();

    if (auto Fn = Pawn->GetFunction("GetDBNOHoister"))
        if (Pawn->Call<AActor*>(Fn))
        {
            U.DownHurtAt = Now;
            return;
        }
    const bool bHackedNow = U.bHacked;
    if (!bHackedNow && (Now - U.DownAt < FConfiguration::KnockedSeconds || Now - U.DownHurtAt < FConfiguration::KnockedCalm))
        return;
    if (Now < U.NextGetUp || Health <= 0.f)
        return;
    U.NextGetUp = Now + 1.f;
    const float Full = (std::max)(U.MaxHealth, 100.f);
    if (GetUpAgain(Pawn, bHackedNow ? Full : Full * FConfiguration::GetUpHealth))
    {
        U.TimesUp++;
        LogLine("[KO] %s got up again (%d time(s)).", SpecOf(U).Name, U.TimesUp);
        BackInTheFight(U, B, Pawn, Now);
    }
}

static void TickDownGuarded(FUnit& U, FBrain& B, AFortPlayerPawnAthena* Pawn, float Now)
{
    __try
    {
        TickDown(U, B, Pawn, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        GBossFaults++;
    }
}

static void PrepareUnitGuarded(FUnit& U, AFortPlayerPawnAthena* Pawn, AFortGameStateAthena* GameState, AFortGameMode* GameMode, float Now)
{
    __try
    {
        PrepareUnit(U, Pawn, GameState, GameMode, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        GBossFaults++;
    }
}

static void LogBossStatus()
{
    int Alive = 0, Down = 0, Hacked = 0, Dead = 0, Missing = 0, Fighting = 0, StandIns = 0;
    std::string Bosses;
    for (auto& U : Units)
    {
        if (U.State == 2) Alive++;
        if (U.State == 3) Dead++;
        if (U.State == 2 && U.bDown) Down++;
        if (U.State == 2 && U.bHacked) Hacked++;
        if (U.State == 4) Missing++;
        if (U.State == 2 && U.bStandIn) StandIns++;
        auto It = Brains.find((void*)U.Ctrl);
        const bool bFights = U.State == 2 && It != Brains.end() && It->second.Target;
        if (bFights) Fighting++;
        if (SpecOf(U).bBoss)
        {
            char Line[128];
            snprintf(Line, sizeof(Line), " | %s: %s", SpecOf(U).Name, U.State == 2 ? (U.bDown ? "on the ground" : bFights ? "fighting" : "on its round") : U.State == 3 ? "dead" : U.State == 4 ? "MISSING" : "coming");
            Bosses += Line;
        }
    }
    LogLine("[Boss] alive %d (%d stand-in, %d on the ground, %d hacked) | dead %d | missing %d | fighting %d | faults %d%s", Alive, StandIns, Down, Hacked, Dead, Missing, Fighting, GBossFaults, Bosses.c_str());
}

struct FLeaver
{
    TWeakObjectPtr<AFortPlayerPawnAthena> Pawn{ -1, 0 };
    TWeakObjectPtr<UObject> Ctrl{ -1, 0 }, PS{ -1, 0 };
    uint8 Team = 0;
    float DiedAt = 0.f;
    int Step = 0;
    int Cards = 0;
    const char* Name = "";
};
static std::vector<FLeaver> Leavers;

static void NotifyFields(UObject* O, const char* Name)
{
    if (auto Fn = O->GetFunction(Name))
        O->Call<void>(Fn);
}

static int RemoveItsCards(UWorld* World, UObject* PS)
{
    static const UClass* CardClass = FindClass("BuildingGameplayActorSpawnChip");
    if (!CardClass || !PS)
        return 0;
    int Removed = 0;
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(World, CardClass, &Found);
    for (int i = 0; i < Found.Num(); i++)
    {
        auto Card = Found[i];
        auto Data = Card ? FieldFlag((UObject*)Card, "RebootCardReplicatedState") : nullptr;
        if (!Data)
            continue;
        bool bIts = false;
        for (int At = 0; At < 0x20 && !bIts; At += 8)
            bIts = *(UObject**)(Data + At) == PS;
        if (bIts)
        {
            Card->K2_DestroyActor();
            Removed++;
        }
    }
    Found.Free();
    return Removed;
}

static void LeaveTheSquad(FLeaver& L, UWorld* World, float Now)
{
    static const float Steps[] = { 0.f, 1.f, 3.f, 6.f, 10.f };
    if (L.Step >= 5 || Now - L.DiedAt < Steps[L.Step])
        return;
    const int Step = L.Step++;
    auto PS = (AFortPlayerStateAthena*)L.PS.Get();
    if (PS)
    {
        const int Squad = PS->HasSquadId() ? (int)(uint8)PS->SquadId : -1, Side = PS->HasTeamIndex() ? (int)(uint8)PS->TeamIndex : -1;
        if (L.Team && (Side != (int)L.Team || Squad != (int)L.Team))
        {
            uint8 Value = L.Team;
            if (PS->HasTeamIndex())
                PS->TeamIndex = Value;
            NotifyFields(PS, "OnRep_TeamIndex");
            if (PS->HasSquadId())
            {
                PS->SquadId = Value;
                PS->OnRep_SquadId();
            }
            PS->ForceNetUpdate();
            LogLine("[Boss] %s, hacked, is dead: it leaves the squad of its hacker (team %d, squad %d -> %d).", L.Name, Side, Squad, (int)L.Team);
        }
        L.Cards += RemoveItsCards(World, PS);
    }
    if (Step == 2)
        if (auto Body = L.Pawn.Get())
            ((AActor*)Body)->K2_DestroyActor();
    if (Step == 3)
        if (auto Ctrl = (AActor*)L.Ctrl.Get())
            Ctrl->K2_DestroyActor();
    if (Step == 4)
        LogLine("[Boss] %s was taken off the map: %d reboot card(s) of its own removed.", L.Name, L.Cards);
}

static void LeaveTheSquadGuarded(FLeaver& L, UWorld* World, float Now)
{
    __try
    {
        LeaveTheSquad(L, World, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        GBossFaults++;
    }
}

static void TickLeavers(UWorld* World, float Now)
{
    for (size_t i = 0; i < Leavers.size();)
    {
        LeaveTheSquadGuarded(Leavers[i], World, Now);
        if (Leavers[i].Step >= 5)
            Leavers.erase(Leavers.begin() + i);
        else
            i++;
    }
}

static void TickBosses(UWorld* World, AFortGameStateAthena* GameState, float Now)
{
    TickLeavers(World, Now);
    if (Units.empty())
        return;
    for (auto& U : Units)
    {
        if (U.State != 2)
            continue;
        auto Pawn = U.Pawn.Get();
        const bool bEmpty = Pawn && U.bReady && Pawn->GetHealth() <= 0.f;
        if (!bEmpty)
            U.ZeroSince = 0.f;
        else if (U.ZeroSince <= 0.f)
            U.ZeroSince = Now;
        const bool bDead = Pawn && U.bReady && IsDeadNow(Pawn) && (U.bDown || !IsKnocked(Pawn));
        if (!Pawn || bDead || (bEmpty && Now - U.ZeroSince > (U.bDown && Now - U.DownAt > 0.5f ? 0.1f : 0.6f)))
        {
            U.State = 3;
            if (Pawn)
            {
                U.LastLoc = ToV(Pawn->K2_GetActorLocation());
                BotCombatTarget.erase((void*)Pawn);
            }
            DropUnitLoot(U);
            BotLastDamager.erase((void*)U.Ctrl);
            Brains.erase((void*)U.Ctrl);
            if (U.bHacked && U.Ctrl)
            {
                FLeaver L;
                if (Pawn)
                    L.Pawn = TWeakObjectPtr<AFortPlayerPawnAthena>(Pawn);
                L.Ctrl = TWeakObjectPtr<UObject>((UObject*)U.Ctrl);
                if (auto State = StateOf(U.Ctrl))
                    L.PS = TWeakObjectPtr<UObject>((UObject*)State);
                L.Team = U.OwnTeam;
                L.DiedAt = Now;
                L.Name = SpecOf(U).Name;
                Leavers.push_back(L);
                U.Ctrl = nullptr;
            }
            continue;
        }
        if (!U.bReady)
        {
            if (Now >= U.ReadyAt)
                PrepareUnitGuarded(U, Pawn, GameState, (AFortGameMode*)World->AuthorityGameMode, Now);
            continue;
        }
        FBrain& B = Brains[(void*)U.Ctrl];
        JoinHacker(U, Pawn, Now);
        if (IsKnocked(Pawn))
        {
            TickDownGuarded(U, B, Pawn, Now);
            continue;
        }
        if (U.bDown)
        {
            float Full = (std::max)(U.MaxHealth, 100.f);
            if (U.bHacked && Pawn->GetHealth() < Full)
                Pawn->SetHealth(Full);
            LogLine("[KO] %s was put back on its feet by the game.", SpecOf(U).Name);
            BackInTheFight(U, B, Pawn, Now);
        }
        const FAgent* Found = AgentOf((void*)Pawn);
        if (!Found || bEmpty)
            continue;
        KeepGuardHealth(U, Pawn, false);
        const FAgent A = *Found;
        if (Now >= B.MuteUntil)
            TickUnitGuarded(U, B, A, Now);
    }

    static float Next = 0.f;
    if (Now >= Next)
    {
        Next = Now + 15.f;
        LogBossStatus();
    }
}

int SpawnBossesNow()
{
    int N = 0;
    if (Units.empty())
    {
        FillUnits();
        return (int)Units.size();
    }
    for (auto& U : Units)
    {
        if (U.State != 3 && U.State != 4)
            continue;
        const FRoute Route = U.Route;
        U = FUnit{};
        U.Route = Route;
        N++;
    }
    return N;
}

void ReportBosses()
{
    LogBossStatus();
    for (auto& U : Units)
        LogLine("[Boss] %-18s state %d%s at X=%.0f Y=%.0f Z=%.0f", SpecOf(U).Name, U.State, U.bStandIn ? " (stand-in)" : "", U.LastLoc.X, U.LastLoc.Y, U.LastLoc.Z);
}
