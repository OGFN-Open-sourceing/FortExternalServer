#include "Runtime/CoreUObject/Public/UObject/UnrealRuntime.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace
{
    constexpr size_t ScratchArenaBytes = 0x100000;

    uint64 MakeCacheKey(FRemoteAddress OwnerAddress, std::string_view Name)
    {
        uint64 Hash = 0xCBF29CE484222325ull ^ OwnerAddress;

        for (const char Character : Name)
        {
            Hash ^= static_cast<uint64>(static_cast<uint8>(Character));
            Hash *= 0x100000001B3ull;
        }

        return Hash;
    }

    constexpr int32 NameResolveAttempts = 2;

    bool IsPlausibleName(const std::string& Value)
    {
        return !Value.empty() && std::all_of(Value.begin(), Value.end(), [](char Character) { return Character >= 0x20 && Character <= 0x7E; });
    }

    uint64 MakeNameKey(FName Name)
    {
        return (static_cast<uint64>(static_cast<uint32>(Name.ComparisonIndex)) << 32) | static_cast<uint32>(Name.Number);
    }
}

bool FUnrealGlobals::IsComplete() const
{
    return ObjectArray != InvalidRemoteAddress && StaticFindObject != InvalidRemoteAddress && NameConstructor != InvalidRemoteAddress &&
        NameToString != InvalidRemoteAddress && ProcessEvent != InvalidRemoteAddress && MemoryRealloc != InvalidRemoteAddress;
}

void FUnrealRuntime::SetObjectArrayLayout(bool bChunked, int32 InObjectsPerChunk)
{
    bChunkedObjectArray = bChunked;
    ObjectsPerChunk = InObjectsPerChunk > 0 ? InObjectsPerChunk : FUnrealLayout::FChunkedObjectArray_ChunkBytes / FUnrealLayout::FUObjectItem_Stride;
}

bool FUnrealRuntime::Initialize(FGameThreadBridge& InBridge, const FModuleImage& InImage, const FUnrealGlobals& InGlobals)
{
    Bridge = &InBridge;
    Image = &InImage;
    Globals = InGlobals;

    ScratchArena = Bridge->GetArena().AllocateZeroed(ScratchArenaBytes, 16);
    ScratchArenaSize = ScratchArena != InvalidRemoteAddress ? ScratchArenaBytes : 0;
    ScratchCursor = 0;

    if (ScratchArena == InvalidRemoteAddress)
    {
        UE_LOG_ERROR("CoreUObject", "Failed to reserve the remote scratch arena");
        return false;
    }

    if (!ValidateGlobals())
    {
        return false;
    }

    UE_LOG_DISPLAY("CoreUObject", "Object array at " + FStringConv::ToHex(Globals.ObjectArray) + " holding " + std::to_string(GetObjectCount()) + " objects");
    return true;
}

bool FUnrealRuntime::WaitForObjectArray(int32 MinimumObjectCount, uint64 TimeoutMilliseconds) const
{
    const uint64 Deadline = FWindowsPlatform::GetTimeMilliseconds() + TimeoutMilliseconds;

    while (FWindowsPlatform::GetTimeMilliseconds() < Deadline)
    {
        if (GetObjectCount() >= MinimumObjectCount)
        {
            return true;
        }

        FWindowsPlatform::SleepMilliseconds(250);
    }

    return false;
}

bool FUnrealRuntime::IsInitialized() const
{
    return Bridge != nullptr && Image != nullptr && Globals.IsComplete();
}

const FUnrealGlobals& FUnrealRuntime::GetGlobals() const
{
    return Globals;
}

const FEngineVersionInfo& FUnrealRuntime::GetVersionInfo() const
{
    return VersionInfo;
}

const FRemoteMemory& FUnrealRuntime::GetMemory() const
{
    return Bridge->GetMemory();
}

FGameThreadBridge& FUnrealRuntime::GetBridge() const
{
    return *Bridge;
}

const FModuleImage& FUnrealRuntime::GetImage() const
{
    return *Image;
}

