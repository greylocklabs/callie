<img src="https://raw.githubusercontent.com/greylocklabs/callie/main/assets/logo.svg"
     width="48" height="48" alt="Callie logo" />

# callie

> the missing linux calendar 📆

---

Callie is an elegant and easy-to-use calendar program for Linux. I started it in the fall of 2026 because I was a
[Morgen](https://www.morgen.so) user that got tired of paying a subscription fee and having
AI features pushed on me. Though I decided to leave
and build my own, I want to thank the Morgen team
for teaching me that Linux calendars don't have to stink!

## Installation

On Fedora 44 or later, Debian 13 (trixie) or later, Ubuntu 26.04 or later, Arch Linux and systems
like it, such as CachyOS, or Manjaro, on x86_64:

```sh
curl -fsSL https://callieapp.org/install.sh | sh
```

It finds the latest [GitHub release](https://github.com/greylocklabs/callie/releases), checks the
package against the checksum GitHub records for it, and installs it with `dnf`, `apt` or `pacman`. On any
other system it stops before changing anything. Run again, it updates Callie, or says it is up to
date. `sh -s -- --dry-run` shows what it would do, `--version 0.2.1` installs that version, older
ones included, and `--force` installs it again. It also adds the
[Greylock Labs repository](https://packages.greylocklabs.org), which carries Callie and Jot, so
later updates come with `dnf upgrade`, `apt upgrade` or `pacman -Syu`.

To add the repository yourself instead, on Fedora:

```sh
sudo curl -fsSLo /etc/yum.repos.d/greylocklabs.repo https://packages.greylocklabs.org/rpm/greylocklabs.repo
sudo dnf install callie
```

And on Debian:

```sh
sudo curl -fsSLo /usr/share/keyrings/greylocklabs.asc https://packages.greylocklabs.org/greylocklabs.asc
sudo curl -fsSLo /etc/apt/sources.list.d/greylocklabs.sources https://packages.greylocklabs.org/deb/greylocklabs.sources
sudo apt update && sudo apt install callie
```

On Ubuntu, the same with `greylocklabs-ubuntu.sources` in place of `greylocklabs.sources`, for the
packages built against Ubuntu's own libraries.

On Arch Linux, trust the repository's key and add its section to `pacman.conf`:

```sh
curl -fsSL https://packages.greylocklabs.org/greylocklabs.asc | sudo pacman-key --add -
sudo pacman-key --lsign-key 09361156310986845012EA9E3E6A2C1FAFEEECEC
curl -fsSL https://packages.greylocklabs.org/arch/greylocklabs.conf | sudo tee -a /etc/pacman.conf
sudo pacman -Syu callie
```

On Manjaro, the same with `manjaro/greylocklabs.conf` in place of `arch/greylocklabs.conf`, for the
packages built against Manjaro's own libraries.

The packages can also be downloaded from the release and installed by hand.

Installation provides the `Callie` desktop app and a `callie` CLI for those who prefer to live in
the terminal 🖥️

FlatHub and Nix packages are planned. Elsewhere, build Callie from source as described under
[Development](#development).

## Using Callie

### The desktop app

`callie-gui` opens the view you used last (day, week, month or agenda; the week at first) with the
calendars you show, starting from the ones you show in Google Calendar. It syncs when it starts and
every five minutes, and shows what it has cached while offline. The title bar says when it last
synced, or that a sync failed; hovering it lists each account's last sync and any calendar that
failed, and the button beside it syncs now. `--sample` shows a made-up week instead, and
`--screenshot file.png` saves the window once it has rendered, then exits. `--now 2026-03-18T10:40`
stops the clock at that time and `--size 1280x840` sets the window size, so a screenshot comes out
the same every time; `--view month` takes it in another view. `--background` starts without showing
the window while Callie is set to keep running for reminders; Settings > Reminders > Start when I
log in adds an autostart entry that uses it. While Callie keeps running it has an entry in the
system tray, on desktops that show one (KDE Plasma and most others; GNOME needs the AppIndicator
extension), to open the window, sync or quit.

Connect Google accounts in Settings, under Accounts: Callie opens your browser to sign in, and the
account's calendars appear once you have. The same tab shows each account on one line, with any sync
problem under it, and its "..." button reconnects or removes it. `callie accounts add google` does the same from a terminal.

Outlook.com and Microsoft 365 accounts sign in the same way, with Connect an account, Microsoft, or
`callie accounts add microsoft`. Callie keeps a copy of their calendars under
`$XDG_DATA_HOME/callie/microsoft` and syncs them both ways through Microsoft Graph: guests get
invitations from Outlook, invitations can be answered, and events can have a Teams link where the
account has Teams. Builds name the Microsoft app they sign in as with `CALLIE_MICROSOFT_CLIENT_ID`.

Zoom connects in Settings, under Video calls, for its meetings rather than as a calendar. Once it
is, the editor's video call switch makes a Zoom meeting and puts its link in Where, on any calendar.
Several Zoom accounts can be connected, with Switch account on Zoom's sign-in page: an event's
meeting is made as the one with its calendar's account's email, or as the one chosen for other
calendars. Builds name the Zoom app they make meetings as with `CALLIE_ZOOM_CLIENT_ID`.

CalDAV accounts connect under Accounts too: pick Fastmail, iCloud or Nextcloud, or give any server's
address, then the user name and an app password, which goes in the system keyring. Callie keeps a
copy of each calendar under `$XDG_DATA_HOME/callie/caldav`, laid out like the calendars on this
computer, sends changes in the background, renamed and recolored calendars included, holds them
while the server cannot be reached, and keeps the server's version when an event changed in both
places. In Settings, the account's "..." button, Choose calendars, makes calendars on the server and
deletes them there.
`callie accounts add caldav <server> <user>` connects one from a terminal, asking for the password.

Calendars can also live on this computer alone: add one in Settings, under Calendars, or with
`callie calendars new "Book club"`. Each is a folder of `.ics` files under
`$XDG_DATA_HOME/callie/calendars`, one file per event, the same layout khal and vdirsyncer use, so
other apps can read them and a folder put there by hand shows up as a calendar. Removing one moves
its folder to the trash.

Open an `.ics` file with Callie, drop one on its window, or pick one in Settings, under Calendars, to
add its events to any calendar you can change, CalDAV and Google ones included, or to a new one on
this computer named after the file. Adding the same file again updates its events rather than
repeating them. Any calendar, or one event, can be saved as an `.ics` file too, from the calendar's
menu in the sidebar or the event's details.

Subscribe to a calendar others publish as a link, such as holidays or a team's schedule, in
Settings, under Calendars, or by opening a `webcal://` link. Callie keeps a read-only copy under
`$XDG_DATA_HOME/callie/subscriptions` and fetches it again every hour, skipping the download when
the calendar has not changed.

Pick a theme in Settings, under Theme: Callie, Callie Light, Paper, Minimal, Minimal Dark,
Tomorrow or Tomorrow Night. Customize colors copies the theme into
`$XDG_CONFIG_HOME/callie/themes` and edits that copy; built-in themes are never changed. Theme files
can be imported and exported there too, and Callie remembers the choice. Importing a base16 scheme,
a `.yaml` file, makes a Callie theme from its colors.

`--theme`, given a built-in theme's name or the path to a theme file, overrides that choice for
one run, as does the `CALLIE_THEME` environment variable. A theme loaded from a file updates the
running app as soon as you save it.

Preferences live in `$XDG_CONFIG_HOME/callie/settings.ini`, which can be copied or synced to another
computer as it is. What belongs to this computer goes in `local.ini` beside it: hidden calendars,
the names and colors you gave calendars and accounts, folded accounts, the calendar new events go
into, connected Zoom accounts, the last view shown, and the last version run. Signed-in accounts
are in `accounts.json`, and their sign-ins in the system keyring.
[docs/SETTINGS.md](docs/SETTINGS.md) lists every key, its values and its default.

### The `callie` CLI

```sh
callie                                   # upcoming events, same as `callie agenda`
callie agenda --days 3                   # reads the cache; run `callie sync` to refresh it
callie agenda --sample                   # a made-up week, for trying things out
callie agenda --json                     # for scripts; each event's id is what edit and others take
callie next                              # the event on now, or the next, for a status bar; --json
callie search dentist                    # events with every word, a year either side
callie invites                           # invitations waiting for an answer
callie contacts priya                    # people to invite, from guests and Google contacts
callie add "Lunch with Alex fri 12-1pm"  # --calendar picks one by name
callie edit <id> --start "friday 3pm"    # also --end, --title, --where, --notes, --all-day,
                                         # --repeat, --guests, --optional, --video, --calendar,
                                         # --remind 10m,1h, --zone Europe/Berlin;
                                         # --scope all for a series
callie respond <id> yes                  # or maybe, no
callie delete <id>                       # --scope all deletes a whole series
callie duplicate <id> --start 2026-10-12 # a copy, at the same time unless moved
callie accounts                          # connected calendar accounts
callie accounts add google               # sign in with Google in your browser
callie accounts add microsoft            # or with Microsoft, for Outlook.com and Microsoft 365
callie accounts add caldav caldav.fastmail.com me@fastmail.com # asks for an app password
callie accounts remove google you@example.com # or caldav <id>
callie calendars                         # calendars in each account, tab-separated
callie calendars new "Book club"         # a calendar on this computer; remove takes it away
callie calendars new Club --account <id> # one on a CalDAV server; remove asks before deleting it
callie import party.ics                  # its events into a calendar here; --calendar picks any
callie export Work work.ics              # a calendar as an .ics file, or to the output without one
callie subscribe webcal://example.com/holidays.ics # unsubscribe <calendar> stops it
callie calendars rename Focus "Deep work" # also hide, show, color <calendar> <#rrggbb>, reset
callie accounts rename you@example.com Work
callie settings                          # every setting; callie settings viMode true changes one
callie sync                              # fetch changes from every account
callie logs                              # log file paths; -f follows them, --open opens the folder
callie status                            # last sync and errors per calendar, keyring and setup
callie reminders                         # event reminders as notifications, until stopped
callie doctor                            # details for a bug report; --report opens a new issue
callie donate                            # support Callie on Ko-fi; --print only prints the link
callie upgrade                           # install the latest release; --dry-run shows how first
callie downgrade                         # go back to the release before; or name one: 0.2.3
callie --verbose sync                    # any command, printing progress as well as warnings
```

The packages install tab completion for bash, zsh and fish, which also completes calendar names and
event ids. In a build from source, `callie completions bash` (or zsh or fish) prints the script.

Once a day the app and the CLI ask GitHub for Callie's latest release, and say when a newer one
is out: in the app's ? menu, and in a line after a command run in a terminal. `callie settings
checkForUpdates false`, or Settings in the app, turns that off, as does setting
`CALLIE_NO_UPDATE_CHECK` in the environment.

Run on its own in a terminal, `callie` opens your calendar full screen, in the app's theme: a day, a
week, a month or the next two weeks, with the app's vi keys (`h` and `l` to move, `t` for today,
`j` and `k` between events, the leader then `d`, `w`, `m` or `a` for a view, `?` for the rest). Enter opens an event:
answer it with `y`, `m` or `n`, join its call with `o`, open its place in a map with `M` or its
page with `O`, copy its link with `c`, email its guests with `E`, save it as an .ics file with `S`, or
delete it with `x`. `n` adds an event as
`callie add` reads it, and Tab instead of Enter opens its fields to fill in the rest, from guests
and repeats to notes and a video call, `/` searches, `i` lists invitations, `c` shows or hides calendars, and `u`
takes back the last change while it is held. Guests suggests people as an address is typed, and a
`?` after an address makes that guest optional. Repeats takes a choice such as `weekly`, or a repeat
in words, as `every 2 weeks on mon wed until 2027-03-01`. A line being typed edits as in a shell, with the
arrows, Ctrl-A, Ctrl-E, Ctrl-W and Ctrl-U, and Up and Down bring back earlier ones; a search shows
what it finds as it is typed. `:` runs a command, such as `:week`, `:today` or
`:add Lunch fri 12-1pm`. `gd` or `:go friday` goes to a day, a count repeats a move, as `3l` for
three days on, Ctrl-D and Ctrl-U move half a screen, and `:agenda 30` shows thirty days. The leader
then `g`, or `:grid`, shows days and weeks as an hour grid instead of lists, with a line at the
current time; in the week's grid, `j` and `k` stay within a day and `H` and `L` go between days.
Piped, it prints the agenda as before.

While it is open, it reminds about events with desktop notifications, as the app does. For
reminders when neither is open, run `callie reminders`, for instance from a systemd user service or
your desktop's autostart. Only one of the app, the terminal calendar and `callie reminders` reminds
at a time, so none comes twice.

On a terminal, the CLI takes its colors from the app's theme: today and links in its accent, a dot in
each event's calendar color, and declined events struck through. `CALLIE_THEME` picks another
theme for one run, as it does for the app. `NO_COLOR` turns colors off, as does piping the output.

Output meant for scripts goes to stdout, and everything else to stderr. Exit codes are 0 for
success, 1 for an error, and 2 for a usage mistake.

### Logs

The app and the CLI each keep a log in `~/.local/state/callie/logs/`, `callie-gui.log` and
`callie.log`, with the three previous files beside them. Logs record what Callie did, such as syncs
and their errors, but never tokens, and no event details unless "Log debug details" is on in
Settings, under Developer. The terminal only shows warnings unless `QT_LOGGING_RULES` is set. To
report a problem, use "Report a problem" in the app's ? menu, which files it as a public GitHub issue
with no GitHub account needed and shows everything it sends first, or `callie doctor --report`, which
opens one in your browser. Both fill in the details with email addresses masked.

## Development

Callie is C++20 and Qt 6, with the interface in QML. Clone it with `git clone --recurse-submodules`,
since the release and format tooling comes from the `core/` submodule. Everyday tasks go through
`make`. Run it on its own to list every command.

```sh
make deps     # install build dependencies on Fedora or Debian (uses sudo)
make setup    # core, dev tooling, git hooks, and the first configure
make run      # build and launch the app, with logs in the terminal
```

Day to day:

| Command                                      | What it does                                          |
| -------------------------------------------- | ----------------------------------------------------- |
| `make watch`                                 | Reload QML on save, rebuild and restart on C++ edits  |
| `make cli ARGS="accounts"`                   | Run the CLI with arguments                            |
| `make logs`                                  | Follow the app's and the CLI's log files              |
| `make gallery THEME=core/themes/callie.toml` | Preview a theme; edits to the file appear immediately |
| `make screenshots`                           | Render the app and gallery for every built-in theme   |
| `make test`                                  | Run the test suite                                    |
| `make format`                                | Fix formatting                                        |
| `make check`                                 | Run everything CI runs, before you push               |

`make run` and `make watch` print the app's logs with timestamps. That includes Callie's own
`callie.auth`, `callie.accounts`, `callie.sync`, `callie.theme` and `callie.ui` categories, and
`console.log` from QML.

QML is compiled into the binary, but development builds also accept `--live-qml`, which loads it
from `src/` and reloads the window in place when a `.qml` file is saved. `make watch` uses it, so
only C++ and CMake changes rebuild and restart the app. A QML mistake is logged and the app waits
for the fix. Theme files reload on save in any build.

Development builds are Callie Devel: they keep their own settings, cache, accounts and keyring
entries under `callie-devel` folders, and run beside an installed Callie rather than handing over
to it. Connect your accounts in the development build once, separately. Packages and the `ci` and
`release` presets build plain Callie; `-DCALLIE_DEVEL=ON` turns a build into Callie Devel.

### Google accounts

Download a Desktop app OAuth client from Google Cloud, save it as `google-oauth-credentials.json`
in the repository root (it is git-ignored), then run `make configure` so CMake picks it up. Without
it the build still works. `CALLIE_GOOGLE_CLIENT_ID` and `CALLIE_GOOGLE_CLIENT_SECRET` supply a
client too: when set while CMake configures, they are built in, ahead of the JSON file, as release
packages are; when set while Callie runs, they replace the built-in client for that run.

```sh
make cli ARGS="accounts add google"
```

### Microsoft accounts

Register an app in the Microsoft Entra admin center for "Accounts in any organizational directory
and personal Microsoft accounts", as a public client with the redirect URIs `http://localhost` and
`http://127.0.0.1`, and the delegated Graph permissions `Calendars.ReadWrite`, `User.Read`,
`People.Read` and `offline_access`. It has no secret. Its application id goes in
`CALLIE_MICROSOFT_CLIENT_ID`, read the same way as Google's: built in when set while CMake
configures, or taking over for one run when set while Callie runs.

### Zoom

Create a General app, managed by the user, in the Zoom App Marketplace, from the manifest in
`packaging/zoom/manifest.json`. It allows the loopback redirect `http://127.0.0.1/`, which Zoom
matches on any port, the scopes `meeting:write:meeting` and `user:read:user`, and PKCE as a public
client, so the app has no secret. Its client id goes in `CALLIE_ZOOM_CLIENT_ID`, read the same way
as Microsoft's.

### Editors

After a first `make build`, clangd and qmlls work without extra setup: the repository ships a
`.clangd`, and the dev build writes the `.qmlls.ini` files qmlls reads.

### Without make

`make` wraps CMake presets, which packagers and IDEs can use directly:

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
cmake --workflow --preset ci   # what CI runs, with warnings as errors
```

## Support

Callie is free, with no subscription. If it makes your days easier, you can support its
development on [Ko-fi](https://ko-fi.com/sayonara_lara), or through the Sponsor button on GitHub.

## Contributing

Read [GUIDELINES.md](GUIDELINES.md) for the layout and conventions,
[CONTRIBUTING.md](CONTRIBUTING.md) for commits, comments and tests, and [DESIGN.md](DESIGN.md)
before changing how anything looks or prints. Commits follow Conventional Commits, CI must pass
before merging, and pull requests are merged by rebase.

## Roadmap

Roughly in the order it needs to happen:

### Calendar backends

- [x] Google sign-in with PKCE and a loopback redirect, tokens in the system keyring
- [x] Google Calendar API v3 sync, using sync tokens for incremental updates
- [ ] Submit the OAuth consent screen for verification (unverified apps are capped at
      100 users, and review takes weeks, so this wants starting early)
- [x] CalDAV accounts, credentials stored in the system keyring
- [x] Calendars on this computer, as vdir folders of .ics files
- [x] Subscriptions to calendar links, refreshed hourly
- [x] SQLite cache so the app works offline
- [x] Replace the placeholder sample data

### The app

- [x] Day, month and agenda views
- [x] Drag events to move or stretch them, saved to Google
- [x] Natural language quick add
- [x] Desktop notifications, with one click to join a video call
- [x] Correct handling of recurring events and cross-timezone meetings
- [x] Custom window chrome
- [x] A week grid that fits about 8 working hours

### Design

- [x] Settle the accent color: pink, see `DESIGN.md`
- [x] A component gallery for reviewing tokens and states in one place
- [x] Themes as TOML files, with live reload
- [x] A theme picker, and the built-in themes: Callie, Callie Light, Paper, Minimal, Minimal Dark,
      Tomorrow and Tomorrow Night
- [x] base16 import
- [ ] Keep close calendar colors apart, and vary their lightness by hue
- [ ] Settle the typefaces and the rest of the open questions in `DESIGN.md`
- [ ] Hand-tuned 16px and 32px icons

### Project

- [x] Tests, starting with overlap layout, accounts and sign-in
- [x] CI that builds, lints and tests on Fedora and Debian
- [ ] Publish to a Fedora COPR and a Debian repo, then submit to the official archives

### Email and domain

- [ ] Move `hello@greylocklabs.org`, the one contact address for every app, to Proton, and retire the callieapp.org mail

Copyright (c) 2026 Lara Kelley (larakelley.com). MIT License.
