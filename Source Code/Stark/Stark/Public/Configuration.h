#pragma once

struct FConfiguration
{
    static inline auto Playlist = L"/Game/Athena/Playlists/Playlist_DefaultSolo.Playlist_DefaultSolo";
    static inline auto MaxTickRate = 30;

    static inline auto bDisableStorm = false;

    static inline auto bUseMapStormTimes = true;

    static inline auto StormPhaseTimeScale = 1.f;

    static inline auto StormStartPhase = 1;

    static inline auto bStormLog = true;

    static inline auto StormLogIntervalSeconds = 5.f;

    static inline auto bBotLog = true;

    static inline auto bManageStormDamage = false;

    static inline auto StormDamageScale = 1.f;

    static inline auto bBotsFleeTheStorm = true;

    static inline auto BotZoneEntryFraction = 0.5f;

    static inline auto bRecordPlaceDump = false;

    static inline auto PlaceDumpHotkey = 0x73;

    static inline auto bUsePlaceDump = true;

    static inline auto PlaceDumpFolder = "C:\\Stark\\Locations";

    static inline auto PlaceDumpIntervalSeconds = 0.1f;

    static inline auto PlaceDumpMinSpacing = 120.f;

    static inline auto bRecordBots = true;

    static inline auto PlaceDumpBotIntervalSeconds = 1.0f;

    static inline auto PlaceDumpBotMinSpacing = 300.f;

    static inline auto PlaceDumpHeightCeiling = 12000.f;

    static inline auto PlaceDumpMaxStep = 1200.f;

    static inline auto bBotCombatEnabled = true;

    static inline auto BotSprintSpeed = 550.f;

    static inline auto bBotsFaceTheirDirection = true;

    static inline auto BotFacingMinimumSpeed = 40.f;

    static inline auto bBotsNeverRunOutOfAmmo = true;

    static inline auto bDisableStormSurge = true;

    static inline auto bLockServerSpeed = true;

    static inline auto bAllBotsFight = true;

    static inline auto BotEngageRange = 12000.f;

    static inline auto BotFieldOfView = 150.f;

    static inline auto BotHearingRange = 800.f;

    static inline auto BotMemoryTicks = 60;

    static inline auto BotHuntPlayerRange = 24000.f;

    static inline auto BotPlayerPreference = 0.35f;

    static inline auto bBotsFightEachOther = true;

    static inline auto bBotsFightRealPlayers = true;

    static inline auto BotShootRealPlayerRange = 3000.f;

    static inline auto BotLongRangeAimErrorDegrees = 18.0f;

    static inline auto BotShotAggroTicks = 180;

    static inline auto BotAimErrorDegrees = 6.0f;

    static inline auto BotAimErrorPitchScale = 0.5f;
    static inline auto bBotsNeverAimAtHeads = true;

    static inline auto BotAimMissChance = 0.30f;

    static inline auto BotWallDistance = 1024.f;

    static inline auto ElimCreditRange = 25000.f;

    static inline auto BotShieldMinimum = 25.f;

    static inline auto BotShieldMaximum = 100.f;

    static inline auto GrapplerClipSize = 20;
    static inline auto bLateGameGrappler = true;
    static inline auto GrapplerChestChance = 0.12f;
    static inline auto GrapplerFlight = 10.f;
    static inline auto GrapplerSpeed = 15000.f;
    static inline auto ScanSeconds = 15.f;
    static inline auto ScanRadius = 30000.f;

    static inline auto bGodModeForRealPlayer = false;