bool FUnrealRuntime::ValidateGlobals() const
{
    const std::vector<std::pair<FRemoteAddress, const char*>> Entries = { { Globals.ObjectArray, "GObjects" }, { Globals.NameToString, "AppendString" },
        { Globals.ProcessEvent, "ProcessEvent" }, { Globals.MemoryRealloc, "Realloc" }, { Globals.StaticFindObject, "StaticFindObject" },
        { Globals.NameConstructor, "FNameConstructor" } };

    bool bValid = true;

    for (const auto& [Address, Label] : Entries)
    {
        if (Address == InvalidRemoteAddress || !Image->ContainsAddress(Address))
        {
            UE_LOG_ERROR("CoreUObject", std::string(Label) + " is missing from the build profile or lies outside the game image");
            bValid = false;
            continue;
        }

        UE_LOG_DISPLAY("CoreUObject", std::string(Label) + " at " + FStringConv::ToHex(Address));
    }

    return bValid;
}

bool FUnrealRuntime::RefreshVersionInfo()
{
    const FObjectHandle DefaultObject = GetClassDefaultObject("KismetSystemLibrary");
    if (!DefaultObject)
    {
        return false;
    }

    struct FGetEngineVersionParameters
    {
        FRemoteAddress ReturnValueData = InvalidRemoteAddress;
        int32 ReturnValueNum = 0;
        int32 ReturnValueMax = 0;
    } Parameters;

    if (!DefaultObject.InvokeFunction("GetEngineVersion", &Parameters, sizeof(Parameters)))
    {
        return false;
    }

    VersionInfo.VersionString = FStringConv::ToNarrow(GetMemory().ReadWideString(Parameters.ReturnValueData, 256));

    const size_t FirstDash = VersionInfo.VersionString.find('-');
    const size_t FirstPlus = VersionInfo.VersionString.find('+');

    if (FirstDash != std::string::npos && FirstPlus != std::string::npos && FirstPlus > FirstDash)
    {
        std::string EngineText = VersionInfo.VersionString.substr(0, FirstDash);
        if (EngineText.find('.') != EngineText.rfind('.'))
        {
            EngineText = EngineText.substr(0, EngineText.rfind('.'));
        }

        VersionInfo.EngineVersion = FStringConv::ParseDouble(EngineText, 0.0);
        VersionInfo.Changelist = static_cast<int32>(FStringConv::ParseInt(VersionInfo.VersionString.substr(FirstDash + 1, FirstPlus - FirstDash - 1), 0));
    }

    const size_t ReleaseMarker = VersionInfo.VersionString.rfind("Release-");
    if (ReleaseMarker != std::string::npos)
    {
        VersionInfo.FortniteVersion = FStringConv::ParseDouble(VersionInfo.VersionString.substr(ReleaseMarker + 8), 0.0);
    }

    UE_LOG_DISPLAY("CoreUObject", "Engine version string " + VersionInfo.VersionString);
    return true;
}

FRemoteAddress FUnrealRuntime::GetObjectItemArray() const
{
    return GetMemory().ReadPointer(Globals.ObjectArray + FUnrealLayout::TUObjectArray_Objects);
}

int32 FUnrealRuntime::GetObjectCount() const
{
    const int32 CountOffset = bChunkedObjectArray ? FUnrealLayout::FChunkedObjectArray_NumElements : FUnrealLayout::TUObjectArray_NumElements;
    return GetMemory().Read<int32>(Globals.ObjectArray + CountOffset);
}

FRemoteAddress FUnrealRuntime::GetObjectItemAddress(int32 Index) const
{
    if (Index < 0 || Index >= GetObjectCount())
    {
        return InvalidRemoteAddress;
    }

    const FRemoteAddress ItemArray = GetObjectItemArray();
    if (ItemArray == InvalidRemoteAddress)
    {
        return InvalidRemoteAddress;
    }

    if (!bChunkedObjectArray)
    {
        return ItemArray + static_cast<uint64>(Index) * FUnrealLayout::FUObjectItem_Stride;
    }

    const FRemoteAddress Chunk = GetMemory().ReadCachedPointer(ItemArray + static_cast<uint64>(Index / ObjectsPerChunk) * sizeof(FRemoteAddress));
    if (Chunk == InvalidRemoteAddress)
    {
        return InvalidRemoteAddress;
    }

    return Chunk + static_cast<uint64>(Index % ObjectsPerChunk) * FUnrealLayout::FUObjectItem_Stride;
}

FObjectHandle FUnrealRuntime::GetObjectByIndex(int32 Index) const
{
    const FRemoteAddress ItemAddress = GetObjectItemAddress(Index);
    if (ItemAddress == InvalidRemoteAddress)
    {
        return FObjectHandle();
    }

    return MakeHandle(GetMemory().ReadCachedPointer(ItemAddress + FUnrealLayout::FUObjectItem_Object));
}

