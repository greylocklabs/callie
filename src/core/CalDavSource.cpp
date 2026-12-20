#include "callie/CalDavSource.h"

#include "callie/Logging.h"
#include "callie/Settings.h"
#include "callie/TokenStore.h"
#include "greylock/Identity.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace callie {

namespace {

const QString kStateFile = u".callie-dav.json"_s;
const QString kAccountFile = u".callie-account.json"_s;

/// A folder name from any text: lower case, with runs of other characters as dashes.
QString slug(const QString &text)
{
    QString name = text.toLower();
    name.replace(QRegularExpression(u"[^\\w.@-]+"_s), u"-"_s);
    name.remove(QRegularExpression(u"^[-.]+|-+$"_s));
    return name.isEmpty() ? u"calendar"_s : name;
}

/// A calendar's address as the server writes it, to match a folder with its
/// calendar when servers spell the same address more than one way.
QString addressKey(const QUrl &url)
{
    QString path = url.path(QUrl::FullyDecoded);
    while (path.endsWith(u'/'))
        path.chop(1);
    return url.host() + path;
}

/// The tag a listing gave for a calendar, which changes with anything in it:
/// the sync token where the server keeps one, else its content tag.
QString tagFor(const QUrl &calendar, const QList<DavCalendar> &calendars)
{
    const QString key = addressKey(calendar);
    const auto found = std::ranges::find_if(
        calendars, [&key](const DavCalendar &each) { return addressKey(each.url) == key; });
    if (found == calendars.cend())
        return {};
    return found->syncToken.isEmpty() ? found->ctag : found->syncToken;
}

/// How many of an account's calendars are read at once. Gateways such as
/// DavMail answer one request at a time and slowly, so a few go together,
/// but not all: a modest bound keeps the server comfortable.
constexpr int kParallelFolders = 3;

/// How often a folder is read even when its tag says nothing changed. A tag
/// can fail to move, as DavMail's own, with second granularity, does.
constexpr qint64 kFullReadSecs = 6 * 60 * 60;

/// How long a change whose send got no answer is left alone. DavMail walks
/// a series for minutes, so a second copy would race the first and the later
/// one to land would win; past this the attempt is assumed dead.
constexpr qint64 kInFlightSecs = 15 * 60;

bool writeJson(const QString &path, const QJsonObject &json)
{
    const QByteArray data = QJsonDocument(json).toJson();
    // Rewriting makes the folder watcher report a change that never happened.
    QFile kept(path);
    if (kept.open(QIODevice::ReadOnly) && kept.readAll() == data)
        return true;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object()
                                          : QJsonObject();
}

QString readText(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

void writeMeta(const QString &path, const QString &value)
{
    const QByteArray data = value.toUtf8() + '\n';
    // Rewriting makes the folder watcher report a change that never happened.
    QFile kept(path);
    if (kept.open(QIODevice::ReadOnly) && kept.readAll() == data)
        return;
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size())
        file.commit();
}

/// Offline, signed out, busy or failing: worth trying again at the next sync.
bool later(const DavError &error)
{
    return error.status == 0 || error.isAuth() || error.status == 408 || error.status == 429 ||
           error.status >= 500;
}

/// Whether two addresses are the same server, however they are written.
bool sameServer(const QUrl &a, const QUrl &b)
{
    const auto plain = [](const QUrl &url) {
        QString path = url.path();
        while (path.endsWith(u'/'))
            path.chop(1);
        return u"%1://%2:%3%4"_s.arg(url.scheme().toLower(), url.host().toLower())
            .arg(url.port(url.scheme().toLower() == u"http" ? 80 : 443))
            .arg(path);
    };
    return plain(a) == plain(b);
}

/// A file name for an event the server keeps at `href`: the last part of its
/// address, when that is a safe name.
QString fileNameOf(const QUrl &href)
{
    const QString last = href.path(QUrl::FullyDecoded).section(u'/', -1);
    static const QRegularExpression safe(u"^[A-Za-z0-9._@-]{1,200}$"_s);
    if (safe.match(last).hasMatch() && !last.startsWith(u'.'))
        return last.endsWith(u".ics"_s) ? last : last + u".ics"_s;
    return QString::fromLatin1(
               QCryptographicHash::hash(href.path().toUtf8(), QCryptographicHash::Sha1).toHex()) +
           u".ics"_s;
}

} // namespace

CalDavSource::CalDavSource(QString root, QNetworkAccessManager *network, TokenStore *tokens,
                           QObject *parent)
    : VdirSource(parent), m_root(std::move(root)), m_network(network), m_tokens(tokens)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(500);
    connect(&m_soon, &QTimer::timeout, this, &CalDavSource::refresh);
}

CalDavSource::~CalDavSource() = default;

QString CalDavSource::defaultRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u'/' +
           greylock::identity::dirName() + u"/caldav"_s;
}

QString CalDavSource::accountPath(const QString &accountId) const
{
    return m_root + u'/' + slug(accountId);
}

void CalDavSource::setAccounts(const QList<Account> &accounts)
{
    m_accounts = accounts;
    const QStringList had = m_clients.keys();
    for (const QString &id : had) {
        if (!hasAccount(id))
            stop(id);
    }
    scan();
}

void CalDavSource::scan()
{
    QList<Folder> folders;
    for (const Account &account : std::as_const(m_accounts)) {
        const QString path = accountPath(account.id);
        const AccountState state = readAccount(path);
        const QString self = !state.addresses.isEmpty()    ? state.addresses.first()
                             : account.user.contains(u'@') ? account.user
                                                           : QString();
        const QDir dir(path);
        for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString folder = dir.filePath(name);
            folders.append({u"caldav:"_s + slug(account.id) + u'/' + name, folder,
                            readState(folder).writable, account.id, self});
        }
    }
    const auto same = [](const Folder &a, const Folder &b) {
        return a.id == b.id && a.writable == b.writable && a.self == b.self;
    };
    if (!std::ranges::equal(folders, this->folders(), same))
        setFolders(folders);
}

bool CalDavSource::forget(const QString &accountId, QString *error)
{
    const QString path = accountPath(accountId);
    // A copy of what the server keeps, so nothing is lost but changes not sent.
    if (QDir(path).exists() && !QDir(path).removeRecursively()) {
        *error = tr("Callie could not delete %1.").arg(path);
        return false;
    }
    m_accounts.removeIf([&accountId](const Account &account) { return account.id == accountId; });
    stop(accountId);
    m_started.remove(accountId);
    scan();
    return true;
}

