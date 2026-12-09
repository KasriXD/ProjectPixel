// Posts 2.0 (docs/website.md#replies-pictures-and-reactions, ADR 0067):
// pictures checked and written again (turned upright, at most 1600 pixels,
// hidden details gone), replies, reactions, links, mentions and their
// notifications, blocks, reports that keep pictures, and clean-up.
#include "PlatformHarness.hpp"
#include "px/assets/Image.hpp"
#include "px/online/PostPicture.hpp"

#include <doctest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

using namespace px;
using namespace px::online;
using nlohmann::json;
using pxtest::TestPlatform;

namespace {

struct Web {
    std::string url;

    struct Answer {
        int status = 0;
        json body;
        std::string raw;
        std::string type;
        [[nodiscard]] bool ok() const { return status >= 200 && status < 300; }
        [[nodiscard]] std::string message() const {
            return body.is_object() && body.contains("error") ? body["error"].value("message", std::string())
                                                              : std::string();
        }
    };

    Answer call(const std::string& method, const std::string& path, const std::string& token = {},
                const json& body = nullptr) const {
        httplib::Client http(url);
        httplib::Headers headers;
        if (!token.empty()) headers.emplace("Authorization", "Bearer " + token);
        const std::string content = body.is_null() ? std::string() : body.dump();
        httplib::Result r = method == "GET"     ? http.Get("/api/v1" + path, headers)
                            : method == "POST"  ? http.Post("/api/v1" + path, headers, content, "application/json")
                            : method == "PUT"   ? http.Put("/api/v1" + path, headers, content, "application/json")
                            : method == "PATCH" ? http.Patch("/api/v1" + path, headers, content, "application/json")
                                                : http.Delete("/api/v1" + path, headers, content, "application/json");
        REQUIRE(r);
        Answer a;
        a.status = r->status;
        a.raw = r->body;
        a.type = r->get_header_value("Content-Type");
        a.body = json::parse(r->body, nullptr, false);
        return a;
    }

    Answer upload(const std::string& token, const std::vector<std::uint8_t>& picture) const {
        httplib::Client http(url);
        httplib::Headers headers;
        if (!token.empty()) headers.emplace("Authorization", "Bearer " + token);
        auto r = http.Post("/api/v1/pictures", headers, std::string(picture.begin(), picture.end()), "image/png");
        REQUIRE(r);
        Answer a;
        a.status = r->status;
        a.body = json::parse(r->body, nullptr, false);
        return a;
    }
};

assets::Image image(int w, int h) {
    assets::Image img;
    img.width = w;
    img.height = h;
    img.pixels.assign(static_cast<std::size_t>(w) * h * 4, 255);
    return img;
}

void set(assets::Image& img, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    std::uint8_t* p = &img.pixels[(static_cast<std::size_t>(y) * img.width + x) * 4];
    p[0] = r;
    p[1] = g;
    p[2] = b;
    p[3] = a;
}

const std::uint8_t* at(const assets::Image& img, int x, int y) {
    return &img.pixels[(static_cast<std::size_t>(y) * img.width + x) * 4];
}

std::vector<std::uint8_t> png(const assets::Image& img) {
    auto bytes = assets::encodePng(img);
    REQUIRE(bytes.ok());
    return bytes.value();
}

// A photo: many colours, the left half reddish and the right half bluish.
assets::Image photo(int w, int h) {
    auto img = image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto shade = static_cast<std::uint8_t>((x * 7 + y * 13) % 60);
            const auto green = static_cast<std::uint8_t>((x * 3 + y * 5) % 50);
            if (x < w / 2)
                set(img, x, y, static_cast<std::uint8_t>(190 + shade), green, shade);
            else
                set(img, x, y, shade, green, static_cast<std::uint8_t>(190 + shade));
        }
    }
    return img;
}

