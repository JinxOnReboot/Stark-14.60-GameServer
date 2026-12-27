static std::vector<const UFortItemDefinition*> Ladder;

static void MakeLadder()
{
    if (!Ladder.empty())
        return;
    static const EArm Order[] = { EArm::Assault, EArm::Shotgun, EArm::SMG, EArm::Pistol, EArm::Assault, EArm::Shotgun, EArm::SMG, EArm::Sniper, EArm::Assault, EArm::Special };
    for (int i = 0; i < FConfiguration::ArsenalSteps; i++)
    {
        auto Gun = LateGame::Draw(Order[i % (int)std::size(Order)], (void*)&Ladder, true).Item;
        if (Gun && std::find(Ladder.begin(), Ladder.end(), Gun) == Ladder.end())
            Ladder.push_back(Gun);
    }
    std::string Text;
    for (auto Gun : Ladder)
        Text += " " + BotObjectName((const UObject*)Gun);
    LogLine("[Rules] Arsenal, %zu gun(s):%s", Ladder.size(), Text.c_str());
}

static int ClipOf(const UFortItemDefinition* Def)
{
    auto Gun = Def ? Def->Cast<UFortWeaponItemDefinition>() : nullptr;
    auto Numbers = Gun ? AFortInventory::GetStats(Gun) : nullptr;
    return Numbers ? (int)Numbers->ClipSize : 0;
}

static const UFortItemDefinition* VenomArm()
{
    static auto Def = FConfiguration::bOneShotVenom ? FindItemDefByName(L"/HighTower/Items/Vertigo/CoreBR/WID_HighTower_Vertigo_Punch_CoreBR.WID_HighTower_Vertigo_Punch_CoreBR") : nullptr;
    return Def;
}

static bool SoftVenom()
{
    static bool bDone = false;
    if (bDone)
        return true;
    auto Table = FindObject<UCurveTable>(L"/HighTower/DataTables/HighTowerGameData.HighTowerGameData");
    if (!Table)
        return false;
    static const FName Wanted(L"Default.Hightower.Vertigo.Punch.DamagePawn");
    for (const auto& [Key, Curve] : Table->RowMap)
    {
        auto Row = (FSimpleCurve*)Curve;
        if (Key != Wanted || !Row || !Row->HasKeys())
            continue;
        float Before = 0.f;
        for (auto& Point : Row->Keys)
        {
            Before = Point.Value;
            Point.Value = FConfiguration::OneShotVenomDamage;
        }
        const_cast<UCurveTable*>(Table)->AddToRoot();
        bDone = true;
        LogLine("[Rules] Venom's arm: %.0f damage to people instead of %.0f.", FConfiguration::OneShotVenomDamage, Before);
        break;
    }
    return bDone;
}

void GiveRulesKit(AFortPlayerControllerAthena* Player)
{
    auto Bag = Player ? Player->WorldInventory : nullptr;
    if (!Bag)
        return;
    auto Give = [&](const UFortItemDefinition* Def, int Count, int Clip = 0)
    {
        if (Def && Count > 0)
            Bag->GiveItem(Def, Count, Clip);
    };
    std::string Text;
    auto Hand = [&](const UFortItemDefinition* Def, int Count, int Clip)
    {
        Give(Def, Count, Clip);
        Text += " " + (Def ? std::to_string(Count) + " x " + BotObjectName((const UObject*)Def) : std::string("NOTHING")) + ",";
    };
    if (FConfiguration::OneShot())
    {
        const auto First = LateGame::DrawLong((void*)Player, false).Item, Second = LateGame::DrawLong((void*)Player, false, First).Item;
        Hand(First, 1, ClipOf(First));
        Hand(Second, 1, ClipOf(Second));
        const auto Venom = VenomArm();
        const bool bVenom = Venom && SoftVenom();
        if (bVenom)
            Hand(Venom, 1, ClipOf(Venom));
        else if (FConfiguration::bOneShotVenom)
            LogLine("[Rules] No Venom in the kit: %s.", Venom ? "its damage was not found" : "the item was not found");
        for (auto& Mover : LateGame::Movers(false, FConfiguration::OneShotMovers - (bVenom ? 1 : 0)))
            Hand(Mover.Item, (int)Mover.Count, Mover.Item == LateGame::GrapplerGun() ? (int)FConfiguration::GrapplerClipSize : ClipOf(Mover.Item));
        Give(LateGame::GetAmmo(EAmmoType::Sniper), 60);
        for (auto Gun : { First, Second })
            if (auto Ammo = LateGame::AmmoOf(Gun); Ammo && Ammo != LateGame::GetAmmo(EAmmoType::Sniper))
                Give(Ammo, 40);
        const EFortResourceType Kinds[3] = { EFortResourceType::Wood, EFortResourceType::Stone, EFortResourceType::Metal };
        for (int m = 0; m < 3; m++)
            Give(LateGame::GetResource(Kinds[m]), FConfiguration::OneShotMaterials[m]);
    }
    else
    {
        for (auto Kind : { EFortResourceType::Wood, EFortResourceType::Stone, EFortResourceType::Metal })
            Give(LateGame::GetResource(Kind), 500);
        Hand(LateGame::GrapplerGun(), 1, (int)FConfiguration::GrapplerClipSize);
        for (int i = 0; i < 2; i++)
        {
            const auto Heal = LateGame::GetHeal((void*)Player);
            Hand(Heal.Item, (int)Heal.Count, 0);
        }
    }
    LogLine("[Rules] Kit of a player:%s", Text.c_str());
}

