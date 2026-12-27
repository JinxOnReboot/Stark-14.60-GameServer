enum { Power_None, Power_Ball, Power_Dash, Power_Cannon, Power_Other };

struct FPower { int Kind = Power_None; UObject* Ability = nullptr; bool bActive = false, bHeld = false; };

static int PowerKind(const UObject* Ability)
{
    static std::map<const void*, int> Known;
    auto It = Known.find((const void*)Ability);
    if (It == Known.end())
    {
        const std::string& N = NameOnce(Ability);
        int Kind = Power_None;
        if (N.find("GA_HighTower_Date_BallLightning") != std::string::npos)
            Kind = Power_Ball;
        else if (N.find("Claws_AirHit_Move") != std::string::npos)
            Kind = Power_Dash;
        else if (N.find("GA_HighTower_Tomato_RepulsorCannon") != std::string::npos && N.find("KnockBack") == std::string::npos)
            Kind = Power_Cannon;
        else if (N.find("GA_") != std::string::npos)
            for (auto Hero : { "_Vertigo_", "_Tapas_", "_Squash_", "_Soy_", "_Plum_", "_HoneyDew_", "_Grape_" })
                if (N.find(Hero) != std::string::npos)
                    Kind = Power_Other;
        if (Kind)
            LogLine("[Power] Watching '%s'.", N.c_str());
        It = Known.emplace((const void*)Ability, Kind).first;
    }
    return It->second;
}

static std::map<void*, float> OtherUntil;
static void ListenForDash(UObject* Ability);

static void FindPowers(const FAgent& A, std::vector<FPower>& Out)
{
    auto Abilities = AbilitiesOf(A.PS);
    if (!Abilities)
        return;
    auto& Specs = Abilities->ActivatableAbilities.Items;
    for (int i = 0; i < Specs.Num(); i++)
    {
        auto& Spec = Specs.Get(i, FGameplayAbilitySpec::Size());
        const int Kind = Spec.Ability ? PowerKind((const UObject*)Spec.Ability) : Power_None;
        if (!Kind)
            continue;
        if (Kind == Power_Dash)
            ListenForDash((UObject*)Spec.Ability);
        FPower P;
        P.Kind = Kind;
        P.bActive = IsRunning(Spec);
        P.Ability = InstanceOf(Spec);
        static const auto Button = FindStruct("GameplayAbilitySpec") ? FindStruct("GameplayAbilitySpec")->GetProperty("InputPressed") : nullptr;
        static const uint32 ButtonAt = Button ? FindStruct("GameplayAbilitySpec")->GetOffset("InputPressed") : 0;
        P.bHeld = Button && (*(uint8*)(__int64(&Spec) + ButtonAt) & Button->GetFieldMask());
        if (P.Ability)
            Out.push_back(P);
    }
}

static bool HoldsThe(const FAgent& A, const char* Text)
{
    auto Held = A.Pawn->HasCurrentWeapon() ? (AFortWeapon*)A.Pawn->CurrentWeapon : nullptr;
    return Held && Held->HasWeaponData() && Held->WeaponData && BotObjectName((const UObject*)Held->WeaponData).find(Text) != std::string::npos;
}

struct FBallWatch { bool bActive = false; int Stage = 0; float Since = 0.f, ThrownAt = 0.f, EndAt = 0.f; UObject* LastBall = nullptr; bool bHelped = false; float ReleasedAt = 0.f; };
static std::map<void*, FBallWatch> BallWatches;

static void SpawnBall(const FAgent& A, UObject* Ability, FBallWatch& W, const char* Why)
{
    W.Stage = 2;
    if (auto Commit = Ability->GetFunction("K2_CommitAbility"))
        Ability->Call<bool>(Commit);
    alignas(16) uint8 Params[0x100] = {};
    if (auto Fn = Ability->GetFunction("PowerSpawnProjectile"))
        Ability->ProcessEvent(Fn, Params);
    auto Ball = FieldObject(Ability, "LastProjectileSpawned");
    static int Said = 0;
    if (++Said <= 30)
        LogLine("[Power] '%s': the big ball was %s here (%s).", SafeNameOf(A.PS).c_str(), Ball && Ball != W.LastBall ? "launched" : "NOT created", Why);
}

static void WatchBall(const FAgent& A, const FPower& P, float Now)
{
    auto& W = BallWatches[(void*)P.Ability];
    auto Released = FieldFlag(P.Ability, "InputReleased"), Allowed = FieldFlag(P.Ability, "FiringAllowed");
    auto Ball = FieldObject(P.Ability, "LastProjectileSpawned");

    if (P.bActive && !W.bActive)
    {
        W = FBallWatch{};
        W.bActive = true;
        W.Stage = 1;
        W.Since = Now;
        W.LastBall = Ball;
        if (A.bHuman && Released && Allowed)
        {
            if (auto MinHold = (float*)FieldFlag(P.Ability, "MinHoldTime"))
                *MinHold = FConfiguration::DoomBallMinHold;
            const bool bAlready = *Released != 0;
            *Allowed = 1;
            if (bAlready)
            {
                W.ReleasedAt = W.ThrownAt = Now;
                InvokeNoArgs(P.Ability, "MulticastThrow");
            }
        }
        return;
    }
    if (!W.bActive)
        return;
    if (Released && *Released && W.ReleasedAt <= 0.f)
        W.ReleasedAt = Now;

    if (Ball && Ball != W.LastBall)
    {
        static int Said = 0;
        if (W.Stage == 1 && ++Said <= 10)
            LogLine("[Power] '%s': the game launched the big ball %s, %.2f s after the click, %.2f s after the release.", SafeNameOf(A.PS).c_str(), W.bHelped ? "once told to" : "by itself",
                    Now - W.Since, W.ReleasedAt > 0.f ? Now - W.ReleasedAt : -1.f);
        W.Stage = 2;
        W.LastBall = Ball;
        if (W.bHelped && W.EndAt <= 0.f)
            W.EndAt = Now + 1.5f;
    }

    if (!P.bActive)
    {
        if (W.Stage == 1 && Now - W.Since > 0.25f && A.Health > 0.f && HoldsThe(A, "BallLightning"))
            SpawnBall(A, P.Ability, W, "the power ended too early");
        W.bActive = false;
        return;
    }

    if (W.Stage == 1 && W.ThrownAt <= 0.f && Released && Allowed)
    {
        const float Held = Now - W.Since;
        const bool bLate = Held > FConfiguration::DoomBallMaxHold;
        if (*Released && *Allowed)
            W.ThrownAt = Now;
        else if ((*Released && Held > 0.6f) || bLate)
        {
            W.bHelped = true;
            W.ThrownAt = Now;
            static int Said = 0;
            if (++Said <= 10)
                LogLine("[Power] '%s': button released %s, animation mark %s after %.1f s -- throwing.", SafeNameOf(A.PS).c_str(), *Released ? "yes" : "NO", *Allowed ? "yes" : "NO", Held);
            *Released = 1;
            *Allowed = 1;
            InvokeNoArgs(P.Ability, "MulticastThrow");
        }
    }
    else if (W.Stage == 1 && W.ThrownAt > 0.f && Now - W.ThrownAt > (A.bHuman ? 0.25f : 0.9f))
    {
        W.bHelped = true;
        W.EndAt = Now + 0.1f;
        SpawnBall(A, P.Ability, W, "thrown, but the animation gave no ball");
    }
    else if (W.Stage == 2 && W.EndAt > 0.f && Now >= W.EndAt)
    {
        W.EndAt = Now + 5.f;
        InvokeNoArgs(P.Ability, "K2_EndAbility");
    }
}