bool CalDavSource::resync(const QString &accountId, QString *error)
{
    const auto account = std::ranges::find_if(
        m_accounts, [&accountId](const Account &each) { return each.id == accountId; });
    if (account == m_accounts.end()) {
        *error = tr("There is no CalDAV account %1.").arg(accountId);
        return false;
    }
    // Its copies are what a calendar being made or deleted is written into.
    if (m_changing.contains(accountId) || m_waiting.contains(accountId)) {
        *error = tr("A calendar of %1 is being made or deleted; try again once it is done.")
                     .arg(accountId);
        return false;
    }
    stop(accountId);
    const QString path = accountPath(accountId);
    if (QDir(path).exists() && !QDir(path).removeRecursively()) {
        *error = tr("Callie could not delete %1.").arg(path);
        return false;
    }
    scan();
    sync(*account);
    return true;
}

bool CalDavSource::hasAccount(const QString &accountId) const
{
    return std::ranges::any_of(m_accounts,
                               [&accountId](const Account &each) { return each.id == accountId; });
}

void CalDavSource::stop(const QString &accountId)
{
    // Deleted now, so no answer to it can arrive and write for an account gone;
    // a calendar change under way keeps it until it answers.
    if (!m_changing.contains(accountId))
        delete m_clients.take(accountId);
    m_again.remove(accountId);
    if (m_running.remove(accountId)) {
        Q_EMIT statusChanged();
        if (m_running.isEmpty())
            Q_EMIT synced();
    }
}

void CalDavSource::refresh()
{
    // This round sends whatever waits, so the one a recent change asked for would only repeat it.
    m_soon.stop();
    scan();
    for (const Account &account : std::as_const(m_accounts)) {
        // A round under way has just seen the server, so only changes made
        // here while it runs are worth another round behind it.
        if (m_running.contains(account.id) && !hasWaiting(account.id))
            continue;
        sync(account);
    }
}

bool CalDavSource::hasWaiting(const QString &accountId) const
{
    for (const Folder &folder : folders()) {
        if (folder.account != accountId)
            continue;
        const State state = readState(folder.path);
        // A calendar gone from the server keeps its changes without ever sending them.
        if (!state.gone && (!state.pending.isEmpty() || state.look != 0))
            return true;
    }
    return false;
}

void CalDavSource::setTransferTimeout(int ms)
{
    m_transferTimeout = ms;
    for (CalDavClient *client : std::as_const(m_clients))
        client->setTransferTimeout(ms);
}

bool CalDavSource::setLook(const QString &calendarId, const QString &name, const QColor &color,
                           QString *error)
{
    const QList<Folder> all = folders();
    const auto found = std::ranges::find(all, calendarId, &Folder::id);
    State state = found != all.cend() ? readState(found->path) : State();
    if (found == all.cend() || state.gone) {
        if (error)
            *error = tr("No CalDAV calendar has the id %1.").arg(calendarId);
        return false;
    }
    const QString path = found->path;
    if (!name.trimmed().isEmpty()) {
        writeMeta(path + u"/displayname"_s, name.trimmed());
        state.lookName = true;
    }
    if (color.isValid()) {
        writeMeta(path + u"/color"_s, color.name());
        state.lookColor = true;
    }
    state.look = ++state.seq;
    writeState(path, state);
    m_soon.start();
    Q_EMIT changed();
    Q_EMIT statusChanged();
    return true;
}

void CalDavSource::followLooks(Settings *settings)
{
    m_looks = settings->calendarLooks();
    const auto take = [this, settings] {
        const QVariantMap looks = settings->calendarLooks();
        const QVariantMap before = std::exchange(m_looks, looks);
        const QList<Folder> all = folders();
        for (auto it = looks.cbegin(); it != looks.cend(); ++it) {
            if (std::ranges::find(all, it.key(), &Folder::id) == all.cend())
                continue;
            // Only the part just given; one given before stays as it was.
            const QVariantMap look = it->toMap();
            const QVariantMap old = before.value(it.key()).toMap();
            const auto given = [&look, &old](const QString &part) {
                const QString value = look.value(part).toString();
                return value == old.value(part).toString() ? QString() : value;
            };
            const QString name = given(u"name"_s);
            const QColor color = QColor::fromString(given(u"color"_s));
            if (name.isEmpty() && !color.isValid())
                continue;
            QString error;
            if (!setLook(it.key(), name, color, &error)) {
                qCWarning(lcSync) << error;
                continue;
            }
            if (!name.isEmpty())
                settings->setCalendarName(it.key(), {});
            if (color.isValid())
                settings->setCalendarColor(it.key(), {});
        }
    };
    connect(settings, &Settings::calendarLooksChanged, this, take);
}

void CalDavSource::fileChanged(const Folder &folder, const QString &fileName, bool removed)
{
    State state = readState(folder.path);
    Waiting waiting = state.pending.value(fileName);
    waiting.removed = removed;
    waiting.seq = ++state.seq;
    state.pending.insert(fileName, waiting);
    writeState(folder.path, state);
    m_soon.start();
    Q_EMIT statusChanged();
}

void CalDavSource::signIn(const Account &account,
                          std::function<void(CalDavClient *client, const QString &error)> done)
{
    if (!m_network || !m_tokens) {
        done(nullptr, tr("Callie is not online."));
        return;
    }
    const QPointer<CalDavSource> self(this);
    m_tokens->read({u"caldav"_s, account.id}, [self, account, done](const QString &password,
                                                                    const QString &keyring) {
        if (!self)
            return;
        // Removed while the keyring was asked: no client comes back for it.
        if (!self->hasAccount(account.id)) {
            done(nullptr, tr("That account is not connected."));
            return;
        }
        if (!keyring.isEmpty() || password.isEmpty()) {
            done(nullptr, keyring.isEmpty()
                              ? tr("No password is stored for this account; sign in again.")
                              : keyring);
            return;
        }
        CalDavClient *&client = self->m_clients[account.id];
        if (!client)
            client = new CalDavClient(self->m_network, self);
        client->setCredentials(account.user, password);
        client->setTransferTimeout(self->m_transferTimeout);
        done(client, {});
    });
}

