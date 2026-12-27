#pragma once
#include "../../pch.h"
#include "../../FortniteGame/Public/BuildingSMActor.h"
#include "../../FortniteGame/Public/FortInventory.h"

struct FLateGameItem
{
    uint32 Count;
    const UFortItemDefinition* Item;
};

enum class EArm : uint8 { None, Shotgun, Assault, Sniper, SMG, Pistol, Special };

enum class EAmmoType : uint8
{
    Assault = 0,
    Shotgun = 1,
    Submachine = 2,
    Rocket = 3,
    Sniper = 4
};

class LateGame
{
public:
    static FLateGameItem GetShotgun();
    static FLateGameItem GetAssaultRifle();
    static FLateGameItem GetUtility();
    static FLateGameItem GetHeal(void* Who = nullptr);

    static FLateGameItem Draw(EArm Kind, void* Who, bool bBot);
    static FLateGameItem DrawThird(void* Who, bool bBot);
    static bool ReplaceLoot(const UFortItemDefinition*& Def);
    static FLateGameItem DrawLong(void* Who, bool bBot, const UFortItemDefinition* Not = nullptr);
    static std::vector<FLateGameItem> Movers(bool bBot, int HowMany);
    static const UFortItemDefinition* CrashPad();
    static const UFortItemDefinition* ImpulseGrenade();
    static const UFortItemDefinition* ShockwaveGrenade();
    static const UFortItemDefinition* AnyMover();
    static bool KillsInOne(const UFortItemDefinition* Def);
    static const UFortItemDefinition* GrapplerGun();
    static EArm KindOf(const UFortItemDefinition* Def);
    static const UFortItemDefinition* AmmoOf(const UFortItemDefinition* Def);

    static const UFortItemDefinition* GetAmmo(EAmmoType);
    static const UFortItemDefinition* GetResource(EFortResourceType);
};
