struct FScan { TWeakObjectPtr<UObject> Ability{ -1, 0 }; float At = 0.f; };
static std::vector<FScan> Scans;
static void (*ScanBeginsOG)(UObject*, FFrame&, void*) = nullptr;

static void ScanBegins(UObject* Context, FFrame& Stack, void* Ret)
{
    if (ScanBeginsOG)
        ScanBeginsOG(Context, Stack, Ret);
    auto World = UWorld::GetWorld();
    if (!Context || !World)
        return;
    float Delay = 1.f;
    if (auto Sweep = (float*)FieldFlag(Context, "SweepDelay"))
        if (*Sweep > 0.f && *Sweep < 4.f)
            Delay = *Sweep;
    FScan S;
    S.Ability = TWeakObjectPtr<UObject>(Context);
    S.At = (float)UGameplayStatics::GetTimeSeconds(World) + Delay;
    Scans.push_back(S);
}

static void ListenForScans()
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    auto Class = const_cast<UClass*>(FindObject<UClass>(L"/Game/Abilities/Player/Interrogation/GAB_InterrogatePlayer_Reveal.GAB_InterrogatePlayer_Reveal_C"));
    auto Template = Class ? Class->GetDefaultObj() : nullptr;
    auto Fn = Template ? Template->GetFunction("K2_ActivateAbilityFromEvent") : nullptr;
    if (Fn)
    {
        Class->AddToRoot();
        Hooking::ExecHook(Fn, ScanBegins, ScanBeginsOG);
    }
    LogLine("[Scan] Shaking down a guard %s.", Fn ? "is being listened to" : "can NOT be listened to");
}

static int BaseOf(int Unit)
{
    if (Unit == Unit_Wolverine)
        return 3;
    if (Unit == Unit_IronMan || Unit == Unit_Stark)
        return 1;
    return Unit >= Unit_Midas ? 2 : 0;
}

struct FShownGuards { TWeakObjectPtr<UObject> Player{ -1, 0 }; std::vector<TWeakObjectPtr<AActor>> Guards; float Until = 0.f, NextSend = 0.f; };
static std::vector<FShownGuards> ShownGuards;

static void SendMarks(FShownGuards& S, float Now)
{
    auto Player = (AFortPlayerControllerAthena*)S.Player.Get();
    if (!Player)
        return;
    std::string Text = "STARK|MARKS|";
    int Sent = 0;
    for (auto& G : S.Guards)
    {
        auto Pawn = Now < S.Until ? (AFortPlayerPawnAthena*)G.Get() : nullptr;
        if (!Pawn || Pawn->GetHealth() <= 0.f || Sent >= 20)
            continue;
        const V3 At = ToV(Pawn->K2_GetActorLocation());
        char One[48];
        snprintf(One, sizeof(One), "%s%.0f,%.0f,%.0f", Sent++ ? ";" : "", At.X, At.Y, At.Z);
        Text += One;
    }
    const std::wstring Wide(Text.begin(), Text.end());
    Player->ClientMessage(FString(Wide.c_str()), FName(), 1.f);
}

static void MarkThem(UObject* Ability)
{
    auto Asked = (AFortPlayerPawnAthena*)FieldObject(Ability, "InterrogatedPlayer");
    auto Player = FieldObject(Ability, "PlayerController");
    if (!Asked || !Player)
    {
        LogLine("[Scan] Nobody to ask (guard %s, player %s).", Asked ? "ok" : "MISSING", Player ? "ok" : "MISSING");
        return;
    }
    const FUnit* Told = nullptr;
    for (auto& U : Units)
        if (U.Pawn.Get() == Asked)
            Told = &U;
    if (!Told)
        return;

    std::vector<AActor*> Marked;
    const V3 From = ToV(Asked->K2_GetActorLocation());
    double Furthest = 0.0;
    for (auto& U : Units)
    {
        auto Pawn = U.State == 2 && !U.bHacked ? U.Pawn.Get() : nullptr;
        if (!Pawn || Pawn == Asked || BaseOf(U.Route.Unit) != BaseOf(Told->Route.Unit) || Pawn->GetHealth() <= 0.f)
            continue;
        const double D = Dist3D(From, ToV(Pawn->K2_GetActorLocation()));
        if (D > (double)FConfiguration::ScanRadius)
            continue;
        Furthest = (std::max)(Furthest, D);
        Marked.push_back((AActor*)Pawn);
    }
    if (Marked.empty())
    {
        LogLine("[Scan] %s was shaken down: nobody left in his base.", SpecOf(*Told).Name);
        return;
    }

    std::sort(Marked.begin(), Marked.end(), [&](AActor* A, AActor* B) { return Dist3D(From, ToV(A->K2_GetActorLocation())) < Dist3D(From, ToV(B->K2_GetActorLocation())); });
    for (size_t i = 0; i < ShownGuards.size();)
        if (ShownGuards[i].Player.Get() == Player)
            ShownGuards.erase(ShownGuards.begin() + i);
        else
            i++;
    FShownGuards S;
    S.Player = TWeakObjectPtr<UObject>(Player);
    S.Until = (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld()) + FConfiguration::ScanSeconds;
    for (auto Pawn : Marked)
        S.Guards.push_back(TWeakObjectPtr<AActor>(Pawn));
    ShownGuards.push_back(S);
    LogLine("[Scan] %s was shaken down: %d of his base shown for %.0f s (furthest %.0f m).", SpecOf(*Told).Name, (int)Marked.size(), FConfiguration::ScanSeconds, Furthest / 100.0);
}

static void MarkThemGuarded(UObject* Ability)
{
    __try
    {
        MarkThem(Ability);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        LogLine("[Scan] fault while marking the guards -- skipped.");
    }
}

static void TickScans(UWorld* World)
{
    if (Units.empty())
        return;
    ListenForScans();
    const float Now = (float)UGameplayStatics::GetTimeSeconds(World);
    for (size_t i = 0; i < Scans.size();)
    {
        if (Now < Scans[i].At)
        {
            i++;
            continue;
        }
        auto Ability = Scans[i].Ability.Get();
        Scans.erase(Scans.begin() + i);
        if (Ability)
            MarkThemGuarded(Ability);
    }
    for (size_t i = 0; i < ShownGuards.size();)
    {
        auto& S = ShownGuards[i];
        if (Now >= S.NextSend)
        {
            S.NextSend = Now + 0.4f;
            SendMarks(S, Now);
        }
        if (Now >= S.Until && S.NextSend > S.Until + 0.4f)
            ShownGuards.erase(ShownGuards.begin() + i);
        else
            i++;
    }
}
