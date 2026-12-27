#include "ArmoryList.inl"

struct FArm
{
    std::wstring Path;
    std::string Name, Family;
    EArm Kind = EArm::None;
    int Rarity = 2;
    bool bCustom = false, bGone = false;
    const UFortItemDefinition* Def = nullptr;
};
static std::vector<FArm> Arms;

static std::string Plain(const std::wstring& Text) { std::string Out; for (wchar_t C : Text) Out += (char)C; return Out; }
static std::string ArmName(const UFortItemDefinition* Def) { const auto Name = ((const UObject*)Def)->Name.ToString(); return std::string(Name.begin(), Name.end()); }
static bool HasAny(const std::string& Name, std::initializer_list<const char*> Words)
{
    for (auto Word : Words)
        if (Name.find(Word) != std::string::npos)
            return true;
    return false;
}

static bool NotForPeople(const std::string& Name)
{
    return HasAny(Name, { "Harvest", "HeldObject", "Hook_Gun", "Grappl", "Harpoon", "Creative", "Prop", "WID_Boss", "Ashton", "HighTower", "Octopus", "Ostrich", "Tutorial", "Bucket", "Flashlight", "Torch" });
}

static EArm KindByName(const std::string& Name)
{
    if (!Name.starts_with("WID_") || Name.starts_with("WID_Athena_") || NotForPeople(Name)) return EArm::None;
    if (HasAny(Name, { "Shotgun" }))                                       return EArm::Shotgun;
    if (HasAny(Name, { "SMG", "PDW", "Pistol_Scavenger", "AutoHeavy" }))   return EArm::SMG;
    if (HasAny(Name, { "Assault", "LMG" }))                                return EArm::Assault;
    if (HasAny(Name, { "Sniper" }))                                        return EArm::Sniper;
    if (HasAny(Name, { "Pistol" }))                                        return EArm::Pistol;
    if (HasAny(Name, { "Launcher", "Bow_", "Bow" }))                       return EArm::Special;
    return EArm::None;
}

static EArm KindByAmmo(const UFortItemDefinition* Def)
{
    auto Gun = Def ? Def->Cast<UFortWeaponRangedItemDefinition>() : nullptr;
    auto Stats = Gun ? AFortInventory::GetStats((const UFortWeaponItemDefinition*)Gun) : nullptr;
    auto Ammo = Stats ? ((UFortWorldItemDefinition*)Gun)->GetAmmoWorldItemDefinition_BP() : nullptr;
    if (!Ammo)
        return EArm::None;
    const std::string Name = ArmName((const UFortItemDefinition*)Ammo);
    const int Clip = Stats->ClipSize;
    if (HasAny(Name, { "Shells" }))       return EArm::Shotgun;
    if (HasAny(Name, { "BulletsLight" }))  return Clip >= 18 ? EArm::SMG : EArm::Pistol;
    if (HasAny(Name, { "BulletsMedium" })) return EArm::Assault;
    if (HasAny(Name, { "BulletsHeavy" }))  return Clip > 12 ? EArm::Assault : EArm::Sniper;
    if (HasAny(Name, { "Rocket" }))        return EArm::Special;
    return EArm::None;
}

EArm LateGame::KindOf(const UFortItemDefinition* Def)
{
    static std::map<const void*, EArm> Cache;
    if (!Def)
        return EArm::None;
    auto Known = Cache.find(Def);
    if (Known != Cache.end())
        return Known->second;
    const std::string Name = ArmName(Def);
    EArm Kind = KindByName(Name);
    if (Kind == EArm::None && !NotForPeople(Name) && !Name.starts_with("Athena_") && !Name.starts_with("WID_Athena_"))
        Kind = KindByAmmo(Def);
    return Cache[Def] = Kind;
}

