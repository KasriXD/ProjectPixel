# Avatars (docs/avatars.md): the built-in catalog of skins and items, looks
# ("s2;face_smile;..."), and drawing a look into a sheet of frames. The art
# and catalog are made by tools/make_avatar_items.py and compiled in.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFiles.cmake")
set(_px_avatar_data "${CMAKE_CURRENT_SOURCE_DIR}/data")
px_embed_files(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/AvatarFiles.generated.cpp"
    NAMESPACE px::avatar::embedded FUNCTION findAvatarFile HEADER AvatarFiles.hpp
    FILES "atlas.png=${_px_avatar_data}/atlas.png=image/png"
          "catalog.json=${_px_avatar_data}/catalog.json=application/json")

px_add_module(avatar
    SOURCES
        src/Avatar.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/AvatarFiles.generated.cpp"
    DEPS
        px::core
        px::assets
    PRIVATE_DEPS
        nlohmann_json::nlohmann_json)
target_include_directories(px_avatar PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
