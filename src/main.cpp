#include <charconv>
#include <cstddef>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

enum class Value { Attack, Retreat };

int parse_int(std::string_view text, const char* label) {
    int value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument(std::string(label) + " must be an integer");
    }
    return value;
}

Value parse_value(std::string_view text) {
    if (text == "ATTACK") {
        return Value::Attack;
    }
    if (text == "RETREAT") {
        return Value::Retreat;
    }
    throw std::invalid_argument("value must be ATTACK or RETREAT");
}

const char* name(Value value) {
    return value == Value::Attack ? "ATTACK" : "RETREAT";
}

void simulate_om0(int n, int commander, Value input) {
    std::vector<std::optional<Value>> inboxes(static_cast<std::size_t>(n));
    int attempted = 0;

    // Round 1 delivers one message to each lieutenant's inbox.
    for (int receiver = 0; receiver < n; ++receiver) {
        if (receiver == commander) {
            continue;
        }
        inboxes[receiver] = input;
        ++attempted;
        std::cout << "send round=1 sender=" << commander << " receiver=" << receiver
                  << " value=" << name(input) << '\n';
    }

    // OM(0) decides directly from the value in each lieutenant's own inbox.
    for (int lieutenant = 0; lieutenant < n; ++lieutenant) {
        if (lieutenant == commander) {
            continue;
        }
        const Value decision = inboxes[lieutenant].value();
        std::cout << "decision lieutenant=" << lieutenant << " value=" << name(decision) << '\n';
    }
    std::cout << "attempted=" << attempted << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: om_sim N COMMANDER ATTACK|RETREAT\n";
        return 1;
    }

    try {
        const int n = parse_int(argv[1], "N");
        const int commander = parse_int(argv[2], "COMMANDER");
        if (n < 2) {
            throw std::invalid_argument("N must be at least 2");
        }
        if (commander < 0 || commander >= n) {
            throw std::invalid_argument("COMMANDER must be between 0 and N - 1");
        }
        simulate_om0(n, commander, parse_value(argv[3]));
    } catch (const std::exception& error) {
        std::cerr << "om_sim: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
