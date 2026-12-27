#include "pch.h"
#include "../Public/LauncherPipe.h"
#include "../Public/BotAI.h"
#include "../Public/LateGame.h"
#include "../Public/Grappler.h"
#include "../Public/AirAim.h"
#include "../Public/LowGravity.h"
#include "../Public/VenomGrab.h"
#include "../Public/Configuration.h"

#include "../Public/NPCs.h"

#include "../Public/PlaceDump.h"
#include "../Public/ServerConsole.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/BattleRoyaleGamePhaseLogic.h"

#include "../../FortniteGame/Public/FortWeapon.h"
#include "../../FortniteGame/Public/BuildingSMActor.h"
#include "../../FortniteGame/Public/FortLootPackage.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"

#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include <chrono>
#include <thread>
#include <map>
#include <set>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern bool GStormMapDataWasRepaired;
extern uint64_t CantBuild_;

uint8 ToDeathCause(AFortPlayerPawnAthena* Pawn, FGameplayTagContainer& DeathTags, bool bDBNO);

static void LogLine(const char* Fmt, ...)
{
    if (!FConfiguration::bBotLog || !Fmt)
        return;

    char Buffer[1024];

    va_list Args;
    va_start(Args, Fmt);
    vsnprintf(Buffer, sizeof(Buffer), Fmt, Args);
    va_end(Args);

    const size_t Length = strlen(Buffer);
    printf("%s%s", Buffer, (Length > 0 && Buffer[Length - 1] == '\n') ? "" : "\n");
    fflush(stdout);
}

void SetLoadedAmmo(UFortWorldItem* Item, int LoadedAmmo);

namespace BotAI
{
    static std::set<void*> ThankedBots;

    static std::set<void*> MovedToIsland;

    static std::set<void*> BTRetried;

    static int MoveResult_Failed = 0;
    static int MoveResult_AlreadyAtGoal = 0;
    static int MoveResult_Success = 0;
    static int MoveResult_Other = 0;

    static float BusCountdownStart = -1.f;
    static int LastBusSecondAnnounced = -1;

    static std::map<void*, int> BotCombatTick;

    static AFortInventory* EnsureBotInventory(AActor* BotControllerActor);

    static const UFortItemDefinition* FindItemDefByName(const wchar_t* name);

    static std::set<void*> LoadoutGiven;

    static std::map<void*, const UFortItemDefinition*> BotWeapons;

    static std::map<void*, AFortInventory*> BotInventories;

    static std::map<void*, int> BotWeaponClipSize;

    static std::set<void*> BotTeamsAssigned;

    static std::set<void*> PickaxeGiven;

    static std::map<void*, int> BotZoneMoveTick;

    static std::map<void*, float> BotLastZoneDistance;

    static std::map<void*, float> BotFacingYaw;

    struct FBotFireState
    {
        int ReactionTicksLeft = -1;
        int BurstTicksLeft = 0;
        int CooldownTicksLeft = 0;
        bool bFiring = false;

        int ReloadTicksLeft = 0;

        int RoundsSinceReload = 0;

        int LastSeenAmmo = -1;
    };

    static std::map<void*, FBotFireState> BotFire;

    static int GCombatEngagements = 0;
    static int GCombatBurstsFired = 0;
    static int GCombatBotOnBotHits = 0;

    static int GCombatNoWeapon = 0;

    static int GMagazinesRefilled = 0;

    static int GReloadsStarted = 0;

    static int GBotsMadeKillableAgain = 0;

    static int GWeaponsReissued = 0;

    static int GLocksMade = 0;
    static int GLocksEnded = 0;
    static int GBurstsCutOutOfSight = 0;
    static int GTicksHeldFireOutOfSight = 0;
    static int GAimDeliberateMisses = 0;
    static int GChaseHops = 0;
    static std::map<void*, std::string> BotLockedOnName;

    static std::map<void*, AFortPlayerPawnAthena*> BotCombatTarget;

    static std::map<void*, FVector> BotLastSeenSpot;

    static std::set<void*> BotStoppedForFight;

    static std::set<void*> BotHasFocus;

    static std::map<void*, std::pair<void*, int>> BotAmmoSeen;
    static std::map<void*, int> BotTriggerUpTick;
    static int GShotTicksOurs = 0;
    static int GShotTicksStray = 0;

    struct FBotAimRecord
    {
        double Yaw = 0.0;
        double Pitch = 0.0;
    };
    static std::map<void*, FBotAimRecord> BotIntendedAim;
    static int GAimChecks = 0;
    static int GAimHeld = 0;
    static double GAimOffSum = 0.0;
    static double GAimOffMax = 0.0;

    static int GHitsOnLockedTarget = 0;
    static int GHitsOnSomebodyElse = 0;

    static int GTerrainBlocks = 0;

    static const uint8 GamePhase_Aircraft = 2;
    static const uint8 GamePhase_SafeZones = 3;

    static bool PlayersAreProtected(AFortGameStateAthena* GameState)
    {
        if (!GameState || !GameState->HasGamePhase())
            return false;

        return GameState->GamePhase < GamePhase_Aircraft;
    }

    static std::set<void*> LandedBots;

    static bool AircraftPhaseReached()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return false;

        auto GS = (AFortGameStateAthena*)World->GameState;

        if (!GS->HasGamePhase())
            return true;

