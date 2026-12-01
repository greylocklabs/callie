# Settings file format

Callie keeps its settings in two INI files in `~/.config/callie/` (`$XDG_CONFIG_HOME/callie/`, or
`callie-devel/` for a development build):

- `settings.ini` holds your choices. It names nothing about this computer's accounts, so it can be
  copied to another computer, or kept with your dotfiles, as it is.
- `local.ini` holds what names this computer's accounts and calendars, and what Callie only records
  about what it last did. Keys marked **local.ini** below live there.

Settings, the app's own Settings dialog, and `callie settings` all change these files, and Callie
picks up an edit made while it runs. `:settings` in the terminal calendar opens `settings.ini` in
`$VISUAL` or `$EDITOR`. A key that is missing takes its default, and a value Callie cannot read is
treated as missing.

Each section below is an INI group, as `[time]`, with its keys.

## Example

```ini
[time]
format=2
zone=Europe/Berlin

[week]
start=1
workStart=480
workEnd=1080
showWorkHours=true

[keyboard]
viMode=true
leaderKey=" "

[terminal]
view=agenda
timeGrid=true

[appearance]
theme=callie
textScale=110
```

## Keys

### [time]

| Key      | Values                                                   | Default           |
| -------- | -------------------------------------------------------- | ----------------- |
| `format` | `0` as the region writes times, `1` 24-hour, `2` 12-hour | `0`               |
| `zone`   | An IANA time zone id, as `America/New_York`              | The system's zone |

### [events]

| Key                | Values                                                                                             | Default |
| ------------------ | -------------------------------------------------------------------------------------------------- | ------- |
| `showDeclined`     | `true` or `false`: show events you declined                                                        | `true`  |
| `dimPast`          | `true` or `false`: fade events that have ended                                                     | `true`  |
| `callCard`         | `true` or `false`: the card offering to join the current or next call                              | `true`  |
| `newEventCalendar` | **local.ini.** The calendar new events went into last, by its id                                   | none    |
| `defaultCalendar`  | **local.ini.** The calendar new events start in, by its id; empty starts them in the one used last | none    |

### [week]

| Key             | Values                                                                           | Default        |
| --------------- | -------------------------------------------------------------------------------- | -------------- |
| `start`         | The first day of the week, `1` (Monday) to `7` (Sunday), or `0` for the region's | `0`            |
| `hideWeekends`  | `true` or `false`: leave the region's weekend out of the week and month          | `false`        |
| `numbers`       | `true` or `false`: show week numbers                                             | `false`        |
| `widenToday`    | `true` or `false`: give today more room in the week                              | `false`        |
| `workStart`     | Working hours' start, in minutes past midnight                                   | `540` (9:00)   |
| `workEnd`       | Working hours' end, in minutes past midnight, at least 30 after the start        | `1020` (17:00) |
| `showWorkHours` | `true` or `false`: shade the hours outside working hours                         | `false`        |

### [view]

| Key       | Values                                                                 | Default |
| --------- | ---------------------------------------------------------------------- | ------- |
| `current` | **local.ini.** The view last shown: `day`, `week`, `month` or `agenda` | `week`  |

### [terminal]

| Key        | Values                                                                      | Default |
| ---------- | --------------------------------------------------------------------------- | ------- |
| `view`     | The view the terminal calendar opens on: `day`, `week`, `month` or `agenda` | `day`   |
| `timeGrid` | `true` or `false`: show a day and a week as an hour grid, not lists         | `false` |

### [keyboard]

| Key             | Values                                                                           | Default |
| --------------- | -------------------------------------------------------------------------------- | ------- |
| `viMode`        | `true` or `false`: move around and act with single keys                          | `false` |
| `leaderKey`     | The key that starts a command: `,`, `:` or a space, written `" "`                | `,`     |
| `leaderTimeout` | How long the leader waits for the next key, in milliseconds; `0` waits until Esc | `5000`  |

### [appearance]

| Key         | Values                                                                                              | Default           |
| ----------- | --------------------------------------------------------------------------------------------------- | ----------------- |
| `theme`     | A built-in theme's id, or a theme file's path; one in Callie's folder can be written relative to it | the default theme |
| `textScale` | Text size on top of the desktop's, in percent: `90`, `100`, `110`, `125` or `150`                   | `100`             |

### [places]

| Key                  | Values                                                                          | Default  |
| -------------------- | ------------------------------------------------------------------------------- | -------- |
| `mapApp`             | Where places open: `system`, `google`, `osm` or `apple`                         | `system` |
| `searchPlacesOnline` | `true` or `false`: ask OpenStreetMap's Photon server for places as you type one | `true`   |

### [calls]

| Key            | Values                                                                                        | Default    |
| -------------- | --------------------------------------------------------------------------------------------- | ---------- |
| `service`      | What the video call switch makes: `calendar` for the calendar's own meeting, or `zoom`        | `calendar` |
| `zoomAccounts` | **local.ini.** The Zoom accounts connected, by email, in the order they were connected        | none       |
| `zoomDefault`  | **local.ini.** The Zoom account for an event whose calendar's account no Zoom account matches | the first  |

### [reminders]

| Key              | Values                                                                     | Default |
| ---------------- | -------------------------------------------------------------------------- | ------- |
| `notify`         | `true` or `false`: desktop notifications for reminders                     | `true`  |
| `defaultMinutes` | Minutes before an event that brings no reminders of its own; `-1` for none | `10`    |
| `keepRunning`    | `true` or `false`: closing the window leaves Callie running for reminders  | `false` |

### [calendars]

All of these are **local.ini**, as they name this computer's accounts and calendars.

| Key                 | Values                                                              | Default |
| ------------------- | ------------------------------------------------------------------- | ------- |
| `hidden`            | **local.ini.** The calendars hidden, by id                          | none    |
| `known`             | **local.ini.** The calendars seen so far, so a new one shows once   | none    |
| `collapsedAccounts` | **local.ini.** The accounts folded in the sidebar                   | none    |
| `looks`             | **local.ini.** Your own name and color for calendars, by id         | none    |
| `accountNames`      | **local.ini.** Your own names for accounts, by account              | none    |
| `accountPhotos`     | **local.ini.** Each account's profile photo, as the account gave it | none    |

### [updates]

| Key     | Values                                                                  | Default |
| ------- | ----------------------------------------------------------------------- | ------- |
| `check` | `true` or `false`: ask GitHub once a day whether a newer release is out | `true`  |

### [developer]

| Key              | Values                                                   | Default |
| ---------------- | -------------------------------------------------------- | ------- |
| `mode`           | `true` or `false`: show ids and raw data for debugging   | `false` |
| `verboseLogging` | `true` or `false`: write Callie's debug lines to the log | `false` |

### [app]

| Key               | Values                                                                               | Default |
| ----------------- | ------------------------------------------------------------------------------------ | ------- |
| `lastSeenVersion` | **local.ini.** The Callie version that last ran, so the next one can say what is new | none    |
