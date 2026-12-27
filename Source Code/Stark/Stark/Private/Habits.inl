enum EHabit
{
    Habit_BodyAim, Habit_FakeEdit, Habit_Peek, Habit_BoxWalk, Habit_CrouchSpam, Habit_NextBox, Habit_RampOut, Habit_Tower, Habit_JumpShot, Habit_FightHop, Habit_CoverReload,
    Habit_CoverRetreat, Habit_WallPeek, Habit_Glance, Habit_RunHop, Habit_PickaxeRun, Habit_RampRun, Habit_RampFloor, Habit_DoubleRamp, Habit_HealWalk, Habit_TeaBag, Habit_LootKill, Habit_Unstuck, Habit_Count
};
static const char* HabitNames[Habit_Count] = {
    "aimed at the body after an edit", "false edits", "peeks through an edit", "moves inside a box", "crouches in a box", "boxes one after the other", "out by the roof on a ramp", "towers", "jump shots", "jumps in a fight",
    "walls to reload", "walls while falling back", "peeks beside a wall", "looks around", "jumps while running", "runs with the pickaxe", "ramps on the way", "floors under a ramp", "double ramps", "heals while walking", "tea bags",
    "went for the loot of a kill", "standing still, sent off"
};
static int HabitCounts[Habit_Count] = {};
static void Did(EHabit Which) { HabitCounts[Which]++; }

static void LogHabits(float Now)
{
    static float Next = 0.f;
    if (Now < Next)
        return;
    Next = Now + 60.f;
    std::string Text;
    for (int i = 0; i < Habit_Count; i++)
        Text += std::string(i ? ", " : "") + HabitNames[i] + " " + std::to_string(HabitCounts[i]);
    LogLine("[Habits] %s.", Text.c_str());
}

static void StepTo(const FAgent& A, const V3& To, double Stop)
{
    if (Dist2D(A.Loc, To) <= Stop)
        return;
    FVector Dir = ToF(Ahead(V3{}, YawTo(A.Loc, To), 1.0));
    A.Pawn->AddMovementInput(Dir, 1.f, true);
}

static void AfterEdit(FBrain& B, float Now)
{
    FHabits& H = B.H;
    H.BodyUntil = Now + (float)(B.Level == 2 ? Rnd(0.8, 1.2) : Rnd(1.1, 1.7));
    H.BodyDrop = Rnd(0.0, 45.0);
    H.PeekSide = Chance(0.5) ? 1.0 : -1.0;
    H.NextStep = 0.f;
    B.NextErr = 0.f;
    if (InfoOf(B.Held).Kind != EKind::Pump)
        Did(Habit_BodyAim);
}

static bool AimsAtTheBody(const FBrain& B, bool bHuman, float Now)
{
    const EKind Kind = InfoOf(B.Held).Kind;
    if (Kind == EKind::Pump || FConfiguration::bHeadsOnly)
        return false;
    if (bHuman && FConfiguration::bBotsNeverAimAtHeads)
        return IsGun(Kind) || (Kind == EKind::Boss && BotObjectName((const UObject*)B.Held).find("WID_Boss") != std::string::npos);
    return !B.bNPC && Now < B.H.BodyUntil;
}

static void NoteHits(float Now)
{
    static std::map<void*, std::pair<void*, float>> Before;
    static int Lines = 0;
    for (auto& A : Agents)
    {
        if (!A.bHuman || !A.Pawn || !A.PS)
            continue;
        const float Life = A.Health + A.Pawn->GetShield();
        auto& Old = Before[(void*)A.PS];
        const float Lost = Old.first == (void*)A.Pawn ? Old.second - Life : 0.f;
        Old = { (void*)A.Pawn, Life };
        if (Lost < 5.f || Lines >= 400)
            continue;
        Lines++;
        std::string Who;
        int Count = 0;
        for (auto& Shooter : Agents)
        {
            auto Brain = Shooter.bHuman ? Brains.end() : Brains.find((void*)Shooter.Ctrl);
            if (Brain == Brains.end() || !Brain->second.bFiring || Brain->second.Target != (void*)A.Pawn || ++Count > 3)
                continue;
            char One[160];
            snprintf(One, sizeof(One), " %s at %.0f m, %.0f m higher;", BotObjectName((const UObject*)Brain->second.Held).c_str(), Dist2D(Shooter.Loc, A.Loc) / 100.0, (Shooter.Loc.Z - A.Loc.Z) / 100.0);
            Who += One;
        }
        LogLine("[Hit] A person lost %.0f, %.0f left | shooting:%s", Lost, Life, Who.empty() ? " nobody of ours" : Who.c_str());
    }
}