bool FUnrealRuntime::AddToRoot(const FObjectHandle& Object) const
{
    if (!Object)
    {
        return false;
    }

    const FRemoteAddress ItemAddress = GetObjectItemAddress(GetMemory().Read<int32>(Object.GetAddress() + FUnrealLayout::UObject_InternalIndex));
    if (ItemAddress == InvalidRemoteAddress || GetMemory().ReadPointer(ItemAddress + FUnrealLayout::FUObjectItem_Object) != Object.GetAddress())
    {
        return false;
    }

    const int32 Flags = GetMemory().Read<int32>(ItemAddress + FUnrealLayout::FUObjectItem_Flags);
    return GetMemory().Write<int32>(ItemAddress + FUnrealLayout::FUObjectItem_Flags, Flags | FUnrealLayout::InternalObjectFlag_RootSet);
}

FObjectHandle FUnrealRuntime::MakeHandle(FRemoteAddress Address) const
{
    return FObjectHandle(this, Address);
}

FRemoteAddress FUnrealRuntime::AcquireScratch(size_t Size) const
{
    if (ScratchArena == InvalidRemoteAddress || Size == 0 || Size > ScratchArenaSize)
    {
        UE_LOG_ERROR("Runtime", "Scratch request of " + std::to_string(Size) + " bytes cannot be served");
        return InvalidRemoteAddress;
    }

    size_t AlignedCursor = AlignUp<size_t>(ScratchCursor, 16);
    if (AlignedCursor + Size > ScratchArenaSize)
    {
        UE_LOG_VERBOSE("Runtime", "Scratch arena wrapped");
        AlignedCursor = 0;
    }

    ScratchCursor = AlignedCursor + Size;

    const FRemoteAddress Address = ScratchArena + AlignedCursor;

    const std::vector<uint8> ZeroFill(Size, 0);
    if (!GetMemory().WriteRaw(Address, ZeroFill.data(), ZeroFill.size()))
    {
        return InvalidRemoteAddress;
    }

    return Address;
}

void FUnrealRuntime::ReleaseScratch() const
{
    ScratchCursor = 0;
}

void FUnrealRuntime::ReleaseTransientAllocations() const
{
    ReleaseScratch();
}

FRemoteAddress FUnrealRuntime::AllocateTransientWideString(const std::wstring& Value) const
{
    const size_t Size = (Value.size() + 1) * sizeof(wchar_t);
    const FRemoteAddress Address = AcquireScratch(Size);

    if (Address == InvalidRemoteAddress)
    {
        return InvalidRemoteAddress;
    }

    GetMemory().WriteRaw(Address, Value.c_str(), Size);
    return Address;
}

std::wstring FUnrealRuntime::ReadUnrealString(FRemoteAddress StringAddress) const
{
    const FRemoteAddress Data = GetMemory().ReadPointer(StringAddress + FUnrealLayout::FScriptArray_Data);
    const int32 Length = GetMemory().Read<int32>(StringAddress + FUnrealLayout::FScriptArray_ArrayNum);

    if (Data == InvalidRemoteAddress || Length <= 0)
    {
        return std::wstring();
    }

    return GetMemory().ReadWideString(Data, static_cast<size_t>(Length));
}

FName FUnrealRuntime::FindName(std::string_view Value) const
{
    const std::string Key(Value);

    const auto Cached = NameLookupCache.find(Key);
    if (Cached != NameLookupCache.end())
    {
        FName Result;
        Result.ComparisonIndex = Cached->second;
        return Result;
    }

    const FRemoteAddress NameStorage = AcquireScratch(sizeof(FName));
    const FRemoteAddress TextStorage = AllocateTransientWideString(FStringConv::ToWide(Value));

    if (NameStorage == InvalidRemoteAddress || TextStorage == InvalidRemoteAddress)
    {
        return FName();
    }

    Bridge->CallFunction(Globals.NameConstructor, { NameStorage, TextStorage, static_cast<uint64>(FUnrealLayout::FindNameMode) });

    const FName Result = GetMemory().Read<FName>(NameStorage);
    NameLookupCache[Key] = Result.ComparisonIndex;

    return Result;
}

