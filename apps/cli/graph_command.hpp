#pragma once

#include <iosfwd>
#include <string_view>

#include "calc/session/session.hpp"
#include "graph_page.hpp"

namespace calc::cli {

// The commands for graphs (step 17; rules G1 to G5 in docs/01-requirements.md, section 3.10).
// `command` is the whole line. `home` is the user's home folder, which messages write as ~ and
// which ~ means at the start of a file name.

// ":graph Y1 Y2" draws these functions in the window, or all functions if none is named, and
// shows them in the page. ":graph Y1 as parabola.svg" also saves the picture as that file, which
// must be a new one or a picture that calc drew. Not a calculation: Ans and the history stay the
// same.
void graph_command(std::ostream& out, const session::Session& session, std::string_view command,
                   GraphPage& page, std::string_view home);

// ":window" shows the window of graphs, ":window -5 5 -3 3" changes it (x from and to, then y),
// and ":window standard" is -10 to 10 again. It is saved like a mode.
void window_command(std::ostream& out, session::Session& session, std::string_view command);

// ":open" opens the page with the last graph again, for someone who has closed it.
void open_command(std::ostream& out, GraphPage& page, std::string_view home);

}  // namespace calc::cli
