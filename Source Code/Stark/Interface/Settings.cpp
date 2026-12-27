#include "pch.h"
#include "GameInfo.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace MatchSettings
{
    static std::vector<FSetting> Make()
    {
        const std::vector<FChoice> OffOn{ { "Off", 0 }, { "On", 1 } };
        std::vector<FSetting> List{
            { "match", ETab::Match, "Type of match", "",
              { { "Full map", 0 }, { "LateGame", 1 }, { "Infinite LateGame", 2 } }, 0 },
            { "rules", ETab::Match, "Rules", "",
              { { "Normal", NormalRules, "Every gun of the game" },
                { "One Shot", OneShotRules, "Snipers, 50 health, low gravity, no fall damage" },
                { "Solid Gold", GoldRules, "Legendary guns only" },
                { "Arsenal", ArsenalRules, "Each elimination changes your gun, no boss" },
                { "No build", NoBuildRules, "Nobody builds, neither do the bots" } }, 0 },
            { "mode", ETab::Match, "Game mode", "The points of an elimination and of a good place",
              { { "Arena", 0 }, { "Tournament", 1 } }, 0 },
            { "players", ETab::Match, "Players", "", {}, 100, -1, 1, 100 },
            { "next", ETab::Match, "Start the next match automatically", "", OffOn, 1 },

            { "level", ETab::Bots, "Level of the bots", "Their aim, their builds, their reflexes",
              { { "Easy", 0 }, { "Normal", 1 }, { "Hard", 2 } }, 1 },
        };
        if (GameInfo().bBosses)
            List.push_back({ "bosses", ETab::Bots, "Bosses and their guards", "", OffOn, 1 });
        List.insert(List.end(), {
            { "zone", ETab::Customs, "Size of the zone (%)", "100 = usual size, 200 = a circle twice as wide",
              {}, 100, -1, 30, 300, 10 },
            { "siphon", ETab::Customs, "Siphon", "Health, then shield, won per elimination, 0 = none",
              {}, 50, -1, 0, 200, 5 },
            { "reload", ETab::Customs, "Full magazines on a kill", "Every gun in the bag is loaded again", OffOn, 1 },
            { "heads", ETab::Customs, "Headshots only", "A hit in the body does nothing", OffOn, 0 },
            { "materials", ETab::Customs, "Materials when farming", "",
              { { "x1", 1.f }, { "x1.5", 1.5f }, { "x2", 2.f }, { "x3", 3.f }, { "x5", 5.f } }, 1.5f },
            { "infmats", ETab::Customs, "Infinite materials", "", OffOn, 0 },
            { "infammo", ETab::Customs, "Infinite ammo", "", OffOn, 0 },
            { "fall", ETab::Customs, "Fall damage", "", OffOn, 1 },
        });
        for (auto& Extra : GameInfo().Extras)
            List.push_back(Extra);
        for (auto& Each : List)
            Each.Now = Each.Usual;
        return List;
    }

    std::vector<FSetting>& All()
    {
        static std::vector<FSetting> List = Make();
        return List;
    }

    FSetting* Find(const char* Key)
    {
        for (auto& Each : All())
            if (!strcmp(Each.Key, Key))
                return &Each;
        return nullptr;
    }

    int MaxPlayers()
    {
        auto Match = Find("match");
        return Match && (int)Match->Now == InfiniteLateGame ? FInfinite::MaxPlayers : 100;
    }

    float Get(const char* Key)
    {
        auto Each = Find(Key);
        if (!Each)
            return 0.f;
        return strcmp(Key, "players") ? Each->Now : (std::min)(Each->Now, (float)MaxPlayers());
    }

    void Reset()
    {
        for (auto& Each : All())
            Each.Now = Each.Usual;
    }

    void Read(const std::string& Path)
    {
        FILE* File = nullptr;
        if (fopen_s(&File, Path.c_str(), "r") || !File)
            return;
        char Line[128];
        while (fgets(Line, sizeof(Line), File))
        {
            char* Equal = strchr(Line, '=');
            if (!Equal)
                continue;
            *Equal = 0;
            char* End = nullptr;
            const float Value = strtof(Equal + 1, &End);
            auto Each = Find(Line);
            if (!Each || End == Equal + 1 || !std::isfinite(Value))
                continue;
            if (Each->Choices.empty())
                Each->Now = std::clamp(roundf(Value / Each->Step) * Each->Step, Each->Min, Each->Max);
            for (auto& Choice : Each->Choices)
                if (fabsf(Choice.Value - Value) < 0.01f)
                    Each->Now = Choice.Value;
        }
        fclose(File);
    }

    bool Write(const std::string& Path)
    {
        FILE* File = nullptr;
        if (fopen_s(&File, Path.c_str(), "w") || !File)
            return false;
        for (auto& Each : All())
            fprintf(File, "%s=%g\n", Each.Key, Each.Now);
        return fclose(File) == 0;
    }

    std::string Title()
    {
        return std::string(GameInfo().Version) + " GameServer With Bots" + (GameInfo().bBosses ? " and Bosses" : "")
             + " + LateGame Arena + Full Map + Infinite LateGame + Customs Tab";
    }
}