static void AddArm(std::wstring Path, bool bCustom, bool bLoadToKnow)
{
    if (Path.find(L'.') == std::wstring::npos)
        Path += L"." + Path.substr(Path.rfind(L'/') + 1);
    const std::string Name = Plain(Path.substr(Path.rfind(L'.') + 1));
    for (auto& Arm : Arms)
        if (_wcsicmp(Arm.Path.c_str(), Path.c_str()) == 0)
        {
            Arm.bCustom |= bCustom;
            return;
        }

    FArm New;
    New.Path = Path;
    New.Name = New.Family = Name;
    New.bCustom = bCustom;
    New.Kind = KindByName(Name);
    if (New.Kind == EArm::None && bLoadToKnow && (bCustom || !NotForPeople(Name)))
    {
        New.Def = FindObject<UFortItemDefinition>(Path.c_str());
        if (!New.Def)
        {
            if (bCustom)
                printf("[Armory] NOT FOUND, written in Custom weapons.txt: %s\n", Plain(Path).c_str());
            return;
        }
        New.Kind = KindByAmmo(New.Def);
        if (New.Kind == EArm::None && bCustom && New.Def->Cast<UFortWeaponItemDefinition>())
            New.Kind = EArm::Special;
    }
    if (New.Kind == EArm::None)
        return;

    static const struct { const char* Word; int Rarity; } Rarities[] = {
        { "_SuperRare", 4 }, { "_VeryRare", 3 }, { "_Common", 0 }, { "_UC", 1 }, { "_VR", 3 }, { "_SR", 4 }, { "_UR", 5 }, { "_C", 0 }, { "_R", 2 } };
    for (auto& R : Rarities)
    {
        const size_t At = Name.find(R.Word), After = At + strlen(R.Word);
        if (At != std::string::npos && (After == Name.size() || Name[After] == '_'))
        {
            New.Rarity = R.Rarity;
            New.Family = Name.substr(0, At);
            break;
        }
    }
    Arms.push_back(New);
}

static int ReadCustomArms()
{
    const std::string Path = std::string(ServerConsole::LogFolder()) + "\\Custom weapons.txt";
    FILE* File = nullptr;
    if (fopen_s(&File, Path.c_str(), "r") || !File)
    {
        if (FConfiguration::bLogFiles && !fopen_s(&File, Path.c_str(), "w") && File)
        {
            fputs("# Custom weapons: one on each line, for you and for the bots, in the starting kit and in the loot.\n"
                  "# Examples (without the #):\n"
                  "#   WID_Assault_Heavy_Athena_SR_Ore_T03\n"
                  "#   /Game/Athena/Items/Weapons/WID_Assault_Heavy_Athena_SR_Ore_T03\n"
                  "#   FortniteGame/Content/MyMod/WID_MyGun.uasset\n", File);
            fclose(File);
        }
        return 0;
    }
    int Count = 0;
    char Line[512];
    while (fgets(Line, sizeof(Line), File))
    {
        std::string Text(Line);
        while (!Text.empty() && (unsigned char)Text.back() <= ' ') Text.pop_back();
        while (!Text.empty() && ((unsigned char)Text[0] <= ' ' || (unsigned char)Text[0] > 126)) Text.erase(0, 1);
        if (Text.empty() || Text[0] == '#')
            continue;
        for (auto& C : Text)
            if (C == '\\') C = '/';
        if (Text.ends_with(".uasset"))
            Text.resize(Text.size() - 7);
        const size_t Content = Text.find("/Content/");
        if (Content != std::string::npos)
        {
            const size_t Plugin = Text.rfind('/', Content - 1);
            Text = (Text.find("/Plugins/") != std::string::npos ? Text.substr(Plugin, Content - Plugin) : std::string("/Game")) + Text.substr(Content + 8);
        }
        if (Text.find('/') == std::string::npos)
            Text = "/Game/Athena/Items/Weapons/" + Text;
        if (Text[0] != '/')
            Text = "/" + Text;
        AddArm(std::wstring(Text.begin(), Text.end()), true, true);
        Count++;
    }
    fclose(File);
    return Count;
}

