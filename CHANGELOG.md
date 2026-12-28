# Changelog

What changed in each version of Callie, for the people using it. Notes collect under Unreleased
as changes land, and `make release` dates them; see [RELEASING.md](RELEASING.md).

## Unreleased

### Fixed

- Moving an event the calendar refuses says why beside it, and the next move is no longer cut
  short with a garbled note.

## 0.7.18 - 2026-12-26

### Fixed

- The packages no longer depend on the one Qt version they were built with, so a distribution's Qt
  update, such as Fedora 45's move to Qt 6.12, no longer holds them back or leaves them unable to
  run.

## 0.7.17 - 2026-12-22

### Fixed

- A repeat typed in words on another day, such as "Monthly on the 26th" for an event on the 21st,
  moves the event to the next such day instead of failing. The terminal calendar and
  `callie edit --repeat` say where it moved, and read "the 26th" and "Yearly on December 21" too.

## 0.7.16 - 2026-12-20

### Changed

- A sync round in which nothing changed on the server no longer downloads every event again,
  rewrites the local copies or reloads the models.

### Fixed

- A change sent to a slow server waits for its first send to land instead of racing a second copy
  of itself, and a write that lands late is no longer reported as a change made elsewhere.
- A CalDAV sync started right after a change no longer runs a second one half a second later.

## 0.7.15 - 2026-12-19

### Changed

- The arrows on the previous and next buttons and beside each account's calendars come to a clean
  point, as Jot's do.
- Plain buttons stand on a deeper edge, as tall as the primary ones look, and a second click on a
  dropdown or a date closes it.
- Closing the theme colors with the X or Escape goes back to Settings, as Done does.

## 0.7.14 - 2026-12-11

### New

- Take a call's link in the terminal editor and edit --video

### Fixed

- Show event editor times on the clock settings chose
- Take only a known call's link for the call
- Shorten key help labels to fit 80 columns
- Import invitations to google as copies without their people
- Copy an import without its people only when google says why

## 0.7.13 - 2026-12-08

### Added

- The terminal calendar's Guests field suggests people from your contacts and the guests of your
  events as an address is typed, as the app does.
- A `?` after an address in the terminal calendar's Guests field makes that guest optional.
- With developer mode on, the terminal calendar's event details show the event's ids, and `J`
  copies it as JSON, as the app does.
- In the terminal calendar's event details, `E` emails the guests and `S` saves the event as an
  .ics file, as the app's buttons do.
- The terminal calendar's Repeats field, and `callie edit --repeat`, take a repeat in words, such
  as "every 2 weeks on mon wed until 2027-03-01", as the app's custom repeat does. An event's details
  in the terminal say how it repeats.

### Changed

- The terminal calendar shows its keys on a line of their own, ruled off above the status line, so
  messages and errors are no longer cut short.

### Fixed

- Changing a repeating event in the terminal calendar asks whether to change this event, this and
  the following ones, or all of them, as the app does, rather than changing only the one chosen.
- Log lines and warnings no longer draw over the terminal calendar while it is open; they still go
  to the log file, which `callie logs -f` follows.

## 0.7.12 - 2026-12-03

### Added

- The terminal calendar shows what is new on its first open after an upgrade, as the app does, and
  whichever opens first shows it once. The leader then `?`, or `:release-notes`, opens every
  release's notes in the browser.
- `:` in the terminal calendar shows a menu of its commands just above the line, each with what it
  takes and does. Typing narrows it, Tab takes the best match, and Up and Down choose. Tab in `?`
  lists the commands too.

### Changed

- The terminal calendar's grid switch says "Grid view" and "List view", and `?` and the `:` menu
  name it the same way.

### Fixed

- The terminal calendar's `?` keys list lines up its descriptions after the longest key, with no
  divider between its columns, and its popups no longer pick up stray line ends from the view
  under them.
- Moving through the terminal calendar's lists no longer shifts or squeezes the selected event's
  title to show its place: what does not fit is cut off with "...", the same in every row.

## 0.7.11 - 2026-12-02

### Added

- Shift+Tab in the terminal calendar goes back through the views, as Tab goes forward.

## 0.7.10 - 2026-12-02

### Added

