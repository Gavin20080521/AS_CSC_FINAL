#include "calc/stats/model.hpp"

#include <algorithm>

namespace calc::stats {

std::size_t Model::number(double value) {
    steps_.push_back({.operation = Operation::Number, .value = value});
    return steps_.size() - 1;
}

std::size_t Model::input(std::size_t k) {
    inputs_ = std::max(inputs_, k + 1);
    return only_one(Operation::Input, k);
}

std::size_t Model::unknown(std::size_t k) {
    unknowns_ = std::max(unknowns_, k + 1);
    return only_one(Operation::Unknown, k);
}

std::size_t Model::only_one(Operation operation, std::size_t k) {
    const Step wanted{.operation = operation, .first = k};
    const auto found = std::ranges::find(steps_, wanted);
    if (found != steps_.end()) return static_cast<std::size_t>(found - steps_.begin());
    steps_.push_back(wanted);
    return steps_.size() - 1;
}

std::size_t Model::add(Operation operation, std::size_t first, std::size_t second) {
    steps_.push_back({.operation = operation, .first = first, .second = second});
    return steps_.size() - 1;
}

void Model::set(std::size_t unknown, double value) {
    for (Step& step : steps_) {
        if (step.operation == Operation::Unknown && step.first == unknown) {
            step = {.operation = Operation::Number, .value = value};
        }
    }
}

}  // namespace calc::stats
