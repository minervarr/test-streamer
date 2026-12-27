// Parity rule: whatever one interface can do, the other can do. Every presenter action is listed in
// src_Streamer/src/ui_actions.hh; each interface repo must mention `ui::Action::<Name>` in its gui/ sources for every
// action, unless the action is declared impossible for that platform (ui::kImpossible) AND src_Streamer/ESSENCE.tex
// repeats it with the reason. This test fails when an interface uses an action the other lacks.
//
// Usage: parity_test <src_Streamer dir> <desktop gui dir> <phone gui dir>   (a missing dir skips that side)
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>

#include "ui_actions.hh"

namespace fs = std::filesystem;

static std::string slurp_tree(const fs::path& dir) {
    std::string all;
    if (!fs::exists(dir)) return all;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        if (!e.is_regular_file()) continue;
        const auto ext = e.path().extension().string();
        if (ext != ".cc" && ext != ".cpp" && ext != ".hh" && ext != ".h") continue;
        std::ifstream f(e.path());
        all.append(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        all.push_back('\n');
    }
    return all;
}

static bool declared_impossible(ui::Action a, ui::Platform p) {
    const ui::Impossible* l = ui::impossible_list();
    for (size_t i = 0; i < ui::kImpossibleCount; ++i)
        if (l[i].action == a && l[i].platform == p) return true;
    return false;
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: parity_test <src_Streamer> <desktop gui> <phone gui>\n"); return 2; }
    int fail = 0;
    const std::string essence = slurp_tree(fs::path(argv[1])).empty() ? "" : [&] {
        std::ifstream f(fs::path(argv[1]) / "ESSENCE.tex");
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }();
    const std::string desktop = slurp_tree(argv[2]), phone = slurp_tree(argv[3]);
    const bool haveDesktop = !desktop.empty(), havePhone = !phone.empty();

    for (int i = 0; i < static_cast<int>(ui::Action::Count_); ++i) {
        const auto a = static_cast<ui::Action>(i);
        const std::string token = std::string("ui::Action::") + ui::action_name(a);
        const bool d = desktop.find(token) != std::string::npos;
        const bool p = phone.find(token) != std::string::npos;
        if (haveDesktop && !d && !declared_impossible(a, ui::Platform::Desktop)) {
            std::fprintf(stderr, "PARITY: desktop does not use %s\n", token.c_str()); ++fail;
        }
        if (havePhone && !p && !declared_impossible(a, ui::Platform::Phone)) {
            std::fprintf(stderr, "PARITY: phone does not use %s\n", token.c_str()); ++fail;
        }
    }
    const ui::Impossible* l = ui::impossible_list();
    for (size_t i = 0; i < ui::kImpossibleCount; ++i) {
        const std::string name = ui::action_name(l[i].action);
        if (essence.find(name) == std::string::npos) {
            std::fprintf(stderr, "PARITY: %s declared impossible but ESSENCE.tex does not say so\n", name.c_str()); ++fail;
        }
        if (!l[i].reason || !*l[i].reason) { std::fprintf(stderr, "PARITY: %s has no reason\n", name.c_str()); ++fail; }
    }
    std::printf("parity_test: %d actions, desktop %s, phone %s, %d problems\n", static_cast<int>(ui::Action::Count_),
                haveDesktop ? "checked" : "absent", havePhone ? "checked" : "absent", fail);
    return fail ? 1 : 0;
}