- Callie is packaged for Manjaro: a build of its own, `callie-manjaro-*.pkg.tar.zst`, as Manjaro
  holds Arch's libraries back and Arch's package may not run there. The install script takes it
  and Manjaro's section of the Greylock Labs pacman repository, and `callie upgrade` updates it.

## 0.7.9 - 2026-12-01

### Added

- `n` in the terminal calendar opens a box over the calendar for the new event's line, wrapping as
  it grows, with the title, day, time, place and calendar Callie reads from it as you type. Enter
  makes it and lists its fields; `:add` still makes one straight away.
- Typing an event's place in the terminal calendar offers places just above it, as vim offers words: your
  own events' places first, then OpenStreetMap's once three letters are typed, when Settings allows
  it. Tab or Ctrl+N goes down them, Shift+Tab or Ctrl+P back up, Enter or Ctrl+Y takes one.
- The terminal calendar can open on the day, week, month or agenda: Settings, Keyboard, Terminal
  calendar, beside its hour grid switch, or `terminal/view` in `settings.ini`.
- The leader's hint in the terminal calendar lists every key it takes, invitations, sync and the
  hour grid among them, and shortens on a narrow terminal.
- Tab completes commands at the terminal calendar's `:` prompt, going round those that match, or
  through every command when nothing is typed yet.
- `:settings` in the terminal calendar closes it and opens `settings.ini` in `$VISUAL`, else
  `$EDITOR`, else vi, making the file first if there is none yet.
- `docs/SETTINGS.md` describes every key `settings.ini` and `local.ini` can hold, with its values
  and default, and Settings, Developer links to it.

### Fixed

- In the terminal calendar, moving an event to another calendar keeps its form open on the event
  where it went, rather than closing it once the move is sent.
- Searching in the terminal calendar keeps up with typing: it reads the calendars once as the
  search opens, rather than again at every key.
- Changing an event's time zone keeps its clock times as Callie shows them when Callie's time zone
  differs from the computer's, rather than as the computer's zone shows them.

## 0.7.8 - 2026-11-29

### Added

- Callie's text follows the text size the desktop sets, in GNOME or KDE, and Settings,
  Appearance has a Text size to make it larger or smaller on top, as in Jot.
- An event's reminders can be set in the editor's More options, in the terminal calendar's form
  and with `callie edit --remind 10m,1h` (or `none`, or `default`); Outlook keeps only the
  first. Its time zone can be changed in the form and with `callie edit --zone Europe/Berlin`,
  which keeps its clock times in the new zone, as the editor does.

### Fixed

- Outlook and Microsoft 365 events remind as Outlook has them set, rather than never.
- The terminal calendar's month and week keep the days' names at the top as they scroll, in a
  terminal too short to show them whole.
- `callie agenda` and `callie search` show times in the clock Settings chooses, 12 or 24 hour, as
  `callie next` and the app do, rather than always in 24 hours.

## 0.7.7 - 2026-11-27

### Added

- Reminders come without the app: the terminal calendar notifies while it is open, and
  `callie reminders` runs on its own, as from a systemd user service. Only one of them and the app
  reminds at a time, so none comes twice.
- The terminal calendar's typed lines edit as in a shell, with the arrows, Ctrl-A, Ctrl-E, Ctrl-W
  and Ctrl-U, and Up and Down bring back earlier ones. A search shows what it finds as it is typed,
  Tab completes a calendar's name, and `:` runs a command such as `:week` or `:add`.
- The terminal calendar goes to a day with `gd` or `:go`, repeats a move given a count, as `3l`,
  moves half a screen with Ctrl-D and Ctrl-U, and shows an agenda of any length with `:agenda 30`.
- The terminal calendar has a month view: the month's weeks, each day with its first events and
  how many more it has, opened with the leader then m, as in the app, or `:month`.
- The terminal calendar can show days and weeks as an hour grid, with each event at its time and a
  line at the current time, switched with the leader then g or `:grid` and kept in Settings. In
  the week's grid, j and k stay within a day, and H and L go to the day before or after.
- In the terminal calendar, Tab on a new event's line adds it and opens its fields, which now take
  its repeat, guests, video call and notes too, as well as its title, place, times and calendar.
