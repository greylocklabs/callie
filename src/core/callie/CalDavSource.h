#pragma once

#include "CalDavClient.h"
#include "VdirSource.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <memory>

class QNetworkAccessManager;

namespace callie {

class Settings;
class TokenStore;

/// The calendars of CalDAV accounts, each kept as a vdir folder that mirrors
/// the server. A change made in Callie lands in the folder at once and is
/// sent in the background, held while the server cannot be reached; the
/// server's changes come down on refresh(). When an event changed in both
/// places, the server's version is kept.
class CalDavSource : public VdirSource
{
    Q_OBJECT

public:
    struct Account
    {
        /// Account::id, as the account list and the keyring know it.
        QString id;
        QUrl server;
        QString user;
    };

    /// The password for each account comes from `tokens` when it syncs.
    CalDavSource(QString root, QNetworkAccessManager *network, TokenStore *tokens,
                 QObject *parent = nullptr);
    ~CalDavSource() override;

    /// `$XDG_DATA_HOME/callie/caldav`
    [[nodiscard]] static QString defaultRoot();

    void setAccounts(const QList<Account> &accounts);
    [[nodiscard]] QList<Account> accounts() const { return m_accounts; }
    /// Deletes an account's copies, as when the account is removed.
    virtual bool forget(const QString &accountId, QString *error);
    /// Deletes an account's copies, changes not sent included, and syncs it afresh.
    bool resync(const QString &accountId, QString *error);

    /// Renames and recolors a calendar here at once and on the server with
    /// the next sync; an empty name or an invalid color leaves that one.
    bool setLook(const QString &calendarId, const QString &name, const QColor &color,
                 QString *error);
    /// Takes names and colors given in `settings` from now on to these
    /// calendars' own, so the server has them too. Those given before stay
    /// in `settings`, on this computer only.
    void followLooks(Settings *settings);

    /// How long one request may take before Callie gives up on it. Tests
    /// shorten it so a send that never answers fails quickly.
    void setTransferTimeout(int ms);

    /// Makes a calendar on an account's server and a copy here, then calls
    /// `done` with its id, or an error. The account must have synced once.
    void createCalendar(const QString &accountId, const QString &name, const QColor &color,
                        std::function<void(const QString &id, const QString &error)> done);
    /// Deletes a calendar on its server, then the copy here, with any changes
    /// not sent. `done` has the error, empty once it is gone.
    void removeCalendar(const QString &calendarId, std::function<void(const QString &)> done);

    /// Sends what is waiting and brings down what changed, for every account.
    /// One that is already under way is left to finish; only changes made
    /// here meanwhile are worth another round behind it.
    void refresh() override;

    [[nodiscard]] bool syncing() const override { return !m_running.isEmpty(); }
    [[nodiscard]] QDateTime lastSynced() const override;
    [[nodiscard]] QString lastError() const override;
    [[nodiscard]] QVariantList syncReport() const override;
    [[nodiscard]] QStringList waitingChanges() const override;

Q_SIGNALS:
    /// Every sync under way has finished.
    void synced();

protected:
    void fileChanged(const Folder &folder, const QString &fileName, bool removed) override;

private:
    /// Where a file is on the server, and its version there.
    struct Remote
    {
        QUrl href;
        QString etag;
    };
    /// A change made in Callie and not sent yet. `seq` tells a change made
    /// while the last one was on its way from that one.
    struct Waiting
    {
        bool removed = false;
        qint64 seq = 0;
        /// The local sequence carried by an unanswered send, which can be
        /// older than the change now waiting.
        qint64 sentSeq = 0;
        /// When a send got no answer at all. The change is left alone until
        /// a full read after this expires, so two copies cannot race each other.
        qint64 inFlight = 0;
    };
    /// What is kept about a calendar beside its folder.
    struct State
    {
        QUrl url;
        bool writable = true;
        /// Gone from the server with changes still to send: kept, read-only,
        /// and no longer synced.
        bool gone = false;
        QString syncToken;
        /// The tag the listing gave for the calendar when it was last read
        /// from the server, so the next listing can tell whether anything
        /// changed without reading it again.
        QString listTag;
        /// When the folder was last read from the server, which bounds how
        /// long a matching tag is trusted to mean nothing changed.
        QDateTime pulledAt;
        QHash<QString, Remote> files;
        QHash<QString, Waiting> pending;
        /// A new name or color not sent yet, as the `seq` it was given, and
        /// which of the two it is.
        qint64 look = 0;
        bool lookName = false;
        bool lookColor = false;
        qint64 seq = 0;
    };
    /// One account's round of folder work, shared by the lanes that carry it out.
    struct Round
    {
        QList<Folder> todo;
        QList<DavCalendar> calendars;
        QStringList errors;
        /// Lanes still to finish; the last one ends the round.
        int lanes = 0;
        int checked = 0;
        int read = 0;
    };
    /// What is kept about an account beside its calendars.
    struct AccountState
    {
        /// The server the copies came from.
        QString server;
        QUrl home;
        QStringList addresses;
        QDateTime synced;
        QString error;
    };
    using Done = std::function<void(const QString &error)>;