    static inline int Rules = 0;
    static bool OneShot() { return Rules == 1; }
    static bool SolidGold() { return Rules == 2; }
    static bool Arsenal() { return Rules == 3; }
    static bool NoBuild() { return Rules == 4; }
    static bool Leaping() { return OneShot() || NoBuild(); }
    static bool OneGunOnly() { return OneShot() || Arsenal(); }
    static inline bool bHeadsOnly = false;
    static inline auto HeadsOnlyShrink = 0.001f;
    static float FullHealth() { return OneShot() ? OneShotHealth : 100.f; }
    static float FullShield() { return OneShot() ? 0.f : 100.f; }
    static inline auto OneShotHealth = 50.f;
    static inline int OneShotMaterials[3] = { 100, 50, 20 };
    static inline auto bOneShotFloats = true;
    static inline auto bOneShotBigJumps = false;
    static inline auto OneShotGravity = 0.5f;
    static inline auto OneShotJump = 1.49f;
    static inline auto OneShotMostSecondsUp = 5.f;
    static inline auto OneShotLeastGravity = 0.3f;
    static inline auto bAimInTheAir = true;
    static inline auto OneShotMovers = 3;
    static inline auto bOneShotVenom = true;
    static inline auto OneShotVenomDamage = 1.f;
    static inline auto FlintlockDamage = 10.f;
    static inline auto OneShotLeastDamage = 50.f;
    static inline auto OneShotPads = 5;
    static inline auto OneShotGrenades = 6;
    static inline auto NoBuildPads = 3;
    static inline auto NoBuildGrenades = 4;
    static inline auto OneShotRange = 11000.0;
    static inline auto OneShotInHisFace = 6000.0;
    static inline auto OneShotNoticed = 1500.0;
    static inline auto OneShotReactMin = 0.7f;
    static inline auto OneShotReactMax = 1.6f;
    static inline auto SniperBulletSpeed = 30000.0;
    static inline auto ArsenalSteps = 20;

    static inline auto bLateGame = false;
    static inline auto LateGameZone = 3;
    static inline auto bInfinite = false;
    static inline auto InfiniteRespawnSeconds = 3.f;
    static inline auto InfiniteRespawnHeight = 10000.f;
    static inline auto InfiniteShieldSeconds = 3.f;
    static inline auto InfiniteZoneMinutes = 15.f;
    static inline auto InfiniteZoneSteps = 2;
    static inline auto ZoneScale = 1.f;
    static inline auto InfiniteZoneSmallest = 14000.f;
    static inline auto InfiniteZonePerPlayer = 170.f;
    static inline auto InfiniteZoneLargest = 28000.f;
    static inline auto InfiniteTripShortest = 45000.0;
    static inline auto InfiniteTripLongest = 90000.0;
    static inline auto InfiniteCleanMinutes = 15.f;
    static inline auto InfiniteCleanWarning = 60.f;
    static inline auto InfiniteItemsOnGround = 700;
    static inline auto InfiniteBotBuilds = 1500;
    static inline auto InfiniteBoardRows = 5;
    static inline auto InfiniteFreeMemoryMb = 300;
    static inline auto InfiniteLowMemorySeconds = 180.f;
    static inline auto InfiniteLeastMinutes = 20.f;
    static inline auto InfiniteEmptySeconds = 60.f;
    static inline auto SayHeight = 0.2f;
    static inline auto SayScale = 1.6f;
    static inline auto SaySeconds = 6.f;
    static inline auto BoardX = 40.f;
    static inline auto BoardY = 170.f;
    static inline auto BoardScale = 0.6f;
    static inline auto bInfiniteBuryBots = true;
    static inline auto bLateGameLongZone = false;
    static inline auto bEnableCheats = true;
    static inline auto bGiveStartingLoadout = false;
    static inline auto bFallDamage = true;
    static inline auto HarvestMultiplier = 1.5f;
    static inline auto SiphonAmount = 50;
    static inline auto bReloadOnKill = true;
    static inline auto bInfiniteMats = false;
    static inline auto bInfiniteAmmo = false;
    static inline auto bForceRespawns = false;
    static inline auto bJoinInProgress = false;
    static inline auto bAutoRestart = false;

    static inline auto bKeepInventory = false;
    static inline auto AutoFillTargetPlayerCount = 100;

    static inline auto HotDropPoi = "";

    static inline auto HotDropBots = 0;

    static inline auto HotDropRadius = 9000.f;
    static inline auto AutoFillBatchSize = 5;
    static inline auto AutoFillIntervalSeconds = 2;
    static inline auto Port = 7777;
    static inline auto bEnableIris = true;