- An event's details in the terminal calendar open its place in a map with M and its page with O,
  and copy its call's link, or its page's, with c.
- `callie next` prints the event on now, or the next, in one line for a status bar such as
  waybar, polybar or tmux, or as JSON with `--json`.

### Changed

- In the terminal calendar, deleting asks first, and deleting or answering an event that repeats
  asks whether it is for this occurrence or all of them.
- The terminal calendar and the app read their keys from one table, so what both do takes the
  same keys: the app's leader keys work in the terminal, as leader then i for invitations and
  leader then r to sync, and the terminal's help lists them all.

## 0.7.6 - 2026-11-26

### Added

- The terminal calendar can change events: `e` lists an event's title, place, times, all-day and
  calendar to change one by one, `m` moves it to a time typed, keeping its length, `y` and `p` copy
  it onto another day, and `D` duplicates it. Each change can be taken back with `u`.
- Callie has Arch Linux packages, in each release and in the Greylock Labs repository.
- The installer sets Callie up on Arch and the systems built on it, other than Manjaro.

## 0.7.5 - 2026-11-13

### Fixed

- The sync button's arrow glyph has been improved visually.

## 0.7.4 - 2026-11-12

### Changed

- `settings.ini` now holds only preferences, so it can be copied or synced to another computer as
  it is. What belongs to this computer goes in `local.ini` beside it: hidden calendars, the names
  and colors you gave calendars and accounts, folded accounts, the calendar new events go into,
  connected Zoom accounts, the last view shown and the last version run. After upgrading, those
  start fresh.
- Callie's wording lives in `translations/callie_en.ts`, where it can be changed without touching
  the code, ready for other languages to sit beside it.

## 0.7.3 - 2026-11-08

### Fixed

- Answering or changing one occurrence of a Google series that its organizer split with "this and
  following" no longer fails with "Not Found".
- Google's holiday calendars, which refuse to sync incrementally, are read in full every six hours
  instead of on every sync.

## 0.7.2 - 2026-11-07

### Fixed

- Settings' tabs line up under its title, with more room between them.

## 0.7.1 - 2026-11-07

### Changed

- Settings lists its tabs down the left and keeps one size, scrolling a tab only when the window is
  too small for it. Calendars on this computer, subscriptions and importing have a Calendars tab,
  and Zoom and the join card a Video calls tab.
- Each account takes one line in Settings, with Reconnect and Remove under its "..." button and a
  line of its own only when something needs seeing to. One Connect an account button offers Google,
  Microsoft and CalDAV.

## 0.7.0 - 2026-11-06

### Added

- Guests can be optional. Click a guest in the editor to make them optional, or required again;
  the event's details mark who is optional. `callie edit --optional` names them from the terminal.
- Events can move to another calendar, from Calendar under More options in the editor or with
  `callie edit --calendar`. A repeating event moves as a whole series. Within one Google account,
  guests keep their invitations; elsewhere, an event with guests stays where it is.
- Zoom can make the meetings for events instead of Google Meet or Teams. Connect Zoom under Video
  calls in Settings, and the video call switch makes a Zoom meeting and puts its link in Where.
  Connect several Zoom accounts, and each event's meeting is made as the one with its calendar's
  account's email, or the one chosen for other calendars.

### Fixed

- Changes made to a new event before Callie's next sync, such as renaming it or adding guests, are
  no longer lost with a sync failure.
- An event drawn over one you cannot edit, such as one on a calendar shared with you, can be
  dragged again instead of showing that it cannot move.
- A repeating all-day event on a local, subscribed, CalDAV or Microsoft calendar keeps its last
  day west of UTC, where it used to end a day early.

## 0.6.9 - 2026-11-03

### Fixed

- The box for renaming or recoloring a calendar stays inside the window, instead of running off
  the bottom when opened from a calendar low in the sidebar.

## 0.6.8 - 2026-11-03

### Fixed

- Short events next to each other in the week can be clicked and dragged by their middle again:
  their edges for changing the time no longer cover the whole event.

## 0.6.7 - 2026-11-01

### Added

- A card in the corner of the window offers to join the current or next call, from a few minutes
  before it starts until it ends, using the same link as the event's Join button. Its X hides it
  for that call only, and Settings › Reminders can turn it off.