void CalDavSource::createCalendar(const QString &accountId, const QString &name,
                                  const QColor &color,
                                  std::function<void(const QString &, const QString &)> done)
{
    const auto account = std::ranges::find(m_accounts, accountId, &Account::id);
    const QString trimmed = name.trimmed();
    if (account == m_accounts.cend() || trimmed.isEmpty()) {
        done({}, account == m_accounts.cend() ? tr("That account is not connected.")
                                              : tr("Give the calendar a name."));
        return;
    }
    const QString path = accountPath(accountId);
    QUrl home = readAccount(path).home;
    if (!home.isValid()) {
        done({}, tr("That account has not synced yet; try again once it has."));
        return;
    }
    if (!home.path().endsWith(u'/'))
        home.setPath(home.path() + u'/');
    // Named after the calendar, made unique, as servers want new addresses.
    const QString folderName =
        slug(trimmed) + u'-' + QUuid::createUuid().toString(QUuid::Id128).left(8);
    const QUrl url = home.resolved(QUrl(folderName + u'/'));
    const QPointer<CalDavSource> self(this);
    const Account signer = *account;
    whenIdle(accountId, [self, signer, url, trimmed, color, path, folderName, done] {
        const auto finish = [self, id = signer.id, done](const QString &made,
                                                         const QString &error) {
            if (!self)
                return;
            self->doneChanging(id);
            done(made, error);
        };
        self->signIn(signer, [self, url, trimmed, color, path, folderName, id = signer.id,
                              finish](CalDavClient *client, const QString &signInError) {
            if (!client) {
                finish({}, signInError);
                return;
            }
            client->makeCalendar(
                url, trimmed, color,
                [self, url, trimmed, color, path, folderName, id, finish](const DavError &error) {
                    if (!self)
                        return;
                    if (error) {
                        finish({}, error.message);
                        return;
                    }
                    const QString folder = path + u'/' + folderName;
                    QDir().mkpath(folder);
                    State state;
                    state.url = url;
                    writeState(folder, state);
                    writeMeta(folder + u"/displayname"_s, trimmed);
                    if (color.isValid())
                        writeMeta(folder + u"/color"_s, color.name());
                    self->scan();
                    Q_EMIT self->changed();
                    finish(u"caldav:"_s + slug(id) + u'/' + folderName, {});
                });
        });
    });
}

void CalDavSource::removeCalendar(const QString &calendarId,
                                  std::function<void(const QString &)> done)
{
    const QList<Folder> all = folders();
    const auto found = std::ranges::find(all, calendarId, &Folder::id);
    const auto account = found == all.cend()
                             ? m_accounts.cend()
                             : std::ranges::find(m_accounts, found->account, &Account::id);
    if (account == m_accounts.cend()) {
        done(tr("That calendar is not in a connected account."));
        return;
    }
    const QString folder = found->path;
    const QUrl url = readState(folder).url;
    const QPointer<CalDavSource> self(this);
    const Account signer = *account;
    whenIdle(signer.id, [self, signer, folder, url, done] {
        const auto finish = [self, id = signer.id, done](const QString &error) {
            if (!self)
                return;
            self->doneChanging(id);
            done(error);
        };
        self->signIn(signer,
                     [self, folder, url, finish](CalDavClient *client, const QString &signInError) {
                         if (!client) {
                             finish(signInError);
                             return;
                         }
                         client->removeCalendar(url, [self, folder, finish](const DavError &error) {
                             if (!self)
                                 return;
                             if (!error) {
                                 QDir(folder).removeRecursively();
                                 self->scan();
                                 Q_EMIT self->changed();
                             }
                             finish(error.message);
                         });
                     });
    });
}

void CalDavSource::sync(const Account &account)
{
    if (m_running.contains(account.id) || m_changing.contains(account.id)) {
        m_again.insert(account.id);
        return;
    }
    if (!m_network || !m_tokens)
        return;
    m_running.insert(account.id);
    QElapsedTimer started;
    started.start();
    m_started.insert(account.id, started);
    qCInfo(lcSync) << "syncing" << account.id;
    Q_EMIT statusChanged();
    const QPointer<CalDavSource> self(this);
    signIn(account, [self, account](CalDavClient *client, const QString &signInError) {
        // Stopped meanwhile, as when the account was removed.
        if (!self || !self->m_running.contains(account.id))
            return;
        if (!client) {
            self->finish(account, signInError);
            return;
        }
        const QString path = self->accountPath(account.id);
        AccountState state = readAccount(path);
        // Signed in again to another server: the copies are of the old one.
        if (!state.server.isEmpty() && !sameServer(QUrl(state.server), account.server)) {
            QDir(path).removeRecursively();
            self->scan();
            state = {};
        }
        const auto listed = [self, account](const QList<DavCalendar> &calendars,
                                            const DavError &error, QStringList problems) {
            if (!self)
                return;
            if (error) {
                self->finish(account, error.message);
                return;
            }
            problems += self->updateCalendars(account, calendars);
            QList<Folder> mine;
            for (const Folder &folder : self->folders()) {
                if (folder.account == account.id && !readState(folder.path).gone)
                    mine.append(folder);
            }
            self->syncFolders(account, calendars, mine, problems);
        };
        // New names and colors go first, so the listing has them.
        if (state.home.isValid()) {
            QList<Folder> looks;
            for (const Folder &folder : self->folders()) {
                const State looked = readState(folder.path);
                if (folder.account == account.id && looked.look != 0 && !looked.gone)
                    looks.append(folder);
            }
            self->sendLooks(client, looks, {},
                            [client, home = state.home, listed](const QStringList &problems) {
                                client->calendars(
                                    home, [listed, problems](const QList<DavCalendar> &calendars,
                                                             const DavError &error) {
                                        listed(calendars, error, problems);
                                    });
                            });
            return;
        }
        client->discover(account.server, [self, account, path, listed](const DavAccount &found,
                                                                       const DavError &error) {
            if (!self)
                return;
            if (error) {
                self->finish(account, error.message);
                return;
            }
            AccountState state = readAccount(path);
            state.server = account.server.toString();
            state.home = found.home;
            state.addresses = found.addresses;
            QDir().mkpath(path);
            writeAccount(path, state);
            listed(found.calendars, {}, {});
        });
    });
}

