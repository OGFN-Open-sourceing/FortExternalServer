#pragma once

#include "Runtime/CoreUObject/Public/UObject/Object.h"

struct FFastArraySerializer
{
    static constexpr int32 ItemReplicationID = 0x00;
    static constexpr int32 ItemReplicationKey = 0x04;
    static constexpr int32 IDCounter = 0x50;
    static constexpr int32 ArrayReplicationKey = 0x54;
    static constexpr int32 CachedNumItems = 0xA8;
    static constexpr int32 CachedNumItemsToConsiderForWriting = 0xAC;

    static void MarkItemDirty(const FRemoteMemory& Memory, FRemoteAddress Serializer, FRemoteAddress Item)
    {
        if (Serializer == InvalidRemoteAddress || Item == InvalidRemoteAddress)
        {
            return;
        }

        if (Memory.Read<int32>(Item + ItemReplicationID) == InvalidIndex)
        {
            const int32 NewId = Memory.Read<int32>(Serializer + IDCounter) + 1;
            Memory.Write<int32>(Serializer + IDCounter, NewId);
            Memory.Write<int32>(Item + ItemReplicationID, NewId);
        }

        Memory.Write<int32>(Item + ItemReplicationKey, Memory.Read<int32>(Item + ItemReplicationKey) + 1);
        Memory.Write<int32>(Serializer + ArrayReplicationKey, Memory.Read<int32>(Serializer + ArrayReplicationKey) + 1);
        Memory.Write<int32>(Serializer + CachedNumItems, InvalidIndex);
        Memory.Write<int32>(Serializer + CachedNumItemsToConsiderForWriting, InvalidIndex);
    }
};