static void StartCrouches(FBrain& B, int Times, float Now)
{
    B.H.Crouches = Times * 2;
    B.H.NextCrouch = Now;
}

static void TickCrouches(FBrain& B, const FAgent& A, float Now)
{
    FHabits& H = B.H;
    if (H.Crouches <= 0 || Now < H.NextCrouch)
        return;
    H.NextCrouch = Now + (float)Rnd(0.12, 0.2);
    H.Crouches--;
    Crouch(B, A, H.Crouches % 2 == 1);
}

static bool GoToNextBox(FBrain& B, const FAgent& A, int Side, float Now)
{
    FBoxState& X = B.Box;
    if (AllMats(B) < 70.f || !PieceStands(X.Piece[Side]) || Side == X.EditSide)
        return false;
    FCell Next = X.Cell;
    Next.X += SideX[Side];
    Next.Y += SideY[Side];
    if (SomebodyIn(Next) || SomebodyIn(ConeCell(Next)))
        return false;
    const V3 Centre = CellCentre(X.Cell);
    for (double Up : { -35.0, 60.0 })
    {
        V3 From = Centre, To = Centre;
        From.X += SideX[Side] * 300.0; From.Y += SideY[Side] * 300.0; From.Z += Up;
        To.X += SideX[Side] * 700.0; To.Y += SideY[Side] * 700.0; To.Z += Up;
        if (IsSolid(LookAlong((AActor*)A.Pawn, From, To)))
            return false;
    }
    double Ground = 0.0;
    if (!GroundBelow((AActor*)A.Pawn, CellCentre(Next), 260.0, Ground))
        return false;
    if (!Reshape(B, A, X.Cell, Side, Piece_Arch))
        return false;
    FBoxState New;
    New.bActive = true;
    New.Cell = Next;
    New.Since = Now;
    New.QuietSince = X.QuietSince;
    New.NextEdit = Now + (float)Rnd(0.9, 1.5);
    New.FromSide = (Side + 2) % 4;
    New.EnterUntil = Now + 2.2f;
    B.Box = New;
    ClearCone(Next);
    Stats.Boxes++;
    Did(Habit_NextBox);
    return true;
}

static bool LeaveByTheRoof(FBrain& B, const FAgent& A, int Side, bool bBoxUpThere, float Now)
{
    FBoxState& X = B.Box;
    if (AllMats(B) < 60.f || X.EditSide >= 0)
        return false;
    double Ground = 0.0;
    if (!GroundBelow((AActor*)A.Pawn, A.Loc, 780.0, Ground))
        return false;
    for (int Slot : { 5, 6 })
    {
        auto Piece = X.Piece[Slot].Get();
        if (Piece && PieceStands(X.Piece[Slot]))
        {
            auto Known = BuiltByBots.find(SlotOf(Slot == 5 ? X.Cell : ConeCell(X.Cell), Slot == 5 ? Piece_Roof : Piece_Cone, 0));
            if (Known == BuiltByBots.end() || Known->second.Owner != (void*)A.Ctrl)
                return false;
            Piece->SilentDie(true);
        }
    }
    X.bLeaving = true;
    B.H.OutAt = Now + (float)Rnd(0.10, 0.18);
    B.H.OutSide = Side;
    B.H.bBoxUpThere = bBoxUpThere;
    return true;
}

