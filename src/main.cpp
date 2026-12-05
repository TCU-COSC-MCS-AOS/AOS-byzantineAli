#include "om.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr std::string_view usage = R"(Usage: om_sim N COMMANDER ATTACK|RETREAT [M] [options]

The process IDs are 0 through N - 1. M defaults to 0.

  --byzantine IDS        Comma-separated IDs of Byzantine processes
  --fault RULE          Repeatable PATH:RECEIVER:ACTION override
                        PATH is a comma-separated chain of sender IDs
                        ACTION is flip, omit, ATTACK, or RETREAT
  --trace FILE          JSON Lines output (trace.jsonl by default)
  --default VALUE       Value substituted for an omission (RETREAT by default)
  --tie VALUE           Value chosen on a tied vote (RETREAT by default)
  --allow-excess-faults Permit more than M Byzantine processes
  --help                Print this help

Example:
  om_sim 4 0 ATTACK 1 --byzantine 2 \
         --fault 0,2:1:omit --fault 0,2:3:flip --trace build/example.jsonl
)";

struct Options {
    om::Scenario scenario;
    fs::path trace_path;
};

int parse_int(std::string_view text, std::string_view label) {
    int value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument(std::string(label) + " requires an integer, got '" + std::string(text) + "'");
    }
    return value;
}

om::Value parse_value(std::string_view text, std::string_view label) {
    if (text == "ATTACK") {
        return om::Value::Attack;
    }
    if (text == "RETREAT") {
        return om::Value::Retreat;
    }
    throw std::invalid_argument(std::string(label) + " requires ATTACK or RETREAT");
}

om::Action parse_action(std::string_view text) {
    if (text == "flip") {
        return om::Action::Flip;
    }
    if (text == "omit") {
        return om::Action::Omit;
    }
    if (text == "ATTACK") {
        return om::Action::SendAttack;
    }
    if (text == "RETREAT") {
        return om::Action::SendRetreat;
    }
    throw std::invalid_argument("fault action must be flip, omit, ATTACK, or RETREAT");
}

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    auto position = text.find(separator);
    while (position != std::string_view::npos) {
        parts.push_back(text.substr(0, position));
        text.remove_prefix(position + 1);
        position = text.find(separator);
    }
    parts.push_back(text);
    return parts;
}

Options parse_options(int argc, char** argv) {
    const int n = parse_int(argv[1], "N");
    const int commander = parse_int(argv[2], "COMMANDER");
    const auto input = parse_value(argv[3], "commander value");
    int index = 4;
    int depth = 0;
    if (index < argc && std::string_view(argv[index]).substr(0, 2) != "--") {
        depth = parse_int(argv[index], "M");
        ++index;
    }

    const std::set<std::string_view> value_options{
        "--trace", "--byzantine", "--default", "--tie"
    };
    std::map<std::string_view, std::string_view> values;
    std::vector<std::string_view> fault_specs;
    bool allow_excess_faults = false;
    for (; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--allow-excess-faults") {
            if (allow_excess_faults) {
                throw std::invalid_argument("duplicate option --allow-excess-faults");
            }
            allow_excess_faults = true;
            continue;
        }
        if (option != "--fault" && value_options.count(option) == 0) {
            throw std::invalid_argument("unknown option '" + std::string(option) + "'");
        }
        ++index;
        if (index == argc || std::string_view(argv[index]).substr(0, 2) == "--") {
            throw std::invalid_argument("missing value for " + std::string(option));
        }
        if (option == "--fault") {
            fault_specs.emplace_back(argv[index]);
        } else if (!values.emplace(option, argv[index]).second) {
            throw std::invalid_argument("duplicate option " + std::string(option));
        }
    }

    om::ProtocolRules rules{n, depth, commander};
    if (values.count("--default") != 0) {
        rules.default_value = parse_value(values.at("--default"), "--default");
    }
    if (values.count("--tie") != 0) {
        rules.tie_value = parse_value(values.at("--tie"), "--tie");
    }
    om::Scenario scenario{rules, input, {}, {}, allow_excess_faults};
    if (values.count("--byzantine") != 0) {
        for (const auto id : split(values.at("--byzantine"), ',')) {
            if (!scenario.byzantine.insert(parse_int(id, "Byzantine ID")).second) {
                throw std::invalid_argument("duplicate Byzantine ID " + std::string(id));
            }
        }
    }

    for (const auto spec : fault_specs) {
        const auto parts = split(spec, ':');
        if (parts.size() != 3) {
            throw std::invalid_argument("fault rule requires PATH:RECEIVER:ACTION");
        }
        om::Path path;
        for (const auto id : split(parts[0], ',')) {
            path.push_back(parse_int(id, "fault path ID"));
        }
        om::SendKey key{std::move(path), parse_int(parts[1], "fault receiver")};
        if (!scenario.faults.emplace(std::move(key), parse_action(parts[2])).second) {
            throw std::invalid_argument("duplicate fault rule for the same path and receiver");
        }
    }

    auto trace_path = fs::path("trace.jsonl");
    if (values.count("--trace") != 0) {
        trace_path = std::string(values.at("--trace"));
    }
    if (!trace_path.has_filename()) {
        throw std::invalid_argument("--trace requires a file path");
    }
    return {std::move(scenario), std::move(trace_path)};
}

