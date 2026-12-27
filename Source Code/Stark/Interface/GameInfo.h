#pragma once
#include "Settings.h"

struct FGameInfo
{
    const char* Version;
    const char* Name;
    unsigned char Accent[3];
    bool bBosses;
    std::vector<FSetting> Extras;
};

FGameInfo& GameInfo();
