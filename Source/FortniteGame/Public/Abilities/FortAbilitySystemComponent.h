#pragma once

#include "Runtime/CoreUObject/Public/UObject/NativeFunctionOverrides.h"
#include "Runtime/CoreUObject/Public/UObject/Object.h"

struct FPredictionKey
{
    int16 Current = 0;
    int16 Base = 0;
    uint8 Padding0[0x4] = {};
    FRemoteAddress PredictiveConnection = InvalidRemoteAddress;
    bool bIsStale = false;
    bool bIsServerInitiated = false;
    uint8 Padding1[0x6] = {};
};

static_assert(sizeof(FPredictionKey) == 0x18);

class UFortAbilitySystemComponent : public UObject
{
public:
    using UObject::UObject;

    FRemoteAddress FindAbilitySpecFromHandle(int32 Handle) const;

    FObjectHandle FindAbilityFromHandle(int32 Handle) const;

    bool HasAbility(const FObjectHandle& Ability) const;

    std::string DescribeActiveAbilities() const;

    void InternalServerTryActivateAbility(int32 Handle, bool InputPressed, const FPredictionKey& PredictionKey) const;

    static ENativeOverrideResult execServerTryActivateAbility(const FNativeFunctionCall& Call);

    static ENativeOverrideResult execServerAbilityRPCBatch(const FNativeFunctionCall& Call);

private:
    bool InternalTryActivateAbility(int32 Handle, const FPredictionKey& PredictionKey) const;

    void ClientActivateAbilityFailed(int32 Handle, int16 PredictionKey) const;

    void MarkAbilitySpecDirty(FRemoteAddress Spec) const;

    template<typename VisitorType>
    void ForEachSpec(VisitorType&& Visitor) const;
};
