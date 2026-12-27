#pragma once
#include "../../pch.h"

namespace LowGravity
{
    static int Set(float Gravity, float Jump)
    {
        auto Class = const_cast<SDK::UClass*>(SDK::FindObject<SDK::UClass>(L"/Game/Athena/Items/SpyTech/Ability/GE_LowGrav_LowGravity.GE_LowGrav_LowGravity_C"));
        auto Effect = Class ? Class->GetDefaultObj() : nullptr;
        auto One = SDK::FindStruct("GameplayModifierInfo"), Amount = SDK::FindStruct("GameplayEffectModifierMagnitude"), Number = SDK::FindStruct("ScalableFloat");
        const uint32_t None = (uint32_t)-1;
        if (!Effect || !One || !Amount || !Number)
            return 0;
        const uint32_t ListAt = Effect->GetOffset("Modifiers"), AmountAt = One->GetOffset("ModifierMagnitude"), NumberAt = Amount->GetOffset("ScalableFloatMagnitude"),
                       ValueAt = Number->GetOffset("Value"), CurveAt = Number->GetOffset("Curve");
        if (ListAt == None || AmountAt == None || NumberAt == None || ValueAt == None || CurveAt == None)
            return 0;
        Class->AddToRoot();
        auto Data = SDK::GetFromOffset<uint8_t*>(Effect, ListAt);
        const int Count = SDK::GetFromOffset<int32_t>(Effect, ListAt + 8);
        int Done = 0;
        for (int i = 0; Data && i < Count && i < 8; i++)
        {
            auto Field = Data + (size_t)i * One->GetPropertiesSize() + AmountAt + NumberAt;
            const auto Wide = ((SDK::FName*)(Field + CurveAt + 8))->ToString();
            const std::string Row(Wide.begin(), Wide.end());
            const bool bGravity = Row.find("LowGravMultiplier") != std::string::npos, bJump = Row.find("JumpVelocityMultiplier") != std::string::npos,
                       bHeight = Row.find("JumpHeightMultiplier") != std::string::npos;
            if (!bGravity && !bJump && !bHeight)
                continue;
            *(float*)(Field + ValueAt) = bGravity ? Gravity : Jump;
            memset(Field + CurveAt, 0, 16);
            Done++;
        }
        return Done;
    }
}