fs::path make_staging_directory(const fs::path& parent) {
    const auto token = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int suffix = 0; suffix < 100; ++suffix) {
        const auto candidate = parent / (".om-trace-" + std::to_string(token) + "-" + std::to_string(suffix));
        if (fs::create_directory(candidate)) {
            return candidate;
        }
    }
    throw std::runtime_error("could not reserve a temporary trace directory");
}

// Publish a complete trace on success and remove the staging files on failure.
class StagedTrace {
public:
    explicit StagedTrace(const fs::path& output)
        : directory_(make_staging_directory(output.parent_path())), file_(directory_ / "trace.jsonl") {}

    StagedTrace(const StagedTrace&) = delete;
    StagedTrace& operator=(const StagedTrace&) = delete;

    ~StagedTrace() {
        std::error_code ignored;
        fs::remove(file_, ignored);
        fs::remove(directory_, ignored);
    }

    const fs::path& file() const { return file_; }

private:
    fs::path directory_;
    fs::path file_;
};

const char* status(bool holds) {
    return holds ? "pass" : "fail";
}

void print_summary(const Options& options, const om::Summary& summary) {
    if (summary.decisions.empty()) {
        std::cout << "No loyal lieutenants\n";
    }
    for (const auto& decision : summary.decisions) {
        std::cout << "decision lieutenant=" << decision.lieutenant
                  << " value=" << om::name(decision.value) << '\n';
    }
    std::cout << "delivered=" << summary.delivered << " omitted=" << summary.omitted << '\n'
              << "IC1=" << status(summary.ic1)
              << " IC2=" << (summary.ic2 ? status(*summary.ic2) : "n/a") << '\n'
              << "trace=" << options.trace_path << '\n'
              << "attempted=" << summary.attempted << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    if (argc < 4) {
        std::cerr << usage;
        return 1;
    }

    try {
        const auto options = parse_options(argc, argv);
        const StagedTrace staged(options.trace_path);
        std::ofstream trace;
        trace.exceptions(std::ios::failbit | std::ios::badbit);
        trace.open(staged.file(), std::ios::binary);
        const auto summary = om::simulate(options.scenario, trace, std::cout);
        trace.close();
        fs::rename(staged.file(), options.trace_path);
        print_summary(options, summary);
    } catch (const std::exception& error) {
        std::cerr << "om_sim: " << error.what() << "\nRun om_sim --help for usage.\n";
        return 1;
    }
    return 0;
}
