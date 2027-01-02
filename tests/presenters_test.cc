// The presenters (state and actions behind every screen) run with no window: this is what lets the phone and the
// desktop interface share them. Anything graphical here would be a bug.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "account_pool.hh"
#include "app_actions.hh"
#include "config.hh"
#include "download_queue.hh"
#include "i18n.hh"
#include "library.hh"
#include "library_controller.hh"
#include "query_dsl.hh"
#include "recent_searches.hh"
#include "search_controller.hh"
#include "selection_summary.hh"
#include "settings_controller.hh"
#include "ui_actions.hh"
#include "ui_text.hh"

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static void filters_and_search() {
    using namespace query_dsl;
    using SC = search::SearchController;
    config::Config cfg;
    account::Pool pool(cfg);
    SC ctl(pool);

    // Button filters join the typed text as ordinary filters.
    CHECK(ctl.effective_query("miles davis") == "miles davis");
    CHECK(ctl.active_filter_count() == 0);
    ctl.set_filter(SC::FilterDuration, 4);   // Over 10 min
    ctl.set_filter(SC::FilterQuality, 1);    // Hi-Res
    CHECK(ctl.active_filter_count() == 2);
    SearchResult r; r.artist = "Coltrane"; r.duration = 700; r.hires = true;
    SearchResult shortOne = r; shortOne.duration = 100;
    QueryNode ast = Parse(ctl.effective_query("miles or coltrane"));
    CHECK(Match(ast, r) && !Match(ast, shortOne));   // the buttons apply to both sides of an "or"
    CHECK(ExtractSearchTerms(ast).size() == 2);
    ctl.set_filter(SC::FilterDuration, 99);          // out of range: ignored
    CHECK(ctl.filter(SC::FilterDuration) == 4);
    ctl.clear_filters();
    CHECK(ctl.active_filter_count() == 0 && ctl.effective_query("x") == "x");
    for (int g = 0; g < SC::FilterGroupCount; ++g) {
        CHECK(SC::filter_option_count(g) >= 2 && std::string(SC::filter_label(g, 0)) == "Any");
        CHECK(std::string(SC::filter_group_title(g)).size() > 0);
    }

    // A search with nothing to look for explains itself and does not call the server.
    CHECK(!ctl.search("", "smart"));
    CHECK(!ctl.last_error().empty());
    ctl.set_filter(SC::FilterDuration, 2);
    CHECK(!ctl.search("", "smart") && ctl.last_error().find("name") != std::string::npos);
}

static void selection() {
    using namespace presenter;
    std::vector<SelectedItem> items = {
        {"1", "So What", "Miles Davis", "track", 562, 1},
        {"2", "Kind of Blue", "Miles Davis", "album", 2744, 5},
        {"3", "Miles Davis", "", "artist", 0, 0},
    };
    SelectionSummary s = summarize(items, "flac");
    CHECK(s.items == 3 && s.tracks == 1 && s.albums == 1 && s.artists == 1 && s.playlists == 0);
    CHECK(s.total_seconds == 562 + 2744);
    CHECK(s.partial);                                   // the artist has no size
    CHECK(s.est_bytes == 562 * 100000ull + 2744 * 100000ull);
    CHECK(s.lines.size() == 3 && s.lines[2].est_bytes == 0);
    CHECK(summarize(items, "mp3").est_bytes < s.est_bytes);
    CHECK(summarize(items, "flac-ultra").est_bytes > summarize(items, "flac-hi").est_bytes);
    CHECK(summarize({}, "flac").items == 0 && !summarize({}, "flac").partial);
    CHECK(format_bytes(410000000) == "410 MB" && format_bytes(1200000000) == "1.2 GB" && format_bytes(850000) == "850 KB");
    CHECK(format_total_time(3660) == "1 h 01 min" && format_total_time(3660 - 60) == "1 h 00 min" && format_total_time(61) == "1 min" && format_total_time(45) == "45 s");
    CHECK(format_clock(2744) == "45:44" && format_clock(3723) == "1:02:03");
}

