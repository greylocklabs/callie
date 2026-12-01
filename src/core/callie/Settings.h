#pragma once

#include "CalendarSource.h"
#include "Times.h"

#include <QColor>
#include <QDate>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimeZone>
#include <QUrl>
#include <QVariantMap>

namespace callie {

/// The user's preferences, kept as INI in the config directory and shared by
/// the app's views. Every setter saves at once and emits only on change.
/// settings.ini holds what could go to another computer as it is; local.ini, beside it, holds
/// what names this computer's accounts and calendars, or records what it last did.
class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(TimeFormat timeFormat READ timeFormat WRITE setTimeFormat NOTIFY timeFormatChanged)
    Q_PROPERTY(bool use24Hour READ use24Hour NOTIFY timeFormatChanged)
    Q_PROPERTY(QString timeZoneId READ timeZoneId WRITE setTimeZoneId NOTIFY timeZoneChanged)
    Q_PROPERTY(bool showDeclined READ showDeclined WRITE setShowDeclined NOTIFY showDeclinedChanged)
    /// Whether the terminal calendar shows a day and a week as an hour grid, not lists.
    Q_PROPERTY(bool terminalGrid READ terminalGrid WRITE setTerminalGrid NOTIFY terminalGridChanged)
    /// The view the terminal calendar opens on: "day", "week", "month" or "agenda". Apart from
    /// `view`, so the terminal does not follow the app.
    Q_PROPERTY(
        QString terminalView READ terminalView WRITE setTerminalView NOTIFY terminalViewChanged)
    Q_PROPERTY(bool dimPast READ dimPast WRITE setDimPast NOTIFY dimPastChanged)
    Q_PROPERTY(bool widenToday READ widenToday WRITE setWidenToday NOTIFY widenTodayChanged)
    /// The week's first day as chosen, 1 (Monday) to 7 (Sunday), or 0 to
    /// follow the region; firstDayOfWeek resolves it.
    Q_PROPERTY(int weekStart READ weekStart WRITE setWeekStart NOTIFY weekChanged)
    Q_PROPERTY(int firstDayOfWeek READ firstDayOfWeek NOTIFY weekChanged)
    /// The week and month views leave out the region's weekend.
    Q_PROPERTY(bool hideWeekends READ hideWeekends WRITE setHideWeekends NOTIFY weekChanged)
    Q_PROPERTY(bool weekNumbers READ weekNumbers WRITE setWeekNumbers NOTIFY weekChanged)
    /// Working hours, as minutes past midnight; the grid shades the rest.
    Q_PROPERTY(int workStart READ workStart WRITE setWorkStart NOTIFY workHoursChanged)
    Q_PROPERTY(int workEnd READ workEnd WRITE setWorkEnd NOTIFY workHoursChanged)
    /// Shades the hours outside working hours in the day and week views.
    Q_PROPERTY(bool showWorkHours READ showWorkHours WRITE setShowWorkHours NOTIFY workHoursChanged)
    /// Shows ids and raw data for debugging: on event cards, in the calendar
    /// menu, and the raw repeat rule in the editor.
    Q_PROPERTY(bool developerMode READ developerMode WRITE setDeveloperMode NOTIFY developerChanged)
    /// The map app places open in: "system", "google", "osm" or "apple".
    Q_PROPERTY(QString mapApp READ mapApp WRITE setMapApp NOTIFY placesChanged)
    /// Asks OpenStreetMap's Photon server for places typed in the editor.
    Q_PROPERTY(bool searchPlacesOnline READ searchPlacesOnline WRITE setSearchPlacesOnline NOTIFY
                   placesChanged)
    /// Writes Callie's debug lines to the log, as QT_LOGGING_RULES would.
    Q_PROPERTY(
        bool verboseLogging READ verboseLogging WRITE setVerboseLogging NOTIFY developerChanged)
    Q_PROPERTY(bool viMode READ viMode WRITE setViMode NOTIFY keyboardChanged)
    Q_PROPERTY(QString leaderKey READ leaderKey WRITE setLeaderKey NOTIFY keyboardChanged)
    Q_PROPERTY(int leaderTimeout READ leaderTimeout WRITE setLeaderTimeout NOTIFY keyboardChanged)
    Q_PROPERTY(QStringList hiddenCalendars READ hiddenCalendars NOTIFY hiddenCalendarsChanged)
    Q_PROPERTY(callie::Times *times READ times NOTIFY timesChanged)
    /// A built-in theme id or a theme file path; empty is the default theme.
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    /// How large Callie's text is drawn, in percent of the theme's own, on top of the desktop's
    /// text size: one of textScales().
    Q_PROPERTY(int textScale READ textScale WRITE setTextScale NOTIFY textScaleChanged)
    Q_PROPERTY(QStringList collapsedAccounts READ collapsedAccounts NOTIFY collapsedAccountsChanged)
    /// The user's own name and color for calendars, by CalendarInfo::id, as
    /// {"name", "color"}; either can be missing, which keeps the calendar's own.
    Q_PROPERTY(QVariantMap calendarLooks READ calendarLooks NOTIFY calendarLooksChanged)
    /// The user's own names for accounts, by account id.
    Q_PROPERTY(QVariantMap accountNames READ accountNames NOTIFY accountNamesChanged)
    /// Each account's profile photo, by account, as Google gave it.
    Q_PROPERTY(QVariantMap accountPhotos READ accountPhotos NOTIFY accountPhotosChanged)
    /// The calendar new events went into last, by CalendarInfo::id.
    Q_PROPERTY(QString newEventCalendar READ newEventCalendar WRITE setNewEventCalendar NOTIFY
                   newEventCalendarChanged)
    /// The calendar new events start in, by CalendarInfo::id; empty starts them
    /// in the one used last.
    Q_PROPERTY(QString defaultCalendar READ defaultCalendar WRITE setDefaultCalendar NOTIFY
                   defaultCalendarChanged)
    /// What the video call switch makes: "calendar" for the calendar's own
    /// meeting, Google Meet or Teams, or "zoom" for a Zoom meeting.
    Q_PROPERTY(QString videoCallService READ videoCallService WRITE setVideoCallService NOTIFY
                   videoCallsChanged)
    /// The Zoom accounts connected for meetings, by email, in the order they were connected.
    Q_PROPERTY(QStringList zoomAccounts READ zoomAccounts NOTIFY videoCallsChanged)
    /// The Zoom account for an event whose calendar's account no Zoom account matches.
    Q_PROPERTY(QString zoomDefault READ zoomDefault WRITE setZoomDefault NOTIFY videoCallsChanged)
    /// The Callie version that last ran, so the next one can say what is new.
    Q_PROPERTY(QString lastSeenVersion READ lastSeenVersion WRITE setLastSeenVersion NOTIFY
                   lastSeenVersionChanged)
    /// The calendar view last shown: "day", "week", "month" or "agenda".
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)
    /// Desktop notifications for event reminders.
    Q_PROPERTY(bool notify READ notify WRITE setNotify NOTIFY notifyChanged)
    /// The card offering to join the current or next call, in the window's corner.
    Q_PROPERTY(bool callCard READ callCard WRITE setCallCard NOTIFY callCardChanged)
    /// Minutes before events that bring no reminders of their own; -1 for none.
    Q_PROPERTY(int reminderMinutes READ reminderMinutes WRITE setReminderMinutes NOTIFY
                   reminderMinutesChanged)
    /// Closing the window leaves Callie running so reminders still come.
    Q_PROPERTY(bool keepRunning READ keepRunning WRITE setKeepRunning NOTIFY keepRunningChanged)
    /// Ask GitHub once a day for the latest release, to say when one is newer.
    Q_PROPERTY(bool checkForUpdates READ checkForUpdates WRITE setCheckForUpdates NOTIFY
                   checkForUpdatesChanged)