FName FUnrealRuntime::CreateName(std::string_view Value) const
{
    const FRemoteAddress NameStorage = AcquireScratch(sizeof(FName));
    const FRemoteAddress TextStorage = AllocateTransientWideString(FStringConv::ToWide(Value));

    if (NameStorage == InvalidRemoteAddress || TextStorage == InvalidRemoteAddress)
    {
        return FName();
    }

    Bridge->CallFunction(Globals.NameConstructor, { NameStorage, TextStorage, static_cast<uint64>(FUnrealLayout::AddNameMode) });

    const FName Result = GetMemory().Read<FName>(NameStorage);
    NameLookupCache[std::string(Value)] = Result.ComparisonIndex;

    return Result;
}

std::string FUnrealRuntime::GetNameString(FName Name) const
{
    if (Name.ComparisonIndex == 0)
    {
        return "None";
    }

    const uint64 Key = MakeNameKey(Name);

    const auto Cached = NameStringCache.find(Key);
    if (Cached != NameStringCache.end())
    {
        return Cached->second;
    }

    for (int32 Attempt = 0; Attempt < NameResolveAttempts; ++Attempt)
    {
        const std::string Result = Attempt == 0 ? ReadNameEntryString(Name) : ResolveNameString(Name);
        if (IsPlausibleName(Result))
        {
            NameStringCache[Key] = Result;
            return Result;
        }
    }

    UE_LOG_WARNING("Runtime", "Name " + std::to_string(Name.ComparisonIndex) + "_" + std::to_string(Name.Number) + " resolved to an unreadable string");
    return std::string();
}

std::string FUnrealRuntime::ReadNameEntryString(FName Name) const
{
    if (Globals.NameEntries == InvalidRemoteAddress || Name.ComparisonIndex < 0)
    {
        return std::string();
    }

    const FRemoteAddress Names = GetMemory().ReadPointer(Globals.NameEntries);
    if (Names == InvalidRemoteAddress)
    {
        return std::string();
    }

    const int32 ChunkIndex = Name.ComparisonIndex / FUnrealLayout::TNameEntryArray_ElementsPerChunk;
    const int32 WithinChunkIndex = Name.ComparisonIndex % FUnrealLayout::TNameEntryArray_ElementsPerChunk;
    const FRemoteAddress Chunk = GetMemory().ReadPointer(Names + FUnrealLayout::TNameEntryArray_Chunks + static_cast<uint64>(ChunkIndex) * sizeof(FRemoteAddress));
    const FRemoteAddress Entry = Chunk != InvalidRemoteAddress ? GetMemory().ReadPointer(Chunk + static_cast<uint64>(WithinChunkIndex) * sizeof(FRemoteAddress)) : InvalidRemoteAddress;

    if (Entry == InvalidRemoteAddress)
    {
        return std::string();
    }

    const int32 Index = GetMemory().Read<int32>(Entry + FUnrealLayout::FNameEntry_Index);
    std::string Result = (Index & FUnrealLayout::FNameEntry_WideMask) != 0 ?
        FStringConv::ToNarrow(GetMemory().ReadWideString(Entry + FUnrealLayout::FNameEntry_Name, FUnrealLayout::NameSize)) :
        GetMemory().ReadAnsiString(Entry + FUnrealLayout::FNameEntry_Name, FUnrealLayout::NameSize);

    if (Name.Number != 0)
    {
        Result += "_" + std::to_string(Name.Number - 1);
    }

    return Result;
}

std::string FUnrealRuntime::ResolveNameString(FName Name) const
{
    const FRemoteAddress NameStorage = AcquireScratch(sizeof(FName));
    const FRemoteAddress StringStorage = AcquireScratch(FUnrealLayout::FScriptArray_Size);

    if (NameStorage == InvalidRemoteAddress || StringStorage == InvalidRemoteAddress)
    {
        return std::string();
    }

    const uint8 EmptyString[FUnrealLayout::FScriptArray_Size] = {};
    GetMemory().Write<FName>(NameStorage, Name);
    GetMemory().WriteRaw(StringStorage, EmptyString, sizeof(EmptyString));

    Bridge->CallFunction(Globals.NameToString, { NameStorage, StringStorage });

    const std::wstring Wide = ReadUnrealString(StringStorage);
    const std::string Result = FStringConv::ToNarrow(Wide);

    const FRemoteAddress Buffer = GetMemory().ReadPointer(StringStorage + FUnrealLayout::FScriptArray_Data);
    if (Buffer != InvalidRemoteAddress)
    {
        Bridge->CallFunction(Globals.MemoryRealloc, { Buffer, 0, 0 });
    }

    return Result;
}

