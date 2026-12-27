#include "pch.h"
#include "../Public/NPCs.h"
#include "../Public/BotAI.h"

#include <set>

namespace NPCs
{
    static std::set<const void*> Known;

    void Mark(const void* Object)
    {
        if (Object)
            Known.insert(Object);
    }

    bool IsNPC(const void* Object)
    {
        return Object && !Known.empty() && Known.find(Object) != Known.end();
    }

    int SpawnNow()
    {
        return BotAI::SpawnBossesNow();
    }

    void ReportDiscovery()
    {
        BotAI::ReportBosses();
    }
}