struct FDashWatch
{
    bool bWatching = false, bHit = false;
    float Since = 0.f;
    std::map<void*, float> Before;
    std::map<void*, float> Close;
    std::set<void*> Done;
    double ClosestD = 1e18;
};
static std::map<void*, FDashWatch> DashWatches;
static std::set<void*> DashStarts;

static void (*DashBeginsOG)(UObject*, FFrame&, void*) = nullptr;

static void DashBegins(UObject* Context, FFrame& Stack, void* Ret)
{
    if (Context)
        if (auto Fn = Context->GetFunction("GetAvatarActorFromActorInfo"))
            if (auto Pawn = Context->Call<AActor*>(Fn))
                DashStarts.insert((void*)Pawn);
    if (DashBeginsOG)
        DashBeginsOG(Context, Stack, Ret);
}

static void ListenForDash(UObject* Ability)
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    auto Fn = Ability->GetFunction("K2_ActivateAbilityFromEvent");
    if (Fn)
        Hooking::ExecHook(Fn, DashBegins, DashBeginsOG);
    LogLine("[Power] The start of the claw dash %s.", Fn ? "is being listened to" : "can NOT be listened to");
}

static bool WouldHurt(const FAgent& A, const FAgent& T)
{
    return !(A.PS && T.PS && A.PS->HasTeamIndex() && T.PS->HasTeamIndex() && (uint8)A.PS->TeamIndex == (uint8)T.PS->TeamIndex);
}

static float TotalOf(AFortPlayerPawnAthena* Pawn) { return Pawn->GetHealth() + Pawn->GetShield(); }

static void TakeHealth(const FAgent& A, const FAgent& T, float Damage)
{
    float Shield = T.Pawn->GetShield(), Health = T.Pawn->GetHealth();
    const float FromShield = (std::min)(Shield, Damage);
    Shield -= FromShield;
    Health -= Damage - FromShield;
    T.Pawn->SetShield(Shield);
    if (Health > 0.f)
        T.Pawn->SetHealth(Health);
    else if (auto Kill = T.Pawn->GetFunction("ForceKill"))
        T.Pawn->Call<void>(Kill, FGameplayTag{}, (AActor*)A.Ctrl, (AActor*)A.Pawn);
    BotLastDamager[(void*)T.Ctrl] = { (void*)A.PS, GStormTick };
}

static void HurtByDash(const FAgent& A, const FAgent& T)
{
    const float Before = TotalOf(T.Pawn);
    const float Damage = FConfiguration::ClawDashDamage;
    const char* How = "the game's own effect";

    auto Effect = FindObject<UClass>(L"/HighTower/Items/Wasabi/Claws/Abilities/GE_Hightower_Wasabi_Claws_AirHit_Damage.GE_Hightower_Wasabi_Claws_AirHit_Damage_C");
    auto Mine = A.PS->AbilitySystemComponent;
    auto Theirs = T.PS && T.PS->HasAbilitySystemComponent() ? T.PS->AbilitySystemComponent : nullptr;
    if (Effect && Mine && Theirs)
    {
        auto Context = Mine->MakeEffectContext();
        Mine->BP_ApplyGameplayEffectToTarget(Effect, Theirs, 1.f, Context);
    }
    if (TotalOf(T.Pawn) >= Before - 0.5f)
    {
        How = "plain damage";
        auto Statics = (UObject*)UGameplayStatics::GetDefaultObj();
        if (auto Fn = Statics ? Statics->GetFunction("ApplyDamage") : nullptr)
            Statics->Call<float>(Fn, (AActor*)T.Pawn, Damage, (AActor*)A.Ctrl, (AActor*)A.Pawn, (UClass*)nullptr);
    }
    if (TotalOf(T.Pawn) >= Before - 0.5f)
    {
        How = "taken from its health";
        TakeHealth(A, T, Damage);
    }
    static int Said = 0;
    if (++Said <= 30)
        LogLine("[Power] '%s' dashed into '%s': %.0f damage (%s).", SafeNameOf(A.PS).c_str(), SafeNameOf(T.PS).c_str(), Before - TotalOf(T.Pawn), How);
}

static void StartDash(const FAgent& A, float Now)
{
    auto& W = DashWatches[(void*)A.Pawn];
    if (W.bWatching && Now - W.Since < 0.25f)
        return;
    W = FDashWatch{};
    W.bWatching = true;
    W.Since = Now;
    for (auto& T : Agents)
        if (T.Pawn != A.Pawn && Dist3D(A.Loc, T.Loc) < 5000.0)
            W.Before[(void*)T.Pawn] = TotalOf(T.Pawn);
}

static void WatchDash(const FAgent& A, float Now)
{
    auto It = DashWatches.find((void*)A.Pawn);
    if (It == DashWatches.end() || !It->second.bWatching)
        return;
    auto& W = It->second;
    for (auto& T : Agents)
    {
        auto Was = W.Before.find((void*)T.Pawn);
        if (Was == W.Before.end() || W.Done.count((void*)T.Pawn) || !WouldHurt(A, T))
            continue;
        const double D = Dist3D(A.Loc, T.Loc);
        W.ClosestD = (std::min)(W.ClosestD, D);
        const bool bHurt = TotalOf(T.Pawn) < Was->second - 0.5f;
        if (D < (double)FConfiguration::ClawDashReach && !W.Close.count((void*)T.Pawn))
            W.Close[(void*)T.Pawn] = Now;
        auto Close = W.Close.find((void*)T.Pawn);
        if (Close == W.Close.end())
        {
            Was->second = TotalOf(T.Pawn);
            continue;
        }
        if (bHurt)
        {
            W.Done.insert((void*)T.Pawn);
            W.bHit = true;
            static int Said = 0;
            if (++Said <= 20)
                LogLine("[Power] '%s': the dash hit '%s' by itself.", SafeNameOf(A.PS).c_str(), SafeNameOf(T.PS).c_str());
        }
        else if (Now - Close->second >= 0.15f)
        {
            W.Done.insert((void*)T.Pawn);
            W.bHit = true;
            HurtByDash(A, T);
        }
    }
    if (Now - W.Since > 1.6f)
    {
        W.bWatching = false;
        static int Said = 0;
        if (!W.bHit && ++Said <= 30)
            LogLine("[Power] '%s': dash over, nobody within reach (closest %.1f m).", SafeNameOf(A.PS).c_str(), W.ClosestD < 1e17 ? W.ClosestD / 100.0 : -1.0);
    }
}

static bool IsOnGround(const FAgent& A)
{
    auto Legs = A.Pawn->HasCharacterMovement() ? A.Pawn->CharacterMovement : nullptr;
    return Legs && Legs->HasMovementMode() && (Legs->MovementMode == 1 || Legs->MovementMode == 2);
}

