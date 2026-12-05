#pragma once

#include "px/core/Result.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

// Games got from servers on the network (docs/multiplayer.md#games-on-your-network):
// a phone or computer that joins a game it does not have gets the players'
// download from the server and keeps it in `dir`, by its hash, so joining
// again starts at once. The newest few are kept.
namespace px::player {

inline constexpr std::size_t kKeptNetworkGames = 8;

// Gets the game of the server at `address` ("host[:port]") into `dir`
// (unless it is there already) and returns the file. `serverKey`: the
// identity the server must prove (empty: any). `progress(received, total)`
// returning false stops.
[[nodiscard]] Result<std::filesystem::path> fetchNetworkGame(
    const std::string& address, const std::string& serverKey, const std::filesystem::path& dir,
    const std::function<bool(std::uint32_t, std::uint32_t)>& progress = {});

} // namespace px::player
