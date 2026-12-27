static UObject* FieldObject(UObject* O, const char* Name)
{
    const uint32 Off = O->GetOffset(Name);
    return Off == (uint32)-1 ? nullptr : *(UObject**)(__int64(O) + Off);
}

static uint8* FieldFlag(UObject* O, const char* Name)
{
    const uint32 Off = O->GetOffset(Name);
    return Off == (uint32)-1 ? nullptr : (uint8*)(__int64(O) + Off);
}

static const std::string& NameOnce(const UObject* O)
{
    static std::map<const void*, std::string> Known;
    auto It = Known.find((const void*)O);
    if (It == Known.end())
        It = Known.emplace((const void*)O, BotObjectName(O)).first;
    return It->second;
}

static UAbilitySystemComponent* AbilitiesOf(AFortPlayerStateAthena* PS)
{
    return PS && PS->HasAbilitySystemComponent() ? PS->AbilitySystemComponent : nullptr;
}

static bool StandsOnSomething(AFortPlayerPawnAthena* Pawn)
{
    double Z = 0.0;
    return GroundBelow((AActor*)Pawn, ToV(Pawn->K2_GetActorLocation()), 260.0, Z);
}

static void EffectsOf(UAbilitySystemComponent* Abilities, std::vector<UObject*>& Out)
{
    Out.clear();
    if (!Abilities || !Abilities->HasActiveGameplayEffects())
        return;
    auto& List = Abilities->ActiveGameplayEffects.GameplayEffects_Internal;
    for (int i = 0; i < List.Num() && List.GetData(); i++)
        if (auto Def = (UObject*)List.Get(i, FActiveGameplayEffect::Size()).Spec.Def)
            Out.push_back(Def);
}

static bool RemoveEffect(UAbilitySystemComponent* Abilities, UObject* Def)
{
    auto Fn = Abilities && Def ? Abilities->GetFunction("RemoveActiveGameplayEffectBySourceEffect") : nullptr;
    if (!Fn)
        return false;
    Abilities->Call<void>(Fn, (UClass*)Def->Class, (UObject*)nullptr, (int32)-1);
    return true;
}

static int RemoveEffectsNamed(UAbilitySystemComponent* Abilities, const char* Text)
{
    std::vector<UObject*> Defs;
    EffectsOf(Abilities, Defs);
    std::set<UObject*> Found;
    for (auto Def : Defs)
        if (NameOnce(Def).find(Text) != std::string::npos)
            Found.insert(Def);
    for (auto Def : Found)
        RemoveEffect(Abilities, Def);
    return (int)Found.size();
}

struct FAbilitySpecFields { int32 Private = -1, Shared = -1, Count = -1; };

static const FAbilitySpecFields& SpecFields()
{
    static FAbilitySpecFields F;
    static bool bDone = false;
    if (!bDone)
    {
        bDone = true;
        if (auto Struct = FindStruct("GameplayAbilitySpec"))
        {
            F.Private = (int32)Struct->GetOffset("NonReplicatedInstances");
            F.Shared = (int32)Struct->GetOffset("ReplicatedInstances");
            F.Count = (int32)Struct->GetOffset("ActiveCount");
        }
        LogLine("[Power] Ability instances %s, active count %s.", F.Private >= 0 || F.Shared >= 0 ? "ok" : "MISSING", F.Count >= 0 ? "ok" : "MISSING");
    }
    return F;
}

static UObject* InstanceOf(const FGameplayAbilitySpec& Spec)
{
    for (int32 Off : { SpecFields().Shared, SpecFields().Private })
    {
        if (Off < 0)
            continue;
        auto& List = *(TArray<UObject*>*)(__int64(&Spec) + Off);
        if (List.Num() > 0 && List.GetData())
            return List[List.Num() - 1];
    }
    return nullptr;
}

static bool IsRunning(const FGameplayAbilitySpec& Spec)
{
    return SpecFields().Count >= 0 && *(uint8*)(__int64(&Spec) + SpecFields().Count) > 0;
}

static bool IsKnocked(AFortPlayerPawnAthena* Pawn)
{
    static UFunction* Fn = nullptr;
    if (!Fn)
        Fn = Pawn->GetFunction("IsDBNO");
    return Fn && Pawn->IsDBNO();
}

static bool IsDeadNow(AFortPlayerPawnAthena* Pawn)
{
    auto Fn = Pawn->GetFunction("IsDead");
    return Fn && Pawn->Call<bool>(Fn);
}

class KFortPawn : public UObject
{
public:
    UCLASS_COMMON_MEMBERS(KFortPawn);

    DEFINE_BITFIELD_PROP(bIsDBNO);
    DEFINE_FUNC(OnRep_IsDBNO, void);
};

static bool GetUpAgain(AFortPlayerPawnAthena* Pawn, float Health)
{
    if (!Pawn)
        return false;
    auto PS = Pawn->HasPlayerState() ? (AFortPlayerStateAthena*)Pawn->PlayerState : nullptr;
    auto Abilities = AbilitiesOf(PS);
    int Ended = 0, Effects = 0;
    if (Abilities)
    {
        std::vector<UObject*> Running;
        auto& Specs = Abilities->ActivatableAbilities.Items;
        for (int i = 0; i < Specs.Num(); i++)
        {
            auto& Spec = Specs.Get(i, FGameplayAbilitySpec::Size());
            if (!Spec.Ability || !IsRunning(Spec))
                continue;
            const std::string& N = NameOnce((const UObject*)Spec.Ability);
            if (N.find("DBNO") == std::string::npos || N.find("Revive") != std::string::npos)
                continue;
            if (auto Instance = InstanceOf(Spec))
                Running.push_back(Instance);
        }
        for (auto Ability : Running)
        {
            InvokeNoArgs(Ability, "K2_EndAbility");
            Ended++;
        }
        Effects = RemoveEffectsNamed(Abilities, "DBNO");
    }

    auto State = (KFortPawn*)Pawn;
    if (State->HasbIsDBNO())
    {
        State->SetbIsDBNO(false);
        State->OnRep_IsDBNO();
    }
    float H = Health;
    Pawn->SetHealth(H);
    if (Pawn->HasCharacterMovement() && Pawn->CharacterMovement && Pawn->CharacterMovement->HasMovementMode())
    {
        uint8 Walking = 1, Custom = 0;
        Pawn->CharacterMovement->SetMovementMode(Walking, Custom);
    }
    if (auto Fn = Pawn->GetFunction("UnCrouch"))
        Pawn->Call<void>(Fn, false);
    Pawn->ForceNetUpdate();

    const bool bUp = !IsKnocked(Pawn);
    static int Said = 0;
    if (++Said <= 40)
        LogLine("[KO] '%s' %s: %d ability(ies) ended, %d effect(s) removed, health %.0f.", PS ? SafeNameOf(PS).c_str() : "?", bUp ? "is up again" : "is STILL on the ground", Ended, Effects,
                Pawn->GetHealth());
    return bUp;
}

static bool GetUpAgainGuarded(AFortPlayerPawnAthena* Pawn, float Health)
{
    __try
    {
        return GetUpAgain(Pawn, Health);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

void ReviveKnockedPawn(AFortPlayerPawnAthena* Pawn)
{
    if (Pawn && IsKnocked(Pawn))
        GetUpAgainGuarded(Pawn, FConfiguration::RevivedHealth);
}
