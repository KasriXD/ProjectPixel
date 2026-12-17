#pragma once

#include "PlatformService.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace httplib {
class Server;
}

namespace px::platform {

// Communities (Communities.cpp, docs/website.md#communities): groups people
// join, with posts (replies, pictures, reactions, mentions), owners and
// moderators; reports about posts and communities for the platform's
// administrators; notifications when someone mentions or answers you.
void registerCommunityRoutes(httplib::Server& http, PlatformService::Context& context);

// A picture in a post, as kept in the data folder (Context::picturePath).
struct PictureFile {
    std::string hash;
    std::string format; // "png" or "jpeg"
};

// An account that is being deleted leaves every community: its posts (with
// their replies), reactions, pictures and notifications go, and a community
// it owns passes to its longest-serving moderator (else member) or, when
// nobody is left, is deleted. Call with the database locked, inside the
// deletion's transaction; then give the files it returns to
// removePictureFiles once the database is unlocked.
[[nodiscard]] std::vector<PictureFile> leaveAllCommunities(PlatformService::Context& context, std::int64_t userId);

// A picture for a post (checked in its own process, PostPicture.hpp), kept
// waiting for a post to take it (pictures.post_id). Call with nothing locked;
// fails with 422 when the checker refuses it.
struct StoredPicture {
    std::int64_t id = 0;
    int width = 0;
    int height = 0;
};
[[nodiscard]] StoredPicture storePostPicture(PlatformService::Context& context, std::int64_t owner,
                                             std::string_view picture);

// Removes picture files that no post, waiting upload or open report uses any
// more. Call with the file-removal lock held (Context::fileRemovalMutex) and
// the database unlocked (backups take the same two locks in that order).
void removePictureFiles(PlatformService::Context& context, const std::vector<PictureFile>& files);

// The service's hourly clean-up: pictures uploaded more than a day ago and
// never posted go.
void collectWaitingPictures(PlatformService::Context& context);

// A notification for `to` (docs/website.md#notifications): about a post in a
// community (community, post, thread) or about a group (group, detail: a
// role's name). Each account keeps the latest 200. Call with the database locked.
struct Notification {
    std::int64_t to = 0;
    std::string kind; // "reply", "mention", "group_accepted", "group_role", "group_owner"
    std::int64_t from = 0;
    std::int64_t community = 0;
    std::int64_t post = 0;
    std::int64_t thread = 0;
    std::int64_t group = 0;
    std::string detail;
};
void addNotification(PlatformService::Context& context, const Notification& notification);

// Notifications the account has not seen yet (the website's badge). Call
// with the database locked.
[[nodiscard]] std::int64_t unseenNotifications(PlatformService::Context& context, std::int64_t userId);

} // namespace px::platform
