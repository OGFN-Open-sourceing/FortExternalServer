#pragma once

#include "Runtime/Engine/Classes/GameFramework/Actor.h"

class ABuildingContainer : public AActor
{
public:
    using AActor::AActor;

    bool IsAlreadySearched() const;

    bool SpawnLoot(const AActor& SearchingPawn);

    FVector GetLootSpawnLocation() const;

private:
    FName GetAthenaTierGroup() const;

    int32 GetWorldLevel() const;
};
