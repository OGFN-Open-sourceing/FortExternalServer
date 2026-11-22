#include "FortniteGame/Public/Athena/Player/FortPlayerControllerAthena.h"
#include "FortniteGame/Public/Abilities/FortAbilitySet.h"
#include "FortniteGame/Public/Building/BuildingContainer.h"
#include "FortniteGame/Public/FortKismetLibrary.h"
#include "FortniteGame/Public/FortniteGameModule.h"
#include "FortniteGame/Public/Items/FortInventory.h"
#include "FortniteGame/Public/Versioning/FortBuildProfile.h"
#include "FortniteGame/Public/Online/FortMcpProfileAthena.h"
#include "Runtime/Engine/Classes/Kismet/GameplayStatics.h"

namespace
{
    struct FSoftObjectPtrLayout
    {
        static constexpr int32 Size = 0x28;
        static constexpr int32 AssetPathName = 0x10;
    };

    constexpr int32 AthenaLoadout_Character = 0x38;

    FObjectHandle LoadSoftObject(const FUnrealRuntime& Runtime, FRemoteAddress SoftObjectPtr)
    {
        const std::string AssetPath = Runtime.GetNameString(Runtime.GetMemory().Read<FName>(SoftObjectPtr + FSoftObjectPtrLayout::AssetPathName));
        return AssetPath.empty() || AssetPath == "None" ? FObjectHandle() : Runtime.FindOrLoadObject(AssetPath);
    }

    template<typename VisitorType>
    void ForEachSoftObject(const FUnrealRuntime& Runtime, const FObjectHandle& Owner, std::string_view PropertyName, VisitorType&& Visitor)
    {
        const FScriptArrayView Array = Owner.GetArrayProperty(PropertyName);
        for (int32 Index = 0; Array.Data != InvalidRemoteAddress && Index < Array.ArrayNum; ++Index)
        {
            const FObjectHandle Loaded = LoadSoftObject(Runtime, Array.Data + static_cast<uint64>(Index) * FSoftObjectPtrLayout::Size);
            if (Loaded)
            {
                Visitor(Loaded);
            }
        }
    }

    void SetLoadoutCharacter(const FObjectHandle& Owner, const FObjectHandle& Character)
    {
        const FRemoteAddress Loadout = Owner ? Owner.GetPropertyAddress("CustomizationLoadout") : InvalidRemoteAddress;
        if (Loadout != InvalidRemoteAddress)
        {
            Owner.GetRuntime().GetMemory().Write<FRemoteAddress>(Loadout + AthenaLoadout_Character, Character.GetAddress());
        }
    }
}

AFortPlayerStateAthena AFortPlayerControllerAthena::GetPlayerState() const
{
    return AFortPlayerStateAthena(Object.GetObjectProperty("PlayerState"));
}

AFortPlayerPawnAthena AFortPlayerControllerAthena::GetPawn() const
{
    return AFortPlayerPawnAthena(Object.GetObjectProperty("Pawn"));
}

void AFortPlayerControllerAthena::SetPawn(const AFortPlayerPawnAthena& Pawn)
{
    Object.SetObjectProperty("Pawn", Pawn.GetObject());
    Object.SetObjectProperty("AcknowledgedPawn", Pawn.GetObject());
    Object.InvokeFunction("OnRep_Pawn");
}

FObjectHandle AFortPlayerControllerAthena::GetNetConnection() const
{
    return Object.GetObjectProperty("NetConnection");
}

FObjectHandle AFortPlayerControllerAthena::GetWorldInventory() const
{
    return Object.GetObjectProperty("WorldInventory");
}

FObjectHandle AFortPlayerControllerAthena::GetQuickBars() const
{
    return Object.GetObjectProperty("QuickBars");
}

bool AFortPlayerControllerAthena::IsDisconnecting() const
{
    return Object.GetBoolProperty("bIsDisconnecting", false);
}