static void recent() {
    using presenter::RecentSearches;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "streamer_recent_test";
    fs::remove_all(dir);
    const fs::path file = dir / "r.txt";
    {
        RecentSearches r(file, 3);
        r.add("miles davis"); r.add("  daft punk  "); r.add("");
        r.add("Miles Davis");                         // same search again: moves to the top, no repeat
        CHECK(r.list().size() == 2 && r.list()[0] == "Miles Davis" && r.list()[1] == "daft punk");
        r.add("a"); r.add("b");
        CHECK(r.list().size() == 3 && r.list()[0] == "b");   // capped, oldest dropped
        r.remove("A");
        CHECK(r.list().size() == 2);
    }
    {
        RecentSearches again(file, 3);                // survives a restart
        CHECK(again.list().size() == 2 && again.list()[0] == "b");
        again.clear();
        CHECK(again.list().empty() && RecentSearches(file).list().empty());
    }
    CHECK(RecentSearches(fs::path()).list().empty());   // no file: in memory only
    fs::remove_all(dir);
}

static void texts() {
    // Every text exists in both languages, and a template's conversions agree between them.
    for (int i = 0; i < static_cast<int>(ui::Text::Count_); ++i) {
        const auto t = static_cast<ui::Text>(i);
        const std::string en = ui::text_in(t, false), es = ui::text_in(t, true);
        CHECK(!en.empty() && !es.empty());
        auto count = [](const std::string& s) { int n = 0; for (size_t k = 0; k + 1 < s.size(); ++k) if (s[k] == '%') { ++n; if (s[k+1] == '%') ++k; } return n; };
        CHECK(count(en) == count(es));
    }
    i18n::init("en");
    CHECK(ui::fmt(ui::Text::SelectedN, 3) == "3 selected");
    CHECK(ui::count_kind("album", 1) == "1 album" && ui::count_kind("album", 2) == "2 albums" && ui::count_kind("track", 0) == "0 tracks");
    i18n::init("es");
    CHECK(ui::fmt(ui::Text::SelectedN, 3) == "3 seleccionados");
    CHECK(ui::count_kind("album", 2) == "2 \xC3\xA1lbumes" && ui::text(ui::Text::NavLibrary) == std::string("Biblioteca"));
    i18n::init("en");
}

static void queue() {
    using namespace presenter;
    DownloadQueue q;
    std::atomic<int> wakes{0};
    q.set_wake([&] { ++wakes; });
    std::atomic<int> ran{0};
    q.set_runner([&](const QueueItem& it, const std::function<void(const dl::Progress&)>& progress) {
        ++ran;
        dl::Progress p; p.label = it.title; p.bytes = 50; p.total_bytes = 100;
        progress(p);
        return it.id != "bad";
    });
    QueueContext ctx; ctx.quality = "flac";
    q.enqueue(ctx, {{"1", "So What", "track", 0}, {"bad", "Broken", "album", 0}, {"2", "Blue in Green", "track", 0}});
    q.enqueue(ctx, {{"1", "So What", "track", 0}});          // already queued or done: not repeated while active
    q.wait_idle();
    QueueSnapshot s = q.snapshot();
    CHECK(!s.active && s.jobs.size() == 3 && ran == 3);
    CHECK(s.done == 2 && s.failed == 1 && s.waiting == 0 && s.running == 0);
    CHECK(s.jobs[1].status == JobStatus::Failed && !s.jobs[1].error.empty());
    CHECK(s.fraction() > 0.66 && s.fraction() < 0.67 && wakes > 0);   // failed job is not counted as completed
    q.retry("bad");
    q.wait_idle();
    CHECK(ran == 4 && q.snapshot().failed == 1);
    q.clear_finished();
    CHECK(q.snapshot().jobs.empty() && q.snapshot().note.empty());

    // Track-weighted aggregate: an album of 5 tracks weighs more than a
    // single, the running job contributes its partial progress, and a failed
    // job is not a completed unit. Also checks the per-track progress fields.
    {
        DownloadQueue q4;
        std::atomic<bool> release{false};
        q4.set_runner([&](const QueueItem& it, const std::function<void(const dl::Progress&)>& progress) {
            dl::Progress p;
            p.label = it.title;
            if (it.id == "album") {
                p.done_tracks = 2; p.total_tracks = 5;
                p.current_track = 3; p.current_track_title = "Track Three";
                p.bytes = 50; p.total_bytes = 100;
                progress(p);
                while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(2));
                return false;
            }
            return true;
        });
        q4.enqueue(ctx, {{"album", "Album", "album", 1000, "Artist", 5},
                         {"single", "Single", "track", 200, "Artist", 1}});
        for (int i = 0; i < 100 && q4.snapshot().running == 0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        QueueSnapshot mid = q4.snapshot();
        CHECK(mid.running == 1 && mid.waiting == 1 && mid.running_fraction() == 0.5);
        CHECK(mid.progress.current_track == 3 && mid.progress.current_track_title == "Track Three");
        CHECK(mid.tracks_total == 6 && mid.tracks_done == 2);
        CHECK(mid.fraction() > 0.41 && mid.fraction() < 0.42);   // album half of 5/6
        release = true;
        q4.wait_idle();
        QueueSnapshot end = q4.snapshot();
        CHECK(end.failed == 1 && end.done == 1);
        CHECK(end.tracks_total == 6 && end.tracks_done == 2 + 1);   // failed album kept its 2 tracks, single done
        CHECK(end.fraction() > 0.49 && end.fraction() < 0.51);       // 3 of 6 tracks
    }

    // A second batch while the first one runs is queued behind it.
    DownloadQueue q2;
    std::atomic<bool> release{false};
    q2.set_runner([&](const QueueItem&, const std::function<void(const dl::Progress&)>&) {
        while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return true;
    });
    q2.enqueue(ctx, {{"a", "A", "track", 0}});
    q2.enqueue(ctx, {{"b", "B", "track", 0}});
    CHECK(q2.snapshot().active && q2.snapshot().jobs.size() == 2);
    release = true;
    q2.wait_idle();
    CHECK(q2.snapshot().done == 2);

    // No account configured and no runner: the job fails with a reason instead of hanging.
    DownloadQueue q3;
    q3.enqueue(QueueContext{}, {{"x", "X", "track", 0}});
    q3.wait_idle();
    CHECK(q3.snapshot().failed == 1 && !q3.snapshot().jobs[0].error.empty());
}

