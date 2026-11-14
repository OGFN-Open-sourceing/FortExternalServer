#include "FortniteGame/Public/Abilities/FortAbilitySystemComponent.h"
#include "FortniteGame/Public/FortniteGameModule.h"
#include "Runtime/Engine/Classes/Engine/NetSerialization.h"

namespace
{
    struct FAbilitySpecLayout
    {
        static constexpr int32 ContainerItems = 0xB0;
        static constexpr int32 Stride = 0xC8;
        static constexpr int32 Handle = 0x0C;
        static constexpr int32 Ability = 0x10;
        static constexpr int32 ActiveCount = 0x28;
        static constexpr int32 InputFlags = 0x29;
        static constexpr uint8 InputPressedMask = 0x01;
    };

    std::string DescribeAbility(const FObjectHandle& Ability, int32 Handle)
    {
        return Ability ? Ability.GetClass().GetName() : "unknown handle " + std::to_string(Handle);
    }

    void SetInputPressed(const FRemoteMemory& Memory, FRemoteAddress Spec, bool bPressed)
    {
        const uint8 Flags = Memory.Read<uint8>(Spec + FAbilitySpecLayout::InputFlags);
        Memory.Write<uint8>(Spec + FAbilitySpecLayout::InputFlags,
            bPressed ? static_cast<uint8>(Flags | FAbilitySpecLayout::InputPressedMask) : static_cast<uint8>(Flags & ~FAbilitySpecLayout::InputPressedMask));
    }
}

template<typename VisitorType>
void UFortAbilitySystemComponent::ForEachSpec(VisitorType&& Visitor) const
{
    const FRemoteAddress Container = Object.GetPropertyAddress("ActivatableAbilities");
    if (Container == InvalidRemoteAddress)
    {
        return;
    }

    const FUnrealRuntime& Runtime = Object.GetRuntime();
    const FRemoteMemory& Memory = Runtime.GetMemory();
    const FRemoteAddress Items = Container + FAbilitySpecLayout::ContainerItems;
    const FRemoteAddress Data = Memory.ReadPointer(Items + FUnrealLayout::FScriptArray_Data);
    const int32 Num = Memory.Read<int32>(Items + FUnrealLayout::FScriptArray_ArrayNum);

    for (int32 Index = 0; Data != InvalidRemoteAddress && Index < Num; ++Index)
    {
        const FRemoteAddress Spec = Data + static_cast<uint64>(Index) * FAbilitySpecLayout::Stride;
        const int32 Handle = Memory.Read<int32>(Spec + FAbilitySpecLayout::Handle);
        const FObjectHandle Ability = Runtime.MakeHandle(Memory.ReadPointer(Spec + FAbilitySpecLayout::Ability));
        const uint8 ActiveCount = Memory.Read<uint8>(Spec + FAbilitySpecLayout::ActiveCount);

        if (!Visitor(Spec, Handle, Ability, ActiveCount))
        {
            return;
        }
    }
}

FRemoteAddress UFortAbilitySystemComponent::FindAbilitySpecFromHandle(int32 Handle) const
{
    FRemoteAddress Result = InvalidRemoteAddress;

    ForEachSpec([&Result, Handle](FRemoteAddress Spec, int32 SpecHandle, const FObjectHandle&, uint8)
    {
        if (SpecHandle != Handle)
        {
            return true;
        }

        Result = Spec;
        return false;
    });

    return Result;
}

FObjectHandle UFortAbilitySystemComponent::FindAbilityFromHandle(int32 Handle) const
{
    const FRemoteAddress Spec = FindAbilitySpecFromHandle(Handle);
    return Spec != InvalidRemoteAddress ? Object.GetRuntime().MakeHandle(Object.GetRuntime().GetMemory().ReadPointer(Spec + FAbilitySpecLayout::Ability)) : FObjectHandle();
}

bool UFortAbilitySystemComponent::HasAbility(const FObjectHandle& Ability) const
{
    bool bFound = false;

    ForEachSpec([&bFound, &Ability](FRemoteAddress, int32, const FObjectHandle& SpecAbility, uint8)
    {
        bFound = SpecAbility.GetAddress() == Ability.GetAddress();
        return !bFound;
    });

    return bFound;
}

std::string UFortAbilitySystemComponent::DescribeActiveAbilities() const
{
    std::string Result;
    int32 Total = 0;

    ForEachSpec([&Result, &Total](FRemoteAddress, int32 Handle, const FObjectHandle& Ability, uint8 ActiveCount)
    {
        ++Total;

        if (ActiveCount > 0)
        {
            Result += (Result.empty() ? "" : ", ") + DescribeAbility(Ability, Handle);
        }

        return true;
    });

    return std::to_string(Total) + " abilities, active: " + (Result.empty() ? "none" : Result);
}