void AFortPlayerControllerAthena::MarkLoadingComplete()
{
    Object.SetBoolProperty("bIsDisconnecting", false);
    Object.SetBoolProperty("bHasClientFinishedLoading", true);
    Object.SetBoolProperty("bHasServerFinishedLoading", true);
    Object.SetBoolProperty("bHasInitiallySpawned", true);
    Object.InvokeFunction("OnRep_bHasServerFinishedLoading");
}

void AFortPlayerControllerAthena::Possess(const AFortPlayerPawnAthena& Pawn)
{
    struct FPossessParameters
    {
        FRemoteAddress InPawn = InvalidRemoteAddress;
    } Parameters;

    Parameters.InPawn = Pawn.GetAddress();
    Object.InvokeFunction("Possess", &Parameters, sizeof(Parameters));
}

void AFortPlayerControllerAthena::SetOverriddenBackpackSize(int32 Value)
{
    if (Object.HasProperty("OverriddenBackpackSize"))
    {
        Object.SetProperty<int32>("OverriddenBackpackSize", Value);
    }
}

void AFortPlayerControllerAthena::ServerReturnToMainMenu()
{
    Object.InvokeFunction("ServerReturnToMainMenu");
}

void AFortPlayerControllerAthena::ClientTravelToMap(const std::string& Url)
{
    const FUnrealRuntime& Runtime = Object.GetRuntime();

    const std::wstring WideUrl = FStringConv::ToWide(Url);
    const FRemoteAddress UrlStorage = Runtime.AllocateTransientWideString(WideUrl);

    struct FSwitchLevelParameters
    {
        FRemoteAddress UrlData = InvalidRemoteAddress;
        int32 UrlNum = 0;
        int32 UrlMax = 0;
    } Parameters;

    Parameters.UrlData = UrlStorage;
    Parameters.UrlNum = static_cast<int32>(WideUrl.size() + 1);
    Parameters.UrlMax = Parameters.UrlNum;

    Object.InvokeFunction("SwitchLevel", &Parameters, sizeof(Parameters));
}

void AFortPlayerControllerAthena::RespawnAfterDeath()
{
    Object.InvokeFunction("RespawnPlayerAfterDeath");
}

void AFortPlayerControllerAthena::ActivateQuickBarSlot(EFortQuickBars QuickBar, int32 Slot)
{
    struct FActivateSlotParameters
    {
        uint8 QuickBarType = 0;
        uint8 Padding[3] = {};
        int32 Slot = 0;
        float ActivateDelay = 0.0f;
        bool bUpdatePreviousFocusedSlot = true;
        uint8 TrailingPadding[3] = {};
    } Parameters;

    Parameters.QuickBarType = ToUnderlying(QuickBar);
    Parameters.Slot = Slot;

    Object.InvokeFunction("ActivateSlot", &Parameters, sizeof(Parameters));
}

void AFortPlayerControllerAthena::ForceUpdateQuickBar(EFortQuickBars QuickBar)
{
    struct FForceUpdateQuickbarParameters
    {
        uint8 QuickBarToRefresh = 0;
        uint8 Padding[7] = {};
    } Parameters;

    Parameters.QuickBarToRefresh = ToUnderlying(QuickBar);
    Object.InvokeFunction("ForceUpdateQuickbar", &Parameters, sizeof(Parameters));
}

void AFortPlayerControllerAthena::HandleWorldInventoryLocalUpdate()
{
    Object.InvokeFunction("HandleWorldInventoryLocalUpdate");
}

void AFortPlayerControllerAthena::SendEndOfMatch(bool bVictory)
{
    struct FClientSendEndBattleRoyaleMatchForPlayerParameters
    {
        bool bSuccess = false;
        uint8 Padding[7] = {};
        uint8 RewardResult[0x40] = {};
    } Parameters;

    Parameters.bSuccess = bVictory;
    Object.InvokeFunction("ClientSendEndBattleRoyaleMatchForPlayer", &Parameters, sizeof(Parameters));
}

bool AFortPlayerControllerAthena::IsLocalController() const
{
    struct FIsLocalControllerParameters
    {
        bool ReturnValue = false;
    } Parameters;

    return Object.InvokeFunction("IsLocalController", &Parameters, sizeof(Parameters)) && Parameters.ReturnValue;
}

