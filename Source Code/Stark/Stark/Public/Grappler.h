#pragma once
#include "../../pch.h"
#include <cstdio>
#include <cstring>

namespace Grappler
{
    static float Fix(SDK::UObject* Template, const char* Name, float Wanted)
    {
        const uint32_t Off = Template->GetOffset(Name);
        if (Off == (uint32_t)-1)
            return -1.f;
        auto Field = (uint8_t*)(__int64(Template) + Off);
        const float Was = *(float*)Field;
        *(float*)Field = Wanted;
        memset(Field + 8, 0, 16);
        return Was;
    }

    static int ReachFurther(float Seconds, float Speed, char* Text, size_t Size)
    {
        static const wchar_t* Hooks[] = {
            L"/Game/Weapons/FORT_Crossbows/Blueprints/B_Prj_Hook_Athena.B_Prj_Hook_Athena_C",
            L"/Game/Athena/Items/Weapons/Boss/B_Prj_Hook_Boss.B_Prj_Hook_Boss_C",
            L"/Game/Athena/Items/SpyTech/Ability/B_Prj_Hook_Athena_Spytech+.B_Prj_Hook_Athena_Spytech+_C",
        };
        int Changed = 0;
        for (auto Path : Hooks)
        {
            auto Class = const_cast<SDK::UClass*>(SDK::FindObject<SDK::UClass>(Path));
            auto Template = Class ? Class->GetDefaultObj() : nullptr;
            if (!Template)
                continue;
            Class->AddToRoot();
            const float LifeWas = Fix(Template, "Lifespan", Seconds), SpeedWas = Fix(Template, "Speed", Speed);
            if (LifeWas >= 0.f && SpeedWas >= 0.f)
                Changed++;
            const size_t Used = strlen(Text);
            if (Used < Size)
                snprintf(Text + Used, Size - Used, " [flight x%.2f -> %.0f s, speed x%.2f -> %.0f]", LifeWas, Seconds, SpeedWas, Speed);
        }
        return Changed;
    }
}