static bool RampInTheBox(FBrain& B, const FAgent& A, float Now)
{
    FHabits& H = B.H;
    const FCell Cell = B.Box.Cell;
    H.OutAt = 0.f;
    int Side = -1;
    for (int Turn : { 0, 1, 3 })
        if (Side < 0 && RoomForRamp(A, Cell, (H.OutSide + Turn) % 4))
            Side = (H.OutSide + Turn) % 4;
    B.NextBuild = (std::min)(B.NextBuild, Now);
    if (Side < 0 || !Build(B, A, Cell, Piece_Ramp, Side, Now))
    {
        B.Box.bLeaving = false;
        H.NextOut = Now + 5.f;
        return false;
    }
    const double Along = AlongRamp(Cell, Side, A.Loc);
    if (fabs(Along) < 256.0 && A.Loc.Z - 90.0 < OnRamp(Cell, Side, Along).Z + 5.0)
    {
        V3 On = A.Loc;
        On.Z = OnRamp(Cell, Side, Along).Z + 100.0;
        A.Pawn->K2_SetActorLocation(ToF(On), false, (void*)nullptr, true);
    }
    EndBox(B, Now);
    B.RampLeft = H.bBoxUpThere ? 0 : 2;
    B.RampSide = Side;
    B.RampCell = Cell;
    B.bRampPlaced = true;
    B.bRampWall = false;
    B.RampUntil = Now + 2.5f;
    B.NextRamp = Now + 3.f;
    H.TopUntil = H.bBoxUpThere ? Now + 3.f : 0.f;
    H.TopCell = Cell;
    H.TopCell.X += SideX[Side];
    H.TopCell.Y += SideY[Side];
    H.TopCell.Z++;
    H.TopPiece = 0;
    Did(H.bBoxUpThere ? Habit_Tower : Habit_RampOut);
    return true;
}

static bool TickTower(FBrain& B, const FAgent& A, float Now)
{
    FHabits& H = B.H;
    if (H.TopUntil <= 0.f)
        return false;
    if (Now > H.TopUntil || B.Box.bActive)
    {
        H.TopUntil = 0.f;
        return false;
    }
    if (H.TopPiece < 2 && Now >= B.NextBuild)
    {
        if (H.TopPiece == 0)
            Build(B, A, H.TopCell, Piece_Floor, 0, Now);
        else
            Build(B, A, H.TopCell, Piece_Wall, B.RampSide, Now);
        H.TopPiece++;
    }
    const V3 Goal = CellCentre(H.TopCell);
    GoTo(B, Goal, 40.0);
    if (Dist2D(A.Loc, Goal) < 190.0 && fabs(A.Loc.Z - Goal.Z) < 130.0)
    {
        H.TopUntil = 0.f;
        B.NextBox = 0.f;
        StartBox(B, A, Now);
        return false;
    }
    return true;
}

