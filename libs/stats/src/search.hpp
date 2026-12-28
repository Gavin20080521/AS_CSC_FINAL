#pragma once

// Only for the files of this library.

#include <cstddef>
#include <vector>

#include "calc/stats/fit.hpp"
#include "centered.hpp"
#include "evaluation.hpp"
#include "squares.hpp"

namespace calc::stats {

// Looks for the best values of the unknown numbers from many starting values, which it takes from
// the samples: nobody has to give any.
class Search {
  public:
    // `offsets` are those of the model (centered.hpp).
    Search(const Model& model, const Samples& samples,
           const std::vector<Centered::Offset>& offsets);

    // The best places that were found, the best first. None if the formula has no value for a
    // sample, wherever it was tried.
    std::vector<Squares::Improved> best();

  private:
    // A starting value for one of the numbers
    struct Candidate {
        enum class Kind {
            Value,
            // For the h of x - h: `number` is 0 for the h at the lowest x of the samples, and 1 for
            // the one at the highest.
            Place,
            Shift  // for the c of sin(b x + c): how far it moves the wave, in radians
        };
        Kind kind = Kind::Value;
        double number = 0;
    };
    // A number inside a sin, cos or tan, and the step that is the angle there
    struct Inside {
        std::size_t unknown = 0;
        std::size_t angle = 0;
        // For the b of sin(b x): how far the samples are from x = 0, in lengths of their range. The
        // angles there change so many times faster with b than the turn does.
        double distance = 1;
        bool is_tangent = false;
    };

    void find_waves(const Model& model);
    // How far a wave gets from one end of the samples to the other, in radians, and that of the
    // fastest wave that the samples can show: half a turn from each to the next.
    double turn(const Inside& wave, const std::vector<double>& unknowns);
    double most_turn() const;
    // For a value of the b of sin(b x + c), that way. Near it, values are like turn^power.
    struct Rate {
        double turn = 0;
        double value = 0;
        double power = 1;
    };
    std::vector<Rate> rates(const Inside& wave);
    std::vector<Rate> strongest(const std::vector<Rate>& rates, const Inside& wave, double step);
    std::vector<Rate> placed(const std::vector<Rate>& rates, const Inside& wave, double step);
    void find_candidates();
    struct Sizes {
        std::vector<double> values{};
        double best = 0;  // of the values
    };
    Sizes sizes(std::size_t j, std::vector<Candidate> chosen);
    std::vector<Candidate> places(const Centered::Offset& offset);
    std::vector<double> start(const std::vector<Candidate>& chosen);
    std::vector<std::vector<double>> starts_for_one();
    std::vector<std::vector<double>> starts_for_many();
    std::vector<double> bottom(std::vector<double> before, std::vector<double> after);

    Samples samples_;
    std::vector<Centered::Offset> offsets_;
    Squares squares_;
    std::size_t ends_count_ = 0;
    Evaluation<double> ends_;     // for the samples with the lowest and the highest of each input
    Squares few_;                 // for some of the samples
    std::vector<Inside> waves_;   // the b of sin(b x + c)
    std::vector<Inside> phases_;  // the c
    std::vector<std::vector<Candidate>> candidates_;  // for each of the others
};

}  // namespace calc::stats