        return GS->GamePhase >= GamePhase_Aircraft;
    }

    static bool HasLanded(void* ControllerKey, AFortPlayerPawnAthena* Pawn)
    {
        if (!ControllerKey)
            return false;

        if (!AircraftPhaseReached())
            return false;

        if (LandedBots.find(ControllerKey) != LandedBots.end())
            return true;

        if (!Pawn)
            return false;

        bool bDropped = false;

        if (MovedToIsland.find((void*)Pawn) != MovedToIsland.end())
            bDropped = true;

        if (!bDropped && Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving)
            bDropped = true;

        if (!bDropped && Pawn->HasbIsSkydivingFromBus() && Pawn->bIsSkydivingFromBus)
            bDropped = true;

        if (!bDropped && Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen)
            bDropped = true;

        if (!bDropped)
        {
            FVector Loc = Pawn->K2_GetActorLocation();
            if (Loc.Z > 8000.0)
                bDropped = true;
        }

        if (bDropped)
        {
            LandedBots.insert(ControllerKey);
            return true;
        }

        return false;
    }

    static void KeepTheClockHonest()
    {
        if (!FConfiguration::bLockServerSpeed)
            return;

        auto World = UWorld::GetWorld();
        if (!World || !World->HasPersistentLevel() || !World->PersistentLevel)
            return;

        auto Level = (UObject*)World->PersistentLevel;

        static int32 SettingsOffset = -2;
        if (SettingsOffset == -2)
            SettingsOffset = (int32)Level->GetOffset("WorldSettings");

        if (SettingsOffset < 0)
            return;

        auto Settings = GetFromOffset<UObject*>(Level, (uint32)SettingsOffset);
        if (!Settings)
            return;

        static const char* Fields[] = { "TimeDilation", "MatineeTimeDilation", "DemoPlayTimeDilation" };
        static int32 Offsets[3] = { -2, -2, -2 };

        for (int i = 0; i < 3; i++)
        {
            if (Offsets[i] == -2)
                Offsets[i] = (int32)Settings->GetOffset(Fields[i]);

            if (Offsets[i] < 0)
                continue;

            float& Value = GetFromOffset<float>(Settings, (uint32)Offsets[i]);

            if (Value != 1.f)
            {
                Value = 1.f;

                static int Reported = 0;
                if (++Reported <= 3)
                    LogLine("[SPEED] Something changed the server's clock (%s). Put back to normal speed.", Fields[i]);
            }
        }
    }

    static bool LooksLikeAName(const std::string& Name)
    {
        if (Name.size() < 3 || Name.size() > 32)
            return false;

        int Letters = 0;
        int HexDigits = 0;

        for (size_t i = 0; i < Name.size(); i++)
        {
            const unsigned char Ch = (unsigned char)Name[i];

            if (Ch < 0x20 || Ch > 0x7E)
                return false;

            if ((Ch >= 'a' && Ch <= 'z') || (Ch >= 'A' && Ch <= 'Z'))
                Letters++;

            if ((Ch >= '0' && Ch <= '9') || (Ch >= 'a' && Ch <= 'f') || (Ch >= 'A' && Ch <= 'F'))
                HexDigits++;
        }

        if (Letters == 0)
            return false;

        if (Name.size() >= 16 && HexDigits == (int)Name.size())
            return false;

        return true;
    }

    static std::string LongestAnsiRun(const uint8* Bytes, int Count)
    {
        std::string Best;
        std::string Current;

        for (int i = 0; i < Count; i++)
        {
            const unsigned char Ch = (unsigned char)Bytes[i];

            if (Ch >= 0x20 && Ch <= 0x7E)
            {
                Current += (char)Ch;
                continue;
            }

            if (Current.size() > Best.size())
                Best = Current;

            Current.clear();
        }

        if (Current.size() > Best.size())
            Best = Current;

        return Best;
    }

    static std::string LongestWideRun(const uint8* Bytes, int Count)
    {
        std::string Best;

        for (int Start = 0; Start < 2; Start++)
        {
            std::string Current;

            for (int i = Start; i + 1 < Count; i += 2)
            {
                const unsigned char Low = (unsigned char)Bytes[i];
                const unsigned char High = (unsigned char)Bytes[i + 1];

                if (High == 0x00 && Low >= 0x20 && Low <= 0x7E)
                {
                    Current += (char)Low;
                    continue;
                }

                if (Current.size() > Best.size())
                    Best = Current;

                Current.clear();
            }

            if (Current.size() > Best.size())
                Best = Current;
        }

        return Best;
    }

    static std::string NameFromUniqueId(AFortPlayerStateAthena* PlayerState)
    {
        if (!PlayerState)
            return std::string();

        const uint8* Bytes = nullptr;
        int Count = 0;

        if (!FUniqueNetIdRepl::HasReplicationBytes())
            return std::string();

        if (PlayerState->HasUniqueId())
        {
            auto& Replicated = PlayerState->UniqueId.ReplicationBytes;

            if (Replicated.IsValid() && Replicated.Num() > 0)
            {
                Bytes = (const uint8*)Replicated.GetData();
                Count = Replicated.Num();
            }
        }

        if ((!Bytes || Count <= 0) && PlayerState->HasUniqueID())
        {
            auto& Replicated = PlayerState->UniqueID.ReplicationBytes;

            if (Replicated.IsValid() && Replicated.Num() > 0)
            {
                Bytes = (const uint8*)Replicated.GetData();
                Count = Replicated.Num();
            }
        }

        if (!Bytes || Count <= 0 || Count > 4096)
            return std::string();

        std::string Narrow = LongestAnsiRun(Bytes, Count);
        std::string Wide = LongestWideRun(Bytes, Count);

        std::string Picked = Wide.size() > Narrow.size() ? Wide : Narrow;

        const size_t Colon = Picked.find_last_of(':');

        if (Colon != std::string::npos && (Picked.size() - Colon - 1) >= 3)
            Picked = Picked.substr(Colon + 1);

        while (!Picked.empty() && Picked.front() == ' ')
            Picked.erase(Picked.begin());

        while (!Picked.empty() && Picked.back() == ' ')
            Picked.pop_back();

        return LooksLikeAName(Picked) ? Picked : std::string();
    }

    static std::string NameAsStored(AFortPlayerStateAthena* PlayerState);

    static std::string SafeNameOf(AFortPlayerStateAthena* PlayerState)
    {
        if (!PlayerState)
            return std::string();

        const bool bIsBot = PlayerState->HasbIsABot() && PlayerState->bIsABot;

        if (!bIsBot)
        {
            const std::string FromAccount = NameFromUniqueId(PlayerState);

            if (!FromAccount.empty())
                return FromAccount;
        }

        return NameAsStored(PlayerState);
    }

    static std::string NameAsStored(AFortPlayerStateAthena* PlayerState)
    {
        if (!PlayerState || !PlayerState->HasPlayerNamePrivate())
            return std::string();

        const auto& Stored = PlayerState->PlayerNamePrivate;

        const wchar_t* Characters = Stored.CStr();
        int32 Length = Stored.Num();

        if (!Characters || Length <= 0 || Length > 512)
            return std::string();

        std::wstring Wide;
        Wide.reserve((size_t)Length);

        for (int32 i = 0; i < Length; i++)
        {
            const wchar_t Ch = Characters[i];

            if (Ch == L'\0')
                break;

            Wide += Ch;
        }

        if (Wide.empty())
            return std::string();

        std::string Narrow;

        const int Needed = WideCharToMultiByte(CP_UTF8, 0, Wide.c_str(), (int)Wide.size(), nullptr, 0, nullptr, nullptr);

        if (Needed > 0)
        {
            Narrow.resize((size_t)Needed);
            WideCharToMultiByte(CP_UTF8, 0, Wide.c_str(), (int)Wide.size(), &Narrow[0], Needed, nullptr, nullptr);
        }
        else
        {
            for (size_t i = 0; i < Wide.size(); i++)
            {
                const wchar_t Ch = Wide[i];

                if (Ch > 0 && Ch < 128)
                    Narrow += (char)Ch;
            }
        }

        std::string Clean;
        Clean.reserve(Narrow.size());

        for (size_t i = 0; i < Narrow.size(); i++)
        {
            const unsigned char Ch = (unsigned char)Narrow[i];

            if (Ch >= 0x20 && Ch != 0x7F)
                Clean += (char)Ch;
        }

        while (!Clean.empty() && Clean.front() == ' ')
            Clean.erase(Clean.begin());

        while (!Clean.empty() && Clean.back() == ' ')
            Clean.pop_back();

        return Clean;
    }

    static void HoldTheStorm(AFortGameMode* GameMode, float Now)
    {
        if (!UFortGameStateComponent_BattleRoyaleGamePhaseLogic::bPausedZone)
            return;

        if (!GameMode || !GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
            return;

        auto Indicator = GameMode->SafeZoneIndicator;

        float HeldOpen = Now + 600.f;

        if (Indicator->HasSafeZoneStartShrinkTime() && (float)Indicator->SafeZoneStartShrinkTime < HeldOpen)
            Indicator->SafeZoneStartShrinkTime = HeldOpen;

        if (Indicator->HasSafeZoneFinishShrinkTime() && (float)Indicator->SafeZoneFinishShrinkTime < HeldOpen)
            Indicator->SafeZoneFinishShrinkTime = HeldOpen;

        auto World = UWorld::GetWorld();

        if (World && World->GameState)
        {
            auto GameState = (AFortGameStateAthena*)World->GameState;

            if (GameState->HasSafeZonesStartTime() && (float)GameState->SafeZonesStartTime < HeldOpen)
                GameState->SafeZonesStartTime = HeldOpen;
        }

        if (GameMode->HasbSafeZonePaused())
            GameMode->bSafeZonePaused = true;

        static bool bSaid = false;
        if (!bSaid)
        {
            bSaid = true;
            LogLine("[ZONE] Storm held where it is. Nothing shrinks and the clock stops until \"cheat resume zone\".");
        }
    }

    static void ReleaseTheStorm(AFortGameMode* GameMode, float Now)
    {
        static bool bWasPaused = false;

        if (UFortGameStateComponent_BattleRoyaleGamePhaseLogic::bPausedZone)
        {
            bWasPaused = true;
            return;
        }

        if (!bWasPaused)
            return;

        bWasPaused = false;

        if (!GameMode || !GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
            return;

        auto Indicator = GameMode->SafeZoneIndicator;

        float StartsIn = Now + 30.f;
        float FinishesIn = Now + 60.f;

        if (Indicator->HasSafeZoneStartShrinkTime())
            Indicator->SafeZoneStartShrinkTime = StartsIn;

        if (Indicator->HasSafeZoneFinishShrinkTime())
            Indicator->SafeZoneFinishShrinkTime = FinishesIn;

        auto World = UWorld::GetWorld();

        if (World && World->GameState)
        {
            auto GameState = (AFortGameStateAthena*)World->GameState;

            if (GameState->HasSafeZonesStartTime() && (float)GameState->SafeZonesStartTime > Now)
                GameState->SafeZonesStartTime = Now;
        }

        if (GameMode->HasbSafeZonePaused())
            GameMode->bSafeZonePaused = false;

        LogLine("[ZONE] Storm running again -- it starts closing in 30 seconds.");
    }

    static std::set<const UFortItemDefinition*> GrapplerDefinitions;

    static void ApplyWeaponHotfixes()
    {
        static bool bDone = false;

        if (bDone)
            return;

        static const wchar_t* Grapplers[] = {
            L"WID_Hook_Gun_VR_Ore_T03",
            L"WID_Hook_Gun_SR_Ore_T03",
            L"WID_Hook_Gun_Athena_VR_Ore_T03",
            L"WID_Hook_Gun_Athena_SR_Ore_T03",
            L"WID_Boss_Adventure_GH",
        };

        const int Wanted = FConfiguration::GrapplerClipSize;

        if (Wanted <= 0)
        {
            bDone = true;
            return;
        }

        int Patched = 0;
        int Found = 0;

        for (auto Name : Grapplers)
        {
            auto Definition = FindObject<UFortWeaponItemDefinition>(Name);

            if (!Definition)
            {
                std::wstring Wide = Name;
                std::string Narrow(Wide.begin(), Wide.end());
                Definition = TUObjectArray::FindObject<UFortWeaponItemDefinition>(Narrow.c_str());
            }

            if (!Definition)
                continue;

            Found++;
            GrapplerDefinitions.insert((const UFortItemDefinition*)Definition);

            auto Stats = AFortInventory::GetStats(Definition);

            if (!Stats || !FFortRangedWeaponStats::HasClipSize())
                continue;

            if (Stats->ClipSize == Wanted)
            {
                Patched++;
                continue;
            }

            int32 Clip = (int32)Wanted;
            Stats->ClipSize = Clip;

            if (FFortRangedWeaponStats::HasInitialClips())
            {
                int32 Clips = 1;
                Stats->InitialClips = Clips;
            }

            Patched++;
        }

        if (Found == 0)
            return;

        bDone = true;

        LogLine("[Grappler] %d charges on %d of %d grappler(s) found.", Wanted, Patched, Found);
        char Text[512] = {};
        const int Hooks = Grappler::ReachFurther(FConfiguration::GrapplerFlight, FConfiguration::GrapplerSpeed, Text, sizeof(Text));
        LogLine("[Grappler] Longest reach set on %d hook(s).%s", Hooks, Text);
    }

    static int32* WeaponAmmoCount(AActor* Weapon);

    static void DropEmptyGrapplers(AFortGameStateAthena* GameState, int TickNow)
    {
        static int NextCheck = 0;
        if (TickNow < NextCheck || GrapplerDefinitions.empty() || !GameState || !GameState->HasPlayerArray())
            return;
        NextCheck = TickNow + 15;
        static std::map<void*, int> EmptySince;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || (PS->HasbIsABot() && PS->bIsABot))
                continue;
            auto Controller = (AFortPlayerControllerAthena*)PS->Owner;
            if (!Controller || !Controller->IsA<AFortPlayerControllerAthena>())
                continue;
            auto Bag = Controller->WorldInventory;
            if (!Bag || !Bag->HasInventory())
                continue;
            auto Pawn = (AFortPlayerPawnAthena*)Controller->Pawn;
            auto Held = Pawn && Pawn->HasCurrentWeapon() ? (AFortWeapon*)Pawn->CurrentWeapon : nullptr;

            for (int e = 0; e < Bag->Inventory.ItemInstances.Num(); e++)
            {
                auto Item = Bag->Inventory.ItemInstances[e];
                if (!Item || !Item->HasItemEntry() || GrapplerDefinitions.find(Item->ItemEntry.ItemDefinition) == GrapplerDefinitions.end())
                    continue;
                int Left = Item->ItemEntry.LoadedAmmo;
                if (Held && Held->HasWeaponData() && (const void*)Held->WeaponData == (const void*)Item->ItemEntry.ItemDefinition)
                    if (auto Ammo = WeaponAmmoCount((AActor*)Held))
                        Left = *Ammo;
                static std::map<void*, int> Told;
                auto Last = Told.find((void*)Item);
                if (Last == Told.end() || Last->second != Left)
                {
                    Told[(void*)Item] = Left;
                    static int Said = 0;
                    if (++Said <= 60)
                        LogLine("[Grappler] %d charge(s) left.", Left);
                }
                if (Left > 0)
                {
                    EmptySince.erase((void*)Item);
                    continue;
                }
                const int Since = EmptySince.emplace((void*)Item, TickNow).first->second;
                if (TickNow - Since < 120)
                    continue;
                EmptySince.erase((void*)Item);
                Told.erase((void*)Item);
                FGuid Guid = Item->ItemEntry.ItemGuid;
                LogLine("[Grappler] Empty -- removed from the bag.");
                Bag->Remove(Guid);
                break;
            }
        }
    }

    static std::map<void*, void*> HumanPawnToppedUp;
    static std::map<void*, int> HumanTopUpUntilTick;

    static void* GOwnerController = nullptr;

    bool IsServerOwner(AFortPlayerControllerAthena* Controller)
    {
        if (!Controller)
            return false;

        if (!GOwnerController)
            return true;

        return GOwnerController == (void*)Controller;
    }

    static void ClaimServerOwner(AFortGameStateAthena* GameState)
    {
        if (!GameState || !GameState->HasPlayerArray())
            return;

        void* First = nullptr;
        bool bOwnerStillHere = false;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS)
                continue;

            if ((PS->HasbIsABot() && PS->bIsABot) || NPCs::IsNPC(PS))
                continue;

            auto Owner = (AActor*)PS->Owner;
            if (!Owner)
                continue;

            if (!First)
                First = (void*)Owner;

            if (GOwnerController == (void*)Owner)
                bOwnerStillHere = true;
        }

        if (GOwnerController && bOwnerStillHere)
            return;

        if (GOwnerController != First)
        {
            GOwnerController = First;

            if (GOwnerController)
                LogLine("[OWNER] The server owner is the first player who joined.");
        }
    }

    static bool bBotSpawningPaused = false;

    static bool bBusClearedForLaunch = false;

    void ClearBusForLaunch(const char* Why)
    {
        if (bBusClearedForLaunch)
            return;

        bBusClearedForLaunch = true;

        LogLine("[BUS] Cleared for launch (%s).", Why ? Why : "no reason given");
    }

    bool BusIsClearedForLaunch()
    {
        return bBusClearedForLaunch;
    }

    void EnsureWeaponHotfixes()
    {
        ApplyWeaponHotfixes();
    }

    void SetBotSpawningPaused(bool bPaused)
    {
        if (bBotSpawningPaused == bPaused)
            return;

        bBotSpawningPaused = bPaused;

        if (bPaused)
        {
            bBusClearedForLaunch = false;
            BusCountdownStart = -1.f;
            LastBusSecondAnnounced = -1;
        }

        LogLine("[BotAI] Bot spawning %s.", bPaused ? "paused -- the bus is held on the ground too" : "resumed");
    }

    bool AreBotSpawnsPaused()
    {
        return bBotSpawningPaused;
    }

    void HoldTheWarmupClock(AFortGameStateAthena* GameState, AFortGameMode* GameMode, float Now)
    {
        float HeldOpen = Now + 600.f;

        if (GameState)
        {
            if (GameState->HasWarmupCountdownStartTime())
                GameState->WarmupCountdownStartTime = Now;
            if (GameState->HasWarmupCountdownEndTime())
                GameState->WarmupCountdownEndTime = HeldOpen;
        }

        if (GameMode && GameMode->HasWarmupEarlyCountdownDuration())
            GameMode->WarmupEarlyCountdownDuration = HeldOpen;

        static int Reported = 0;
        if (++Reported <= 3)
            LogLine("[BUS] Warmup clock held open -- the bus waits for %d players.",
                    FConfiguration::AutoFillTargetPlayerCount);
    }

    bool BusMayLaunch()
    {
        if (bBotSpawningPaused)
            return false;

        const int Target = FConfiguration::AutoFillTargetPlayerCount;

        if (Target <= 0)
            return true;

        auto World = UWorld::GetWorld();

        if (!World || !World->AuthorityGameMode)
            return false;

        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;

        if (!GameMode->HasAlivePlayers())
            return true;

        return GameMode->AlivePlayers.Num() >= Target;
    }

    bool MatchHasStarted()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return true;

        return !PlayersAreProtected((AFortGameStateAthena*)World->GameState);
    }

    static void WipeTheSlateAtBusTime(AFortGameStateAthena* GameState);

    static std::map<void*, std::pair<void*, int>> ShotAtBy;

    static const int ShotAtByValidTicks = 60;

    static std::map<void*, std::pair<void*, int>> AggroedByHuman;

    static std::map<void*, int> BotUnderFireSince;
    static std::set<void*> BotAlreadyBuiltWall;

    static int GElimsFromLedger = 0;
    static int GElimsFromShotAt = 0;
    static int GElimsFromFallback = 0;

    static std::map<void*, FVector> MovementProbe;

    static int LandingLogCount = 0;

    static std::map<void*, std::string> AssignedBotNames;

    static std::set<void*> EliminatedBots;

    static std::set<void*> SeenAliveBots;

    static void HandleBotDeath(AFortPlayerControllerAthena* DeadBotController);

    static bool bVictoryDeclared = false;

    static int PeakAlivePlayers = 0;
    static int PeakAliveBots = 0;

    static int VictoryConfirmTicks = 0;
    static constexpr int VictoryConfirmTicksRequired = 3;

    static int VictoryResendTicksLeft = 0;
    static uint8 VictoryDeathCause = 0;
    static constexpr int VictoryResendDurationTicks = 450;
    static constexpr int VictoryResendEveryTicks = 30;

    struct FAliveSnapshot
    {
        int Total = 0;
        int Bots = 0;
        int Humans = 0;
    };

    static FAliveSnapshot SnapshotAlive(AFortGameStateAthena* GameState,
                                        std::vector<AFortPlayerStateAthena*>* OutAlive,
                                        AFortPlayerStateAthena* Ignore)
    {
        FAliveSnapshot Snap{};

        if (OutAlive)
            OutAlive->clear();

        if (!GameState || !GameState->HasPlayerArray())
            return Snap;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || PS == Ignore || NPCs::IsNPC(PS))
                continue;

            auto OwnerActor = (AActor*)PS->Owner;
            if (!OwnerActor)
                continue;

            auto Pw = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)OwnerActor)->Pawn;
            if (!Pw || Pw->GetHealth() <= 0.f)
                continue;

            Snap.Total++;
            if (PS->HasbIsABot() && PS->bIsABot)
                Snap.Bots++;
            else
                Snap.Humans++;

            if (OutAlive)
                OutAlive->push_back(PS);
        }

        return Snap;
    }

    static void InvokeNoArgs(const UObject* Object, const char* FunctionName)
    {
        if (!Object || !FunctionName)
            return;

        auto Fn = Object->GetFunction(FunctionName);
        if (!Fn)
            return;

        const int32 Size = Fn->GetPropertiesSize();

        if (Size <= 0 || Size > 0x1000)
        {
            Object->ProcessEvent(Fn, nullptr);
            return;
        }

        std::vector<uint8> Buffer((size_t)Size, 0);
        Object->ProcessEvent(Fn, Buffer.data());
    }

    static std::set<void*> WinAnnouncedTo;

    static void SendWinTo(AFortPlayerStateAthena* WinnerState, uint8 DeathCause, bool bAnnounceToClient)
    {
        if (!WinnerState)
            return;

        if (WinnerState->HasPlace())
        {
            WinnerState->Place = 1;
            InvokeNoArgs(WinnerState, "OnRep_Place");
        }

        auto OwnerActor = (AActor*)WinnerState->Owner;
        auto Controller = OwnerActor ? OwnerActor->Cast<AFortPlayerControllerAthena>() : nullptr;
        if (!Controller)
            return;

        if (bAnnounceToClient && WinAnnouncedTo.find((void*)WinnerState) == WinAnnouncedTo.end())
        {
            WinAnnouncedTo.insert((void*)WinnerState);

            auto WinnerPawn = Controller->Pawn;
            UObject* NoWeapon = nullptr;

            if (Controller->GetFunction("PlayWinEffects"))
                Controller->PlayWinEffects(WinnerPawn, NoWeapon, DeathCause, false);

            if (Controller->GetFunction("ClientNotifyWon"))
                Controller->ClientNotifyWon(WinnerPawn, NoWeapon, DeathCause);

            if (Controller->GetFunction("ClientNotifyTeamWon"))
                Controller->ClientNotifyTeamWon(WinnerPawn, NoWeapon, DeathCause);
        }

        InvokeNoArgs(Controller, "ForceNetUpdate");
    }

    static void DeclareVictory(const std::vector<AFortPlayerStateAthena*>& Winners, uint8 DeathCause,
                               const char* Reason)
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || Winners.empty())
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;

        bVictoryDeclared = true;
        VictoryDeathCause = DeathCause;

        AFortPlayerStateAthena* Headline = Winners[0];
        for (auto PS : Winners)
        {
            if (PS && !(PS->HasbIsABot() && PS->bIsABot))
            {
                Headline = PS;
                break;
            }
        }

        if (GameState->HasWinningTeam() && Headline->HasTeamIndex())
        {
            GameState->WinningTeam = (int32)Headline->TeamIndex;
            InvokeNoArgs(GameState, "OnRep_WinningTeam");
        }

        if (GameState->HasWinningPlayerState())
        {
            GameState->WinningPlayerState = Headline;
            InvokeNoArgs(GameState, "OnRep_WinningPlayerState");
        }

        for (auto PS : Winners)
            SendWinTo(PS, DeathCause,  true);

        if (GameState->HasPlayersLeft())
        {
            GameState->PlayersLeft = (int32)Winners.size();
            InvokeNoArgs(GameState, "OnRep_PlayersLeft");
        }
        if (GameState->HasTeamsLeft())
            GameState->TeamsLeft = 1;

        if (GameState->HasGamePhase() && (uint8)GameState->GamePhase < 5)
        {
            GameState->GamePhase = (uint8)5;
            InvokeNoArgs(GameState, "OnRep_GamePhase");
        }

        VictoryResendTicksLeft = VictoryResendDurationTicks;

        LogLine("[WIN] ================ VICTORY ROYALE ================");
        LogLine("[WIN] %d winner(s) -- reason: %s", (int)Winners.size(), Reason);
        for (auto PS : Winners)
        {
            if (!PS || !PS->HasPlayerNamePrivate())
                continue;
            auto w = PS->PlayerNamePrivate.ToString();
            std::string n(w.begin(), w.end());
            LogLine("[WIN]   '%s' (team %d)%s", n.c_str(),
                    PS->HasTeamIndex() ? (int)PS->TeamIndex : -1,
                    (PS->HasbIsABot() && PS->bIsABot) ? "  [bot -- no client to notify]" : "");
        }
        LogLine("[WIN] Notification sent once. The won state is re-asserted for the next 15s in case a client is still catching up.");
    }

    static void TickVictoryResend()
    {
        if (VictoryResendTicksLeft <= 0)
            return;

        VictoryResendTicksLeft--;
        if ((VictoryResendTicksLeft % VictoryResendEveryTicks) != 0)
            return;

        auto World = UWorld::GetWorld();
        auto GameState = World ? (AFortGameStateAthena*)World->GameState : nullptr;
        if (!GameState || !GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasPlace() || PS->Place != 1)
                continue;

            SendWinTo(PS, VictoryDeathCause,  false);
        }
    }

    bool ShouldGrantVictoryTo(AFortPlayerStateAthena* CandidateState, AFortPlayerStateAthena* DyingVictimState)
    {
        if (InfiniteOn())
            return false;
        if (bVictoryDeclared || !CandidateState || CandidateState == DyingVictimState)
            return false;

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return false;

        auto GameState = (AFortGameStateAthena*)World->GameState;

        if (PlayersAreProtected(GameState))
            return false;

        if (PeakAlivePlayers < 2)
            return false;

        std::vector<AFortPlayerStateAthena*> Alive;
        auto Snap = SnapshotAlive(GameState, &Alive, DyingVictimState);

        const bool bLastStanding = (Snap.Total <= 1);
        const bool bAllBotsDead = (PeakAliveBots > 0 && Snap.Bots == 0);

        if (!bLastStanding && !bAllBotsDead)
            return false;

        if (std::find(Alive.begin(), Alive.end(), CandidateState) == Alive.end())
            Alive.push_back(CandidateState);

        DeclareVictory(Alive, 0, bLastStanding ? "final elimination -- one player left"
                                               : "final elimination -- all AI players dead");
        return true;
    }

    void CheckForVictory()
    {
        if (InfiniteOn())
            return;
        if (bVictoryDeclared)
        {
            TickVictoryResend();
            return;
        }

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !World->AuthorityGameMode)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;

        if (PlayersAreProtected(GameState))
        {
            VictoryConfirmTicks = 0;
            return;
        }

        static auto InProgressName = FName(L"InProgress");
        if (GameMode->HasMatchState() && !(GameMode->MatchState == InProgressName))
        {
            VictoryConfirmTicks = 0;
            return;
        }

        std::vector<AFortPlayerStateAthena*> Alive;
        auto Snap = SnapshotAlive(GameState, &Alive, nullptr);

        if (Snap.Total > PeakAlivePlayers)
            PeakAlivePlayers = Snap.Total;
        if (Snap.Bots > PeakAliveBots)
            PeakAliveBots = Snap.Bots;

        if (PeakAlivePlayers < 2 || Snap.Total == 0)
        {
            VictoryConfirmTicks = 0;
            return;
        }

        const char* Reason = nullptr;

        if (Snap.Total == 1)
        {
            Reason = "one player left standing";
        }
        else
        {
            bool bSameTeam = Alive[0] && Alive[0]->HasTeamIndex();
            if (bSameTeam)
            {
                const uint8 Team = (uint8)Alive[0]->TeamIndex;
                for (auto PS : Alive)
                {
                    if (!PS || !PS->HasTeamIndex() || (uint8)PS->TeamIndex != Team)
                    {
                        bSameTeam = false;
                        break;
                    }
                }
            }

            if (bSameTeam)
                Reason = "only one team left alive";
        }

        if (!Reason)
        {
            VictoryConfirmTicks = 0;
            return;
        }

        if (VictoryConfirmTicks == 0)
            LogLine("[WIN] Win condition met (%s) -- confirming over %d ticks before awarding...",
                    Reason, VictoryConfirmTicksRequired);

        if (++VictoryConfirmTicks < VictoryConfirmTicksRequired)
            return;

        DeclareVictory(Alive,  0, Reason);
    }

    static float LastThankTime = -1000.f;

    static std::map<void*, float> PendingParachuteOpen;

    static std::map<void*, AFortPickupAthena*> BotLootTargets;

    static std::map<void*, float> GlidingBots;
    static std::map<void*, int> GlidingSettledFor;

    class BFortPlayerPawn : public UObject
    {
    public:
        UCLASS_COMMON_MEMBERS(BFortPlayerPawn);

        DEFINE_FUNC(ForceOpenParachuteAndOverrideGlider, void);
        DEFINE_FUNC(OnRep_IsParachuteForcedOpen, void);
        DEFINE_BITFIELD_PROP(bIsParachuteForcedOpen);
    };

    static const wchar_t* BotGliderIds[] = {
        L"Glider_ID_001", L"Glider_ID_002_Medieval", L"Glider_ID_003_District", L"Glider_ID_004_Disco",
        L"Glider_ID_005_HolidaySweater", L"Glider_ID_006_WinterCamo", L"Glider_ID_007_TurtleShell", L"Glider_ID_008_Graffiti",
        L"Glider_ID_009_CandyCoat", L"Glider_ID_010_Storm", L"Glider_ID_011_JollyRoger", L"Glider_ID_012_TeddyBear",
        L"Glider_ID_013_PSBlue", L"Glider_ID_014_Dragon", L"Glider_ID_015_Brite", L"Glider_ID_016_Tactical",
        L"Glider_ID_017_Assassin", L"Glider_ID_018_Twitch", L"Glider_ID_019_Taxi", L"Glider_ID_020_Fighter",
        L"Glider_ID_021_Scavenger", L"Glider_ID_022_RockerPunk", L"Glider_ID_023_CuChulainn", L"Glider_ID_024_Reaper",
        L"Glider_ID_025_ShuttleA", L"Glider_ID_026_ShuttleB", L"Glider_ID_027_Satelite", L"Glider_ID_028_Googly",
        L"Glider_ID_029_PajamaParty", L"Glider_ID_030_CircuitBreaker", L"Glider_ID_031_Metal", L"Glider_ID_032_TacticalWoodland",
        L"Glider_ID_033_Valor", L"Glider_ID_034_CarbideBlue", L"Glider_ID_035_Candy", L"Glider_ID_036_AuroraGlow",
        L"Glider_ID_037_Hazmat", L"Glider_ID_038_Deco", L"Glider_ID_039_Venus", L"Glider_ID_040_Jailbird",
        L"Glider_ID_041_Basketball", L"Glider_ID_042_Soccer", L"Glider_ID_043_DarkNinja", L"Glider_ID_044_Pterodactyl",
        L"Glider_ID_045_CarbideBlack", L"Glider_ID_046_Gumshoe", L"Glider_ID_047_SpeedyRed", L"Glider_ID_048_Viking",
        L"Glider_ID_049_Lifeguard", L"Glider_ID_050_StreetRacerCobra", L"Glider_ID_051_Luchador", L"Glider_ID_052_Bedazzled",
        L"Glider_ID_053_Huya", L"Glider_ID_054_Douyu", L"Glider_ID_055_StreetRacerBlack", L"Glider_ID_056_CarbideWhite",
        L"Glider_ID_057_ModernMilitary", L"Glider_ID_058_Shark", L"Glider_ID_059_DurrburgerHero", L"Glider_ID_060_Exercise",
        L"Glider_ID_061_StreetRacerBiker", L"Glider_ID_062_StreetRacerWhite", L"Glider_ID_063_SushiChef", L"Glider_ID_064_Biker",
        L"Glider_ID_065_Hippie", L"Glider_ID_066_SamuraiBlue", L"Glider_ID_067_PSBurnout", L"Glider_ID_068_GarageBand",
        L"Glider_ID_069_Hacivat", L"Glider_ID_070_DarkViking", L"Glider_ID_071_Football", L"Glider_ID_072_Bling",
        L"Glider_ID_073_Medic", L"Glider_ID_074_RaptorArcticCamo", L"Glider_ID_075_ModernMilitaryRed", L"Glider_ID_076_DieselPunk",
        L"Glider_ID_077_Octoberfest", L"Glider_ID_078_Vampire", L"Glider_ID_079_RedRiding", L"Glider_ID_080_PrairiePusher",
        L"Glider_ID_081_CowboyGunslinger", L"Glider_ID_082_Scarecrow", L"Glider_ID_083_DarkBomber", L"Glider_ID_084_Plague",
        L"Glider_ID_085_SkullTrooper", L"Glider_ID_086_BlackWidow", L"Glider_ID_087_GuanYu", L"Glider_ID_088_EvilCowboy",
        L"Glider_ID_089_Muertos", L"Glider_ID_090_Celestial", L"Glider_ID_091_MadCommander", L"Glider_ID_092_StreetOps",
        L"Glider_ID_093_AnimalJackets", L"Glider_ID_094_SamuraiUltra", L"Glider_ID_095_Witch", L"Glider_ID_096_HornedMask",
        L"Glider_ID_097_Feathers", L"Glider_ID_098_Sup", L"Glider_ID_099_Moth", L"Glider_ID_100_Yeti",
        L"Glider_ID_101_TacticalSanta", L"Glider_ID_102_Rhino", L"Glider_ID_103_Nautilus", L"Glider_ID_104_Durrburger",
        L"Glider_ID_104_FuzzyBear", L"Glider_ID_104_Math", L"Glider_ID_105_Gingerbread", L"Glider_ID_105_SnowBoard",
        L"Glider_ID_106_FortniteDJ", L"Glider_ID_107_IceMaiden", L"Glider_ID_108_Krampus", L"Glider_ID_109_StreetGoth",
        L"Glider_ID_110_TeriyakiFish", L"Glider_ID_111_MilitaryFashion", L"Glider_ID_112_TechOps", L"Glider_ID_113_Barbarian",
        L"Glider_ID_114_IceQueen", L"Glider_ID_115_SnowNinja", L"Glider_ID_116_PizzaPit", L"Glider_ID_117_Warpaint",
        L"Glider_ID_118_Squishy", L"Glider_ID_119_ReaperFrozen", L"Glider_ID_120_IceCream", L"Glider_ID_121_BriteBomberDeluxe",
        L"Glider_ID_122_Valentines", L"Glider_ID_123_MasterKey", L"Glider_ID_124_Medusa", L"Glider_ID_125_Bandolier",
        L"Glider_ID_126_Farmer", L"Glider_ID_127_Aztec", L"Glider_ID_128_BootyBuoy", L"Glider_ID_129_FireElf",
        L"Glider_ID_130_SciOps", L"Glider_ID_131_SpeedyMidnight", L"Glider_ID_132_Pirate01Octopus", L"Glider_ID_133_BandageNinja",
        L"Glider_ID_134_DarkVikingFire", L"Glider_ID_135_Baseball", L"Glider_ID_136_Bullseye", L"Glider_ID_137_StreetOpsStealth",
        L"Glider_ID_138_BomberPlane", L"Glider_ID_139_EarthDay", L"Glider_ID_140_ShatterFly", L"Glider_ID_141_AshtonBoardwalk",
        L"Glider_ID_142_AshtonSaltLake", L"Glider_ID_143_BattleSuit", L"Glider_ID_144_StrawberryPilot", L"Glider_ID_145_StormTracker",
        L"Glider_ID_146_Masako", L"Glider_ID_147_Raptor", L"Glider_ID_148_CyberScavenger", L"Glider_ID_149_Geisha",
        L"Glider_ID_150_TechOpsBlue", L"Glider_ID_151_StormSoldier", L"Glider_ID_152_DemonHunter", L"Glider_ID_153_Banner",
        L"Glider_ID_154_GlowBroBat", L"Glider_ID_155_Jellyfish", L"Glider_ID_156_SummerBomber", L"Glider_ID_157_Drift",
        L"Glider_ID_158_Hairy", L"Glider_ID_159_TechMage", L"Glider_ID_160_Anarchy", L"Glider_ID_161_RoseLeader",
        L"Glider_ID_162_BoneWasp", L"Glider_ID_163_DJRemix", L"Glider_ID_164_GraffitiRemix", L"Glider_ID_165_KnightRemix",
        L"Glider_ID_166_RustLordRemix", L"Glider_ID_167_SparkleRemix", L"Glider_ID_168_StreetRacerDriftRemix", L"Glider_ID_169_VoyagerRemix",
        L"Glider_ID_172_RaptorBlackOps", L"Glider_ID_173_TacticalBiker", L"Glider_ID_174_SleepyTime", L"Glider_ID_175_StreetFashionRed",
        L"Glider_ID_176_BlackMondayCape_4P79K", L"Glider_ID_176_BlackMondayCape_GrapplerAsset", L"Glider_ID_177_BlackMondayFemale_HO3A9", L"Glider_ID_178_BlackMondayMale_03M3E",
        L"Glider_ID_179_CrazyEight", L"Glider_ID_180_NeonGraffiti", L"Glider_ID_181_RockClimber", L"Glider_ID_182_Sheath",
        L"Glider_ID_183_TacticalFisherman", L"Glider_ID_184_Viper", L"Glider_ID_185_Nosh", L"Glider_ID_186_GalileoFerry_48L4V",
        L"Glider_ID_187_GalileoKayak_Q8THV", L"Glider_ID_188_GalileoRocket_G7OKI", L"Glider_ID_189_GalileoZeppelinFemale_353IC", L"Glider_ID_190_NewYears",
        L"Glider_ID_191_PineTree", L"Glider_ID_192_Present", L"Glider_ID_193_TheGoldenSkeleton", L"Glider_ID_194_Agent",
        L"Glider_ID_195_BuffCatMale", L"Glider_ID_196_CycloneMale", L"Glider_ID_197_HenchmanMale", L"Glider_ID_198_Kaboom",
        L"Glider_ID_199_LlamaHero", L"Glider_ID_200_PhotographerFemale", L"Glider_ID_201_TNTinaFemale", L"Glider_ID_202_BananaAgent",
        L"Glider_ID_203_TwinDarkFemale", L"Glider_ID_204_CardboardCrew", L"Glider_ID_205_DesertOpsCamo", L"Glider_ID_206_Donut",
        L"Glider_ID_207_InformerMale", L"Glider_ID_208_BadEggMale", L"Glider_ID_209_DonutPlate", L"Glider_ID_210_GraffitiAssassinFemale",
        L"Glider_ID_211_WildCatBlue", L"Glider_ID_212_AquaJacketMale", L"Glider_ID_213_BlackKnightFemale", L"Glider_ID_214_GarbageIsland",
        L"Glider_ID_217_LongshortsMale", L"Glider_ID_218_MechanicalEngineerFemale", L"Glider_ID_219_OceanRiderFemale", L"Glider_ID_220_ProfessorPup",
        L"Glider_ID_221_PythonFemale", L"Glider_ID_222_RacerZeroMale", L"Glider_ID_223_SpaceSuit", L"Glider_ID_224_SpaceWandererFemale",
        L"Glider_ID_225_TacticalScubaMale", L"Glider_ID_226_GreenJacketFemale", L"Glider_ID_227_SharkSuit", L"Glider_ID_228_CelestialFemale",
        L"Glider_ID_229_Angler", L"Glider_ID_230_NeonGreen", L"Glider_ID_231_SpaceWandererMale", L"Glider_ID_232_HightowerDate",
        L"Glider_ID_233_HightowerDefault", L"Glider_ID_234_HightowerGrape", L"Glider_ID_235_HightowerSquashFemale", L"Glider_ID_236_HightowerTapasMale",
        L"Glider_ID_237_HightowerTomato", L"Glider_ID_238_Soy_RWO5D", L"Glider_ID_240_Maverick", L"Glider_ID_241_BackspinMale_97LM4",
        L"Glider_ID_243_Myth", L"Glider_ID_244_ChOneGlider", L"Glider_ID_245_DeliSandwich", L"Glider_ID_246_BabaYaga",
        L"Glider_ID_247_Skull", L"Glider_ID_248_York", L"Glider_ID_249_NexusWar", L"Glider_ID_250_EmbersMale",
        L"Glider_ID_251_TapDanceFemale", L"Glider_ID_252_PieManMale", L"Umbrella_Season_11", L"Umbrella_BuildABrella",
        L"Umbrella_Silver",
    };

    static bool StandsOnSomething(AFortPlayerPawnAthena* Pawn);

    static std::vector<const UObject*> BotGliderChoices;
    static std::map<void*, const UObject*> BotGliderOf;

    static const UObject* PickBotGlider()
    {
        static bool bResolved = false;

        if (!bResolved)
        {
            bResolved = true;

            static auto GliderItemClass = FindClass("AthenaGliderItemDefinition");

            const int Listed = (int)(sizeof(BotGliderIds) / sizeof(BotGliderIds[0]));
            std::string Missing;

            for (int i = 0; i < Listed; i++)
            {
                std::wstring Wide(BotGliderIds[i]);
                std::wstring Path = L"/Game/Athena/Items/Cosmetics/Gliders/" + Wide + L"." + Wide;
                std::string Narrow(Wide.begin(), Wide.end());

                const UObject* Glider = FindObject(Path.c_str(), UObject::StaticClass());

                if (!Glider)
                    Glider = TUObjectArray::FindObject<UObject>(Narrow.c_str());

                if (Glider && GliderItemClass && !Glider->IsA(GliderItemClass))
                    Glider = nullptr;

                if (Glider)
                {
                    BotGliderChoices.push_back(Glider);
                }
                else
                {
                    if (!Missing.empty())
                        Missing += ", ";

                    Missing += Narrow;
                }
            }

            LogLine("[GLIDE] %d of the %d bot gliders are on this build%s%s.", (int)BotGliderChoices.size(), Listed,
                    Missing.empty() ? "" : " -- not found: ", Missing.c_str());
        }

        if (BotGliderChoices.empty())
            return nullptr;

        return BotGliderChoices[(size_t)rand() % BotGliderChoices.size()];
    }

    struct FBotGlide
    {
        float JumpTime = 0.f;
        float JumpZ = 0.f;
        float OpenTime = -1.f;
        float OpenZ = 0.f;
        float LastDescentZ = 0.f;
        float LastDescentTime = 0.f;
        float NextReopenTime = 0.f;
        int Reopens = 0;
        bool bOpenLastTick = false;
    };

    static std::map<void*, FBotGlide> BotGlides;

    static int GGlideOpened = 0;
    static int GGlideOpenedByGame = 0;
    static int GGlideOpenedByFlag = 0;
    static int GGlideOpenFailed = 0;
    static int GGlideReopened = 0;
    static int GGlideLanded = 0;
    static int GGlideLandedGliding = 0;
    static bool bGliderForceOpenInFlight = false;
    static bool bGliderForceOpenBroken = false;

    static std::string BotPawnName(AFortPlayerPawnAthena* Pawn)
    {
        if (!Pawn || !Pawn->HasPlayerState() || !Pawn->PlayerState)
            return "a bot";

        const std::string Name = SafeNameOf((AFortPlayerStateAthena*)Pawn->PlayerState);
        return Name.empty() ? std::string("a bot") : Name;
    }

    static const char* OpenBotGlider(AFortPlayerPawnAthena* Pawn)
    {
        if (!Pawn || !Pawn->HasbIsParachuteOpen())
            return "";

        if (bGliderForceOpenInFlight)
        {
            bGliderForceOpenInFlight = false;
            bGliderForceOpenBroken = true;
            LogLine("[GLIDE] The game's force-open crashed on a bot -- gliders are opened with bIsParachuteOpen from now on.");
        }

        auto GliderIt = BotGliderOf.find((void*)Pawn);
        const UObject* Glider = (GliderIt != BotGliderOf.end()) ? GliderIt->second : nullptr;

        if (!bGliderForceOpenBroken && Glider && ((UObject*)Pawn)->GetFunction("ForceOpenParachuteAndOverrideGlider"))
        {
            const UObject* GliderArgument = Glider;
            bool bResetOverrideOnLanding = true;
            bool bIntoGliderRedeploy = false;

            bGliderForceOpenInFlight = true;
            ((BFortPlayerPawn*)Pawn)->ForceOpenParachuteAndOverrideGlider(GliderArgument, bResetOverrideOnLanding, bIntoGliderRedeploy);
            bGliderForceOpenInFlight = false;

            if (Pawn->bIsParachuteOpen)
                return "the game's force-open";
        }

        Pawn->bIsParachuteOpen = true;
        Pawn->OnRep_IsParachuteOpen(false);

        return Pawn->bIsParachuteOpen ? "bIsParachuteOpen" : "";
    }

    static void ForceClearSkydive(AFortPlayerPawnAthena* Pawn)
    {
        if (!Pawn)
            return;

        if (Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen)
        {
            Pawn->bIsParachuteOpen = false;
            Pawn->OnRep_IsParachuteOpen(true);
        }

        auto Chute = (BFortPlayerPawn*)Pawn;
        if (Chute->HasbIsParachuteForcedOpen() && Chute->bIsParachuteForcedOpen)
        {
            Chute->bIsParachuteForcedOpen = false;
            Chute->OnRep_IsParachuteForcedOpen();
        }

        if (Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving)
        {
            Pawn->bIsSkydiving = false;

            bool bWasSkydiving = true;
            Pawn->OnRep_IsSkydiving(bWasSkydiving);
        }
        if (Pawn->HasbIsSkydivingFromBus() && Pawn->bIsSkydivingFromBus)
            Pawn->bIsSkydivingFromBus = false;

        if (AFortPlayerPawnAthena::EndSkydivingOG)
            AFortPlayerPawnAthena::EndSkydiving(Pawn);
    }

    void TickLandings(UWorld* World)
    {
        if (World && World->GameState)
        {
            auto GS = (AFortGameStateAthena*)World->GameState;
            if (GS->HasPlayerArray())
            {
                for (int i = 0; i < GS->PlayerArray.Num(); i++)
                {
                    auto PS = (AFortPlayerStateAthena*)GS->PlayerArray[i];
                    if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                        continue;
                    auto Ctrl = (AFortPlayerControllerAthena*)PS->Owner;
                    if (!Ctrl)
                        continue;
                    auto Pawn = (AFortPlayerPawnAthena*)Ctrl->Pawn;
                    if (!Pawn || Pawn->GetHealth() <= 0.f)
                        continue;

                    if (GlidingBots.find((void*)Pawn) != GlidingBots.end())
                        continue;

                    bool bWalking = false;
                    if (Pawn->HasCharacterMovement() && Pawn->CharacterMovement &&
                        Pawn->CharacterMovement->HasMovementMode())
                    {
                        const uint8 Mode = Pawn->CharacterMovement->MovementMode;

                        if (Mode == 1 || Mode == 2)
                            bWalking = true;
                    }

                    const bool bSkydiveStuck =
                        (Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving) ||
                        (Pawn->HasbIsSkydivingFromBus() && Pawn->bIsSkydivingFromBus) ||
                        (Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen);

                    if (bSkydiveStuck && bWalking)
                    {
                        ForceClearSkydive(Pawn);
                        GlidingBots.erase((void*)Pawn);
                        GlidingSettledFor.erase((void*)Pawn);
                        MovedToIsland.insert((void*)Pawn);
                    }
                }
            }
        }

        if (GlidingBots.empty())
            return;

        const float Now = World ? (float)UGameplayStatics::GetTimeSeconds(World) : 0.f;

        for (auto it = GlidingBots.begin(); it != GlidingBots.end();)
        {
            auto Pawn = (AFortPlayerPawnAthena*)it->first;

            if (!Pawn)
            {
                GlidingSettledFor.erase(it->first);
                BotGlides.erase(it->first);
                it = GlidingBots.erase(it);
                continue;
            }

            const float Height = (float)Pawn->K2_GetActorLocation().Z;
            FBotGlide& Glide = BotGlides[it->first];

            if (Glide.LastDescentTime <= 0.f)
            {
                Glide.LastDescentZ = Height;
                Glide.LastDescentTime = Now;

                if (Glide.JumpTime <= 0.f)
                {
                    Glide.JumpTime = Now;
                    Glide.JumpZ = Height;
                }
            }

            const bool bGliderOpen = Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen;

            bool bDown = false;
            const char* Why = "";

            if (Pawn->HasCharacterMovement() && Pawn->CharacterMovement &&
                Pawn->CharacterMovement->HasMovementMode())
            {
                const uint8 Mode = Pawn->CharacterMovement->MovementMode;

                if ((Mode == 1 || Mode == 2) && StandsOnSomething(Pawn))
                {
                    bDown = true;
                    Why = "on the ground";
                }
                else if (Mode == 4)
                {
                    bDown = true;
                    Why = "in the water";
                }
            }

            if (Height < Glide.LastDescentZ - 20.f)
            {
                Glide.LastDescentZ = Height;
                Glide.LastDescentTime = Now;
            }
            else if (!bDown && (Now - Glide.LastDescentTime) > 1.5f)
            {
                bDown = true;
                Why = "stopped going down";
            }

            if (!bDown && (Now - Glide.JumpTime) > 240.f)
            {
                bDown = true;
                Why = "four minutes without landing";
            }

            it->second = Height;

            if (!bDown)
            {
                if (Glide.OpenTime >= 0.f && !bGliderOpen && Now >= Glide.NextReopenTime)
                {
                    Glide.NextReopenTime = Now + 0.5f;

                    Pawn->bIsParachuteOpen = true;
                    Pawn->OnRep_IsParachuteOpen(false);

                    Glide.Reopens++;
                    GGlideReopened++;

                    if (GGlideReopened <= 6)
                        LogLine("[GLIDE] %s's glider was closed in the air at Z=%.0f -- opened it again (now %s).",
                                BotPawnName(Pawn).c_str(), Height, Pawn->bIsParachuteOpen ? "open" : "STILL CLOSED");
                }

                Glide.bOpenLastTick = Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen;

                ++it;
                continue;
            }

            const bool bWasGliding = bGliderOpen || Glide.bOpenLastTick;

            GGlideLanded++;

            if (bWasGliding)
                GGlideLandedGliding++;

            if (GGlideLanded <= 8)
            {
                char Glided[96] = "";

                if (Glide.OpenTime >= 0.f)
                    snprintf(Glided, sizeof(Glided), ", glider opened at Z=%.0f and flown for %.1fs", Glide.OpenZ, Now - Glide.OpenTime);

                LogLine("[GLIDE] '%s' touched down (%s) at Z=%.0f, %.1fs after leaving the bus -- %s%s%s.", BotPawnName(Pawn).c_str(), Why,
                        Height, Now - Glide.JumpTime, bWasGliding ? "still under its glider" : "NOT under a glider", Glided,
                        Glide.Reopens > 0 ? " (it had to be re-opened in the air)" : "");
            }
            else if ((GGlideLanded % 20) == 0)
            {
                LogLine("[GLIDE] %d bot(s) down from the bus: %d still under the glider when they touched down, %d not.", GGlideLanded,
                        GGlideLandedGliding, GGlideLanded - GGlideLandedGliding);
            }

            ForceClearSkydive(Pawn);
            MovedToIsland.insert((void*)Pawn);

            GlidingSettledFor.erase(it->first);
            BotGlides.erase(it->first);
            BotGliderOf.erase(it->first);
            it = GlidingBots.erase(it);
        }

        static bool bSaidEveryoneDown = false;

        if (GlidingBots.empty() && GGlideLanded > 0 && !bSaidEveryoneDown)
        {
            bSaidEveryoneDown = true;
            LogLine("[GLIDE] Every bot is down from the bus: %d of %d were still under the glider when they touched down | gliders opened: "
                    "%d (%d with the game's force-open and the bot's own glider, %d with bIsParachuteOpen), %d could not be opened, "
                    "%d re-opened after closing in the air.",
                    GGlideLandedGliding, GGlideLanded, GGlideOpened, GGlideOpenedByGame, GGlideOpenedByFlag, GGlideOpenFailed, GGlideReopened);
        }
    }

    void TickParachutes(UWorld* World)
    {
        if (PendingParachuteOpen.empty())
            return;

        float Now = (float)UGameplayStatics::GetTimeSeconds(World);
        for (auto it = PendingParachuteOpen.begin(); it != PendingParachuteOpen.end();)
        {
            if (Now < it->second)
            {
                ++it;
                continue;
            }

            auto Pawn = (AFortPlayerPawnAthena*)it->first;
            it = PendingParachuteOpen.erase(it);

            if (!Pawn || GlidingBots.find((void*)Pawn) == GlidingBots.end())
                continue;

            const char* How = OpenBotGlider(Pawn);
            const float Z = (float)Pawn->K2_GetActorLocation().Z;

            FBotGlide& Glide = BotGlides[(void*)Pawn];

            if (*How)
            {
                Glide.OpenTime = Now;
                Glide.OpenZ = Z;

                GGlideOpened++;

                if (How[0] == 't')
                    GGlideOpenedByGame++;
                else
                    GGlideOpenedByFlag++;
            }
            else
            {
                GGlideOpenFailed++;
            }

            if ((GGlideOpened + GGlideOpenFailed) <= 10)
            {
                auto GliderIt = BotGliderOf.find((void*)Pawn);
                const UObject* Glider = (GliderIt != BotGliderOf.end()) ? GliderIt->second : nullptr;

                LogLine("[GLIDE] '%s' %s its glider (%s) at Z=%.0f, %.1fs after leaving the bus%s%s.", BotPawnName(Pawn).c_str(),
                        *How ? "opened" : "could NOT open", Glider ? Glider->Name.ToString().c_str() : "the default one", Z,
                        Glide.JumpTime > 0.f ? Now - Glide.JumpTime : 0.f, *How ? " -- " : "", How);
            }
        }
    }

    static bool bBusDeparted = false;

    static uint32 BotPersonalSeed(void* Pawn)
    {
        uint64 Value = (uint64)Pawn;

        Value ^= Value >> 33;
        Value *= 0xFF51AFD7ED558CCDull;
        Value ^= Value >> 33;

        return (uint32)Value;
    }

    static bool BotIsLookingAt(AFortPlayerPawnAthena* Me, const FVector& MyLoc, const FVector& ThemLoc)
    {
        const double dx = ThemLoc.X - MyLoc.X;
        const double dy = ThemLoc.Y - MyLoc.Y;
        const double Flat = sqrt(dx * dx + dy * dy);

        if (Flat <= (double)FConfiguration::BotHearingRange)
            return true;

        if (Flat < 1.0)
            return true;

        FVector Facing = Me->GetActorForwardVector();

        const double FacingLength = sqrt(Facing.X * Facing.X + Facing.Y * Facing.Y);

        if (FacingLength < 0.001)
            return true;

        const double Dot = ((Facing.X / FacingLength) * (dx / Flat)) + ((Facing.Y / FacingLength) * (dy / Flat));

        double HalfAngle = (double)FConfiguration::BotFieldOfView * 0.5;

        if (!(HalfAngle > 5.0) || HalfAngle > 180.0)
            HalfAngle = 60.0;

        return Dot >= cos(HalfAngle * 3.14159265358979323846 / 180.0);
    }

    static bool BotHasLineOfSight(AAIController* AIController, AActor* Them)
    {
        static int Available = -1;

        if (Available == -1)
        {
            Available = (AIController && AIController->GetFunction("LineOfSightTo")) ? 1 : 0;

            LogLine("[EYES] The game's own line-of-sight check %s -- bots %s see through walls.",
                    Available ? "is available" : "is NOT on this build",
                    Available ? "cannot" : "can still");
        }

        if (Available != 1 || !AIController || !Them)
            return true;

        FVector NoViewPoint{};

        return AIController->LineOfSightTo(Them, NoViewPoint, false);
    }

    static std::map<void*, std::pair<void*, int>> BotLastSaw;

    static bool BotCanSee(AAIController* AIController, AFortPlayerPawnAthena* Me, const FVector& MyLoc,
                          AFortPlayerPawnAthena* Them, AActor* ThemActor, int TickNow, bool bStrict = false)
    {
        if (!Me || !Them)
            return false;

        const FVector ThemLoc = Them->K2_GetActorLocation();

        const bool bInFront = BotIsLookingAt(Me, MyLoc, ThemLoc);
        const bool bClearLine = bInFront && BotHasLineOfSight(AIController, ThemActor);

        if (bInFront && bClearLine)
        {
            BotLastSaw[(void*)Me] = { (void*)Them, TickNow };
            return true;
        }

        if (bStrict)
            return false;

        auto Remembered = BotLastSaw.find((void*)Me);

        if (Remembered != BotLastSaw.end() && Remembered->second.first == (void*)Them)
        {
            int Memory = FConfiguration::BotMemoryTicks;

            if (Memory < 0)
                Memory = 0;

            if ((TickNow - Remembered->second.second) <= Memory)
                return true;

            BotLastSaw.erase(Remembered);
        }

        return false;
    }

    static bool BotHasLanded(void* Pawn)
    {
        if (!Pawn)
            return false;
        if (!bBusDeparted)
            return false;
        if (MovedToIsland.find(Pawn) == MovedToIsland.end())
            return false;
        if (GlidingBots.find(Pawn) != GlidingBots.end())
            return false;

        return true;
    }

    static bool BotCombatIsOpen()
    {
        if (!bBusDeparted)
            return false;

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return false;

        auto GS = (AFortGameStateAthena*)World->GameState;
        if (PlayersAreProtected(GS))
            return false;

        if (GS->HasGamePhase() && GS->GamePhase < GamePhase_SafeZones)
            return false;

        return true;
    }

    int SpawnBots(const FVector& Origin, int Count, float ScatterRadius, const std::wstring& SpawnerDataAssetPath)
    {
        if (Count > 100)
        {
            LogLine("[BotAI] Requested %d bots, capping at 100.\n", Count);
            Count = 100;
        }

        auto World = UWorld::GetWorld();
        if (!World)
        {
            LogLine("[BotAI] No world yet, can't spawn bots.\n");
            return 0;
        }

        auto AISystem = (UAthenaAISystem*)World->AISystem;
        if (!AISystem)
        {
            LogLine("[BotAI] World->AISystem is null -- can't spawn bots yet (too early in match startup?).\n");
            return 0;
        }

        static bool bBotManagerRequested = false;
        if (!bBotManagerRequested)
        {
            bBotManagerRequested = true;
            auto GameModeForManager = (AFortGameMode*)World->AuthorityGameMode;
            if (GameModeForManager)
            {
                auto Manager = GameModeForManager->GetServerBotManager();
                LogLine("[BotAI] GetServerBotManager() returned %s.\n", Manager ? "a manager" : "NULL");
            }
        }

        auto AISpawner = AISystem->AISpawner;
        if (!AISpawner)
        {
            LogLine("[BotAI] AISystem->AISpawner is null -- can't spawn bots.\n");
            return 0;
        }

        std::wstring path = SpawnerDataAssetPath.empty()
            ? L"/Game/Athena/AI/Phoebe/BP_AISpawnerData_Phoebe.BP_AISpawnerData_Phoebe_C"
            : SpawnerDataAssetPath;

        auto SpawnerDataClass = FindObject<UClass>(path.c_str());
        if (!SpawnerDataClass)
        {
            LogLine(
                "[BotAI] Could not find spawner data class at path (wide-string, check console encoding): "
                "this asset path may not exist on this build. Pass a different SpawnerDataAssetPath to "
                "BotAI::SpawnBots to try an alternative.\n");
            return 0;
        }

        TArray<AActor*> PlayerStartsLocal;
        static auto WarmupStartClass = FindClass("FortPlayerStartWarmup");
        if (WarmupStartClass)
            UGameplayStatics::GetAllActorsOfClass(World, WarmupStartClass, &PlayerStartsLocal);

        if (PlayerStartsLocal.Num() == 0)
        {
            LogLine(
                "[BotAI] No FortPlayerStartWarmup actors found -- refusing to spawn bots, since you asked "
                "for spawn-island only and I have no confirmed spawn-island location to use. This usually "
                "means it's too early (world/warmup not fully loaded yet) or this build names the class "
                "differently -- try again in a few seconds.\n");
            return 0;
        }

        int spawned = 0;
        for (int i = 0; i < Count; i++)
        {
            static std::vector<FVector> Used;
            AActor* Start = nullptr;
            double BestRoom = -1.0;
            for (int Try = 0; Try < 20; Try++)
            {
                auto One = PlayerStartsLocal[rand() % PlayerStartsLocal.Num()];
                if (!One)
                    continue;
                const FVector At = One->K2_GetActorLocation();
                double Room = 1e18;
                for (auto& U : Used)
                    Room = (std::min)(Room, ((double)At.X - U.X) * ((double)At.X - U.X) + ((double)At.Y - U.Y) * ((double)At.Y - U.Y));
                if (Room > BestRoom)
                {
                    BestRoom = Room;
                    Start = One;
                }
            }
            if (Start)
                Used.push_back(Start->K2_GetActorLocation());
            if (!Start)
                continue;
            FVector SpawnLoc = Start->K2_GetActorLocation();

            FTransform Transform{};
            Transform.Translation = SpawnLoc;
            FVector Scale = FVector(1, 1, 1);
            Transform.Scale3D = Scale;

            auto ComponentList = UFortAthenaAISpawnerData::CreateComponentListFromClass(SpawnerDataClass, World);
            if (!ComponentList)
            {
                LogLine("[BotAI] CreateComponentListFromClass returned null for bot %d, skipping.\n", i);
                continue;
            }

            int32 RequestID = AISpawner->RequestSpawn(ComponentList, Transform);
            if (RequestID >= 0)
            {
                spawned++;
            }
            else
            {
                LogLine("[BotAI] RequestSpawn failed (returned %d) for bot %d.\n", RequestID, i);
            }
        }

        LogLine("[BotAI] Queued %d/%d bot spawn request(s) via the native AI spawner.\n", spawned, Count);
        if (spawned == 0)
        {
            LogLine(
                "[BotAI] Zero bots queued. Check the messages above -- most likely AISystem wasn't ready "
                "yet (try calling this a moment after match start rather than immediately), or the spawner "
                "data asset path doesn't exist on this build.\n");
        }

        return spawned;
    }

    static bool TimeToJump(UWorld* World, AFortGameStateAthena* GameState, AFortPlayerPawnAthena* Pawn, const FVector& Rough, FVector& OutFrom);

    bool MoveSomeBotsToIsland(int MaxThisTick)
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return true;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return true;

        static std::vector<FVector> LandingPlan;
        static size_t LandingPlanCursor = 0;
        static bool bPlanBuilt = false;

        if (!bPlanBuilt)
        {
            bPlanBuilt = true;

            auto Normalize = [](std::string s) -> std::string
            {
                std::string out;
                for (char ch : s)
                {
                    if (ch == ' ' || ch == '\'')
                        continue;
                    out += (char)tolower((unsigned char)ch);
                }
                return out;
            };

            TArray<AActor*> PoiVolumesRaw;
            static auto PoiVolumeClass = FindClass("FortPoiVolume");
            if (PoiVolumeClass)
                UGameplayStatics::GetAllActorsOfClass(World, PoiVolumeClass, &PoiVolumesRaw);

            LogLine("[BotAI] Found %d POI volume(s) in the level.\n", PoiVolumesRaw.Num());

            struct FoundPoi { FVector Loc; std::vector<std::string> Tags; bool bUsed; };
            std::vector<FoundPoi> FoundPois;
            for (int i = 0; i < PoiVolumesRaw.Num(); i++)
            {
                auto Poi = (AFortPoiVolume*)PoiVolumesRaw[i];
                if (!Poi)
                    continue;

                FoundPoi fp;
                fp.Loc = Poi->K2_GetActorLocation();
                fp.bUsed = false;

                if (Poi->HasLocationTags())
                {
                    for (int t = 0; t < Poi->LocationTags.GameplayTags.Num(); t++)
                    {
                        auto& Tag = Poi->LocationTags.GameplayTags.Get(t, FGameplayTag::Size());
                        auto WideStr = Tag.TagName.ToString();
                        std::string TagStr(WideStr.begin(), WideStr.end());
                        fp.Tags.push_back(Normalize(TagStr));
                    }
                }
                FoundPois.push_back(fp);
            }

            std::vector<FoundPoi*> RealPois;
            for (auto& fp : FoundPois)
            {
                for (auto& tag : fp.Tags)
                {
                    if (tag.find("location.poi.") != std::string::npos)
                    {
                        RealPois.push_back(&fp);

                        LogLine("[BotAI] Real POI: %-40s at X=%.0f Y=%.0f Z=%.0f\n",
                               tag.c_str(), (float)fp.Loc.X, (float)fp.Loc.Y, (float)fp.Loc.Z);
                        break;
                    }
                }
            }

            LogLine("[BotAI] %zu real POI volume(s) identified out of %zu total volumes.\n",
                   RealPois.size(), FoundPois.size());

            std::vector<FVector> Plan;

            FVector BoundsOrigin{};
            FVector BoundsExtent{};
            bool bHaveBounds = false;

            if (GameState->HasMapInfo() && GameState->MapInfo && GameState->MapInfo->HasCachedPlayableBoundsForClients())
            {
                auto& B = GameState->MapInfo->CachedPlayableBoundsForClients;
                BoundsOrigin = B.Origin;
                BoundsExtent = B.BoxExtent;

                if (BoundsExtent.X > 1000.0 && BoundsExtent.Y > 1000.0)
                    bHaveBounds = true;
                LogLine("[BotAI] Playable bounds: origin X=%.0f Y=%.0f Z=%.0f extent X=%.0f Y=%.0f (usable=%s)\n",
                       (float)BoundsOrigin.X, (float)BoundsOrigin.Y, (float)BoundsOrigin.Z,
                       (float)BoundsExtent.X, (float)BoundsExtent.Y, bHaveBounds ? "yes" : "no");
            }
            else
            {
                LogLine("[BotAI] MapInfo/CachedPlayableBoundsForClients unavailable.\n");
            }

            if (!bHaveBounds)
            {
                BoundsOrigin = FVector(0, 0, 0);
                BoundsExtent = FVector(112000, 112000, 0);
                LogLine("[BotAI] Using fallback playable bounds +/-112000 (derived from level overlay extents).\n");
            }

            {
                int total = FConfiguration::AutoFillTargetPlayerCount;
                if (total < 1) total = 100;

                int cols = (int)ceil(sqrt((double)total));
                if (cols < 1) cols = 1;
                int rows = (total + cols - 1) / cols;

                double usableX = BoundsExtent.X * 1.55;
                double usableY = BoundsExtent.Y * 1.55;
                double startX = BoundsOrigin.X - usableX * 0.5;
                double startY = BoundsOrigin.Y - usableY * 0.5;
                double cellW = usableX / (double)cols;
                double cellH = usableY / (double)rows;

                for (int i = 0; i < total; i++)
                {
                    int cx = i % cols;
                    int cy = i / cols;

                    double jx = ((double)(rand() % 1000) / 1000.0) * cellW * 0.85 + cellW * 0.075;
                    double jy = ((double)(rand() % 1000) / 1000.0) * cellH * 0.85 + cellH * 0.075;

                    FVector Spot{};
                    Spot.X = startX + cx * cellW + jx;
                    Spot.Y = startY + cy * cellH + jy;
                    Spot.Z = 0.0;
                    Plan.push_back(Spot);
                }

                LogLine("[BotAI] Built %zu widely-spread landing spots on a %dx%d grid (usable %.0fx%.0f).\n",
                       Plan.size(), cols, rows, (float)usableX, (float)usableY);
            }

            {
                const char* Wanted = FConfiguration::HotDropPoi;
                int HowMany = FConfiguration::HotDropBots;

                if (HowMany > (int)Plan.size())
                    HowMany = (int)Plan.size();

                if (Wanted && *Wanted && HowMany > 0)
                {
                    FVector Middle{};
                    bool bFound = false;

                    const std::string WantedTag = Normalize(Wanted);

                    for (auto* Poi : RealPois)
                    {
                        for (auto& tag : Poi->Tags)
                        {
                            if (tag.find(WantedTag) == std::string::npos)
                                continue;

                            const double Away = sqrt((double)Poi->Loc.X * (double)Poi->Loc.X +
                                                     (double)Poi->Loc.Y * (double)Poi->Loc.Y);

                            if (Away < 1000.0)
                            {
                                LogLine("[BotAI] The level's \"%s\" volume says it is at the map origin, "
                                        "which cannot be right -- using the recording instead.", Wanted);
                                continue;
                            }

                            Middle = Poi->Loc;
                            bFound = true;
                            break;
                        }

                        if (bFound)
                            break;
                    }

                    if (bFound)
                        LogLine("[BotAI] Hot drop \"%s\" found as a POI volume at X=%.0f Y=%.0f.",
                                Wanted, (float)Middle.X, (float)Middle.Y);
                    else if (PlaceDump::GetLandmark(Wanted, Middle))
                    {
                        bFound = true;
                        LogLine("[BotAI] Hot drop \"%s\" taken from the recorded places at X=%.0f Y=%.0f.",
                                Wanted, (float)Middle.X, (float)Middle.Y);
                    }

                    if (!bFound)
                        LogLine("[BotAI] Hot drop \"%s\" is not a POI volume on this map and there is no "
                                "recording by that name -- everyone spreads out as usual.", Wanted);
                    else
                    {
                        std::vector<FVector> Spots((size_t)HowMany);

                        int Got = PlaceDump::GetPlacesNear(Middle, FConfiguration::HotDropRadius,
                                                           HowMany, Spots.data());

                        if (Got <= 0)
                        {
                            for (int i = 0; i < HowMany; i++)
                            {
                                const double Angle = ((double)(rand() % 3600) / 10.0) * 3.14159265358979323846 / 180.0;
                                const double Away = (double)FConfiguration::HotDropRadius * ((double)(rand() % 1000) / 1000.0);

                                Spots[(size_t)i] = Middle;
                                Spots[(size_t)i].X += cos(Angle) * Away;
                                Spots[(size_t)i].Y += sin(Angle) * Away;
                            }

                            Got = HowMany;
                        }

                        for (int i = 0; i < Got && i < (int)Plan.size(); i++)
                            Plan[(size_t)i] = Spots[(size_t)i];

                        LogLine("[BotAI] %d bot(s) are dropping on \"%s\"; the other %d spread out over the map.",
                                Got, Wanted, (int)Plan.size() - Got);
                    }
                }
            }

            for (size_t i = Plan.size(); i > 1; i--)
            {
                size_t j = (size_t)(rand() % (int)i);
                std::swap(Plan[i - 1], Plan[j]);
            }

            LandingPlan = Plan;
            LogLine("[BotAI] Landing plan built: %zu destinations.\n", LandingPlan.size());
        }

        if (LandingPlan.empty())
        {
            LogLine("[BotAI] Landing plan is empty -- can't place bots on the island.\n");
            return true;
        }

        int movedThisTick = 0;
        bool anyRemaining = false;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            if (movedThisTick >= MaxThisTick)
            {
                anyRemaining = true;
                break;
            }

            auto PlayerState = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            auto Controller = (AFortPlayerControllerAthena*)PlayerState->Owner;
            if (!Controller)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)Controller->Pawn;
            if (!Pawn)
                continue;

            if (MovedToIsland.find((void*)Pawn) != MovedToIsland.end())
                continue;
            static std::map<void*, size_t> PlanOf;
            auto Planned = PlanOf.find((void*)Pawn);
            if (Planned == PlanOf.end())
                Planned = PlanOf.emplace((void*)Pawn, LandingPlanCursor++).first;

            FVector Dest{};
            if (!TimeToJump(World, GameState, Pawn, LandingPlan[Planned->second % LandingPlan.size()], Dest))
            {
                anyRemaining = true;
                continue;
            }
            MovedToIsland.insert((void*)Pawn);

            FVector Before = Pawn->K2_GetActorLocation();

            bool bTeleported = Pawn->K2_TeleportTo(Dest, Pawn->K2_GetActorRotation());
            if (!bTeleported)
                Pawn->K2_SetActorLocation(Dest, false, (void*)nullptr, true);

            Pawn->BeginSkydiving(true);

            if (Pawn->HasbIsSkydivingFromBus() && !Pawn->bIsSkydivingFromBus)
                Pawn->bIsSkydivingFromBus = true;
            if (Pawn->HasbIsSkydiving() && !Pawn->bIsSkydiving)
            {
                Pawn->bIsSkydiving = true;
                bool bWasSkydiving = false;
                Pawn->OnRep_IsSkydiving(bWasSkydiving);
            }

            const UObject* Glider = PickBotGlider();
            if (Glider)
                BotGliderOf[(void*)Pawn] = Glider;

            FVector After = Pawn->K2_GetActorLocation();
            double movedDistSq = (After.X - Before.X) * (After.X - Before.X)
                               + (After.Y - Before.Y) * (After.Y - Before.Y);

            if (LandingLogCount < 12)
            {
                LandingLogCount++;
                LogLine("[BotAI] Land#%d: target X=%.0f Y=%.0f Z=%.0f | teleport=%s | ended X=%.0f Y=%.0f Z=%.0f | moved %.0f units | skydiving=%s | glider=%s\n",
                       LandingLogCount,
                       (float)Dest.X, (float)Dest.Y, (float)Dest.Z,
                       bTeleported ? "OK" : "REFUSED->forced",
                       (float)After.X, (float)After.Y, (float)After.Z,
                       (float)sqrt(movedDistSq),
                       (Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving) ? "yes" : "NO",
                       Glider ? Glider->Name.ToString().c_str() : "default");
            }

            const float DropTime = (float)UGameplayStatics::GetTimeSeconds(World);

            GlidingBots[(void*)Pawn] = (float)After.Z;
            GlidingSettledFor[(void*)Pawn] = 0;

            FBotGlide& Glide = BotGlides[(void*)Pawn];
            Glide = FBotGlide{};
            Glide.JumpTime = DropTime;
            Glide.JumpZ = (float)After.Z;
            Glide.LastDescentZ = (float)After.Z;
            Glide.LastDescentTime = DropTime;

            movedThisTick++;
        }

        return !anyRemaining;
    }

    void ThankAllBots()
    {
        if (!bBusDeparted)
            return;

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        float Now = (float)UGameplayStatics::GetTimeSeconds(World);
        if ((Now - LastThankTime) < 1.0f)
            return;
        LastThankTime = Now;

        int thanksThisPass = 3;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PlayerState = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            auto Controller = (AActor*)PlayerState->Owner;
            if (!Controller)
                continue;

            if (ThankedBots.find((void*)Controller) != ThankedBots.end())
                continue;
            ThankedBots.insert((void*)Controller);

            if (PlayerState->HasbThankedBusDriver())
            {
                PlayerState->bThankedBusDriver = true;
                PlayerState->OnRep_ThankedBusDriver();

                if (PlayerState->HasPlayerNamePrivate())
                {
                    auto Wide = PlayerState->PlayerNamePrivate.ToString();
                    std::string Narrow(Wide.begin(), Wide.end());

                    if (!Narrow.empty())
                        LogLine("[BUS] %s thanked the bus driver.", Narrow.c_str());
                }
            }

            if (--thanksThisPass <= 0)
                break;
        }
    }

    void LogHudState()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !World->AuthorityGameMode)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
        if (!GameState->HasPlayerArray())
            return;

        static float LastHudLog = -1000.f;
        float Now = (float)UGameplayStatics::GetTimeSeconds(World);
        if ((Now - LastHudLog) < 5.0f)
            return;
        LastHudLog = Now;

        int trueAliveBots = 0;
        int trueAliveHumans = 0;
        int botsWithPawn = 0;
        int botsDeadPawn = 0;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || NPCs::IsNPC(PS)) continue;
            bool bIsBot = PS->HasbIsABot() && PS->bIsABot;

            auto OwnerActor = (AActor*)PS->Owner;
            AFortPlayerPawnAthena* Pw = nullptr;
            if (OwnerActor)
                Pw = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)OwnerActor)->Pawn;

            bool bAlive = Pw && Pw->GetHealth() > 0.f;

            if (bIsBot)
            {
                if (Pw) botsWithPawn++; else botsDeadPawn++;
                if (bAlive) trueAliveBots++;
            }
            else if (bAlive)
            {
                trueAliveHumans++;
            }
        }

        int hudPlayersLeft = GameState->HasPlayersLeft() ? (int)GameState->PlayersLeft : -1;
        int hudTeamsLeft   = GameState->HasTeamsLeft()   ? (int)GameState->TeamsLeft   : -1;
        int aliveArrayNum  = GameMode->HasAlivePlayers() ? GameMode->AlivePlayers.Num() : -1;
        int trueAlive      = trueAliveBots + trueAliveHumans;

        LogLine("[HUD] PlayersLeft(shown)=%d TeamsLeft(shown)=%d | TRUE alive=%d (bots=%d humans=%d) | AlivePlayers[]=%d PlayerArray=%d | bots w/pawn=%d w/o=%d%s\n",
               hudPlayersLeft, hudTeamsLeft, trueAlive, trueAliveBots, trueAliveHumans,
               aliveArrayNum, GameState->PlayerArray.Num(), botsWithPawn, botsDeadPawn,
               (hudPlayersLeft != trueAlive) ? "  <<< MISMATCH: HUD disagrees with reality" : "");

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || NPCs::IsNPC(PS)) continue;
            bool bIsBot = PS->HasbIsABot() && PS->bIsABot;

            int kills = PS->HasKillScore() ? (int)PS->KillScore : -1;
            int killScore = PS->HasKillScore() ? (int)PS->KillScore : -1;

            if (!bIsBot)
            {
                std::string nm;
                if (PS->HasPlayerNamePrivate())
                {
                    auto w = PS->PlayerNamePrivate.ToString();
                    nm.assign(w.begin(), w.end());
                }
                LogLine("[HUD] Human '%s': Kills(shown)=%d KillScore=%d\n", nm.c_str(), kills, killScore);
            }
            else if (kills > 0)
            {
                LogLine("[HUD] Bot has %d kill(s) (KillScore=%d)\n", kills, killScore);
            }
        }
    }

    void UpdateHudCounts()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray() || !GameState->HasPlayersLeft())
            return;

        int trueAlive = 0;
        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || NPCs::IsNPC(PS))
                continue;

            auto OwnerActor = (AActor*)PS->Owner;
            if (!OwnerActor)
                continue;

            auto Pw = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)OwnerActor)->Pawn;
            if (Pw && Pw->GetHealth() > 0.f)
                trueAlive++;
        }

        if (trueAlive <= 0)
            return;

        if ((int)GameState->PlayersLeft != trueAlive)
        {
            int before = (int)GameState->PlayersLeft;
            GameState->PlayersLeft = trueAlive;
            GameState->OnRep_PlayersLeft();
            if (GameState->HasTeamsLeft())
                GameState->TeamsLeft = trueAlive;

            LogLine("[HUD] PlayersLeft corrected %d -> %d (live recount).\n", before, trueAlive);
        }
    }

    static void NoOpExecFunction(void*, void*, void*)
    {
        static int Calls = 0;

        if (++Calls <= 5)
        {
            printf("[Storm] A silenced distant-storm function was called (%d) -- did nothing, as intended.\n", Calls);
            fflush(stdout);
        }
    }

    static void SilenceDistantStorm()
    {
        static bool bDone = false;
        if (bDone)
            return;

        static int Countdown = 0;
        static int Attempts = 0;

        if (Countdown-- > 0)
            return;

        Countdown = 15;

        if (++Attempts > 240)
        {
            bDone = true;
            printf("[SafeZone] Never found the safe zone indicator class -- distant storm left as it is.\n");
            fflush(stdout);
            return;
        }

        const UStruct* IndicatorClass = (const UStruct*)FindClass("SafeZoneIndicator_C");

        if (!IndicatorClass)
        {
            const int Total = TUObjectArray::Num();

            for (int i = 0; i < Total; i++)
            {
                auto Obj = TUObjectArray::GetObjectByIndex(i);

                if (!Obj || !Obj->Class || !(Obj->Class->GetCastFlags() & 0x20))
                    continue;

                auto RawName = Obj->Name.ToString();
                std::string Lowered;
                for (const char* p = RawName.c_str(); *p; p++)
                    Lowered += (char)tolower((unsigned char)*p);

                if (Lowered.find("safezoneindicator") != std::string::npos)
                {
                    IndicatorClass = (const UStruct*)Obj;
                    break;
                }
            }
        }

        if (!IndicatorClass)
            return;

        bDone = true;

        int Silenced = 0;

        for (const UStruct* Cls = IndicatorClass; Cls; Cls = Cls->GetSuper())
        {
            for (const UField* Child = Cls->GetChildren(); Child; Child = Child->GetNext())
            {
                if (!Child->Class || !(Child->Class->GetCastFlags() & 0x80000))
                    continue;

                auto RawName = Child->GetName().ToString();
                std::string Lowered;
                for (const char* p = RawName.c_str(); *p; p++)
                    Lowered += (char)tolower((unsigned char)*p);

                if (Lowered.find("distant") == std::string::npos && Lowered.find("oneshot") == std::string::npos)
                    continue;

                Hooking::ExecHook((UFunction*)Child, (void*)&NoOpExecFunction);
                Silenced++;

                printf("[SafeZone] Silenced cosmetic storm function \"%s\".\n", RawName.c_str());
            }
        }

        if (Silenced == 0)
            printf("[SafeZone] Found the indicator class but no distant-storm functions on it.\n");
        else
            printf("[SafeZone] %d distant-storm function(s) silenced -- that is the one that crashes.\n", Silenced);

        fflush(stdout);
    }

    static const float kZoneWait[] = {
        170.f,
        120.f,
         90.f,
         80.f,
         50.f,
         30.f,
          0.f,
          0.f,
          0.f,
         10.f,
    };
    static const float kZoneShrink[] = {
        210.f,
        120.f,
         90.f,
         70.f,
         60.f,
         60.f,
         55.f,
         50.f,
         75.f,
         10.f,
    };
    static const int kZoneCount = (int)(sizeof(kZoneWait) / sizeof(kZoneWait[0]));

    static void ApplyCustomZoneTimings(AFortGameMode* GameMode)
    {
        if (!GameMode || !GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
            return;

        auto Indicator = GameMode->SafeZoneIndicator;
        if (!Indicator->HasSafeZonePhases())
            return;

        auto& Phases = Indicator->SafeZonePhases;
        const int N = Phases.Num();
        if (N <= 0)
            return;

        static bool bLogged = false;
        for (int i = 0; i < N; i++)
        {
            int idx = i;
            if (idx >= kZoneCount)
                idx = kZoneCount - 1;

            auto& Phase = Phases.Get(i, FFortSafeZonePhaseInfo::Size());
            if (FFortSafeZonePhaseInfo::HasWaitTime())
            {
                float W = kZoneWait[idx];
                Phase.WaitTime = W;
            }
            if (FFortSafeZonePhaseInfo::HasShrinkTime())
            {
                float S = kZoneShrink[idx];
                Phase.ShrinkTime = S;
            }
        }

        if (!bLogged)
        {
            bLogged = true;
            LogLine("[SafeZone] Applied custom phase timings (%d phases).", N);
        }
    }

    static void EnsureStormTimingData(AFortGameStateAthena* GameState)
    {
        static bool bDone = false;

        if (bDone || !GameState || !GameState->HasMapInfo() || !GameState->MapInfo)
            return;

        auto MapInfo = GameState->MapInfo;

        if (!MapInfo->HasSafeZoneDefinition())
            return;

        bDone = true;

        auto& Definition = MapInfo->SafeZoneDefinition;

        if (FFortSafeZoneDefinition::HasWaitTime())
        {
            auto& WaitTime = Definition.WaitTime;
            WaitTime.Value = kZoneWait[0];
            WaitTime.Curve.CurveTable = nullptr;
            GStormMapDataWasRepaired = true;
            printf("[SafeZone] Definition WaitTime forced to %.0fs (phase 1 form).\n", kZoneWait[0]);
        }

        if (FFortSafeZoneDefinition::HasShrinkTime())
        {
            auto& ShrinkTime = Definition.ShrinkTime;
            ShrinkTime.Value = kZoneShrink[0];
            ShrinkTime.Curve.CurveTable = nullptr;
            GStormMapDataWasRepaired = true;
            printf("[SafeZone] Definition ShrinkTime forced to %.0fs (phase 1 close).\n", kZoneShrink[0]);
        }

        fflush(stdout);
    }

    static bool InfiniteCircle(FVector& OutCentre, float& OutRadius);
    static void InfiniteBotDied(void* Ctrl);
    static void InfiniteNames(std::set<std::string>& Out);
    static std::string InfiniteArrival(AFortPlayerStateAthena* PS);
    static bool InfiniteShields(void* Pawn, bool bInAir);
    static void ShieldNewPawn(void* Pawn);
    static const char* InfiniteOver();

    static bool GetSafeZoneCircle(AFortGameMode* GameMode, FVector& OutCentre, float& OutRadius)
    {
        if (InfiniteCircle(OutCentre, OutRadius))
            return true;
        if (!GameMode || !GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
            return false;

        auto Indicator = GameMode->SafeZoneIndicator;

        bool bHaveCentre = false;

        if (Indicator->HasNextCenter())
        {
            OutCentre = Indicator->NextCenter;
            bHaveCentre = true;
        }
        else if (Indicator->HasLastCenter())
        {
            OutCentre = Indicator->LastCenter;
            bHaveCentre = true;
        }
        else if (Indicator->HasPreviousCenter())
        {
            OutCentre = Indicator->PreviousCenter;
            bHaveCentre = true;
        }

        if (!bHaveCentre)
            return false;

        OutRadius = 0.f;
        if (Indicator->HasNextRadius())
            OutRadius = (float)Indicator->NextRadius;
        if (!(OutRadius > 0.f) && Indicator->HasLastRadius())
            OutRadius = (float)Indicator->LastRadius;
        if (!(OutRadius > 0.f) && Indicator->HasPreviousRadius())
            OutRadius = (float)Indicator->PreviousRadius;

        if (!(OutRadius > 0.f))
            return false;

        if (OutCentre.X == 0.0 && OutCentre.Y == 0.0 && OutCentre.Z == 0.0)
            return false;

        return true;
    }

    static int GetStormPhase(AFortGameMode* GameMode)
    {
        if (!GameMode)
            return 0;

        if (GameMode->HasSafeZoneIndicator() && GameMode->SafeZoneIndicator && GameMode->SafeZoneIndicator->HasCurrentPhase())
            return (int)GameMode->SafeZoneIndicator->CurrentPhase;

        if (GameMode->HasSafeZonePhase())
            return (int)GameMode->SafeZonePhase;

        return 0;
    }

    static float StormDamagePerSecond(int Phase)
    {
        static const float Table[] = {
             1.f,
             1.f,
             1.f,
             2.f,
             5.f,
             8.f,
             10.f,
             10.f,
             10.f,
             10.f,
        };

        const int Count = (int)(sizeof(Table) / sizeof(Table[0]));

        if (Phase < 0)
            Phase = 0;
        if (Phase >= Count)
            Phase = Count - 1;

        float Damage = Table[Phase] * FConfiguration::StormDamageScale;

        if (!(Damage > 0.f))
            Damage = 0.f;

        return Damage;
    }

    static int GStormTick = 0;

    static std::map<void*, float> LastKnownHealth;

    static std::map<void*, int> LastPlayerDamageTick;

    static std::map<void*, int> LastOutsideZoneTick;

    static std::map<void*, FVector> LastKnownLocation;

    static void ApplyStormDamage(AFortGameMode* GameMode, AFortGameStateAthena* GameState, int TickNow)
    {
        if (!FConfiguration::bManageStormDamage || FConfiguration::bDisableStorm)
        {
            if (GameState && GameState->HasPlayerArray())
            {
                for (int i = 0; i < GameState->PlayerArray.Num(); i++)
                {
                    auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
                    if (!PS || NPCs::IsNPC(PS))
                        continue;

                    auto Owner = (AActor*)PS->Owner;
                    if (!Owner)
                        continue;

                    auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Owner)->Pawn;
                    if (!Pawn)
                        continue;

                    if (Pawn->HasbIsInsideSafeZone() && !Pawn->bIsInsideSafeZone)
                        LastOutsideZoneTick[(void*)Owner] = TickNow;
                }
            }

            return;
        }

        if (!GameMode || !GameState || !GameState->HasPlayerArray())
            return;

        const float Now = (float)UGameplayStatics::GetTimeSeconds(GameState);

        static float LastRunTime = 0.f;
        float Delta = Now - LastRunTime;
        LastRunTime = Now;

        if (!(Delta > 0.f) || Delta > 1.0f)
            return;

        const int Phase = GetStormPhase(GameMode);
        const float PerSecond = StormDamagePerSecond(Phase);
        const float ThisTick = PerSecond * Delta;

        static int Reported = 0;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || NPCs::IsNPC(PS))
                continue;

            auto Owner = (AActor*)PS->Owner;
            if (!Owner)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Owner)->Pawn;
            if (!Pawn)
                continue;

            const float Health = Pawn->GetHealth();
            auto Previous = LastKnownHealth.find((void*)Owner);
            const float Before = (Previous != LastKnownHealth.end()) ? Previous->second : Health;

            LastKnownHealth[(void*)Owner] = Health;

            if (Health <= 0.f)
                continue;

            const bool bOutside = Pawn->HasbIsInsideSafeZone() && !Pawn->bIsInsideSafeZone;
            if (!bOutside)
                continue;

            LastOutsideZoneTick[(void*)Owner] = TickNow;

            if (Pawn->HasbIsInvulnerable() && Pawn->bIsInvulnerable)
                continue;

            auto Hit = LastPlayerDamageTick.find((void*)Owner);
            const bool bTradingShots = (Hit != LastPlayerDamageTick.end()) && ((TickNow - Hit->second) < 20);

            float Take = ThisTick;

            if (!bTradingShots)
            {
                const float Lost = Before - Health;

                if (Lost > 0.f)
                    Take = ThisTick - Lost;
            }

            if (!(Take > 0.f))
                continue;

            float Target = Health - Take;

            if (Target < 0.f)
                Target = 0.f;

            Pawn->SetHealth(Target);
            LastKnownHealth[(void*)Owner] = Target;

            if (++Reported <= 3)
                LogLine("[ZONE] Storm holding at %.1f health a second (phase %d): took %.2f off this tick%s.",
                        PerSecond, Phase, Take, bTradingShots ? " on top of the shot they just took" : "");
        }
    }

    static void LogStormState(AFortGameMode* GameMode, AFortGameStateAthena* GameState)
    {
        if (!FConfiguration::bStormLog || !(FConfiguration::StormLogIntervalSeconds > 0.f))
            return;

        if (!GameMode || !GameMode->HasSafeZoneIndicator() || !GameMode->SafeZoneIndicator)
            return;

        auto Indicator = GameMode->SafeZoneIndicator;

        const float Now = (float)UGameplayStatics::GetTimeSeconds(GameState);

        static float NextReport = 0.f;
        if (Now < NextReport)
            return;
        NextReport = Now + FConfiguration::StormLogIntervalSeconds;

        const int Phase = Indicator->HasCurrentPhase()
                              ? (int)Indicator->CurrentPhase
                              : (GameMode->HasSafeZonePhase() ? (int)GameMode->SafeZonePhase : -1);

        const float Start = Indicator->HasSafeZoneStartShrinkTime() ? (float)Indicator->SafeZoneStartShrinkTime : -1.f;
        const float Finish = Indicator->HasSafeZoneFinishShrinkTime() ? (float)Indicator->SafeZoneFinishShrinkTime : -1.f;
        const float NextRadius = Indicator->HasNextRadius() ? (float)Indicator->NextRadius : -1.f;

        float CurrentRadius = -1.f;
        if (Indicator->HasPreviousRadius() && Indicator->PreviousRadius > 0.f)
            CurrentRadius = (float)Indicator->PreviousRadius;
        else if (Indicator->HasLastRadius())
            CurrentRadius = (float)Indicator->LastRadius;

        const char* What = (Now < Start) ? "holding" : (Now < Finish ? "CLOSING" : "due to move on");

        printf("[Storm] phase %d, %s -- starts closing in %.1fs, done in %.1fs | radius %.0f -> %.0f\n",
               Phase, What, Start - Now, Finish - Now, CurrentRadius, NextRadius);
        fflush(stdout);
    }

    static std::map<void*, std::pair<void*, int>> BotTopDamager;

    static std::map<void*, std::pair<void*, int>> BotLastDamager;

    static AFortPlayerStateAthena* StateHeldBy(AActor* Holder)
    {
        const uint32 Off = Holder ? Holder->GetOffset("PlayerState") : (uint32)-1;
        auto State = Off == (uint32)-1 ? nullptr : *(AActor**)(__int64(Holder) + Off);
        return State && State->IsA<AFortPlayerStateAthena>() ? (AFortPlayerStateAthena*)State : nullptr;
    }

    static AFortPlayerStateAthena* ResolveDamagerState(AActor* Causer)
    {
        if (!Causer)
            return nullptr;

        if (Causer->IsA<AFortPlayerStateAthena>())
            return (AFortPlayerStateAthena*)Causer;

        if (Causer->IsA<AFortPlayerPawnAthena>())
        {
            auto PawnController = (AActor*)((AFortPlayerPawnAthena*)Causer)->Controller;

            return StateHeldBy(PawnController);
        }

        if (Causer->GetOffset("PlayerState") != (uint32)-1)
            return StateHeldBy(Causer);

        static int Depth = 0;
        AActor* Owner = Causer->HasOwner() ? (AActor*)Causer->Owner : nullptr;
        if (!Owner || Owner == Causer || Depth >= 3)
            return nullptr;
        Depth++;
        auto Found = ResolveDamagerState(Owner);
        Depth--;
        return Found;
    }

    struct FFatalBlow { AFortPlayerStateAthena* Killer; int Tick; };
    static std::map<void*, FFatalBlow> FatalBlows;
    static std::map<void*, TWeakObjectPtr<AFortPlayerPawnAthena>> LastPawnOf;
    static std::map<void*, std::map<void*, int>> DamageBy;

    static const int LastDamagerValidTicks = 450;

    static void (*OnBotPawnDiedOG)(UObject*, FFrame&, void*) = nullptr;
    static void ReadFatalBlow(UObject* Context, FFrame& Stack)
    {
        if (!Context || Stack.Code || !Stack.Locals)
            return;
        auto InstigatedBy = *(AActor**)(Stack.Locals + 0x10);
        auto DamageCauser = *(AActor**)(Stack.Locals + 0x18);
        auto Killer = ResolveDamagerState(InstigatedBy);
        if (!Killer)
            Killer = ResolveDamagerState(DamageCauser);
        if (Killer == (AFortPlayerStateAthena*)((AFortPlayerControllerAthena*)Context)->PlayerState)
            Killer = nullptr;
        FatalBlows[(void*)Context] = { Killer, GStormTick };
    }

    static void OnBotPawnDied(UObject* Context, FFrame& Stack, void* Ret)
    {
        __try
        {
            ReadFatalBlow(Context, Stack);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        if (OnBotPawnDiedOG)
            OnBotPawnDiedOG(Context, Stack, Ret);
    }

    static void ListenForDeaths()
    {
        static bool bDone = false;
        if (bDone)
            return;
        bDone = true;
        auto Default = AFortAthenaAIBotController::GetDefaultObj();
        auto Fn = Default ? (UFunction*)Default->GetFunction("OnPossesedPawnDied") : nullptr;
        if (Fn)
            Hooking::ExecHook(Fn, OnBotPawnDied, OnBotPawnDiedOG);
        LogLine("[ELIM] Listening to the killing blows: %s.", Fn ? "yes" : "NOT FOUND");
    }

    static int32 DamagerInfoSize()
    {
        static int32 Size = -1;

        if (Size == -1)
        {
            auto Struct = FindStruct("DamagerInfo");
            Size = Struct ? Struct->GetPropertiesSize() : (int32)sizeof(FDamagerInfo);

            if (Size <= 0 || Size > 0x200)
                Size = (int32)sizeof(FDamagerInfo);
        }

        return Size;
    }

    static void WipeTheSlateAtBusTime(AFortGameStateAthena* GameState)
    {
        static bool bDone = false;

        if (!GameState || !GameState->HasPlayerArray())
            return;

        if (PlayersAreProtected(GameState))
        {
            bDone = false;
            LandedBots.clear();
            return;
        }

        if (bDone)
            return;

        bDone = true;

        int Healed = 0;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasOwner() || !PS->Owner)
                continue;

            auto Owner = (AActor*)PS->Owner;
            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Owner)->Pawn;
            if (!Pawn)
                continue;

            const float Health = Pawn->GetHealth();

            if (Health > 0.f && Health < FConfiguration::FullHealth())
            {
                float Full = FConfiguration::FullHealth();
                Pawn->SetHealth(Full);
                Healed++;
            }

            LastKnownHealth.erase((void*)Owner);
            LastPlayerDamageTick.erase((void*)Owner);
            BotTopDamager.erase((void*)Owner);
            BotLastDamager.erase((void*)Owner);
            ShotAtBy.erase((void*)Owner);
            AggroedByHuman.erase((void*)Owner);
        }

        LogLine("[LANDED] Everyone is on the ground. %d player(s) healed back to full and every scratch from the island "
                "and the bus forgotten. Damage and eliminations start counting from here.", Healed);
    }

    static constexpr double kTile   = 512.0;
    static constexpr double kFloor  = 384.0;
    static constexpr double kSub    = 128.0;

    static double SnapTile(double v)
    {
        return round(v / kTile) * kTile;
    }

    static double SnapFloorZ(double v)
    {
        return round(v / kFloor) * kFloor;
    }

    static bool BuildFacesEastWest(double Yaw)
    {
        const long Quarter = lround(Yaw / 90.0);
        return (Quarter % 2) != 0;
    }

    static FVector SnapBuildLocation(const FVector& V, double Yaw)
    {
        if (BuildFacesEastWest(Yaw))
            return FVector{ SnapTile(V.X - 256.0) + 256.0, SnapTile(V.Y), SnapFloorZ(V.Z) };

        return FVector{ SnapTile(V.X), SnapTile(V.Y - 256.0) + 256.0, SnapFloorZ(V.Z) };
    }

    static FRotator SnapBuildRotation(const FRotator& R)
    {
        FRotator Out{};
        Out.Pitch = 0.0;
        Out.Roll  = 0.0;
        Out.Yaw   = round(R.Yaw / 90.0) * 90.0;
        return Out;
    }

    static UClass* ResolveBuildClass(const wchar_t* Path, const char* ShortName)
    {
        UClass* Cls = const_cast<UClass*>(FindObject<UClass>(Path));
        if (!Cls)
            Cls = const_cast<UClass*>(FindClass(ShortName));
        return Cls;
    }

    static ABuildingSMActor* SpawnBuildPiece(UClass* Class, const FVector& Loc, const FRotator& Rot,
                                             AFortPlayerControllerAthena* Controller, AFortPlayerStateAthena* PS)
    {
        if (!Class || !Controller)
            return nullptr;

        FRotator GridRot = SnapBuildRotation(Rot);
        FVector Snapped = SnapBuildLocation(Loc, GridRot.Yaw);

        ABuildingSMActor* Building = UWorld::SpawnActorUnfinished<ABuildingSMActor>(Class, Snapped, GridRot, Controller);
        if (!Building)
            return nullptr;

        Building->InitializeKismetSpawnedBuildingActor(Building, Controller, true, nullptr, false);
        UWorld::FinishSpawnActor(Building, Snapped, GridRot);

        Building->CurrentBuildingLevel = 0;
        Building->OnRep_CurrentBuildingLevel();
        Building->SetMirrored(false);
        Building->bPlayerPlaced = true;

        if (PS && PS->HasTeamIndex())
            Building->Team = PS->TeamIndex;
        if (Building->HasTeamIndex())
            Building->TeamIndex = Building->Team;

        Building->ForceNetUpdate();
        return Building;
    }

    static void TryBotReactiveBuild(AFortGameStateAthena* GameState)
    {
        if (!GameState || !GameState->HasPlayerArray())
            return;

        const int BuildAfterTicks = 0;

        static UClass* WallWood = nullptr;
        static UClass* WallBrick = nullptr;
        static UClass* WallMetal = nullptr;
        static bool bResolved = false;

        if (!bResolved)
        {
            bResolved = true;
            WallWood  = ResolveBuildClass(L"/Game/Building/ActorBlueprints/Player/Wood/L1/PBWA_W1_Solid.PBWA_W1_Solid_C", "PBWA_W1_Solid_C");
            WallBrick = ResolveBuildClass(L"/Game/Building/ActorBlueprints/Player/Stone/L1/PBWA_S1_Solid.PBWA_S1_Solid_C", "PBWA_S1_Solid_C");
            WallMetal = ResolveBuildClass(L"/Game/Building/ActorBlueprints/Player/Metal/L1/PBWA_M1_Solid.PBWA_M1_Solid_C", "PBWA_M1_Solid_C");

            if (!WallWood)
                WallWood = ResolveBuildClass(L"/Game/Building/ActorBlueprints/Player/Wood/L1/PBWA_W1_Brace.PBWA_W1_Brace_C", "PBWA_W1_Brace_C");

            if (!WallWood && !WallBrick && !WallMetal)
            {
                LogLine("[BUILD] Could not resolve any wall class -- reactive building disabled.");
                return;
            }
            LogLine("[BUILD] Tile=512 (5m) Floor=384 | classes ready.");
        }

        if (!WallWood && !WallBrick && !WallMetal)
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                continue;

            auto Controller = (AFortPlayerControllerAthena*)PS->Owner;
            if (!Controller)
                continue;

            if (BotAlreadyBuiltWall.find((void*)Controller) != BotAlreadyBuiltWall.end())
                continue;

            auto Since = BotUnderFireSince.find((void*)Controller);
            if (Since == BotUnderFireSince.end())
                continue;
            if ((GStormTick - Since->second) > 60)
                continue;
            if ((GStormTick - Since->second) < BuildAfterTicks)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)Controller->Pawn;
            if (!Pawn || Pawn->GetHealth() <= 0.f)
                continue;

            if (!BotHasLanded((void*)Pawn))
                continue;
            if (GlidingBots.find((void*)Pawn) != GlidingBots.end())
                continue;
            if (Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving)
                continue;
            if (Pawn->HasbIsSkydivingFromBus() && Pawn->bIsSkydivingFromBus)
                continue;
            if (Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen)
                continue;

            FVector Loc = Pawn->K2_GetActorLocation();
            if (Loc.Z > 8000.0)
                continue;

            AFortPlayerPawnAthena* Threat = nullptr;
            const char* Toward = "the way it was facing";

            {
                auto Locked = BotCombatTarget.find((void*)Pawn);

                if (Locked != BotCombatTarget.end() && Locked->second && Locked->second->GetHealth() > 0.f)
                {
                    Threat = Locked->second;
                    Toward = "the one it is fighting";
                }
                else
                {
                    auto Shooter = BotLastDamager.find((void*)Controller);

                    if (Shooter != BotLastDamager.end() && Shooter->second.first)
                    {
                        auto ShooterState = (AFortPlayerStateAthena*)Shooter->second.first;

                        if (ShooterState->HasOwner() && ShooterState->Owner)
                        {
                            auto ShooterPawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)ShooterState->Owner)->Pawn;

                            if (ShooterPawn && ShooterPawn != Pawn && ShooterPawn->GetHealth() > 0.f)
                            {
                                Threat = ShooterPawn;
                                Toward = "whoever just shot it";
                            }
                        }
                    }
                }
            }

            FRotator Facing = Pawn->K2_GetActorRotation();

            if (Threat)
            {
                const FVector ThreatLoc = Threat->K2_GetActorLocation();
                const double ToX = ThreatLoc.X - Loc.X;
                const double ToY = ThreatLoc.Y - Loc.Y;

                if ((ToX * ToX + ToY * ToY) > 1.0)
                {
                    double ThreatYaw = atan2(ToY, ToX) * (180.0 / 3.14159265358979323846);
                    Facing.Yaw = ThreatYaw;
                }
            }

            FRotator GridFacing = SnapBuildRotation(Facing);

            const double YawRad = GridFacing.Yaw * (3.14159265358979323846 / 180.0);
            const double Fx = cos(YawRad);
            const double Fy = sin(YawRad);
            const bool bEastWest = BuildFacesEastWest(GridFacing.Yaw);

            double Ahead = (double)FConfiguration::BotWallDistance;
            if (!(Ahead > 0.0))
                Ahead = kTile + kTile;

            FVector Wall1{};

            if (!bEastWest)
            {
                Wall1.X = SnapTile(Loc.X + (Fx > 0.0 ? Ahead : -Ahead));
                Wall1.Y = SnapTile(Loc.Y - 256.0) + 256.0;
            }
            else
            {
                Wall1.X = SnapTile(Loc.X - 256.0) + 256.0;
                Wall1.Y = SnapTile(Loc.Y + (Fy > 0.0 ? Ahead : -Ahead));
            }

            const double FloorZ = floor(Loc.Z / kFloor) * kFloor;
            Wall1.Z = FloorZ;

            UClass* WallCls = WallWood;
            int MatRoll = rand() % 100;
            if (MatRoll >= 70 && WallBrick) WallCls = WallBrick;
            else if (MatRoll >= 90 && WallMetal) WallCls = WallMetal;
            if (!WallCls) WallCls = WallWood ? WallWood : (WallBrick ? WallBrick : WallMetal);

            const bool bPlaced = SpawnBuildPiece(WallCls, Wall1, GridFacing, Controller, PS) != nullptr;

            BotAlreadyBuiltWall.insert((void*)Controller);

            if (bPlaced)
            {
                static int WallReports = 0;

                const double Away = bEastWest ? fabs(Wall1.Y - Loc.Y) : fabs(Wall1.X - Loc.X);
                const char* Direction = !bEastWest ? (Fx > 0.0 ? "north" : "south") : (Fy > 0.0 ? "east" : "west");

                const int ModX = ((int)llround(Wall1.X) % 512 + 512) % 512;
                const int ModY = ((int)llround(Wall1.Y) % 512 + 512) % 512;

                if (++WallReports <= 25)
                    LogLine("[BUILD] '%s' put up ONE wall %.1f m to its %s, towards %s | X=%.0f Y=%.0f Z=%.0f "
                            "(X%%512=%d Y%%512=%d -- where your own %s walls snap).",
                            SafeNameOf(PS).c_str(), (float)(Away / 100.0), Direction, Toward,
                            (float)Wall1.X, (float)Wall1.Y, (float)Wall1.Z, ModX, ModY,
                            bEastWest ? "east/west-facing" : "north/south-facing");
            }
        }
    }

    static AFortPlayerStateAthena* WhoJustHurt(void* Controller, AFortPlayerStateAthena* Self, AFortPlayerPawnAthena* Pawn, int& OutTotal)
    {
        OutTotal = 0;
        if (!Pawn || !Pawn->HasDamagers())
            return nullptr;
        auto& Damagers = Pawn->Damagers;
        if (Damagers.Num() <= 0 || !Damagers.GetData())
            return nullptr;

        std::map<void*, int> Sums;
        for (int d = 0; d < Damagers.Num(); d++)
        {
            auto& Entry = Damagers.Get(d, DamagerInfoSize());
            auto State = ResolveDamagerState(Entry.DamageCauser);
            if (State && State != Self)
                Sums[(void*)State] += Entry.DamageAmount;
        }

        auto& Known = DamageBy[Controller];
        void* Who = nullptr;
        int Most = 0;
        for (auto& S : Sums)
        {
            const auto Before = Known.find(S.first);
            const int More = S.second - (Before == Known.end() ? 0 : Before->second);
            if (More > Most)
            {
                Most = More;
                Who = S.first;
                OutTotal = S.second;
            }
        }
        Known = Sums;
        return (AFortPlayerStateAthena*)Who;
    }

    void TrackBotDamage()
    {
        ListenForDeaths();

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                continue;

            auto Controller = (AActor*)PS->Owner;
            if (!Controller)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Controller)->Pawn;
            if (!Pawn || !Pawn->HasDamagers())
                continue;

            int CauserDamage = 0;
            void* Causer = (void*)WhoJustHurt((void*)Controller, PS, Pawn, CauserDamage);
            if (!Causer)
                continue;

            {
                auto Previous = BotTopDamager.find((void*)Controller);
                const bool bChanged = (Previous == BotTopDamager.end()) ||
                                      (Previous->second.first != Causer) ||
                                      (Previous->second.second != CauserDamage);

                if (bChanged && Causer)
                {
                    auto CauserState = (AFortPlayerStateAthena*)Causer;
                    if (CauserState->HasbIsABot() && CauserState->bIsABot)
                    {
                        GCombatBotOnBotHits++;

                        if (CauserState->HasOwner() && CauserState->Owner)
                        {
                            auto ShooterPawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)CauserState->Owner)->Pawn;
                            auto ShooterLock = BotCombatTarget.find((void*)ShooterPawn);

                            if (ShooterLock != BotCombatTarget.end() && ShooterLock->second == Pawn)
                            {
                                GHitsOnLockedTarget++;
                            }
                            else
                            {
                                GHitsOnSomebodyElse++;

                                if (GHitsOnSomebodyElse <= 10)
                                {
                                    auto LockName = BotLockedOnName.find((void*)ShooterPawn);

                                    LogLine("[HITS] '%s' hit '%s', but the one it is locked onto is '%s'.",
                                            SafeNameOf(CauserState).c_str(), SafeNameOf(PS).c_str(),
                                            LockName != BotLockedOnName.end() ? LockName->second.c_str() : "nobody");
                                }
                            }
                        }
                    }
                    else
                    {
                        AggroedByHuman[(void*)Controller] = { Causer, GStormTick };
                    }
                }
            }

            BotTopDamager[(void*)Controller] = { Causer, CauserDamage };

            if (Causer)
            {
                auto PrevLast = BotLastDamager.find((void*)Controller);
                const bool bNewDamager = (PrevLast == BotLastDamager.end()) || (PrevLast->second.first != Causer);

                BotLastDamager[(void*)Controller] = { Causer, GStormTick };

                BotTopDamager[(void*)Controller] = { Causer, CauserDamage };

                BotUnderFireSince[(void*)Controller] = GStormTick;

                if (bNewDamager)
                    BotAlreadyBuiltWall.erase((void*)Controller);
            }
        }
    }

    static void TrackEveryBotAlive(AFortGameStateAthena* GameState, int TickNow)
    {
        if (!GameState || !GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                continue;

            auto Controller = (AActor*)PS->Owner;
            if (!Controller)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Controller)->Pawn;
            if (!Pawn || Pawn->GetHealth() <= 0.f)
                continue;

            if (BotTopDamager.find((void*)Controller) == BotTopDamager.end())
                BotTopDamager[(void*)Controller] = { nullptr, 0 };

            auto Tracked = BotTopDamager.find((void*)Controller);
            if (Tracked != BotTopDamager.end() && Tracked->second.first)
            {
                static std::map<void*, std::pair<void*, int>> LastSeenLedger;

                auto Seen = LastSeenLedger.find((void*)Controller);
                if (Seen == LastSeenLedger.end() || Seen->second != Tracked->second)
                {
                    LastSeenLedger[(void*)Controller] = Tracked->second;
                    LastPlayerDamageTick[(void*)Controller] = TickNow;
                }
            }
        }
    }

    static FGameplayTagContainer* ResolveDamageTags(AFortPlayerPawnAthena* Pawn, FGameplayTagContainer& Fallback)
    {
        if (!Pawn)
            return &Fallback;

        const int32 Anchor = Pawn->GetOffset("MoveSoundStimulusBroadcastInterval");
        if (Anchor == -1)
            return &Fallback;

        const int32 Delta = (VersionInfo.FortniteVersion >= 11 && VersionInfo.FortniteVersion < 18) ? 0x18 : 0x10;
        auto Candidate = (FGameplayTagContainer*)(__int64(Pawn) + Anchor + Delta);

        if (IsBadReadPtr((void*)Candidate))
            return &Fallback;

        return Candidate;
    }

    static bool GameSaysSomebodyKilledIt(void* Controller);
    static bool DiedToTheStorm(void* Controller, int TickNow)
    {
        if (!Controller || GameSaysSomebodyKilledIt(Controller))
            return false;

        auto Outside = LastOutsideZoneTick.find(Controller);
        if (Outside == LastOutsideZoneTick.end() || (TickNow - Outside->second) > 90)
            return false;

        auto Hit = LastPlayerDamageTick.find(Controller);
        if (Hit != LastPlayerDamageTick.end() && (TickNow - Hit->second) < 150)
            return false;

        return true;
    }

    static AFortPlayerStateAthena* WhoShotTowards(const FVector& At);
    static int AmmoOf(const UFortItemDefinition* Gun, const wchar_t** OutAmmo);
    static bool BotLeaps(void* Controller);
    static bool OnABouncer(void* Pawn);
    static bool BotUsesItsPower(void* Controller);
    static float MatsOf(void* Controller, int Material);

    static bool GameSaysSomebodyKilledIt(void* Controller)
    {
        auto Fatal = FatalBlows.find(Controller);
        return Fatal != FatalBlows.end() && Fatal->second.Killer;
    }

    static AFortPlayerStateAthena* FindBotKiller(AActor* BotController, AFortPlayerStateAthena* VictimState,
                                                 AFortGameStateAthena* GameState, const char** OutHow)
    {
        const char* How = "nobody";
        AFortPlayerStateAthena* Killer = nullptr;

        if (PlayersAreProtected(GameState))
        {
            if (OutHow)
                *OutHow = "the match had not started";
            return nullptr;
        }

        auto Fatal = FatalBlows.find((void*)BotController);
        if (Fatal != FatalBlows.end() && Fatal->second.Killer)
        {
            Killer = Fatal->second.Killer;
            How = "the killing blow";
            GElimsFromLedger++;
        }

        if (!Killer)
        {
            auto Body = LastPawnOf.find((void*)BotController);
            auto Pawn = Body != LastPawnOf.end() ? Body->second.Get() : nullptr;
            int Total = 0;
            if (Pawn && (Killer = WhoJustHurt((void*)BotController, VictimState, Pawn, Total)))
            {
                How = "damage found on the body";
                GElimsFromLedger++;
            }
        }

        auto Last = BotLastDamager.find((void*)BotController);
        if (!Killer && Last != BotLastDamager.end() && Last->second.first && GStormTick - Last->second.second <= LastDamagerValidTicks)
        {
            Killer = (AFortPlayerStateAthena*)Last->second.first;
            How = "last damager";
            GElimsFromLedger++;
        }

        if (!Killer)
        {
            auto Where = LastKnownLocation.find((void*)BotController);
            if (Where != LastKnownLocation.end() && (Killer = WhoShotTowards(Where->second)))
            {
                How = "shot straight at it";
                GElimsFromShotAt++;
            }
        }

        if (!Killer)
        {
            auto Shooter = ShotAtBy.find((void*)BotController);

            if (Shooter != ShotAtBy.end() && Shooter->second.first &&
                (GStormTick - Shooter->second.second) <= ShotAtByValidTicks)
            {
                Killer = (AFortPlayerStateAthena*)Shooter->second.first;
                How = "was being shot at by them";
                GElimsFromShotAt++;
            }
        }

        if (Killer == VictimState)
        {
            Killer = nullptr;
            How = "nobody (self)";
        }

        if (Killer)
        {
            bool bStillHere = false;
            for (int i = 0; i < GameState->PlayerArray.Num() && !bStillHere; i++)
                bStillHere = (void*)GameState->PlayerArray[i] == (void*)Killer;
            if (!bStillHere)
            {
                Killer = nullptr;
                How = "somebody who is gone";
            }
        }

        if (OutHow)
            *OutHow = How;

        return Killer;
    }

    static std::set<void*> LootAlreadyDropped;

    static void DropBotLoot(AFortPlayerControllerAthena* Controller, AFortPlayerPawnAthena* Pawn)
    {
        if (!Controller)
            return;

        if (LootAlreadyDropped.find((void*)Controller) != LootAlreadyDropped.end())
            return;

        LootAlreadyDropped.insert((void*)Controller);

        auto VictimPS = (AFortPlayerStateAthena*)Controller->PlayerState;

        FVector dropLoc{};
        bool bHaveDropSpot = false;

        if (Pawn)
        {
            dropLoc = Pawn->K2_GetActorLocation();
            bHaveDropSpot = true;
        }
        else
        {
            auto Seen = LastKnownLocation.find((void*)Controller);

            if (Seen != LastKnownLocation.end())
            {
                dropLoc = Seen->second;
                bHaveDropSpot = true;
            }
        }

        if (!bHaveDropSpot)
        {
            if (VictimPS)
                BotInventories.erase((void*)VictimPS);

            static int noSpotReported = 0;
            if (++noSpotReported <= 3)
                LogLine("[DROP] A bot died with no pawn and no last known position -- nothing to drop onto.");

            return;
        }

        dropLoc.Z += 100.0;

        int droppedCount = 0;
        int fromInventory = 0;
        bool bDroppedMaterials = false;

        std::map<std::wstring, int> Ammo;

        auto DropOne = [&](const UFortItemDefinition* Definition, int Count, int LoadedAmmo)
        {
            if (!Definition || Count <= 0)
                return;

            FVector spot = dropLoc;
            float ang = (float)(rand() % 360) * (3.14159265f / 180.f);
            spot.X += cosf(ang) * (float)(40 + (rand() % 90));
            spot.Y += sinf(ang) * (float)(40 + (rand() % 90));

            AFortInventory::SpawnPickup(spot, Definition, Count, LoadedAmmo,
                                        EFortPickupSourceTypeFlag::GetPlayer(),
                                        EFortPickupSpawnSource::GetPlayerElimination());
            droppedCount++;
        };

        if (VictimPS)
        {
            auto invIt = BotInventories.find((void*)VictimPS);

            if (invIt != BotInventories.end() && invIt->second)
            {
                auto Inv = invIt->second;
                auto& Entries = Inv->Inventory.ReplicatedEntries;

                for (int e = 0; e < Entries.Num(); e++)
                {
                    auto& Entry = Entries.Get(e, FFortItemEntry::Size());
                    if (!Entry.HasItemDefinition() || !Entry.ItemDefinition)
                        continue;

                    if (Entry.ItemDefinition->Cast<UFortWeaponMeleeItemDefinition>())
                        continue;
                    if ((FConfiguration::Arsenal() && LateGame::KindOf(Entry.ItemDefinition) != EArm::None) || (FConfiguration::OneShot() && Entry.ItemDefinition == LateGame::GrapplerGun()))
                        continue;

                    int cnt  = Entry.HasCount() ? Entry.Count : 1;
                    int ammo = Entry.HasLoadedAmmo() ? Entry.LoadedAmmo : 0;
                    if (cnt <= 0)
                        cnt = 1;

                    DropOne(Entry.ItemDefinition, cnt, ammo);
                    const wchar_t* AmmoName = nullptr;
                    if (const int Rounds = AmmoOf(Entry.ItemDefinition, &AmmoName))
                        Ammo[AmmoName] += Rounds;
                    fromInventory++;
                }

                BotInventories.erase(invIt);
            }
        }

        if (droppedCount == 0 && !FConfiguration::Arsenal() && Pawn && Pawn->HasCurrentWeapon() && Pawn->CurrentWeapon)
        {
            auto Held = (AFortWeapon*)Pawn->CurrentWeapon;

            if (Held->HasWeaponData() && Held->WeaponData)
                DropOne((const UFortItemDefinition*)Held->WeaponData, 1, 30);
        }

        if (droppedCount == 0 && !FConfiguration::Arsenal() && VictimPS)
        {
            auto wep = BotWeapons.find((void*)VictimPS);

            if (wep != BotWeapons.end() && wep->second)
            {
                int Clip = 30;
                auto ClipIt = BotWeaponClipSize.find((void*)VictimPS);

                if (ClipIt != BotWeaponClipSize.end() && ClipIt->second > 0)
                    Clip = ClipIt->second;

                DropOne(wep->second, 1, Clip);

                const wchar_t* AmmoName = nullptr;
                if (const int Rounds = AmmoOf(wep->second, &AmmoName))
                    Ammo[AmmoName] += Rounds;

                if (!FConfiguration::OneShot())
                    DropOne(FindItemDefByName(L"Athena_Bandage"), 3, 0);
            }
        }

        if (Ammo.empty())
            Ammo[rand() % 2 ? L"AthenaAmmoDataBulletsMedium" : L"AthenaAmmoDataBulletsLight"] = 30;
        for (auto& A : Ammo)
            DropOne(FindItemDefByName(A.first.c_str()), A.second, 0);

        static const wchar_t* Materials[3] = { L"WoodItemData", L"StoneItemData", L"MetalItemData" };
        for (int m = 0; m < 3 && !FConfiguration::NoBuild(); m++)
        {
            auto MatDef = FindItemDefByName(Materials[m]);
            if (!MatDef)
                continue;
            DropOne(MatDef, (std::max)(FConfiguration::OneShot() ? (m == 0 ? 30 : m == 1 ? 15 : 10) : (int)FConfiguration::BotMaterialsDropped, (int)MatsOf((void*)Controller, m)), 0);
            bDroppedMaterials = true;
        }

        if (VictimPS)
        {
            BotWeapons.erase((void*)VictimPS);
            BotWeaponClipSize.erase((void*)VictimPS);
        }

        static int dropsReported = 0;
        if (++dropsReported <= 15)
            LogLine("[DROP] Bot died -- spawned %d pickup(s) at the death location (%d from its inventory, %d kind(s) of ammo; materials %s).",
                    droppedCount, fromInventory, (int)Ammo.size(), bDroppedMaterials ? "yes" : "NO");
    }

    static std::string BotObjectName(const UObject* Object);

    void ReloadOnKill(AFortPlayerStateAthena* PS)
    {
        if (!FConfiguration::bReloadOnKill || !PS || !PS->HasOwner() || !PS->Owner || (PS->HasbIsABot() && PS->bIsABot) || !((AActor*)PS->Owner)->IsA<AFortPlayerControllerAthena>())
            return;
        auto Player = (AFortPlayerControllerAthena*)PS->Owner;
        auto Pawn = (AFortPlayerPawnAthena*)Player->Pawn;
        auto Bag = Player->WorldInventory;
        if (!Pawn || Pawn->GetHealth() <= 0.f || !Bag || !Bag->HasInventory())
            return;
        auto FullOf = [](const UFortItemDefinition* Def) -> int
        {
            auto Gun = Def ? Def->Cast<UFortWeaponItemDefinition>() : nullptr;
            if (!Gun)
                return 0;
            if (GrapplerDefinitions.count(Def))
                return (int)FConfiguration::GrapplerClipSize;
            auto Stats = LateGame::AmmoOf(Def) ? AFortInventory::GetStats(Gun) : nullptr;
            return Stats ? (int)Stats->ClipSize : 0;
        };
        int Loaded = 0;
        for (int i = 0; i < Bag->Inventory.ItemInstances.Num(); i++)
        {
            auto Item = Bag->Inventory.ItemInstances[i];
            if (!Item || !Item->HasItemEntry())
                continue;
            const int Full = FullOf(Item->ItemEntry.ItemDefinition);
            if (Full <= 0)
                continue;
            auto LoadGun = [&](AActor* Actor)
            {
                auto Gun = (AFortWeapon*)Actor;
                if (!Gun || !(Gun->ItemEntryGuid == Item->ItemEntry.ItemGuid))
                    return;
                auto Ammo = WeaponAmmoCount(Actor);
                if (Ammo && *Ammo < Full)
                    *Ammo = Full;
            };
            if (Pawn->HasCurrentWeaponList())
                for (int w = 0; w < Pawn->CurrentWeaponList.Num(); w++)
                    LoadGun(Pawn->CurrentWeaponList[w]);
            if (Pawn->HasCurrentWeapon())
                LoadGun((AActor*)Pawn->CurrentWeapon);
            if (Item->ItemEntry.LoadedAmmo < Full)
                ::SetLoadedAmmo(Item, Full);
            Loaded++;
        }
        static int Said = 0;
        if (++Said <= 20)
            LogLine("[Reload] '%s' has an elimination: %d gun(s) loaded again.", SafeNameOf(PS).c_str(), Loaded);
    }

    static void GiveSiphon(AFortPlayerStateAthena* KillerState)
    {
        ReloadOnKill(KillerState);
        if (FConfiguration::SiphonAmount > 0 && KillerState->HasOwner() && KillerState->Owner)
        {
            auto KillerCtrl = (AFortPlayerControllerAthena*)KillerState->Owner;
            auto KillerPawn = KillerCtrl ? (AFortPlayerPawnAthena*)KillerCtrl->Pawn : nullptr;
            if (KillerPawn && KillerPawn->GetHealth() > 0.f)
            {
                float Health = KillerPawn->GetHealth();
                float Shield = KillerPawn->GetShield();
                float Remaining = (float)FConfiguration::SiphonAmount;
                const float FullHealth = FConfiguration::FullHealth(), FullShield = FConfiguration::FullShield();
                if (Health < FullHealth)
                {
                    float Need = FullHealth - Health;
                    float Give = Remaining < Need ? Remaining : Need;
                    Health += Give;
                    Remaining -= Give;
                }
                if (Remaining > 0.f && Shield < FullShield)
                {
                    float Need = FullShield - Shield;
                    float Give = Remaining < Need ? Remaining : Need;
                    Shield += Give;
                }
                KillerPawn->SetHealth(Health);
                KillerPawn->SetShield(Shield);
            }
        }
    }

    static void HandleBotDeathRaw(AFortPlayerControllerAthena* DeadBotController)
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !DeadBotController)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        auto VictimState = (AFortPlayerStateAthena*)DeadBotController->PlayerState;

        const char* How = "nobody";
        AFortPlayerStateAthena* KillerState = FindBotKiller((AActor*)DeadBotController, VictimState, GameState, &How);

        const bool bStormDeath = DiedToTheStorm((void*)DeadBotController, GStormTick);

        if (bStormDeath && KillerState)
        {
            LogLine("[ELIM] Bot died in the storm -- not credited to '%s'.", How);
            KillerState = nullptr;
            How = "the storm";
        }

        auto DeadPawn = (AFortPlayerPawnAthena*)DeadBotController->Pawn;

        DropBotLoot(DeadBotController, DeadPawn);

        BotTopDamager.erase((void*)DeadBotController);
        BotLastDamager.erase((void*)DeadBotController);
        BotUnderFireSince.erase((void*)DeadBotController);
        FatalBlows.erase((void*)DeadBotController);
        LastPawnOf.erase((void*)DeadBotController);
        DamageBy.erase((void*)DeadBotController);
        BotAlreadyBuiltWall.erase((void*)DeadBotController);
        LastPlayerDamageTick.erase((void*)DeadBotController);
        LastKnownHealth.erase((void*)DeadBotController);
        LastOutsideZoneTick.erase((void*)DeadBotController);

        ShotAtBy.erase((void*)DeadBotController);
        AggroedByHuman.erase((void*)DeadBotController);

        LandedBots.erase((void*)DeadBotController);
        LastKnownLocation.erase((void*)DeadBotController);

        if (VictimState && VictimState->HasDeathInfo())
        {
            FGameplayTagContainer EmptyTags{};
            FGameplayTagContainer* SourceTags = ResolveDamageTags(DeadPawn, EmptyTags);

            uint8 Cause =  0;

            if (!bStormDeath)
            {
                Cause = ToDeathCause(DeadPawn, *SourceTags, false);
                if (Cause == 0 && KillerState)
                    Cause = 5;
            }

            if (FDeathInfo::HasKiller())
                VictimState->DeathInfo.Killer = KillerState;
            if (FDeathInfo::HasFinisherOrDowner())
                VictimState->DeathInfo.FinisherOrDowner = KillerState ? (AActor*)KillerState : (AActor*)VictimState;
            if (FDeathInfo::HasbDBNO())
                VictimState->DeathInfo.bDBNO = false;
            if (FDeathInfo::HasDeathTags())
                VictimState->DeathInfo.DeathTags = SourceTags->Copy();
            if (FDeathInfo::HasVictimTags() && DeadPawn)
                VictimState->DeathInfo.VictimTags = DeadPawn->GameplayTags.Copy();
            if (FDeathInfo::HasDeathClassSlot())
                VictimState->DeathInfo.DeathClassSlot = -1;
            if (FDeathInfo::HasDeathCause())
                VictimState->DeathInfo.DeathCause = Cause;
            if (FDeathInfo::HasbInitialized())
                VictimState->DeathInfo.bInitialized = true;

            VictimState->OnRep_DeathInfo();

            LogLine("[ELIM] Killfeed cause = %d (%s).", (int)Cause, bStormDeath ? "the storm" : How);
        }

        if (!KillerState || KillerState == VictimState)
        {
            LogLine("[ELIM] Bot died with no identifiable killer (%s) -- no credit given.", How);
            return;
        }

        LogLine("[ELIM] Killer resolved via %s.", How);

        if (KillerState->HasKillScore())
        {
            int before = (int)KillerState->KillScore;
            KillerState->KillScore++;
            KillerState->OnRep_Kills();

            if (KillerState->HasTeamKillScore())
            {
                KillerState->TeamKillScore++;
                KillerState->OnRep_TeamKillScore();
            }

            struct FReportKillParams
            {
                AFortPlayerStateAthena* Victim;
                uint8_t Padding[0x8];
            };

            FReportKillParams ReportParams{ VictimState };
            KillerState->ClientReportKill(ReportParams);

            std::string vn, kn;
            if (VictimState && VictimState->HasPlayerNamePrivate())
            {
                auto w = VictimState->PlayerNamePrivate.ToString();
                vn.assign(w.begin(), w.end());
            }
            if (KillerState->HasPlayerNamePrivate())
            {
                auto w = KillerState->PlayerNamePrivate.ToString();
                kn.assign(w.begin(), w.end());
            }

            LogLine("[ELIM] '%s' killed '%s' -- KillScore %d -> %d.",
                    kn.c_str(), vn.c_str(), before, (int)KillerState->KillScore);

            GiveSiphon(KillerState);
        }
        else
        {
            LogLine("[ELIM] Real player found but KillScore property did not resolve.");
        }
    }

    static void HandleBotDeath(AFortPlayerControllerAthena* DeadBotController)
    {
        static int Faults = 0;
        __try
        {
            HandleBotDeathRaw(DeadBotController);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            if (++Faults <= 10)
                LogLine("[ELIM] Fault %d while handling a bot's death -- the rest of it was skipped.", Faults);
        }
    }

    static std::string BotObjectName(const UObject* Object);
    static bool HoldsFlyingGauntlets(AFortPlayerPawnAthena* Pawn)
    {
        auto Held = Pawn->HasCurrentWeapon() ? (AFortWeapon*)Pawn->CurrentWeapon : nullptr;
        if (!Held || !Held->HasWeaponData() || !Held->WeaponData)
            return false;
        static std::map<const void*, bool> Known;
        auto It = Known.find((const void*)Held->WeaponData);
        if (It == Known.end())
        {
            const std::string N = BotObjectName((const UObject*)Held->WeaponData);
            It = Known.emplace((const void*)Held->WeaponData, N.find("HighTower_") != std::string::npos ||
                                                                        N.find("Hook_Gun") != std::string::npos ||
                                                                        N.find("Adventure_GH") != std::string::npos).first;
        }
        return It->second;
    }

    void ApplyDamageProtection()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS)
                continue;

            auto Owner = (AActor*)PS->Owner;
            if (!Owner)
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Owner)->Pawn;
            if (!Pawn)
                continue;

            HasLanded((void*)Owner, Pawn);

            const bool bKnownBot = PS->HasbIsABot() && PS->bIsABot;
            const bool bKnownHuman = PS->HasbIsABot() && !PS->bIsABot && !NPCs::IsNPC(PS);

            static std::map<void*, int> NoFallDamageUntil;
            static std::set<void*> FreeFalls;
            const bool bFlying = (Pawn->HasbIsSkydiving() && Pawn->bIsSkydiving) || (Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen);
            const bool bBotInFlight = PS->HasbIsABot() && PS->bIsABot && !NPCs::IsNPC(PS) && !BotHasLanded((void*)Pawn);
            if (bKnownBot && (BotUsesItsPower((void*)Owner) || BotLeaps((void*)Owner)))
                NoFallDamageUntil[(void*)Pawn] = GStormTick + 2;
            else if (bFlying || bBotInFlight)
                NoFallDamageUntil[(void*)Pawn] = GStormTick + (bBotInFlight ? 60 : 1);
            else if (bKnownHuman && (HoldsFlyingGauntlets(Pawn) || OnABouncer((void*)Pawn)))
            {
                NoFallDamageUntil[(void*)Pawn] = GStormTick + 45;
                FreeFalls.insert((void*)Pawn);
            }
            else if (FreeFalls.count((void*)Pawn))
            {
                const bool bInAir = Pawn->HasCharacterMovement() && Pawn->CharacterMovement && Pawn->CharacterMovement->HasMovementMode() &&
                                    (Pawn->CharacterMovement->MovementMode == 3 || Pawn->CharacterMovement->MovementMode == 5 || Pawn->CharacterMovement->MovementMode == 6);
                if (bInAir)
                    NoFallDamageUntil[(void*)Pawn] = GStormTick + 45;
                else if (GStormTick > NoFallDamageUntil[(void*)Pawn])
                    FreeFalls.erase((void*)Pawn);
            }
            auto Grace = NoFallDamageUntil.find((void*)Pawn);
            const bool bNoFall = !FConfiguration::bFallDamage || FConfiguration::OneShot() || !AircraftPhaseReached() || NPCs::IsNPC(PS) ||
                                 (Grace != NoFallDamageUntil.end() && GStormTick <= Grace->second);
            static std::set<void*> SetHere;
            if (Pawn->HasbIgnoreNextFallingDamage())
            {
                if (bNoFall)
                {
                    if (!Pawn->bIgnoreNextFallingDamage)
                    {
                        Pawn->bIgnoreNextFallingDamage = true;
                        SetHere.insert((void*)Pawn);
                    }
                }
                else if (SetHere.erase((void*)Pawn))
                    Pawn->bIgnoreNextFallingDamage = false;
            }
            if (bNoFall)
            {
                Pawn->ResetFallingHeight();
                if (Pawn->HasLastFallDistance())
                    Pawn->LastFallDistance = 0.f;
            }

            bool bProtected = !AircraftPhaseReached();
            if (!bProtected && InfiniteOn() && !NPCs::IsNPC(PS))
            {
                ShieldNewPawn((void*)Pawn);
                bProtected = InfiniteShields((void*)Pawn, bKnownHuman && bFlying);
            }

            if (bProtected)
            {
                if (Pawn->HasbCanBeDamaged())
                    Pawn->bCanBeDamaged = false;

                if (Pawn->HasbIsInvulnerable())
                    Pawn->bIsInvulnerable = true;

                const float Health = Pawn->GetHealth();

                if (Health > 0.f && Health < FConfiguration::FullHealth())
                {
                    float Full = FConfiguration::FullHealth();
                    Pawn->SetHealth(Full);
                }

                continue;
            }

            if (bKnownHuman)
            {
                auto Remembered = HumanPawnToppedUp.find((void*)Owner);
                const bool bFreshPawn = Remembered == HumanPawnToppedUp.end() || Remembered->second != (void*)Pawn;

                if (bFreshPawn)
                {
                    HumanPawnToppedUp[(void*)Owner] = (void*)Pawn;

                    HumanTopUpUntilTick[(void*)Owner] = GStormTick + 60;

                    LogLine("[PROTECT] Real player on a new pawn -- full health.");
                }

                auto Until = HumanTopUpUntilTick.find((void*)Owner);

                if (Until != HumanTopUpUntilTick.end() && GStormTick <= Until->second)
                {
                    float Full = FConfiguration::FullHealth();

                    if (Pawn->GetHealth() < Full)
                        Pawn->SetHealth(Full);

                    if (FConfiguration::bGiveStartingLoadout && Pawn->GetShield() <= 0.f)
                        Pawn->SetShield(Full);
                }
                else if (Until != HumanTopUpUntilTick.end())
                {
                    HumanTopUpUntilTick.erase(Until);
                }
            }

            if (Pawn->HasbCanBeDamaged() && !Pawn->bCanBeDamaged)
                Pawn->bCanBeDamaged = true;

            if (Pawn->HasbIsInvulnerable())
            {
                if (bKnownHuman && FConfiguration::bGodModeForRealPlayer)
                {
                    Pawn->bIsInvulnerable = true;
                }
                else if (Pawn->bIsInvulnerable)
                {
                    Pawn->bIsInvulnerable = false;

                    if (bKnownBot)
                        GBotsMadeKillableAgain++;
                }
            }
        }

        static bool bAnnounced = false;
        if (!bAnnounced)
        {
            bAnnounced = true;
            LogLine("[PROTECT] Nothing takes damage until the aircraft phase "
                    "starts. From that moment nobody is invulnerable and everyone can be shot out of the sky.");
        }

        static int LastReported = 0;
        if (GBotsMadeKillableAgain > LastReported)
        {
            LastReported = GBotsMadeKillableAgain;
            if (LastReported <= 10)
                LogLine("[PROTECT] Found a bot stuck on god mode and made it killable again (%d so far).", LastReported);
        }
    }

    void RemoveDeadBots()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !World->AuthorityGameMode)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
        if (!GameState->HasPlayerArray() || !GameMode->HasAlivePlayers())
            return;

        int removed = 0;
        float lowestHealthSeen = 100.0f;
        int botsChecked = 0;

        {
            std::set<void*> presentNow;
            for (int j = 0; j < GameMode->AlivePlayers.Num(); j++)
            {
                auto Ctrl = (AFortPlayerControllerAthena*)GameMode->AlivePlayers[j];
                if (!Ctrl || !Ctrl->PlayerState || !Ctrl->PlayerState->bIsABot || NPCs::IsNPC(Ctrl))
                    continue;

                auto P = (AFortPlayerPawnAthena*)Ctrl->Pawn;
                if (P)
                {
                    HasLanded((void*)Ctrl, P);
                    LastKnownLocation[(void*)Ctrl] = P->K2_GetActorLocation();
                    LastPawnOf[(void*)Ctrl] = TWeakObjectPtr<AFortPlayerPawnAthena>(P);
                }
                bool bAlive = (P != nullptr) && (P->GetHealth() > 0.f);

                if (bAlive)
                    presentNow.insert((void*)Ctrl);
            }

            if (!PlayersAreProtected(GameState))
            {
                for (auto prev : SeenAliveBots)
                {
                    if (presentNow.find(prev) != presentNow.end())
                        continue;
                    if (EliminatedBots.find(prev) != EliminatedBots.end())
                        continue;

                    if (LandedBots.find(prev) == LandedBots.end() && !GameSaysSomebodyKilledIt(prev))
                        continue;

                    EliminatedBots.insert(prev);
                    InfiniteBotDied(prev);
                    removed++;

                    HandleBotDeath((AFortPlayerControllerAthena*)prev);
                }
            }

            SeenAliveBots = presentNow;
        }

        for (int j = GameMode->AlivePlayers.Num() - 1; j >= 0; j--)
        {
            auto Controller = (AFortPlayerControllerAthena*)GameMode->AlivePlayers[j];
            if (!Controller || !Controller->PlayerState || !Controller->PlayerState->bIsABot || NPCs::IsNPC(Controller))
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)Controller->Pawn;
            if (Pawn)
            {
                HasLanded((void*)Controller, Pawn);
                botsChecked++;
                float health = Pawn->GetHealth();
                if (health < lowestHealthSeen)
                    lowestHealthSeen = health;
            }

            bool bDead = (!Pawn || Pawn->GetHealth() <= 0.0f) && !PlayersAreProtected(GameState) &&
                         (LandedBots.find((void*)Controller) != LandedBots.end() || GameSaysSomebodyKilledIt((void*)Controller));

            if (bDead && EliminatedBots.find((void*)Controller) == EliminatedBots.end())
            {
                EliminatedBots.insert((void*)Controller);
                InfiniteBotDied((void*)Controller);
                removed++;

                DropBotLoot(Controller, Pawn);

                auto VictimState = (AFortPlayerStateAthena*)Controller->PlayerState;

                AFortPlayerControllerAthena* KillerController = nullptr;
                AFortPlayerStateAthena* KillerState = nullptr;

                const char* How = "nobody";
                KillerState = FindBotKiller((AActor*)Controller, VictimState, GameState, &How);

                const bool bStormDeath = DiedToTheStorm((void*)Controller, GStormTick);

                if (bStormDeath && KillerState)
                {
                    LogLine("[ELIM] Bot died outside the circle with no recent damage -- the storm killed it, not '%s'. No credit given.",
                            How);
                    KillerState = nullptr;
                    How = "the storm";
                }

                BotTopDamager.erase((void*)Controller);
                BotLastDamager.erase((void*)Controller);
                FatalBlows.erase((void*)Controller);
                LastPawnOf.erase((void*)Controller);
                DamageBy.erase((void*)Controller);
                LastPlayerDamageTick.erase((void*)Controller);
                LastKnownHealth.erase((void*)Controller);
                LastOutsideZoneTick.erase((void*)Controller);
                ShotAtBy.erase((void*)Controller);
                LandedBots.erase((void*)Controller);

                if (Pawn)
                {
                    BotLastZoneDistance.erase((void*)Pawn);
                    BotZoneMoveTick.erase((void*)Pawn);
                    BotFire.erase((void*)Pawn);
                    BotFacingYaw.erase((void*)Pawn);
                }

                if (KillerState && KillerState->HasOwner())
                {
                    auto KillerOwner = (AActor*)KillerState->Owner;

                    if (KillerOwner && KillerOwner->IsA<AFortPlayerControllerAthena>())
                        KillerController = (AFortPlayerControllerAthena*)KillerOwner;
                }

                std::string victimName;
                if (VictimState && VictimState->HasPlayerNamePrivate())
                {
                    auto vw = VictimState->PlayerNamePrivate.ToString();
                    victimName.assign(vw.begin(), vw.end());
                }
                std::string killerName;
                if (KillerState && KillerState->HasPlayerNamePrivate())
                {
                    auto kw = KillerState->PlayerNamePrivate.ToString();
                    killerName.assign(kw.begin(), kw.end());
                }

                LogLine("[ELIM] '%s' killed '%s' (resolved via %s).",
                        KillerState ? killerName.c_str() : "(nobody)",
                        victimName.c_str(),
                        How);

                if (VictimState && VictimState->HasDeathInfo())
                {
                    FGameplayTagContainer EmptyTags{};
                    FGameplayTagContainer* SourceTags = ResolveDamageTags(Pawn, EmptyTags);

                    uint8 Cause =  0;

                    if (bStormDeath)
                    {
                        Cause = 0;
                    }
                    else
                    {
                        Cause = ToDeathCause(Pawn, *SourceTags, false);

                        if (Cause == 0 && KillerState)
                            Cause = 5;
                    }

                    if (FDeathInfo::HasKiller())
                        VictimState->DeathInfo.Killer = KillerState;
                    if (FDeathInfo::HasFinisherOrDowner())
                        VictimState->DeathInfo.FinisherOrDowner = KillerState ? (AActor*)KillerState : (AActor*)VictimState;
                    if (FDeathInfo::HasbDBNO())
                        VictimState->DeathInfo.bDBNO = false;
                    if (FDeathInfo::HasDeathLocation() && Pawn)
                        VictimState->DeathInfo.DeathLocation = Pawn->K2_GetActorLocation();
                    if (FDeathInfo::HasDeathTags())
                        VictimState->DeathInfo.DeathTags = SourceTags->Copy();
                    if (FDeathInfo::HasVictimTags() && Pawn)
                        VictimState->DeathInfo.VictimTags = Pawn->GameplayTags.Copy();
                    if (FDeathInfo::HasFinisherOrDownerTags())
                    {
                        if (KillerController && KillerController->Pawn)
                            VictimState->DeathInfo.FinisherOrDownerTags = ((AFortPlayerPawnAthena*)KillerController->Pawn)->GameplayTags.Copy();
                        else if (Pawn)
                            VictimState->DeathInfo.FinisherOrDownerTags = Pawn->GameplayTags.Copy();
                    }
                    if (FDeathInfo::HasDeathClassSlot())
                        VictimState->DeathInfo.DeathClassSlot = -1;
                    if (FDeathInfo::HasDeathCause())
                        VictimState->DeathInfo.DeathCause = Cause;
                    if (FDeathInfo::HasDistance() && Pawn && KillerController && KillerController->Pawn)
                    {
                        FVector a = Pawn->K2_GetActorLocation();
                        FVector b = KillerController->Pawn->K2_GetActorLocation();
                        double dx = a.X - b.X, dy = a.Y - b.Y, dz = a.Z - b.Z;
                        VictimState->DeathInfo.Distance = (float)sqrt(dx*dx + dy*dy + dz*dz);
                    }
                    if (FDeathInfo::HasbInitialized())
                        VictimState->DeathInfo.bInitialized = true;

                    VictimState->OnRep_DeathInfo();

                    LogLine("[ELIM] Killfeed cause = %d (%s).", (int)Cause,
                            bStormDeath ? "the storm" : (KillerState ? "read from the killing blow's tags" : "no killer"));
                }

                if (KillerState)
                {
                    if (KillerState->HasKillScore())
                    {
                        int before = (int)KillerState->KillScore;
                        KillerState->KillScore++;
                        KillerState->OnRep_Kills();

                        if (KillerState->HasTeamKillScore())
                        {
                            KillerState->TeamKillScore++;
                            KillerState->OnRep_TeamKillScore();
                        }

                        struct FReportKillParams
                        {
                            AFortPlayerStateAthena* Victim;
                            uint8_t Padding[0x8];
                        };

                        FReportKillParams ReportParams{ VictimState };
                        KillerState->ClientReportKill(ReportParams);

                        GiveSiphon(KillerState);

                        LogLine("[ELIM] CREDIT: KillScore %d -> %d, TeamKillScore=%d, ClientReportKill sent.",
                                before, (int)KillerState->KillScore,
                                KillerState->HasTeamKillScore() ? (int)KillerState->TeamKillScore : -1);
                    }
                    else
                    {
                        LogLine("[ELIM] Killer found but HasKillScore()==false -- property did not resolve.");
                    }
                }
                else
                {
                    LogLine("[ELIM] No killer identified for this death -- no credit awarded.");
                }

                LogLine("[BotAI] Bot eliminated (recorded, engine owns removal).\n");
            }
        }

        static int reportCounter = 0;
        if (((++reportCounter) % 300) == 0 && botsChecked > 0)
            LogLine("[BotAI] RemoveDeadBots: %d bot(s) checked, lowest health seen = %.1f, removed this pass = %d.\n",
                   botsChecked, lowestHealthSeen, removed);
    }

    void GiveBotPickaxes()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        static auto DefaultPickaxe = FindObject<UFortItemDefinition>(
            L"/Game/Athena/Items/Weapons/WID_Harvest_Pickaxe_Athena_C_T01.WID_Harvest_Pickaxe_Athena_C_T01");

        static bool bReported = false;
        if (!bReported)
        {
            bReported = true;
            LogLine("[BotAI] Default pickaxe asset: %s\n", DefaultPickaxe ? "found" : "NOT FOUND");
        }
        if (!DefaultPickaxe)
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PlayerState = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            auto OwnerActor = (AActor*)PlayerState->Owner;
            if (!OwnerActor)
                continue;

            if (PickaxeGiven.find((void*)OwnerActor) != PickaxeGiven.end())
                continue;

            AFortInventory* Inventory = nullptr;

            if (OwnerActor->IsA<AFortPlayerControllerAthena>())
            {
                Inventory = ((AFortPlayerControllerAthena*)OwnerActor)->WorldInventory;
            }
            else
            {
                Inventory = EnsureBotInventory(OwnerActor);
            }

            if (!Inventory)
            {
                static int noInvReported = 0;
                if (++noInvReported <= 3)
                    LogLine("[BotAI] Could not create an inventory for bot yet (no real player joined?).");
                continue;
            }

            PickaxeGiven.insert((void*)OwnerActor);
            Inventory->GiveItem(DefaultPickaxe);

            static int given = 0;
            if (++given <= 3)
                LogLine("[BotAI] Gave pickaxe to bot #%d.\n", given);
        }
    }

    static uint8 AllocateFreeTeam(AFortGameStateAthena* GameState)
    {
        for (int attempt = 0; attempt < 251; attempt++)
        {
            if (AFortGameMode::CurrentTeam < 3 || AFortGameMode::CurrentTeam > 253)
                AFortGameMode::CurrentTeam = 3;

            const uint8 candidate = AFortGameMode::CurrentTeam;

            AFortGameMode::CurrentTeam++;
            AFortGameMode::PlayersOnCurTeam = 0;

            bool bTaken = false;
            if (GameState->HasPlayerArray())
            {
                for (int i = 0; i < GameState->PlayerArray.Num(); i++)
                {
                    auto Other = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
                    if (!Other || !Other->HasTeamIndex())
                        continue;

                    if ((uint8)Other->TeamIndex == candidate)
                    {
                        bTaken = true;
                        break;
                    }
                }
            }

            if (!bTaken)
                return candidate;
        }

        return 3;
    }

    void AssignBotTeams()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                continue;

            auto Ctrl = (AActor*)PS->Owner;
            if (!Ctrl)
                continue;

            if (BotTeamsAssigned.find((void*)Ctrl) != BotTeamsAssigned.end())
                continue;
            BotTeamsAssigned.insert((void*)Ctrl);

            uint8 team = AllocateFreeTeam(GameState);

            uint8 oldTeam = PS->HasTeamIndex() ? PS->TeamIndex : 0;

            if (PS->HasTeamIndex())
                PS->TeamIndex = team;
            if (PS->HasSquadId())
            {
                PS->SquadId = team;
                PS->OnRep_SquadId();
            }

            static int reported = 0;
            if (++reported <= 5)
                LogLine("[TEAM] Bot assigned team %d (was %d).", (int)team, (int)oldTeam);
        }
    }

    static const UFortItemDefinition* FindItemDefByName(const wchar_t* name)
    {
        if (!name || !*name)
            return nullptr;

        static std::map<std::wstring, const UFortItemDefinition*> cache;
        static std::map<std::wstring, std::chrono::steady_clock::time_point> missedAt;

        auto cached = cache.find(name);
        if (cached != cache.end())
            return cached->second;

        const auto NowTp = std::chrono::steady_clock::now();

        auto missed = missedAt.find(name);
        if (missed != missedAt.end() &&
            std::chrono::duration_cast<std::chrono::seconds>(NowTp - missed->second).count() < 30)
            return nullptr;

        std::wstring n(name);
        const UFortItemDefinition* found = nullptr;

        static auto AnyClass = UObject::StaticClass();

        auto TryPath = [&](const std::wstring& Path) -> bool
        {
            found = (const UFortItemDefinition*)FindObject(Path.c_str(), AnyClass);
            return found != nullptr;
        };

        auto StartsWith = [&](const wchar_t* Prefix) -> bool
        {
            return n.rfind(Prefix, 0) == 0;
        };

        const char* How = "";

        if (n[0] == L'/')
        {
            if (TryPath(n))
                How = "full path";
        }
        else
        {
            if (TryPath(n + L"." + n))
                How = "short path";

            std::wstring Likely;

            if (StartsWith(L"AthenaAmmoData") || StartsWith(L"AmmoData"))
                Likely = L"/Game/Athena/Items/Ammo/";
            else if (n == L"WoodItemData" || n == L"StoneItemData" || n == L"MetalItemData")
                Likely = L"/Game/Items/ResourcePickups/";
            else if (StartsWith(L"Athena_") && n.size() > 7)
                Likely = L"/Game/Athena/Items/Consumables/" + n.substr(7) + L"/";
            else if (StartsWith(L"WID_"))
                Likely = L"/Game/Athena/Items/Weapons/";

            if (!found && !Likely.empty() && TryPath(Likely + n + L"." + n))
                How = "its own folder";

            if (!found)
            {
                static const wchar_t* folders[] = {
                    L"/Game/Athena/Items/Weapons/",
                    L"/Game/Items/Weapons/",
                    L"/Game/Weapons/",
                    L"/Game/Athena/Items/Consumables/",
                    L"/Game/Items/Consumables/",
                    L"/Game/Athena/Items/Ammo/",
                    L"/Game/Items/Ammo/",
                    L"/Game/Items/ResourcePickups/",
                    L"/Game/Athena/Items/",
                };

                for (auto f : folders)
                {
                    if (Likely == f)
                        continue;

                    if (TryPath(std::wstring(f) + n + L"." + n))
                    {
                        How = "folder search";
                        break;
                    }
                }
            }

            if (!found && TryPath(n))
                How = "bare name";

            if (!found)
            {
                std::string narrowName(n.begin(), n.end());
                found = TUObjectArray::FindObject<UFortItemDefinition>(narrowName.c_str());
                if (found)
                    How = "already loaded";
            }
        }

        std::string narrow(n.begin(), n.end());

        if (found)
        {
            cache[n] = found;
            missedAt.erase(n);

            static int hitsReported = 0;
            if (++hitsReported <= 15)
                LogLine("[ASSET] Lookup '%s' -> FOUND (%s)", narrow.c_str(), How);
        }
        else
        {
            missedAt[n] = NowTp;

            static int missesReported = 0;
            if (++missesReported <= 30)
                LogLine("[ASSET] Lookup '%s' -> NOT FOUND in any known folder (will try again in 30s)", narrow.c_str());
        }

        return found;
    }

    static AFortInventory* EnsureBotInventory(AActor* BotControllerActor)
    {
        if (!BotControllerActor)
            return nullptr;

        auto BotCtrl = (AFortAthenaAIBotController*)BotControllerActor;

        if (BotCtrl->HasInventory() && BotCtrl->Inventory)
            return BotCtrl->Inventory;

        static TSubclassOf<AFortInventory> CachedInvClass{};
        static bool bClassResolved = false;

        if (!bClassResolved)
        {
            auto World = UWorld::GetWorld();
            if (World && World->GameState)
            {
                auto GS = (AFortGameStateAthena*)World->GameState;
                if (GS->HasPlayerArray())
                {
                    for (int i = 0; i < GS->PlayerArray.Num(); i++)
                    {
                        auto PS = (AFortPlayerStateAthena*)GS->PlayerArray[i];
                        if (!PS || (PS->HasbIsABot() && PS->bIsABot))
                            continue;

                        auto PC = (AActor*)PS->Owner;
                        if (!PC || !PC->IsA<AFortPlayerControllerAthena>())
                            continue;

                        auto RealPC = (AFortPlayerControllerAthena*)PC;
                        if (RealPC->HasWorldInventoryClass() && RealPC->WorldInventoryClass.ClassPtr)
                        {
                            CachedInvClass = RealPC->WorldInventoryClass;
                            bClassResolved = true;
                            LogLine("[INV] Resolved WorldInventoryClass from the real player -- can now build bot inventories.");
                        }
                        break;
                    }
                }
            }
        }

        if (!CachedInvClass.ClassPtr)
        {
            static bool bTriedDirectClass = false;
            if (!bTriedDirectClass)
            {
                bTriedDirectClass = true;

                auto DirectClass = FindClass("FortInventory");
                if (DirectClass)
                {
                    CachedInvClass = DirectClass;
                    LogLine("[INV] Resolved inventory class directly via FindClass(\"FortInventory\").");
                }
                else
                {
                    LogLine("[INV] FAILED: could not resolve an inventory class either from a player "
                            "controller or via FindClass. Bots cannot carry items.");
                }
            }
        }

        if (!CachedInvClass.ClassPtr)
            return nullptr;

        auto NewInv = UWorld::SpawnActor<AFortInventory>(CachedInvClass, FVector{}, FRotator{}, BotControllerActor);
        if (!NewInv)
        {
            static bool bSpawnFailReported = false;
            if (!bSpawnFailReported)
            {
                bSpawnFailReported = true;
                LogLine("[INV] SpawnActor<AFortInventory> returned null -- class resolved but the actor could not be created.");
            }
            return nullptr;
        }

        if (NewInv->HasInventoryType())
            NewInv->InventoryType = 0;

        if (BotCtrl->HasInventory())
            BotCtrl->Inventory = NewInv;

        static int created = 0;
        if (++created <= 3)
            LogLine("[INV] Created inventory for bot #%d.", created);

        return NewInv;
    }

    void GiveBotLoadouts()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        static const wchar_t* CommonWeapons[] = {
            L"WID_Assault_Auto_Athena_C_Ore_T02",
            L"WID_Assault_SemiAuto_Athena_C_Ore_T02",
            L"WID_Shotgun_Standard_Athena_Common",
            L"WID_Shotgun_Combat_Athena_C_Ore_T03",
            L"WID_Pistol_AutoHeavySuppressed_Athena_C_Ore_T02",
            L"WID_Pistol_SixShooter_Athena_C_Ore_T02",
            L"WID_Sniper_BoltAction_Scope_Athena_C_Ore_T03",
            L"WID_Assault_AutoHigh_Athena_VR_Ore_T03",
        };
        static const wchar_t* UncommonWeapons[] = {
            L"WID_Assault_Auto_Athena_UC_Ore_T03",
            L"WID_Assault_SemiAuto_Athena_UC_Ore_T03",
            L"WID_Assault_Surgical_Athena_UC_Ore_T03",
            L"WID_Shotgun_Standard_Athena_C_Ore_T03",
            L"WID_Shotgun_Combat_Athena_UC_Ore_T03",
            L"WID_Pistol_Scavenger_Athena_UC_Ore_T03",
            L"WID_Pistol_AutoHeavySuppressed_Athena_UC_Ore_T03",
            L"WID_Pistol_SixShooter_Athena_UC_Ore_T03",
            L"WID_Sniper_BoltAction_Scope_Athena_UC_Ore_T03",
            L"WID_Assault_AutoHigh_Athena_VR_Ore_T03",
        };
        static const wchar_t* RareWeapons[] = {
            L"WID_Assault_Stark_Athena_R_Ore_T03",
            L"WID_Assault_Auto_Athena_R_Ore_T03",
            L"WID_Assault_SemiAuto_Athena_R_Ore_T03",
            L"WID_Assault_Surgical_Athena_R_Ore_T03",
            L"WID_Shotgun_Standard_Athena_UC_Ore_T03",
            L"WID_Shotgun_Combat_Athena_R_Ore_T03",
            L"WID_Pistol_Scavenger_Athena_R_Ore_T03",
            L"WID_Pistol_AutoHeavySuppressed_Athena_R_Ore_T03",
            L"WID_Pistol_SixShooter_Athena_R_Ore_T03",
            L"WID_Sniper_BoltAction_Scope_Athena_R_Ore_T03",
            L"WID_Assault_AutoHigh_Athena_VR_Ore_T03",
        };
        static const wchar_t* EpicWeapons[] = {
            L"WID_Assault_Stark_Athena_VR_Ore_T03",
            L"WID_Assault_Auto_Athena_VR_Ore_T03",
            L"WID_Assault_SemiAuto_Athena_VR_Ore_T03",
            L"WID_Assault_Surgical_Athena_VR_Ore_T03",
            L"WID_Shotgun_Standard_Athena_VR_Ore_T03",
            L"WID_Shotgun_Combat_Athena_VR_Ore_T03",
            L"WID_Pistol_Scavenger_Athena_VR_Ore_T03",
            L"WID_Pistol_SixShooter_Athena_VR_Ore_T03",
            L"WID_Sniper_BoltAction_Scope_Athena_VR_Ore_T03",
            L"WID_Assault_AutoHigh_Athena_VR_Ore_T03",
        };
        static const wchar_t* LegendaryWeapons[] = {
            L"WID_Assault_Stark_Athena_SR_Ore_T03",
            L"WID_Assault_Auto_Athena_SR_Ore_T03",
            L"WID_Assault_SemiAuto_Athena_SR_Ore_T03",
            L"WID_Assault_Surgical_Athena_SR_Ore_T03",
            L"WID_Shotgun_Standard_Athena_SR_Ore_T03",
            L"WID_Shotgun_Combat_Athena_SR_Ore_T03",
            L"WID_Pistol_Scavenger_Athena_SR_Ore_T03",
            L"WID_Pistol_SixShooter_Athena_SR_Ore_T03",
            L"WID_Sniper_BoltAction_Scope_Athena_SR_Ore_T03",
            L"WID_Assault_AutoHigh_Athena_VR_Ore_T03",
        };

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PS || !PS->HasbIsABot() || !PS->bIsABot || NPCs::IsNPC(PS))
                continue;

            auto OwnerActor = (AActor*)PS->Owner;
            if (!OwnerActor)
                continue;

            if (LoadoutGiven.find((void*)OwnerActor) != LoadoutGiven.end())
                continue;

            auto Pawn = (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)OwnerActor)->Pawn;
            if (!Pawn)
                continue;

            LoadoutGiven.insert((void*)OwnerActor);

            {
                int Low = (int)FConfiguration::BotShieldMinimum;
                int High = (int)FConfiguration::BotShieldMaximum;

                if (Low < 0)
                    Low = 0;
                if (Low > 100)
                    Low = 100;
                if (High > 100)
                    High = 100;
                if (High < Low)
                    High = Low;

                float Shield = (float)(Low + (rand() % (High - Low + 1)));

                Pawn->SetShield(Shield);

                static int ShieldsReported = 0;
                if (++ShieldsReported <= 6)
                    LogLine("[LOADOUT] Bot given %.0f shield.", Shield);
            }

            int roll = rand() % 100;
            const wchar_t** pool = nullptr;
            int poolSize = 0;
            const char* rarityName = "";

            if (roll < 35)      { pool = CommonWeapons;    poolSize = (int)(sizeof(CommonWeapons)/sizeof(CommonWeapons[0]));       rarityName = "Common"; }
            else if (roll < 62) { pool = UncommonWeapons;  poolSize = (int)(sizeof(UncommonWeapons)/sizeof(UncommonWeapons[0]));   rarityName = "Uncommon"; }
            else if (roll < 82) { pool = RareWeapons;      poolSize = (int)(sizeof(RareWeapons)/sizeof(RareWeapons[0]));           rarityName = "Rare"; }
            else if (roll < 95) { pool = EpicWeapons;      poolSize = (int)(sizeof(EpicWeapons)/sizeof(EpicWeapons[0]));           rarityName = "Epic"; }
            else                { pool = LegendaryWeapons; poolSize = (int)(sizeof(LegendaryWeapons)/sizeof(LegendaryWeapons[0])); rarityName = "Legendary"; }

            const wchar_t* chosen = pool[rand() % poolSize];
            const UFortItemDefinition* WeaponDef = nullptr;
            if (FConfiguration::bLateGame)
            {
                const int Kind = rand() % 100;
                WeaponDef = (Kind < 55 ? LateGame::Draw(EArm::Assault, nullptr, true) : LateGame::DrawThird(nullptr, true)).Item;
                static int Told = 0;
                if (WeaponDef)
                {
                    rarityName = "random";
                    if (++Told <= 25)
                        LogLine("[Armory] A bot gets %s.", BotObjectName((const UObject*)WeaponDef).c_str());
                }
            }
            if (!WeaponDef)
                WeaponDef = FindItemDefByName(chosen);

            if (!WeaponDef)
            {
                const wchar_t** Pools[] = { pool, CommonWeapons, UncommonWeapons, RareWeapons, EpicWeapons, LegendaryWeapons };
                const int Sizes[] = {
                    poolSize,
                    (int)(sizeof(CommonWeapons) / sizeof(CommonWeapons[0])),
                    (int)(sizeof(UncommonWeapons) / sizeof(UncommonWeapons[0])),
                    (int)(sizeof(RareWeapons) / sizeof(RareWeapons[0])),
                    (int)(sizeof(EpicWeapons) / sizeof(EpicWeapons[0])),
                    (int)(sizeof(LegendaryWeapons) / sizeof(LegendaryWeapons[0])),
                };
                const char* Names[] = { rarityName, "Common", "Uncommon", "Rare", "Epic", "Legendary" };

                const wchar_t* missing = chosen;

                for (int p = 0; p < 6 && !WeaponDef; p++)
                {
                    const int Start = rand() % Sizes[p];

                    for (int k = 0; k < Sizes[p] && !WeaponDef; k++)
                    {
                        const wchar_t* Alt = Pools[p][(Start + k) % Sizes[p]];

                        if (auto AltDef = FindItemDefByName(Alt))
                        {
                            WeaponDef = AltDef;
                            chosen = Alt;
                            rarityName = Names[p];
                        }
                    }
                }

                static int swapsReported = 0;
                if (++swapsReported <= 6)
                {
                    std::wstring wm(missing), wc(chosen);
                    std::string nm(wm.begin(), wm.end()), nc(wc.begin(), wc.end());

                    std::string Outcome = WeaponDef ? ("gave '" + nc + "' instead") : std::string("NO weapon in any pool resolved");
                    LogLine("[LOADOUT] '%s' is not on this build -- %s.", nm.c_str(), Outcome.c_str());
                }
            }

            auto Inv = EnsureBotInventory(OwnerActor);

            if (Inv)
                BotInventories[(void*)PS] = Inv;

            bool bEquipTookHold = false;

            if (WeaponDef)
            {
                int ClipSize = 0;
                if (auto RangedDef = WeaponDef->Cast<UFortWeaponItemDefinition>())
                {
                    if (auto Stats = AFortInventory::GetStats(RangedDef))
                        ClipSize = Stats->ClipSize;
                }

                if (ClipSize <= 0)
                    ClipSize = 30;

                FGuid guid{};

                if (Inv)
                {
                    auto Item = Inv->GiveItem(WeaponDef, 1, ClipSize);

                    if (Item && Item->HasItemEntry() && FFortItemEntry::HasItemGuid())
                        guid = Item->ItemEntry.ItemGuid;

                    BotWeaponClipSize[(void*)PS] = ClipSize;
                }

                auto EquippedWeapon = Pawn->EquipWeaponDefinition(WeaponDef, guid);

                bEquipTookHold = (EquippedWeapon != nullptr) ||
                                 (Pawn->HasCurrentWeapon() && Pawn->CurrentWeapon != nullptr);

                BotWeapons[(void*)PS] = WeaponDef;
            }

            if (Inv)
            {
                struct AmmoEntry { const wchar_t* Name; int Count; };
                static const AmmoEntry Ammunition[] = {
                    { L"AthenaAmmoDataBulletsMedium", 180 },
                    { L"AthenaAmmoDataBulletsLight",  180 },
                    { L"AthenaAmmoDataShells",         48 },
                    { L"AthenaAmmoDataBulletsHeavy",   30 },
                    { L"AmmoDataRockets",               6 },
                };

                int AmmoStacks = 0;

                for (auto& Ammo : Ammunition)
                {
                    auto AmmoDef = FindItemDefByName(Ammo.Name);
                    if (AmmoDef)
                    {
                        Inv->GiveItem(AmmoDef, Ammo.Count);
                        AmmoStacks++;
                    }
                }

                const auto SomeHeal = LateGame::GetHeal();
                const UFortItemDefinition* HealDef = SomeHeal.Item;
                if (HealDef)
                    Inv->GiveItem(HealDef, (int)SomeHeal.Count);

                bool bGaveGrenades = false;
                if ((rand() % 100) < 30)
                {
                    auto NadeDef = FindItemDefByName(L"Athena_Grenade");
                    if (NadeDef)
                    {
                        Inv->GiveItem(NadeDef, 3);
                        bGaveGrenades = true;
                    }
                }

                static int packedReported = 0;
                if (++packedReported <= 6)
                {
                    const std::string nh = HealDef ? BotObjectName((const UObject*)HealDef) : std::string("none");
                    LogLine("[LOADOUT] Bot's inventory: gun %s | ammo stacks %d of %d | heal '%s' %s | grenades %s",
                            WeaponDef ? "yes" : "NO", AmmoStacks, (int)(sizeof(Ammunition) / sizeof(Ammunition[0])),
                            nh.c_str(), HealDef ? "x3" : "NOT FOUND", bGaveGrenades ? "x3" : "none");
                }
            }

            static int reported = 0;
            if (++reported <= 6)
            {
                auto ClipIt = BotWeaponClipSize.find((void*)PS);
                LogLine("[LOADOUT] Bot given a %s weapon: %s | in their hands: %s | magazine: %d rounds | inventory: %s",
                        rarityName,
                        WeaponDef ? "found" : "ASSET NOT FOUND",
                        bEquipTookHold ? "yes" : "NO",
                        ClipIt != BotWeaponClipSize.end() ? ClipIt->second : 0,
                        Inv ? "created" : "NONE");
            }
        }
    }

    void RegisterBotsAsAlive()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !World->AuthorityGameMode)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
        if (!GameState->HasPlayerArray() || !GameMode->HasAlivePlayers())
            return;

        int newlyAdded = 0;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PlayerState = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            auto Controller = (AActor*)PlayerState->Owner;
            if (!Controller)
                continue;

            if (EliminatedBots.find((void*)Controller) != EliminatedBots.end())
                continue;

            bool alreadyIn = false;
            for (int j = 0; j < GameMode->AlivePlayers.Num(); j++)
            {
                if (GameMode->AlivePlayers[j] == Controller)
                {
                    alreadyIn = true;
                    break;
                }
            }
            if (!alreadyIn)
            {
                if (!bBusDeparted || InfiniteOn())
                {
                    GameMode->AlivePlayers.Add(Controller);
                    newlyAdded++;
                }
            }
        }

        if (!bBusDeparted && GameState->HasPlayersLeft())
        {
            int32 realCount = GameMode->AlivePlayers.Num();
            if (GameState->PlayersLeft != realCount)
            {
                GameState->PlayersLeft = realCount;

                GameState->OnRep_PlayersLeft();

                if (GameState->HasTeamsLeft())
                    GameState->TeamsLeft = realCount;
            }
        }

        if (newlyAdded > 0)
            if (!bBusDeparted)
                LogLine("[BotAI] Registered %d new bot(s); player count now %d.\n", newlyAdded, GameMode->AlivePlayers.Num());
    }

    static std::vector<std::string> LoadBotNames()
    {
        std::vector<std::string> Names;
        std::set<std::string> Seen;
        FILE* File = nullptr;
        char Path[512] = {};
        ExpandEnvironmentStringsA(FConfiguration::BotNamesFile, Path, sizeof(Path));
        if (fopen_s(&File, Path, "rb") != 0 || !File)
            return Names;
        char Line[256];
        while (fgets(Line, sizeof(Line), File))
        {
            std::string Name(Line);
            if (Name.rfind("\xEF\xBB\xBF", 0) == 0)
                Name.erase(0, 3);
            while (!Name.empty() && (Name.back() == '\n' || Name.back() == '\r' || Name.back() == ' ' || Name.back() == '\t'))
                Name.pop_back();
            if (Name.empty() || Name[0] == '#' || Name.size() > 32 || !Seen.insert(Name).second)
                continue;
            Names.push_back(Name);
        }
        fclose(File);
        LogLine("[NAMES] %zu names read from %s.", Names.size(), Path);
        return Names;
    }

    void RenameUnnamedBots()
    {
        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
        if (!GameMode)
            return;

        auto& Players = GameState->PlayerArray;

        static const std::vector<std::string> SpecialNames = {
            "&darkBeast&",
            "90cranker7",
            "A Sweaty Dog",
            "AboveMule633",
            "AimLikeIdaho",
            "AngryDuck51",
            "AthenaOrApollo",
            "AtTheBeach321",
            "BagelBoy82",
            "BatTacos",
            "Beebitme",
            "BellyFlop40",
            "Blackjack31",
            "BliceCake",
            "BlinkImGone44",
            "BoatingIsLife",
            "BobDobaleena",
            "BoldPrediction",
            "BraddleRoyale80",
            "BrainInvader",
            "Brauny Banana",
            "CactusDad80",
            "ColonelChugJug",
            "ConstantThorn",
            "CrazyPea96",
            "CrepeSalad",
            "DoctorLobby92",
            "DoubleDaring",
            "DoubleDuel75",
            "DoubleRainbow96",
            "DrPlanet",
            "DrumGunnar",
            "ElPollo85",
            "FlavorCaptain",
            "FlimsyGoat",
            "FlossPatrol82",
            "Gatordile81",
            "GetItGotItGood",
            "GhostChicken12",
            "GnomeRider16",
            "Gooddoggo80",
            "Goosezilla13",
            "Grandma40",
            "HashtagToad57",
            "HeliumHog",
            "HeyThereFriend81",
            "Hoodwinked12",
            "HotelBlankets",
            "HowAreMy90s",
            "iHazHighGround",
            "JonseyForever35",
            "JustABitEpic",
            "KittyCat80",
            "Kregore73",
            "LetsBePals23",
            "LewtGoblin7",
            "LootTrooper51",
            "LousyCentaur",
            "LuckyNumber4279",
            "McCucumber71",
            "Meshuncle",
            "MintElephant26",
            "Mouthful95",
            "N0nDa1ry",
            "NotAPalidome",
            "Number141",
            "OldWaterBottle28",
            "ParanoidCactus",
            "PortableOx",
            "PositiveFeels",
            "PrancingPwnee",
            "PrinceWombat",
            "PurpleCrayon85",
            "Mehmehmeh",
            "QueenBeet74",
            "SergentSummer",
            "ShadowArrow58",
            "Shepard52",
            "ShieldHorse63",
            "ShootyMcGee40",
            "Neo_loves_overtonight",
            "SilverySilver",
            "SirTricksALot21",
            "SoggyCookie26",
            "SpiffyPowder6866",
            "SteelGoose18",
            "SweetPenguin16",
            "TAgYOuRIt9",
            "TheFreezer21",
            "ThermalDragon39",
            "TimeToGo80",
            "TooManyBeets",
            "WalkInThePark66",
            "WildCactusBob",
            "Wondertail",
            "Yeetman57",
            "AtomicPossum",
            "BananaBandit77",
            "CosmicBadger",
            "DiscoLizard42",
            "ElectricMoose",
            "FancyRaccoon",
            "GiantPanda88",
            "HappyTurnip",
            "IronOstrich",
            "JellyfishKing",
            "KillerToast",
            "LazyRocket",
            "MightyMuffin",
            "NinjaSquid",
            "AthenaFortPlayerController",
            "OrangeLlama",
            "PricklyPear55",
            "QuickQuokka",
            "RobotChicken",
            "SneakyPigeon",
            "TinyTornado",
            "UltraWombat",
            "VelvetShark",
            "WaffleKnight",
            "XenonTurtle",
            "YellowYeti",
            "ZanyZebra",
            "AmberAxolotl",
            "BlueberryBat",
            "CrankyCrab",
            "DizzyDolphin",
            "EmberFox",
            "FrostyFrog",
            "Overtonight",
            "GlowingGoat",
            "HiddenHedgehog",
            "IvoryIbis",
            "JollyJaguar",
            "KoalaKrusader",
            "LunarLemur",
            "MossyMole",
            "NeonNewt",
            "OceanOtter",
            "PinkPenguin",
            "QuietQuail",
            "RedRaccoon",
            "SilverSloth",
            "TurboToucan",
            "UrbanUmbreon",
            "VioletVulture",
            "WanderingWolf",
            "XRayYak",
            "YawningYak",
            "ZippyZorua",
            "AcornArmadillo",
            "BouncyBeaver",
            "CheerfulCheetah",
            "DapperDingo",
            "ElegantEmu",
            "FuzzyFerret",
            "GentleGiraffe",
            "HumbleHippo",
            "IcyIguana",
            "JeffDaKiller",
            "JazzyJackal",
            "KindKangaroo",
            "LuckyLynx",
            "MerryMeerkat",
            "NobleNarwhal",
            "OddOcelot",
            "PlayfulPanda",
            "QuirkyQuoll",
            "RowdyRhino",
            "SleepySeal",
            "TameTapir",
            "UniqueUrial",
            "VigilantVicuna",
            "WiseWalrus",
            "ZestyZebu",
            "BraveBison",
            "CleverCamel",
            "DaringDeer",
            "EagerEagle",
            "CoffeeGuzzler38",
            "FearlessFalcon",
            "GallantGazelle",
            "HonestHawk",
            "InvincibleIbis",
            "JoyfulJay",
            "KeenKiwi",
            "LoyalLion",
            "MysticMoth",
            "NimbleNumbat",
            "OptimisticOwl",
            "PatientParrot",
            "RadiantRaven",
            "SwiftSparrow",
            "TrustyTiger",
            "UpbeatUrchin",
            "ValiantVulture",
            "WildWoodpecker",
            "XenialXerus",
            "YoungYak",
            "ZealousZebra",
            "SoggyWaffle",
            "CrispyBacon",
            "JefferyEinstein.uasset",
            "SpicyNoodle",
            "FrozenPizza",
            "MeltyCheese",
            "CrunchyTaco",
            "ButteryBiscuit",
            "SaltyPretzel",
            "SweetMuffin",
            "SourLemon",
            "TangyOrange",
            "BitterMelon",
            "SavorySteak",
            "JuicyBurger",
            "CreamySoup",
            "ToastyBread",
            "StickyRice",
            "FluffyPancake",
            "GummyBear",
            "ChocolateMoose",
            "VanillaYeti",
            "StrawberrySlime",
            "BlueberryBison",
            "RaspberryRhino",
            "BananaBoat",
            "CherryBomb",
            "GrapeApe",
            "MangoMonkey",
            "PeachPanda",
            "PearParrot",
            "PlumPuppy",
            "KiwiKnight",
            "LemonLlama",
            "LimeLizard",
            "MelonMan",
            "OliveOtter",
            "PapayaPirate",
            "GuavaGoblin",
            "FigFalcon",
            "DateDragon",
            "LarryFizzlepot 2.0",
            "ApricotAngel",
            "CoconutCrab",
            "PecanPilot",
            "WalnutWizard",
            "AlmondArmadillo",
            "CashewCoyote",
            "PistachioPixie",
            "HazelnutHawk",
            "MacadamiaMole",
            "PeanutPanda",
            "CoffeeCat",
            "TeaTiger",
            "SodaShark",
            "JuiceJaguar",
            "MilkMoose",
            "WaterWombat",
            "FireFerret",
            "EarthEmu",
            "WindWolf",
            "StormStag",
            "ThunderTurtle",
            "LightningLynx",
            "SolarSquid",
            "LunarLobster",
            "StarfishSteve",
            "GalaxyGoat",
            "NebulaNewt",
            "CometCrab",
            "MeteorMoth",
            "AsteroidApe",
            "PlanetPigeon",
            "OrbitOtter",
            "RocketRaccoon",
            "CometCoyote",
            "GravityGoose",
            "CosmoCat",
            "AstroAnt",
            "NovaNewt",
            "QuasarQuail",
            "PulsarPug",
            "ShadowSheep",
            "GhostGecko",
            "DonaldMustardPlsComeBack",
            "PhantomPanda",
            "SpiritSparrow",
            "HauntedHamster",
            "SpookySquid",
            "CreepyCrab",
            "MysteriousMole",
            "SecretSquirrel",
            "HiddenHawk",
            "SilentSnake",
            "QuietQuokka",
            "WhisperWolf",
            "MurmurMoth",
            "EchoEmu",
            "BreezeBadger",
            "FogFox",
            "MistMoose",
            "CloudCoyote",
            "RainRaccoon",
            "SunnySalamander",
            "CloudyCat",
            "WindyWeasel",
            "RainyRabbit",
            "SnowySeal",
            "StormySwan",
            "FoggyFerret",
            "MistyMouse",
            "DustyDingo",
            "SandySquirrel",
            "MuddyMule",
            "RockyRaccoon",
            "PebblePenguin",
            "BoulderBear",
            "CrystalCrab",
            "DiamondDove",
            "RubyRabbit",
            "EmeraldEel",
            "SapphireSnake",
            "TopazTiger",
            "BronzeBadger",
            "SilverShark",
            "GoldenGoose",
            "PlatinumPanda",
            "CopperCoyote",
            "IronIguana",
            "SteelSeal",
            "TitaniumTurtle",
            "ChromeChicken",
            "NickelNewt",
            "BrassBeaver",
            "CobaltCat",
            "ZincZebra",
            "LeadLemur",
            "MercuryMoth",
            "NeonNarwhal",
            "ArgonApe",
            "HeliumHedgehog",
            "OxygenOtter",
            "CarbonCrab",
            "PixelPanda",
            "VectorVulture",
            "MatrixMole",
            "BinaryBear",
            "CyberCat",
            "DigitalDog",
            "AnalogAnt",
            "LaserLizard",
            "PlasmaPig",
            "QuantumQuail",
            "NanoNewt",
            "MicroMoose",
            "SophieRain",
            "MegaMoth",
            "GigaGoat",
            "TerraTiger",
            "ByteBadger",
            "DataDingo",
            "CodeCoyote",
            "GlitchGoose",
            "BugBunny",
            "AlphaAlpaca",
            "BetaBadger",
            "GammaGoose",
            "DeltaDuck",
            "EpsilonEmu",
            "ZetaZebra",
            "EtaEagle",
            "ThetaTiger",
            "IotaIbis",
            "KappaKoala",
            "LambdaLion",
            "MuMoose",
            "NuNewt",
            "XiXerus",
            "OmicronOwl",
            "PiPanda",
            "RhoRabbit",
            "SigmaSnake",
            "TauTurtle",
            "UpsilonUrchin",
            "PhiFox",
            "ChiCheetah",
            "PsiPenguin",
            "OmegaOtter",
            "PrimePanda",
            "ZeroZebra",
            "OneOtter",
            "Stark",
            "TwoTiger",
            "ThreeThrush",
            "FourFox",
            "FiveFalcon",
            "SixSnake",
            "SevenSeal",
            "EightEagle",
            "NineNewt",
            "TenTurtle",
            "ElevenEmu",
            "TwelveToucan",
            "LuckyLlama",
            "HappyHippo",
            "GrumpyGoat",
            "SleepySloth",
            "DopeyDog",
            "BashfulBear",
            "SneezySnake",
            "DocDuck",
            "HappyHawk",
            "FunnyFox",
            "SillySeal",
            "CrazyCrab",
            "WackyWombat",
            "GoofyGoose",
            "ClumsyCat",
            "BouncyBear",
            "JumpyJaguar",
            "SkippySquid",
            "HoppingHare",
            "LeapingLizard",
            "DashingDeer",
            "PrancingPony",
            "GallopingGoat",
            "RunningRabbit",
            "FlyingFish",
            "SwimmingSwan",
            "DivingDolphin",
            "ClimbingCat",
            "CrawlingCrab",
            "SlitheringSnake",
            "WaddlingWalrus",
            "MarchingMoose",
            "DancingDingo",
            "SingingSparrow",
            "HummingHawk",
            "WhistlingWolf",
            "LaughingLlama",
            "SmilingSheep",
            "WinkingWolf",
            "BlinkingBat",
            "StaringStag",
            "GazingGoat",
            "NinjaNarwhal",
            "PiratePanda",
            "VikingVulture",
            "KnightKiwi",
            "WizardWeasel",
            "MageMoth",
            "RogueRabbit",
            "RangerRaccoon",
            "ClericCat",
            "DruidDuck",
            "BardBadger",
            "MonkMole",
            "PaladinPug",
            "WarlockWolf",
            "SorcererSnake",
            "AlchemistAnt",
            "NecromancerNewt",
            "SummonerSquid",
            "ArcherArmadillo",
            "HunterHawk",
            "SamuraiSwan",
            "CowboyCoyote",
            "SheriffShark",
            "DeputyDog",
            "MarshalMoose",
            "OutlawOtter",
            "BanditBadger",
            "RustlerRabbit",
            "GunfighterGoose",
            "SniperSparrow",
            "ScoutSquirrel",
            "MedicMoth",
            "EngineerEmu",
            "SoldierSnake",
            "CaptainCrab",
            "MajorMole",
            "GeneralGoat",
            "AdmiralApe",
            "CommanderCat",
            "SergeantSeal",
            "DoctorDove",
            "ProfessorPanda",
            "TeacherTiger",
            "StudentSquid",
            "ScientistSnail",
            "InventorIbis",
            "ExplorerEel",
            "AdventurerAnt",
            "TravelerToucan",
            "WandererWolf",
            "DreamerDuck",
            "ThinkerThrush",
            "BuilderBear",
            "MakerMoose",
            "CrafterCrab",
            "PainterPenguin",
            "SingerSwan",
            "DancerDeer",
            "WriterWren",
            "PlayerPanda",
            "PrintHelloWorld",
        };

        static std::vector<std::string> ActiveNames;
        static size_t ActiveNamesUsed = 0;
        static bool bActiveNamesReady = false;

        if (!bActiveNamesReady && !SpecialNames.empty())
        {
            ActiveNames = LoadBotNames();
            if (ActiveNames.empty())
                ActiveNames = SpecialNames;

            for (size_t i = ActiveNames.size(); i > 1; --i)
            {
                size_t j = (size_t)(rand() % (int)i);
                std::swap(ActiveNames[i - 1], ActiveNames[j]);
            }
            const size_t Keep = ActiveNames.size() < 99 ? ActiveNames.size() : 99;
            ActiveNames.resize(Keep);
            bActiveNamesReady = true;
            LogLine("[NAMES] Picked %zu random names out of %zu for this match.",
                    ActiveNames.size(), SpecialNames.size());
        }

        for (int i = 0; i < Players.Num(); i++)
        {
            auto PlayerState = (AFortPlayerStateAthena*)Players[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            auto Controller = (AFortPlayerControllerAthena*)PlayerState->Owner;
            if (!Controller)
                continue;

            if (AssignedBotNames.find((void*)Controller) != AssignedBotNames.end())
                continue;

            if (ActiveNames.empty())
                continue;

            std::string NewName = InfiniteArrival(PlayerState);
            if (NewName.empty())
            {
                std::set<std::string> Taken;
                InfiniteNames(Taken);
                for (int k = 0; k < Players.Num(); k++)
                    if (Players[k])
                        Taken.insert(NameAsStored((AFortPlayerStateAthena*)Players[k]));
                for (size_t Try = 0; Try < ActiveNames.size() && NewName.empty(); Try++)
                    if (const std::string& One = ActiveNames[ActiveNamesUsed++ % ActiveNames.size()]; !Taken.count(One))
                        NewName = One;
                const size_t From = (size_t)rand();
                for (size_t Try = 0; Try < SpecialNames.size() && NewName.empty(); Try++)
                    if (const std::string& One = SpecialNames[(From + Try) % SpecialNames.size()]; !Taken.count(One))
                        NewName = One;
                if (NewName.empty())
                    NewName = "Player" + std::to_string(1000 + rand() % 9000);
            }

            AssignedBotNames[(void*)Controller] = NewName;

            std::wstring WideName(NewName.begin(), NewName.end());

            GameMode->ChangeName(Controller, FString(WideName.c_str()), true);
            if (PlayerState->HasPlayerNamePrivate() && NameAsStored(PlayerState) != NewName)
            {
                PlayerState->PlayerNamePrivate = FString(WideName.c_str());
                PlayerState->ForceNetUpdate();
            }
            PlayerState->OnRep_PlayerName();
        }
    }

    void DressUndressedBots()
    {
        static const std::vector<std::wstring> DefaultSkins = {
            L"/Game/Athena/Items/Cosmetics/Characters/CID_922_Athena_Commando_M_ParcelPrank.CID_922_Athena_Commando_M_ParcelPrank",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_921_Athena_Commando_F_ParcelPetal.CID_921_Athena_Commando_F_ParcelPetal",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_957_Athena_Commando_F_Ponytail.CID_957_Athena_Commando_F_Ponytail",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_925_Athena_Commando_F_TapDance.CID_925_Athena_Commando_F_TapDance",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_891_Athena_Commando_M_LunchBox.CID_891_Athena_Commando_M_LunchBox",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_886_Athena_Commando_M_ChOneRenegade.CID_886_Athena_Commando_M_ChOneRenegade",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_757_Athena_Commando_F_WildCat.CID_757_Athena_Commando_F_WildCat",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_902_Athena_Commando_M_PumpkinPunk.CID_902_Athena_Commando_M_PumpkinPunk",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_903_Athena_Commando_F_Frankie.CID_903_Athena_Commando_F_Frankie",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_919_Athena_Commando_F_BabaYaga.CID_919_Athena_Commando_F_BabaYaga",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_913_Athena_Commando_F_York_D.CID_913_Athena_Commando_F_York_D",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_914_Athena_Commando_F_York_E.CID_914_Athena_Commando_F_York_E",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_917_Athena_Commando_M_DurrburgerSkull.CID_917_Athena_Commando_M_DurrburgerSkull",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_920_Athena_Commando_M_PartyTrooper.CID_920_Athena_Commando_M_PartyTrooper",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_897_Athena_Commando_F_DarkBomberSummer.CID_897_Athena_Commando_F_DarkBomberSummer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_893_Athena_Commando_F_BlackWidowJacket.CID_893_Athena_Commando_F_BlackWidowJacket",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_892_Athena_Commando_F_VampireCasual.CID_892_Athena_Commando_F_VampireCasual",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_899_Athena_Commando_F_Poison.CID_899_Athena_Commando_F_Poison",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_895_Athena_Commando_M_DeliSandwich.CID_895_Athena_Commando_M_DeliSandwich",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_828_Athena_Commando_F_Valet.CID_828_Athena_Commando_F_Valet",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_829_Athena_Commando_M_Valet.CID_829_Athena_Commando_M_Valet",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_896_Athena_Commando_F_SpookyNeon.CID_896_Athena_Commando_F_SpookyNeon",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_869_Athena_Commando_F_Cavalry.CID_869_Athena_Commando_F_Cavalry",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_894_Athena_Commando_M_Palespooky.CID_894_Athena_Commando_M_Palespooky",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_871_Athena_Commando_F_StreetFashionGarnet.CID_871_Athena_Commando_F_StreetFashionGarnet",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_825_Athena_Commando_F_SportsFashion.CID_825_Athena_Commando_F_SportsFashion",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_868_Athena_Commando_M_Backspin_3U6CA.CID_868_Athena_Commando_M_Backspin_3U6CA",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_852_Athena_Commando_F_BlackWidowCorrupt.CID_852_Athena_Commando_F_BlackWidowCorrupt",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_853_Athena_Commando_F_SniperHoodCorrupt.CID_853_Athena_Commando_F_SniperHoodCorrupt",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_827_Athena_Commando_M_MultibotStealth.CID_827_Athena_Commando_M_MultibotStealth",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_679_Athena_Commando_M_ModernMilitaryEclipse.CID_679_Athena_Commando_M_ModernMilitaryEclipse",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_806_Athena_Commando_F_GreenJacket.CID_806_Athena_Commando_F_GreenJacket",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_544_Athena_Commando_M_Kurohomura.CID_544_Athena_Commando_M_Kurohomura",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_604_Athena_Commando_F_Razor.CID_604_Athena_Commando_F_Razor",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_763_Athena_Commando_F_ShinyJacket.CID_763_Athena_Commando_F_ShinyJacket",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_864_Athena_Commando_F_Elastic_E.CID_864_Athena_Commando_F_Elastic_E",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_840_Athena_Commando_M_HightowerGrape.CID_840_Athena_Commando_M_HightowerGrape",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_841_Athena_Commando_M_HightowerWasabi.CID_841_Athena_Commando_M_HightowerWasabi",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_842_Athena_Commando_F_HightowerHoneydew.CID_842_Athena_Commando_F_HightowerHoneydew",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_843_Athena_Commando_M_HightowerTomato_Casual.CID_843_Athena_Commando_M_HightowerTomato_Casual",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_844_Athena_Commando_F_HightowerMango.CID_844_Athena_Commando_F_HightowerMango",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_845_Athena_Commando_M_HightowerTapas.CID_845_Athena_Commando_M_HightowerTapas",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_846_Athena_Commando_M_HightowerDate.CID_846_Athena_Commando_M_HightowerDate",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_824_Athena_Commando_F_RaiderPink.CID_824_Athena_Commando_F_RaiderPink",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_800_Athena_Commando_M_Robro.CID_800_Athena_Commando_M_Robro",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_822_Athena_Commando_F_Angler.CID_822_Athena_Commando_F_Angler",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_823_Athena_Commando_F_Islander.CID_823_Athena_Commando_F_Islander",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_836_Athena_Commando_M_JonesyFlare.CID_836_Athena_Commando_M_JonesyFlare",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_833_Athena_Commando_F_TripleScoop.CID_833_Athena_Commando_F_TripleScoop",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_832_Athena_Commando_F_AntiLlama.CID_832_Athena_Commando_F_AntiLlama",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_826_Athena_Commando_M_FloatillaCaptain.CID_826_Athena_Commando_M_FloatillaCaptain",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_834_Athena_Commando_M_Axl.CID_834_Athena_Commando_M_Axl",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_798_Athena_Commando_M_JonesyVagabond.CID_798_Athena_Commando_M_JonesyVagabond",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_815_Athena_Commando_F_DurrburgerHero.CID_815_Athena_Commando_F_DurrburgerHero",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_795_Athena_Commando_M_Dummeez.CID_795_Athena_Commando_M_Dummeez",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_796_Athena_Commando_F_Tank.CID_796_Athena_Commando_F_Tank",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_816_Athena_Commando_F_DirtyDocks.CID_816_Athena_Commando_F_DirtyDocks",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_817_Athena_Commando_M_DirtyDocks.CID_817_Athena_Commando_M_DirtyDocks",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_814_Athena_Commando_M_BananaSummer.CID_814_Athena_Commando_M_BananaSummer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_810_Athena_Commando_M_MilitaryFashionSummer.CID_810_Athena_Commando_M_MilitaryFashionSummer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_775_Athena_Commando_F_StreetRacerCobraGold.CID_775_Athena_Commando_F_StreetRacerCobraGold",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_813_Athena_Commando_M_TeriyakiAtlantis.CID_813_Athena_Commando_M_TeriyakiAtlantis",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_801_Athena_Commando_F_GolfSummer.CID_801_Athena_Commando_F_GolfSummer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_802_Athena_Commando_F_HeartBreaker.CID_802_Athena_Commando_F_HeartBreaker",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_797_Athena_Commando_F_Taco.CID_797_Athena_Commando_F_Taco",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_799_Athena_Commando_F_CupidDark.CID_799_Athena_Commando_F_CupidDark",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_786_Athena_Commando_F_CavalryBandit_Ghost.CID_786_Athena_Commando_F_CavalryBandit_Ghost",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_787_Athena_Commando_M_Heist_Ghost.CID_787_Athena_Commando_M_Heist_Ghost",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_803_Athena_Commando_F_SharkSuit.CID_803_Athena_Commando_F_SharkSuit",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_808_Athena_Commando_F_ConstellationSun.CID_808_Athena_Commando_F_ConstellationSun",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_805_Athena_Commando_F_PunkDevilSummer.CID_805_Athena_Commando_F_PunkDevilSummer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_847_Athena_Commando_M_Soy_2AS3C.CID_847_Athena_Commando_M_Soy_2AS3C",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_784_Athena_Commando_F_RenegadeRaiderFire.CID_784_Athena_Commando_F_RenegadeRaiderFire",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_749_Athena_Commando_F_GraffitiAssassin.CID_749_Athena_Commando_F_GraffitiAssassin",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_764_Athena_Commando_F_Loofah.CID_764_Athena_Commando_F_Loofah",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_778_Athena_Commando_M_Gator.CID_778_Athena_Commando_M_Gator",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_785_Athena_Commando_F_Python.CID_785_Athena_Commando_F_Python",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_767_Athena_Commando_F_BlackKnight.CID_767_Athena_Commando_F_BlackKnight",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_776_Athena_Commando_M_ProfessorPup.CID_776_Athena_Commando_M_ProfessorPup",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_717_Athena_Commando_F_BlueFlames.CID_717_Athena_Commando_F_BlueFlames",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_771_Athena_Commando_F_OceanRider.CID_771_Athena_Commando_F_OceanRider",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_770_Athena_Commando_F_MechanicalEngineer.CID_770_Athena_Commando_F_MechanicalEngineer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_747_Athena_Commando_M_BadEgg.CID_747_Athena_Commando_M_BadEgg",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_751_Athena_Commando_F_NeonCatSpy.CID_751_Athena_Commando_F_NeonCatSpy",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_726_Athena_Commando_M_TargetPractice.CID_726_Athena_Commando_M_TargetPractice",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_758_Athena_Commando_M_TechExplorer.CID_758_Athena_Commando_M_TechExplorer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_759_Athena_Commando_F_RapVillainess.CID_759_Athena_Commando_F_RapVillainess",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_752_Athena_Commando_M_Comet.CID_752_Athena_Commando_M_Comet",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_753_Athena_Commando_F_Hostile.CID_753_Athena_Commando_F_Hostile",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_703_Athena_Commando_M_Cyclone.CID_703_Athena_Commando_M_Cyclone",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_761_Athena_Commando_M_CycloneSpace.CID_761_Athena_Commando_M_CycloneSpace",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_662_Athena_Commando_M_FlameSkull.CID_662_Athena_Commando_M_FlameSkull",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_748_Athena_Commando_F_Hitman.CID_748_Athena_Commando_F_Hitman",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_736_Athena_Commando_F_DonutDish.CID_736_Athena_Commando_F_DonutDish",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_724_Athena_Commando_M_SpyTech.CID_724_Athena_Commando_M_SpyTech",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_744_Athena_Commando_F_DuckHero.CID_744_Athena_Commando_F_DuckHero",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_741_Athena_Commando_F_HalloweenBunnySpring.CID_741_Athena_Commando_F_HalloweenBunnySpring",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_740_Athena_Commando_F_CardboardCrew.CID_740_Athena_Commando_F_CardboardCrew",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_728_Athena_Commando_M_MinotaurLuck.CID_728_Athena_Commando_M_MinotaurLuck",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_722_Athena_Commando_M_TeriyakiFishAssassin.CID_722_Athena_Commando_M_TeriyakiFishAssassin",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_725_Athena_Commando_F_AgentX.CID_725_Athena_Commando_F_AgentX",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_715_Athena_Commando_F_TwinDark.CID_715_Athena_Commando_F_TwinDark",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_720_Athena_Commando_F_StreetFashionEmerald.CID_720_Athena_Commando_F_StreetFashionEmerald",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_714_Athena_Commando_M_AnarchyAcresFarmer.CID_714_Athena_Commando_M_AnarchyAcresFarmer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_674_Athena_Commando_F_HoodieBandit.CID_674_Athena_Commando_F_HoodieBandit",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_697_Athena_Commando_F_GraffitiFuture.CID_697_Athena_Commando_F_GraffitiFuture",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_688_Athena_Commando_F_AgentRogue.CID_688_Athena_Commando_F_AgentRogue",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_695_Athena_Commando_F_DesertOpsCamo.CID_695_Athena_Commando_F_DesertOpsCamo",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_691_Athena_Commando_F_TNTina.CID_691_Athena_Commando_F_TNTina",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_690_Athena_Commando_F_Photographer.CID_690_Athena_Commando_F_Photographer",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_699_Athena_Commando_F_BrokenHeart.CID_699_Athena_Commando_F_BrokenHeart",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_704_Athena_Commando_F_LollipopTrickster.CID_704_Athena_Commando_F_LollipopTrickster",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_625_Athena_Commando_F_PinkTrooper.CID_625_Athena_Commando_F_PinkTrooper",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_623_Athena_Commando_M_Frogman.CID_623_Athena_Commando_M_Frogman",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_683_Athena_Commando_F_TigerFashion.CID_683_Athena_Commando_F_TigerFashion",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_670_Athena_Commando_F_ArcticCamo.CID_670_Athena_Commando_F_ArcticCamo",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_673_Athena_Commando_F_ArcticCamo_Slate.CID_673_Athena_Commando_F_ArcticCamo_Slate",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_605_Athena_Commando_M_TourBus.CID_605_Athena_Commando_M_TourBus",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_577_Athena_Commando_F_CODSquadPlaid.CID_577_Athena_Commando_F_CODSquadPlaid",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_648_Athena_Commando_F_MsAlpine.CID_648_Athena_Commando_F_MsAlpine",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_650_Athena_Commando_F_HolidayPJ_B.CID_650_Athena_Commando_F_HolidayPJ_B",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_634_Athena_Commando_F_GalileoRocket_ARVEH.CID_634_Athena_Commando_F_GalileoRocket_ARVEH",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_616_Athena_Commando_F_CavalryBandit.CID_616_Athena_Commando_F_CavalryBandit",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_617_Athena_Commando_F_ForestQueen.CID_617_Athena_Commando_F_ForestQueen",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_614_Athena_Commando_M_MissingLink.CID_614_Athena_Commando_M_MissingLink",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_510_Athena_Commando_F_AngelEclipse.CID_510_Athena_Commando_F_AngelEclipse",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_574_Athena_Commando_F_CubeRockerPunk.CID_574_Athena_Commando_F_CubeRockerPunk",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_586_Athena_Commando_F_PunkDevil.CID_586_Athena_Commando_F_PunkDevil",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_575_Athena_Commando_F_BulletBlue.CID_575_Athena_Commando_F_BulletBlue",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_593_Athena_Commando_F_SoccerZombieA.CID_593_Athena_Commando_F_SoccerZombieA",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_598_Athena_Commando_M_Mastermind.CID_598_Athena_Commando_M_Mastermind",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_583_Athena_Commando_F_NoshHunter.CID_583_Athena_Commando_F_NoshHunter",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_578_Athena_Commando_F_Fisherman.CID_578_Athena_Commando_F_Fisherman",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_571_Athena_Commando_F_Sheath.CID_571_Athena_Commando_F_Sheath",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_546_Athena_Commando_F_TacticalRed.CID_546_Athena_Commando_F_TacticalRed",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_545_Athena_Commando_F_SushiNinja.CID_545_Athena_Commando_F_SushiNinja",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_523_Athena_Commando_F_Cupid.CID_523_Athena_Commando_F_Cupid",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_479_Athena_Commando_F_Davinci.CID_479_Athena_Commando_F_Davinci",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_482_Athena_Commando_F_PizzaPit.CID_482_Athena_Commando_F_PizzaPit",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_530_Athena_Commando_F_BlackMonday_1BV6J.CID_530_Athena_Commando_F_BlackMonday_1BV6J",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_524_Athena_Commando_F_FutureBikerWhite.CID_524_Athena_Commando_F_FutureBikerWhite",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_532_Athena_Commando_F_Punchy.CID_532_Athena_Commando_F_Punchy",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_511_Athena_Commando_M_CubePaintWildCard.CID_511_Athena_Commando_M_CubePaintWildCard",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_519_Athena_Commando_M_RaptorBlackOps.CID_519_Athena_Commando_M_RaptorBlackOps",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_514_Athena_Commando_F_ToxicKitty.CID_514_Athena_Commando_F_ToxicKitty",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_503_Athena_Commando_F_TacticalWoodlandFuture.CID_503_Athena_Commando_F_TacticalWoodlandFuture",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_480_Athena_Commando_F_Bubblegum.CID_480_Athena_Commando_F_Bubblegum",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_497_Athena_Commando_F_WildWest.CID_497_Athena_Commando_F_WildWest",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_483_Athena_Commando_F_GraffitiRemix.CID_483_Athena_Commando_F_GraffitiRemix",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_405_Athena_Commando_F_Masako.CID_405_Athena_Commando_F_Masako",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_028_Athena_Commando_F.CID_028_Athena_Commando_F",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_017_Athena_Commando_M.CID_017_Athena_Commando_M",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_029_Athena_Commando_F_Halloween.CID_029_Athena_Commando_F_Halloween",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_022_Athena_Commando_F.CID_022_Athena_Commando_F",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_030_Athena_Commando_M_Halloween.CID_030_Athena_Commando_M_Halloween",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_027_Athena_Commando_F.CID_027_Athena_Commando_F",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_024_Athena_Commando_F.CID_024_Athena_Commando_F",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_226_Athena_Commando_F_Octoberfest.CID_226_Athena_Commando_F_Octoberfest",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_278_Athena_Commando_M_Yeti.CID_278_Athena_Commando_M_Yeti",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_309_Athena_Commando_M_StreetGoth.CID_309_Athena_Commando_M_StreetGoth",
            L"/Game/Athena/Items/Cosmetics/Characters/CID_333_Athena_Commando_M_Squishy.CID_333_Athena_Commando_M_Squishy",
        };

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        if (!GameState->HasPlayerArray())
            return;

        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PlayerState = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
            if (!PlayerState || !PlayerState->HasbIsABot() || !PlayerState->bIsABot || NPCs::IsNPC(PlayerState))
                continue;

            if (!PlayerState->HasCharacterData())
                continue;

            auto* CharData = &PlayerState->CharacterData;
            if (!CharData)
                continue;

            auto** Parts = (UCustomCharacterPart**)((uint8_t*)CharData + 0x08);

            if (Parts[0] || Parts[1])
                continue;

            auto CID = FindObject<UAthenaCharacterItemDefinition>(DefaultSkins[rand() % DefaultSkins.size()].c_str());
            if (!CID)
            {
                static bool bReported = false;
                if (!bReported) { bReported = true; LogLine("[BotAI] Default CID asset NOT FOUND -- bots will be invisible\n"); }
                continue;
            }

            auto HeroType = CID->HeroDefinition;
            if (!HeroType || !HeroType->HasSpecializations() || HeroType->Specializations.Num() == 0)
                continue;

            auto SpecSoftPtr = HeroType->Specializations[0];
            auto Spec = (UFortHeroSpecialization*)SpecSoftPtr.Get();
            if (!Spec)
                continue;

            for (int j = 0; j < Spec->CharacterParts.Num() && j < 6; j++)
            {
                auto PartSoftPtr = Spec->CharacterParts[j];
                auto Part = (UCustomCharacterPart*)PartSoftPtr.Get();
                if (Part && (int)Part->CharacterPartType < 6)
                {
                    int slot = (int)Part->CharacterPartType;
                    Parts[slot] = Part;
                }
            }

            static UObject* KismetLibCDO = nullptr;
            static bool bKismetLooked = false;
            if (!bKismetLooked)
            {
                bKismetLooked = true;
                KismetLibCDO = (UObject*)FindObject<UObject>(L"/Script/FortniteGame.Default__FortKismetLibrary");
                LogLine("[BotAI] FortKismetLibrary CDO: %s\n", KismetLibCDO ? "found" : "not found");
            }
            if (KismetLibCDO)
            {
                static auto UpdateVisFn = KismetLibCDO->GetFunction("UpdatePlayerCustomCharacterPartsVisualization");
                if (UpdateVisFn)
                    KismetLibCDO->Call<void>(UpdateVisFn, PlayerState);
            }
            PlayerState->OnRep_CharacterData();

            static int dressed = 0;
            if (++dressed <= 3)
                LogLine("[BotAI] Dressed bot #%d via CharacterData path.\n", dressed);
        }
    }

    static std::map<void*, FVector> BotWanderGoals;

    static std::map<void*, FVector> BotAimError;
    static std::map<void*, int> BotAimErrorTick;

    static int GZoneOrdersIssued = 0;
    static int GZoneBotsInStorm = 0;
    static int GZoneBotsClosing = 0;
    static int GZoneBotsStuck = 0;

    static int GWanderUnstuck = 0;

    static void TopUpBotMagazine(void* PlayerStateKey)
    {
        if (!FConfiguration::bBotsNeverRunOutOfAmmo)
            return;

        auto InvIt = BotInventories.find(PlayerStateKey);
        if (InvIt == BotInventories.end() || !InvIt->second)
            return;

        auto WeaponIt = BotWeapons.find(PlayerStateKey);
        if (WeaponIt == BotWeapons.end() || !WeaponIt->second)
            return;

        auto ClipIt = BotWeaponClipSize.find(PlayerStateKey);

        int ClipSize = (ClipIt != BotWeaponClipSize.end() && ClipIt->second > 0) ? ClipIt->second : 30;

        auto Inventory = InvIt->second;
        if (!Inventory->HasInventory())
            return;

        for (int i = 0; i < Inventory->Inventory.ItemInstances.Num(); i++)
        {
            auto Item = Inventory->Inventory.ItemInstances[i];
            if (!Item || !Item->HasItemEntry())
                continue;

            auto& Entry = Item->ItemEntry;

            if (!FFortItemEntry::HasItemDefinition() || Entry.ItemDefinition != WeaponIt->second)
                continue;

            if (!FFortItemEntry::HasLoadedAmmo())
                return;

            int RefillBelow = ClipSize / 3;
            if (RefillBelow < 1)
                RefillBelow = 1;

            if (Entry.LoadedAmmo >= RefillBelow)
                return;

            Entry.LoadedAmmo = ClipSize;
            Inventory->Update(&Entry);
            GMagazinesRefilled++;
            return;
        }
    }

    static bool BotIsHoldingAWeapon(AFortPlayerPawnAthena* Pawn)
    {
        if (!Pawn || !Pawn->HasCurrentWeapon())
            return false;

        return Pawn->CurrentWeapon != nullptr;
    }

    static int32* WeaponAmmoCount(AActor* Weapon)
    {
        if (!Weapon)
            return nullptr;

        static int32 Offset = -2;

        if (Offset == -2)
        {
            Offset = (int32)Weapon->GetOffset("AmmoCount");
            LogLine("[RELOAD] The weapon's live round counter (AmmoCount) %s.",
                    Offset >= 0 ? "was found -- bots will reload" : "is NOT on this build's weapon class");
        }

        if (Offset < 0)
            return nullptr;

        return &GetFromOffset<int32>(Weapon, (uint32)Offset);
    }

    static void SetWeaponReloadingFlag(AActor* Weapon, bool bReloading)
    {
        if (!Weapon)
            return;

        static int32 Offset = -2;
        static uint8 Mask = 0;

        if (Offset == -2)
        {
            auto Prop = Weapon->GetProperty("bIsReloading", 0x20000);
            Offset = Prop ? (int32)GetFromOffset<uint32>(Prop, Offsets::Offset_Internal) : -1;
            Mask = Prop ? Prop->GetFieldMask() : 0;
        }

        if (Offset < 0 || Mask == 0)
            return;

        uint8& Byte = GetFromOffset<uint8>(Weapon, (uint32)Offset);
        Byte = bReloading ? (uint8)(Byte | Mask) : (uint8)(Byte & ~Mask);
    }

    static void FinishBotReload(AFortPlayerPawnAthena* Pawn, void* PlayerStateKey)
    {
        auto ClipIt = BotWeaponClipSize.find(PlayerStateKey);
        int ClipSize = (ClipIt != BotWeaponClipSize.end() && ClipIt->second > 0) ? ClipIt->second : 30;

        if (ClipSize < 4)
            ClipSize = 4;

        if (Pawn && Pawn->HasCurrentWeapon() && Pawn->CurrentWeapon)
        {
            auto Weapon = (AActor*)Pawn->CurrentWeapon;

            if (auto Ammo = WeaponAmmoCount(Weapon))
                *Ammo = ClipSize;

            SetWeaponReloadingFlag(Weapon, false);
        }

        TopUpBotMagazine(PlayerStateKey);
        GMagazinesRefilled++;
    }

    static bool BotWeaponIsEmpty(AFortPlayerPawnAthena* Pawn)
    {
        if (!Pawn || !Pawn->HasCurrentWeapon() || !Pawn->CurrentWeapon)
            return false;

        auto Ammo = WeaponAmmoCount((AActor*)Pawn->CurrentWeapon);

        return Ammo && *Ammo <= 0;
    }

    static int BotMagazineSize(void* PlayerStateKey)
    {
        auto ClipIt = BotWeaponClipSize.find(PlayerStateKey);
        int ClipSize = (ClipIt != BotWeaponClipSize.end() && ClipIt->second > 0) ? ClipIt->second : 30;

        if (ClipSize < 4)
            ClipSize = 4;

        return ClipSize;
    }

    static bool GAmmoCounterWorks = false;

    static bool BotNeedsToReload(AFortPlayerPawnAthena* Pawn, void* PlayerStateKey, FBotFireState& Fire)
    {
        int32* Ammo = nullptr;

        if (Pawn && Pawn->HasCurrentWeapon() && Pawn->CurrentWeapon)
            Ammo = WeaponAmmoCount((AActor*)Pawn->CurrentWeapon);

        if (Ammo)
        {
            if (!GAmmoCounterWorks && Fire.LastSeenAmmo >= 0 && *Ammo < Fire.LastSeenAmmo)
            {
                GAmmoCounterWorks = true;
                LogLine("[RELOAD] The weapon's round counter is live -- bots reload the moment the magazine runs out.");
            }

            Fire.LastSeenAmmo = *Ammo;

            if (GAmmoCounterWorks)
                return *Ammo <= 0;

            if (*Ammo <= 0)
                return true;
        }

        return Fire.RoundsSinceReload >= BotMagazineSize(PlayerStateKey);
    }

    class BAIPerceptionComponent : public UObject
    {
    public:
        UCLASS_COMMON_MEMBERS(BAIPerceptionComponent);

        DEFINE_FUNC(SetSenseEnabled, void);
        DEFINE_FUNC(ForgetAll, void);
    };

    static std::set<void*> BotSensesSilenced;
    static int GSensesSilencedBots = 0;
    static bool GSensesFaulted = false;

    static void SilenceSensesRaw(UObject* Perception, UClass** Classes, int Count)
    {
        auto Senses = (BAIPerceptionComponent*)Perception;

        for (int s = 0; s < Count; s++)
        {
            if (!Classes[s])
                continue;

            UClass* SenseClass = Classes[s];
            bool bEnable = false;
            Senses->SetSenseEnabled(SenseClass, bEnable);
        }

        Senses->ForgetAll();
    }

    static bool SilenceSensesGuarded(UObject* Perception, UClass** Classes, int Count)
    {
        __try
        {
            SilenceSensesRaw(Perception, Classes, Count);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            GSensesFaulted = true;
            return false;
        }
    }

    static void SilenceNativeSenses(::AAIController* AIController)
    {
        if (!AIController || GSensesFaulted || BotSensesSilenced.find((void*)AIController) != BotSensesSilenced.end())
            return;

        BotSensesSilenced.insert((void*)AIController);

        static int32 PerceptionOffset = -2;
        static int32 BlueprintPerceptionOffset = -2;

        if (PerceptionOffset == -2)
        {
            PerceptionOffset = (int32)AIController->GetOffset("PerceptionComponent");
            BlueprintPerceptionOffset = (int32)AIController->GetOffset("AIPerception");
        }

        UObject* Perception = nullptr;

        if (PerceptionOffset >= 0)
            Perception = GetFromOffset<UObject*>(AIController, (uint32)PerceptionOffset);

        if (!Perception && BlueprintPerceptionOffset >= 0)
            Perception = GetFromOffset<UObject*>(AIController, (uint32)BlueprintPerceptionOffset);

        if (!Perception)
        {
            static bool bSaid = false;

            if (!bSaid)
            {
                bSaid = true;
                LogLine("[SENSES] This bot controller has no built-in senses to switch off -- nothing to do.");
            }

            return;
        }

        static const char* SenseNames[] = { "AISense_Sight", "AISense_Hearing", "AthenaAISense_Hearing", "AISense_Damage",
                                            "AISense_Team", "AISense_Touch", "AISense_Prediction", "AISense_Blueprint" };
        static const int SenseCount = (int)(sizeof(SenseNames) / sizeof(SenseNames[0]));
        static UClass* SenseClasses[8] = {};
        static int SensesFound = 0;
        static bool bLookedUp = false;

        if (!bLookedUp)
        {
            bLookedUp = true;

            for (int s = 0; s < SenseCount && s < 8; s++)
            {
                SenseClasses[s] = const_cast<UClass*>(FindClass(SenseNames[s]));

                if (SenseClasses[s])
                    SensesFound++;
            }
        }

        if (!SilenceSensesGuarded(Perception, SenseClasses, SenseCount < 8 ? SenseCount : 8))
        {
            LogLine("[SENSES] Switching off the game's own built-in bot senses faulted on this build -- they are left alone "
                    "(the bot code still picks its own targets; the aim focus still keeps its bursts on them).");
            return;
        }

        GSensesSilencedBots++;

        if (GSensesSilencedBots == 1)
            LogLine("[SENSES] Switched off the game's own built-in bot senses (%d kinds found: sight, hearing, being shot...). "
                    "They fed Epic's own target picker, which kept turning bots to aim at whoever it picked -- only the "
                    "bot code's lock-on picks targets now.", SensesFound);
    }

    static void WatchBotTrigger(AFortPlayerPawnAthena* Pawn, AFortPlayerStateAthena* PlayerState, int TickNow)
    {
        if (!Pawn || !Pawn->HasCurrentWeapon() || !Pawn->CurrentWeapon)
            return;

        auto Weapon = (AActor*)Pawn->CurrentWeapon;

        int32* Ammo = WeaponAmmoCount(Weapon);
        if (!Ammo)
            return;

        const int Rounds = *Ammo;

        auto Seen = BotAmmoSeen.find((void*)Pawn);

        if (Seen != BotAmmoSeen.end() && Seen->second.first == (void*)Weapon && Rounds < Seen->second.second)
        {
            auto FireIt = BotFire.find((void*)Pawn);
            const bool bBursting = FireIt != BotFire.end() && FireIt->second.bFiring;

            auto LetGo = BotTriggerUpTick.find((void*)Pawn);
            const bool bJustLetGo = LetGo != BotTriggerUpTick.end() && (TickNow - LetGo->second) <= 15;

            if (bBursting || bJustLetGo)
            {
                GShotTicksOurs++;
            }
            else
            {
                GShotTicksStray++;

                Pawn->PawnStopFire(0);
                BotTriggerUpTick[(void*)Pawn] = TickNow;

                if (GShotTicksStray <= 10)
                    LogLine("[TRIGGER] '%s' fired its gun without the bot code pulling the trigger -- let go of it.",
                            SafeNameOf(PlayerState).c_str());
            }
        }

        BotAmmoSeen[(void*)Pawn] = { (void*)Weapon, Rounds };
    }

    static bool GFocusFaulted = false;
    static bool GAimReadFaulted = false;

    static void BotFocusRaw(::AAIController* AIController, int Mode, AActor* Focus, const FVector* Point)
    {
        if (Mode == 1)
        {
            AActor* NewFocus = Focus;
            AIController->K2_SetFocus(NewFocus);
        }
        else if (Mode == 2)
        {
            FVector FocalPoint = *Point;
            AIController->K2_SetFocalPoint(FocalPoint);
        }
        else
        {
            AIController->K2_ClearFocus();
        }
    }

    static void BotFocusGuarded(::AAIController* AIController, int Mode, AActor* Focus, const FVector* Point)
    {
        __try
        {
            BotFocusRaw(AIController, Mode, Focus, Point);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            GFocusFaulted = true;
        }
    }

    static bool BotReadAimRaw(::AAIController* AIController, double* OutYaw)
    {
        const FRotator Actual = AIController->GetControlRotation();
        *OutYaw = (double)Actual.Yaw;
        return true;
    }

    static bool BotReadAimGuarded(::AAIController* AIController, double* OutYaw)
    {
        __try
        {
            return BotReadAimRaw(AIController, OutYaw);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            GAimReadFaulted = true;
            return false;
        }
    }

    static bool GStopFaulted = false;

    static void BotStopWalkingRaw(::AAIController* AIController)
    {
        AIController->StopMovement();
    }

    static void BotStopWalkingGuarded(::AAIController* AIController)
    {
        __try
        {
            BotStopWalkingRaw(AIController);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            GStopFaulted = true;
        }
    }

    static void BotAimAt(::AAIController* AIController, AFortPlayerPawnAthena* OnTarget, const FVector& From,
                         double AimYaw, double AimPitch, double Distance)
    {
        if (!AIController || GFocusFaulted)
            return;

        static int Available = -1;

        if (Available == -1)
        {
            Available = (AIController->GetFunction("K2_SetFocus") && AIController->GetFunction("K2_SetFocalPoint") &&
                         AIController->GetFunction("K2_ClearFocus")) ? 1 : 0;

            LogLine("[AIM] The engine's aim focus %s.",
                    Available ? "is available -- a bot's whole burst goes where the bot code aims it"
                              : "is NOT on this build -- only the first bullet of a burst follows the bot code's aim");
        }

        if (Available != 1)
            return;

        if (OnTarget)
        {
            BotFocusGuarded(AIController, 1, (AActor*)OnTarget, nullptr);
        }
        else
        {
            const double R = 3.14159265358979323846 / 180.0;

            FVector Point{};
            Point.X = From.X + cos(AimPitch * R) * cos(AimYaw * R) * Distance;
            Point.Y = From.Y + cos(AimPitch * R) * sin(AimYaw * R) * Distance;
            Point.Z = From.Z + sin(AimPitch * R) * Distance;

            BotFocusGuarded(AIController, 2, nullptr, &Point);
        }

        if (GFocusFaulted)
        {
            LogLine("[AIM] The engine's aim focus faulted on this build -- switched off; only the first bullet of a burst "
                    "follows the bot code's aim from here on.");
            return;
        }

        BotHasFocus.insert((void*)AIController);
    }

    static void BotStopAiming(::AAIController* AIController)
    {
        if (!AIController)
            return;

        auto It = BotHasFocus.find((void*)AIController);
        if (It == BotHasFocus.end())
            return;

        BotHasFocus.erase(It);

        if (!GFocusFaulted)
            BotFocusGuarded(AIController, 0, nullptr, nullptr);
    }

    class BKismetSystemLibrary : public UObject
    {
    public:
        UCLASS_COMMON_MEMBERS(BKismetSystemLibrary);

        DEFINE_STATIC_FUNC(LineTraceSingle, bool);
    };

    struct FBotHit
    {
        bool bHit = false;
        AActor* Actor = nullptr;
    };

    static bool GTraceFaulted = false;

    static bool BotTraceAvailable()
    {
        static int Available = -1;

        if (Available == -1)
        {
            auto Library = BKismetSystemLibrary::GetDefaultObj();
            Available = (Library && Library->GetFunction("LineTraceSingle")) ? 1 : 0;

            LogLine("[EYES] The engine's line trace %s.",
                    Available ? "is available -- bots also check the ground is not in the way before they shoot"
                              : "is NOT on this build -- only the game's line-of-sight check decides what a bot can see");
        }

        return Available == 1 && !GTraceFaulted;
    }

    static bool BotTraceRaw(AActor* Self, const FVector& Start, const FVector& End, uint8 Channel, uint8* HitBuffer)
    {
        struct FColour
        {
            float R, G, B, A;
        };

        UObject* Context = (UObject*)Self;
        TArray<AActor*> Ignore{};
        bool bComplex = false;
        uint8 DrawDebug = 0;
        void* HitOut = (void*)HitBuffer;
        bool bIgnoreSelf = true;
        FColour TraceColour{ 1.f, 0.f, 0.f, 1.f };
        FColour HitColour{ 0.f, 1.f, 0.f, 1.f };
        float DrawTime = 0.f;

        return BKismetSystemLibrary::LineTraceSingle(Context, Start, End, Channel, bComplex, Ignore, DrawDebug,
                                                     HitOut, bIgnoreSelf, TraceColour, HitColour, DrawTime);
    }

    static bool BotTraceGuarded(AActor* Self, const FVector* Start, const FVector* End, uint8 Channel, uint8* HitBuffer)
    {
        __try
        {
            return BotTraceRaw(Self, *Start, *End, Channel, HitBuffer);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            GTraceFaulted = true;
            return false;
        }
    }

    static FBotHit BotTrace(AActor* Self, const FVector& Start, const FVector& End, uint8 Channel)
    {
        FBotHit Out{};

        if (!Self || !BotTraceAvailable())
            return Out;

        static int32 ActorOffset = -2;

        if (ActorOffset == -2)
        {
            auto HitStruct = FindStruct("HitResult");
            ActorOffset = HitStruct ? (int32)HitStruct->GetOffset("Actor") : -1;

            LogLine("[EYES] Line trace hit results: what was hit %s.", ActorOffset >= 0 ? "is readable" : "is NOT readable");
        }

        alignas(16) uint8 HitBuffer[0x400];
        memset(HitBuffer, 0, sizeof(HitBuffer));

        Out.bHit = BotTraceGuarded(Self, &Start, &End, Channel, HitBuffer);

        if (GTraceFaulted)
        {
            LogLine("[EYES] The engine's line trace faulted on this build -- switched off; the game's line-of-sight check "
                    "alone decides what a bot can see from here on.");
            return FBotHit{};
        }

        if (Out.bHit && ActorOffset >= 0 && ActorOffset < 0x3F0)
            Out.Actor = (AActor*)((FWeakObjectPtr*)(HitBuffer + ActorOffset))->Get();

        return Out;
    }

    static std::string BotObjectName(const UObject* Object)
    {
        if (!Object)
            return std::string("nothing");

        auto Name = Object->Name.ToString();
        return std::string(Name.c_str());
    }

    static std::string BotClassName(const UObject* Object)
    {
        if (!Object || !Object->Class)
            return std::string("?");

        auto Name = Object->Class->Name.ToString();
        return std::string(Name.c_str());
    }

    static bool BotGroundInTheWay(AFortPlayerPawnAthena* Me, const FVector& MyLoc, AFortPlayerPawnAthena* Them,
                                  const FVector& ThemLoc, std::string* WhatWasHit = nullptr)
    {
        if (!Me || !Them || !BotTraceAvailable())
            return false;

        FVector Eyes = MyLoc;
        Eyes.Z = MyLoc.Z + 60.0;

        FVector Chest = ThemLoc;
        Chest.Z = ThemLoc.Z + 30.0;

        const uint8 Channels[2] = { 1, 0 };

        for (int c = 0; c < 2; c++)
        {
            const FBotHit Hit = BotTrace((AActor*)Me, Eyes, Chest, Channels[c]);

            if (!Hit.bHit || !Hit.Actor || Hit.Actor == (AActor*)Them)
                continue;

            const std::string ClassName = BotClassName(Hit.Actor);

            if (ClassName.find("Landscape") != std::string::npos)
            {
                if (WhatWasHit)
                    *WhatWasHit = BotObjectName(Hit.Actor);

                return true;
            }
        }

        return false;
    }

    static std::map<void*, std::pair<int, bool>> BotGroundCheck;

    static float TimeAccum = 0.f;
    static float LastFillTime = 0.f;
    static bool bMovedToIsland = false;
    static float BusStartedTime = 0.f;

