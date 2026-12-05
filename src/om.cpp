#include "om.hpp"

#include <algorithm>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace om {

bool SendKey::operator<(const SendKey& other) const {
    return std::tie(path, receiver) < std::tie(other.path, other.receiver);
}

const char* name(Value value) {
    return value == Value::Attack ? "ATTACK" : "RETREAT";
}

const char* name(Action action) {
    switch (action) {
        case Action::Forward: return "forward";
        case Action::Flip: return "flip";
        case Action::SendAttack: return "ATTACK";
        case Action::SendRetreat: return "RETREAT";
        case Action::Omit: return "omit";
    }
    throw std::logic_error("unknown send action");
}

namespace {

// Each inbox stores the effective value of every expected message to one process.
using Inbox = std::map<Path, Value>;

bool contains(const Path& path, ProcessId process) {
    return std::find(path.begin(), path.end(), process) != path.end();
}

bool valid_id(const ProtocolRules& rules, ProcessId process) {
    return process >= 0 && process < rules.n;
}

void validate(const Scenario& scenario) {
    const auto& rules = scenario.rules;
    if (rules.n < 2) {
        throw std::invalid_argument("n must be at least 2");
    }
    if (rules.m < 0 || rules.m >= rules.n) {
        throw std::invalid_argument("m must satisfy 0 <= m < n");
    }
    if (rules.m > rules.n - 2) {
        throw std::invalid_argument("m must be at most n - 2 to leave a distinct receiver in every round");
    }
    if (!valid_id(rules, rules.commander)) {
        throw std::invalid_argument("commander ID is outside 0 through n - 1");
    }
    for (const auto process : scenario.byzantine) {
        if (!valid_id(rules, process)) {
            throw std::invalid_argument("Byzantine ID is outside 0 through n - 1");
        }
    }
    if (!scenario.allow_excess_faults && scenario.byzantine.size() > static_cast<std::size_t>(rules.m)) {
        throw std::invalid_argument("number of Byzantine processes exceeds m (use --allow-excess-faults for exploratory runs)");
    }
    for (const auto& entry : scenario.faults) {
        const auto& key = entry.first;
        if (key.path.empty() || key.path.front() != rules.commander ||
            key.path.size() > static_cast<std::size_t>(rules.m + 1)) {
            throw std::invalid_argument("fault path must start with the commander and have length 1 through m + 1");
        }
        std::set<ProcessId> seen;
        for (const auto process : key.path) {
            if (!valid_id(rules, process) || !seen.insert(process).second) {
                throw std::invalid_argument("fault path IDs must be distinct and inside 0 through n - 1");
            }
        }
        if (!valid_id(rules, key.receiver) || seen.count(key.receiver) != 0) {
            throw std::invalid_argument("fault receiver must be inside 0 through n - 1 and outside the path");
        }
        if (scenario.byzantine.count(key.path.back()) == 0) {
            throw std::invalid_argument("fault rule's immediate sender must be Byzantine");
        }
    }
}

std::uint64_t expected_attempts(const ProtocolRules& rules) {
    const auto limit = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t round_attempts = 1;
    std::uint64_t total = 0;
    for (int round = 1; round <= rules.m + 1; ++round) {
        const auto choices = static_cast<std::uint64_t>(rules.n - round);
        if (round_attempts > (limit - total) / choices) {
            throw std::invalid_argument("logical-message count exceeds the 64-bit trace counter");
        }
        round_attempts *= choices;
        total += round_attempts;
    }
    return total;
}

std::optional<Value> deliver(Action action, Value value) {
    switch (action) {
        case Action::Forward: return value;
        case Action::Flip: return value == Value::Attack ? Value::Retreat : Value::Attack;
        case Action::SendAttack: return Value::Attack;
        case Action::SendRetreat: return Value::Retreat;
        case Action::Omit: return std::nullopt;
    }
    throw std::logic_error("unknown send action");
}

template <typename Ids>
void write_ids(std::ostream& trace, const Ids& ids) {
    trace << '[';
    const char* separator = "";
    for (const auto id : ids) {
        trace << separator << id;
        separator = ",";
    }
    trace << ']';
}

const char* json_bool(bool value) {
    return value ? "true" : "false";
}

void write_metadata(std::ostream& trace, const Scenario& scenario) {
    const auto& rules = scenario.rules;
    const bool theorem_applies = rules.n >= 3LL * rules.m + 1 &&
                                 scenario.byzantine.size() <= static_cast<std::size_t>(rules.m);
    trace << "{\"type\":\"metadata\",\"schema_version\":1"
          << ",\"n\":" << rules.n << ",\"m\":" << rules.m
          << ",\"commander\":" << rules.commander
          << ",\"input\":\"" << name(scenario.commander_input)
          << "\",\"default\":\"" << name(rules.default_value)
          << "\",\"tie\":\"" << name(rules.tie_value)
          << "\",\"allow_excess_faults\":" << json_bool(scenario.allow_excess_faults)
          << ",\"theorem_applies\":" << json_bool(theorem_applies)
          << ",\"byzantine\":";
    write_ids(trace, scenario.byzantine);
    trace << ",\"faults\":[";
    const char* separator = "";
    for (const auto& [key, action] : scenario.faults) {
        trace << separator << "{\"path\":";
        write_ids(trace, key.path);
        trace << ",\"receiver\":" << key.receiver << ",\"action\":\"" << name(action) << "\"}";
        separator = ",";
    }
    trace << "]}\n";
}

void write_send(std::ostream& trace, const SendKey& key, int round, int depth,
                std::uint64_t sequence, Action action, std::optional<Value> delivered) {
    trace << "{\"type\":\"send\",\"sequence\":" << sequence << ",\"round\":" << round
          << ",\"remaining_depth\":" << depth << ",\"path\":";
    write_ids(trace, key.path);
    trace << ",\"sender\":" << key.path.back() << ",\"receiver\":" << key.receiver
          << ",\"action\":\"" << name(action) << "\",\"delivered_value\":";
    if (delivered) {
        trace << '"' << name(*delivered) << '"';
    } else {
        trace << "null";
    }
    trace << ",\"default_substituted\":" << json_bool(!delivered.has_value()) << "}\n";
}

void print_send(std::ostream& output, const SendKey& key, std::optional<Value> delivered) {
    output << "send round=" << key.path.size() << " sender=" << key.path.back()
           << " receiver=" << key.receiver << " value=" << (delivered ? name(*delivered) : "OMITTED");
    if (key.path.size() > 1) {
        output << " path=";
        write_ids(output, key.path);
    }
    output << '\n';
}

void write_decision(std::ostream& trace, const Decision& decision) {
    trace << "{\"type\":\"decision\",\"lieutenant\":" << decision.lieutenant
          << ",\"value\":\"" << name(decision.value) << "\",\"majority_inputs\":[";
    const char* separator = "";
    for (const auto& vote : decision.majority_inputs) {
        trace << separator << "{\"source\":" << vote.source << ",\"value\":\"" << name(vote.value) << "\"}";
        separator = ",";
    }
    trace << "]}\n";
}

void write_summary(std::ostream& trace, const Summary& summary) {
    trace << "{\"type\":\"summary\",\"attempted\":" << summary.attempted
          << ",\"delivered\":" << summary.delivered << ",\"omitted\":" << summary.omitted
          << ",\"expected_attempted\":" << summary.expected_attempted
          << ",\"ic1\":" << json_bool(summary.ic1)
          << ",\"ic2\":" << (summary.ic2 ? json_bool(*summary.ic2) : "null") << "}\n";
}

// Only the controller sees the scenario and all inboxes. The send payload for a
// forwarder comes from its own receipt at the preceding path.
void send_to_recipients(const Scenario& scenario, const Path& path, int round,
                        std::vector<Inbox>& inboxes, std::ostream& trace,
                        std::ostream& output, Summary& summary) {
    const auto& rules = scenario.rules;
    const Path parent(path.begin(), path.end() - 1);
    const Value value = parent.empty() ? scenario.commander_input : inboxes.at(path.back()).at(parent);

    for (ProcessId receiver = 0; receiver < rules.n; ++receiver) {
        if (contains(path, receiver)) {
            continue;
        }
        const SendKey key{path, receiver};
        const auto fault = scenario.faults.find(key);
        const Action action = fault == scenario.faults.end() ? Action::Forward : fault->second;
        const auto delivered = deliver(action, value);
        inboxes.at(receiver).emplace(path, delivered.value_or(rules.default_value));

        ++summary.attempted;
        if (delivered) {
            ++summary.delivered;
        } else {
            ++summary.omitted;
        }
        print_send(output, key, delivered);
        write_send(trace, key, round, rules.m + 1 - round, summary.attempted, action, delivered);
    }
}

void send_round(const Scenario& scenario, Path& path, int round,
                std::vector<Inbox>& inboxes, std::ostream& trace,
                std::ostream& output, Summary& summary) {
    if (path.size() == static_cast<std::size_t>(round)) {
        send_to_recipients(scenario, path, round, inboxes, trace, output, summary);
        return;
    }

    for (ProcessId forwarder = 0; forwarder < scenario.rules.n; ++forwarder) {
        if (!contains(path, forwarder)) {
            path.push_back(forwarder);
            send_round(scenario, path, round, inboxes, trace, output, summary);
            path.pop_back();
        }
    }
}

// Local recursion uses one inbox at every depth. A child contributes one vote
// after its own subtree is evaluated. final_inputs is supplied only at the root.
Value evaluate(const ProtocolRules& rules, const Inbox& inbox, ProcessId receiver,
               Path& path, int depth, std::vector<Vote>* final_inputs) {
    const Value direct = inbox.at(path);
    if (final_inputs) {
        final_inputs->push_back({path.back(), direct});
    }
    if (depth == 0) {
        return direct;
    }

    int attacks = direct == Value::Attack ? 1 : 0;
    int retreats = 1 - attacks;
    for (ProcessId forwarder = 0; forwarder < rules.n; ++forwarder) {
        if (forwarder == receiver || contains(path, forwarder)) {
            continue;
        }
        path.push_back(forwarder);
        const Value vote = evaluate(rules, inbox, receiver, path, depth - 1, nullptr);
        path.pop_back();
        if (final_inputs) {
            final_inputs->push_back({forwarder, vote});
        }
        if (vote == Value::Attack) {
            ++attacks;
        } else {
            ++retreats;
        }
    }

    if (attacks == retreats) {
        return rules.tie_value;
    }
    return attacks > retreats ? Value::Attack : Value::Retreat;
}

}  // namespace

