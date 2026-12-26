#include "centered.hpp"

#include <algorithm>
#include <utility>

namespace calc::stats {

bool is_linear(const Model& model, Unknowns set) {
    // The degree of each step in the numbers of the set. 2 is for all that is not linear.
    std::vector<int> degrees;
    for (const Step& step : model.steps()) {
        const int a = has_operands(step.operation) ? degrees[step.first] : 0;
        const int b = has_two_operands(step.operation) ? degrees[step.second] : 0;
        switch (step.operation) {
            case Operation::Unknown:
                degrees.push_back(contains(set, step.first) ? 1 : 0);
                break;
            case Operation::Negate:
            case Operation::Add:
            case Operation::Subtract:
                degrees.push_back(std::max(a, b));
                break;
            case Operation::Multiply:
                degrees.push_back(std::min(a + b, 2));
                break;
            case Operation::Divide:
                degrees.push_back(b > 0 ? 2 : a);
                break;
            default:
                degrees.push_back(a + b > 0 ? 2 : 0);
        }
    }
    return degrees.back() <= 1;
}

Centered::Centered(const Model& model, Unknowns linear, std::vector<double> middle)
    : middle_(std::move(middle)) {
    const std::vector<Step>& steps = model.steps();
    std::vector<int> uses(model.unknowns(), 0);
    const auto unknown_at = [&steps](std::size_t i) -> std::optional<std::size_t> {
        if (steps[i].operation != Operation::Unknown) return std::nullopt;
        return steps[i].first;
    };
    for (const Step& step : steps) {
        if (!has_operands(step.operation)) continue;
        if (const auto u = unknown_at(step.first)) ++uses[*u];
        if (!has_two_operands(step.operation)) continue;
        if (const auto u = unknown_at(step.second)) ++uses[*u];
    }

    std::vector<std::size_t> places;  // of the steps in the new model
    for (const Step& step : steps) {
        if (step.operation == Operation::Number) {
            places.push_back(model_.number(step.value));
            continue;
        }
        if (step.operation == Operation::Input) {
            places.push_back(model_.input(step.first));
            continue;
        }
        if (step.operation == Operation::Unknown) {
            places.push_back(model_.unknown(step.first));
            continue;
        }
        std::size_t a = places[step.first];
        std::size_t b = has_two_operands(step.operation) ? places[step.second] : 0;
        const bool sum = step.operation == Operation::Add || step.operation == Operation::Subtract;
        const bool product =
            step.operation == Operation::Multiply || step.operation == Operation::Divide;
        for (const bool first : {true, false}) {
            if (!sum && !product) break;
            const auto u = unknown_at(first ? step.first : step.second);
            if (!u || uses[*u] != 1) continue;
            std::size_t& other = first ? b : a;
            if (!has_input(other)) continue;
            if (product) {
                const std::optional<Growth> growth = growth_of(other);
                if (!growth) continue;
                other = growth->step;
                ways_.push_back({*u,
                                 step.operation == Operation::Multiply ? Operation::Divide
                                                                       : Operation::Multiply,
                                 growth->in_middle});
            } else if (!contains(linear, *u)) {
                const std::size_t there = in_middle(other);
                other = model_.add(Operation::Subtract, other, there);
                offsets_.push_back({*u, other, step.operation == Operation::Add ? -1.0 : 1.0});
                ways_.push_back(
                    {*u, step.operation == Operation::Add ? Operation::Subtract : Operation::Add,
                     there});
            }
            break;
        }
        places.push_back(model_.add(step.operation, a, b));
    }
}

std::optional<Centered::Growth> Centered::growth_of(std::size_t step) {
    const Step growth = model_.steps()[step];  // a copy, because adding steps can move them
    const auto left_out = [this](std::size_t exponent) {
        return model_.add(Operation::Subtract, exponent, in_middle(exponent));
    };
    if (growth.operation == Operation::Exp) {
        const std::size_t there = in_middle(step);
        return Growth{model_.add(Operation::Exp, left_out(growth.first)), there};
    }
    if (growth.operation != Operation::Power) return std::nullopt;
    const std::size_t there = in_middle(step);
    if (!has_input(growth.first)) {
        return Growth{model_.add(Operation::Power, growth.first, left_out(growth.second)), there};
    }
    const Step base = model_.steps()[growth.first];
    if (has_input(growth.second) || base.operation != Operation::Input ||
        middle_[base.first] <= 0) {
        return std::nullopt;
    }
    const std::size_t ratio = model_.add(Operation::Divide, growth.first, in_middle(growth.first));
    return Growth{model_.add(Operation::Power, ratio, growth.second), there};
}

std::size_t Centered::in_middle(std::size_t step) {
    const auto known = in_middle_.find(step);
    if (known != in_middle_.end()) return known->second;
    const Step here = model_.steps()[step];
    std::size_t there = step;
    if (here.operation == Operation::Input) {
        there = model_.number(middle_[here.first]);
    } else if (has_operands(here.operation)) {
        const std::size_t a = in_middle(here.first);
        const std::size_t b = has_two_operands(here.operation) ? in_middle(here.second) : 0;
        if (a != here.first || (has_two_operands(here.operation) && b != here.second)) {
            there = model_.add(here.operation, a, b);
        }
    }
    in_middle_.emplace(step, there);
    return there;
}

std::vector<Wide> Centered::restored(const std::vector<Wide>& found) const {
    std::vector<std::vector<double>> inputs;
    for (const double value : middle_) inputs.push_back({value});
    Evaluation<Wide> evaluation(model_, inputs, 1);
    evaluation.calculate(found, 0);
    std::vector<Wide> result = found;
    for (const auto& [unknown, operation, step] : ways_) {
        const Wide value = evaluation.values(step).front();
        Wide& number = result[unknown];
        const bool factor = operation == Operation::Multiply || operation == Operation::Divide;
        if (factor && number.high == 0) continue;  // also if the value is too large for a double
        switch (operation) {
            case Operation::Add:
                number = number + value;
                break;
            case Operation::Subtract:
                number = number - value;
                break;
            case Operation::Multiply:
                number = number * value;
                break;
            default:
                number = number / value;
        }
    }
    return result;
}

}  // namespace calc::stats