void UFortAbilitySystemComponent::InternalServerTryActivateAbility(int32 Handle, bool InputPressed, const FPredictionKey& PredictionKey) const
{
    const FRemoteMemory& Memory = Object.GetRuntime().GetMemory();

    FRemoteAddress Spec = FindAbilitySpecFromHandle(Handle);
    if (Spec == InvalidRemoteAddress)
    {
        UE_LOG_WARNING("Abilities", "Client tried to activate unknown handle " + std::to_string(Handle));
        ClientActivateAbilityFailed(Handle, PredictionKey.Current);
        return;
    }

    const std::string AbilityName = DescribeAbility(FindAbilityFromHandle(Handle), Handle);

    SetInputPressed(Memory, Spec, true);

    const bool bActivated = InternalTryActivateAbility(Handle, PredictionKey);

    if (bActivated)
    {
        UE_LOG_DISPLAY("Abilities", "Activated " + AbilityName + (InputPressed ? " with input pressed" : ""));
    }
    else
    {
        UE_LOG_WARNING("Abilities", "Server could not activate " + AbilityName);
        ClientActivateAbilityFailed(Handle, PredictionKey.Current);
    }

    Spec = FindAbilitySpecFromHandle(Handle);
    if (Spec == InvalidRemoteAddress)
    {
        return;
    }

    if (!bActivated)
    {
        SetInputPressed(Memory, Spec, false);
    }

    MarkAbilitySpecDirty(Spec);
}

bool UFortAbilitySystemComponent::InternalTryActivateAbility(int32 Handle, const FPredictionKey& PredictionKey) const
{
    const FRemoteAddress Function = FFortniteGameModule::Get().GetEngineRuntime().GetFunctions().AbilitySystemInternalTryActivateAbility;
    const FUnrealRuntime& Runtime = Object.GetRuntime();

    if (Function == InvalidRemoteAddress)
    {
        return false;
    }

    const FRemoteAddress KeyStorage = Runtime.AcquireScratch(sizeof(FPredictionKey));
    const FRemoteAddress InstanceStorage = Runtime.AcquireScratch(sizeof(FRemoteAddress));

    if (KeyStorage == InvalidRemoteAddress || InstanceStorage == InvalidRemoteAddress)
    {
        return false;
    }

    Runtime.GetMemory().Write<FPredictionKey>(KeyStorage, PredictionKey);

    const uint64 Result = Runtime.GetBridge().CallFunction(Function,
        { Object.GetAddress(), static_cast<uint64>(static_cast<uint32>(Handle)), KeyStorage, InstanceStorage, 0, 0 });

    return (Result & 0xFF) != 0;
}

void UFortAbilitySystemComponent::ClientActivateAbilityFailed(int32 Handle, int16 PredictionKey) const
{
    struct FClientActivateAbilityFailedParameters
    {
        int32 AbilityToActivate = InvalidIndex;
        int16 PredictionKey = 0;
        uint8 Padding[0x2] = {};
    } Parameters;

    Parameters.AbilityToActivate = Handle;
    Parameters.PredictionKey = PredictionKey;
    Object.InvokeFunction("ClientActivateAbilityFailed", &Parameters, sizeof(Parameters));
}

void UFortAbilitySystemComponent::MarkAbilitySpecDirty(FRemoteAddress Spec) const
{
    FFastArraySerializer::MarkItemDirty(Object.GetRuntime().GetMemory(), Object.GetPropertyAddress("ActivatableAbilities"), Spec);
}

ENativeOverrideResult UFortAbilitySystemComponent::execServerTryActivateAbility(const FNativeFunctionCall& Call)
{
    struct FServerTryActivateAbilityParameters
    {
        int32 AbilityToActivate = InvalidIndex;
        bool InputPressed = false;
        uint8 Padding[0x3] = {};
        FPredictionKey PredictionKey;
    };

    const FServerTryActivateAbilityParameters Parameters = Call.GetParameters<FServerTryActivateAbilityParameters>();
    UFortAbilitySystemComponent(Call.GetContext()).InternalServerTryActivateAbility(Parameters.AbilityToActivate, Parameters.InputPressed, Parameters.PredictionKey);
    return ENativeOverrideResult::Handled;
}

ENativeOverrideResult UFortAbilitySystemComponent::execServerAbilityRPCBatch(const FNativeFunctionCall& Call)
{
    struct FServerAbilityRPCBatchParameters
    {
        int32 AbilitySpecHandle = InvalidIndex;
        uint8 Padding[0x3C] = {};
        bool InputPressed = false;
        bool Ended = false;
        bool Started = false;
    };

    const FServerAbilityRPCBatchParameters Parameters = Call.GetParameters<FServerAbilityRPCBatchParameters>();
    const UFortAbilitySystemComponent Component(Call.GetContext());

    UE_LOG_DISPLAY("Abilities", "Client batches " + DescribeAbility(Component.FindAbilityFromHandle(Parameters.AbilitySpecHandle), Parameters.AbilitySpecHandle) +
        (Parameters.Started ? " started" : "") + (Parameters.Ended ? " ended" : ""));
    return ENativeOverrideResult::ContinueToOriginal;
}