## 0.6.6 - 2026-11-01

### Changed

- Callie Light's pink is deeper, with white text on it, so buttons and what is selected are
  easier to read.

## 0.6.5 - 2026-10-27

### Changed

- Choosing a file or folder opens your desktop's own file chooser, with its places and
  bookmarks, rather than a plain one of its own.

## 0.6.4 - 2026-10-27

### Fixed

- An event moved to another week or month, by dragging it to the edge or by changing its date,
  shows in its new place straight away. It used to vanish for several seconds, until the change
  reached the server.

## 0.6.3 - 2026-10-26

### Changed

- Short events in the week and day views are tidier: a run of them back to back, such as two
  15-minute tasks, are drawn the same size with an even gap between them, the title is centered,
  and the start time shows beside it when there is room.

## 0.6.2 - 2026-10-25

### Fixed

- An event's title, time, details, guests and notes can be selected and copied from its card:
  drag or double-click, then Ctrl+C, or right-click for Copy. Long notes show in full, and the card
  scrolls when they make it taller than the window.
- Short events back to back, such as 11:45 to 12:00 and then 12:00 to 12:15, sit one above the
  other at full width, as their times do, rather than side by side. Events only share the width
  when their times overlap.

## 0.6.1 - 2026-10-23

### Added

- Google and Microsoft events have "Open in Google Calendar" or "Open in Outlook" on their card,
  which opens the event's own page on the web, in the right Google account. Callie downloads
  Google events once more after updating, to learn their pages.

### Fixed

- The date picker's month arrows go to the next and previous month again; west of UTC, Next stayed
  put and Previous skipped a month.
- Copying or moving an event to a time you picked no longer fails on a Google calendar with
  "Missing time zone definition for start time". New events on CalDAV and local calendars keep
  this computer's time zone too, instead of floating to whoever opens them.
- A change that a calendar turned down no longer leaves the sync status failed until the next
  change; the next sync clears it.
- The video call switch in the editor says what it makes, such as "Add a Google Meet", and notes
  when Where already has a link. Join opens a call link typed in Where ahead of a meeting the
  calendar added, and knows SimplePractice, Doxy.me, Whereby, Jitsi Meet and GoTo Meeting links.

## 0.6.0 - 2026-10-19

### Added

- "Report a problem" in the ? menu files a bug or an idea as a public GitHub issue without a GitHub
  account, and shows the diagnostics it includes before you send them.
- `callie donate` opens Callie's Ko-fi page, and `--print` prints its link instead.

### Removed

- Callie's own package repository at callieapp.org, which the Greylock Labs repository replaced in
  0.5.8. If `/etc/yum.repos.d/callie.repo` or `/etc/apt/sources.list.d/callie.sources` is still
  there, remove it and run the installer again to add the Greylock Labs repository.

## 0.5.8 - 2026-10-17

### Changed

- The installer adds the Greylock Labs repository at <https://packages.greylocklabs.org>, which
  carries Callie and Jot, in place of Callie's own, and removes the old one. Machines that already
  have Callie's repository keep getting updates from it.

## 0.5.7 - 2026-10-17

### Changed

- Callie's source and releases moved to <https://github.com/greylocklabs/callie>. Updates, the
  installer and bug reports use the new address; the old one redirects there.

## 0.5.6 - 2026-10-16

### Fixed

- Themes made in Jot, with its `[editor]` section for the note editor's font and code colors,
  load without warnings; Callie keeps the section and does not use it.

## 0.5.5 - 2026-10-16

### Fixed

- Opening Callie from its tray entry brings the window to the front on Wayland, as Plasma
  asks.
- An account's photo in Settings, under Accounts, draws without errors, and an account without
  one shows its letter.

## 0.5.4 - 2026-10-16

### New

- Packages for Ubuntu 26.04 or later, built against Ubuntu's own libraries. The installer and
  `callie upgrade` pick them on Ubuntu, and Callie's apt repository has them under its own suite.

### Fixed

- The keyboard shortcuts window and the theme editor open again; they showed only the dimmed
  window behind them.
- Every dialog and popup has an X that closes it, as Escape does.

