// Offline tests for the ID-addressed library layout (schema v2), versioned
// assets, manifests, new-layout scan/delete, lyrics helpers and the XDG
// default music directory.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <arc/json.hh>
#include <core/models.hh>
#include <config.hh>
#include <download.hh>
#include <library.hh>
#include <library_controller.hh>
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

    // Legacy helper kept for non-ID components (country codes and manual tests).
    CHECK(library_store::sanitize_component("AC/DC: Live*?", "x") == "AC_DC_ Live__");
    CHECK(library_store::sanitize_component("CON", "x").front() == '_');
    CHECK(library_store::sanitize_component("", "fallback") == "fallback");

    // ID tokens: camelCase namespace + Qobuz id, letters and digits only.
    CHECK(library_store::id_component("artist", "12345") == "artist12345");
    CHECK(library_store::id_component("release", "0a1B2c3D") == "release0a1B2c3D");
    CHECK(library_store::id_component("track", "9140031") == "track9140031");
    CHECK(library_store::id_component("release", "a/b c") == "releasea-2fb-20c");
    CHECK(library_store::artist_directory(7) == "artist7");
    CHECK(library_store::release_directory("ALB1") == "releaseALB1");
    CHECK(library_store::track_stem(101) == "track101");
    CHECK(library_store::artist_directory(0, "No Id").rfind("artistUnknown", 0) == 0);
    CHECK(library_store::release_directory("", "No Id").rfind("releaseUnknown", 0) == 0);
    // The old overload now also returns the track-id stem.
    {
        kb::Album album;
        kb::Track track;
        track.id = 9;
        track.title = "Song/One";
        track.version = "Live";
        track.track_number = 3;
        track.media_number = 2;
        CHECK(library_store::track_stem(album, track) == "track9");
    }

    // Artwork URL upgrade: only the trailing _<digits> size suffix becomes _org.
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/covers/ab/cd/abc600def_600.jpg") ==
          "https://static.qobuz.com/images/covers/ab/cd/abc600def_org.jpg");
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/covers/x/y/id_300.jpg?w=1") ==
          "https://static.qobuz.com/images/covers/x/y/id_org.jpg?w=1");
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/covers/x/y/id_org.jpg") ==
          "https://static.qobuz.com/images/covers/x/y/id_org.jpg");
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/600/cover.jpg") ==
          "https://static.qobuz.com/images/600/cover.jpg");
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/x/y/id_600") ==
          "https://static.qobuz.com/images/x/y/id_org");
    CHECK(dl::upgrade_cover_url("https://static.qobuz.com/images/x/y/id_abc600.jpg") ==
          "https://static.qobuz.com/images/x/y/id_abc600.jpg");

    const std::string raw_html = "<p>Hello <em>world</em></p>";
    CHECK(library_store::html_for_description(raw_html) == raw_html);
    const std::string plain = "line 1 < 2 & line 3\nline 4";
    std::string as_html = library_store::html_for_description(plain);
    CHECK(as_html.find("<pre") != std::string::npos);
    CHECK(as_html.find("&lt;") != std::string::npos && as_html.find("&amp;") != std::string::npos);

    const fs::path artist_dir = root / "GB" / "artist7";
    auto a1 = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "AAAA");
    auto a1b = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "AAAA");
    CHECK(a1.version == 1 && a1.file == "v001_artist-photo.jpg" && a1b.file == a1.file);
    auto a2 = library_store::store_versioned_asset(artist_dir, "artist-photo", ".jpg", "BBBB");
    CHECK(a2.version == 2 && a2.file == "v002_artist-photo.jpg");
    CHECK(read_all(artist_dir / "v001_artist-photo.jpg") == "AAAA");
    CHECK(read_all(artist_dir / "v002_artist-photo.jpg") == "BBBB");
    CHECK(library_store::scan_versioned_assets(artist_dir, "artist-photo").size() == 2);

    // Collision-free IDs: different Qobuz ids get different deterministic folders.
    CHECK(library_store::choose_release_dir(artist_dir, "Same", std::nullopt, "A1") ==
          artist_dir / "releaseA1");
    CHECK(library_store::choose_release_dir(artist_dir, "Same", std::nullopt, "A2") ==
          artist_dir / "releaseA2");

    library_store::update_library_manifest(root, "GB", "a@b.c", "42");
    arc::json::Value lm;
    CHECK(library_store::load_json_file(root / "streamer-library.json", lm));
    CHECK(lm.value("schema", "") == "streamer.library.v2");
    CHECK(lm.find("security") && lm.find("layout") && lm.find("countries"));
    if (const auto *layout = lm.find("layout"); layout && layout->is_object()) {
        CHECK(layout->value("artist_directories", "").find("artist<artist_id>") != std::string::npos);
        CHECK(layout->value("release_files", "").find("track<track_id>") != std::string::npos);
        CHECK(layout->value("database", "").find("user_version=3") != std::string::npos);
    } else {
        CHECK(false);
    }

    // New-layout scan and delete against a manifest + ID-named track file.
    const fs::path lib = root / "lib";
    const fs::path rel = lib / "GB" / "artist7" / "releaseALB1";
    fs::create_directories(rel);
    {
        std::ofstream f(rel / "track101.m4a", std::ios::binary);
        f << "audio";
    }
    {
        std::ofstream f(rel / "track101.lrc", std::ios::binary);
        f << "[00:00.00]hi\n";
    }
    {
        std::ofstream f(rel / "v001_release-artwork.jpg", std::ios::binary);
        f << "art";
    }
    arc::json::Value rm = arc::json::Value::object();
    rm["schema"] = std::string("streamer.release.v1");
    rm["album_id"] = std::string("ALB1");
    rm["country"] = std::string("GB");
    rm["title"] = std::string("Release");
    rm["artist"] = std::string("Tester");
    arc::json::Value aq = arc::json::Value::object();
    aq["id"] = std::string("ALB1");
    aq["title"] = std::string("Release");
    aq["tracks_count"] = 1;
    rm["qobuz"] = aq;
    arc::json::Value tq = arc::json::Value::object();
    tq["id"] = 101;
    tq["title"] = std::string("Track");
    tq["track_number"] = 1;
    arc::json::Value t = arc::json::Value::object();
    t["id"] = 101;
    t["file"] = std::string("track101.m4a");
    t["format_id"] = 6;
    t["quality"] = std::string("flac");
    t["qobuz"] = tq;
    arc::json::Value ly = arc::json::Value::object();
    ly["lrc"] = std::string("track101.lrc");
    t["lyrics"] = ly;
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
    rel_entry["directory"] = std::string("releaseALB1");
    rels.push_back(rel_entry);
    artist_m["releases"] = rels;
    CHECK(library_store::write_json_file(lib / "GB" / "artist7" / "artist.json", artist_m));

    auto sr = library::scan(lib.u8string(), nullptr, false);
    CHECK(sr.adopted >= 1);
    auto listed = library::list_albums(lib.u8string(), 50);
    CHECK(listed.size() == 1 && listed[0].id == "ALB1");
    CHECK(listed.size() == 1 && listed[0].dir_path == "GB/artist7/releaseALB1");
    CHECK(listed.size() == 1 && listed[0].country == "GB");
    CHECK(listed.size() == 1 && !listed[0].cover_path.empty());
    auto res = library::resolve(lib.u8string(), "101");
    CHECK(res && res->tracks.size() == 1 &&
          res->tracks[0].rel_path.find("track101.m4a") != std::string::npos);

    // Losing the catalog (the .streamer folder) is recoverable: opening the
    // library controller rebuilds it from the manifests automatically.
    fs::remove_all(lib / ".streamer");
    {
        libmgr::LibraryController ctl(lib.u8string());
        ctl.reload();
        CHECK(ctl.albums().size() == 1 && !ctl.catalog_lost());
        CHECK(ctl.albums().size() == 1 && ctl.albums()[0].dir_path == "GB/artist7/releaseALB1");
    }
    CHECK(fs::exists(lib / ".streamer" / "library.db"));

    auto del = library::delete_album(lib.u8string(), "ALB1");
    CHECK(del.rows_removed && del.failed.empty());
    CHECK(!fs::exists(rel / "track101.m4a"));
    CHECK(!fs::exists(rel / "v001_release-artwork.jpg"));
    CHECK(!fs::exists(rel));
    {
        arc::json::Value am;
        CHECK(library_store::load_json_file(lib / "GB" / "artist7" / "artist.json", am));
        const auto *remaining = am.find("releases");
        CHECK(remaining && remaining->is_array() && remaining->empty());
    }

