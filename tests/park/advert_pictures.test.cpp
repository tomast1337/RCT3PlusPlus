// SPDX-License-Identifier: GPL-3.0-or-later
#include "park/advert_pictures.hpp"

#include <array>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>

using namespace rct3;
using namespace rct3::park;

namespace fs = std::filesystem;

namespace
{
    /// A folder of its own under the temporary folder, emptied.
    fs::path fresh_folder(std::string_view name)
    {
        const fs::path dir = fs::temp_directory_path() / name;
        fs::remove_all(dir);
        fs::create_directories(dir);
        return dir;
    }

    void touch(const fs::path& path)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path) << "x";
    }
} // namespace

TEST_CASE("a picture's saved name is its path under the pictures folder, with backslashes")
{
    const fs::path relative = fs::path("Holiday") / "beach.png";
    CHECK(saved_picture_name(&relative) == "My Pictures\\Holiday\\beach.png");
}

TEST_CASE("a saved picture is found under the first root that holds it")
{
    const fs::path dir = fresh_folder("rct3pp_advert_pictures_find");
    const std::array roots { dir / "ours", dir / "game" };
    touch(dir / "game" / "Park" / "logo.png");
    touch(dir / "game" / "plain.jpg");
    CHECK(find_saved_picture("My Pictures\\Park\\logo.png", roots) == dir / "game" / "Park" / "logo.png");
    CHECK(find_saved_picture("my pictures\\Park\\logo.png", roots) == dir / "game" / "Park" / "logo.png");
    CHECK(find_saved_picture("plain.jpg", roots) == dir / "game" / "plain.jpg");
    touch(dir / "ours" / "Park" / "logo.png");
    CHECK(find_saved_picture("My Pictures\\Park\\logo.png", roots) == dir / "ours" / "Park" / "logo.png");
    CHECK_FALSE(find_saved_picture("My Pictures\\Park\\missing.png", roots));
    fs::remove_all(dir);
}

TEST_CASE("a saved picture name that leaves the pictures folder is refused")
{
    const fs::path dir = fresh_folder("rct3pp_advert_pictures_refuse");
    const std::array roots { dir / "ours" };
    touch(dir / "secret.png");
    touch(dir / "ours" / "a.png");
    CHECK_FALSE(find_saved_picture("My Pictures\\..\\secret.png", roots));
    CHECK_FALSE(find_saved_picture("C:\\secret.png", roots));
    CHECK_FALSE(find_saved_picture("My Pictures\\/secret.png", roots));
    CHECK_FALSE(find_saved_picture("My Pictures\\", roots));
    CHECK_FALSE(find_saved_picture("", roots));
    CHECK_FALSE(find_saved_picture("My Pictures\\\\a.png", roots));
    CHECK(find_saved_picture("My Pictures\\a.png", roots));
    fs::remove_all(dir);
}

TEST_CASE("a picture's shape is the nearest of eight wide to eight high")
{
    CHECK(picture_shape(256, 256) == 0);
    CHECK(picture_shape(512, 64) == 3);
    CHECK(picture_shape(300, 100) == 2);
    CHECK(picture_shape(64, 512) == -3);
    CHECK(picture_shape(4000, 10) == 3);
    CHECK(picture_shape(10, 4000) == -3);
    CHECK(picture_shape(0, 100) == 0);
    CHECK(shape_text(2) == "~4:1");
    CHECK(shape_text(0) == "~1:1");
    CHECK(shape_text(-3) == "~1:8");
}

TEST_CASE("a folder lists its folders first, then its pictures, each by name")
{
    const fs::path dir = fresh_folder("rct3pp_advert_pictures_list");
    touch(dir / "b.png");
    touch(dir / "a.JPG");
    touch(dir / "notes.txt");
    fs::create_directories(dir / "z folder");
    const std::vector<PictureEntry> entries = picture_entries(&dir);
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].folder);
    CHECK(entries[0].path.filename() == "z folder");
    CHECK(entries[1].path.filename() == "a.JPG");
    CHECK(entries[2].path.filename() == "b.png");
    fs::remove_all(dir);
}
