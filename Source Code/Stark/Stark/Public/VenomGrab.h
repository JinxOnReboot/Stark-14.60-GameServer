#pragma once
#include "../../FortniteGame/Public/GameplayTagContainer.h"

namespace VenomGrab
{
    inline FGameplayTag Mark() { return FGameplayTag{ FName(L"Granted.Athena.Power.Cancel") }; }

    inline int IsMarked(UObject* Pawn)
    {
        static auto LibraryClass = FindClass("BlueprintGameplayTagLibrary");
        static auto Tagged = FindClass("GameplayTagAssetInterface");
        auto Library = LibraryClass ? LibraryClass->GetDefaultObj() : nullptr;
        auto Fn = Library ? Library->GetFunction("DoesTagAssetInterfaceHaveTag") : nullptr;
        if (!Fn || !Tagged || !Pawn)
            return -1;
        TScriptInterface<IInterface> Who;
        Who.ObjectPointer = Pawn;
        Who.InterfacePointer = Pawn->GetInterface(Tagged);
        if (!Who.InterfacePointer)
            return -1;
        return Library->Call<bool>(Fn, Who, Mark()) ? 1 : 0;
    }

    inline int TakeOff(UObject* Pawn)
    {
        auto Fn = Pawn ? Pawn->GetFunction("RemoveNonReplicatedTagToPawn") : nullptr;
        if (!Fn)
            return 0;
        int Times = 0;
        while (Times < 10 && IsMarked(Pawn) == 1)
        {
            Pawn->Call<void>(Fn, Mark());
            Times++;
        }
        return IsMarked(Pawn) == 0 ? Times : 0;
    }
}