FObjectHandle FUnrealRuntime::FindObject(std::string_view ObjectPath, const FObjectHandle& ClassHandle) const
{
    const FRemoteAddress TextStorage = AllocateTransientWideString(FStringConv::ToWide(ObjectPath));
    if (TextStorage == InvalidRemoteAddress)
    {
        return FObjectHandle();
    }

    const uint64 ClassArgument = ClassHandle.IsValid() ? ClassHandle.GetAddress() : 0;
    const uint64 PackageArgument = static_cast<uint64>(static_cast<int64>(FUnrealLayout::AnyPackageSentinel));

    const uint64 Result = Bridge->CallFunction(Globals.StaticFindObject, { ClassArgument, PackageArgument, TextStorage, 0 });
    return MakeHandle(Result);
}

FObjectHandle FUnrealRuntime::FindClass(std::string_view ClassPath) const
{
    static const std::string ClassPrefix = "Class ";

    if (FStringConv::StartsWithIgnoreCase(ClassPath, ClassPrefix))
    {
        return FindObject(ClassPath.substr(ClassPrefix.size()));
    }

    return FindObject(ClassPath);
}

FObjectHandle FUnrealRuntime::LoadObject(std::string_view ObjectPath, const FObjectHandle& ClassHandle) const
{
    if (Globals.StaticLoadObject == InvalidRemoteAddress)
    {
        return FObjectHandle();
    }

    const FRemoteAddress TextStorage = AllocateTransientWideString(FStringConv::ToWide(ObjectPath));
    if (TextStorage == InvalidRemoteAddress)
    {
        return FObjectHandle();
    }

    const uint64 ClassArgument = ClassHandle.IsValid() ? ClassHandle.GetAddress() : 0;

    const uint64 Result = Bridge->CallFunction(Globals.StaticLoadObject, { ClassArgument, 0, TextStorage, 0, 0, 0, 0 });
    return MakeHandle(Result);
}

FObjectHandle FUnrealRuntime::FindOrLoadObject(std::string_view ObjectPath, const FObjectHandle& ClassHandle) const
{
    const FObjectHandle Existing = FindObject(ObjectPath, ClassHandle);
    if (Existing)
    {
        return Existing;
    }

    return LoadObject(ObjectPath, ClassHandle);
}

FObjectHandle FUnrealRuntime::GetClassDefaultObject(std::string_view ClassName) const
{
    return FindObject(std::string("Default__") + std::string(ClassName));
}

FObjectHandle FUnrealRuntime::GetDefaultObject(const FObjectHandle& ClassHandle) const
{
    if (!ClassHandle)
    {
        return FObjectHandle();
    }

    return MakeHandle(GetMemory().ReadPointer(ClassHandle.GetAddress() + FUnrealLayout::UClass_ClassDefaultObject));
}

FObjectHandle FUnrealRuntime::FindInstanceImplementingVirtual(FRemoteAddress Function, int32& OutVirtualIndex) const
{
    OutVirtualIndex = InvalidIndex;

    const FRemoteMemory& Memory = Bridge->GetMemory();
    std::unordered_set<FRemoteAddress> RejectedTables;
    FRemoteAddress MatchingTable = InvalidRemoteAddress;

    const int32 Count = GetObjectCount();
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FObjectHandle Object = GetObjectByIndex(Index);
        if (!Object)
        {
            continue;
        }

        const FRemoteAddress Table = Memory.ReadPointer(Object.GetAddress() + FUnrealLayout::UObject_VirtualTable);
        if (!Image->ContainsAddress(Table) || RejectedTables.count(Table) != 0)
        {
            continue;
        }

        if (Table != MatchingTable)
        {
            const int32 VirtualIndex = Bridge->FindVirtualIndex(Object.GetAddress(), Function);
            if (VirtualIndex == InvalidIndex)
            {
                RejectedTables.insert(Table);
                continue;
            }

            MatchingTable = Table;
            OutVirtualIndex = VirtualIndex;
        }

        const uint32 ObjectFlags = Memory.Read<uint32>(Object.GetAddress() + FUnrealLayout::UObject_ObjectFlags);
        if ((ObjectFlags & FUnrealLayout::ObjectFlag_ClassDefaultObject) == 0)
        {
            return Object;
        }
    }

    OutVirtualIndex = InvalidIndex;
    return FObjectHandle();
}

