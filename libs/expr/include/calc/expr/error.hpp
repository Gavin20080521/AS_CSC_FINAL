#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <utility>

namespace calc::expr {

// A byte range [begin, end) in one line of input. Errors use it to point at
// the part of the input they are about.
struct Span {
    std::size_t begin = 0;
    std::size_t end = 0;
};

enum class ErrorKind {
    Syntax,        // the text is not a valid expression
    Limit,         // too long, nested too deeply, or too many operators
    OutOfRange,    // a number in the input is too large or too small for a double
    DivideByZero,  // x / 0, including 0 / 0, and 0 to a negative power
    Overflow,      // finite numbers produced a result too large for a double
    Domain,        // no real result, such as a negative number to the power 1/3, or sqrt(-1)
    Argument,      // a value that a function does not take, such as n = 2.5 in root(8, 2.5)
};

struct Error {
    ErrorKind kind;
    std::string message;  // one English sentence for the user
    Span span;            // the part of the input the message is about
};

// Every operation that can fail returns either a value or an Error (decision D3
// in docs/02-architecture.md). Calculator errors are normal results, not exceptions.
template <class T>
using Result = std::expected<T, Error>;

// Builds the error branch of a Result, e.g. `return fail(ErrorKind::Syntax, "...", span);`
inline std::unexpected<Error> fail(ErrorKind kind, std::string message, Span span) {
    return std::unexpected(Error{kind, std::move(message), span});
}

}  // namespace calc::expr
