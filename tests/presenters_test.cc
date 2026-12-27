// The presenters (state and actions behind every screen) run with no window: this is what lets the phone and the
// desktop interface share them. Anything graphical here would be a bug.
#include <cstdio>
#include <string>

#include "account_pool.hh"
#include "config.hh"
#include "query_dsl.hh"
#include "search_controller.hh"

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

int main() {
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

    std::printf("presenters_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