    static inline auto BotBeginnerPercent = 10;
    static inline auto BotGoodPercent = 30;
    static inline auto BotRunSpeed = 410.f;
    static inline auto bBotsBuild = true;
    static inline auto MaxBotBuilds = 2500;
    static inline auto BotWallSeconds = 0.175f;
    static inline auto BotFloorSeconds = 0.10f;
    static inline auto BotHoldWallChance = 0.2f;
    static inline auto BotCrankSpeed = 650.f;
    static inline auto BotCrankStoreys = 2;
    static inline auto BotPanicHealth = 90.f;
    static inline auto BotHarvestMultiplier = 3.f;
    static inline auto BotMaterialsDropped = 100;
    static inline auto bBotsFillUp = true;
    static inline auto MaxHuntersPerPlayer = 3;
    static inline auto BotNamesFile = "%USERPROFILE%\\Desktop\\BotNames.txt";

    static inline auto bBossStandIns = true;
    static inline auto BossHealthScale = 1.f;
    static inline auto BossSightRange = 5000.f;
    static inline auto BossLeash = 6000.f;
    static inline auto WolverineHealPerSecond = 10.f;
    static inline auto bSpawnBossesAndHenchmen = true;
    static inline auto WolverineLeapHeight = 2200.f;
    static inline auto DoomBallMinHold = 0.15f;
    static inline auto DoomBallMaxHold = 3.f;
    static inline auto ClawDashDamage = 25.f;
    static inline auto ClawDashReach = 320.f;
    static inline auto IronCannonMaxTime = 3.2f;
    static inline auto GuardHealth = 150.f;
    static inline auto KnockedSeconds = 20.f;
    static inline auto KnockedCalm = 5.f;
    static inline auto GetUpHealth = 0.5f;
    static inline auto RevivedHealth = 30.f;

    static inline auto RankedMode = 0;
    static inline auto MenuSeconds = 60;
    static inline auto MenuSecondsAgain = 10;
    static inline auto bNextMatch = true;
    static inline auto NextMatchSeconds = 12.f;
    static inline auto LateGameExtraHeals = 2;
    static inline auto BotLandingGap = 6000.f;
    static inline auto LateGameCalmSeconds = 20.f;
    static inline auto LateGameFightSeconds = 240.f;
    static inline auto LateGameLeft = 0.3f;
    static inline auto LateGameAttackers = 4;
    static inline auto bRandomGuns = true;
    static inline auto LootRandomShare = 0.5f;
    static inline auto CustomGunShare = 0.35f;
    static inline auto StartPower = 1;
    static inline auto StartPowerChance = 0.9f;
    static inline auto StartPadsChance = 0.5f;
    static inline auto StartPadsBlue = 5;
    static inline auto StartPadsViolet = 2;
    static inline auto CloseRange = 2000.f;
    static inline auto ClosePumpShare = 0.7f;
    static inline auto LateGameBotMaterials = 500.f;
    static inline auto PointsScreenX = 705.f;
    static inline auto PointsScreenY = -68.f;
    static inline auto PointsWonX = -10.f;
    static inline auto PointsWonY = 0.f;
    static inline int ElimPoints[2] = { 20, 10 };
    static inline int DeathPoints = 100;
    static inline int PlaceAlive[4] = { 25, 15, 5, 1 };
    static inline int PlacePoints[2][4] = { { 60, 30, 30, 60 }, { 25, 15, 15, 25 } };

    static inline auto bGorgers = true;
    static inline auto GorgerFirstSeconds = 60.f;
    static inline auto GorgerAgainSeconds = 120.f;
    static inline auto GorgersAtOnce = 3;
    static inline auto GorgersPerMatch = 8;
    static inline auto GorgerHealth = 1500.f;
    static inline auto DroneHealth = 70.f;

    static inline auto HenchmenPerPOI = 8;

    static inline auto MaxNPCs = 30;

    static inline auto bNPCLog = true;
    static inline constexpr auto bLogFiles = false;
    static inline constexpr auto bGUI = false;
    static inline constexpr auto bCustomCrashReporter = true;
    static inline constexpr auto bUseStdoutLog = false;
    static inline constexpr auto WebhookURL = "";
};