#include "BotBrain.inl"
#include "Effects.inl"
#include "Bosses.inl"
#include "Scan.inl"
#include "Powers.inl"
#include "Deaths.inl"
#include "Ranked.inl"
#include "Infinite.inl"
#include "Rules.inl"
#include "Shots.inl"
#include "Gorgers.inl"

    static void GameThreadTick_Inner();

    static int SehFaultCount = 0;
    static const char* TickStage = "start";

    void GameThreadTick()
    {
        FCrashReporter::Beat();
        FCrashReporter::EnterGuardedSection();

        __try
        {
            GameThreadTick_Inner();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            SehFaultCount++;
            if (SehFaultCount <= 20)
            {
                LogLine("[GUARD] Caught an access violation inside the bot tick (fault #%d). Server kept alive; "
                        "this tick was skipped. Repeated faults point at Epic's native AI running with "
                        "missing skillset data. It was at: %s.", SehFaultCount, TickStage);
            }
            if (SehFaultCount == 21)
                LogLine("[GUARD] Further faults will not be logged individually.");
        }

        FCrashReporter::LeaveGuardedSection();
    }

    static void GameThreadTick_Inner()
    {
        static bool bAnnounced = false;
        if (!bAnnounced)
        {
            bAnnounced = true;
            LogLine("[BotAI] Game-thread tick is running.\n");

            FindObject<UObject>(L"/Game/Athena/GameplayCueNotifies/GCN_Athena_OutsideSafeZoneDamage.GCN_Athena_OutsideSafeZoneDamage_C");
            FindObject<UObject>(L"/Game/Athena/GameplayCueNotifies/GCN_Athena_PetrolPickup_EnterWater.GCN_Athena_PetrolPickup_EnterWater_C");
            FindObject<UObject>(L"/Game/Athena/GameplayCueNotifies/GCN_Athena_PetrolPickup_HitWorld.GCN_Athena_PetrolPickup_HitWorld_C");
            LogLine("[BotAI] Preloaded storm-damage gameplay cue.\n");
        }

        TickStage = "clock and bosses";
        KeepTheClockHonest();

        SpawnBosses();

        if (FConfiguration::bDisableStormSurge)
        {
            auto SurgeWorld = UWorld::GetWorld();

            if (SurgeWorld && SurgeWorld->AuthorityGameMode)
            {
                auto SurgeMode = (AFortGameMode*)SurgeWorld->AuthorityGameMode;

                static int Reported = 0;
                static bool bFoundAny = false;

                if (SurgeMode->HasbDisableStormCapSystem() && !SurgeMode->bDisableStormCapSystem)
                {
                    SurgeMode->bDisableStormCapSystem = true;
                    bFoundAny = true;
                }

                if (SurgeMode->HasbStormCapSystemEnabled() && SurgeMode->bStormCapSystemEnabled)
                {
                    SurgeMode->bStormCapSystemEnabled = false;
                    bFoundAny = true;
                }

                if (SurgeMode->HasPlaylistSupportsStormCapSystem() && SurgeMode->PlaylistSupportsStormCapSystem)
                {
                    SurgeMode->PlaylistSupportsStormCapSystem = false;
                    bFoundAny = true;
                }

                if (SurgeWorld->GameState)
                {
                    auto SurgeState = (AFortGameStateAthena*)SurgeWorld->GameState;
                    if (SurgeState->HasStormCapState() && SurgeState->StormCapState != 0)
                    {
                        uint8 Off = 0;
                        SurgeState->StormCapState = Off;
                        bFoundAny = true;
                    }
                }

                if (bFoundAny && ++Reported == 1)
                    LogLine("[SURGE] Storm surge turned off (Epic calls it the Storm Cap system). It will be held off for the whole match.");
            }
        }

        if (FConfiguration::AutoFillTargetPlayerCount <= 0)
            return;

        auto World = UWorld::GetWorld();
        if (!World || !World->GameState || !World->AuthorityGameMode)
            return;

        auto GameState = (AFortGameStateAthena*)World->GameState;
        auto GameMode = (AFortGameMode*)World->AuthorityGameMode;
        if (!GameState->HasPlayerArray() || !GameMode->HasAlivePlayers())
            return;

        float Now = (float)UGameplayStatics::GetTimeSeconds(World);

        GStormTick++;
        TickStage = "storm";

        PlaceDump::EnsureLoaded();
        PlaceDump::ReportOnce();
        PlaceDump::AnnounceHotkey();
        PlaceDump::RecordTick();

        if (!FConfiguration::bDisableStorm)
        {
            SilenceDistantStorm();
            EnsureStormTimingData(GameState);
            ApplyCustomZoneTimings(GameMode);
            LogStormState(GameMode, GameState);

            WipeTheSlateAtBusTime(GameState);

            TrackEveryBotAlive(GameState, GStormTick);

            ApplyStormDamage(GameMode, GameState, GStormTick);
        }

        if (FConfiguration::bDisableStorm)
        {
            float FarFutureTime = Now + 999999999.f;

            if (GameState->HasSafeZonesStartTime())
                GameState->SafeZonesStartTime = Now + 60.f;

            if (GameMode->HasSafeZonePhase())
                GameMode->SafeZonePhase = 0;

            if (GameMode->HasbSafeZonePaused())
                GameMode->bSafeZonePaused = true;
            if (GameMode->HasbSafeZoneActive())
                GameMode->bSafeZoneActive = false;

            if (GameMode->SafeZoneIndicator)
            {
                auto Ind = GameMode->SafeZoneIndicator;

                if (Ind->HasSafeZoneStartShrinkTime())
                    Ind->SafeZoneStartShrinkTime = FarFutureTime;
                if (Ind->HasSafeZoneFinishShrinkTime())
                    Ind->SafeZoneFinishShrinkTime = FarFutureTime;
                if (Ind->HasCurrentPhase())
                    Ind->CurrentPhase = 0;

                if (Ind->HasNextRadius())
                    Ind->NextRadius = 1000000.f;
                if (Ind->HasNextNextRadius())
                    Ind->NextNextRadius = 1000000.f;
                if (Ind->HasPreviousRadius())
                    Ind->PreviousRadius = 1000000.f;
                if (Ind->HasLastRadius())
                    Ind->LastRadius = 1000000.f;
            }

            static bool bAnnouncedStormOff = false;
            if (!bAnnouncedStormOff)
            {
                bAnnouncedStormOff = true;
                LogLine("[STORM] Freeze active. SafeZonesStartTime=%s SafeZonePhase=%s Paused=%s Active=%s Indicator=%s",
                        GameState->HasSafeZonesStartTime() ? "pinned" : "PROPERTY MISSING",
                        GameMode->HasSafeZonePhase()       ? "pinned" : "PROPERTY MISSING",
                        GameMode->HasbSafeZonePaused()     ? "set"    : "PROPERTY MISSING",
                        GameMode->HasbSafeZoneActive()     ? "set"    : "PROPERTY MISSING",
                        GameMode->SafeZoneIndicator        ? "present": "null (warmup)");
            }
        }
        else if (GameMode->SafeZoneIndicator)
        {
            auto Ind = GameMode->SafeZoneIndicator;

            static int LastStormPhaseSeen = -1;

            if (GameMode->HasSafeZonePhase() && Ind->HasSafeZoneStartShrinkTime() && Ind->HasSafeZoneFinishShrinkTime())
            {
                const int StormPhaseNow = (int)GameMode->SafeZonePhase;

                if (StormPhaseNow != LastStormPhaseSeen)
                {
                    LastStormPhaseSeen = StormPhaseNow;

                    const bool bDegenerate = !((float)Ind->SafeZoneFinishShrinkTime > Now + 1.f);

                    if (bDegenerate)
                    {
                        const float RescueWait = 30.f;
                        const float RescueShrink = 20.f;

                        Ind->SafeZoneStartShrinkTime = Now + RescueWait;
                        Ind->SafeZoneFinishShrinkTime = Now + RescueWait + RescueShrink;

                        printf("[Storm] Phase %d arrived with a schedule that had already expired -- given %.0fs hold and %.0fs close so the storm cannot run away.\n",
                               StormPhaseNow, RescueWait, RescueShrink);
                        fflush(stdout);
                    }
                    else if (FConfiguration::bStormLog)
                    {
                        printf("[Storm] Tick check on phase %d: schedule looks fine -- starts closing in %.1fs, done in %.1fs. Left alone.\n",
                               StormPhaseNow,
                               (float)Ind->SafeZoneStartShrinkTime - Now,
                               (float)Ind->SafeZoneFinishShrinkTime - Now);
                        fflush(stdout);
                    }
                }
            }
        }

        {
            static bool bAnnouncedWaiting = false;
            int humanCount = 0;
            for (int i = 0; i < GameState->PlayerArray.Num(); i++)
            {
                auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
                if (PS && !(PS->HasbIsABot() && PS->bIsABot))
                    humanCount++;
            }

            if (humanCount == 0 && !bBusDeparted)
            {
                if (!bAnnouncedWaiting)
                {
                    bAnnouncedWaiting = true;
                    LogLine("Waiting for a player to join before spawning bots...");
                }
                return;
            }
        }

        if (!bBusDeparted && bBotSpawningPaused)
        {
            static bool bSaidPaused = false;
            static int LastSeenCount = -1;

            const int WaitingCount = GameMode->AlivePlayers.Num();

            if (!bSaidPaused || WaitingCount != LastSeenCount)
            {
                bSaidPaused = true;
                LastSeenCount = WaitingCount;
                LogLine("[BotAI] Bot spawning is paused -- %d player(s) in the lobby, waiting for \"cheat resume bot spawn\".",
                        WaitingCount);
            }

            BusCountdownStart = -1.f;
            LastBusSecondAnnounced = -1;
        }
        else if (!bBusDeparted)
        {
            int currentCount = GameMode->AlivePlayers.Num();

            if (currentCount >= FConfiguration::AutoFillTargetPlayerCount)
            {
                if (BusCountdownStart < 0.f)
                {
                    BusCountdownStart = Now;
                    LogLine("[BotAI] Lobby full (%d players). Bus starting in 10 seconds...", currentCount);
                    ServerConsole::Say("Player count reached %d! Starting bus...", currentCount);

                    if (GameState->HasWarmupCountdownStartTime())
                        GameState->WarmupCountdownStartTime = Now;
                    if (GameState->HasWarmupCountdownEndTime())
                        GameState->WarmupCountdownEndTime = Now + 10.f;

                    if (GameMode->HasWarmupCountdownDuration())
                        GameMode->WarmupCountdownDuration = 10.f;
                    if (GameMode->HasWarmupEarlyCountdownDuration())
                        GameMode->WarmupEarlyCountdownDuration = 10.f;

                    LogLine("[BotAI] HUD countdown set (WarmupCountdownEndTime = now + 10s).");
                }

                float remaining = 10.f - (Now - BusCountdownStart);

                int secsLeft = (int)ceil(remaining);
                if (secsLeft != LastBusSecondAnnounced && secsLeft >= 1 && secsLeft <= 10)
                {
                    LastBusSecondAnnounced = secsLeft;
                    LogLine("[BotAI] Bus starting in %d...", secsLeft);
                }

                if (remaining <= 0.f)
                {
                    LogLine("[BotAI] Bus launching now.");
                    ClearBusForLaunch("the lobby filled up and the countdown finished");
                    UKismetSystemLibrary::ExecuteConsoleCommand(World, FString(L"startaircraft"), nullptr);
                    bBusDeparted = true;
                    BusStartedTime = Now;
                }
            }
            else if ((Now - LastFillTime) >= (float)FConfiguration::AutoFillIntervalSeconds)
            {
                LastFillTime = Now;
                int remaining = FConfiguration::AutoFillTargetPlayerCount - currentCount;
                int batch = remaining < FConfiguration::AutoFillBatchSize ? remaining : FConfiguration::AutoFillBatchSize;
                SpawnBots(FVector(0, 0, 0), batch);
                LogLine("[BotAI] AutoFill: %d/%d players.\n", currentCount, FConfiguration::AutoFillTargetPlayerCount);
            }
        }

        int BotsInLobby = 0;
        for (int i = 0; i < GameState->PlayerArray.Num(); i++)
        {
            auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];

            if (PS && PS->HasbIsABot() && PS->bIsABot && !NPCs::IsNPC(PS))
                BotsInLobby++;
        }

        const bool bEveryBotThanked = (BotsInLobby > 0) && ((int)ThankedBots.size() >= BotsInLobby);
        const bool bWaitedLongEnough = bBusDeparted && (Now - BusStartedTime) >= (FConfiguration::bLateGame ? 1.f : 12.f);

        if (bBusDeparted && !bMovedToIsland && !bEveryBotThanked && bWaitedLongEnough)
        {
            static bool bSaidSo = false;
            if (!bSaidSo)
            {
                bSaidSo = true;
                LogLine("[BotAI] %d of %d bot(s) thanked the driver before the drop -- going anyway so nobody is left on the bus.",
                        (int)ThankedBots.size(), BotsInLobby);
            }
        }

        const bool bThanksDone = bEveryBotThanked || bWaitedLongEnough;

        if (bBusDeparted && !bMovedToIsland && bThanksDone)
        {
            if (MoveSomeBotsToIsland(4))
            {
                bMovedToIsland = true;
                LogLine("[BotAI] Finished moving bots onto the map.\n");
            }
        }

        {
            static int lastLoggedPhase = -999;
            if (GameMode->HasSafeZonePhase())
            {
                int phase = GameMode->SafeZonePhase;
                if (phase != lastLoggedPhase)
                {
                    lastLoggedPhase = phase;
                    LogLine("[BotAI] === STORM PHASE -> %d | AlivePlayers=%d PlayerArray=%d PlayersLeft=%d eliminated=%zu ===\n",
                           phase,
                           GameMode->AlivePlayers.Num(),
                           GameState->PlayerArray.Num(),
                           GameState->HasPlayersLeft() ? (int)GameState->PlayersLeft : -1,
                           EliminatedBots.size());
                }
            }
        }

        HoldTheStorm(GameMode, Now);
        ReleaseTheStorm(GameMode, Now);

        ApplyWeaponHotfixes();
        DropEmptyGrapplers(GameState, GStormTick);

        ClaimServerOwner(GameState);

        LogHudState();
        UpdateHudCounts();

        TrackBotDamage();
        RemoveDeadBots();

        CheckForVictory();
        ApplyDamageProtection();
        RegisterBotsAsAlive();
        AssignBotTeams();
        TickStage = "GiveBotPickaxes";
        GiveBotPickaxes();
        TickStage = "GiveBotLoadouts";
        if (FConfiguration::bGiveStartingLoadout)
            GiveBotLoadouts();
        TickStage = "ThankAllBots";
        ThankAllBots();
        TickStage = "RenameUnnamedBots";
        RenameUnnamedBots();
        TickStage = "DressUndressedBots";
        DressUndressedBots();
        TickStage = "TickMovement";
        TickMovement(World, GameState, GameMode);
        TickStage = "TickParachutes";
        TickParachutes(World);
        TickStage = "TickLandings";
        TickLandings(World);
        TickStage = "TickPowers";
        TickPowers(World);
        TickStage = "TickScans";
        TickScans(World);
        TickStage = "TickGorgers";
        TickGorgers(World, (float)UGameplayStatics::GetTimeSeconds(World));
        TickStage = "TickRanked";
        TickRanked(GameState);
        TickStage = "WatchDeaths";
        WatchDeaths(GameState, (float)UGameplayStatics::GetTimeSeconds(World));
        TickStage = "TickInfinite";
        TickInfinite(World, GameMode, GameState, Now);
        TickStage = "WatchBullets";
        WatchBullets();
        TickStage = "TickRules";
        TickRulesGuarded(GameState, (float)UGameplayStatics::GetTimeSeconds(World));
    }
}
