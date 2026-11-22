#pragma once

#include "Runtime/Core/Public/CoreMinimal.h"

#include <string>
#include <vector>

struct FHttpResponse
{
    int32 StatusCode = 0;
    std::string Body;

    bool Succeeded() const
    {
        return StatusCode >= 200 && StatusCode < 300;
    }
};

class FHttpClient
{
public:
    static FHttpResponse Post(const std::string& Url, const std::vector<std::string>& Headers, const std::string& Body);
};
