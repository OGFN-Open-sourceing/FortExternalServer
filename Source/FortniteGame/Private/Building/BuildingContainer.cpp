#include "FortniteGame/Public/Building/BuildingContainer.h"
#include "FortniteGame/Public/FortKismetLibrary.h"
#include "FortniteGame/Public/FortniteGameModule.h"
#include "Runtime/Engine/Classes/Engine/World.h"

#include <cmath>

namespace
{
    constexpr float DegreesToRadians = 3.14159265f / 180.0f;
    constexpr int32 SearchBounceData_SearchAnimationCount = 0x0C;

    const std::pair<std::string_view, std::string_view> AthenaTierGroupRedirects[] = { { "Loot_Treasure", "Loot_AthenaTreasure" },
        { "Loot_Ammo", "Loot_AthenaAmmoLarge" } };
}

bool ABuildingContainer::IsAlreadySearched() const
{
    return Object.GetBoolProperty("bAlreadySearched");
}

FName ABuildingContainer::GetAthenaTierGroup() const
{
    const FUnrealRuntime& Runtime = Object.GetRuntime();
    const FName TierGroup = Object.GetProperty<FName>("SearchLootTierGroup", FName());
    const std::string TierGroupName = Runtime.GetNameString(TierGroup);

    for (const auto& [From, To] : AthenaTierGroupRedirects)
    {
        if (TierGroupName == From)
        {
            return Runtime.FindName(To);
        }
    }

    return TierGroup;
}

int32 ABuildingContainer::GetWorldLevel() const
{
    const FObjectHandle GameState = FFortniteGameModule::Get().GetEngineRuntime().GetWorld().GetGameState();
    return GameState ? GameState.GetProperty<int32>("WorldLevel", 0) : 0;
}

FVector ABuildingContainer::GetLootSpawnLocation() const
{
    const FVector Offset = Object.GetProperty<FVector>("LootSpawnLocation_Athena", FVector());
    const FVector Location = GetActorLocation();
    const float Yaw = GetActorRotation().Yaw * DegreesToRadians;
    const float Cos = std::cos(Yaw);
    const float Sin = std::sin(Yaw);

    return FVector(Location.X + Offset.X * Cos - Offset.Y * Sin, Location.Y + Offset.X * Sin + Offset.Y * Cos, Location.Z + Offset.Z);
}

bool ABuildingContainer::SpawnLoot(const AActor& SearchingPawn)
{
    if (IsAlreadySearched())
    {
        return false;
    }

    Object.SetBoolProperty("bAlreadySearched", true);
    Object.InvokeFunction("OnRep_bAlreadySearched");

    const FRemoteAddress BounceData = Object.GetPropertyAddress("SearchBounceData");
    if (BounceData != InvalidRemoteAddress)
    {
        const FRemoteMemory& Memory = Object.GetRuntime().GetMemory();
        Memory.Write<uint32>(BounceData + SearchBounceData_SearchAnimationCount, Memory.Read<uint32>(BounceData + SearchBounceData_SearchAnimationCount) + 1);
        Object.InvokeFunction("BounceContainer");
    }

    const FName TierGroup = GetAthenaTierGroup();
    const std::vector<FFortLootDrop> Drops = UFortKismetLibrary::PickLootDrops(Object.GetRuntime(), TierGroup, GetWorldLevel());
    const FVector Location = GetLootSpawnLocation();

    for (const FFortLootDrop& Drop : Drops)
    {
        UFortKismetLibrary::K2_SpawnPickupInWorld(*this, Drop.ItemDefinition, Drop.Count, Location, FVector());
    }

    ForceNetUpdate();

    UE_LOG_DISPLAY("Loot", GetName() + " dropped " + std::to_string(Drops.size()) + " items from " + Object.GetRuntime().GetNameString(TierGroup) +
        (SearchingPawn ? " for " + SearchingPawn.GetName() : ""));
    return true;
}