#ifndef _WIN32
    // Default music directory follows XDG user dirs, then falls back to
    // <HOME>/Music even when that folder does not exist yet.
    {
        const fs::path fake_home = root / "fakehome";
        const fs::path fake_cfg = fake_home / ".config";
        fs::create_directories(fake_cfg);
        setenv("HOME", fake_home.c_str(), 1);
        setenv("XDG_CONFIG_HOME", fake_cfg.c_str(), 1);
        unsetenv("XDG_MUSIC_DIR");
        {
            std::ofstream f(fake_cfg / "user-dirs.dirs");
            f << "XDG_MUSIC_DIR=\"$HOME/MyMusic\"\n";
        }
        config::Config cfg = config::load();
        CHECK(cfg.settings.download_dir == fake_home / "MyMusic");
        fs::remove(fake_cfg / "user-dirs.dirs");
        cfg = config::load();
        CHECK(cfg.settings.download_dir == fake_home / "Music");
    }
    // Android-style platform paths: shared home, config dir and library root.
    config::set_platform_dirs("/storage/emulated/0/home/.config/streamer",
                              "/storage/emulated/0/home/Music",
                              "/storage/emulated/0/home");
    CHECK(config::home_dir() == "/storage/emulated/0/home");
    CHECK(config::config_path() == "/storage/emulated/0/home/.config/streamer/config.toml");
    CHECK(config::load().settings.download_dir == "/storage/emulated/0/home/Music");
#endif

    fs::remove_all(root);
    std::printf("library_store_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
