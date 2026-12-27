struct FEnd { void* Pawn = nullptr; float Since = 0.f; int Tick = 0, Step = 0, Said = 99; bool bByHand = false; };
static std::map<void*, FEnd> Ends;
static std::map<void*, int> DeathToldAt;

template <class F>
static void ForEachPlayer(AFortGameStateAthena* GameState, F&& Do);

static int BitOf(UObject* On, const char* Name)
{
    auto Prop = On ? On->GetProperty(Name, 0x20000) : nullptr;
    return !Prop ? -1 : (GetFromOffset<uint8>(On, GetFromOffset<uint32>(Prop, Offsets::Offset_Internal)) & Prop->GetFieldMask()) != 0;
}

static bool KillGuarded(AFortPlayerPawnAthena* Pawn, UFunction* Kill, AActor* Ctrl, AActor* By)
{
    __try
    {
        Pawn->Call<void>(Kill, FGameplayTag{}, Ctrl, By);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static void AskForDeath(AFortPlayerControllerAthena* Player, AFortPlayerStateAthena* PS, AFortPlayerPawnAthena* Pawn)
{
    AFortPlayerControllerAthena* Killer = nullptr;
    auto Shot = ShotAtBy.find((void*)Player);
    if (Shot != ShotAtBy.end() && GStormTick - Shot->second.second < 150)
        for (auto& A : Agents)
            if ((void*)A.PS == Shot->second.first)
                Killer = A.Ctrl;
    auto Kill = Pawn->GetFunction("ForceKill");
    const bool bOk = Kill && KillGuarded(Pawn, Kill, (AActor*)Killer, Killer ? (AActor*)Killer->Pawn : nullptr);
    LogLine("[Death] '%s': the death asked for again (%s, killer %s).", SafeNameOf(PS).c_str(), !Kill ? "no such function" : bOk ? "done" : "FAILED", Killer ? SafeNameOf((AFortPlayerStateAthena*)Killer->PlayerState).c_str() : "unknown");
}

static bool DestroyQuietly(AActor* Actor);

static void TakeOldBodies(AFortPlayerStateAthena* PS, AFortPlayerPawnAthena* Pawn, float Now)
{
    struct FBody { TWeakObjectPtr<AActor> Body{ -1, 0 }; float Due = 0.f; std::string Name; };
    static std::map<void*, std::pair<void*, TWeakObjectPtr<AActor>>> Last;
    static std::vector<FBody> Old;
    if (Pawn)
    {
        auto Known = Last.find((void*)PS);
        if (Known == Last.end() || Known->second.first != (void*)Pawn)
        {
            if (Known != Last.end())
            {
                auto Told = DeathToldAt.find((void*)PS);
                FBody Body;
                Body.Body = Known->second.second;
                Body.Due = Now + (Told != DeathToldAt.end() && GStormTick - Told->second < 600 ? 3.f : 0.5f);
                Body.Name = SafeNameOf(PS);
                Old.push_back(Body);
            }
            Last[(void*)PS] = { (void*)Pawn, TWeakObjectPtr<AActor>((AActor*)Pawn) };
        }
    }
    for (size_t i = 0; i < Old.size();)
    {
        if (Now < Old[i].Due)
        {
            i++;
            continue;
        }
        auto Body = (AFortPlayerPawnAthena*)Old[i].Body.Get();
        if (Body && Body != Pawn && Body->GetHealth() <= 0.f)
            LogLine("[Death] An old body of '%s' was still on the map: %s.", Old[i].Name.c_str(), DestroyQuietly((AActor*)Body) ? "taken away" : "NOT taken away");
        Old.erase(Old.begin() + i);
    }
}

static void WatchDeaths(AFortGameStateAthena* GameState, float Now)
{
    if (!bBusDeparted)
        return;
    ForEachPlayer(GameState, [&](AFortPlayerStateAthena* PS, AFortPlayerControllerAthena* Player)
    {
        auto Pawn = (AFortPlayerPawnAthena*)Player->Pawn;
        TakeOldBodies(PS, Pawn, Now);
        auto& E = Ends[(void*)PS];
        if (!Pawn || Pawn->GetHealth() > 0.f)
        {
            if (Pawn)
                E = FEnd{};
            return;
        }
        if (E.Pawn != (void*)Pawn)
        {
            E = FEnd{};
            E.Pawn = (void*)Pawn;
            E.Since = Now;
            E.Tick = GStormTick;
        }
        auto Told = DeathToldAt.find((void*)PS);
        if (E.bByHand || (Told != DeathToldAt.end() && Told->second >= E.Tick - 10))
            return;
        const float Wait = Now - E.Since;
        if (E.Step == 0 && Wait > 0.3f)
        {
            E.Step = 1;
            std::vector<UObject*> Defs;
            EffectsOf(PS->HasAbilitySystemComponent() ? PS->AbilitySystemComponent : nullptr, Defs);
            std::string On;
            for (size_t i = 0; i < Defs.size() && i < 14; i++)
                On += " " + BotObjectName((const UObject*)Defs[i]->Class);
            auto Body = (UObject*)Pawn;
            LogLine("[Death] '%s' is at 0 and the game has not told the death: dead %d, knocked %d, dying %d, can be hurt %d, invulnerable %d, already notified %d | effects:%s.", SafeNameOf(PS).c_str(),
                    (int)IsDeadNow(Pawn), (int)IsKnocked(Pawn), BitOf(Body, "bIsDying"), BitOf(Body, "bCanBeDamaged"), BitOf(Body, "bIsInvulnerable"), BitOf((UObject*)Player, "bClientNotifiedOfPawnDied"), On.c_str());
            AskForDeath(Player, PS, Pawn);
        }
        else if (E.Step == 1 && Wait > 0.6f)
        {
            E.Step = 2;
            if (Pawn->HasbCanBeDamaged())
                Pawn->bCanBeDamaged = true;
            if (Pawn->HasbIsInvulnerable())
                Pawn->bIsInvulnerable = false;
            float Little = 1.f;
            Pawn->SetHealth(Little);
            AskForDeath(Player, PS, Pawn);
            float None = 0.f;
            if (Player->Pawn == Pawn && Pawn->GetHealth() > 0.f)
                Pawn->SetHealth(None);
        }
        else if (E.Step == 2 && Wait > 0.9f)
        {
            E.Step = 3;
            E.bByHand = InfiniteOn();
            LogLine("[Death] '%s': still nothing%s.", SafeNameOf(PS).c_str(), E.bByHand ? ", done by the server: hidden, points taken, countdown" : "");
            if (!E.bByHand)
                return;
            if (auto Hide = Pawn->GetFunction("SetActorHiddenInGame"))
                Pawn->Call<void>(Hide, true);
            if (auto Stop = Pawn->HasCharacterMovement() && Pawn->CharacterMovement ? Pawn->CharacterMovement->GetFunction("DisableMovement") : nullptr)
                Pawn->CharacterMovement->ProcessEvent(Stop, nullptr);
            PlayerDied(PS);
        }
    });
}