QStringList CalDavSource::updateCalendars(const Account &account,
                                          const QList<DavCalendar> &calendars)
{
    const QString path = accountPath(account.id);
    const QDir dir(path);
    QHash<QString, QString> byUrl;
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        byUrl.insert(addressKey(readState(dir.filePath(name)).url), dir.filePath(name));
    QSet<QString> seen;
    for (const DavCalendar &calendar : calendars) {
        QString folder = byUrl.value(addressKey(calendar.url));
        if (folder.isEmpty()) {
            const QString base = slug(calendar.url.path(QUrl::FullyDecoded).section(u'/', -2, -2));
            QString name = base;
            for (int n = 2; dir.exists(name); ++n)
                name = base + u'-' + QString::number(n);
            folder = dir.filePath(name);
            QDir().mkpath(folder);
        }
        seen.insert(folder);
        State state = readState(folder);
        state.url = calendar.url;
        state.writable = calendar.writable;
        state.gone = false;
        writeState(folder, state);
        // A new name or color not sent yet stays until it is.
        if (!state.lookName)
            writeMeta(folder + u"/displayname"_s, calendar.displayName.isEmpty()
                                                      ? QDir(folder).dirName()
                                                      : calendar.displayName);
        if (!state.lookColor && calendar.color.isValid())
            writeMeta(folder + u"/color"_s, calendar.color.name());
    }
    // Calendars gone from the server go from here too, unless changes made
    // here wait in them: those stay, read-only and unsynced, for the user.
    QStringList problems;
    for (const QString &folder : std::as_const(byUrl)) {
        if (seen.contains(folder))
            continue;
        State state = readState(folder);
        if (state.pending.isEmpty()) {
            QDir(folder).removeRecursively();
            continue;
        }
        state.gone = true;
        state.writable = false;
        writeState(folder, state);
        problems << tr("%1 is gone from the server, with changes not sent; they are kept in %2.")
                        .arg(readText(folder + u"/displayname"_s), folder);
    }
    scan();
    return problems;
}

void CalDavSource::syncFolders(const Account &account, const QList<DavCalendar> &calendars,
                               QList<Folder> folders, QStringList errors)
{
    CalDavClient *client = m_clients.value(account.id);
    if (folders.isEmpty() || !client) {
        finish(account, errors.join(u'\n'));
        return;
    }
    const auto round = std::make_shared<Round>();
    round->todo = std::move(folders);
    round->calendars = calendars;
    round->errors = std::move(errors);
    // A few folders at a time, each lane taking the next one when its own is done.
    // The count is kept here because the lanes count down as they finish.
    const int lanes = std::min(kParallelFolders, int(round->todo.size()));
    round->lanes = lanes;
    for (int lane = 0; lane < lanes; ++lane)
        syncNextFolder(account, round, client);
}

void CalDavSource::syncNextFolder(const Account &account, const std::shared_ptr<Round> &round,
                                  CalDavClient *client)
{
    for (;;) {
        if (round->todo.isEmpty()) {
            if (--round->lanes == 0) {
                const auto started = m_started.constFind(account.id);
                qCInfo(lcSync).noquote()
                    << QStringLiteral("%1: checked %2 calendars, read %3, in %4 ms")
                           .arg(account.id)
                           .arg(round->checked)
                           .arg(round->read)
                           .arg(started == m_started.cend() ? 0 : started->elapsed());
                finish(account, round->errors.join(u'\n'));
            }
            return;
        }
        const Folder folder = round->todo.takeFirst();
        ++round->checked;
        const State state = readState(folder.path);
        const QString tag = tagFor(state.url, round->calendars);
        // Nothing waits to go up, and the listing's tag is the one the folder
        // was read under, so the server has nothing new. Every six hours it is
        // read anyway: a tag can fail to move, as DavMail's own does.
        const bool due = !state.pulledAt.isValid() ||
                         state.pulledAt.addSecs(kFullReadSecs) <= QDateTime::currentDateTimeUtc();
        if (state.pending.isEmpty() && !tag.isEmpty() && state.listTag == tag && !due)
            continue;
        const QPointer<CalDavSource> self(this);
        if (hasExpired(state)) {
            // Only an expired attempt is reconciled before sending. A failed
            // full read leaves it held rather than risking a stale duplicate.
            pull(client, folder, true,
                 [self, account, round, client, folder, tag](const QString &pulled) {
                     if (!self)
                         return;
                     if (!pulled.isEmpty()) {
                         if (!round->errors.contains(pulled))
                             round->errors << pulled;
                         self->syncNextFolder(account, round, client);
                         return;
                     }
                     self->recordPull(folder, tag);
                     ++round->read;
                     self->releaseExpired(folder);
                     self->push(client, folder,
                                [self, account, round, client, folder](const QString &pushed) {
                                    if (!self)
                                        return;
                                    if (!pushed.isEmpty() && !round->errors.contains(pushed))
                                        round->errors << pushed;
                                    self->syncNextFolder(account, round, client);
                                });
                 });
            return;
        }
        push(client, folder, [self, account, round, client, folder, tag](const QString &pushed) {
            if (!self)
                return;
            self->pull(client, folder, false,
                       [self, account, round, client, folder, tag, pushed](const QString &pulled) {
                           if (!self)
                               return;
                           if (pulled.isEmpty()) {
                               self->recordPull(folder, tag);
                               ++round->read;
                           }
                           for (const QString &error : {pushed, pulled}) {
                               if (!error.isEmpty() && !round->errors.contains(error))
                                   round->errors << error;
                           }
                           self->syncNextFolder(account, round, client);
                       });
        });
        return;
    }
}

void CalDavSource::recordPull(const Folder &folder, const QString &tag)
{
    // With no tag there is nothing to compare against next time, so nothing to keep.
    if (tag.isEmpty())
        return;
    State state = readState(folder.path);
    state.listTag = tag;
    state.pulledAt = QDateTime::currentDateTimeUtc();
    writeState(folder.path, state);
}

bool CalDavSource::expired(const Waiting &waiting)
{
    return waiting.inFlight > 0 &&
           QDateTime::currentDateTimeUtc().toSecsSinceEpoch() - waiting.inFlight >= kInFlightSecs;
}

bool CalDavSource::hasExpired(const State &state)
{
    return std::ranges::any_of(state.pending,
                               [](const Waiting &waiting) { return expired(waiting); });
}