## 0.5.3 - 2026-10-15

### New

- Callie has its own signed dnf and apt repository at callieapp.org. The installer adds it, so
  later updates come with `dnf upgrade` or `apt upgrade`; run it again to add it to an existing
  install. The README shows how to add it by hand.

### Fixed

- When Google or Microsoft turns a sync request down, the log says which request it was and the
  reason the server gave, not only the status code.
- With Qt 6.12, a sign-in that Google or Microsoft turns down says why again, such as
  `invalid_grant`, rather than only "Bad Request".

## 0.5.2 - 2026-10-15

### Fixed

- `callie --help` keeps a space between each command and its description, where `unsubscribe`
  ran into its own, and `callie completions` without a shell says how to use it.
- Shell completion offers `--help` and `--version`.

## 0.5.1 - 2026-10-14

### Fixed

- On GNOME, a button layout with no window buttons, as tiling setups often use, is followed
  rather than putting minimize, maximize and close back.
- Copying a theme under a name with a line break in it no longer leaves a theme that will not
  load.
- Turning debug logging on or off while Callie is busy can no longer upset the check that keeps
  event details out of the log file.

## 0.5.0 - 2026-10-14

### New

- Outlook and Microsoft 365 accounts: connect one in Settings, under Accounts, or with
  `callie accounts add microsoft`. Calendars sync both ways, guests get invitations from Outlook,
  invitations can be answered, and events can have a Teams link where the account has Teams.
- Make and delete calendars on CalDAV servers, under the account in Settings or with
  `callie calendars new <name> --account <id>` and `callie calendars remove`. Deleting asks first.
- Save a calendar, or one event, as an `.ics` file from the calendar's menu in the sidebar or the
  event's details, or with `callie export`.

### Changed

- Importing an `.ics` file into Google keeps a changed occurrence of a repeating event in its series.

### Fixed

- The end time list says how long the event would be: it counted a quarter hour short.

## 0.4.1 - 2026-10-13

### New

- Renaming or recoloring a CalDAV calendar changes it on the server too, so other apps see it.
- Guests added to an event in a CalDAV calendar get invitations from the server. Calendars on this
  computer say in the event editor that they cannot send any.
- `.ics` files can go into CalDAV and Google calendars as well as calendars on this computer, from
  the app or with `callie import --calendar`. Settings, under Accounts, has a button to pick one,
  and the window shows a hint while one is dragged over it.

### Fixed

- Disabled buttons are flat and grey rather than a faded pink.

## 0.4.0 - 2026-10-12

### New

- CalDAV accounts: connect Fastmail, iCloud, Nextcloud or any CalDAV server in Settings, under
  Accounts, with an app password kept in the system keyring. Callie keeps a copy of each calendar so
  it works offline, sends your changes in the background, and keeps the server's version when an
  event changed in both places. `callie accounts add caldav <server> <user>` does the same in a
  terminal.
- Calendars on this computer: add one in Settings, under Accounts, or with `callie calendars new`.
  Each is a folder of `.ics` files that other apps such as khal can read, and changes made there
  show in Callie as they happen.
- Open an `.ics` file with Callie, or drop one on its window, to add its events to a calendar here;
  `callie import` does the same.
- Subscribe to calendars others publish as a link, such as holidays or a team's schedule, from
  Settings, by opening a `webcal://` link, or with `callie subscribe`. Callie fetches them again
  every hour.
- `callie sync` also syncs CalDAV accounts and subscriptions.

### Changed

- The About window keeps to the website, privacy, terms and source links; Support Callie stays in
  the ? menu.
- The event editor offers a video call only for calendars that can add one.

## 0.3.2 - 2026-10-12

### New

- The week and day views fit your working day in the window, with half an hour either side, and
  their hours grow and shrink as the window does. The time at the top stays put while you resize.
- Settings' Import button takes base16 color schemes (`.yaml`) as well as Callie themes, so a
  terminal or editor palette carries over. Colors are adjusted only where text would be hard to
  read.
- Settings picks where places open from a menu, and the time zone picker shows that it opens a list.

## 0.3.1 - 2026-10-12

### New