struct FLasting
{
    const wchar_t* Path;
    const char* What;
    UClass* Class = nullptr;
    bool bLooked = false;
};
enum { Lasting_Feet, Lasting_Hop, Lasting_Light, Lasting_NoBuild };
static FLasting Lasting[] = {
    { L"/Game/Athena/Playlists/Low/GE_Low_SetFallImmune.GE_Low_SetFallImmune_C", "the pink effect and no fall damage" },
    { L"/Game/Athena/Items/ForagedItems/LowGravity/GE_CBGA_LowGravity_UsingJump.GE_CBGA_LowGravity_UsingJump_C", "gravity x0.5" },
    { L"/Game/Athena/Items/SpyTech/Ability/GE_LowGrav_LowGravity.GE_LowGrav_LowGravity_C", "the low gravity" },
    { L"/Game/Athena/Items/Quests/HardcoreChallenges/NoBuilding/GE_HCChallenge_NoBuilding.GE_HCChallenge_NoBuilding_C", "no build mode" },
};

static UClass* LastingClass(int Which)
{
    auto& E = Lasting[Which];
    if (E.bLooked)
        return E.Class;
    E.bLooked = true;
    E.Class = const_cast<UClass*>(FindObject<UClass>(E.Path));
    auto Def = E.Class ? E.Class->GetDefaultObj() : nullptr;
    const uint32 Policy = Def ? Def->GetOffset("DurationPolicy") : (uint32)-1, Cues = Def ? Def->GetOffset("GameplayCues") : (uint32)-1;
    if (Which == Lasting_Hop && Policy != (uint32)-1)
        GetFromOffset<uint8>(Def, Policy) = 1;
    if ((Which == Lasting_Hop || Which == Lasting_Light) && Cues != (uint32)-1)
        GetFromOffset<int32>(Def, Cues + 8) = 0;
    if (Which == Lasting_Light && E.Class)
        LogLine("[Rules] Gravity x%.2f and jump x%.2f written in %d of 3 numbers.", FConfiguration::OneShotGravity, FConfiguration::OneShotJump, LowGravity::Set(FConfiguration::OneShotGravity, FConfiguration::OneShotJump));
    LogLine("[Rules] Effect for %s: %s.", E.What, !E.Class ? "MISSING on this build" : Which == Lasting_Hop && Policy == (uint32)-1 ? "found, but it will end" : "ok");
    return E.Class;
}