static bool IsAnimating(const FAgent& A)
{
    auto Fn = A.Pawn->GetFunction("GetCurrentMontage");
    return !Fn || A.Pawn->Call<UObject*>(Fn) != nullptr;
}

struct FCannonWatch { bool bActive = false; float Since = 0.f, StillSince = 0.f, EndedAt = -100.f, EndAsked = 0.f, LastLook = 0.f; int Looks = 0; bool bHelped = false; };
static std::map<void*, FCannonWatch> CannonWatches;

static float AnimationAt(const FAgent& A, std::string* Name = nullptr)
{
    auto MontageFn = A.Pawn->GetFunction("GetCurrentMontage");
    auto Montage = MontageFn ? A.Pawn->Call<UObject*>(MontageFn) : nullptr;
    if (!Montage || !A.Pawn->HasMesh() || !A.Pawn->Mesh)
        return -1.f;
    if (Name)
        *Name = BotObjectName(Montage);
    auto Mesh = (UObject*)A.Pawn->Mesh;
    auto Fn = Mesh->GetFunction("GetAnimInstance");
    auto Anim = Fn ? Mesh->Call<UObject*>(Fn) : nullptr;
    auto PositionFn = Anim ? Anim->GetFunction("Montage_GetPosition") : nullptr;
    return PositionFn ? Anim->Call<float>(PositionFn, Montage) : -1.f;
}

static void HelpCannon(const FAgent& A, const FPower& P, FCannonWatch& W, float Age)
{
    if (W.bHelped || Age < 1.5f)
        return;
    std::string Name = "none";
    const float At = AnimationAt(A, &Name);
    if (Age < 2.2f && (At < 0.f || At > 1.25f))
        return;
    W.bHelped = true;
    const uint32 TagAt = P.Ability->GetOffset("Tag_TargetApplyNotify");
    auto Fn = P.Ability->GetFunction("CastMontageNotifyStart");
    static int Said = 0;
    if (++Said <= 30)
        LogLine("[Power] '%s': no shot after %.1f s (animation '%s' at %.2f s) -- %s.", SafeNameOf(A.PS).c_str(), Age, Name.c_str(), At, Fn && TagAt != (uint32)-1 ? "fired here" : "could NOT be fired");
    if (!Fn || TagAt == (uint32)-1)
        return;
    alignas(16) uint8 Params[0x40] = {};
    memcpy(Params, (const uint8*)(__int64(P.Ability) + TagAt), sizeof(FName));
    P.Ability->ProcessEvent(Fn, Params);
}

static void WatchCannon(const FAgent& A, const FPower& P, float Now)
{
    auto& W = CannonWatches[(void*)A.Pawn];
    if (Now - W.LastLook > 1.f)
        W.bActive = false;
    W.LastLook = Now;
    if (P.bActive && !W.bActive)
    {
        W.Since = Now;
        W.StillSince = 0.f;
        W.EndAsked = 0.f;
        W.bHelped = false;
    }
    if (!P.bActive && W.bActive)
    {
        W.EndedAt = Now;
        W.Looks = 0;
        static int Said = 0;
        if (++Said <= 20)
            LogLine("[Power] '%s': the cannon ended after %.1f s.", SafeNameOf(A.PS).c_str(), Now - W.Since);
    }
    W.bActive = P.bActive;
    if (!P.bActive)
        return;
    const float Age = Now - W.Since;
    HelpCannon(A, P, W, Age);
    if (IsAnimating(A) || Age < 0.5f)
        W.StillSince = 0.f;
    else if (W.StillSince <= 0.f)
        W.StillSince = Now;
    const bool bStill = W.StillSince > 0.f && Now - W.StillSince > 0.35f;
    if ((!bStill && Age < FConfiguration::IronCannonMaxTime) || Now < W.EndAsked)
        return;
    W.EndAsked = Now + 0.5f;
    static int Said = 0;
    if (++Said <= 20)
        LogLine("[Power] '%s': the cannon was still holding him after %.1f s (%s) -- ended here.", SafeNameOf(A.PS).c_str(), Age, bStill ? "animation over" : "too long");
    InvokeNoArgs(P.Ability, "K2_EndAbility");
}

static void ReportAfterCannon(const FAgent& A, float Now)
{
    auto It = CannonWatches.find((void*)A.Pawn);
    if (It == CannonWatches.end() || It->second.bActive)
        return;
    auto& W = It->second;
    static const float When[3] = { 0.3f, 1.5f, 5.f };
    if (W.Looks >= 3 || Now - W.EndedAt > 20.f || Now - W.EndedAt < When[W.Looks])
        return;
    W.Looks++;
    std::string Under, Running;
    std::vector<UObject*> Defs;
    auto Abilities = AbilitiesOf(A.PS);
    EffectsOf(Abilities, Defs);
    for (auto Def : Defs)
        if (NameOnce(Def).find("ower") != std::string::npos || NameOnce(Def).find("Prevent") != std::string::npos)
            Under += " " + NameOnce(Def);
    if (Abilities)
    {
        auto& Specs = Abilities->ActivatableAbilities.Items;
        for (int i = 0; i < Specs.Num(); i++)
        {
            auto& Spec = Specs.Get(i, FGameplayAbilitySpec::Size());
            if (Spec.Ability && IsRunning(Spec))
                Running += " " + NameOnce((UObject*)Spec.Ability);
        }
    }
    auto MoveFn = A.Ctrl->GetFunction("IsMoveInputIgnored");
    auto LookFn = A.Ctrl->GetFunction("IsLookInputIgnored");
    auto Legs = A.Pawn->HasCharacterMovement() ? A.Pawn->CharacterMovement : nullptr;
    auto SpeedFn = A.Pawn->GetFunction("GetVelocity");
    const FVector Speed = SpeedFn ? A.Pawn->Call<FVector>(SpeedFn) : FVector{};
    LogLine("[Power] '%s', %.1f s after the cannon: speed %.0f, movement mode %d, animation %s, input %s/%s | effects:%s | running:%s", SafeNameOf(A.PS).c_str(), Now - W.EndedAt,
            sqrt((double)Speed.X * Speed.X + (double)Speed.Y * Speed.Y), Legs && Legs->HasMovementMode() ? (int)Legs->MovementMode : -1, IsAnimating(A) ? "still playing" : "over",
            MoveFn && A.Ctrl->Call<bool>(MoveFn) ? "MOVE IGNORED" : "move ok", LookFn && A.Ctrl->Call<bool>(LookFn) ? "LOOK IGNORED" : "look ok", Under.empty() ? " none" : Under.c_str(),
            Running.empty() ? " none" : Running.c_str());
}

struct FLeftovers { std::map<UObject*, float> Since; float GroundSince = -1.f, NextLook = 0.f; };
static std::map<void*, FLeftovers> Leftovers;

static std::map<void*, int> BouncedAt;

static bool OnABouncer(void* Pawn)
{
    auto It = BouncedAt.find(Pawn);
    return It != BouncedAt.end() && GStormTick - It->second < 10;
}

