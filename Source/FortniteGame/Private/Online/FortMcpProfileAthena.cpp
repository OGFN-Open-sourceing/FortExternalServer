#include "FortniteGame/Public/Online/FortMcpProfileAthena.h"
#include "Runtime/Online/HTTP/Public/HttpClient.h"

namespace
{
    constexpr auto DedicatedServerAuthorization = "Authorization: basic MzEzZGZlZDNlYzMwMjNlNTJkM2JlOWRkYTE3OGJkZmE6MTExYWE0MzRhNjc4MGQ1NGY1Y2Y3NTkxNDk2MzlmMjA=";
    constexpr auto CharacterTemplatePrefix = "AthenaCharacter:";
}

std::string FFortMcpProfileAthena::FindJsonString(const std::string& Json, const std::string& Key, size_t Start)
{
    const std::string Quoted = "\"" + Key + "\"";
    size_t Position = Json.find(Quoted, Start);
    if (Position == std::string::npos)
    {
        return std::string();
    }

    Position = Json.find(':', Position + Quoted.size());
    Position = Position != std::string::npos ? Json.find_first_not_of(" \t\r\n", Position + 1) : std::string::npos;
    if (Position == std::string::npos || Json[Position] != '"')
    {
        return std::string();
    }

    const size_t End = Json.find('"', Position + 1);
    return End != std::string::npos ? Json.substr(Position + 1, End - Position - 1) : std::string();
}

std::string FFortMcpProfileAthena::RequestDedicatedServerToken(const std::string& BackendUrl)
{
    static std::string CachedToken;
    if (!CachedToken.empty())
    {
        return CachedToken;
    }

    const FHttpResponse Response = FHttpClient::Post(BackendUrl + "/account/api/oauth/token",
        { DedicatedServerAuthorization, "Content-Type: application/x-www-form-urlencoded" }, "grant_type=client_credentials");

    if (!Response.Succeeded())
    {
        UE_LOG_WARNING("Mcp", "Dedicated server token request failed with " + std::to_string(Response.StatusCode));
        return std::string();
    }

    CachedToken = FindJsonString(Response.Body, "access_token");
    return CachedToken;
}

std::string FFortMcpProfileAthena::QueryFavoriteCharacter(const std::string& BackendUrl, const std::string& AccountId)
{
    if (AccountId.empty())
    {
        return std::string();
    }

    const std::string Token = RequestDedicatedServerToken(BackendUrl);
    if (Token.empty())
    {
        return std::string();
    }

    const FHttpResponse Response = FHttpClient::Post(BackendUrl + "/fortnite/api/game/v2/profile/" + AccountId + "/dedicated_server/QueryProfile?profileId=athena&rvn=-1",
        { "Authorization: bearer " + Token, "Content-Type: application/json" }, "{}");

    if (!Response.Succeeded())
    {
        UE_LOG_WARNING("Mcp", "Athena profile query for " + AccountId + " failed with " + std::to_string(Response.StatusCode));
        return std::string();
    }

    const std::string FavoriteCharacter = FindJsonString(Response.Body, "favorite_character");
    if (FavoriteCharacter.empty())
    {
        return std::string();
    }

    std::string TemplateId = FavoriteCharacter;
    if (FavoriteCharacter.rfind(CharacterTemplatePrefix, 0) != 0)
    {
        const size_t Item = Response.Body.find("\"" + FavoriteCharacter + "\"");
        TemplateId = Item != std::string::npos ? FindJsonString(Response.Body, "templateId", Item) : std::string();
    }

    const size_t Separator = TemplateId.find(':');
    return Separator != std::string::npos ? TemplateId.substr(Separator + 1) : std::string();
}