std::vector<FObjectHandle> FUnrealRuntime::FindObjectsOfClass(const FObjectHandle& ClassHandle, int32 Limit) const
{
    std::vector<FObjectHandle> Results;

    if (!ClassHandle)
    {
        return Results;
    }

    const int32 Count = GetObjectCount();
    const FRemoteAddress ItemArray = GetObjectItemArray();

    GetMemory().InvalidateCache();

    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FRemoteAddress ObjectAddress = GetMemory().ReadCachedPointer(ItemArray + static_cast<uint64>(Index) * FUnrealLayout::FUObjectItem_Stride);
        if (ObjectAddress == InvalidRemoteAddress)
        {
            continue;
        }

        const FObjectHandle Candidate = MakeHandle(ObjectAddress);
        if (!Candidate.IsA(ClassHandle))
        {
            continue;
        }

        Results.push_back(Candidate);
        if (Limit > 0 && static_cast<int32>(Results.size()) >= Limit)
        {
            break;
        }
    }

    return Results;
}

std::vector<FObjectHandle> FUnrealRuntime::FindObjectsByNamePrefix(std::string_view Prefix, int32 Limit) const
{
    std::vector<FObjectHandle> Results;

    const int32 Count = GetObjectCount();
    const FRemoteAddress ItemArray = GetObjectItemArray();

    GetMemory().InvalidateCache();

    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FRemoteAddress ObjectAddress = GetMemory().ReadCachedPointer(ItemArray + static_cast<uint64>(Index) * FUnrealLayout::FUObjectItem_Stride);
        if (ObjectAddress == InvalidRemoteAddress)
        {
            continue;
        }

        const FObjectHandle Candidate = MakeHandle(ObjectAddress);
        if (!FStringConv::StartsWithIgnoreCase(Candidate.GetName(), Prefix))
        {
            continue;
        }

        Results.push_back(Candidate);
        if (Limit > 0 && static_cast<int32>(Results.size()) >= Limit)
        {
            break;
        }
    }

    return Results;
}

FPropertyInfo FUnrealRuntime::FindPropertyInStruct(FRemoteAddress StructAddress, std::string_view PropertyName) const
{
    FPropertyInfo Info;

    if (StructAddress == InvalidRemoteAddress)
    {
        return Info;
    }

    const uint64 CacheKey = MakeCacheKey(StructAddress, PropertyName);

    const auto Cached = PropertyCache.find(CacheKey);
    if (Cached != PropertyCache.end())
    {
        return Cached->second;
    }

    const FName TargetName = FindName(PropertyName);
    if (TargetName.ComparisonIndex == 0)
    {
        PropertyCache[CacheKey] = Info;
        return Info;
    }

    for (FRemoteAddress CurrentStruct = StructAddress; CurrentStruct != InvalidRemoteAddress;
         CurrentStruct = GetMemory().ReadPointer(CurrentStruct + FUnrealLayout::UStruct_SuperStruct))
    {
        for (FRemoteAddress Field = GetMemory().ReadPointer(CurrentStruct + FUnrealLayout::UStruct_Children); Field != InvalidRemoteAddress;
             Field = GetMemory().ReadPointer(Field + FUnrealLayout::UField_Next))
        {
            const FName FieldName = GetMemory().Read<FName>(Field + FUnrealLayout::UObject_Name);
            if (FieldName.ComparisonIndex != TargetName.ComparisonIndex)
            {
                continue;
            }

            Info.PropertyAddress = Field;
            Info.Offset = GetMemory().Read<int32>(Field + FUnrealLayout::UProperty_Offset_Internal);
            Info.ElementSize = GetMemory().Read<int32>(Field + FUnrealLayout::UProperty_ElementSize);
            Info.ArrayDim = GetMemory().Read<int32>(Field + FUnrealLayout::UProperty_ArrayDim);
            Info.PropertyFlags = GetMemory().Read<uint64>(Field + FUnrealLayout::UProperty_PropertyFlags);

            const FObjectHandle FieldClass = MakeHandle(GetMemory().ReadPointer(Field + FUnrealLayout::UObject_Class));
            if (FieldClass && FieldClass.GetName() == "BoolProperty")
            {
                Info.bIsBitfield = true;
                Info.ByteOffset = GetMemory().Read<uint8>(Field + FUnrealLayout::UBoolProperty_ByteOffset);
                Info.FieldMask = GetMemory().Read<uint8>(Field + FUnrealLayout::UBoolProperty_FieldMask);
            }

            PropertyCache[CacheKey] = Info;
            return Info;
        }
    }

    PropertyCache[CacheKey] = Info;
    return Info;
}

