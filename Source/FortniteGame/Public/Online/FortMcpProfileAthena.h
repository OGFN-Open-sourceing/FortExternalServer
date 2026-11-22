#pragma once

#include "Runtime/Core/Public/CoreMinimal.h"

#include <string>

class FFortMcpProfileAthena
{
public:
    static std::string QueryFavoriteCharacter(const std::string& BackendUrl, const std::string& AccountId);

private:
    static std::string RequestDedicatedServerToken(const std::string& BackendUrl);

    static std::string FindJsonString(const std::string& Json, const std::string& Key, size_t Start = 0);
};
