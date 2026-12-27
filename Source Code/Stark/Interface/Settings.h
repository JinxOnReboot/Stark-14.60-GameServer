#pragma once
#include <string>
#include <vector>

enum class ETab { Match, Bots, Customs };

struct FChoice { const char* Text; float Value; const char* About = nullptr; };

struct FSetting
{
    const char* Key;
    ETab Tab;
    const char* Title;
    const char* Hint;
    std::vector<FChoice> Choices;
    float Usual;
    float Now = -1.f;
    float Min = 0.f, Max = 0.f;
    float Step = 1.f;
};

enum ERules { NormalRules = 0, OneShotRules = 1, GoldRules = 2, ArsenalRules = 3, NoBuildRules = 4 };

enum EMatch { FullMap = 0, LateGameMatch = 1, InfiniteLateGame = 2 };

struct FInfinite
{
    static constexpr int MaxPlayers = 75;
    static constexpr int RespawnSeconds = 3;
    static constexpr int CleanMinutes = 15;
    static constexpr int ZoneMinutes = 15;
};

namespace MatchSettings
{
    std::vector<FSetting>& All();
    FSetting* Find(const char* Key);
    float Get(const char* Key);
    int MaxPlayers();
    void Reset();
    void Read(const std::string& File);
    bool Write(const std::string& File);
    std::string Title();
}