static void CleanEffects(const FAgent& A, float Now)
{
    auto& L = Leftovers[(void*)A.Pawn];
    if (!IsOnGround(A))
        L.GroundSince = -1.f;
    else if (L.GroundSince < 0.f)
        L.GroundSince = Now;
    if (Now < L.NextLook)
        return;
    L.NextLook = Now + 0.1f;

    auto Abilities = AbilitiesOf(A.PS);
    std::vector<UObject*> Defs;
    EffectsOf(Abilities, Defs);
    std::map<UObject*, float> Still;
    std::vector<std::pair<UObject*, const char*>> Stale;
    auto Cannon = CannonWatches.find((void*)A.Pawn);
    const bool bCannon = Cannon != CannonWatches.end() && (Cannon->second.bActive || Now - Cannon->second.EndedAt < 0.4f);
    const bool bLanded = L.GroundSince >= 0.f && Now - L.GroundSince > 0.4f;
    auto Dash = DashWatches.find((void*)A.Pawn);
    auto Other = OtherUntil.find((void*)A.Pawn);
    const bool bDash = (Dash != DashWatches.end() && Now - Dash->second.Since < 1.5f) || (Other != OtherUntil.end() && Now < Other->second);

    for (auto Def : Defs)
    {
        const std::string& N = NameOnce(Def);
        if (N.find("BouncePad_LowGravity") != std::string::npos)
            BouncedAt[(void*)A.Pawn] = GStormTick;
        const bool bPower = N.find("HighTower") != std::string::npos || N.find("Hightower") != std::string::npos;
        if ((!bPower && N.find("PreventJump") == std::string::npos) || Still.count(Def))
            continue;
        auto Was = L.Since.find(Def);
        const float Since = Was == L.Since.end() ? Now : Was->second;
        Still[Def] = Since;
        static std::set<std::string> Met;
        if (Was == L.Since.end() && Met.insert(N).second)
            LogLine("[Power] '%s' is now under '%s'.", SafeNameOf(A.PS).c_str(), N.c_str());
        const float Age = Now - Since;
        if (Age > 0.5f && !bCannon && (N.find("Tomato_Slow") != std::string::npos || N.find("RepulsorCannon_Hover") != std::string::npos))
            Stale.push_back({ Def, "the cannon is over" });
        else if (Age > 0.5f && bLanded && N.find("Repulsors_AirControl") != std::string::npos)
            Stale.push_back({ Def, "he is on the ground" });
        else if (Age > 1.2f && !bDash && N.find("PreventJump") != std::string::npos)
            Stale.push_back({ Def, "the dash is over" });
    }
    L.Since = Still;
    for (auto& S : Stale)
    {
        L.Since[S.first] = Now;
        const bool bDone = RemoveEffect(Abilities, S.first);
        static int Said = 0;
        if (++Said <= 30)
            LogLine("[Power] '%s': '%s' was still there although %s -- %s.", SafeNameOf(A.PS).c_str(), NameOnce(S.first).c_str(), S.second, bDone ? "removed" : "could NOT be removed");
    }
}

struct FCard { const wchar_t* Item; const wchar_t* Mark; const UFortItemDefinition* Def; UClass* Class; };

static void LoadCards(std::vector<FCard>& Cards)
{
#define CARD_MARK(F, N) L"/Game/Athena/Items/" F N L"." N L"_C"
    Cards = {
        { KEYCARD(L"AGID_Athena_Keycard_Tomato"), CARD_MARK(L"Gameplay/Keycards/Abilities/Tomato/", L"GE_KeycardTag_Athena_Tomato"), nullptr, nullptr },
        { KEYCARD(L"AGID_Athena_Keycard_Date"), CARD_MARK(L"Gameplay/Keycards/Abilities/Date/", L"GE_KeycardTag_Athena_Date"), nullptr, nullptr },
        { KEYCARD(L"AGID_Athena_Keycard_Agency"), CARD_MARK(L"EnvironmentalItems/Locks/Keycard/Abilities/TheAgency/", L"GE_KeycardTag_Athena_TheAgency"), nullptr, nullptr },
    };
#undef CARD_MARK
    for (auto& C : Cards)
    {
        C.Def = FindItemDefByName(C.Item);
        C.Class = const_cast<UClass*>(FindObject<UClass>(C.Mark));
    }
    FindObject<UObject>(L"/Game/Athena/Items/Gameplay/Keycards/Abilities/Tomato/AS_Athena_Keycard_Tomato.AS_Athena_Keycard_Tomato");
    FindObject<UObject>(L"/Game/Athena/Items/Gameplay/Keycards/Abilities/Date/AS_Athena_Keycard_Date.AS_Athena_Keycard_Date");
    LogLine("[Card] Vault cards: Iron Man %s, Doctor Doom %s.", Cards[0].Def && Cards[0].Class ? "ok" : "MISSING", Cards[1].Def && Cards[1].Class ? "ok" : "MISSING");
}

static void WatchCards(const FAgent& A, float Now)
{
    static std::vector<FCard> Cards;
    if (Cards.empty())
        LoadCards(Cards);
    static std::map<void*, float> NextLook;
    float& Next = NextLook[(void*)A.Pawn];
    if (Now < Next)
        return;
    Next = Now + 0.4f;

    auto Abilities = AbilitiesOf(A.PS);
    auto Bag = A.Ctrl->WorldInventory;
    if (!Abilities || !Bag)
        return;
    std::vector<UObject*> Defs;
    EffectsOf(Abilities, Defs);
    static std::map<std::pair<void*, int>, float> Without, GivenHere;
    for (int i = 0; i < (int)Cards.size(); i++)
    {
        auto& C = Cards[i];
        if (!C.Def || !C.Class)
            continue;
        bool bMarked = false;
        for (auto Def : Defs)
            bMarked |= (void*)Def->Class == (void*)C.Class;
        const bool bCarries = FindInBag(Bag, C.Def) != nullptr;
        const std::pair<void*, int> Key{ (void*)A.Pawn, i };
        if (bCarries && !bMarked)
        {
            auto Since = Without.emplace(Key, Now).first->second;
            if (Now - Since < 0.7f)
                continue;
            Without.erase(Key);
            GivenHere[Key] = Now;
            Abilities->BP_ApplyGameplayEffectToSelf(C.Class, 1.f, Abilities->MakeEffectContext());
            LogLine("[Card] '%s' carries '%s' without its mark -- given here.", SafeNameOf(A.PS).c_str(), NameOnce((const UObject*)C.Def).c_str());
        }
        else
        {
            Without.erase(Key);
            if (!bCarries && bMarked && GivenHere.erase(Key))
                RemoveEffect(Abilities, C.Class->GetDefaultObj());
        }
    }
}

static void KeepMontagesGoing(const FAgent& A)
{
    if (!A.Pawn->HasMesh() || !A.Pawn->Mesh)
        return;
    auto Option = FieldFlag((UObject*)A.Pawn->Mesh, "VisibilityBasedAnimTickOption");
    if (!Option || *Option != 3)
        return;
    static int Said = 0;
    if (++Said <= 20)
        LogLine("[Power] '%s': animation update mode 3 -> 2 (its animations were not playing on the server).", SafeNameOf(A.PS).c_str());
    *Option = 2;
}

