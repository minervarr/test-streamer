#pragma once

// Minimal in-tree command-line parser for the developer CLI. It implements
// only the surface the CLI uses: subcommands, string/int options with short
// and long aliases, boolean flags, required positionals, callbacks and help.
// Keeping it here avoids fetching a third-party argv library at configure time.

#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace minicli {

struct ParseError {
    std::string message;
    explicit ParseError(std::string m) : message(std::move(m)) {}
};

struct HelpRequested {};

inline std::string trim_arg(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}

class App;

class Option {
public:
    enum class Kind { Flag, String, Int };

    Option(std::string label, Kind kind, void *target, std::string description)
        : kind_(kind), target_(target), description_(std::move(description)) {
        size_t start = 0;
        while (start <= label.size()) {
            const size_t comma = label.find(',', start);
            const std::string part = trim_arg(std::string_view(label).substr(
                start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!part.empty()) {
                if (part[0] != '-') positional_ = true;
                if (aliases_.empty() && positional_) pretty_label_ = part;
                aliases_.push_back(part);
            }
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (pretty_label_.empty()) pretty_label_ = label;
        if (aliases_.size() > 1) pretty_label_ = aliases_.front() + "," + aliases_.back();
    }

    Option *required() {
        required_ = true;
        return this;
    }

    bool is_positional() const { return positional_; }
    bool is_flag() const { return kind_ == Kind::Flag; }
    bool is_required() const { return required_; }
    bool seen() const { return seen_; }
    const std::vector<std::string> &aliases() const { return aliases_; }
    const std::string &pretty_label() const { return pretty_label_; }
    const std::string &description() const { return description_; }

    void apply_value(const std::string &value, const std::string &token) {
        if (kind_ == Kind::String) {
            *static_cast<std::string *>(target_) = value;
        } else if (kind_ == Kind::Int) {
            try {
                size_t used = 0;
                const long long n = std::stoll(value, &used, 10);
                if (used != value.size() || n < INT_MIN || n > INT_MAX)
                    throw ParseError("invalid integer for " + token + ": " + value);
                *static_cast<int *>(target_) = static_cast<int>(n);
            } catch (const ParseError &) {
                throw;
            } catch (const std::exception &) {
                throw ParseError("invalid integer for " + token + ": " + value);
            }
        } else if (kind_ == Kind::Flag) {
            static_cast<void>(value);
            *static_cast<bool *>(target_) = true;
        }
        seen_ = true;
    }

    void apply_flag(const std::string &value, const std::string &token) {
        bool v = true;
        if (!value.empty()) {
            if (value == "true" || value == "1") v = true;
            else if (value == "false" || value == "0") v = false;
            else throw ParseError("invalid boolean for " + token + ": " + value);
        }
        *static_cast<bool *>(target_) = v;
        seen_ = true;
    }

private:
    Kind kind_;
    void *target_;
    std::string description_;
    std::vector<std::string> aliases_;
    std::string pretty_label_;
    bool positional_ = false;
    bool required_ = false;
    bool seen_ = false;
};

class App {
public:
    explicit App(std::string description)
        : name_("streamer"), full_name_("streamer"),
          description_(std::move(description)) {}
    App(std::string name, std::string description)
        : name_(std::move(name)), full_name_(name_), description_(std::move(description)) {}

    template <typename T>
    Option *add_option(const std::string &label, T &target,
                       const std::string &description = "") {
        static_assert(std::is_same_v<T, std::string> || std::is_same_v<T, int>,
                      "cli.hpp add_option supports std::string and int");
        Option::Kind kind = std::is_same_v<T, std::string>
            ? Option::Kind::String : Option::Kind::Int;
        options_.push_back(std::unique_ptr<Option>(
            new Option(label, kind, static_cast<void *>(&target), description)));
        return options_.back().get();
    }

    Option *add_flag(const std::string &label, bool &target,
                     const std::string &description = "") {
        options_.push_back(std::unique_ptr<Option>(
            new Option(label, Option::Kind::Flag, static_cast<void *>(&target),
                       description)));
        return options_.back().get();
    }

    App *add_subcommand(const std::string &name, const std::string &description = "") {
        subcommands_.push_back(std::unique_ptr<App>(new App(name, description)));
        App *child = subcommands_.back().get();
        child->full_name_ = full_name_ + " " + name;
        return child;
    }

    void require_subcommand(int n = 1) { min_subcommands_ = n; }
    void callback(std::function<void()> cb) { callback_ = std::move(cb); }
    bool got_subcommand(const std::string &name) const { return got_ == name; }

    int run(int argc, char **argv) {
        std::vector<std::string> tokens;
        tokens.reserve(argc > 1 ? static_cast<size_t>(argc - 1) : 0);
        for (int i = 1; i < argc; ++i) tokens.emplace_back(argv[i]);
        try {
            std::vector<App *> ancestors;
            parse_level(tokens, 0, ancestors);
            return 0;
        } catch (const HelpRequested &) {
            return 0;
        } catch (const ParseError &e) {
            std::fprintf(stderr, "Error: %s\n", e.message.c_str());
            return 1;
        }
    }

private:
    void print_help() const {
        std::printf("%s\nUsage: %s", description_.c_str(), full_name_.c_str());
        for (const auto &opt : options_) {
            if (!opt->is_positional()) continue;
            if (opt->is_required())
                std::printf(" <%s>", opt->pretty_label().c_str());
            else
                std::printf(" [%s]", opt->pretty_label().c_str());
        }
        std::printf(" [OPTIONS]");
        if (!subcommands_.empty()) std::printf(" SUBCOMMAND");
        std::printf("\n\nOptions:\n");
        std::printf("  -h,--help   Print this help message and exit\n");
        for (const auto &opt : options_) {
            if (opt->is_positional()) continue;
            std::printf("  %-27s %s\n", opt->pretty_label().c_str(),
                        opt->description().c_str());
        }
        bool any_arg = false;
        for (const auto &opt : options_)
            if (opt->is_positional()) any_arg = true;
        if (any_arg) {
            std::printf("\nArguments:\n");
            for (const auto &opt : options_) {
                if (!opt->is_positional()) continue;
                std::printf("  %-27s %s\n", opt->pretty_label().c_str(),
                            opt->description().c_str());
            }
        }
        if (!subcommands_.empty()) {
            std::printf("\nSubcommands:\n");
            for (const auto &sub : subcommands_) {
                std::printf("  %-27s %s\n", sub->name_.c_str(),
                            sub->description_.c_str());
            }
        }
    }

    Option *find_in_app(const std::string &token, std::string &inline_value,
                        bool &has_inline) const {
        has_inline = false;
        inline_value.clear();

        // Exact alias match first.
        for (const auto &opt : options_) {
            if (opt->is_positional()) continue;
            for (const auto &alias : opt->aliases()) {
                if (token == alias) return opt.get();
            }
        }
        // --name=value
        if (token.rfind("--", 0) == 0) {
            const size_t eq = token.find('=');
            if (eq != std::string::npos) {
                const std::string name = token.substr(0, eq);
                for (const auto &opt : options_) {
                    if (opt->is_positional()) continue;
                    for (const auto &alias : opt->aliases()) {
                        if (name == alias) {
                            has_inline = true;
                            inline_value = token.substr(eq + 1);
                            return opt.get();
                        }
                    }
                }
            }
        }
        // -n5 / -n=5 attached short-option value.
        if (token.size() > 2 && token[0] == '-' && token[1] != '-') {
            const std::string name = token.substr(0, 2);
            for (const auto &opt : options_) {
                if (opt->is_positional() || opt->is_flag()) continue;
                for (const auto &alias : opt->aliases()) {
                    if (name == alias) {
                        has_inline = true;
                        inline_value = token.substr(2);
                        if (!inline_value.empty() && inline_value[0] == '=')
                            inline_value.erase(inline_value.begin());
                        return opt.get();
                    }
                }
            }
        }
        return nullptr;
    }

    Option *resolve_option(const std::string &token, std::string &inline_value,
                           bool &has_inline,
                           const std::vector<App *> &ancestors) {
        if (Option *opt = find_in_app(token, inline_value, has_inline)) return opt;
        for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
            if (Option *opt = (*it)->find_in_app(token, inline_value, has_inline))
                return opt;
        }
        return nullptr;
    }

    App *find_subcommand(const std::string &name) const {
        for (const auto &sub : subcommands_)
            if (sub->name_ == name) return sub.get();
        return nullptr;
    }

    void assign_positional(const std::string &value, const std::string &token) {
        for (const auto &opt : options_) {
            if (!opt->is_positional() || opt->seen()) continue;
            opt->apply_value(value, token);
            return;
        }
        if (!subcommands_.empty())
            throw ParseError("unknown subcommand or argument: " + token);
        throw ParseError("unexpected argument: " + token);
    }

    void parse_option(const std::vector<std::string> &tokens, size_t &i,
                      const std::vector<App *> &ancestors) {
        const std::string token = tokens[i];
        std::string inline_value;
        bool has_inline = false;
        Option *opt = resolve_option(token, inline_value, has_inline, ancestors);
        if (!opt) throw ParseError("unknown option: " + token);

        if (opt->is_flag()) {
            opt->apply_flag(has_inline ? inline_value : std::string(), token);
            ++i;
            return;
        }
        std::string value;
        size_t consumed = 1;
        if (has_inline) {
            value = inline_value;
        } else {
            if (i + 1 >= tokens.size())
                throw ParseError("option " + token + " requires a value");
            value = tokens[i + 1];
            consumed = 2;
        }
        opt->apply_value(value, token);
        i += consumed;
    }

    void validate() const {
        for (const auto &opt : options_) {
            if (opt->is_required() && !opt->seen())
                throw ParseError("required argument missing: " + opt->pretty_label());
        }
        if (min_subcommands_ > 0 && got_.empty())
            throw ParseError("A subcommand is required");
    }

    void parse_level(const std::vector<std::string> &tokens, size_t start,
                     std::vector<App *> &ancestors) {
        size_t i = start;
        bool positional_only = false;
        App *child = nullptr;

        while (i < tokens.size()) {
            const std::string &tok = tokens[i];
            if (!positional_only && tok == "--") {
                positional_only = true;
                ++i;
                continue;
            }
            if (!positional_only && (tok == "-h" || tok == "--help")) {
                print_help();
                throw HelpRequested{};
            }
            if (!positional_only && tok.size() > 1 && tok[0] == '-') {
                parse_option(tokens, i, ancestors);
                continue;
            }
            if (!positional_only) {
                if (App *sub = find_subcommand(tok)) {
                    child = sub;
                    got_ = tok;
                    ++i;
                    break;
                }
            }
            assign_positional(tok, tok);
            ++i;
        }

        if (child) {
            ancestors.push_back(this);
            child->parse_level(tokens, i, ancestors);
            ancestors.pop_back();
        }
        validate();
        if (callback_) callback_();
    }

    std::string name_;
    std::string full_name_;
    std::string description_;
    std::vector<std::unique_ptr<Option>> options_;
    std::vector<std::unique_ptr<App>> subcommands_;
    std::function<void()> callback_;
    int min_subcommands_ = 0;
    std::string got_;
};

}  // namespace minicli