void AFortPlayerControllerAthena::EnsureWorldInventory() const
{
    if (GetWorldInventory())
    {
        return;
    }

    const FObjectHandle InventoryClass = Object.GetObjectProperty("WorldInventoryClass");
    if (!InventoryClass)
    {
        return;
    }

    const AActor Inventory = UGameplayStatics::SpawnActor(*this, InventoryClass, FTransform(), ESpawnActorCollisionHandlingMethod::AlwaysSpawn, *this);
    if (Inventory)
    {
        Object.SetObjectProperty("WorldInventory", Inventory.GetObject());
    }
}

void AFortPlayerControllerAthena::EnsureQuickBars() const
{
    if (GetQuickBars())
    {
        return;
    }

    const FObjectHandle QuickBarsClass = Object.GetRuntime().FindClass("FortQuickBarsAthena");
    if (!QuickBarsClass)
    {
        UE_LOG_WARNING("Athena", "FortQuickBarsAthena class not found");
        return;
    }

    const AActor QuickBars = UGameplayStatics::SpawnActor(*this, QuickBarsClass, FTransform(), ESpawnActorCollisionHandlingMethod::AlwaysSpawn, *this);
    if (!QuickBars)
    {
        UE_LOG_WARNING("Athena", "Failed to spawn quickbars for " + GetName());
        return;
    }

    Object.SetObjectProperty("QuickBars", QuickBars.GetObject());
    Object.InvokeFunction("OnRep_QuickBar");
    UE_LOG_DISPLAY("Athena", "Spawned quickbars for " + GetName());
}

void AFortPlayerControllerAthena::ApplyDefaultCharacterParts() const
{
    const FFortBuildProfile& Profile = GetActiveBuildProfile();
    const FUnrealRuntime& Runtime = Object.GetRuntime();

    AFortPlayerStateAthena PlayerState = GetPlayerState();
    if (!PlayerState)
    {
        return;
    }

    PlayerState.SetCharacterPart(EFortCustomPartType::Head, Runtime.FindOrLoadObject(Profile.AssetPaths.DefaultHeadPart));
    PlayerState.SetCharacterPart(EFortCustomPartType::Body, Runtime.FindOrLoadObject(Profile.AssetPaths.DefaultBodyPart));
    PlayerState.ApplyCharacterParts();
}

bool AFortPlayerControllerAthena::ApplyCosmeticLoadout(const AFortPlayerPawnAthena& Pawn) const
{
    const FUnrealRuntime& Runtime = Object.GetRuntime();

    AFortPlayerStateAthena PlayerState = GetPlayerState();
    if (!PlayerState)
    {
        return false;
    }

    const std::string AccountId = PlayerState.GetUniqueIdString();
    const std::string CharacterId = FFortMcpProfileAthena::QueryFavoriteCharacter(FFortniteGameModule::Get().GetMatchSettings().BackendUrl, AccountId);
    if (CharacterId.empty())
    {
        UE_LOG_DISPLAY("Athena", GetName() + " (" + AccountId + ") has no favorite character, using the default parts");
        return false;
    }

    const FObjectHandle Character = Runtime.FindOrLoadObject("/Game/Athena/Items/Cosmetics/Characters/" + CharacterId + "." + CharacterId);
    const FObjectHandle HeroDefinition = Character ? Character.GetObjectProperty("HeroDefinition") : FObjectHandle();
    if (!HeroDefinition)
    {
        UE_LOG_WARNING("Athena", "Character " + CharacterId + " has no hero definition");
        return false;
    }

    int32 PartCount = 0;
    ForEachSoftObject(Runtime, HeroDefinition, "Specializations", [&](const FObjectHandle& Specialization)
    {
        ForEachSoftObject(Runtime, Specialization, "CharacterParts", [&](const FObjectHandle& Part)
        {
            PlayerState.SetCharacterPart(static_cast<EFortCustomPartType>(Part.GetProperty<uint8>("CharacterPartType", 0)), Part);
            ++PartCount;
        });
    });

    if (PartCount == 0)
    {
        UE_LOG_WARNING("Athena", "Character " + CharacterId + " has no character parts");
        return false;
    }

    SetLoadoutCharacter(Object, Character);
    SetLoadoutCharacter(Pawn.GetObject(), Character);
    Pawn.GetObject().InvokeFunction("OnRep_CustomizationLoadout");
    PlayerState.SetHeroType(HeroDefinition);
    PlayerState.ApplyCharacterParts();

    UE_LOG_DISPLAY("Athena", GetName() + " wears " + CharacterId + " (" + std::to_string(PartCount) + " parts)");
    return true;
}

