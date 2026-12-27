enum { Leap_None, Leap_Pad, Leap_Push, Leap_Hook, Leap_Shock };
static const char* LeapNames[] = { "nothing", "a crash pad", "an impulse grenade", "the grappler", "a shockwave grenade" };
static struct FLeapStats { int Pads = 0, Pushes = 0, Hooks = 0, ByGame = 0, ByUs = 0; } Leaps;

static int SwitchBit(UObject* O, const char* Name, bool bOn);

static const UFortItemDefinition* LeapItem(int Tool)
{
    return Tool == Leap_Pad ? LateGame::CrashPad() : Tool == Leap_Push ? LateGame::ImpulseGrenade() : Tool == Leap_Hook ? LateGame::GrapplerGun() : Tool == Leap_Shock ? LateGame::ShockwaveGrenade() : nullptr;
}

static void OneShotKit(FBrain& B, const FAgent& A, float Now)
{
    if (Now < B.Leap.NextRefill)
        return;
    B.Leap.NextRefill = Now + (float)Rnd(35.0, 50.0);
    auto Bag = BagOf(A);
    if (!Bag)
        return;
    auto Give = [&](const UFortItemDefinition* Def, int Count)
    {
        if (!Def || FindInBag(Bag, Def))
            return;
        int Clip = 0;
        if (auto Gun = Def->Cast<UFortWeaponItemDefinition>())
            if (auto GunStats = AFortInventory::GetStats(Gun))
                Clip = GunStats->ClipSize;
        Bag->GiveItem(Def, Count, Clip);
    };
    auto GiveGrenades = [&](int Count)
    {
        if (!FindInBag(Bag, LateGame::ImpulseGrenade()) && !FindInBag(Bag, LateGame::ShockwaveGrenade()))
            Give(Chance(0.5) ? LateGame::ImpulseGrenade() : LateGame::ShockwaveGrenade(), Count);
    };
    if (FConfiguration::NoBuild())
    {
        Give(LateGame::CrashPad(), FConfiguration::NoBuildPads);
        GiveGrenades(FConfiguration::NoBuildGrenades);
        return;
    }
    int Guns = 0;
    const UFortItemDefinition* First = nullptr;
    std::vector<FGuid> Others;
    ForEachItem(A, [&](UFortWorldItem* Item, const FItemInfo& I)
    {
        if (!IsGun(I.Kind))
            return;
        if (LateGame::KillsInOne(Item->ItemEntry.ItemDefinition))
        {
            Guns++;
            First = Item->ItemEntry.ItemDefinition;
        }
        else
            Others.push_back(Item->ItemEntry.ItemGuid);
    });
    if (!Others.empty())
    {
        LetGo(B, A);
        B.Held = nullptr;
        for (auto& Guid : Others)
            Bag->Remove(Guid);
    }
    for (; Guns < 2; Guns++)
    {
        const auto Gun = LateGame::DrawLong(nullptr, true, First).Item;
        Give(Gun, 1);
        First = Gun;
    }
    int Has = 0;
    for (auto Def : { LateGame::CrashPad(), LateGame::ImpulseGrenade(), LateGame::ShockwaveGrenade(), LateGame::GrapplerGun() })
        Has += Def && FindInBag(Bag, Def) ? 1 : 0;
    for (auto& Mover : LateGame::Movers(true, 4))
        if (Has < FConfiguration::OneShotMovers && Mover.Item && !FindInBag(Bag, Mover.Item))
        {
            Give(Mover.Item, (int)Mover.Count);
            Has++;
        }
}

static void Scope(FBrain& B, const FAgent& A, bool bOn)
{
    if (B.bScope == bOn)
        return;
    B.bScope = bOn;
    const int Before = SwitchBit((UObject*)A.Pawn, "bIsTargeting", bOn);
    static int Said = 0;
    if (bOn && ++Said <= 5)
    {
        auto Gun = A.Pawn->HasCurrentWeapon() ? (UObject*)A.Pawn->CurrentWeapon : nullptr;
        auto Fn = Gun ? Gun->GetFunction("GetIsTargeting") : nullptr;
        LogLine("[Scope] '%s' aims: field on the pawn %s, the gun says %s.", SafeNameOf(A.PS).c_str(), Before < 0 ? "MISSING" : "ok", !Fn ? "nothing" : Gun->Call<bool>(Fn) ? "yes" : "no");
    }
}

static bool OnItsFeet(const FAgent& A)
{
    auto Legs = A.Pawn->HasCharacterMovement() ? A.Pawn->CharacterMovement : nullptr;
    return Legs && Legs->HasMovementMode() && Legs->MovementMode == 1;
}