static bool KeepUnder(const FAgent& A, int Which)
{
    auto Class = LastingClass(Which);
    auto Abilities = A.PS->HasAbilitySystemComponent() ? A.PS->AbilitySystemComponent : nullptr;
    if (!Class || !Abilities)
        return false;
    std::vector<UObject*> Defs;
    EffectsOf(Abilities, Defs);
    static std::map<std::pair<void*, int>, void*> Bodies;
    static std::map<std::pair<void*, int>, int> Tries;
    void*& Body = Bodies[{ (void*)A.PS, Which }];
    for (auto Def : Defs)
        if ((void*)Def->Class == (void*)Class)
        {
            if (Body == (void*)A.Pawn)
            {
                Tries[{ (void*)A.Pawn, Which }] = 0;
                return true;
            }
            RemoveEffect(Abilities, Def);
            break;
        }
    Body = (void*)A.Pawn;
    if (++Tries[{ (void*)A.Pawn, Which }] > 12)
        return false;
    Abilities->BP_ApplyGameplayEffectToSelf(Class, 1.f, Abilities->MakeEffectContext());
    static int Said = 0;
    if (A.bHuman || ++Said <= 6)
        LogLine("[Rules] '%s' gets %s.", SafeNameOf(A.PS).c_str(), Lasting[Which].What);
    return false;
}

static float LegsValue(const FAgent& A, const char* Name)
{
    auto Legs = A.Pawn->HasCharacterMovement() ? (UObject*)A.Pawn->CharacterMovement : nullptr;
    const uint32 At = Legs ? Legs->GetOffset(Name) : (uint32)-1;
    return At == (uint32)-1 ? -1.f : GetFromOffset<float>(Legs, At);
}

static void SayRealGravity()
{
    auto Class = FindObject<UClass>(L"/Game/Athena/Playlists/Low/Mutator_Low.Mutator_Low_C");
    auto Def = Class ? Class->GetDefaultObj() : nullptr;
    const uint32 At = Def ? Def->GetOffset("CustomGravityData") : (uint32)-1;
    if (At == (uint32)-1)
    {
        LogLine("[Rules] The gravity of the real One Shot cannot be read (%s).", Def ? "no field" : "no mutator");
        return;
    }
    std::string Text;
    for (int i = 0; i < 8; i++)
    {
        char One[32];
        snprintf(One, sizeof(One), " %.3f", GetFromOffset<float>(Def, At + i * 4));
        Text += One;
    }
    LogLine("[Rules] The gravity of the real One Shot, field by field:%s.", Text.c_str());
}

static float WeightOf(const FAgent& A)
{
    auto Legs = A.Pawn->HasCharacterMovement() ? (UObject*)A.Pawn->CharacterMovement : nullptr;
    auto Fn = Legs ? Legs->GetFunction("GetGravityZ") : nullptr;
    return Fn ? fabsf(Legs->Call<float>(Fn)) : -1.f;
}

static bool GravityNumber(const FAgent& A, float& Base, float& Now)
{
    auto System = A.PS->HasAbilitySystemComponent() ? (UObject*)A.PS->AbilitySystemComponent : nullptr;
    const uint32 ListAt = System ? System->GetOffset("SpawnedAttributes") : (uint32)-1;
    if (ListAt == (uint32)-1)
        return false;
    auto& Sets = GetFromOffset<TArray<UObject*>>(System, ListAt);
    for (int i = 0; i < Sets.Num() && i < 64; i++)
    {
        const uint32 At = Sets[i] ? Sets[i]->GetOffset("GravityZScale") : (uint32)-1;
        if (At == (uint32)-1)
            continue;
        Base = GetFromOffset<float>(Sets[i], At + 8);
        Now = GetFromOffset<float>(Sets[i], At + 12);
        return true;
    }
    return false;
}

static bool TakeGravityBack(const FAgent& A)
{
    auto Abilities = A.PS->HasAbilitySystemComponent() ? A.PS->AbilitySystemComponent : nullptr;
    std::vector<UObject*> Defs;
    EffectsOf(Abilities, Defs);
    bool bTaken = false;
    for (auto Def : Defs)
        for (int Which : { (int)Lasting_Hop, (int)Lasting_Light })
            if (Lasting[Which].Class && (void*)Def->Class == (void*)Lasting[Which].Class)
                bTaken |= RemoveEffect(Abilities, Def);
    return bTaken;
}