void AFortPlayerControllerAthena::GiveAthenaAbilities() const
{
    const FEngineRuntime& EngineRuntime = FFortniteGameModule::Get().GetEngineRuntime();
    const FObjectHandle AbilitySystemComponent = GetPlayerState().GetObject().GetObjectProperty("AbilitySystemComponent");

    if (!AbilitySystemComponent)
    {
        UE_LOG_WARNING("Athena", GetName() + " has no ability system component");
        return;
    }

    for (const std::string& AbilitySetPath : GetActiveBuildProfile().AssetPaths.AbilitySets)
    {
        const UFortAbilitySet AbilitySet(Object.GetRuntime().FindOrLoadObject(AbilitySetPath));
        if (!AbilitySet)
        {
            UE_LOG_WARNING("Athena", "Ability set " + AbilitySetPath + " could not be loaded");
            continue;
        }

        const int32 GrantedCount = AbilitySet.GiveToAbilitySystem(EngineRuntime, AbilitySystemComponent);
        if (GrantedCount > 0)
        {
            UE_LOG_DISPLAY("Athena", "Gave " + std::to_string(GrantedCount) + " abilities from " + AbilitySet.GetName() + " to " + GetName());
        }

        return;
    }

    UE_LOG_WARNING("Athena", "No ability set could be given to " + GetName());
}

void AFortPlayerControllerAthena::GiveStartingInventory() const
{
    const FFortInventory Inventory(*this);
    if (!Inventory.IsValid() || Inventory.GetItemCount() > 0)
    {
        return;
    }

    const FAssetPathProfile& Paths = GetActiveBuildProfile().AssetPaths;
    const FUnrealRuntime& Runtime = Object.GetRuntime();

    std::vector<std::string> Items = { Paths.DefaultPickaxe, Paths.EditTool };
    Items.insert(Items.end(), Paths.BuildingItems.begin(), Paths.BuildingItems.end());

    for (const std::string& ItemPath : Items)
    {
        Inventory.GiveItem(Runtime.FindOrLoadObject(ItemPath), 1, 1);
    }

    Inventory.ApplyDefaultLoadout(FFortniteGameModule::Get().GetMatchSettings().StartingLoadout);
}

void AFortPlayerControllerAthena::SetupAthenaPawn(const AFortPlayerPawnAthena& Pawn) const
{
    if (!Pawn)
    {
        return;
    }

    EnsureWorldInventory();
    EnsureQuickBars();

    if (!ApplyCosmeticLoadout(Pawn))
    {
        ApplyDefaultCharacterParts();
    }

    GiveAthenaAbilities();
    GiveStartingInventory();
}

ENativeOverrideResult AFortPlayerControllerAthena::execServerAcknowledgePossession(const FNativeFunctionCall& Call)
{
    struct FServerAcknowledgePossessionParameters
    {
        FRemoteAddress P = InvalidRemoteAddress;
    };

    const FServerAcknowledgePossessionParameters Parameters = Call.GetParameters<FServerAcknowledgePossessionParameters>();
    Call.GetContext().SetObjectProperty("AcknowledgedPawn", Call.GetRuntime().MakeHandle(Parameters.P));
    return ENativeOverrideResult::Handled;
}