static FGameplayAbilitySpec* HandAbility(const FAgent& A)
{
    auto Abilities = AbilitiesOf(A.PS);
    if (!Abilities || !BotIsHoldingAWeapon(A.Pawn))
        return nullptr;
    auto Handle = (int*)FieldFlag((UObject*)A.Pawn->CurrentWeapon, "PrimaryAbilitySpecHandle");
    if (!Handle || *Handle <= 0)
        return nullptr;
    auto& Specs = Abilities->ActivatableAbilities.Items;
    for (int i = 0; i < Specs.Num(); i++)
    {
        auto& Spec = Specs.Get(i, FGameplayAbilitySpec::Size());
        if (Spec.Ability && Spec.Handle.Handle == *Handle)
            return &Spec;
    }
    return nullptr;
}

static bool HealIsRunning(const FAgent& A)
{
    auto Spec = HandAbility(A);
    return Spec && IsRunning(*Spec);
}

static bool HealOtherWay(const FAgent& A)
{
    auto Spec = HandAbility(A);
    auto Abilities = AbilitiesOf(A.PS);
    auto Fn = Abilities ? Abilities->GetFunction("TryActivateAbilityByClass") : nullptr;
    return Spec && Fn && Abilities->Call<bool>(Fn, (UClass*)Spec->Ability->Class, true);
}

static std::string AnimationName(const FAgent& A)
{
    auto Fn = A.Pawn->GetFunction("GetCurrentMontage");
    auto Montage = Fn ? A.Pawn->Call<UObject*>(Fn) : nullptr;
    return Montage ? BotObjectName(Montage) : "none";
}

static float AnimationTime(const FAgent& A) { return AnimationAt(A); }

static const char* ShowAnimation(const FAgent& A)
{
    struct FShown { UObject* Montage; float Rate, Position, Blend; uint8 Section, Bits; };
    static const uint32 Off = ((UObject*)A.Pawn)->GetOffset("RepAnimMontageInfo");
    auto Fn = A.Pawn->GetFunction("GetCurrentMontage");
    auto Montage = Fn ? A.Pawn->Call<UObject*>(Fn) : nullptr;
    if (Off == (uint32)-1 || !Montage)
        return nullptr;
    auto& Shown = *(FShown*)(__int64(A.Pawn) + Off);
    const float At = (std::max)(0.f, AnimationAt(A));
    if (Shown.Montage == Montage && !(Shown.Bits & 2))
        return "the game";
    Shown.Montage = Montage;
    Shown.Rate = 1.f;
    Shown.Position = At;
    Shown.Blend = 0.2f;
    Shown.Bits = (uint8)(((Shown.Bits & ~2) | 1) ^ 4);
    A.Pawn->ForceNetUpdate();
    return "us";
}

static void WatchOther(const FAgent& A, const FPower& P, float Now)
{
    struct FOther { bool bActive = false; float Since = 0.f; V3 From; };
    static std::map<void*, FOther> Seen;
    auto& W = Seen[(void*)P.Ability];
    if (P.bActive)
        OtherUntil[(void*)A.Pawn] = Now + 1.f;
    if (P.bActive && W.bActive && A.bHuman && Now - W.Since > 2.f && NameOnce((const UObject*)P.Ability->Class).find("Vertigo_Punch_Grab") != std::string::npos)
    {
        LogLine("[Power] '%s' was still held by Venom's grab after %.1f s -- ended here.", SafeNameOf(A.PS).c_str(), Now - W.Since);
        W.Since = Now;
        InvokeNoArgs(P.Ability, "K2_EndAbility");
    }
    if (P.bActive == W.bActive)
        return;
    W.bActive = P.bActive;
    static int SaidBots = 0, SaidPlayers = 0;
    int& Said = A.bHuman ? SaidPlayers : SaidBots;
    if (P.bActive)
    {
        W.Since = Now;
        W.From = A.Loc;
        if (++Said <= 80)
            LogLine("[Power] '%s' starts '%s'.", SafeNameOf(A.PS).c_str(), NameOnce((const UObject*)P.Ability->Class).c_str());
    }
    else if (++Said <= 80)
        LogLine("[Power] '%s' ends '%s' after %.1f s, %.0f away and %.0f higher.", SafeNameOf(A.PS).c_str(), NameOnce((const UObject*)P.Ability->Class).c_str(), Now - W.Since,
                Dist2D(A.Loc, W.From), A.Loc.Z - W.From.Z);
}

struct FMark { float At; FName Tag; };

static const std::vector<FMark>& MarksOf(UObject* Montage)
{
    static std::map<void*, std::vector<FMark>> Known;
    auto It = Known.find((void*)Montage);
    if (It != Known.end())
        return It->second;
    auto& Out = Known[(void*)Montage];
    static auto Event = FindStruct("AnimNotifyEvent");
    auto List = (TArray<uint8>*)FieldFlag(Montage, "Notifies");
    if (!Event || !List || !List->GetData())
        return Out;
    static const uint32 TimeAt = Event->GetOffset("LinkValue"), ObjectAt = Event->GetOffset("Notify");
    if (TimeAt == (uint32)-1 || ObjectAt == (uint32)-1)
        return Out;
    for (int i = 0; i < List->Num() && i < 64; i++)
    {
        auto One = List->GetData() + (size_t)i * Event->GetPropertiesSize();
        auto Notify = *(UObject**)(One + ObjectAt);
        auto Tag = Notify ? (FName*)FieldFlag(Notify, "NotifyTag") : nullptr;
        if (Tag)
            Out.push_back({ *(float*)(One + TimeAt), *Tag });
    }
    std::sort(Out.begin(), Out.end(), [](const FMark& A, const FMark& B) { return A.At < B.At; });
    std::string Text;
    char Line[160];
    for (auto& M : Out)
    {
        sprintf_s(Line, " %.2f s", M.At);
        Text += Line;
    }
    LogLine("[Anim] '%s': %d mark(s) for the power:%s.", BotObjectName(Montage).c_str(), (int)Out.size(), Text.c_str());
    return Out;
}

static int SwitchBit(UObject* O, const char* Name, bool bOn)
{
    auto Prop = O->GetProperty(Name);
    auto Byte = Prop ? FieldFlag(O, Name) : nullptr;
    const uint8 Mask = Byte ? Prop->GetFieldMask() : 0;
    if (!Mask)
        return -1;
    const int Before = (*Byte & Mask) ? 1 : 0;
    *Byte = bOn ? (uint8)(*Byte | Mask) : (uint8)(*Byte & ~Mask);
    return Before;
}

struct FDrive
{
    bool bActive = false, bSeen = false, bOver = false;
    int Stage = 0;
    float Since = 0.f, LastLook = 0.f, MovedAt = 0.f, StageAt = 0.f, At = -1.f;
    int Autonomous = -1;
};

