static void (*PawnHitOG)(UObject* Context, FFrame& Stack, void* Ret) = nullptr;

static bool PawnHitGuarded(UObject* Context, FFrame& Stack, void* Ret)
{
    bool bOk = true;
    FCrashReporter::EnterGuardedSection();
    __try
    {
        PawnHitOG(Context, Stack, Ret);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    FCrashReporter::LeaveGuardedSection();
    return bOk;
}

static UObject* CallForObject(UObject* From, const char* Name)
{
    auto Fn = From ? From->GetFunction(Name) : nullptr;
    return Fn ? From->Call<UObject*>(Fn) : nullptr;
}

static void FinishTheShot(UObject* Bullet, AActor* Hit, bool bHead)
{
    auto Shooter = (AFortPlayerControllerAthena*)CallForObject(Bullet, "GetOwnerPlayerController");
    auto Gun = CallForObject(Bullet, "GetOwnerWeapon");
    const FAgent* A = AgentOf(Shooter ? (void*)Shooter->Pawn : nullptr);
    for (UObject* From : { Bullet, Gun })
        for (const char* Field : { "Instigator", "Owner" })
        {
            const uint32 At = !A && From ? From->GetOffset(Field) : (uint32)-1;
            if (At != (uint32)-1)
                A = AgentOf(GetFromOffset<void*>(From, At));
        }
    const FAgent* T = AgentOf((void*)Hit);
    auto Weapon = Gun ? Gun->Cast<AFortWeapon>() : nullptr;
    const UFortItemDefinition* Def = Weapon && Weapon->HasWeaponData() ? (const UFortItemDefinition*)Weapon->WeaponData : nullptr;
    auto GunDef = Def ? Def->Cast<UFortWeaponItemDefinition>() : nullptr;
    auto Numbers = GunDef ? AFortInventory::GetStats(GunDef) : nullptr;
    float Damage = Numbers && Numbers->HasDmgPB() ? Numbers->DmgPB : 0.f;
    if (bHead && Numbers && Numbers->HasDiceCritDamageMultiplier() && Numbers->DiceCritDamageMultiplier > 1.f)
        Damage *= Numbers->DiceCritDamageMultiplier;
    const bool bCounts = A && T && A != T && WouldHurt(*A, *T) && T->Pawn->GetHealth() > 0.f && Damage > 0.f;
    static int Said = 0;
    if (++Said <= 30)
        LogLine("[Shots] The game made a mistake with a bullet (%s) of '%s' (%s) in %s of '%s': %.0f damage %s.", BotObjectName((const UObject*)Bullet->Class).c_str(),
                A ? SafeNameOf(A->PS).c_str() : "?", Def ? BotObjectName((const UObject*)Def).c_str() : "?", bHead ? "the head" : "the body", T ? SafeNameOf(T->PS).c_str() : "?", Damage,
                bCounts ? "given here" : "not given");
    if (bCounts)
    {
        const FAgent From = *A, To = *T;
        TakeHealth(From, To, Damage);
    }
}

static void PawnHit(UObject* Context, FFrame& Stack, void* Ret)
{
    static int Dropped = 0;
    if (!bBusDeparted)
    {
        if (++Dropped <= 3)
            LogLine("[Shots] A bullet has hit somebody in the lobby: it does nothing.");
        return;
    }
    AActor* Hit = nullptr;
    bool bHead = false;
    static auto Struct = FindStruct("HitResult");
    static const uint32 ActorAt = Struct ? Struct->GetOffset("Actor") : (uint32)-1, BoneAt = Struct ? Struct->GetOffset("BoneName") : (uint32)-1;
    if (Stack.Locals && ActorAt != (uint32)-1)
        Hit = ((TWeakObjectPtr<AActor>*)(Stack.Locals + ActorAt))->Get();
    if (Stack.Locals && BoneAt != (uint32)-1)
    {
        const auto Wide = ((FName*)(Stack.Locals + BoneAt))->ToString();
        const std::string Bone(Wide.begin(), Wide.end());
        bHead = Bone.find("head") != std::string::npos || Bone.find("Head") != std::string::npos;
    }
    if (!PawnHitGuarded(Context, Stack, Ret))
        FinishTheShot(Context, Hit, bHead);
}

static void WatchBullets()
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    auto Class = FindClass("FortProjectileAthena");
    auto Def = Class ? Class->GetDefaultObj() : nullptr;
    auto Fn = Def ? Def->GetFunction("ServerNotifyPawnHit") : nullptr;
    if (Fn)
        Hooking::ExecHook(Fn, PawnHit, PawnHitOG);
    LogLine("[Shots] The bullets of the snipers are %s.", Fn ? "watched" : "NOT watched: no such function on this build");
}