static bool MayFloat(const FAgent& A, float Now)
{
    struct FUp { float Since = -1.f, Next = 0.f, Usual = 0.f, Say = 0.f; bool bHeavy = false, bNever = false; };
    static std::map<void*, FUp> Ups;
    auto& U = Ups[(void*)A.Pawn];
    if (U.bNever)
        return false;
    if (Now < U.Next)
        return !U.bHeavy && !A.bInAir;
    U.Next = Now + 0.25f;

    if (A.bInAir)
    {
        U.Since = -1.f;
        U.bHeavy = false;
        if (TakeGravityBack(A) && A.bHuman)
            LogLine("[Rules] '%s' flies: the usual gravity until the ground.", SafeNameOf(A.PS).c_str());
        return false;
    }
    auto Legs = A.Pawn->HasCharacterMovement() ? A.Pawn->CharacterMovement : nullptr;
    const bool bFalls = Legs && Legs->HasMovementMode() && Legs->MovementMode == 3;
    if (!bFalls)
    {
        U.Since = -1.f;
        U.bHeavy = false;
    }
    else if (U.Since < 0.f)
        U.Since = Now;
    else if (!U.bHeavy && Now - U.Since > FConfiguration::OneShotMostSecondsUp)
    {
        U.bHeavy = true;
        TakeGravityBack(A);
        static int Said = 0;
        if (A.bHuman || ++Said <= 10)
            LogLine("[Rules] '%s' is up for %.1f s (gravity %.0f): the usual gravity until the ground.", SafeNameOf(A.PS).c_str(), Now - U.Since, WeightOf(A));
    }

    if (A.bHuman)
    {
        const float Weight = WeightOf(A);
        float Base = 0.f, Current = 0.f;
        const bool bNumber = GravityNumber(A, Base, Current);
        if (Weight > U.Usual)
            U.Usual = Weight;
        const bool bTooLight = (U.Usual > 1.f && Weight >= 0.f && Weight < U.Usual * FConfiguration::OneShotLeastGravity)
                            || (bNumber && Base > 0.f && Current < Base * FConfiguration::OneShotLeastGravity);
        if (Now >= U.Say || bTooLight)
        {
            U.Say = Now + (U.Say <= 0.f ? 3.f : 20.f);
            LogLine("[Rules] '%s': gravity %.0f (usual %.0f), number %.2f of %.2f, jump %.0f, %s.", SafeNameOf(A.PS).c_str(), Weight, U.Usual, Current, Base, LegsValue(A, "JumpZVelocity"),
                    bFalls ? "in the air" : "on the ground");
        }
        if (bTooLight && !FConfiguration::bOneShotBigJumps)
        {
            U.bNever = true;
            TakeGravityBack(A);
            LogLine("[Rules] That is far too low: '%s' keeps the usual gravity.", SafeNameOf(A.PS).c_str());
            return false;
        }
    }
    return !U.bHeavy;
}

static void LetAimInTheAir(const FAgent& A, float Now)
{
    static std::map<void*, float> Next;
    static float NextGuns = 0.f;
    if (!FConfiguration::bAimInTheAir || !A.bHuman || Now < Next[(void*)A.Pawn])
        return;
    Next[(void*)A.Pawn] = Now + 3.f;
    const bool bPerson = AirAim::Person((UObject*)A.Pawn);
    if (Now >= NextGuns)
    {
        NextGuns = Now + 20.f;
        const int Count = AirAim::Guns();
        static int Said = 0;
        if (++Said <= 3)
            LogLine("[Rules] Aiming in the air: person %s, %d gun(s).", bPerson ? "ok" : "NO SWITCH", Count);
    }
    SendTo(A.Ctrl, "STARK|ONESHOT");
}

static void KeepFloating(const FAgent& A, float Now)
{
    LetAimInTheAir(A, Now);
    if (FConfiguration::bOneShotFloats && !MayFloat(A, Now))
        return;
    static std::map<void*, float> Next, Ready;
    float& When = Next[(void*)A.Pawn];
    if (!FConfiguration::bOneShotFloats || Now < When || A.bInAir)
        return;
    When = Now + 1.f;
    static bool bRead = false;
    if (!std::exchange(bRead, true))
        SayRealGravity();
    KeepUnder(A, Lasting_Feet);
    int Which = FConfiguration::bOneShotBigJumps ? Lasting_Hop : Lasting_Light;
    if (!LastingClass(Which))
        Which = Which == Lasting_Hop ? Lasting_Light : Lasting_Hop;
    static int Said = 0;
    if (KeepUnder(A, Which) && Said < 8 && Ready.emplace((void*)A.Pawn, Now).second)
    {
        Said++;
        LogLine("[Rules] '%s' floats: gravity scale %.2f, jump %.0f.", SafeNameOf(A.PS).c_str(), LegsValue(A, "GravityScale"), LegsValue(A, "JumpZVelocity"));
    }
}

