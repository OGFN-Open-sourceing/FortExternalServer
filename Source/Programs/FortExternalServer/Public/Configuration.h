#pragma once

struct FConfiguration
{
    static inline auto Playlist = "Playlist_DefaultSolo";           // playlist to load (keep Playlist_DefaultSolo for default)
    static inline auto MapToLoad = "Athena_Terrain";                // map terrain to load (keep Athena_Terrain for default OR use Athena_Faceoff for a smaller map)
    static inline auto StartingLoadout = "";
    static inline auto BackendUrl = "http://127.0.0.1:3551";        // backend url to connect to
    static inline auto Port = 7777;                                 // port for server to listen on (keep 7777 for default)
    static inline auto MaxTickRate = 120;                           // max tick rate for the server to run at (keep 30 for default)
    static inline auto MaxClientRate = 1000000;
    static inline auto MaxPlayers = 100;                            // max players that allowed to join the server (keep 100 for default)
    static inline auto MinimumPlayers = 1;
    static inline auto bAttachToRunningProcess = false;
    static inline auto bTrackProcessId = true;                      // keep this on and dont touch this!!
    static inline auto bSkipVersionCheck = false;                   // only used if you make a different version of this source code, keep this off for default
    static inline auto bHeadless = true;                            // if true, the server will run without a window (keep this on for default)
    static inline constexpr auto bEnableConsole = true; // todo: not needed
    static inline constexpr auto bVerboseLogs = false; // dont turn this on unless you know what you are doing
};


/*
TODO:
- make 1 namespace with 3-4 structs to organize the config better
- no need for commands! literally
- add cheatmanager commands (properly in the proper way)
- make it close 1:1 playable
*/