static bool HabitsInABox(FBrain& B, const FAgent& A, const FAgent* T, const V3& Centre, int Facing, float Now)
{
    FBoxState& X = B.Box;
    FHabits& H = B.H;
    if (H.OutAt > 0.f)
        return Now >= H.OutAt && RampInTheBox(B, A, Now);
    if (X.bLeaving)
        return false;

    if (X.FromSide >= 0 && (Dist2D(A.Loc, Centre) < 185.0 || Now > X.EnterUntil))
    {
        if (auto Closed = Reshape(B, A, X.Cell, X.FromSide, Piece_Wall))
            X.Piece[X.FromSide] = TWeakObjectPtr<ABuildingSMActor>(Closed);
        X.FromSide = -1;
    }

    const bool bCalm = X.EditSide < 0 && !B.HealItem && B.HealStep != 1 && B.Take.Stage == 0 && !B.Break.Get() && X.FromSide < 0 && Now - X.Since > 1.3f;
    const double Far = T ? Dist3D(A.Loc, T->Loc) : 1e9;
    const float Total = A.Health + A.Pawn->GetShield();

    if (bCalm && B.Level > 0 && H.NextOut <= 0.f)
        H.NextOut = Now + (float)Rnd(1.5, 4.0);
    if (bCalm && T && Far < 2800.0 && Now >= H.NextOut && CountHeals(A) == 0 && Now - B.LastSeenAt < 6.f)
    {
        H.NextOut = Now + (float)Rnd(2.0, 4.0);
        if (Chance(B.Level == 2 ? 0.9 : B.Level == 1 ? 0.6 : 0.2) && LeaveByTheRoof(B, A, Facing, Chance(0.35), Now))
            return false;
    }
    if (H.NextMove <= 0.f || H.MoveBox != X.Since)
    {
        H.MoveBox = X.Since;
        H.NextMove = Now + (float)(B.Level == 2 ? Rnd(1.8, 4.0) : B.Level == 1 ? Rnd(3.5, 7.0) : Rnd(8.0, 16.0));
    }
    if (bCalm && Now >= H.NextMove && Total > 60.f)
    {
        H.NextMove = Now + (float)Rnd(1.0, 2.0);
        const bool bAbove = T && T->Loc.Z - A.Loc.Z > 200.0;
        if (B.Level > 0 && T && Far < 2200.0 && Chance((bAbove ? 0.6 : 0.25) * (0.5 + 0.5 * B.T.Build)) && LeaveByTheRoof(B, A, Facing, true, Now))
            return false;
        int Side = T ? Chance(0.35 + 0.5 * B.T.Aggression) ? Facing : (Facing + (Chance(0.5) ? 1 : 3)) % 4 : rand() % 4;
        if (T && Total < 90.f)
            Side = (Facing + 2) % 4;
        if (GoToNextBox(B, A, Side, Now) || GoToNextBox(B, A, (Side + 1) % 4, Now))
            return true;
    }

    if (Now >= H.NextStep || Dist2D(H.StepAt, Centre) > 200.0)
    {
        const bool bOpen = X.EditSide >= 0;
        H.NextStep = Now + (float)(B.HealItem ? Rnd(0.9, 1.8) : bOpen ? Rnd(0.28, 0.55) : Rnd(0.4, 1.0));
        H.StepAt = Centre;
        if (bOpen)
        {
            H.PeekSide = -H.PeekSide;
            const int S = X.EditSide;
            const double Side = H.PeekSide * Rnd(60.0, 135.0), Back = Rnd(-90.0, 60.0);
            H.StepAt.X += SideX[S] * Back + SideY[S] * Side;
            H.StepAt.Y += SideY[S] * Back + SideX[S] * Side;
            Did(Habit_Peek);
        }
        else
        {
            H.StepAt.X += Rnd(-130.0, 130.0);
            H.StepAt.Y += Rnd(-130.0, 130.0);
            Did(Habit_BoxWalk);
            if (!T && !B.HealItem && Chance(0.35))
                FaceYaw(A, Rnd(-180.0, 180.0), Rnd(-10.0, 25.0));
            if (!B.HealItem && H.Crouches <= 0 && Chance(0.10))
            {
                StartCrouches(B, 1 + rand() % 3, Now);
                Did(Habit_CrouchSpam);
            }
        }
    }
    return false;
}

static void HabitsInAFight(FBrain& B, const FAgent& A, const FAgent& T, double Distance, float Now)
{
    FHabits& H = B.H;
    const bool bPump = InfoOf(B.Held).Kind == EKind::Pump;
    const bool bReloads = B.ReloadUntil > Now;
    if (B.bSees && Now >= H.NextHop && Distance < 2500.0)
    {
        H.NextHop = Now + (float)(bPump ? Rnd(1.0, 2.2) : Rnd(2.0, 5.0));
        if (B.Level > 0 && Chance(bPump ? 0.75 : 0.45))
        {
            Hop(A, B.Move, Now);
            Did(bPump ? Habit_JumpShot : Habit_FightHop);
        }
    }
    if (B.Level > 0 && B.bSees && Now >= H.NextCover && AllMats(B) >= 20.f && !(FConfiguration::OneShot() && B.Leap.FlyUntil > Now))
    {
        const bool bBack = !FConfiguration::OneShot() && A.Health + A.Pawn->GetShield() < 80.f && Now - B.HurtAt < 5.f;
        if (bReloads || bBack)
        {
            H.NextCover = Now + (float)Rnd(1.1, 2.2);
            if (Chance(FConfiguration::OneShot() ? 0.25 : B.Level == 2 ? 0.9 : 0.6))
            {
                WallTowards(B, A, T.Loc, Now);
                Did(bReloads ? Habit_CoverReload : Habit_CoverRetreat);
            }
        }
    }
    if (Distance > 900.0 && Now < B.GuardUntil && PieceStands(B.Guard) && Now >= H.NextWallPeek)
    {
        H.NextWallPeek = Now + (float)Rnd(0.8, 1.4);
        B.StrafeSide = -B.StrafeSide;
        B.StrafeAngle = Rnd(80.0, 100.0);
        B.StrafeUntil = H.NextWallPeek;
        Did(Habit_WallPeek);
    }
}

