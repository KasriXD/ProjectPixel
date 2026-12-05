#include "NetworkGames.hpp"

#include "px/core/Log.hpp"
#include "px/crypto/Encoding.hpp"
#include "px/net/GameShare.hpp"
#include "px/net/Secure.hpp"
#include "px/project/Package.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

namespace px::player {

namespace {

std::filesystem::path fileFor(const std::filesystem::path& dir, const crypto::Hash256& hash) {
    return dir / (crypto::toHex(hash) + ".pxpkg");
}

// Keeps the newest kKeptNetworkGames files.
void prune(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".pxpkg") files.emplace_back(entry.last_write_time(ec), entry.path());
    }
    if (files.size() <= kKeptNetworkGames) return;
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (std::size_t i = kKeptNetworkGames; i < files.size(); ++i) std::filesystem::remove(files[i].second, ec);
}

} // namespace

Result<std::filesystem::path> fetchNetworkGame(const std::string& address, const std::string& serverKey,
                                               const std::filesystem::path& dir,
                                               const std::function<bool(std::uint32_t, std::uint32_t)>& progress) {
    net::DownloadOptions options;
    if (!serverKey.empty()) {
        auto key = net::decodeServerKey(serverKey);
        if (!key) return makeError(ErrorCode::InvalidArgument, "The server's key: {}", key.error().message);
        options.serverKey = *key;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    options.alreadyHave = [&dir](const crypto::Hash256& hash) {
        std::error_code e;
        return std::filesystem::is_regular_file(fileFor(dir, hash), e);
    };
    auto got = net::downloadGame(address, std::move(options), progress);
    if (!got) return got.error();
    const auto file = fileFor(dir, got->hash);
    if (got->alreadyHad) {
        std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ec); // used now
        log::info("Already have the game of {} ({})", address, file.filename().string());
        return file;
    }
    // A complete, readable package, or nothing.
    auto package = project::decodePackage(got->bytes);
    if (!package) return makeError(ErrorCode::InvalidData, "The game the server sent cannot be read: {}", package.error().message);
    const auto partial = std::filesystem::path(file).concat(".part");
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(got->bytes.data()), static_cast<std::streamsize>(got->bytes.size()));
        if (!out) return makeError(ErrorCode::IoError, "Could not keep the game in {}", dir.string());
    }
    std::filesystem::rename(partial, file, ec);
    if (ec) return makeError(ErrorCode::IoError, "Could not keep the game in {}: {}", dir.string(), ec.message());
    log::info("Got the game from {} ({} KiB)", address, (got->bytes.size() + 1023) / 1024);
    prune(dir);
    return file;
}

} // namespace px::player