static void DriveAnimation(const FAgent& A, const FPower& P, float Now)
{
    static std::map<void*, FDrive> Drives;
    static int Said = 0;
    auto& W = Drives[(void*)P.Ability];
    auto Mesh = A.Pawn->HasMesh() ? (UObject*)A.Pawn->Mesh : nullptr;
    if (!Mesh)
        return;
    if (!P.bActive)
    {
        if (W.bActive)
        {
            if (W.Autonomous == 1)
                SwitchBit(Mesh, "bOnlyAllowAutonomousTickPose", true);
            W.bActive = false;
        }
        return;
    }
    if (!W.bActive)
    {
        W = FDrive{};
        W.bActive = true;
        W.Since = W.LastLook = W.MovedAt = Now;
    }
    const float Step = Now - W.LastLook;
    W.LastLook = Now;
    auto Montage = FieldObject(P.Ability, "CastMontage");
    auto Mark = P.Ability->GetFunction("CastMontageNotifyStart");
    if (W.bOver || !Montage || !Mark)
        return;
    auto CurrentFn = A.Pawn->GetFunction("GetCurrentMontage");
    const bool bPlaying = CurrentFn && A.Pawn->Call<UObject*>(CurrentFn) == Montage;
    const float At = bPlaying ? AnimationAt(A) : -1.f;
    if (bPlaying)
    {
        if (!W.bSeen || fabs(At - W.At) > 0.002f)
        {
            if (W.Stage == 2)
                W.Stage = 1;
            W.bSeen = true;
            W.At = At;
            W.MovedAt = Now;
            return;
        }
    }
    else if (W.bSeen && W.Stage < 2)
    {
        W.bOver = true;
        return;
    }
    else if (!W.bSeen && (P.bHeld || Now - W.Since < 0.4f))
        return;
    const float Stuck = Now - W.MovedAt;
    if (W.Stage == 0 && (Stuck > 0.12f || !W.bSeen))
    {
        auto Option = FieldFlag(Mesh, "VisibilityBasedAnimTickOption");
        const int OptionBefore = Option ? *Option : -1;
        if (Option)
            *Option = 1;
        W.Autonomous = SwitchBit(Mesh, "bOnlyAllowAutonomousTickPose", false);
        const int Paused = SwitchBit(Mesh, "bPauseAnims", false);
        W.Stage = 1;
        W.StageAt = Now;
        if (++Said <= 80)
            LogLine("[Anim] '%s': '%s' %s on the server at %.2f s (update mode %d, by the moves only %d, paused %d) -- set going again.", SafeNameOf(A.PS).c_str(), NameOnce((const UObject*)P.Ability->Class).c_str(),
                    W.bSeen ? "is stuck" : "has no animation", (std::max)(At, 0.f), OptionBefore, W.Autonomous, Paused);
        return;
    }
    if (W.Stage == 1)
    {
        if (Now - W.StageAt < 0.1f || (W.bSeen && Stuck < 0.1f))
            return;
        W.Stage = 2;
        W.At = (std::max)(W.At, 0.f);
        if (++Said <= 80)
            LogLine("[Anim] '%s': still stuck -- its marks are given here from %.2f s on.", SafeNameOf(A.PS).c_str(), W.At);
        W.At += W.bSeen ? 0.f : Now - W.Since - 0.4f;
    }
    if (W.Stage != 2)
        return;
    const float From = W.At, To = From + (std::min)(Step, 0.2f);
    W.At = To;
    if (bPlaying)
    {
        auto Fn = Mesh->GetFunction("GetAnimInstance");
        auto Anim = Fn ? Mesh->Call<UObject*>(Fn) : nullptr;
        if (auto SetFn = Anim ? Anim->GetFunction("Montage_SetPosition") : nullptr)
            Anim->Call<void>(SetFn, Montage, To);
        const float Real = AnimationAt(A);
        if (Real >= 0.f)
            W.At = Real;
    }
    for (auto& M : MarksOf(Montage))
    {
        if (M.At < From || M.At >= To)
            continue;
        alignas(16) uint8 Params[0x40] = {};
        memcpy(Params, &M.Tag, sizeof(FName));
        P.Ability->ProcessEvent(Mark, Params);
        if (++Said <= 80)
            LogLine("[Anim] '%s': mark at %.2f s given to '%s'.", SafeNameOf(A.PS).c_str(), M.At, NameOnce((const UObject*)P.Ability->Class).c_str());
    }
    auto Length = (float*)FieldFlag(Montage, "SequenceLength");
    if (Length && To >= *Length - 0.05f)
    {
        W.bOver = true;
        if (NameOnce((const UObject*)P.Ability->Class).find("BrambleShield") == std::string::npos)
            InvokeNoArgs(P.Ability, "CastMontageBlendOut");
    }
}

static void WatchArm(const FAgent& A, const FPower& P, float Now)
{
    struct FArm { bool bActive = false, bOut = false, bHelped = false, bTold = true; float Since = 0.f; UObject* Last = nullptr; };
    static std::map<void*, FArm> Arms;
    static int Said = 0;
    auto& W = Arms[(void*)P.Ability];
    auto Arm = FieldObject(P.Ability, "LastProjectileSpawned");
    if (P.bActive && !W.bActive)
    {
        W = FArm{};
        W.bActive = true;
        W.bTold = false;
        W.Since = Now;
        W.Last = Arm;
        return;
    }
    W.bActive = P.bActive;
    if (W.bTold)
        return;
    const float Age = Now - W.Since;
    if (Arm && Arm != W.Last)
    {
        W.bOut = true;
        W.bTold = true;
        if (++Said <= 60)
            LogLine("[Power] '%s': Venom's arm launched %s, %.2f s after the click.", SafeNameOf(A.PS).c_str(), W.bHelped ? "here" : "by the game", Age);
    }
    else if (P.bActive && !W.bHelped && !P.bHeld && Age > 1.3f)
    {
        W.bHelped = true;
        if (auto Commit = P.Ability->GetFunction("K2_CommitAbility"))
            P.Ability->Call<bool>(Commit);
        alignas(16) uint8 Params[0x100] = {};
        if (auto Fn = P.Ability->GetFunction("PowerSpawnProjectile"))
            P.Ability->ProcessEvent(Fn, Params);
    }
    else if (!P.bActive)
    {
        W.bTold = true;
        if (++Said <= 60)
            LogLine("[Power] '%s': Venom's power ended after %.2f s WITHOUT its arm%s.", SafeNameOf(A.PS).c_str(), Age, VenomGrab::IsMarked((UObject*)A.Pawn) == 1 ? " (he has the mark that cancels the powers)" : "");
    }
}

