#pragma once

// Win7's Run box, explorer --run, on its own in its own process: it takes no
// part in the one Explorer per session handoff, and the process ends once the
// box is closed and whatever it started is on its way
namespace RunDialog {

// Shows the box and runs the event loop, returning the exit code
int exec();

} // namespace RunDialog