static void KeepFragile(const FAgent& A)
{
    float Most = FConfiguration::OneShotHealth, None = 0.f;
    if (A.Pawn->GetMaxHealth() > Most + 0.5f)
    {
        A.Pawn->SetMaxHealth(Most);
        static bool bSaid = false;
        if (!bSaid)
            LogLine("[Rules] One Shot: the most health of '%s' is now %.0f.", SafeNameOf(A.PS).c_str(), A.Pawn->GetMaxHealth());
        bSaid = true;
    }
    if (A.Pawn->GetHealth() > Most + 0.5f)
        A.Pawn->SetHealth(Most);
    if (A.Pawn->GetShield() > 0.5f)
        A.Pawn->SetShield(None);
}

static void GiveStep(const FAgent& A, const UFortItemDefinition* Want)
{
    auto Bag = A.bHuman ? A.Ctrl->WorldInventory : BagOf(A);
    if (!Bag || !Want)
        return;
    auto Found = FindInBag(Bag, Want);
    std::vector<FGuid> Others;
    for (int i = 0; i < Bag->Inventory.ItemInstances.Num(); i++)
    {
        auto Item = Bag->Inventory.ItemInstances[i];
        if (Item && Item->HasItemEntry() && Item->ItemEntry.ItemDefinition != Want && LateGame::KindOf(Item->ItemEntry.ItemDefinition) != EArm::None)
            Others.push_back(Item->ItemEntry.ItemGuid);
    }
    const int Clip = ClipOf(Want);
    const bool bNew = !Found;
    if (bNew)
        Found = Bag->GiveItem(Want, 1, Clip);
    if (!Found)
        return;
    FGuid Guid = Found->ItemEntry.ItemGuid;
    if (A.bHuman)
    {
        if (auto Ammo = LateGame::AmmoOf(Want))
        {
            const int Full = (std::max)(20, Clip * 5);
            auto Rounds = FindInBag(Bag, Ammo);
            if (!Rounds)
                Bag->GiveItem(Ammo, Full);
            else if (bNew ? Rounds->ItemEntry.Count < Full : Rounds->ItemEntry.Count < (std::max)(1, Clip))
            {
                int32 Count = Full;
                Rounds->ItemEntry.Count = Count;
                Bag->Update(&Rounds->ItemEntry);
            }
        }
        if (bNew)
        {
            A.Ctrl->ServerExecuteInventoryItem(Guid);
            A.Ctrl->ClientEquipItem(Guid, true);
        }
    }
    else if (bNew)
        Equip(Brains[(void*)A.Ctrl], A, Want);
    for (auto& Other : Others)
        Bag->Remove(Other);
}

static void ArsenalStep(AFortGameStateAthena* GameState, const FAgent& A)
{
    static std::map<void*, int> Known;
    MakeLadder();
    if (Ladder.empty() || !A.PS->HasKillScore())
        return;
    const int Kills = (int)A.PS->KillScore, Count = (int)Ladder.size(), Step = Kills % Count;
    auto Before = Known.find((void*)A.PS);
    const bool bMore = Before != Known.end() && Kills > Before->second;
    GiveStep(A, Ladder[(size_t)Step]);
    if (bMore)
    {
        if (Kills / Count > Before->second / Count)
            Announce(GameState, "ARSENALWON", OneField(SafeNameOf(A.PS)));
        else if (A.bHuman)
            SendTo(A.Ctrl, "STARK|SAY|GUN|" + std::to_string(Step + 1) + "/" + std::to_string(Count));
        static int Said = 0;
        if (A.bHuman || ++Said <= 20)
            LogLine("[Rules] '%s' has %d elimination(s): gun %d of %d, %s.", SafeNameOf(A.PS).c_str(), Kills, Step + 1, Count, BotObjectName((const UObject*)Ladder[(size_t)Step]).c_str());
    }
    Known[(void*)A.PS] = Kills;
}

static bool bLobbyRules = false;