Summary simulate(const Scenario& scenario, std::ostream& trace, std::ostream& output) {
    validate(scenario);
    const auto& rules = scenario.rules;
    Summary summary;
    summary.expected_attempted = expected_attempts(rules);
    std::vector<Inbox> inboxes(rules.n);
    Path root{rules.commander};
    write_metadata(trace, scenario);

    // Every lookup in round r uses a parent path of length r - 1, whose
    // messages were all delivered before this round began.
    for (int round = 1; round <= rules.m + 1; ++round) {
        const auto previous = summary.attempted;
        send_round(scenario, root, round, inboxes, trace, output, summary);
        if (rules.m > 0) {
            output << "round=" << round << " attempted=" << summary.attempted - previous << '\n';
        }
    }
    if (summary.attempted != summary.expected_attempted) {
        throw std::logic_error("simulated send total differs from the expected logical-message count");
    }

    for (ProcessId process = 0; process < rules.n; ++process) {
        if (process == rules.commander || scenario.byzantine.count(process) != 0) {
            continue;
        }
        std::vector<Vote> inputs;
        const Value value = evaluate(rules, inboxes.at(process), process, root, rules.m, &inputs);
        summary.decisions.push_back({process, value, std::move(inputs)});
        write_decision(trace, summary.decisions.back());
    }

    const auto all_decided = [&summary](Value value) {
        return std::all_of(summary.decisions.begin(), summary.decisions.end(),
                           [value](const Decision& decision) { return decision.value == value; });
    };
    if (!summary.decisions.empty()) {
        summary.ic1 = all_decided(summary.decisions.front().value);
    }
    if (scenario.byzantine.count(rules.commander) == 0) {
        summary.ic2 = all_decided(scenario.commander_input);
    }
    write_summary(trace, summary);
    return summary;
}

}  // namespace om