ENativeOverrideResult AFortPlayerControllerAthena::execServerExecuteInventoryItem(const FNativeFunctionCall& Call)
{
    struct FServerExecuteInventoryItemParameters
    {
        FGuid ItemGuid;
    };

    static const FObjectHandle WeaponDefinitionClass = Call.GetRuntime().FindClass("FortWeaponItemDefinition");

    const FServerExecuteInventoryItemParameters Parameters = Call.GetParameters<FServerExecuteInventoryItemParameters>();
    const AFortPlayerControllerAthena Controller(Call.GetContext());
    const AFortPlayerPawnAthena Pawn = Controller.GetPawn();

    if (!Pawn)
    {
        return ENativeOverrideResult::Handled;
    }

    const FFortItemEntryView Entry = FFortInventory(Controller).FindItemByGuid(Parameters.ItemGuid);
    if (Entry.IsValid() && Entry.ItemDefinition.IsA(WeaponDefinitionClass))
    {
        Pawn.EquipWeaponDefinition(Entry.ItemDefinition, Parameters.ItemGuid);
    }

    return ENativeOverrideResult::Handled;
}

ENativeOverrideResult AFortPlayerControllerAthena::execServerAttemptInteract(const FNativeFunctionCall& Call)
{
    struct FServerAttemptInteractParameters
    {
        FRemoteAddress ReceivingActor = InvalidRemoteAddress;
        FRemoteAddress InteractComponent = InvalidRemoteAddress;
        uint8 InteractType = 0;
        uint8 Padding[0x7] = {};
        FRemoteAddress OptionalObjectData = InvalidRemoteAddress;
    };

    static const FObjectHandle ContainerClass = Call.GetRuntime().FindClass("BuildingContainer");

    const FServerAttemptInteractParameters Parameters = Call.GetParameters<FServerAttemptInteractParameters>();
    ABuildingContainer Container(Call.GetRuntime().MakeHandle(Parameters.ReceivingActor));

    if (!Container || !Container.GetObject().IsA(ContainerClass))
    {
        return ENativeOverrideResult::ContinueToOriginal;
    }

    Container.SpawnLoot(AFortPlayerControllerAthena(Call.GetContext()).GetPawn());
    return ENativeOverrideResult::Handled;
}

ENativeOverrideResult AFortPlayerControllerAthena::execServerHandlePickup(const FNativeFunctionCall& Call)
{
    struct FServerHandlePickupParameters
    {
        FRemoteAddress Pickup = InvalidRemoteAddress;
        float InFlyTime = 0.0f;
        FVector InStartDirection;
        bool bPlayPickupSound = false;
        uint8 Padding[0x7] = {};
    };

    static_assert(sizeof(FServerHandlePickupParameters) == 0x20);

    const FUnrealRuntime& Runtime = Call.GetRuntime();
    const FServerHandlePickupParameters Parameters = Call.GetParameters<FServerHandlePickupParameters>();
    const AFortPlayerPawnAthena Pawn(Call.GetContext());
    AActor Pickup(Runtime.MakeHandle(Parameters.Pickup));

    if (!Pawn || !Pickup || Pickup.GetObject().GetBoolProperty("bPickedUp"))
    {
        return ENativeOverrideResult::Handled;
    }

    const AFortPlayerControllerAthena Controller(Pawn.GetObject().GetObjectProperty("Controller"));
    const FRemoteAddress Entry = Pickup.GetObject().GetPropertyAddress("PrimaryPickupItemEntry");

    if (!Controller || Entry == InvalidRemoteAddress)
    {
        return ENativeOverrideResult::Handled;
    }

    const FObjectHandle ItemDefinition = Runtime.MakeHandle(Runtime.GetMemory().ReadPointer(Entry + FFortItemEntryLayout::ItemDefinition));
    const int32 Count = Runtime.GetMemory().Read<int32>(Entry + FFortItemEntryLayout::Count);

    if (!FFortInventory(Controller).GiveItem(ItemDefinition, Count, 1))
    {
        return ENativeOverrideResult::Handled;
    }

    Pickup.GetObject().SetBoolProperty("bPickedUp", true);
    Pickup.GetObject().InvokeFunction("OnRep_bPickedUp");
    Pickup.DestroyActor();

    UE_LOG_DISPLAY("Loot", Controller.GetName() + " picked up " + std::to_string(Count) + " " + ItemDefinition.GetName());
    return ENativeOverrideResult::Handled;
}
