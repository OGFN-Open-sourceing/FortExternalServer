#include "FortniteGame/Public/Athena/FortPlaylistAthena.h"

int32 AFortPlaylistAthena::GetPlaylistId() const
{
    return Object.GetProperty<int32>("PlaylistId", 0);
}

int32 AFortPlaylistAthena::GetMaxSquadSize() const
{
    return Object.GetProperty<int32>("MaxSquadSize", 1);
}

int32 AFortPlaylistAthena::GetMaxTeamCount() const
{
    return Object.GetProperty<int32>("MaxTeamCount", 100);
}

void AFortPlaylistAthena::SetMaxSquadSize(int32 Value)
{
    Object.SetProperty<int32>("MaxSquadSize", Value);
}

void AFortPlaylistAthena::SetMaxTeamCount(int32 Value)
{
    Object.SetProperty<int32>("MaxTeamCount", Value);
}

void AFortPlaylistAthena::SetRespawnType(EAthenaRespawnType Type)
{
    Object.SetProperty<uint8>("RespawnType", ToUnderlying(Type));
}

void AFortPlaylistAthena::SetRespawnLocation(EAthenaRespawnLocation Location)
{
    Object.SetProperty<uint8>("RespawnLocation", ToUnderlying(Location));
}

void AFortPlaylistAthena::SetFriendlyFireType(EFriendlyFireType Type)
{
    Object.SetProperty<uint8>("FriendlyFireType", ToUnderlying(Type));
}

void AFortPlaylistAthena::SetDownedButNotOutEnabled(bool bEnabled)
{
    Object.SetBoolProperty("bNoDBNO", !bEnabled);
}

FObjectHandle AFortPlaylistAthena::LoadSoftObject(std::string_view PropertyName) const
{
    constexpr int32 SoftObjectPtr_AssetPathName = 0x10;

    const FRemoteAddress SoftObjectAddress = Object.GetPropertyAddress(PropertyName);
    if (SoftObjectAddress == InvalidRemoteAddress)
    {
        return FObjectHandle();
    }

    const FUnrealRuntime& Runtime = Object.GetRuntime();
    const std::string AssetPath = Runtime.GetNameString(Runtime.GetMemory().Read<FName>(SoftObjectAddress + SoftObjectPtr_AssetPathName));

    if (AssetPath.empty() || AssetPath == "None")
    {
        return FObjectHandle();
    }

    const FObjectHandle Loaded = Runtime.FindOrLoadObject(AssetPath);
    if (!Loaded)
    {
        UE_LOG_WARNING("Athena", "Playlist " + std::string(PropertyName) + " " + AssetPath + " could not be loaded");
        return FObjectHandle();
    }

    Runtime.AddToRoot(Loaded);
    return Loaded;
}

int32 AFortPlaylistAthena::LoadLootTables() const
{
    int32 Loaded = 0;

    for (const std::string_view PropertyName : { "LootTierData", "LootPackages" })
    {
        const FObjectHandle Table = LoadSoftObject(PropertyName);
        if (Table)
        {
            UE_LOG_DISPLAY("Athena", "Loaded playlist " + std::string(PropertyName) + " " + Table.GetName());
            ++Loaded;
        }
    }

    return Loaded;
}