static void RulesInTheLobby(float Now)
{
    static std::map<void*, float> Seen;
    if (!FConfiguration::OneShot() && !FConfiguration::NoBuild())
        return;
    bLobbyRules = true;
    for (size_t i = 0; i < Agents.size(); i++)
    {
        const FAgent A = Agents[i];
        if (A.bNPC || !A.PS || !A.Ctrl || A.Pawn->GetHealth() <= 0.f)
            continue;
        float& Since = Seen.emplace((void*)A.Pawn, Now).first->second;
        if (Now - Since < 2.f)
            continue;
        if (FConfiguration::OneShot())
        {
            KeepFragile(A);
            KeepFloating(A, Now);
        }
        else if (A.bHuman)
        {
            KeepUnder(A, Lasting_NoBuild);
            Since = Now - 1.f;
        }
    }
}

static void LeaveTheLobby(AFortGameStateAthena* GameState)
{
    int Taken = 0;
    for (int i = 0; i < GameState->PlayerArray.Num(); i++)
    {
        auto PS = (AFortPlayerStateAthena*)GameState->PlayerArray[i];
        auto Abilities = PS && PS->HasAbilitySystemComponent() ? PS->AbilitySystemComponent : nullptr;
        std::vector<UObject*> Defs;
        EffectsOf(Abilities, Defs);
        for (auto Def : Defs)
            for (auto& E : Lasting)
                if (E.Class && (void*)Def->Class == (void*)E.Class && RemoveEffect(Abilities, Def))
                    Taken++;
    }
    LogLine("[Rules] The bus leaves: %d effect(s) of the lobby taken back.", Taken);
}

static void TickRules(AFortGameStateAthena* GameState, float Now)
{
    static float Next = 0.f, NextPing = 0.f, SayAt = -1.f;
    if ((!FConfiguration::Rules && !FConfiguration::bHeadsOnly) || Now < Next)
        return;
    Next = Now + 0.25f;
    if (!bBusDeparted)
    {
        RulesInTheLobby(Now);
        return;
    }
    if (std::exchange(bLobbyRules, false))
        LeaveTheLobby(GameState);
    if (SayAt < 0.f)
        SayAt = Now + 6.f;
    else if (SayAt > 0.f && Now >= SayAt)
    {
        SayAt = 0.f;
        if (FConfiguration::Rules)
            Announce(GameState, "RULES", std::to_string(FConfiguration::Rules));
        if (FConfiguration::bHeadsOnly)
            Announce(GameState, "HEADS");
    }
    if (!IsInfinite() && Now >= NextPing)
    {
        NextPing = Now + 1.f;
        ForEachPlayer(GameState, [&](AFortPlayerStateAthena*, AFortPlayerControllerAthena* Player) { SendTo(Player, "STARK|SAY"); });
    }
    if (!FConfiguration::OneGunOnly() && !FConfiguration::NoBuild())
        return;
    static std::map<void*, int> Lives;
    for (size_t i = 0; i < Agents.size(); i++)
    {
        const FAgent A = Agents[i];
        if (A.bNPC || !A.PS || !A.Ctrl || A.Pawn->GetHealth() <= 0.f)
            continue;
        if (!A.bHuman && !BotHasLanded((void*)A.Pawn))
            continue;
        if (FConfiguration::NoBuild())
        {
            static std::map<void*, float> Look;
            if (A.bHuman && Now >= Look[(void*)A.Pawn])
            {
                Look[(void*)A.Pawn] = Now + 1.f;
                KeepUnder(A, Lasting_NoBuild);
            }
            continue;
        }
        if (FConfiguration::OneShot())
        {
            KeepFragile(A);
            KeepFloating(A, Now);
            if (A.bHuman && !FConfiguration::bLateGame)
            {
                auto& Life = Lives[(void*)A.Pawn];
                if (A.bInAir && Life == 0)
                    Life = 1;
                else if (!A.bInAir && Life == 1)
                {
                    Life = 2;
                    GiveRulesKit(A.Ctrl);
                }
            }
        }
        else if (!A.bHuman || !A.bInAir)
            ArsenalStep(GameState, A);
    }
}

static void TickRulesGuarded(AFortGameStateAthena* GameState, float Now)
{
    static int RulesFaults = 0;
    if (RulesFaults > 20)
        return;
    __try
    {
        TickRules(GameState, Now);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        if (++RulesFaults <= 5 || RulesFaults == 21)
            LogLine("[Rules] A mistake was caught (%d).", RulesFaults);
    }
}