void CalDavSource::releaseExpired(const Folder &folder)
{
    State state = readState(folder.path);
    bool released = false;
    for (auto it = state.pending.begin(); it != state.pending.end(); ++it) {
        if (!expired(it.value()))
            continue;
        it.value().sentSeq = 0;
        it.value().inFlight = 0;
        released = true;
    }
    if (released)
        writeState(folder.path, state);
}

void CalDavSource::sendLooks(CalDavClient *client, QList<Folder> folders, QStringList errors,
                             std::function<void(const QStringList &errors)> done)
{
    if (folders.isEmpty()) {
        done(errors);
        return;
    }
    const Folder folder = folders.takeFirst();
    const State state = readState(folder.path);
    // Only what changed here, so a rename made elsewhere is not undone.
    const QString name = state.lookName ? readText(folder.path + u"/displayname"_s) : QString();
    const QColor color =
        state.lookColor ? QColor::fromString(readText(folder.path + u"/color"_s)) : QColor();
    const QPointer<CalDavSource> self(this);
    client->setLook(state.url, name, color,
                    [self, client, folder, folders, errors, done,
                     sent = state.look](const DavError &error) mutable {
                        if (!self)
                            return;
                        // Turned down, the server's own name and color come
                        // back with the listing; a change made meanwhile waits.
                        State now = readState(folder.path);
                        if (error && later(error)) {
                            errors << error.message;
                        } else if (now.look == sent) {
                            now.look = 0;
                            now.lookName = now.lookColor = false;
                            writeState(folder.path, now);
                            if (error) {
                                errors << error.message;
                                Q_EMIT self->errorOccurred(error.message);
                            }
                        }
                        self->sendLooks(client, folders, errors, done);
                    });
}

void CalDavSource::push(CalDavClient *client, const Folder &folder, Done done)
{
    pushNext(client, folder, {}, {}, done);
}

void CalDavSource::pushNext(CalDavClient *client, const Folder &folder, QSet<QString> blocked,
                            QStringList errors, Done done)
{
    State state = readState(folder.path);
    // A send that got no answer may still be working on the server: a second
    // copy would race it, and whichever landed last would win. Such a change
    // waits for a full read after its attempt expires; the rest goes meanwhile.
    QString fileName;
    for (const QString &candidate : state.pending.keys()) {
        const Waiting waiting = state.pending.value(candidate);
        if (blocked.contains(candidate))
            continue;
        if (waiting.inFlight > 0)
            continue;
        fileName = candidate;
        break;
    }
    if (fileName.isEmpty()) {
        done(errors.join(u'\n'));
        return;
    }
    const Waiting waiting = state.pending.value(fileName);
    const Remote remote = state.files.value(fileName);
    const QPointer<CalDavSource> self(this);
    // Sent, or settled another way: on to the next. A change made meanwhile
    // stays waiting, to go over the version just sent.
    const auto next = [self, client, folder, fileName, waiting, blocked, errors,
                       done](const Remote &now, bool gone) {
        if (!self)
            return;
        State state = readState(folder.path);
        if (state.pending.value(fileName).seq == waiting.seq)
            state.pending.remove(fileName);
        if (gone)
            state.files.remove(fileName);
        else
            state.files.insert(fileName, now);
        writeState(folder.path, state);
        self->pushNext(client, folder, blocked, errors, done);
    };
    // Turned down by the server: its copy stands, and the user hears why,
    // unless a newer change has been made since, which goes next.
    const auto refused = [self, client, folder, fileName, waiting, remote, blocked, errors,
                          done](const DavError &error) {
        if (!self)
            return;
        State state = readState(folder.path);
        if (state.pending.value(fileName).seq != waiting.seq) {
            self->pushNext(client, folder, blocked, errors, done);
            return;
        }
        state.pending.remove(fileName);
        writeState(folder.path, state);
        Q_EMIT self->errorOccurred(error.isConflict()
                                       ? tr("An event was changed elsewhere at the same time, "
                                            "so Callie kept that version.")
                                       : error.message);
        self->restore(client, folder, fileName, remote.href,
                      [self, client, folder, blocked, errors, done](const QString &) {
                          if (self)
                              self->pushNext(client, folder, blocked, errors, done);
                      });
    };
    // The server did not take it: one that never answered is held back so it
    // cannot race a second copy of itself; one that answered with a failure is
    // tried again next round. Either way the rest of the folder still goes.
    const auto failed = [self, client, folder, fileName, waiting, blocked, errors,
                         done](const QString &message, bool hold) {
        if (!self)
            return;
        if (hold) {
            State state = readState(folder.path);
            if (state.pending.contains(fileName)) {
                Waiting current = state.pending.value(fileName);
                current.sentSeq = waiting.seq;
                current.inFlight = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
                state.pending.insert(fileName, current);
                writeState(folder.path, state);
            }
            qCInfo(lcSync) << "no answer for" << fileName
                           << "- holding it back rather than sending it twice";
        } else {
            qCInfo(lcSync) << "could not send" << fileName << ":" << message;
        }
        QSet<QString> more = blocked;
        more.insert(fileName);
        QStringList all = errors;
        if (!all.contains(message))
            all << message;
        self->pushNext(client, folder, more, all, done);
    };
    if (waiting.removed) {
        if (!remote.href.isValid()) {
            next({}, true);
            return;
        }
        client->remove(remote.href, remote.etag,
                       [next, refused, failed, done](const DavError &error) {
                           if (!error)
                               next({}, true);
                           else if (later(error))
                               failed(error.message, error.unanswered());
                           else
                               refused(error);
                       });
        return;
    }
    QFile file(folder.path + u'/' + fileName);
    if (!file.open(QIODevice::ReadOnly)) {
        next(remote, false);
        return;
    }
    // New events go inside the calendar, whose address may lack its last slash.
    QUrl calendar = state.url;
    if (!calendar.path().endsWith(u'/'))
        calendar.setPath(calendar.path() + u'/');
    const QUrl href = remote.href.isValid() ? remote.href
                                            : calendar.resolved(QUrl(QString::fromLatin1(
                                                  QUrl::toPercentEncoding(fileName, "@._-"))));
    client->put(href, file.readAll(), remote.etag,
                [next, refused, failed, href](const QString &etag, const DavError &error) {
                    if (!error)
                        next({href, etag}, false);
                    else if (later(error))
                        failed(error.message, error.unanswered());
                    else
                        refused(error);
                });
}