static void TickPowersOf(const FAgent& A, float Now)
{
    if (A.bHuman || !A.bNPC)
        KeepMontagesGoing(A);
    std::vector<FPower> Powers;
    FindPowers(A, Powers);
    for (auto& P : Powers)
    {
        if (P.Kind == Power_Ball)
            WatchBall(A, P, Now);
        else if (P.Kind == Power_Cannon)
            WatchCannon(A, P, Now);
        else if (P.Kind == Power_Other)
        {
            WatchOther(A, P, Now);
            if (A.bHuman)
                DriveAnimation(A, P, Now);
            if (A.bHuman && NameOnce((const UObject*)P.Ability->Class).find("Vertigo_Punch_CoreBR") != std::string::npos)
                WatchArm(A, P, Now);
        }
        else if (P.Kind == Power_Dash && A.bHuman)
        {
            auto On = FieldFlag(P.Ability, "AbilityActive");
            static std::map<void*, bool> Was;
            const bool bOn = P.bActive || (On && *On);
            bool& bBefore = Was[(void*)A.Pawn];
            if (bOn && !bBefore)
                DashStarts.insert((void*)A.Pawn);
            bBefore = bOn;
        }
    }
    if (!A.bHuman)
        return;
    if (DashStarts.erase((void*)A.Pawn))
        StartDash(A, Now);
    WatchDash(A, Now);
    CleanEffects(A, Now);
    ReportAfterCannon(A, Now);
    WatchCards(A, Now);
}

