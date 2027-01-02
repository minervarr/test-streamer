// Offline tests for the new library layout: component sanitizing, versioned
// asset preservation, manifests, new-layout scan/delete and lyrics helpers
// that do not need the network.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <arc/json.hh>
#include <core/models.hh>
#include <library.hh>
#include <library_store.hh>

namespace fs = std::filesystem;
static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string read_all(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main() {
    const fs::path root = fs::temp_directory_path() / "streamer_library_store_test";
    fs::remove_all(root);
    fs::create_directories(root);

    CHECK(library_store::sanitize_component("AC/DC: Live*?", "x") == "AC_DC_ Live__");
    CHECK(library_store::sanitize_component("...hidden", "x") == "_..hidden" ||
          library_store::sanitize_component("...hidden", "x").find_first_not_of('.') != std::string::npos);
    CHECK(library_store::sanitize_component("CON", "x").front() == '_');
    CHECK(library_store::sanitize_component("", "fallback") == "fallback");

    const std::string raw_html = "<p>Hello <em>world</em></p>";
    CHECK(library_store::html_for_description(raw_html) == raw_html);
    const std::string plain = "line 1 < 2 & line 3\nline 4";
    std::string as_html = library_store::html_for_description(plain);
    CHECK(as_html.find("<pre") != std::string::npos);
    CHECK(as_html.find("&lt;") != std::string::npos && as_html.find("&amp;") != std::string::npos);

    const fs::path artist_dir = root / "GB" / "Artist";
    auto a1 = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "AAAA");
    auto a1b = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "AAAA");
    CHECK(a1.version == 1 && a1.file == "v001_artist-photo.jpg" && a1b.file == a1.file);
    auto a2 = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "BBBB");
    CHECK(a2.version == 2 && a2.file == "v002_artist-photo.jpg");
    CHECK(read_all(artist_dir / "v001_artist-photo.jpg") == "AAAA");
    CHECK(read_all(artist_dir / "v002_artist-photo.jpg") == "BBBB");
    CHECK(library_store::scan_versioned_assets(artist_dir, "artist-photo").size() == 2);

    kb::Album album;
    album.title = "Test";
    album.media_count = 2;
    kb::Track track;
    track.id = 9;
    track.title = "Song/One";
    track.version = "Live";
    track.track_number = 3;
    track.media_number = 2;
    CHECK(library_store::track_stem(album, track) == "02-03 - Song_One (Live)");

    // Folder collision ownership: same title but different album ids must not
    // overwrite the first release.
    const fs::path release_a1 = library_store::choose_release_dir(artist_dir, "Same", std::nullopt, "A1");
    fs::create_directories(release_a1);
    arc::json::Value m = arc::json::Value::object();
    m["album_id"] = std::string("A1");
    CHECK(library_store::write_json_file(release_a1 / "release.json", m));
    CHECK(library_store::choose_release_dir(artist_dir, "Same", std::nullopt, "A1") == release_a1);
    CHECK(library_store::choose_release_dir(artist_dir, "Same", std::nullopt, "A2") ==
          artist_dir / "Same [A2]");

    library_store::update_library_manifest(root, "GB", "a@b.c", "42");
    arc::json::Value lm;
    CHECK(library_store::load_json_file(root / "streamer-library.json", lm));
    CHECK(lm.value("schema", "") == "streamer.library.v1");
    CHECK(lm.find("security") && lm.find("layout") && lm.find("countries"));

    // New-layout scan and delete against a manifest + dummy track file.
    const fs::path lib = root / "lib";
    const fs::path rel = lib / "GB" / "Tester" / "Release";
    fs::create_directories(rel);
    {
        std::ofstream f(rel / "01 - Track.m4a", std::ios::binary);
        f << "audio";
    }
    {
        std::ofstream f(rel / "v001_release-artwork.jpg", std::ios::binary);
        f << "art";
    }
    arc::json::Value rm = arc::json::Value::object();
    rm["schema"] = std::string("streamer.release.v1");
    rm["album_id"] = std::string("ALB1");
    rm["country"] = std::string("GB");
    arc::json::Value aq = arc::json::Value::object();
    aq["id"] = std::string("ALB1");
    aq["title"] = std::string("Release");
    aq["tracks_count"] = 1;
    aq["track_ids"] = arc::json::Value::array();
    aq["track_ids"].push_back(101);
    rm["qobuz"] = aq;
    arc::json::Value tq = arc::json::Value::object();
    tq["id"] = 101;
    tq["title"] = std::string("Track");
    tq["track_number"] = 1;
    arc::json::Value t = arc::json::Value::object();
    t["id"] = 101;
    t["file"] = std::string("01 - Track.m4a");
    t["format_id"] = 6;
    t["quality"] = std::string("flac");
    t["qobuz"] = tq;
    rm["tracks"] = arc::json::Value::array();
    rm["tracks"].push_back(t);
    arc::json::Value assets = arc::json::Value::object();
    assets["artwork"] = arc::json::Value::array();
    arc::json::Value art = arc::json::Value::object();
    art["file"] = std::string("v001_release-artwork.jpg");
    assets["artwork"].push_back(art);
    rm["assets"] = assets;
    CHECK(library_store::write_json_file(rel / "release.json", rm));

    arc::json::Value artist_m = arc::json::Value::object();
    artist_m["schema"] = std::string("streamer.artist.v1");
    artist_m["artist_id"] = 7;
    artist_m["name"] = std::string("Tester");
    arc::json::Value rels = arc::json::Value::array();
    arc::json::Value rel_entry = arc::json::Value::object();
    rel_entry["album_id"] = std::string("ALB1");
    rel_entry["title"] = std::string("Release");
    rels.push_back(rel_entry);
    artist_m["releases"] = rels;
    CHECK(library_store::write_json_file(lib / "GB" / "Tester" / "artist.json", artist_m));

    auto sr = library::scan(lib.u8string(), nullptr, false);
    CHECK(sr.adopted >= 1);
    auto listed = library::list_albums(lib.u8string(), 50);
    CHECK(listed.size() == 1 && listed[0].id == "ALB1");
    CHECK(listed.size() == 1 && listed[0].dir_path == "GB/Tester/Release");
    CHECK(listed.size() == 1 && !listed[0].cover_path.empty());
    auto res = library::resolve(lib.u8string(), "101");
    CHECK(res && res->tracks.size() == 1 && res->tracks[0].rel_path.find("01 - Track.m4a") != std::string::npos);

    auto del = library::delete_album(lib.u8string(), "ALB1");
    CHECK(del.rows_removed && del.failed.empty());
    CHECK(!fs::exists(rel / "01 - Track.m4a"));
    CHECK(!fs::exists(rel / "v001_release-artwork.jpg"));
    {
        arc::json::Value am;
        CHECK(library_store::load_json_file(lib / "GB" / "Tester" / "artist.json", am));
        const auto *remaining = am.find("releases");
        CHECK(remaining && remaining->is_array() && remaining->empty());
    }

    fs::remove_all(root);
    std::printf("library_store_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