public:
    enum class TimeFormat { Locale, TwentyFourHour, TwelveHour };
    Q_ENUM(TimeFormat)

    /// `path` is settings.ini; local.ini goes in the same folder.
    explicit Settings(const QString &path, QObject *parent = nullptr);

    /// `$XDG_CONFIG_HOME/callie/settings.ini`
    [[nodiscard]] static QString defaultPath();
    /// The settings.ini this reads and writes.
    [[nodiscard]] QString path() const { return m_store.fileName(); }

    [[nodiscard]] TimeFormat timeFormat() const { return m_timeFormat; }
    void setTimeFormat(TimeFormat format);
    /// The time format resolved against the locale.
    [[nodiscard]] bool use24Hour() const;

    /// An IANA id, or empty to follow the system zone.
    [[nodiscard]] QString timeZoneId() const { return m_timeZoneId; }
    void setTimeZoneId(const QString &id);
    [[nodiscard]] QTimeZone timeZone() const;

    [[nodiscard]] bool showDeclined() const { return m_showDeclined; }
    void setShowDeclined(bool show);
    [[nodiscard]] bool terminalGrid() const { return m_terminalGrid; }
    void setTerminalGrid(bool grid);
    [[nodiscard]] QString terminalView() const { return m_terminalView; }
    void setTerminalView(const QString &view);

    [[nodiscard]] bool dimPast() const { return m_dimPast; }
    void setDimPast(bool dim);

    [[nodiscard]] bool widenToday() const { return m_widenToday; }
    void setWidenToday(bool widen);

    [[nodiscard]] int weekStart() const { return m_weekStart; }
    void setWeekStart(int day);
    [[nodiscard]] int firstDayOfWeek() const;
    [[nodiscard]] bool hideWeekends() const { return m_hideWeekends; }
    void setHideWeekends(bool hide);
    [[nodiscard]] bool weekNumbers() const { return m_weekNumbers; }
    void setWeekNumbers(bool show);

    [[nodiscard]] int workStart() const { return m_workStart; }
    void setWorkStart(int minutes);
    [[nodiscard]] int workEnd() const { return m_workEnd; }
    void setWorkEnd(int minutes);
    [[nodiscard]] bool showWorkHours() const { return m_showWorkHours; }
    void setShowWorkHours(bool show);
    [[nodiscard]] QString mapApp() const { return m_mapApp; }
    void setMapApp(const QString &app);
    [[nodiscard]] bool searchPlacesOnline() const { return m_searchPlacesOnline; }
    void setSearchPlacesOnline(bool on);
    [[nodiscard]] bool developerMode() const { return m_developerMode; }
    void setDeveloperMode(bool on);
    [[nodiscard]] bool verboseLogging() const { return m_verboseLogging; }
    void setVerboseLogging(bool on);

    /// Single keys move around and act, as in vi, with a leader key before
    /// the commands that have no key of their own.
    [[nodiscard]] bool viMode() const { return m_viMode; }
    void setViMode(bool on);
    /// "," (the default), ":" or " ".
    [[nodiscard]] QString leaderKey() const { return m_leaderKey; }
    void setLeaderKey(const QString &key);
    /// How long, in milliseconds, the leader waits for the next key; 0 waits
    /// until Escape.
    [[nodiscard]] int leaderTimeout() const { return m_leaderTimeout; }
    void setLeaderTimeout(int ms);
    static inline const QStringList kLeaderKeys = {QStringLiteral(","), QStringLiteral(":"),
                                                   QStringLiteral(" ")};

    /// Calendars the user hid in Callie, by CalendarInfo::id.
    [[nodiscard]] QStringList hiddenCalendars() const { return m_hiddenCalendars; }
    Q_INVOKABLE void setCalendarVisible(const QString &id, bool visible);
    /// Hides each calendar seen for the first time that its provider does not
    /// show; after that, only setCalendarVisible decides.
    void seedCalendars(const QList<CalendarInfo> &calendars);
    /// Whether a calendar shows, as seedCalendars would leave it, without
    /// remembering anything.
    [[nodiscard]] bool isShown(const CalendarInfo &calendar) const;

    /// Times in the chosen zone and clock format. A JS Date only knows the
    /// system zone, so QML formats and places times through this.
    [[nodiscard]] Times *times() const { return m_times; }
    /// Accounts whose calendars the sidebar folds away.
    [[nodiscard]] QStringList collapsedAccounts() const { return m_collapsedAccounts; }
    Q_INVOKABLE void setAccountCollapsed(const QString &account, bool collapsed);

    [[nodiscard]] QVariantMap calendarLooks() const { return m_calendarLooks; }
    /// An empty name or an invalid color goes back to the calendar's own.
    Q_INVOKABLE void setCalendarName(const QString &id, const QString &name);
    Q_INVOKABLE void setCalendarColor(const QString &id, const QColor &color);
    Q_INVOKABLE void resetCalendarLook(const QString &id);

    [[nodiscard]] QVariantMap accountNames() const { return m_accountNames; }
    [[nodiscard]] QVariantMap accountPhotos() const { return m_accountPhotos; }
    /// An empty photo forgets it, so the account shows its letter.
    void setAccountPhoto(const QString &account, const QUrl &photo);
    /// An empty name goes back to the account's own.
    Q_INVOKABLE void setAccountName(const QString &account, const QString &name);
    /// The user's name for `account`, or the account itself.
    Q_INVOKABLE QString accountName(const QString &account) const;

    [[nodiscard]] QString theme() const { return m_theme; }
    void setTheme(const QString &idOrPath);
    [[nodiscard]] static QList<int> textScales();
    [[nodiscard]] int textScale() const { return m_textScale; }
    void setTextScale(int percent);

    [[nodiscard]] QString newEventCalendar() const { return m_newEventCalendar; }
    void setNewEventCalendar(const QString &id);
    [[nodiscard]] QString defaultCalendar() const { return m_defaultCalendar; }
    void setDefaultCalendar(const QString &id);
    [[nodiscard]] QString videoCallService() const { return m_videoCallService; }
    void setVideoCallService(const QString &service);
    [[nodiscard]] QStringList zoomAccounts() const { return m_zoomAccounts; }
    /// Adds a connected Zoom account; the first becomes the default.
    void addZoomAccount(const QString &email);
    /// Forgets a Zoom account; the default passes to the first one left.
    void removeZoomAccount(const QString &email);
    [[nodiscard]] QString zoomDefault() const { return m_zoomDefault; }
    void setZoomDefault(const QString &email);

    [[nodiscard]] QString lastSeenVersion() const { return m_lastSeenVersion; }
    void setLastSeenVersion(const QString &version);

    [[nodiscard]] QString view() const { return m_view; }
    void setView(const QString &view);
    /// The views setView() takes: day, week, month and agenda.
    [[nodiscard]] static QStringList views();

    [[nodiscard]] bool notify() const { return m_notify; }
    void setNotify(bool notify);
    [[nodiscard]] bool callCard() const { return m_callCard; }
    void setCallCard(bool show);

    [[nodiscard]] int reminderMinutes() const { return m_reminderMinutes; }
    void setReminderMinutes(int minutes);

    [[nodiscard]] bool keepRunning() const { return m_keepRunning; }
    void setKeepRunning(bool keep);
    [[nodiscard]] bool checkForUpdates() const { return m_checkForUpdates; }
    void setCheckForUpdates(bool check);

    /// Every IANA zone id, for the zone picker.
    Q_INVOKABLE static QStringList availableTimeZones();

    /// Forgets every preference.
    Q_INVOKABLE void reset();

    /// Takes the week start, weekend, clock and declined-event choices from
    /// Google Calendar's settings, for whichever of them the user has not set
    /// in Callie.
    void seedFromGoogle(const QHash<QString, QString> &google);

