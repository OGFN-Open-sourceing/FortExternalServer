#include "FortniteGame/Public/FortKismetLibrary.h"

FObjectHandle UFortKismetLibrary::GetDefaultObject(const FUnrealRuntime& Runtime)
{
    return Runtime.GetClassDefaultObject("FortKismetLibrary");
}

std::vector<FFortLootDrop> UFortKismetLibrary::PickLootDrops(const FUnrealRuntime& Runtime, FName TierGroupName, int32 WorldLevel, int32 ForcedLootTier)
{
    struct FPickLootDropsParameters
    {
        FRemoteAddress OutLootToDropData = InvalidRemoteAddress;
        int32 OutLootToDropNum = 0;
        int32 OutLootToDropMax = 0;
        FName TierGroupName;
        int32 WorldLevel = 0;
        int32 ForcedLootTier = InvalidIndex;
        bool ReturnValue = false;
        uint8 Padding[0x7] = {};
    } Parameters;

    static_assert(sizeof(FPickLootDropsParameters) == 0x28);

    Parameters.TierGroupName = TierGroupName;
    Parameters.WorldLevel = WorldLevel;
    Parameters.ForcedLootTier = ForcedLootTier;

    std::vector<FFortLootDrop> Drops;

    const FObjectHandle Library = GetDefaultObject(Runtime);
    if (!Library || !Library.InvokeFunction("PickLootDrops", &Parameters, sizeof(Parameters)) || Parameters.OutLootToDropData == InvalidRemoteAddress)
    {
        return Drops;
    }

    const FRemoteMemory& Memory = Runtime.GetMemory();

    for (int32 Index = 0; Index < Parameters.OutLootToDropNum; ++Index)
    {
        const FRemoteAddress Entry = Parameters.OutLootToDropData + static_cast<uint64>(Index) * FFortItemEntryLayout::Size;
        FFortLootDrop Drop;
        Drop.ItemDefinition = Runtime.MakeHandle(Memory.ReadPointer(Entry + FFortItemEntryLayout::ItemDefinition));
        Drop.Count = Memory.Read<int32>(Entry + FFortItemEntryLayout::Count);

        if (Drop.ItemDefinition && Drop.Count > 0)
        {
            Drops.push_back(Drop);
        }
    }

    return Drops;
}

AActor UFortKismetLibrary::K2_SpawnPickupInWorld(const UObject& WorldContextObject, const FObjectHandle& ItemDefinition, int32 NumberToSpawn, const FVector& Position,
    const FVector& Direction, int32 OverrideMaxStackCount, bool bToss, bool bRandomRotation)
{
    struct FSpawnPickupInWorldParameters
    {
        FRemoteAddress WorldContextObject = InvalidRemoteAddress;
        FRemoteAddress ItemDefinition = InvalidRemoteAddress;
        int32 NumberToSpawn = 0;
        FVector Position;
        FVector Direction;
        int32 OverrideMaxStackCount = 0;
        bool bToss = false;
        bool bRandomRotation = false;
        uint8 Padding[0x6] = {};
        FRemoteAddress ReturnValue = InvalidRemoteAddress;
    } Parameters;

    static_assert(sizeof(FSpawnPickupInWorldParameters) == 0x40);

    if (!WorldContextObject || !ItemDefinition || NumberToSpawn <= 0)
    {
        return AActor();
    }

    Parameters.WorldContextObject = WorldContextObject.GetAddress();
    Parameters.ItemDefinition = ItemDefinition.GetAddress();
    Parameters.NumberToSpawn = NumberToSpawn;
    Parameters.Position = Position;
    Parameters.Direction = Direction;
    Parameters.OverrideMaxStackCount = OverrideMaxStackCount;
    Parameters.bToss = bToss;
    Parameters.bRandomRotation = bRandomRotation;

    const FUnrealRuntime& Runtime = WorldContextObject.GetRuntime();
    const FObjectHandle Library = GetDefaultObject(Runtime);

    if (!Library || !Library.InvokeFunction("K2_SpawnPickupInWorld", &Parameters, sizeof(Parameters)))
    {
        return AActor();
    }

    return AActor(Runtime.MakeHandle(Parameters.ReturnValue));
}
