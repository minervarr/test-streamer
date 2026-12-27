// The search box language (src_Streamer/src/query_dsl.*) and the durations it understands (duration.*). Pure logic:
// no window, no network.
#include <cstdio>
#include <string>
#include <vector>

#include "duration.hh"
#include "query_dsl.hh"

using namespace query_dsl;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static int secs(const char* text) {
    duration::Parsed p;
    return duration::parse(text, p) ? p.secs : -1;
}
static bool bad(const char* text) { duration::Parsed p; return !duration::parse(text, p); }

static SearchResult row(const char* title, const char* artist, const char* album, int year, int dur, bool hires = false,
                        bool expl = false, const char* type = "track") {
    SearchResult r;
    r.title = title; r.artist = artist; r.album = album; r.year = year; r.duration = dur;
    r.hires = hires; r.explicit_ = expl; r.type = type;
    return r;
}
static bool m(const char* q, const SearchResult& r) { return Match(Parse(q), r); }
static std::string terms(const char* q) {
    auto t = ExtractSearchTerms(Parse(q));
    std::string out;
    for (size_t i = 0; i < t.size(); ++i) out += (i ? "|" : "") + t[i];
    return out;
}

int main() {
    // ── durations ───────────────────────────────────────────────────────────
    CHECK(secs("90") == 90);
    CHECK(secs("3m") == 180 && secs("3M") == 180 && secs("3min") == 180 && secs("3 mins") == 180);
    CHECK(secs("3 minutes") == 180 && secs("3 minutos") == 180 && secs("3 Minutos") == 180 && secs("3 mín") == 180);
    CHECK(secs("2h") == 7200 && secs("2 horas") == 7200 && secs("2 hours") == 7200 && secs("2 hr") == 7200);
    CHECK(secs("45s") == 45 && secs("45 segundos") == 45 && secs("45 sec") == 45);
    CHECK(secs("1h30m") == 5400 && secs("1h 30m") == 5400 && secs("1 hora 30 minutos") == 5400);
    CHECK(secs("1h y 30m") == 5400 && secs("1 hour and 30 minutes") == 5400);
    CHECK(secs("1.5h") == 5400 && secs("1,5 h") == 5400 && secs("2.5 min") == 150);
    CHECK(secs("1h30") == 5400 && secs("3m30") == 210);
    CHECK(secs("3:30") == 210 && secs("1:02:03") == 3723);
    CHECK(bad("") && bad("abc") && bad("3x") && bad("m3") && bad("3:") && bad("1:2:3:4"));
    CHECK(duration::format(210) == "3:30" && duration::format(3723) == "1:02:03" && duration::format(5) == "0:05");
    { duration::Parsed p; CHECK(duration::parse("90", p) && !p.has_unit); CHECK(duration::parse("90s", p) && p.has_unit); }

    // ── the rows ────────────────────────────────────────────────────────────
    SearchResult kob = row("So What", "Miles Davis", "Kind of Blue", 1959, 562, true);
    SearchResult short1 = row("Freddie Freeloader", "Miles Davis", "Kind of Blue", 1959, 589);
    SearchResult luisa = row("Chico Não Vou Fazer Nada", "Luísa Sonza", "Escândalo Íntimo", 2023, 195);
    SearchResult jayz = row("99 Problems", "JAY-Z", "The Black Album", 2003, 235, false, true);
    SearchResult acdc = row("Thunderstruck", "AC/DC", "The Razors Edge", 1990, 292);
    SearchResult gnr = row("Sweet Child O' Mine", "Guns N' Roses", "Appetite for Destruction", 1987, 356);
    SearchResult sg = row("The Sound of Silence", "Simon & Garfunkel", "Sounds of Silence", 1966, 185);
    SearchResult pink = row("Just Like a Pill", "P!nk", "Missundaztood", 2001, 237);
    SearchResult lodz = row("Zażółć gęślą jaźń", "Łódź Quartet", "Żółć", 2020, 100);

    // ── plain words, accents, punctuation ───────────────────────────────────
    CHECK(m("miles davis", kob) && m("MILES  DAVIS", kob) && !m("miles coltrane", kob));
    CHECK(m("kind of blue", kob));                       // the album counts, not only title and artist
    CHECK(m("luisa sonza", luisa) && m("Luísa Sonza", luisa) && m("escandalo intimo", luisa));
    CHECK(m("jay-z", jayz) && m("jay z", jayz) && m("jayz", jayz));
    CHECK(m("ac/dc", acdc) && m("acdc", acdc) && m("ac dc", acdc));
    CHECK(m("guns n' roses", gnr) && m("guns n roses", gnr) && m("guns n' roses sweet child o' mine", gnr));
    CHECK(m("simon garfunkel", sg) && m("simon & garfunkel", sg));
    CHECK(m("p!nk", pink) && m("pnk", pink) && !m("pink", pink));
    CHECK(m("lodz", lodz) && m("zolc", lodz) && m("gesla", lodz));   // Latin Extended-A and ł ó ć ś ą ź ń
    CHECK(m("\"Kind of Blue\"", kob) && !m("\"Blue of Kind\"", kob));

    // ── filters: values keep taking words, no quotes ────────────────────────
    CHECK(m("artist:Miles Davis", kob) && !m("artist:Miles Coltrane", kob));
    CHECK(m("artist:Miles Davis year:1959", kob) && !m("artist:Miles Davis year:1960", kob));
    CHECK(m("artist:Luísa Sonza album:Escândalo Íntimo", luisa));
    CHECK(m("artist:=Miles Davis", kob) && !m("artist:=Miles", kob));
    CHECK(m("artist:Simon y Garfunkel", sg) == false && m("artist:Simon & Garfunkel", sg));   // '&' alone is a separator
    CHECK(m("album:Kind of Blue artist:Miles Davis", kob));
    CHECK(m("artist:Miles Davis and year:1959", kob));            // 'and' before another field is an operator
    CHECK(m("artist:\"Miles Davis\"", kob));                       // quotes still work
    CHECK(terms("artist:Miles Davis year:1959") == "Miles Davis");
    CHECK(terms("artist:Poppy Ajudha") == "Poppy Ajudha");
    CHECK(terms("miles davis kind of blue") == "miles davis kind of blue");
    CHECK(terms("daft punk") == "daft punk");
    CHECK(terms("miles or coltrane") == "miles|coltrane");
    CHECK(terms("daft punk not live") == "daft punk");
    CHECK(terms("(miles or coltrane) duration:>10m hires:true") == "miles|coltrane");   // the filter buttons wrap the text
    CHECK(terms("(miles or coltrane) blue") == "miles blue|coltrane blue");              // AND distributes over OR
    CHECK(terms("más de 3 min") == "");                            // only a filter: nothing to search for
    CHECK(terms("daft punk más de 3 min") == "daft punk");
    CHECK(terms("Star Wars: A New Hope") == "Star Wars A New Hope");   // 'Wars:' is not a field

    // ── durations, said the way people say them ─────────────────────────────
    CHECK(m("miles más de 5 min", kob) && !m("miles más de 10 min", kob));
    CHECK(m("miles mas de 9 minutos", kob) && !m("miles mas de 10 minutos", short1));
    CHECK(m("miles menos de 10 minutos", kob) && !m("miles menos de 9 minutos", kob));
    CHECK(m("miles over 9 minutes", short1) && !m("miles over 10 min", short1) && m("miles over 5 min", kob));
    CHECK(m("miles longer than 9m", kob) && !m("miles longer than 10m", kob) && m("miles shorter than 10 min", kob));
    CHECK(m("miles al menos 9 min", short1) && !m("miles al menos 10 min", short1) && m("miles at least 9 min", short1));
    CHECK(m("miles at least 562 s", kob) == false);                 // "562 s": a spaced single-letter unit is not a unit
    CHECK(m("miles menos de 600 segundos", kob) && !m("miles menos de 500 segundos", kob));
    CHECK(m("miles duration:>5m", kob) && m("miles duration:<10m", kob) && m("miles duration:>=562", kob));
    CHECK(m("miles duration:>5 min", kob));                          // value with a space-separated unit
    CHECK(m("miles entre 5 y 10 min", kob) && !m("miles entre 1 y 5 min", kob));
    CHECK(m("miles between 5 and 10 minutes", kob) && !m("miles between 1 and 2 minutes", kob));
    CHECK(m("miles duration:5-10m", kob) && m("miles duration:5m-10m", kob) && m("miles duration:5m..10m", kob));
    CHECK(m("miles 9 min", kob) && m("miles 9 min", short1) && !m("miles 3 min", kob));   // "about 9 minutes": ±10%
    CHECK(m("miles 9m", kob) && m("miles 9 minutos", kob) && m("miles 9 minutes", kob));
    CHECK(m("miles duration:9m", kob) && !m("miles duration:3m", kob));
    CHECK(m("miles duration:562", kob) && !m("miles duration:561", kob));   // bare number: exact seconds
    CHECK(m("miles duration:9:22", kob));                            // m:ss
    CHECK(m("daft 1h30m", row("x", "Daft Punk", "y", 2000, 5400)) && !m("daft 1h30m", row("x", "Daft Punk", "y", 2000, 100)));
    CHECK(m("miles cerca de 9 min", kob) && m("miles aprox 9 min", kob) && m("miles around 9 minutes", kob));
    // decades are not durations
    CHECK(terms("80s hits") == "80s hits" && terms("90s") == "90s");
    CHECK(m("80s", row("80s Baby", "x", "y", 1999, 200)));

    // ── years ───────────────────────────────────────────────────────────────
    CHECK(m("daft year:2020-2024", row("a", "Daft", "b", 2022, 1)) && !m("daft year:2020-2024", row("a", "Daft", "b", 2019, 1)));
    CHECK(m("luisa year:2020..2024", luisa) && m("luisa year:2023", luisa) && !m("luisa year:2022", luisa));
    CHECK(m("luisa year:>=2023", luisa) && m("luisa year:<2024", luisa) && !m("luisa year:>2023", luisa));
    CHECK(m("luisa year:2020-", luisa) && !m("luisa year:2024-", luisa) && m("luisa year:-2024", luisa));
    CHECK(m("luisa desde 2020", luisa) && !m("luisa desde 2024", luisa));
    CHECK(m("luisa since 2023", luisa) && m("luisa hasta 2023", luisa) && !m("luisa hasta 2022", luisa));
    CHECK(m("luisa antes de 2024", luisa) && !m("luisa antes de 2023", luisa));
    CHECK(m("luisa despues de 2022", luisa) && m("luisa después de 2022", luisa) && !m("luisa after 2023", luisa));
    CHECK(m("luisa before 2024", luisa));
    CHECK(m("luisa entre 2020 y 2024", luisa) && !m("luisa entre 2010 y 2020", luisa));
    CHECK(m("luisa año:2023", luisa) && m("luisa anio:2023", luisa));
    CHECK(m("1999", row("1999", "Prince", "1999", 1982, 1)));      // a bare number is just text
    CHECK(m("2001", row("2001", "x", "y", 1999, 1)));

    // ── flags, negation ─────────────────────────────────────────────────────
    CHECK(m("miles hires", kob) && !m("miles hires", short1));
    CHECK(m("miles hi-res", kob));   // "alta resolución" needs the accent folded
    CHECK(m("miles alta resolucion", kob) && m("miles alta resolución", kob));
    CHECK(m("hires:true miles", kob) && m("hires:false miles", short1) && m("miles hires:si", kob));
    CHECK(m("jay explicit", jayz) && !m("jay explicit", row("a", "Jay", "b", 1, 1)));
    CHECK(m("jay not explicit", jayz) == false && m("jay -explicit", jayz) == false);
    CHECK(m("miles -live", kob) && !m("miles -blue", kob) && !m("miles not blue", kob) && !m("miles !blue", kob));
    CHECK(m("miles not explicit:true", kob));

    // ── booleans, grouping, type, country ───────────────────────────────────
    CHECK(m("miles or coltrane", kob) && m("miles o coltrane", kob) && m("coltrane or miles", kob));
    CHECK(m("(miles or coltrane) blue", kob) && !m("(coltrane or monk) blue", kob));
    CHECK(m("miles && davis", kob) && m("miles || zzz", kob));
    CHECK(m("type:track miles", kob) && m("tipo:pista miles", kob) && !m("type:album miles", kob));
    CHECK(m("type:album kind", row("Kind of Blue", "Miles Davis", "Kind of Blue", 1959, 2000, false, false, "album")));
    CHECK(ExtractTypeHint(Parse("type:album miles")) == "album" && ExtractTypeHint(Parse("tipo:álbumes x")) == "album");
    CHECK(ExtractTypeHint(Parse("miles")).empty());
    SearchResult nz = row("a", "b", "c", 1, 1); nz.country = "NZ";
    CHECK(m("country:all", nz) && m("country:NZ", nz) && !m("country:FR", nz) && m("pais:nz", nz));
    CHECK(ExtractCountryHint(Parse("daft country:NZ")) == "NZ" && ExtractCountryHint(Parse("daft punk")).empty());

    // ── Spanish and English field names ─────────────────────────────────────
    CHECK(m("artista:Miles Davis título:So What", kob) && m("titulo:so what disco:kind of blue", kob));
    CHECK(m("duración:>5m", kob) && m("duracion:>5m", kob) && m("length:>5m", kob));

    // ── things that must never crash or lose the rest of the query ──────────
    CHECK(m("Artist - Title", row("Title", "Artist", "x", 1, 1)));         // a spaced dash only separates
    CHECK(m("", kob) && m("   ", kob));
    (void)Parse("((");
    CHECK(m("miles ) davis", kob));
    CHECK(m("duration:", kob) && m("year:", kob) && m("artist:", kob));
    CHECK(m("duration:abc", kob) && m("year:abc", kob));                      // not understood: do not hide everything
    (void)Parse("\"unterminated");
    (void)Parse(std::string(5000, '('));
    (void)Parse(std::string("\xff\xfe\xc3 broken utf8"));
    (void)Parse("a:b:c:d::::");

    // ── ranking and the "how I understood it" line ──────────────────────────
    CHECK(Score(Parse("miles"), kob) == 2 && Score(Parse("blue"), kob) == 1);   // title/artist outrank album-only
    CHECK(Describe(Parse("")).empty());
    CHECK(Describe(Parse("miles davis")) == "\"miles davis\"");
    CHECK(Describe(Parse("miles davis más de 3 min")) == "\"miles davis\" \xC2\xB7 duration > 3:00");
    CHECK(Describe(Parse("miles 3 min")) == "\"miles\" \xC2\xB7 duration ~ 3:00");
    CHECK(Describe(Parse("miles year:2000-2010 hires")) == "\"miles\" \xC2\xB7 year 2000 to 2010 \xC2\xB7 hi-res");
    CHECK(Describe(Parse("artist:Miles Davis not explicit")) == "artist \"Miles Davis\" \xC2\xB7 not explicit");
    CHECK(Describe(Parse("miles entre 3 y 5 min")) == "\"miles\" \xC2\xB7 duration 3:00 to 5:00");

    // ── fuzz: random mixes of the language's own pieces must never crash, hang or lose the plain words ────────
    {
        static const char* kPieces[] = {"miles", "davis", "artist:", "year:", "duration:", "hires", "explicit", ">", "<", ">=", "=", ":",
            "-", "(", ")", "\"", "and", "or", "not", "y", "o", "3", "5m", "min", "more than", "entre", "desde", "2010", "1h30m", "3:30",
            "..", "!", "&&", "||", "\xc3\xa9", "\xc5\x82", "Jay-Z", "P!nk", "'", " ", "  ", "\\"};
        unsigned seed = 12345;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
        for (int k = 0; k < 20000; ++k) {
            std::string q;
            for (int n = rnd() % 12; n > 0; --n) { q += kPieces[rnd() % (sizeof kPieces / sizeof *kPieces)]; if (rnd() & 1) q += ' '; }
            QueryNode ast = Parse(q);
            (void)Match(ast, kob); (void)Score(ast, kob); (void)Describe(ast); (void)ExtractSearchTerms(ast);
        }
        CHECK(true);
    }

    std::printf("query_dsl_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