void CalDavSource::restore(CalDavClient *client, const Folder &folder, const QString &fileName,
                           const QUrl &href, Done done)
{
    const QPointer<CalDavSource> self(this);
    const auto gone = [self, folder, fileName, done] {
        if (!self)
            return;
        QString error;
        self->removeFile(folder, fileName, &error);
        State state = readState(folder.path);
        state.files.remove(fileName);
        writeState(folder.path, state);
        Q_EMIT self->changed();
        done(error);
    };
    if (!href.isValid()) {
        gone();
        return;
    }
    client->fetch(readState(folder.path).url, {href},
                  [self, folder, fileName, href, done, gone](const QList<DavItem> &items,
                                                             const DavError &error) {
                      if (!self)
                          return;
                      if (error) {
                          done(error.message);
                          return;
                      }
                      if (items.isEmpty()) {
                          gone();
                          return;
                      }
                      QString problem;
                      self->writeFile(folder, fileName, items.first().data, &problem);
                      State state = readState(folder.path);
                      state.files.insert(fileName, {href, items.first().etag});
                      writeState(folder.path, state);
                      Q_EMIT self->changed();
                      done(problem);
                  });
}

void CalDavSource::pull(CalDavClient *client, const Folder &folder, bool fresh, Done done)
{
    const State state = readState(folder.path);
    const QPointer<CalDavSource> self(this);
    // For servers without sync tokens: every version there is, with apply
    // picking out what differs from the versions kept.
    const auto byVersions = [self, client, folder, done] {
        const State state = readState(folder.path);
        client->list(state.url, [self, client, folder, done](const QList<DavItem> &items,
                                                             const DavError &error) {
            if (!self)
                return;
            if (error) {
                done(error.message);
                return;
            }
            const State state = readState(folder.path);
            QSet<QString> there;
            for (const DavItem &item : items)
                there.insert(item.href.toString());
            QList<QUrl> removed;
            for (const Remote &remote : state.files) {
                if (!there.contains(remote.href.toString()))
                    removed << remote.href;
            }
            self->apply(client, folder, items, removed, {}, false, done);
        });
    };
    const QString token = fresh ? QString() : state.syncToken;
    client->changes(state.url, token,
                    [self, client, folder, done, byVersions, token,
                     fresh](const CalDavClient::Changes &changes, const DavError &error) {
                        if (!self)
                            return;
                        if (!error) {
                            // From no token, the answer is everything there is.
                            self->apply(client, folder, changes.changed, changes.removed,
                                        changes.token, token.isEmpty(), done);
                            return;
                        }
                        if (error.status == 0 || error.isAuth()) {
                            done(error.message);
                            return;
                        }
                        // A token the server has forgotten starts over; a server
                        // without tokens is compared by versions.
                        if (!token.isEmpty()) {
                            State state = readState(folder.path);
                            state.syncToken.clear();
                            writeState(folder.path, state);
                            self->pull(client, folder, fresh, done);
                            return;
                        }
                        byVersions();
                    });
}

