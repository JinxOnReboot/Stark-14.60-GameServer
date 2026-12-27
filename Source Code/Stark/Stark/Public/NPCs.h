#pragma once
#include "../../pch.h"

namespace NPCs
{
    void Mark(const void* Object);

    bool IsNPC(const void* Object);

    int SpawnNow();

    void ReportDiscovery();
}