static void actions() {
    CHECK(static_cast<int>(ui::Action::Count_) >= 20);
    CHECK(std::string(ui::action_name(ui::Action::StartDownload)) == "StartDownload");
    CHECK(ui::kImpossibleCount == 0);
}

static void library_host_actions() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "streamer_presenters_library";
    fs::remove_all(root);
    const fs::path rel = root / "US" / "artist7" / "releaseALB1";
    fs::create_directories(rel);
    for (const char* name : {"track101.flac", "track202.flac", "release.json"}) {
        std::ofstream f(rel / name, std::ios::binary);
        f << "x";
    }
    kb::Album album;
    album.id = "ALB1";
    album.title = "Album";
    album.tracks_count = 2;
    auto t1 = std::make_shared<kb::Track>(); t1->id = 101; t1->title = "One";
    auto t2 = std::make_shared<kb::Track>(); t2->id = 202; t2->title = "Two";
    album.tracks = kb::ItemSearchResult<std::shared_ptr<kb::Track>>{};
    album.tracks->items = {t1, t2};
    library::record_release(root.string(), album,
                            {{101, (rel / "track101.flac").string(), "flac", 6},
                             {202, (rel / "track202.flac").string(), "flac", 6}},
                            {{"release_manifest", (rel / "release.json").string()}},
                            "US", "US/artist7/releaseALB1");

    config::Config cfg;
    account::Pool pool(cfg);
    search::SearchController search(pool);
    libmgr::LibraryController lib(root.string());
    lib.reload();
    settings::SettingsController settings;
    presenter::DownloadQueue queue;
    std::string opened, played, copied;
    presenter::HostEffects fx;
    fx.open_folder = [&](const std::string& p) { opened = p; };
    fx.play_file = [&](const std::string& p) { played = p; };
    fx.copy_text = [&](const std::string& t) { copied = t; };
    presenter::AppActions app(pool, search, lib, settings, queue, fx);
    CHECK(lib.albums().size() == 1 && !lib.albums()[0].dir_path.empty());

    CHECK(app.act(ui::Action::LibraryOpenFolder, 0) && fs::path(opened) == rel);
    CHECK(app.act(ui::Action::LibraryCopyPath, 0) && fs::path(copied) == rel);
    CHECK(app.act(ui::Action::LibraryPlay, 0) && fs::path(played) == rel / "track101.flac");
    fs::remove_all(root);
}

int main() {
    i18n::init("en");
    filters_and_search();
    selection();
    recent();
    texts();
    queue();
    actions();
    library_host_actions();
    std::printf("presenters_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