void CalDavSource::apply(CalDavClient *client, const Folder &folder, const QList<DavItem> &changed,
                         QList<QUrl> removed, const QString &token, bool whole, Done done)
{
    State state = readState(folder.path);
    QHash<QString, QString> fileOf;
    for (auto it = state.files.cbegin(); it != state.files.cend(); ++it)
        fileOf.insert(it->href.toString(), it.key());
    if (whole) {
        QSet<QString> there;
        for (const DavItem &item : changed)
            there.insert(item.href.toString());
        for (const Remote &remote : state.files) {
            if (!there.contains(remote.href.toString()))
                removed << remote.href;
        }
    }
    // Only an expired unanswered attempt is reconciled from a full pull. Before
    // then an etag can be an intermediate DavMail version, so copies stay put.
    const auto hasNewer = [](const Waiting &waiting) {
        return expired(waiting) && waiting.sentSeq > 0 && waiting.seq != waiting.sentSeq;
    };
    QStringList movedOn;
    QStringList rebased;
    // Reconciled by taking the server's version, with the change kept aside to
    // go back to waiting: whether that version is Callie's own late write is
    // settled only once its copy comes down. Nothing reconciled is written to
    // state before then, so a fetch that never finishes leaves the change
    // waiting as it was.
    QHash<QString, Waiting> unproven;
    QHash<QString, Remote> previous;
    QHash<QString, Remote> observed;
    QSet<QString> dropped;
    for (const DavItem &item : changed) {
        // A change made here has no version to be looked up by until it has
        // reached the server once: an event made here that never got an answer
        // is found by the name its copy would have, the way the wanted loop
        // below finds copies of changes still waiting.
        const QString fileName = fileOf.value(item.href.toString(), fileNameOf(item.href));
        auto waiting = state.pending.find(fileName);
        if (fileName.isEmpty() || waiting == state.pending.end() || !expired(*waiting) ||
            movedOn.contains(fileName) || rebased.contains(fileName) || item.etag.isEmpty() ||
            state.files.value(fileName).etag == item.etag)
            continue;
        if (hasNewer(*waiting)) {
            state.files.insert(fileName, {item.href, item.etag});
            waiting->sentSeq = 0;
            waiting->inFlight = 0;
            rebased << fileName;
            continue;
        }
        previous.insert(fileName, state.files.value(fileName));
        unproven.insert(fileName, *waiting);
        observed.insert(fileName, {item.href, item.etag});
        movedOn << fileName;
    }
    for (const QUrl &href : removed) {
        const QString fileName = fileOf.value(href.toString());
        auto waiting = state.pending.find(fileName);
        if (fileName.isEmpty() || waiting == state.pending.end() || !expired(*waiting) ||
            movedOn.contains(fileName) || rebased.contains(fileName))
            continue;
        if (hasNewer(*waiting)) {
            state.files.remove(fileName);
            waiting->sentSeq = 0;
            waiting->inFlight = 0;
            rebased << fileName;
            continue;
        }
        const bool deleted = waiting->removed;
        previous.insert(fileName, state.files.value(fileName));
        unproven.insert(fileName, *waiting);
        dropped.insert(fileName);
        movedOn << fileName;
        // A delete that got no answer but landed late is the server agreeing
        // with what was asked; only an edit that found the event gone is a
        // change made elsewhere.
        if (deleted) {
            qCInfo(lcSync) << "a delete of" << fileName
                           << "got no answer but landed anyway; keeping it";
        } else {
            qCInfo(lcSync) << "the server dropped" << fileName
                           << "while a change waited here; keeping the server's version";
            Q_EMIT errorOccurred(tr(
                "An event was changed elsewhere at the same time, so Callie kept that version."));
        }
    }
    for (const QString &fileName : rebased)
        qCInfo(lcSync) << "the server moved after an unanswered send of" << fileName
                       << "while a newer change waited; keeping the newer change";
    // A newer edit during the fetch needs the observed version as its base.
    if (!rebased.isEmpty())
        writeState(folder.path, state);
    // Changes not sent yet stay as they are until they go, and what is kept
    // here at the same version, still on disk, needs nothing: a server that
    // lists everything, as DavMail does, is then not fetched in full again.
    QList<QUrl> wanted;
    for (const DavItem &item : changed) {
        const QString fileName = fileOf.value(item.href.toString(), fileNameOf(item.href));
        if (state.pending.contains(fileName) && !movedOn.contains(fileName))
            continue;
        const Remote kept = state.files.value(fileName);
        if (!movedOn.contains(fileName) && !item.etag.isEmpty() && kept.etag == item.etag &&
            QFile::exists(folder.path + u'/' + fileName))
            continue;
        wanted << item.href;
    }
    const auto restoreUnwritten = [previous, unproven](State &state, const QSet<QString> &applied,
                                                       bool rehold) {
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
            if (applied.contains(it.key()) || state.pending.contains(it.key()))
                continue;
            if (it->href.isValid())
                state.files.insert(it.key(), it.value());
            else
                state.files.remove(it.key());
            // A copy that never came down leaves the change as it was, so a
            // later round settles it rather than writing over it in silence.
            const auto waiting = unproven.constFind(it.key());
            if (waiting == unproven.cend())
                continue;
            Waiting back = *waiting;
            // The release after a read that counts as a success would send it
            // over a version never read, so it is held once more.
            if (rehold)
                back.inFlight = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
            state.pending.insert(it.key(), back);
        }
    };
    const QPointer<CalDavSource> self(this);
    client->fetch(state.url, wanted,
                  [self, folder, removed, token, done, fileOf, unproven, restoreUnwritten, movedOn,
                   observed, dropped](const QList<DavItem> &items, const DavError &error) {
                      if (!self)
                          return;
                      if (error) {
                          // The reconciled changes were never written to state:
                          // they wait as they were, and the next round tries again.
                          done(error.message);
                          return;
                      }
                      State state = readState(folder.path);
                      // The copy is in, so the reconciled changes take the server's
                      // version now. A newer edit made while it came down stays, to
                      // go over the version just observed.
                      for (const QString &fileName : movedOn) {
                          const auto waiting = state.pending.find(fileName);
                          if (waiting != state.pending.end()) {
                              if (waiting->seq != unproven.value(fileName).seq) {
                                  waiting->sentSeq = 0;
                                  waiting->inFlight = 0;
                              } else {
                                  state.pending.erase(waiting);
                              }
                          }
                          if (dropped.contains(fileName))
                              state.files.remove(fileName);
                          else
                              state.files.insert(fileName, observed.value(fileName));
                      }
                      QString problem;
                      QSet<QString> applied;
                      bool touched = false;
                      for (const DavItem &item : items) {
                          const QString fileName =
                              fileOf.value(item.href.toString(), fileNameOf(item.href));
                          if (state.pending.contains(fileName))
                              continue;
                          // What is kept here can already be the server's copy:
                          // a write of Callie's own that got no answer and landed
                          // late reads back as it went out. Such a copy is taken
                          // in silence, with nothing rewritten over it.
                          QFile kept(folder.path + u'/' + fileName);
                          QByteArray here =
                              kept.open(QIODevice::ReadOnly) ? kept.readAll() : QByteArray();
                          // What comes down is read out of XML, which folds line
                          // endings and trims; the copy kept here goes through the
                          // same before the two are compared.
                          here = here.replace("\r\n", "\n").replace('\r', '\n').trimmed();
                          const bool landed = here == item.data;
                          if (!landed) {
                              if (!self->writeFile(folder, fileName, item.data, &problem))
                                  continue;
                              touched = true;
                              if (unproven.contains(fileName)) {
                                  qCInfo(lcSync) << "the server changed" << fileName
                                                 << "while a change waited here; keeping the "
                                                    "server's version";
                                  Q_EMIT self->errorOccurred(
                                      tr("An event was changed elsewhere at the same time, so "
                                         "Callie kept that version."));
                              }
                          } else if (unproven.contains(fileName)) {
                              qCInfo(lcSync) << "a write of" << fileName
                                             << "got no answer but landed anyway; keeping it";
                          }
                          state.files.insert(fileName, {item.href, item.etag});
                          applied.insert(fileName);
                      }
                      for (const QUrl &href : removed) {
                          const QString fileName = fileOf.value(href.toString());
                          if (fileName.isEmpty() || state.pending.contains(fileName))
                              continue;
                          const bool present = QFile::exists(folder.path + u'/' + fileName);
                          if (self->removeFile(folder, fileName, &problem)) {
                              state.files.remove(fileName);
                              applied.insert(fileName);
                              if (present)
                                  touched = true;
                          }
                      }
                      restoreUnwritten(state, applied, problem.isEmpty());
                      if (!token.isEmpty())
                          state.syncToken = token;
                      writeState(folder.path, state);
                      if (touched)
                          Q_EMIT self->changed();
                      if (!items.isEmpty())
                          qCInfo(lcSync) << "fetched" << items.size() << "events from" << folder.id;
                      done(problem);
                  });
}

void CalDavSource::finish(const Account &account, const QString &error)
{
    const QString path = accountPath(account.id);
    AccountState state = readAccount(path);
    state.error = error;
    if (error.isEmpty())
        state.synced = QDateTime::currentDateTimeUtc();
    else
        qCInfo(lcSync) << "CalDAV" << account.id << "not synced:" << error;
    // Kept even before the first sync works, so the error has somewhere to live.
    if (std::ranges::any_of(m_accounts,
                            [&account](const Account &each) { return each.id == account.id; }) &&
        QDir().mkpath(path))
        writeAccount(path, state);
    m_running.remove(account.id);
    Q_EMIT statusChanged();
    next(account.id);
    if (m_running.isEmpty())
        Q_EMIT synced();
}

