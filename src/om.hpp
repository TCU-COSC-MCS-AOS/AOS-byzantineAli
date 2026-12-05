#ifndef OM_HPP
#define OM_HPP

#include <cstdint>
#include <iosfwd>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace om {

using ProcessId = int;
using Path = std::vector<ProcessId>;

enum class Value { Attack, Retreat };
enum class Action { Forward, Flip, SendAttack, SendRetreat, Omit };

struct SendKey {
    Path path;
    ProcessId receiver;

    bool operator<(const SendKey& other) const;
};

struct ProtocolRules {
    int n;
    int m;
    ProcessId commander;
    Value default_value = Value::Retreat;
    Value tie_value = Value::Retreat;
};

struct Scenario {
    ProtocolRules rules;
    Value commander_input;
    std::set<ProcessId> byzantine;
    std::map<SendKey, Action> faults;
    bool allow_excess_faults = false;
};

struct Vote {
    ProcessId source;
    Value value;
};

struct Decision {
    ProcessId lieutenant;
    Value value;
    std::vector<Vote> majority_inputs;
};

struct Summary {
    std::uint64_t attempted = 0;
    std::uint64_t delivered = 0;
    std::uint64_t omitted = 0;
    std::uint64_t expected_attempted = 0;
    std::vector<Decision> decisions;
    bool ic1 = true;
    std::optional<bool> ic2;
};

const char* name(Value value);
const char* name(Action action);
Summary simulate(const Scenario& scenario, std::ostream& trace, std::ostream& output);

}  // namespace om

#endif