static bool BotLeaps(void* Controller)
{
    auto It = Brains.find(Controller);
    if (It == Brains.end() || It->second.Leap.FlyUntil <= 0.f)
        return false;
    const float Now = (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
    if (Now < It->second.Leap.FlyUntil + 2.5f)
        return true;
    auto Pawn = Now < It->second.Leap.FlyUntil + 9.f ? (AFortPlayerPawnAthena*)((AFortPlayerControllerAthena*)Controller)->Pawn : nullptr;
    auto Legs = Pawn && Pawn->HasCharacterMovement() ? Pawn->CharacterMovement : nullptr;
    return Legs && Legs->HasMovementMode() && Legs->MovementMode == 3;
}

static void LeapArc(int Tool, double& Apex, double& Forward)
{
    Apex = Tool == Leap_Pad ? 950.0 : Tool == Leap_Push ? 420.0 : Tool == Leap_Shock ? 620.0 : 520.0;
    Forward = Tool == Leap_Pad ? 550.0 : Tool == Leap_Push ? 1500.0 : Tool == Leap_Shock ? 2000.0 : 2100.0;
}

static bool StartLeap(FBrain& B, const FAgent& A, int Tool, double Yaw, float Now)
{
    if (auto Bag = BagOf(A); LeapItem(Tool) && !FindInBag(Bag, LeapItem(Tool)))
        for (int Other : { Leap_Shock, Leap_Push, Leap_Hook, Leap_Pad })
            if (LeapItem(Other) && FindInBag(Bag, LeapItem(Other)))
            {
                Tool = Other;
                break;
            }
    auto Item = LeapItem(Tool);
    if (!Item || B.Leap.Step != 0 || B.bFiring || B.HealItem || !OnItsFeet(A) || !FindInBag(BagOf(A), Item))
        return false;
    double Apex, Forward;
    LeapArc(Tool, Apex, Forward);
    V3 Head = A.Loc, Above = A.Loc;
    Head.Z += 100.0;
    Above.Z += Apex + 150.0;
    if (LookAlong((AActor*)A.Pawn, Head, Above).bHit)
        return false;
    V3 Front = Ahead(A.Loc, Yaw, Forward * 0.5);
    Front.Z += Apex * 0.8;
    if (LookAlong((AActor*)A.Pawn, Head, Front).bHit)
        return false;
    FVector Centre{};
    float Radius = 0.f;
    if (auto GameMode = (AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode; GameMode && GetSafeZoneCircle(GameMode, Centre, Radius) && Radius > 500.f)
    {
        const double Before = Dist2D(A.Loc, ToV(Centre)), After = Dist2D(Ahead(A.Loc, Yaw, Forward * 1.8), ToV(Centre));
        if (After > Radius * 0.93 && After > Before)
            return false;
    }
    if (!Equip(B, A, Item))
        return false;
    Scope(B, A, false);
    Crouch(B, A, false);
    BotStopAiming((::AAIController*)A.Ctrl);
    auto Held = FindInBag(BagOf(A), Item);
    B.Leap.Tool = Tool;
    B.Leap.Step = 1;
    B.Leap.Item = Item;
    B.Leap.Count = Held ? (int)Held->ItemEntry.Count : 0;
    B.Leap.Yaw = Yaw;
    B.Leap.At = Now + 0.2f;
    return true;
}

static bool TickLeap(FBrain& B, const FAgent& A, float Now)
{
    FLeap& P = B.Leap;
    if (P.Step == 0)
        return false;
    FaceYaw(A, P.Yaw, P.Tool == Leap_Hook ? 28.0 : -85.0);
    const V3 Speed = A.Pawn->HasCharacterMovement() && A.Pawn->CharacterMovement && A.Pawn->CharacterMovement->HasVelocity() ? ToV(A.Pawn->CharacterMovement->Velocity) : V3{};
    const bool bByGame = P.Step == 3 && (P.Tool == Leap_Hook ? Dist3D(Speed, V3{}) > 1100.0 : Speed.Z > 600.0);
    if (Now < P.At && !bByGame)
        return true;
    if (P.Step == 1)
    {
        if (BotIsHoldingAWeapon(A.Pawn))
        {
            if (auto Charges = WeaponAmmoCount((AActor*)A.Pawn->CurrentWeapon))
                if (*Charges <= 0)
                    *Charges = 1;
            A.Pawn->PawnStartFire(0);
        }
        P.Step = 2;
        P.At = Now + 0.12f;
        return true;
    }
    if (P.Step == 2)
    {
        A.Pawn->PawnStopFire(0);
        P.Step = 3;
        P.At = Now + (P.Tool == Leap_Push || P.Tool == Leap_Shock ? 0.5f : P.Tool == Leap_Pad ? 0.35f : 0.2f);
        return true;
    }

    P.Step = 0;
    double Gravity = 980.0, Apex, Forward;
    if (auto Fn = A.Pawn->CharacterMovement ? A.Pawn->CharacterMovement->GetFunction("GetGravityZ") : nullptr)
        Gravity = fabs((double)A.Pawn->CharacterMovement->Call<float>(Fn));
    if (!(Gravity > 100.0 && Gravity < 10000.0))
        Gravity = 980.0;
    LeapArc(P.Tool, Apex, Forward);
    Forward *= (std::min)(1.0, sqrt(Gravity / 980.0));
    const double Up = sqrt(2.0 * Gravity * Apex);
    if (!bByGame)
    {
        const V3 Way = Ahead(V3{}, P.Yaw, Forward);
        A.Pawn->LaunchCharacterJump(FVector(Way.X, Way.Y, Up), true, true, true, true);
    }
    P.FlyUntil = Now + (float)(2.0 * Up / Gravity) + 0.3f;
    (bByGame ? Leaps.ByGame : Leaps.ByUs)++;
    (P.Tool == Leap_Pad ? Leaps.Pads : P.Tool == Leap_Hook ? Leaps.Hooks : Leaps.Pushes)++;

    auto Bag = BagOf(A);
    auto Left = FindInBag(Bag, P.Item);
    if (P.Tool != Leap_Hook && Left && (int)Left->ItemEntry.Count >= P.Count)
        TakeOne(Bag, Left);

    B.Held = nullptr;
    B.NextSwap = 0.f;
    B.NextShot = (std::max)(B.NextShot, Now + 0.45f);
    B.Move.Yaw = P.Yaw;
    B.Move.bYaw = true;
    B.StrafeUntil = P.FlyUntil;
    B.Move.IgnoreCliffsUntil = P.FlyUntil + 1.f;
    static int Said = 0;
    if (++Said <= 40 || Said % 50 == 0)
        LogLine("[Leap] '%s' uses %s: thrown by %s, %.1f m up. So far %d pad(s), %d grenade(s), %d hook(s), %d by the game.", SafeNameOf(A.PS).c_str(), LeapNames[P.Tool], bByGame ? "the game" : "us", Apex / 100.0,
                Leaps.Pads, Leaps.Pushes, Leaps.Hooks, Leaps.ByGame);
    return false;
}

static void LeapInAFight(FBrain& B, const FAgent& A, const FAgent& T, double Distance, float Now)
{
    if (!FConfiguration::Leaping() || !B.bSees || Now < B.Leap.Next || B.Leap.Step != 0)
        return;
    const bool bHurt = Now - B.HurtAt < 1.f;
    if (!bHurt && !(B.ReloadUntil > Now || B.NextShot > Now + 0.6f))
        return;
    B.Leap.Next = Now + (float)Rnd(1.5, 3.0);
    const double Often = FConfiguration::OneShot() ? 1.0 : 0.5;
    if (!Chance(Often * (bHurt ? 0.9 : B.Level == 2 ? 0.75 : B.Level == 1 ? 0.5 : 0.25)))
        return;
    const double Towards = YawTo(A.Loc, T.Loc), Side = Chance(0.5) ? 1.0 : -1.0;
    const int Roll = rand() % 100;
    int Tool;
    double Turn;
    if (Distance > 5000.0)
    {
        Tool = Roll < 60 ? Leap_Hook : Leap_Push;
        Turn = Rnd(20.0, 45.0);
    }
    else if (Distance < 1500.0)
    {
        Tool = Roll < 50 ? Leap_Pad : Leap_Push;
        Turn = Rnd(120.0, 170.0);
    }
    else
    {
        Tool = Roll < 45 ? Leap_Pad : Roll < 80 ? Leap_Push : Leap_Hook;
        Turn = Rnd(65.0, 115.0);
    }
    if (StartLeap(B, A, Tool, WrapYaw(Towards + Side * Turn), Now) || StartLeap(B, A, Tool, WrapYaw(Towards - Side * Turn), Now))
        B.Leap.Next = Now + (float)((B.Level == 2 ? Rnd(3.5, 7.0) : B.Level == 1 ? Rnd(6.0, 11.0) : Rnd(12.0, 20.0)) / Often);
}

static void LeapOnTheWay(FBrain& B, const FAgent& A, float Now)
{
    if (!FConfiguration::Leaping() || Now < B.Leap.Next || B.Leap.Step != 0 || !B.Move.bGoal || Dist2D(A.Loc, B.Move.Goal) < 3000.0)
        return;
    B.Leap.Next = Now + (float)(FConfiguration::OneShot() ? Rnd(7.0, 20.0) : Rnd(18.0, 45.0));
    const int Roll = rand() % 100;
    StartLeap(B, A, Roll < 60 ? Leap_Hook : Roll < 85 ? Leap_Push : Leap_Pad, WrapYaw(YawTo(A.Loc, B.Move.Goal) + Rnd(-15.0, 15.0)), Now);
}

static bool LeapOut(FBrain& B, const FAgent& A, float Now)
{
    const double First = Rnd(0.0, 360.0);
    for (int i = 0; i < 8; i++)
        if (StartLeap(B, A, Leap_Pad, WrapYaw(First + i * 45.0), Now))
            return true;
    return false;
}
