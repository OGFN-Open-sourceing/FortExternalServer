#pragma once

#include "Runtime/Engine/Classes/GameFramework/Actor.h"

#include <vector>

struct FFortItemEntryLayout
{
    static constexpr int32 Size = 0xC8;
    static constexpr int32 Count = 0x0C;
    static constexpr int32 ItemDefinition = 0x18;
};

struct FFortLootDrop
{
    FObjectHandle ItemDefinition;
    int32 Count = 0;
};

class UFortKismetLibrary
{
public:
    static std::vector<FFortLootDrop> PickLootDrops(const FUnrealRuntime& Runtime, FName TierGroupName, int32 WorldLevel, int32 ForcedLootTier = InvalidIndex);

    static AActor K2_SpawnPickupInWorld(const UObject& WorldContextObject, const FObjectHandle& ItemDefinition, int32 NumberToSpawn, const FVector& Position,
        const FVector& Direction, int32 OverrideMaxStackCount = 0, bool bToss = true, bool bRandomRotation = true);

private:
    static FObjectHandle GetDefaultObject(const FUnrealRuntime& Runtime);
};