    [[nodiscard]] QString accountPath(const QString &accountId) const;
    /// Runs `work`, a change to an account's calendars, once no sync of the
    /// account is under way; until it calls doneChanging, syncs wait.
    void whenIdle(const QString &accountId, std::function<void()> work);
    void doneChanging(const QString &accountId);
    /// Starts what waited for the account: a calendar change, else a sync.
    void next(const QString &accountId);
    /// Calls `done` with the account's client, signed in, or why it cannot be.
    void signIn(const Account &account,
                std::function<void(CalDavClient *client, const QString &error)> done);
    void scan();
    void sync(const Account &account);
    void finish(const Account &account, const QString &error);
    /// Whether an account has changes or looks not sent yet, which are worth
    /// a round even while one is under way.
    [[nodiscard]] bool hasWaiting(const QString &accountId) const;
    /// Makes the folders match the server's calendars; returns what the user
    /// should hear about, such as a calendar gone with changes not sent.
    QStringList updateCalendars(const Account &account, const QList<DavCalendar> &calendars);
    void syncFolders(const Account &account, const QList<DavCalendar> &calendars,
                     QList<Folder> folders, QStringList errors);
    /// Reads the next folder that needs it, or ends the round when the lanes
    /// have taken them all.
    void syncNextFolder(const Account &account, const std::shared_ptr<Round> &round,
                        CalDavClient *client);
    /// Keeps the tag a folder was read under, so the next listing can tell
    /// whether anything changed. Nothing is kept for a server with no tag.
    void recordPull(const Folder &folder, const QString &tag);
    /// Sends the names and colors changed in `folders`, then calls `done`
    /// with what went wrong.
    void sendLooks(CalDavClient *client, QList<Folder> folders, QStringList errors,
                   std::function<void(const QStringList &errors)> done);
    /// Sends the waiting changes one at a time, holding back those whose last
    /// send got no answer and carrying on with the rest.
    void push(CalDavClient *client, const Folder &folder, Done done);
    void pushNext(CalDavClient *client, const Folder &folder, QSet<QString> blocked,
                  QStringList errors, Done done);
    /// Whether an unanswered attempt is old enough to reconcile with a full read.
    [[nodiscard]] static bool expired(const Waiting &waiting);
    [[nodiscard]] static bool hasExpired(const State &state);
    /// Releases expired attempts after their full read succeeded.
    void releaseExpired(const Folder &folder);
    void pull(CalDavClient *client, const Folder &folder, bool fresh, Done done);
    /// Brings down `changed` and takes away `removed`. A `whole` listing also
    /// takes away whatever it leaves out.
    void apply(CalDavClient *client, const Folder &folder, const QList<DavItem> &changed,
               QList<QUrl> removed, const QString &token, bool whole, Done done);
    [[nodiscard]] bool hasAccount(const QString &accountId) const;
    /// Stops what an account is doing, as when it goes.
    void stop(const QString &accountId);
    /// Puts the server's copy of `href` back in place of a change it turned down.
    void restore(CalDavClient *client, const Folder &folder, const QString &fileName,
                 const QUrl &href, Done done);

    [[nodiscard]] static State readState(const QString &folder);
    static void writeState(const QString &folder, const State &state);
    [[nodiscard]] static AccountState readAccount(const QString &path);
    static void writeAccount(const QString &path, const AccountState &state);

    QString m_root;
    QPointer<QNetworkAccessManager> m_network;
    TokenStore *m_tokens;
    /// How long one request may take; see setTransferTimeout.
    int m_transferTimeout = 30000;
    QList<Account> m_accounts;
    QHash<QString, CalDavClient *> m_clients;
    /// Accounts syncing, and those asked to sync again once they finish.
    QSet<QString> m_running;
    QSet<QString> m_again;
    /// When each account's round started, for the log line that ends it.
    QHash<QString, QElapsedTimer> m_started;
    /// Accounts whose calendars are being made or deleted, and the changes
    /// waiting for a sync to finish.
    QSet<QString> m_changing;
    QHash<QString, QList<std::function<void()>>> m_waiting;
    /// Changes made together go out together.
    QTimer m_soon;
    /// The looks in Settings as last seen, to tell which changed.
    QVariantMap m_looks;
};

} // namespace callie