void CalDavSource::whenIdle(const QString &accountId, std::function<void()> work)
{
    if (m_running.contains(accountId) || m_changing.contains(accountId)) {
        m_waiting[accountId].append(std::move(work));
        return;
    }
    m_changing.insert(accountId);
    work();
}

void CalDavSource::doneChanging(const QString &accountId)
{
    m_changing.remove(accountId);
    // Removed meanwhile: what waited still answers, each finding no account.
    if (!hasAccount(accountId) && !m_waiting.contains(accountId))
        delete m_clients.take(accountId);
    next(accountId);
}

void CalDavSource::next(const QString &accountId)
{
    // Calendar changes go before a sync asked for meanwhile, which then sees them.
    if (const auto waiting = m_waiting.find(accountId); waiting != m_waiting.end()) {
        const std::function<void()> work = waiting->takeFirst();
        if (waiting->isEmpty())
            m_waiting.erase(waiting);
        m_changing.insert(accountId);
        work();
        return;
    }
    if (m_again.remove(accountId)) {
        const auto again = std::ranges::find(m_accounts, accountId, &Account::id);
        if (again != m_accounts.end())
            sync(*again);
    }
}

QDateTime CalDavSource::lastSynced() const
{
    QDateTime oldest;
    for (const Account &account : m_accounts) {
        const QDateTime synced = readAccount(accountPath(account.id)).synced;
        if (synced.isValid() && (!oldest.isValid() || synced < oldest))
            oldest = synced;
    }
    return oldest;
}

QString CalDavSource::lastError() const
{
    for (const Account &account : m_accounts) {
        if (const QString error = readAccount(accountPath(account.id)).error; !error.isEmpty())
            return u"%1: %2"_s.arg(account.id, error);
    }
    return {};
}

QVariantList CalDavSource::syncReport() const
{
    QVariantList report;
    for (const Account &account : m_accounts) {
        const AccountState state = readAccount(accountPath(account.id));
        report << QVariantMap{{u"account"_s, account.id},
                              {u"provider"_s, u"caldav"_s},
                              {u"lastSynced"_s, state.synced.toLocalTime()},
                              {u"error"_s, state.error},
                              {u"problems"_s, QStringList()}};
    }
    return report;
}

QStringList CalDavSource::waitingChanges() const
{
    QStringList waiting;
    for (const Folder &folder : folders()) {
        const State state = readState(folder.path);
        const qsizetype count = state.pending.size() + (state.look != 0 ? 1 : 0);
        if (count > 0)
            waiting << tr("%1 changes not sent yet to %2").arg(count).arg(folder.account);
    }
    return waiting;
}

CalDavSource::State CalDavSource::readState(const QString &folder)
{
    const QJsonObject json = readJson(folder + u'/' + kStateFile);
    State state;
    state.url = QUrl(json[u"url"].toString());
    state.writable = json[u"writable"].toBool(true);
    state.gone = json[u"gone"].toBool();
    state.syncToken = json[u"syncToken"].toString();
    state.listTag = json[u"listTag"].toString();
    state.pulledAt = QDateTime::fromString(json[u"pulledAt"].toString(), Qt::ISODate);
    state.look = json[u"look"].toInteger();
    state.lookName = json[u"lookName"].toBool();
    state.lookColor = json[u"lookColor"].toBool();
    const QJsonObject files = json[u"files"].toObject();
    for (auto it = files.begin(); it != files.end(); ++it)
        state.files.insert(it.key(), {QUrl(it->toObject()[u"href"].toString()),
                                      it->toObject()[u"etag"].toString()});
    const QJsonObject pending = json[u"pending"].toObject();
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        Waiting waiting{it->toObject()[u"removed"].toBool(), it->toObject()[u"seq"].toInteger(),
                        it->toObject()[u"sentSeq"].toInteger(),
                        it->toObject()[u"inFlight"].toInteger()};
        // State written before sentSeq existed held the sequence it sent.
        if (waiting.inFlight > 0 && waiting.sentSeq == 0)
            waiting.sentSeq = waiting.seq;
        state.pending.insert(it.key(), waiting);
    }
    state.seq = json[u"seq"].toInteger();
    return state;
}

void CalDavSource::writeState(const QString &folder, const State &state)
{
    QJsonObject files;
    for (auto it = state.files.cbegin(); it != state.files.cend(); ++it)
        files.insert(it.key(),
                     QJsonObject{{u"href"_s, it->href.toString()}, {u"etag"_s, it->etag}});
    QJsonObject pending;
    for (auto it = state.pending.cbegin(); it != state.pending.cend(); ++it)
        pending.insert(it.key(), QJsonObject{{u"removed"_s, it->removed},
                                             {u"seq"_s, it->seq},
                                             {u"sentSeq"_s, it->sentSeq},
                                             {u"inFlight"_s, it->inFlight}});
    writeJson(folder + u'/' + kStateFile, {{u"url"_s, state.url.toString()},
                                           {u"writable"_s, state.writable},
                                           {u"gone"_s, state.gone},
                                           {u"syncToken"_s, state.syncToken},
                                           {u"listTag"_s, state.listTag},
                                           {u"pulledAt"_s, state.pulledAt.toString(Qt::ISODate)},
                                           {u"files"_s, files},
                                           {u"pending"_s, pending},
                                           {u"look"_s, state.look},
                                           {u"lookName"_s, state.lookName},
                                           {u"lookColor"_s, state.lookColor},
                                           {u"seq"_s, state.seq}});
}

CalDavSource::AccountState CalDavSource::readAccount(const QString &path)
{
    const QJsonObject json = readJson(path + u'/' + kAccountFile);
    AccountState state;
    state.server = json[u"server"].toString();
    state.home = QUrl(json[u"home"].toString());
    for (const QJsonValue &address : json[u"addresses"].toArray())
        state.addresses << address.toString();
    state.synced = QDateTime::fromString(json[u"synced"].toString(), Qt::ISODate);
    state.error = json[u"error"].toString();
    return state;
}

void CalDavSource::writeAccount(const QString &path, const AccountState &state)
{
    writeJson(path + u'/' + kAccountFile,
              {{u"server"_s, state.server},
               {u"home"_s, state.home.toString()},
               {u"addresses"_s, QJsonArray::fromStringList(state.addresses)},
               {u"synced"_s, state.synced.toString(Qt::ISODate)},
               {u"error"_s, state.error}});
}

} // namespace callie