- Five more built-in themes, in Settings and in the terminal too:
  - Paper: warm cream paper, dark ink and a fountain-pen blue.
  - Minimal and Minimal Dark: in the manner of Google Calendar, with your desktop's font at lighter
    weights, flat buttons and no bounce.
  - Tomorrow and Tomorrow Night: the Tomorrow palette with its soft purple accent.
- Themes can set how heavy text is, with `weight-strong`, `weight-bold` and `weight-heavy` under
  `[type]`.
- Settings picks the theme, and the calendar new events start in, from a menu, so the list no
  longer grows with every calendar. Its Appearance tab is now called Theme.
- `CALLIE_THEME` picks the theme for the `callie` command and the terminal calendar too.

### Fixed

- In a light terminal, unanswered invitations and calendar dots are drawn dark enough to read.

## 0.3.0 - 2026-10-11

### New

- `callie` on its own in a terminal opens your calendar full screen, in your theme: a day, a week
  or the next two weeks, with the app's vi keys. Open an event with Enter to see its details,
  answer it with y, m or n, join its call with o or delete it with x, and take a change back with
  u. n adds an event the way `callie add` reads it, / searches, i lists invitations and c shows or
  hides calendars. Press ? for every key. Piped, or with `--json` or `--days`, `callie` lists the
  agenda as before.
- The agenda in a terminal takes its colors from your theme: today in the accent, a dot in each
  event's calendar color, and declined events struck through. Set `NO_COLOR` to turn colors off.
- `callie upgrade` installs the newest release, and `callie downgrade` goes back to an earlier
  one, with dnf or apt after checking the download.
- Callie says when a newer release is out: once a day after a command in a terminal, and as
  "Update to Callie X" in the ? menu. Turn it off in Settings, with
  `callie settings checkForUpdates false`, or with `CALLIE_NO_UPDATE_CHECK`.
- Tab completion for bash, zsh and fish, for commands, options, settings, calendar names and
  events. Packages install it; `callie completions bash|zsh|fish` prints it.
- The installer says when Callie is already up to date, reinstalls with `--force`, and installs an
  earlier release with `--version`.

### Fixed

- Callie opens much faster: the window shows in under half the time, and your events right after
  it, without the stalls that made the first moments and the "What's new" window choppy. The
  first start after updating upgrades the cache in place, without syncing again.
- Join opens a call only by a web link. A call link from an invitation that pointed at a file or
  a network share is ignored, and the link in the notes is used instead, if there is one.

## 0.2.3 - 2026-10-11

### New

- Drag an event to the left or right edge of the week, day or month view and hold it there: the
  view moves to the days before or after, and you can drop the event there. Escape puts it back.
- Buttons in the title bar and on an event's card say what they do when you hover them, with the
  keyboard shortcut for the same thing, and the vi key too in vi mode.
- Support Callie on Ko-fi from the ? menu, the About window or callieapp.org.

### Fixed

- The map app and the choice to look places up online are kept when Callie restarts. Callie
  forgot them before, so pick your map app again once after updating.
- An occurrence of a repeating event that was already changed on its own, such as one moved to
  another day in Google Calendar, is edited, moved, answered and deleted on its own, without
  asking about the rest of the series. Invitations and `callie invites` list it separately.
- The title bar folds its buttons away by what actually fits, so nothing overlaps as the window
  narrows, whatever the month's name or the language.
- Dragging an event you cannot change shows a not-allowed cursor.

## 0.2.2 - 2026-10-10

### Fixed

- Callie installed from a package can connect Google accounts. The packages for 0.1.0 to 0.2.1
  were built without the sign-in client Google needs, so Settings and `callie accounts add google`
  said no client was configured.

### New

- Install with one command on Fedora 44 or later and Debian 13 or later:
  `curl -fsSL https://callieapp.org/install.sh | sh`. It checks the download and installs it with
  your package manager, and running it again updates Callie.

## 0.2.1 - 2026-10-09

Fixes and polish from using 0.2.0 every day, and a tray entry.

### New

- While Callie keeps running after its window closes, it has an entry in the system tray: click it
  to open the window, or use its menu to sync or quit. GNOME needs the AppIndicator extension to
  show it.