// A JPEG with an Exif block (orientation, and a camera name that must not survive).
std::vector<std::uint8_t> withExif(const std::vector<std::uint8_t>& jpeg, int orientation, bool littleEndian) {
    std::vector<std::uint8_t> tiff;
    const auto u16 = [&](unsigned v) {
        if (littleEndian)
            tiff.insert(tiff.end(), {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8)});
        else
            tiff.insert(tiff.end(), {static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)});
    };
    const auto u32 = [&](unsigned v) {
        if (littleEndian) {
            u16(v & 0xFFFF);
            u16(v >> 16);
        } else {
            u16(v >> 16);
            u16(v & 0xFFFF);
        }
    };
    tiff.push_back(littleEndian ? 'I' : 'M');
    tiff.push_back(littleEndian ? 'I' : 'M');
    u16(42);
    u32(8);
    u16(2); // entries
    u16(0x010F);
    u16(2);
    u32(12);
    u32(8 + 2 + 24 + 4); // Make: "SecretPlace" after the IFD
    u16(0x0112);
    u16(3);
    u32(1);
    u16(static_cast<unsigned>(orientation));
    u16(0);
    u32(0);
    for (const char ch : std::string("SecretPlace"))
        tiff.push_back(static_cast<std::uint8_t>(ch));
    tiff.push_back(0);
    std::vector<std::uint8_t> segment = {'E', 'x', 'i', 'f', 0, 0};
    segment.insert(segment.end(), tiff.begin(), tiff.end());
    const auto length = static_cast<unsigned>(segment.size() + 2);
    std::vector<std::uint8_t> out = {
        0xFF, 0xD8, 0xFF, 0xE1, static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length)};
    out.insert(out.end(), segment.begin(), segment.end());
    out.insert(out.end(), jpeg.begin() + 2, jpeg.end()); // after the JPEG's own start marker
    return out;
}

bool hasText(const std::vector<std::uint8_t>& bytes, const std::string& text) {
    return std::search(bytes.begin(), bytes.end(), text.begin(), text.end()) != bytes.end();
}

} // namespace

TEST_CASE("Post pictures: pixel art stays exact, photos shrink to JPEG, phone photos turn upright, hidden details go") {
    // Pixel art: the same size and every pixel kept, as PNG.
    auto art = image(16, 8);
    for (int x = 0; x < 16; ++x)
        set(art, x, 3, 200, 40, 40);
    set(art, 5, 5, 10, 200, 10);
    auto made = makePostPicture(png(art));
    REQUIRE_MESSAGE(made.ok(), (made.ok() ? "" : made.error().message));
    CHECK(made->format == "png");
    CHECK(made->width == 16);
    CHECK(made->height == 8);
    auto back = assets::decodeImage(made->bytes, "made");
    REQUIRE(back.ok());
    CHECK(back->pixels == art.pixels);

    // Big pixel art: halved by nearest pixels (a whole factor), still PNG.
    auto big = image(3200, 1600);
    for (int y = 0; y < 1600; ++y) {
        for (int x = 0; x < 3200; ++x) {
            if ((x / 2 + y / 2) % 2 == 0) set(big, x, y, 0, 0, 0);
        }
    }
    made = makePostPicture(png(big));
    REQUIRE(made.ok());
    CHECK(made->format == "png");
    CHECK(made->width == 1600);
    CHECK(made->height == 800);
    back = assets::decodeImage(made->bytes, "made");
    REQUIRE(back.ok());
    CHECK(at(*back, 0, 0)[0] == 0);
    CHECK(at(*back, 1, 0)[0] == 255);

    // See-through pictures stay PNG.
    auto ghost = photo(40, 20);
    set(ghost, 3, 3, 0, 0, 0, 100);
    made = makePostPicture(png(ghost));
    REQUIRE(made.ok());
    CHECK(made->format == "png");

    // A photo: at most 1600 pixels on the longer side, as JPEG.
    made = makePostPicture(png(photo(2000, 1000)));
    REQUIRE(made.ok());
    CHECK(made->format == "jpeg");
    CHECK(made->width == 1600);
    CHECK(made->height == 800);

    // A phone photo held upright: stored sideways with orientation 6. It is
    // turned (the left half, red, ends up at the top) and the camera name goes.
    auto sideways = makePostPicture(png(photo(40, 20)));
    REQUIRE(sideways.ok());
    REQUIRE(sideways->format == "jpeg");
    CHECK(jpegOrientation(sideways->bytes) == 1);
    for (const bool little : {false, true}) {
        const auto tagged = withExif(sideways->bytes, 6, little);
        CHECK(jpegOrientation(tagged) == 6);
        CHECK(hasText(tagged, "SecretPlace"));
        made = makePostPicture(tagged);
        REQUIRE(made.ok());
        CHECK(made->width == 20);
        CHECK(made->height == 40);
        CHECK_FALSE(hasText(made->bytes, "SecretPlace"));
        CHECK(jpegOrientation(made->bytes) == 1);
        back = assets::decodeImage(made->bytes, "made");
        REQUIRE(back.ok());
        CHECK(at(*back, 10, 5)[0] > 150); // red at the top
        CHECK(at(*back, 10, 5)[2] < 100);
        CHECK(at(*back, 10, 35)[2] > 150); // blue at the bottom
        CHECK(at(*back, 10, 35)[0] < 100);
    }
    // Orientation 8 (held the other way): red at the bottom.
    made = makePostPicture(withExif(sideways->bytes, 8, false));
    REQUIRE(made.ok());
    back = assets::decodeImage(made->bytes, "made");
    REQUIRE(back.ok());
    CHECK(at(*back, 10, 35)[0] > 150);
    // Orientation 3 (upside down): red on the right.
    made = makePostPicture(withExif(sideways->bytes, 3, true));
    REQUIRE(made.ok());
    CHECK(made->width == 40);
    back = assets::decodeImage(made->bytes, "made");
    REQUIRE(back.ok());
    CHECK(at(*back, 35, 10)[0] > 150);

    // Refused: too small, not a picture, too large.
    CHECK_FALSE(makePostPicture(png(image(2, 2))).ok());
    const std::vector<std::uint8_t> garbage(1000, 0x42);
    CHECK_FALSE(makePostPicture(garbage).ok());
    CHECK_FALSE(makePostPicture(std::vector<std::uint8_t>(kMaxPostPictureUploadBytes + 1, 0)).ok());
    // Broken Exif blocks are ignored, never read past their end.
    auto broken = withExif(sideways->bytes, 6, false);
    broken[4] = 0xFF; // a length past the end of the file
    CHECK(jpegOrientation(broken) == 1);
}