static void HabitsAtPeace(FBrain& B, const FAgent& A, bool bArmed, float Now)
{
    FHabits& H = B.H;
    const bool bRuns = B.Move.bGoal && Dist2D(A.Loc, B.Move.Goal) > 700.0;
    if (Now >= H.NextGlance)
    {
        if (H.NextGlance > 0.f)
        {
            H.GlanceYaw = (Chance(0.5) ? 1.0 : -1.0) * (Chance(0.2) ? Rnd(130.0, 175.0) : Rnd(25.0, 80.0));
            H.GlanceUntil = Now + (float)Rnd(0.35, 0.9);
            Did(Habit_Glance);
        }
        H.NextGlance = Now + (float)Rnd(2.5, 7.0);
    }
    if (Now >= H.NextRunHop)
    {
        if (H.NextRunHop > 0.f && bRuns)
        {
            Hop(A, B.Move, Now);
            Did(Habit_RunHop);
        }
        H.NextRunHop = Now + (float)Rnd(4.0, 13.0);
    }
    if (bArmed && B.Task != 4 && Now >= H.NextAxe)
    {
        if (H.NextAxe > 0.f && bRuns && Now - B.HurtAt > 12.f)
            if (auto Axe = PickaxeOf(A))
            {
                Equip(B, A, Axe);
                H.AxeUntil = Now + (float)Rnd(3.0, 8.0);
                Did(Habit_PickaxeRun);
            }
        H.NextAxe = Now + (float)Rnd(14.0, 35.0);
    }
    if (B.Level > 0 && bRuns && Now >= H.NextRampRun)
    {
        if (H.NextRampRun > 0.f && AllMats(B) > 300.f && Chance(0.3 + 0.6 * B.T.Build))
        {
            B.NextRamp = 0.f;
            if (StartRamp(B, A, B.Move.Goal, 1 + rand() % 2, Now))
                Did(Habit_RampRun);
        }
        H.NextRampRun = Now + (float)Rnd(16.0, 40.0);
    }
}

static void HabitsHealing(FBrain& B, const FAgent& A, float Now)
{
    FHabits& H = B.H;
    if (Now >= H.NextStep)
    {
        H.NextStep = Now + (float)Rnd(0.6, 1.5);
        H.HealYaw = WrapYaw(H.HealYaw + Rnd(100.0, 260.0));
        if (Chance(0.3))
            H.HealYaw = -1000.0;
        Did(Habit_HealWalk);
    }
    if (H.HealYaw <= -999.0)
        return;
    double Ground = 0.0;
    if (ProbeAhead(A, H.HealYaw) != 0 || !GroundBelow((AActor*)A.Pawn, Ahead(A.Loc, H.HealYaw, 160.0), 400.0, Ground))
    {
        H.HealYaw = WrapYaw(H.HealYaw + 130.0);
        return;
    }
    SetBotSpeed(A, 230.f);
    FVector Dir = ToF(Ahead(V3{}, H.HealYaw, 1.0));
    A.Pawn->AddMovementInput(Dir, 1.f, true);
}

static void HabitsAfterAKill(FBrain& B, float Now)
{
    if (B.bNPC)
        return;
    if (Now - B.HurtAt > 2.f && Chance(0.35))
    {
        StartCrouches(B, 2 + rand() % 3, Now);
        Did(Habit_TeaBag);
    }
    NextLootScan = (std::min)(NextLootScan, Now + 0.3f);
    B.NextPlan = Now + 0.5f;
    Did(Habit_LootKill);
}

static void NeverStill(FBrain& B, const FAgent& A, bool bExcused, float Now)
{
    FHabits& H = B.H;
    if (bExcused || H.StillSince <= 0.f || Dist2D(A.Loc, H.StillAt) > 85.0)
    {
        H.StillAt = A.Loc;
        H.StillSince = Now;
        return;
    }
    if (Now - H.StillSince < (B.Box.bActive ? 2.2f : 1.5f))
        return;
    H.StillSince = Now;
    Did(Habit_Unstuck);
    if (B.Box.bActive)
    {
        H.NextStep = 0.f;
        H.NextMove = (std::min)(H.NextMove, Now);
        return;
    }
    Hop(A, B.Move, Now);
    if (B.Target && B.bSees)
        B.StrafeUntil = 0.f;
    else
    {
        B.Move.bGaveUp = true;
        B.NextPlan = 0.f;
        B.Move.SideStepUntil = Now + 0.8f;
        B.Move.Side = -B.Move.Side;
    }
}