static void FillArmory()
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    for (auto Name : AllGuns)
        AddArm(Name[0] == L'/' ? std::wstring(Name) : std::wstring(L"/Game/Athena/Items/Weapons/WID_") + Name, false, false);
    const size_t Listed = Arms.size();

    std::set<std::wstring> Seen;
    if (VersionInfo.EngineVersion > 4.16 && VersionInfo.FortniteVersion < 23)
        for (auto& [_, Packages] : LootPackageMap)
            for (auto& Package : Packages)
            {
                if (!Package)
                    continue;
                TSoftObjectPtr<UFortItemDefinition> Item = Package->ItemDefinition;
                if (Item.ObjectID.AssetPathName.ComparisonIndex <= 0)
                    continue;
                const auto Text = Item.ObjectID.AssetPathName.ToWString();
                const std::wstring Path(Text.begin(), Text.end());
                if (Path.empty() || Path[0] != L'/' || !Seen.insert(Path).second)
                    continue;
                bool bOther = false;
                for (auto Folder : { L"/Consumables/", L"/Ammo/", L"/Traps/", L"/ResourcePickups/", L"/ForagedItems/", L"/Gameplay/", L"/Ingredients/" })
                    bOther |= Path.find(Folder) != std::wstring::npos;
                if (bOther)
                    continue;
                const size_t Before = Arms.size();
                AddArm(Path, false, true);
                if (Arms.size() > Before)
                    printf("[Armory] From the loot tables: %s\n", Arms.back().Name.c_str());
            }
    const size_t Tables = Arms.size() - Listed;
    const int Written = ReadCustomArms();
    int Customs = 0;
    for (auto& Arm : Arms)
        Customs += Arm.bCustom;
    printf("[Armory] %d guns of the build, %d more in the loot tables (%d items looked at), %d of %d from Custom weapons.txt.\n", (int)Listed, (int)Tables, (int)Seen.size(), Customs, Written);
    fflush(stdout);
}

static bool HuntingRifle(const std::string& Name) { return HasAny(Name, { "NoScope" }); }
static bool OddGun(const std::string& Name) { return HasAny(Name, { "Crossbow", "Valentine", "HandCannon" }); }

bool LateGame::KillsInOne(const UFortItemDefinition* Def)
{
    const EArm Kind = KindOf(Def);
    if (Kind == EArm::None)
        return false;
    for (auto& Arm : Arms)
        if (Arm.bCustom && Arm.Def == Def)
            return true;
    auto Gun = Def->Cast<UFortWeaponItemDefinition>();
    auto Numbers = Gun ? AFortInventory::GetStats(Gun) : nullptr;
    if (!Numbers || (Kind != EArm::Sniper && !OddGun(ArmName(Def))))
        return false;
    const float Body = Numbers->HasDmgPB() ? Numbers->DmgPB / (FConfiguration::bHeadsOnly ? FConfiguration::HeadsOnlyShrink : 1.f) : 0.f;
    return Body <= 0.f || Body >= FConfiguration::OneShotLeastDamage;
}

struct FDrawn { std::set<std::string> Families; std::string Last; };