static void TickPowersOfGuarded(const FAgent& A, float Now)
{
    static int Faults = 0;
    if (Faults > 20)
        return;
    __try
    {
        TickPowersOf(A, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        if (++Faults <= 3)
            LogLine("[Power] fault #%d while looking at a power -- skipped.", Faults);
    }
}

#define MARVEL(Folder, N) L"/HighTower/Items/" Folder L"/CoreBR/" N L"." N
struct FStartPower { const wchar_t* Path; bool bBots; };

static const UFortItemDefinition* PickPower(void* Player, void* Pawn)
{
    static const FStartPower Powers[] = {
        { DOOM_GAUNTLETS, true }, { DOOM_BOMB, true }, { IRON_REPULSORS, true }, { IRON_CANNON, true }, { SHADOW_SMG, true },
        { MARVEL(L"Vertigo", L"WID_HighTower_Vertigo_Punch_CoreBR"), true },
        { MARVEL(L"Tapas/SkyStrike", L"WID_HighTower_Tapas_SkyStrike_CoreBR"), true },
        { MARVEL(L"Squash/WhirlwindBlast", L"WID_HighTower_Squash_WhirlwindBlast_CoreBR"), true },
        { MARVEL(L"Plum/KineticAbs", L"WID_HighTower_Plum_KineticAbs_CoreBR"), true },
        { MARVEL(L"Grape/BrambleShield", L"WID_HighTower_Grape_BrambleShield_CoreBR"), true },
        { MARVEL(L"HoneyDew/Fist", L"WID_HighTower_HoneyDew_Fists_CoreBR"), false },
        { MARVEL(L"Soy", L"WID_HighTower_Soy_Boarding_CoreBR"), false },
        { MARVEL(L"Wasabi/Claws", L"WID_HighTower_Wasabi_Claws_CoreBR"), false },
    };
    constexpr int Total = sizeof(Powers) / sizeof(Powers[0]);
    static const UFortItemDefinition* Found[Total] = {};
    static bool bLooked = false;
    if (!bLooked)
    {
        bLooked = true;
        int Count = 0;
        for (int i = 0; i < Total; i++)
        {
            Found[i] = FindItemDefByName(Powers[i].Path);
            if (Found[i])
                Count++;
            else
                LogLine("[Power] MISSING %s", std::string(Powers[i].Path, Powers[i].Path + wcslen(Powers[i].Path)).c_str());
        }
        LogLine("[Power] %d of %d starting powers found on this build.", Count, Total);
    }
    std::vector<const UFortItemDefinition*> Choice;
    if (!Player)
    {
        for (int i = 0; i < Total; i++)
            if (Found[i] && Powers[i].bBots)
                Choice.push_back(Found[i]);
        return Choice.empty() ? nullptr : Choice[(size_t)rand() % Choice.size()];
    }
    struct FBag { std::vector<const UFortItemDefinition*> Left; void* Pawn = nullptr; const UFortItemDefinition* Last = nullptr; bool bFirst = true; };
    static std::map<void*, FBag> Bags;
    auto& Bag = Bags[Player];
    if (Bag.Last && Bag.Pawn == Pawn && Pawn)
        return Bag.Last;
    if (Bag.Left.empty())
    {
        std::vector<const UFortItemDefinition*> First;
        for (int i = 0; i < Total; i++)
            if (Found[i])
                (Bag.bFirst && (wcsstr(Powers[i].Path, L"BrambleShield") || wcsstr(Powers[i].Path, L"Soy_Boarding")) ? First : Bag.Left).push_back(Found[i]);
        for (auto List : { &Bag.Left, &First })
            for (size_t i = List->size(); i > 1; i--)
                std::swap((*List)[i - 1], (*List)[(size_t)rand() % i]);
        Bag.Left.insert(Bag.Left.end(), First.begin(), First.end());
        Bag.bFirst = false;
    }
    if (Bag.Left.empty())
        return nullptr;
    if (!bBusDeparted)
        return Bag.Left[(size_t)rand() % Bag.Left.size()];
    Bag.Last = Bag.Left.back();
    Bag.Left.pop_back();
    Bag.Pawn = Pawn;
    LogLine("[Power] A player gets %s, %zu left before they all come again.", BotObjectName((const UObject*)Bag.Last).c_str(), Bag.Left.size());
    return Bag.Last;
}

static void GivePower(AFortInventory* Bag, const UFortItemDefinition* Def, int Count)
{
    if (!Bag || !Def || FindInBag(Bag, Def))
        return;
    int Clip = 0;
    if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
        if (auto GunStats = AFortInventory::GetStats(Gun))
            Clip = GunStats->ClipSize;
    Bag->GiveItem(Def, Count, Clip);
}

static const UFortItemDefinition* FloorPad(bool bViolet)
{
    static const UFortItemDefinition* Blue = FindItemDefByName(L"/Game/Athena/Items/Traps/TID_Context_BouncePad_Athena.TID_Context_BouncePad_Athena");
    static const UFortItemDefinition* Violet = FindItemDefByName(L"/Game/Athena/Items/Traps/TID_Floor_Player_Launch_Pad_Athena.TID_Floor_Player_Launch_Pad_Athena");
    static bool bSaid = false;
    if (!bSaid)
        LogLine("[Power] Pads: bouncer %s, launch pad %s.", Blue ? "found" : "MISSING", Violet ? "found" : "MISSING");
    bSaid = true;
    return bViolet ? Violet : Blue;
}

static bool HasPads(void* Controller)
{
    static std::map<void*, bool> Drawn;
    auto Known = Drawn.find(Controller);
    if (Known == Drawn.end())
        Known = Drawn.emplace(Controller, StartsWithPower() && Chance(FConfiguration::StartPadsChance)).first;
    return Known->second;
}

const UFortItemDefinition* StartingPads(void* Controller, bool bViolet)
{
    return FConfiguration::bLateGame && !FConfiguration::NoBuild() && HasPads(Controller) ? FloorPad(bViolet) : nullptr;
}

const UFortItemDefinition* StartingPower(void* Controller, void* Pawn)
{
    return FConfiguration::bLateGame && StartsWithPower() ? PickPower(Controller, Pawn) : nullptr;
}

static void LandingGun(const FAgent& A)
{
    static std::map<void*, int> Lives;
    if (!bBusDeparted || !FConfiguration::bLateGame || FConfiguration::OneGunOnly() || !FConfiguration::bLateGameGrappler)
        return;
    auto& Life = Lives[(void*)A.Pawn];
    if (A.bInAir && Life == 0)
        Life = 1;
    else if (!A.bInAir && Life == 1)
    {
        Life = 2;
        const auto Gun = LateGame::DrawThird((void*)A.Ctrl, false);
        auto Def = Gun.Item ? Gun.Item->Cast<UFortWeaponItemDefinition>() : nullptr;
        if (!Def)
            return;
        auto Numbers = AFortInventory::GetStats(Def);
        V3 At = Ahead(A.Loc, Rnd(0.0, 360.0), 150.0);
        At.Z += 60.0;
        AFortInventory::SpawnPickup(ToF(At), Gun.Item, 1, Numbers ? (int)Numbers->ClipSize : 0, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetUnset());
        LogLine("[Armory] %s at the feet of '%s'.", BotObjectName((const UObject*)Gun.Item).c_str(), SafeNameOf(A.PS).c_str());
    }
}

static void GivePowerToPlayer(const FAgent& A)
{
    LandingGun(A);
    static std::set<void*> Fell, Done;
    if (!bBusDeparted || Done.count((void*)A.Ctrl))
        return;
    if (A.bInAir)
        Fell.insert((void*)A.Ctrl);
    else if (Fell.count((void*)A.Ctrl) && A.Ctrl->WorldInventory)
    {
        Done.insert((void*)A.Ctrl);
        const bool bPads = HasPads((void*)A.Ctrl);
        if (FConfiguration::bLateGame && !FConfiguration::OneShot())
        {
            const UFortItemDefinition* Before = nullptr;
            for (int i = 0, Try = 0; i < FConfiguration::LateGameExtraHeals && Try < 40; Try++)
            {
                const auto Heal = LateGame::GetHeal((void*)A.Ctrl);
                if (!Heal.Item || Heal.Item == Before || FindInBag(A.Ctrl->WorldInventory, Heal.Item))
                    continue;
                Before = Heal.Item;
                i++;
                V3 At = Ahead(A.Loc, Rnd(0.0, 360.0), 150.0);
                At.Z += 60.0;
                LogLine("[Heal] %d x %s at the feet of '%s'.", (int)Heal.Count, BotObjectName((const UObject*)Heal.Item).c_str(), SafeNameOf(A.PS).c_str());
                AFortInventory::SpawnPickup(ToF(At), Heal.Item, (int)Heal.Count, 0, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetUnset());
            }
        }
        else if (StartsWithPower())
        {
            GivePower(A.Ctrl->WorldInventory, PickPower((void*)A.Ctrl, (void*)A.Pawn));
            if (bPads)
            {
                GivePower(A.Ctrl->WorldInventory, FloorPad(false), FConfiguration::StartPadsBlue);
                GivePower(A.Ctrl->WorldInventory, FloorPad(true), FConfiguration::StartPadsViolet);
            }
        }
        LogLine("[Power] '%s' has landed: pads %s.", SafeNameOf(A.PS).c_str(), bPads ? "yes" : "no");
    }
}

static bool BotUsesItsPower(void* Controller)
{
    auto It = Brains.find(Controller);
    return It != Brains.end() && It->second.Power && (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()) < It->second.PowerUntil + 4.f;
}

static void FreeFromVenom(const FAgent& A, float Now)
{
    struct FMarked { float Next = 0.f, Since = -1.f; };
    static std::map<void*, FMarked> Seen;
    static int Said = 0;
    auto& W = Seen[(void*)A.Pawn];
    if (Now < W.Next)
        return;
    W.Next = Now + (A.bHuman ? 0.2f : 0.5f);
    const int Marked = VenomGrab::IsMarked((UObject*)A.Pawn);
    static bool bChecked = false;
    if (!bChecked)
    {
        bChecked = true;
        LogLine("[Power] The mark that cancels the powers %s.", Marked < 0 ? "can NOT be read" : "is watched");
    }
    if (Marked < 0)
    {
        std::vector<UObject*> Defs;
        EffectsOf(AbilitiesOf(A.PS), Defs);
        for (auto Def : Defs)
            if (NameOnce(Def).find("Vertigo_Pull_AbilityBlock") != std::string::npos)
                W.Since = Now;
        auto Fn = A.Pawn->GetFunction("RemoveNonReplicatedTagToPawn");
        if (W.Since >= 0.f && Now - W.Since > 0.6f && Fn)
        {
            A.Pawn->Call<void>(Fn, VenomGrab::Mark());
            W.Since = -1.f;
            if (A.bHuman || ++Said <= 20)
                LogLine("[Power] '%s' was caught by Venom: the mark that cancels the powers taken off without reading it.", SafeNameOf(A.PS).c_str());
        }
        return;
    }
    if (Marked != 1)
        W.Since = -1.f;
    else if (W.Since < 0.f)
        W.Since = Now;
    else if (Now - W.Since > 1.5f)
    {
        const int Times = VenomGrab::TakeOff((UObject*)A.Pawn);
        if (A.bHuman || ++Said <= 20)
            LogLine("[Power] '%s' still had the mark that cancels the powers after %.1f s -- %s (%d).", SafeNameOf(A.PS).c_str(), Now - W.Since, Times ? "taken off" : "could NOT be taken off", Times);
        W.Since = -1.f;
        if (!Times)
            W.Next = Now + 10.f;
    }
}

static void FreeFromVenomGuarded(const FAgent& A, float Now)
{
    static int Faults = 0;
    if (Faults > 5)
        return;
    __try
    {
        FreeFromVenom(A, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Faults++;
    }
}

static void TickPowers(UWorld* World)
{
    const float Now = (float)UGameplayStatics::GetTimeSeconds(World);
    for (size_t i = 0; i < Agents.size(); i++)
    {
        const FAgent A = Agents[i];
        if (A.bNPC && IsKnocked(A.Pawn))
            continue;
        if (A.bHuman)
            GivePowerToPlayer(A);
        if (!A.bNPC && A.PS && A.Pawn->GetHealth() > 0.f)
            FreeFromVenomGuarded(A, Now);
        bool bBoss = A.bNPC && A.PS && (HoldsThe(A, "HighTower_Date_") || HoldsThe(A, "HighTower_Tomato_"));
        if (!A.bNPC && !A.bHuman)
        {
            auto It = Brains.find((void*)A.Ctrl);
            bBoss = It != Brains.end() && It->second.Power && Now < It->second.PowerUntil + 3.f;
            static std::set<void*> Playing;
            if (bBoss)
                Playing.insert((void*)A.Pawn);
            else if (Playing.erase((void*)A.Pawn) && A.Pawn->HasMesh() && A.Pawn->Mesh)
                if (auto Option = FieldFlag((UObject*)A.Pawn->Mesh, "VisibilityBasedAnimTickOption"))
                    if (*Option == 2)
                        *Option = 3;
        }
        if ((A.bHuman || bBoss) && A.PS && A.Pawn->GetHealth() > 0.f)
            TickPowersOfGuarded(A, Now);
    }
}