FRemoteAddress FUnrealRuntime::FindFunctionInClass(FRemoteAddress ClassAddress, std::string_view FunctionName) const
{
    if (ClassAddress == InvalidRemoteAddress)
    {
        return InvalidRemoteAddress;
    }

    const uint64 CacheKey = MakeCacheKey(ClassAddress, FunctionName);

    const auto Cached = FunctionCache.find(CacheKey);
    if (Cached != FunctionCache.end())
    {
        return Cached->second;
    }

    const FName TargetName = FindName(FunctionName);
    if (TargetName.ComparisonIndex == 0)
    {
        FunctionCache[CacheKey] = InvalidRemoteAddress;
        return InvalidRemoteAddress;
    }

    for (FRemoteAddress CurrentStruct = ClassAddress; CurrentStruct != InvalidRemoteAddress;
         CurrentStruct = GetMemory().ReadPointer(CurrentStruct + FUnrealLayout::UStruct_SuperStruct))
    {
        for (FRemoteAddress Field = GetMemory().ReadPointer(CurrentStruct + FUnrealLayout::UStruct_Children); Field != InvalidRemoteAddress;
             Field = GetMemory().ReadPointer(Field + FUnrealLayout::UField_Next))
        {
            const FName FieldName = GetMemory().Read<FName>(Field + FUnrealLayout::UObject_Name);
            if (FieldName.ComparisonIndex != TargetName.ComparisonIndex)
            {
                continue;
            }

            const FObjectHandle FieldClass = MakeHandle(GetMemory().ReadPointer(Field + FUnrealLayout::UObject_Class));
            if (!FieldClass || FieldClass.GetName() != "Function")
            {
                continue;
            }

            FunctionCache[CacheKey] = Field;
            return Field;
        }
    }

    FunctionCache[CacheKey] = InvalidRemoteAddress;
    return InvalidRemoteAddress;
}

bool FUnrealRuntime::CallProcessEvent(FRemoteAddress ObjectAddress, FRemoteAddress FunctionAddress, void* Parameters, size_t ParametersSize) const
{
    if (ObjectAddress == InvalidRemoteAddress || FunctionAddress == InvalidRemoteAddress)
    {
        return false;
    }

    FRemoteAddress ProcessEventAddress = Globals.ProcessEvent;

    if (Globals.ProcessEventVirtualIndex != InvalidIndex)
    {
        const FRemoteAddress VirtualTable = GetMemory().ReadPointer(ObjectAddress + FUnrealLayout::UObject_VirtualTable);
        if (VirtualTable != InvalidRemoteAddress)
        {
            const FRemoteAddress Entry = GetMemory().ReadPointer(VirtualTable + static_cast<uint64>(Globals.ProcessEventVirtualIndex) * sizeof(FRemoteAddress));
            if (Entry != InvalidRemoteAddress)
            {
                ProcessEventAddress = Entry;
            }
        }
    }

    if (ParametersSize == 0)
    {
        Bridge->CallFunction(ProcessEventAddress, { ObjectAddress, FunctionAddress, 0 });
        return true;
    }

    const FRemoteAddress ParameterStorage = AcquireScratch(ParametersSize);
    if (ParameterStorage == InvalidRemoteAddress)
    {
        return false;
    }

    if (Parameters != nullptr && !GetMemory().WriteRaw(ParameterStorage, Parameters, ParametersSize))
    {
        return false;
    }

    Bridge->CallFunction(ProcessEventAddress, { ObjectAddress, FunctionAddress, ParameterStorage });

    if (Parameters != nullptr)
    {
        GetMemory().ReadRaw(ParameterStorage, Parameters, ParametersSize);
    }

    return true;
}

bool FUnrealRuntime::DumpObjectsToFile(const std::wstring& FilePath) const
{
    std::ofstream Stream{ std::filesystem::path(FilePath) };
    if (!Stream.is_open())
    {
        return false;
    }

    const int32 Count = GetObjectCount();

    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FObjectHandle Object = GetObjectByIndex(Index);
        if (!Object)
        {
            continue;
        }

        Stream << '[' << Index << "] " << Object.GetFullName() << '\n';
    }

    UE_LOG_DISPLAY("CoreUObject", "Dumped " + std::to_string(Count) + " objects");
    return true;
}
