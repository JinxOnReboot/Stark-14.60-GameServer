#pragma once
#include "../../pch.h"

namespace AirAim
{
    static bool Switch(SDK::UObject* On, const char* Name)
    {
        auto Prop = On ? On->GetProperty(Name, 0x20000) : nullptr;
        if (!Prop)
            return false;
        const uint32_t Off = SDK::GetFromOffset<uint32_t>(Prop, SDK::Offsets::Offset_Internal);
        SDK::GetFromOffset<uint8_t>(On, Off) |= Prop->GetFieldMask();
        return true;
    }

    static bool Person(SDK::UObject* Pawn)
    {
        return Switch(Pawn, "bADSWhileNotOnGround");
    }

    static int Guns()
    {
        auto Class = SDK::FindClass("FortWeaponRangedItemDefinition");
        int Count = 0;
        for (int i = 0; Class && i < SDK::TUObjectArray::Num(); i++)
        {
            auto One = (SDK::UObject*)SDK::TUObjectArray::GetObjectByIndex(i);
            if (One && One->Class && One->IsA(Class) && Switch(One, "bAllowADSInAir"))
                Count++;
        }
        return Count;
    }
}