TEST_CASE("Posts 2.0: pictures, replies, reactions, links, mentions and notifications") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    auto dan = p.account("Dan");
    auto admin = p.account("Admin");
    REQUIRE(p.service->setRole("Admin", Role::Admin).ok());
    const Web web{p.service->url()};
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    const auto D = dan.token();
    const auto M = admin.token();

    auto made = web.call("POST", "/communities", A, {{"name", "Pixel Painters"}});
    REQUIRE(made.ok());
    const std::int64_t community = made.body["community"]["id"].get<std::int64_t>();
    const std::string at = "/communities/" + std::to_string(community);
    REQUIRE(web.call("POST", at + "/members", B).ok());
    REQUIRE(web.call("POST", at + "/members", C).ok());

    // Pictures: uploaded first (checked in their own process), seen only by
    // the uploader until a post takes them.
    auto art = image(32, 16);
    for (int x = 0; x < 32; ++x)
        set(art, x, 8, 30, 90, 200);
    CHECK(web.upload({}, png(art)).status == 401);
    CHECK(web.upload(B, std::vector<std::uint8_t>(1000, 0x42)).status == 422);
    auto up = web.upload(B, png(art));
    REQUIRE_MESSAGE(up.ok(), up.message());
    CHECK(up.body["picture"]["width"] == 32);
    CHECK(up.body["picture"]["height"] == 16);
    const std::int64_t pic = up.body["picture"]["id"].get<std::int64_t>();
    const std::string picPath = "/pictures/" + std::to_string(pic);
    auto mine = web.call("GET", picPath, B);
    CHECK(mine.status == 200);
    CHECK(mine.type == "image/png");
    CHECK(web.call("GET", picPath, C).status == 404);
    CHECK(web.call("GET", picPath).status == 404);
    std::int64_t files = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(p.dir / "pictures"))
        files += entry.is_regular_file();
    CHECK(files == 1);

    // A post with the picture, a link and mentions (only accounts count).
    auto post = web.call("POST", at + "/posts", B,
                         {{"body", "My first sprite! @cyd look, and @Nobody_here too. More at https://example.com/art"},
                          {"pictures", {pic}}});
    REQUIRE_MESSAGE(post.ok(), post.message());
    const std::int64_t bobsPost = post.body["post"]["id"].get<std::int64_t>();
    const std::string postAt = at + "/posts/" + std::to_string(bobsPost);
    CHECK(post.body["post"]["pictures"].size() == 1);
    CHECK(post.body["post"]["pictures"][0]["id"] == pic);
    CHECK(post.body["post"]["mentions"] == json::array({"Cyd"}));
    CHECK(post.body["post"]["replyCount"] == 0);
    CHECK(web.call("GET", picPath, C).status == 200);
    CHECK(web.call("GET", picPath).status == 200); // the community is open to visitors
    // A picture belongs to one post.
    CHECK(web.call("POST", at + "/posts", B, {{"body", "again"}, {"pictures", {pic}}}).status == 400);
    CHECK(web.call("POST", at + "/posts", C, {{"body", "not mine"}, {"pictures", {pic}}}).status == 400);
    CHECK(web.call("POST", at + "/posts", B, {{"body", "x"}, {"pictures", {1, 2, 3, 4, 5}}}).status == 400);
    CHECK(web.call("POST", at + "/posts", B, {{"body", "x"}, {"pictures", {pic, pic}}}).status == 400);
    CHECK(web.call("POST", at + "/posts", B, {{"body", ""}}).status == 400);
    // At most five links and ten mentions.
    CHECK(
        web.call("POST", at + "/posts", B, {{"body", "a.com http://a b https://b www.c.org https://d http://e"}}).ok());
    CHECK(web.call("POST", at + "/posts", B, {{"body", "http://a https://b www.c.org https://d http://e www.f.net"}})
              .status == 400);
    std::string many;
    for (int i = 0; i < 11; ++i)
        many += "@person" + std::to_string(i) + " ";
    CHECK(web.call("POST", at + "/posts", B, {{"body", many}}).status == 400);
    CHECK(web.call("POST", at + "/posts", B, {{"body", "write to me at bob@example.com"}}).ok()); // not a mention
    // A post of only a picture.
    auto second = web.upload(B, png(photo(64, 32)));
    REQUIRE(second.ok());
    auto onlyPicture = web.call("POST", at + "/posts", B, {{"pictures", {second.body["picture"]["id"]}}});
    REQUIRE_MESSAGE(onlyPicture.ok(), onlyPicture.message());
    CHECK(onlyPicture.body["post"]["body"] == "");
    CHECK(web.call("GET", "/pictures/" + std::to_string(second.body["picture"]["id"].get<std::int64_t>())).type ==
          "image/jpeg");

    // Cyd was mentioned: a notification and a badge.
    auto notes = web.call("GET", "/me/notifications", C);
    REQUIRE(notes.ok());
    REQUIRE(notes.body["notifications"].size() == 1);
    CHECK(notes.body["unseen"] == 1);
    CHECK(notes.body["notifications"][0]["kind"] == "mention");
    CHECK(notes.body["notifications"][0]["from"]["username"] == "Bob");
    CHECK(notes.body["notifications"][0]["community"]["name"] == "Pixel Painters");
    CHECK(notes.body["notifications"][0]["thread"] == bobsPost);
    CHECK(notes.body["notifications"][0]["excerpt"].get<std::string>().starts_with("My first sprite!"));
    CHECK(web.call("GET", "/me/social", C).body["social"]["notifications"] == 1);
    CHECK(web.call("GET", "/me/notifications").status == 401);
    REQUIRE(web.call("POST", "/me/notifications/seen", C).ok());
    CHECK(web.call("GET", "/me/social", C).body["social"]["notifications"] == 0);
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"][0]["seen"] == true);

    // Replies: one level, under the post; Bob hears about it.
    auto reply = web.call("POST", at + "/posts", C, {{"body", "Love the blue line, @Bob!"}, {"replyTo", bobsPost}});
    REQUIRE_MESSAGE(reply.ok(), reply.message());
    const std::int64_t cydsReply = reply.body["post"]["id"].get<std::int64_t>();
    CHECK(reply.body["post"]["replyTo"] == bobsPost);
    CHECK(web.call("POST", at + "/posts", A, {{"body", "Deeper"}, {"replyTo", cydsReply}}).status == 400);
    CHECK(web.call("POST", at + "/posts", D, {{"body", "Me too"}, {"replyTo", bobsPost}}).status ==
          403); // not a member
    CHECK(web.call("POST", at + "/posts", C, {{"body", "Lost"}, {"replyTo", 999999}}).status == 404);
    auto bobsNotes = web.call("GET", "/me/notifications", B);
    REQUIRE(bobsNotes.body["notifications"].size() == 1); // a reply that also mentions him: one notification
    CHECK(bobsNotes.body["notifications"][0]["kind"] == "reply");
    CHECK(bobsNotes.body["notifications"][0]["post"] == cydsReply);
    // The wall shows posts with their latest replies; the thread has them all.
    REQUIRE(web.call("POST", at + "/posts", A, {{"body", "Nice one"}, {"replyTo", bobsPost}}).ok());
    REQUIRE(web.call("POST", at + "/posts", A, {{"body", "Really"}, {"replyTo", bobsPost}}).ok());
    REQUIRE(web.call("POST", at + "/posts", C, {{"body", "Agreed"}, {"replyTo", bobsPost}}).ok());
    auto wall = web.call("GET", at + "/posts");
    REQUIRE(wall.ok());
    json shown;
    for (const auto& item : wall.body["posts"]) {
        CHECK_FALSE(item.contains("replyTo")); // no replies on the wall itself
        if (item["id"] == bobsPost) shown = item;
    }
    REQUIRE(shown.is_object());
    CHECK(shown["replyCount"] == 4);
    REQUIRE(shown["replies"].size() == 3);
    CHECK(shown["replies"][0]["body"] == "Nice one"); // the latest three, oldest first
    CHECK(shown["replies"][2]["body"] == "Agreed");
    auto thread = web.call("GET", postAt);
    REQUIRE(thread.ok());
    CHECK(thread.body["post"]["id"] == bobsPost);
    CHECK(thread.body["replies"].size() == 4);
    CHECK(thread.body["replies"][0]["id"] == cydsReply);
    CHECK(thread.body["more"] == false);
    auto focused = web.call("GET", at + "/posts/" + std::to_string(cydsReply));
    CHECK(focused.body["post"]["id"] == bobsPost);
    CHECK(focused.body["focus"] == cydsReply);
    CHECK(web.call("GET", at + "/posts/" + std::to_string(cydsReply) + "?after=" + std::to_string(cydsReply))
              .body["replies"]
              .size() == 3);

    // Announcements: only moderators post, but members still reply.
    REQUIRE(web.call("PATCH", at, A, {{"postMode", "moderators"}}).ok());
    CHECK(web.call("POST", at + "/posts", C, {{"body", "News?"}}).status == 403);
    CHECK(web.call("POST", at + "/posts", C, {{"body", "A reply is fine"}, {"replyTo", bobsPost}}).ok());
    REQUIRE(web.call("PATCH", at, A, {{"postMode", "members"}}).ok());

    // Reactions: a fixed set, one of each kind per person; members only.
    auto liked = web.call("PUT", postAt + "/reactions/like", C);
    REQUIRE_MESSAGE(liked.ok(), liked.message());
    CHECK(liked.body["reactions"]["like"] == 1);
    CHECK(liked.body["reacted"] == json::array({"like"}));
    CHECK(web.call("PUT", postAt + "/reactions/like", C).body["reactions"]["like"] == 1); // twice is once
    REQUIRE(web.call("PUT", postAt + "/reactions/love", A).ok());
    REQUIRE(web.call("PUT", postAt + "/reactions/like", A).ok());
    CHECK(web.call("PUT", postAt + "/reactions/angry", A).status == 400);
    CHECK(web.call("PUT", postAt + "/reactions/like", D).status == 403);
    CHECK(web.call("PUT", postAt + "/reactions/like").status == 401);
    auto counts = web.call("GET", at + "/posts", B);
    for (const auto& item : counts.body["posts"]) {
        if (item["id"] != bobsPost) continue;
        CHECK(item["reactions"]["like"] == 2);
        CHECK(item["reactions"]["love"] == 1);
        CHECK(item["reacted"].empty());
    }
    auto who = web.call("GET", postAt + "/reactions");
    REQUIRE(who.ok());
    CHECK(who.body["reactions"].size() == 3);
    CHECK(who.body["reactions"][0]["username"] == "Cyd");
    auto unliked = web.call("DELETE", postAt + "/reactions/like", C);
    CHECK(unliked.body["reactions"]["like"] == 1);
    CHECK(unliked.body["reacted"].empty());
    REQUIRE(web.call("PUT", postAt + "/reactions/like", C).ok());

    // Blocks hide everything both ways: posts, pictures, replies, reactions, mentions.
    REQUIRE(web.call("POST", "/blocks", B, {{"username", "Cyd"}}).ok());
    // (Kept in a variable: a range-for does not keep a temporary's member alive.)
    const auto cydsWall = web.call("GET", at + "/posts", C);
    for (const auto& item : cydsWall.body["posts"])
        CHECK(item["author"]["username"] != "Bob");
    CHECK(web.call("GET", picPath, C).status == 404);
    CHECK(web.call("GET", postAt, C).status == 404);
    CHECK(web.call("POST", at + "/posts", C, {{"body", "hey"}, {"replyTo", bobsPost}}).status == 404);
    CHECK(web.call("PUT", postAt + "/reactions/wow", C).status == 404);
    auto blockedView = web.call("GET", postAt, B);
    CHECK(blockedView.body["post"]["reactions"]["like"] == 1); // Cyd's like is not counted for Bob
    for (const auto& r : blockedView.body["replies"])
        CHECK(r["author"]["username"] != "Cyd");
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"].empty()); // Bob's mention is hidden too
    REQUIRE(web.call("POST", at + "/posts", B, {{"body", "@Cyd can't hear this"}}).ok());
    REQUIRE(web.call("DELETE", "/blocks/Cyd", B).ok());
    const auto cydsBefore = web.call("GET", "/me/notifications", C).body["notifications"].size();
    CHECK(cydsBefore == 1); // the first mention only

    // Who may mention you: everyone, friends or nobody.
    auto setting = web.call("PATCH", "/me", C, {{"mentionPolicy", "nobody"}});
    REQUIRE_MESSAGE(setting.ok(), setting.message());
    CHECK(web.call("GET", "/users/Cyd", C).body["profile"]["mentionPolicy"] == "nobody");
    CHECK(web.call("PATCH", "/me", C, {{"mentionPolicy", "strangers"}}).status == 400);
    REQUIRE(web.call("POST", at + "/posts", B, {{"body", "@Cyd hello?"}}).ok());
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"].size() == cydsBefore);
    REQUIRE(web.call("PATCH", "/me", C, {{"mentionPolicy", "friends"}}).ok());
    REQUIRE(web.call("POST", at + "/posts", B, {{"body", "@Cyd and now?"}}).ok());
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"].size() == cydsBefore);
    REQUIRE(web.call("POST", "/friends/requests", B, {{"username", "Cyd"}}).ok());
    REQUIRE(web.call("POST", "/friends/requests/Bob/accept", C).ok());
    REQUIRE(web.call("POST", at + "/posts", B, {{"body", "@Cyd friends now"}}).ok());
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"].size() == cydsBefore + 1);

    // A report keeps the post's pictures for the website's moderators, even
    // after the post is gone; answered, they go.
    REQUIRE(web.call("POST", postAt + "/reports", D, {{"reason", "Stolen art"}}).ok());
    auto reports = web.call("GET", "/admin/content-reports", M);
    REQUIRE(reports.body["reports"].size() == 1);
    CHECK(reports.body["reports"][0]["pictures"] == 1);
    const std::string reportAt =
        "/admin/content-reports/" + std::to_string(reports.body["reports"][0]["id"].get<std::int64_t>());
    CHECK(web.call("GET", reportAt + "/pictures/0", M).type == "image/png");
    CHECK(web.call("GET", reportAt + "/pictures/0", D).status == 403);
    CHECK(web.call("GET", reportAt + "/pictures/1", M).status == 404);
    // Deleting a post takes its replies and reactions with it.
    REQUIRE(web.call("DELETE", postAt, B).ok());
    CHECK(web.call("GET", postAt).status == 404);
    CHECK(web.call("GET", at + "/posts/" + std::to_string(cydsReply)).status == 404);
    CHECK(web.call("GET", picPath, B).status == 404);
    CHECK(web.call("GET", reportAt + "/pictures/0", M).status == 200);            // still kept by the open report
    CHECK(web.call("GET", "/me/notifications", B).body["notifications"].empty()); // the reply went with it
    REQUIRE(web.call("POST", reportAt + "/resolve", M, {{"action", "dismiss"}}).ok());
    CHECK(web.call("GET", reportAt + "/pictures/0", M).status == 404);

    // A waiting picture can be taken back.
    auto spare = web.upload(B, png(image(8, 8)));
    REQUIRE(spare.ok());
    const std::string spareAt = "/pictures/" + std::to_string(spare.body["picture"]["id"].get<std::int64_t>());
    CHECK(web.call("DELETE", spareAt, C).status == 404);
    REQUIRE(web.call("DELETE", spareAt, B).ok());
    CHECK(web.call("GET", spareAt, B).status == 404);

    // Deleting an account takes its pictures, reactions and notifications.
    auto last = web.upload(B, png(art));
    REQUIRE(last.ok());
    REQUIRE(
        web.call("POST", at + "/posts", B, {{"body", "bye @Cyd"}, {"pictures", {last.body["picture"]["id"]}}}).ok());
    REQUIRE(web.call("DELETE", "/me", B, {{"password", "password-Bob"}}).ok());
    files = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(p.dir / "pictures"))
        files += entry.is_regular_file();
    CHECK(files == 0);
    CHECK(web.call("GET", "/me/notifications", C).body["notifications"].empty());
}
