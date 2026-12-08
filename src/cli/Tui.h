#pragma once

#include <QString>

namespace callie {
class Settings;
}

namespace greylock::cli {
class Palette;
}

namespace callie::cli {

using Palette = greylock::cli::Palette;
class TuiState;

/// While it lives, what is written to stderr goes nowhere, so nothing lands on the full-screen TUI;
/// log lines still reach the log file.
class QuietStderr
{
public:
    QuietStderr();
    ~QuietStderr();
    QuietStderr(const QuietStderr &) = delete;
    QuietStderr &operator=(const QuietStderr &) = delete;

private:
    int m_saved = -1;
};

/// Runs the TUI until it is quit, and gives the exit code.
int runTui(TuiState &state, const Settings &settings, const Palette &palette);

/// The furthest what's new can scroll, so its last row shows, in a terminal so large.
[[nodiscard]] int whatsNewLastTop(const TuiState &state, int width, int height);

/// The TUI as it draws `state`, at `width` by `height` cells, without its
/// colors; for tests.
[[nodiscard]] QString renderTui(const TuiState &state, const Settings &settings,
                                const Palette &palette, int width, int height);

} // namespace callie::cli
