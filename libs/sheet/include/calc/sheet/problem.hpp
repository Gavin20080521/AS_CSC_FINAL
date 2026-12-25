#pragma once

#include <cstddef>
#include <string>

namespace calc::sheet {

// Why a line, or a part of one, has no result, or why a curve has no value for any x.
struct Problem {
    std::string message{};  // for the user
    // True if nothing is wrong yet: the text is only not finished, as in "2+" and "sin(", or it
    // uses a name that has no value yet.
    bool unfinished = false;
    // True if what is missing is most likely typed next, as after "2+": the message can wait until
    // the cursor has left the line.
    bool can_wait = false;
    // The part of the line that is wrong, in bytes: from `from` up to `to`. The same if there is
    // no such part.
    std::size_t from = 0;
    std::size_t to = 0;
    // What can be written there to put it right: "1000" for 1,000. Or empty.
    std::string instead{};
};

}  // namespace calc::sheet