Q_SIGNALS:
    void timeFormatChanged();
    void timeZoneChanged();
    void showDeclinedChanged();
    void terminalGridChanged();
    void terminalViewChanged();
    void dimPastChanged();
    void widenTodayChanged();
    void weekChanged();
    void workHoursChanged();
    void keyboardChanged();
    void developerChanged();
    void placesChanged();
    void hiddenCalendarsChanged();
    void timesChanged();
    void themeChanged();
    void textScaleChanged();
    void collapsedAccountsChanged();
    void calendarLooksChanged();
    void accountNamesChanged();
    void accountPhotosChanged();
    void viewChanged();
    void lastSeenVersionChanged();
    void newEventCalendarChanged();
    void defaultCalendarChanged();
    void videoCallsChanged();
    void notifyChanged();
    void callCardChanged();
    void reminderMinutesChanged();
    void keepRunningChanged();
    void checkForUpdatesChanged();

private:
    void load();
    void rebuildTimes();
    QSettings &storeFor(const QString &key);
    const QSettings &storeFor(const QString &key) const;
    void put(const QString &key, const QVariant &value);
    QVariant get(const QString &key, const QVariant &fallback = {}) const;
    bool has(const QString &key) const;

    QSettings m_store;
    QSettings m_local;
    TimeFormat m_timeFormat = TimeFormat::Locale;
    QString m_timeZoneId;
    bool m_showDeclined = true;
    bool m_terminalGrid = false;
    QString m_terminalView = QStringLiteral("day");
    bool m_dimPast = true;
    bool m_widenToday = false;
    int m_weekStart = 0;
    bool m_hideWeekends = false;
    bool m_weekNumbers = false;
    int m_workStart = 9 * 60;
    int m_workEnd = 17 * 60;
    bool m_showWorkHours = false;
    bool m_developerMode = false;
    QString m_mapApp = QStringLiteral("system");
    bool m_searchPlacesOnline = true;
    bool m_verboseLogging = false;
    bool m_viMode = false;
    QString m_leaderKey = QStringLiteral(",");
    int m_leaderTimeout = 5000;
    QStringList m_hiddenCalendars;
    /// Calendars seedCalendars has seen, so a provider's choice counts once.
    QStringList m_knownCalendars;
    Times *m_times = nullptr;
    QString m_theme;
    QStringList m_collapsedAccounts;
    QVariantMap m_calendarLooks;
    QVariantMap m_accountNames;
    QVariantMap m_accountPhotos;
    QString m_view;
    QString m_lastSeenVersion;
    QString m_newEventCalendar;
    QString m_defaultCalendar;
    QString m_videoCallService;
    QStringList m_zoomAccounts;
    QString m_zoomDefault;
    bool m_notify = true;
    bool m_callCard = true;
    int m_reminderMinutes = 10;
    int m_textScale = 100;
    bool m_keepRunning = false;
    bool m_checkForUpdates = true;
};

} // namespace callie