FLateGameItem LateGame::Draw(EArm Kind, void* Who, bool bBot)
{
    if (!FConfiguration::bRandomGuns)
        return { 1, nullptr };
    FillArmory();
    const bool bOneShot = FConfiguration::OneShot();
    if (bOneShot && Kind != EArm::Sniper && Kind != EArm::Assault)
        Kind = EArm::Pistol;
    static std::map<std::pair<void*, int>, FDrawn> Bags;
    static const int People[6] = { 1, 2, 4, 5, 4, 1 }, Bots[6] = { 2, 4, 4, 3, 1, 0 };
    FDrawn* Bag = Who ? &Bags[{ Who, (int)Kind }] : nullptr;

    for (int Try = 0; Try < 40; Try++)
    {
        auto Fits = [&](const FArm& Arm)
        {
            const bool bKind = !bOneShot ? Arm.Kind == Kind : Kind == EArm::Sniper ? Arm.Kind == EArm::Sniper && !HuntingRifle(Arm.Name) && !OddGun(Arm.Name)
                             : Kind == EArm::Assault ? HuntingRifle(Arm.Name) : OddGun(Arm.Name) || (Arm.bCustom && Arm.Kind != EArm::Sniper);
            return !Arm.bGone && bKind && (!FConfiguration::SolidGold() || Arm.bCustom || Arm.Rarity >= 4) && !(bBot && !Arm.bCustom && (Bots[Arm.Rarity] == 0 || HasAny(Arm.Name, { "Shotgun_Charge", "Bow", "Prox", "Shockwave", "Launcher_Grenade" })));
        };
        bool bCustoms = false;
        for (auto& Arm : Arms)
            bCustoms |= Arm.bCustom && Fits(Arm) && !(Bag && Bag->Last == Arm.Family);
        bCustoms = bCustoms && (float)rand() / 32767.f < FConfiguration::CustomGunShare;

        std::set<std::string> Families;
        for (auto& Arm : Arms)
            if (Fits(Arm) && (bCustoms ? Arm.bCustom && !(Bag && Bag->Last == Arm.Family) : !(Bag && Bag->Families.count(Arm.Family))))
                Families.insert(Arm.Family);
        if (Families.empty())
        {
            if (!Bag || Bag->Families.empty())
                return { 1, nullptr };
            Bag->Families.clear();
            if (!Bag->Last.empty() && Try < 20)
                Bag->Families.insert(std::exchange(Bag->Last, std::string()));
            continue;
        }
        auto Family = Families.begin();
        std::advance(Family, rand() % Families.size());

        std::vector<FArm*> Same;
        int Total = 0;
        auto Weight = [&](const FArm& Arm) { return (std::max)(1, bBot ? Bots[Arm.Rarity] : People[Arm.Rarity]); };
        for (auto& Arm : Arms)
            if (Fits(Arm) && (!bCustoms || Arm.bCustom) && Arm.Family == *Family)
            {
                Same.push_back(&Arm);
                Total += Weight(Arm);
            }
        int At = rand() % Total;
        FArm* Chosen = Same[0];
        for (auto Arm : Same)
        {
            Chosen = Arm;
            if ((At -= Weight(*Arm)) < 0)
                break;
        }
        if (!Chosen->Def)
            Chosen->Def = FindObject<UFortItemDefinition>(Chosen->Path.c_str());
        auto Gun = Chosen->Def ? Chosen->Def->Cast<UFortWeaponItemDefinition>() : nullptr;
        if (!Gun || (!Chosen->bCustom && !AFortInventory::GetStats(Gun)))
        {
            Chosen->bGone = true;
            printf("[Armory] Left out, %s: %s\n", Gun ? "no numbers" : "not on this build", Chosen->Name.c_str());
            continue;
        }
        if (bOneShot && !Chosen->bCustom && !LateGame::KillsInOne(Chosen->Def))
        {
            Chosen->bGone = true;
            printf("[Armory] Left out of a One Shot, one bullet is not enough: %s\n", Chosen->Name.c_str());
            continue;
        }
        if (Bag)
        {
            Bag->Families.insert(Chosen->Family);
            Bag->Last = Chosen->Family;
        }
        return { 1, Chosen->Def };
    }
    return { 1, nullptr };
}

FLateGameItem LateGame::DrawThird(void* Who, bool bBot)
{
    const int Roll = rand() % 100;
    const EArm Kind = bBot ? (Roll < 40 ? EArm::Sniper : Roll < 75 ? EArm::SMG : Roll < 95 ? EArm::Pistol : EArm::Special)
                           : (Roll < 45 ? EArm::Sniper : Roll < 72 ? EArm::SMG : Roll < 84 ? EArm::Pistol : EArm::Special);
    return Draw(Kind, Who, bBot);
}

FLateGameItem LateGame::DrawLong(void* Who, bool bBot, const UFortItemDefinition* Not)
{
    FLateGameItem Gun{ 1, nullptr };
    for (int Try = 0; Try < 12; Try++)
    {
        Gun = Draw(rand() % 2 ? EArm::Sniper : EArm::Assault, Who, bBot);
        if (Gun.Item && Gun.Item != Not)
            break;
    }
    return Gun.Item ? Gun : Draw(EArm::Sniper, Who, bBot);
}