- Where you work each day, as set in Google Calendar (Home, Office), shows under the day's date
  in the week and day views instead of as an all-day event.

### Fixed

- Overlapping events share the width in columns, and one that starts later sits over a single
  column whose titles already show, so every event's title stays readable. Very short events no
  longer sit on top of the next one, and back-to-back events have a clearer gap.
- The custom repeat form lines up its rows, picks the unit from a menu, and fits the weekdays on
  one line.
- Place and guest suggestions appear in a card under the field instead of pushing the editor
  around. While Callie looks places up on OpenStreetMap, the card says so and keeps the last places
  in view, and Escape closes the card before the editor.
- The refresh button's arrow is drawn whole, and Settings is wide enough for every tab on one row.
- Reminder notifications show Callie's logo even when it runs from a build that is not installed.

## 0.2.0 - 2026-10-09

Callie can now change your events, not just show them, and works the way you do while offline.

### New

- Edit an event from its card: title, times, all day, repeat, place, guests, video call and
  notes. For a repeating event, choose this event, this and the following, or all of them.
- Custom repeats, such as every 2 weeks on Monday and Thursday, ending on a day or after so
  many times.
- Drag events to new times or days, stretch them longer, and drag all-day events and month
  chips. Duplicate, copy and paste events.
- Every change shows at once, can be undone with the toast or Ctrl+Z, and waits to be sent
  while you are offline.
- Places suggest themselves as you type, from your own events and OpenStreetMap, and open in
  the map app of your choice. Turn the online search off in Settings, under General.
- Join a Zoom, Meet, Teams or Webex call even when its link is only in the place or notes.
- Guests are suggested from your events and your Google contacts as you type them, and each
  event lists its guests and how they answered.
- An invitations tray behind the bell, where you answer for one event or the whole series.
- Search events by title, place, notes and guests, from the title bar or with Ctrl+F.
- Keyboard shortcuts for everything, with a help sheet, an optional vi mode and a leader key.
- Rename and recolor calendars and accounts from the sidebar, and choose the calendar new
  events go in.
- Callie lists every calendar on your Google accounts, starting with the ones Google shows;
  turn any of them on or off in the sidebar.
- Week settings: the first day, hiding weekends, week numbers, and shading for working hours.
  Callie takes the week start and clock from Google when you connect.
- Start Callie when you log in, in the background, for reminders.
- Account photos in Settings, and a Reconnect button that marks accounts needing new
  permissions.
- Developer settings: event ids, events as JSON, the data folders, debug logs, and forgetting
  an account's cache to sync it afresh.
- The `callie` command can search, list invitations, add, edit, answer, delete and duplicate
  events, change settings and calendar looks, and suggest contacts.

### Fixed

- Overlapping events cascade instead of squeezing into narrow columns, and maybe answers are
  striped.
- Delete, remove and reset buttons are red, and ask for a second click.
- Clearer refresh and "maybe" icons, and Callie's own icon on its window.
- Narrow windows fold the title bar and open the sidebar as a drawer.
- Personal Google accounts no longer log errors reading a Workspace directory they do not
  have.

## 0.1.0 - 2026-10-06

The first release: a cozy calendar for Linux that keeps up with your Google calendars.

### New

- Connect your Google accounts from the app or the `callie` command, and see every calendar you
  choose, kept in sync in the background and readable offline.
- Day, week, month and agenda views, a sidebar with a greeting, what is up next and a mini month,
  and calendars grouped by account that you can show or hide with a click.
- Create events by typing them, such as "Lunch with Alex tomorrow 12-1pm at Cafe Sol", or by
  dragging across the week.
- Answer invitations, delete events and email the other guests from an event's details, and join
  video calls in one click.
- Settings for the clock (24-hour or AM/PM), the time zone, declined and past events, and a
  roomier today.
- The Callie and Callie Light themes, and your own: customize any color, import and export themes.
- Reminders as desktop notifications, following your Google reminders or a default you choose,
  with buttons to join the call or snooze, and the option to keep Callie running after its window
  closes.
- Sync now from the title bar, with each account's last sync on hover, and "About" and "What's new"
  in the ? menu.
- Help for when things go wrong: copy debug info, open the logs, report a bug, and `callie doctor`.
