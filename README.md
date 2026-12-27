# Stark

A gameserver for Fortnite 14.60 with player bots, bosses, and a window to choose the rules of the match.

![Match settings](images/match.png)

| Bots and bosses | Customs |
| --- | --- |
| ![Bots and bosses](images/bots.png) | ![Customs](images/customs.png) |

## Features

**Types of match**
- **Full map**: the whole match, from the bus to the last one standing
- **LateGame**: everybody drops into a small zone, already armed
- **Infinite LateGame**: eliminated players come back from the sky after 3 seconds, the zone travels over the map, and friends can join at any time (75 players at most)

**Rules**
- **Normal**
- **One Shot**: snipers and hunting rifles, 50 health, low gravity, no fall damage
- **Solid Gold**: legendary guns only
- **Arsenal**: each elimination gives you the next gun
- **No build**: nobody builds, bots included
- **Headshots only** can be added to any of them

**Bots**
- Three levels
- They loot, heal, build, edit, rotate and fight each other
- They use grapplers, crash pads, grenades and mythic powers

**Bosses**
- Doctor Doom, Iron Man, Wolverine, Shadow Midas and their guards
- Gorgers and their drones

**Customs**
- Zone size, siphon, materials, infinite ammo, fall damage, full magazines on a kill, mythic power at the start
- Arena and Tournament points, shown on the screen

## Build

You need Windows and Visual Studio 2022 with the *Desktop development with C++* workload (toolset v143, C++ latest).

1. Open `Source Code/Stark.sln`
2. Choose **Release** and **x64**
3. Build the solution

You get two files: `Stark.dll` for the server and `StarkClient.dll` for the players.

## Use

1. Set `Stark.dll` as the gameserver DLL and `StarkClient.dll` as the client DLL in your launcher. Use both files from the same build.
2. Start the server. The settings window opens and the match starts by itself after 60 seconds.
3. When the server says `Joinable!`, press F5 in the game.

Fortnite 14.60 is not included. The server closes itself on any other version.

## Files written on your PC

No log is written. The server only saves what it has to remember, in `FortniteGame\Content\Stark` inside your 14.60 folder:

| File | What it is for |
| --- | --- |
| `Settings.txt` | your last choices in the window |
| `Points\` | Arena and Tournament points |

A small temporary file can also be created to tell a launcher that the match is over.

Two optional files are read if you create them:

| File | What it is for |
| --- | --- |
| `FortniteGame\Content\Stark\Custom weapons.txt` | your own guns, one name or path per line |
| `BotNames.txt` on your desktop | the names of the bots, one per line |

To write logs again while you develop, set `bLogFiles` to `true` in `Configuration.h`.

## Settings in the code

Everything is in `Source Code/Stark/Stark/Public/Configuration.h`. The most useful ones:

| Setting | Effect |
| --- | --- |
| `bEnableCheats` | allows the `cheat` commands |
| `OneShotHealth`, `OneShotGravity`, `OneShotJump` | One Shot |
| `OneShotVenomDamage` | damage of Venom's grab in One Shot |
| `InfiniteRespawnSeconds` | wait before coming back in Infinite LateGame |
| `DeathPoints` | points lost on a death |
| `MenuSeconds` | countdown of the settings window |
| `MaxNPCs` | how many bosses and guards at most |

Type `cheat help` in the game to see the commands.

## Where things are

| File | Content |
| --- | --- |
| `Interface/` | settings window |
| `Private/BotBrain.inl`, `Habits.inl`, `Moves.inl` | bots |
| `Private/Bosses.inl`, `Gorgers.inl` | bosses and Gorgers |
| `Private/Infinite.inl` | Infinite LateGame |
| `Private/Rules.inl`, `Armory.inl` | rules and weapons |
| `Private/Ranked.inl` | points |
| `Stark Client/` | what the players see on their screen |

`Private/` is `Source Code/Stark/Stark/Private`, `Interface/` is `Source Code/Stark/Interface`.

## Credits

- [Ploosh](https://github.com/plooshi), author of [Erbium](https://github.com/plooshi/Erbium), the gameserver this project is based on
- 4e0h, author of 14.60-AIs, the version with bots that Stark started from
- Pongo and Ralzify, for their work on bots and quick commands

If you reuse this code, please keep these credits.

Stark is a modified version of these projects (December 2026). The main changes are the settings window, the match types and rules, the bosses, the bot behaviour and the points.

## License

[GPL-3.0](LICENSE). If you share a modified version, you must share its source code under the same license. Third-party licenses are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This project is not affiliated with Epic Games. Fortnite is a trademark of Epic Games, Inc.