std::vector<FLateGameItem> LateGame::Movers(bool bBot, int HowMany)
{
    std::vector<FLateGameItem> All{ { (uint32)FConfiguration::OneShotPads, CrashPad() }, { (uint32)FConfiguration::OneShotGrenades, ImpulseGrenade() },
                                    { (uint32)FConfiguration::OneShotGrenades, ShockwaveGrenade() }, { 1, GrapplerGun() } };
    if (!bBot)
    {
        static auto Flintlock = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Weapons/WID_Pistol_Flintlock_Athena_UC.WID_Pistol_Flintlock_Athena_UC");
        static auto Rift = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Consumables/RiftItem/Athena_Rift_Item.Athena_Rift_Item");
        All.push_back({ 1, Flintlock });
        All.push_back({ 2, Rift });
    }
    std::vector<FLateGameItem> Out;
    while (!All.empty() && (int)Out.size() < HowMany)
    {
        const size_t At = rand() % All.size();
        if (All[At].Item)
            Out.push_back(All[At]);
        All.erase(All.begin() + At);
    }
    return Out;
}

const UFortItemDefinition* LateGame::CrashPad()
{
    static auto Def = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Consumables/AppleSun/WID_Athena_AppleSun.WID_Athena_AppleSun");
    return Def;
}

const UFortItemDefinition* LateGame::ImpulseGrenade()
{
    static auto Def = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Consumables/KnockGrenade/Athena_KnockGrenade.Athena_KnockGrenade");
    return Def;
}

const UFortItemDefinition* LateGame::ShockwaveGrenade()
{
    static auto Def = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Consumables/ShockwaveGrenade/Athena_ShockGrenade.Athena_ShockGrenade");
    return Def;
}

const UFortItemDefinition* LateGame::AnyMover()
{
    const int Roll = rand() % 3;
    return Roll == 0 ? CrashPad() : Roll == 1 ? ImpulseGrenade() : ShockwaveGrenade();
}

const UFortItemDefinition* LateGame::GrapplerGun()
{
    static auto Def = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Weapons/WID_Hook_Gun_VR_Ore_T03.WID_Hook_Gun_VR_Ore_T03");
    return Def;
}

bool LateGame::ReplaceLoot(const UFortItemDefinition*& Def)
{
    if (FConfiguration::NoBuild() && HasAny(ArmName(Def), { "WoodItemData", "StoneItemData", "MetalItemData" }))
        return false;
    const EArm Kind = KindOf(Def);
    if (FConfiguration::Arsenal())
        return Kind == EArm::None;
    if (FConfiguration::OneShot())
    {
        const std::string Name = ArmName(Def);
        const UFortItemDefinition* Other = nullptr;
        if (Kind != EArm::None)
            Other = (rand() % 100 < 80 ? DrawLong(nullptr, false) : Draw(EArm::Pistol, nullptr, false)).Item;
        else if (HasAny(Name, { "Bandage", "Shield", "PurpleStuff", "ChillBronco", "Medkit", "Flopper", "SuperMedkit" }))
            Other = AnyMover();
        else if (HasAny(Name, { "HighTower", "WID_Boss" }))
            return false;
        if (Other)
            Def = Other;
        return true;
    }
    if (Kind == EArm::None)
        return true;
    if (FConfiguration::SolidGold() || (FConfiguration::bLateGame && (float)rand() / 32767.f < FConfiguration::LootRandomShare))
        if (auto Other = Draw(Kind, nullptr, false).Item)
            Def = Other;
    return true;
}

const UFortItemDefinition* LateGame::AmmoOf(const UFortItemDefinition* Def)
{
    auto Gun = Def ? Def->Cast<UFortWeaponItemDefinition>() : nullptr;
    auto Ammo = Gun ? (const UFortItemDefinition*)((UFortWorldItemDefinition*)Gun)->GetAmmoWorldItemDefinition_BP() : nullptr;
    return Ammo && Ammo->IsA(UFortAmmoItemDefinition::StaticClass()) ? Ammo : nullptr;
}
