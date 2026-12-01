#include "callie/PlaceSearch.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace callie {

namespace {

constexpr int kMinLetters = 3;
constexpr int kDaysAround = 365;

// "Name, 12 Street, City, Country", without what is missing or repeated.
QString labelOf(const QJsonObject &place)
{
    QStringList parts;
    const auto add = [&parts](const QString &part) {
        if (!part.isEmpty() && !parts.contains(part))
            parts << part;
    };
    add(place[u"name"].toString());
    const QString street = place[u"street"].toString();
    const QString number = place[u"housenumber"].toString();
    add(number.isEmpty() ? street : street.isEmpty() ? number : number + u' ' + street);
    add(place[u"city"].toString());
    add(place[u"country"].toString());
    return parts.join(u", "_s);
}

} // namespace

PlaceSearch::PlaceSearch(QObject *parent) : QObject(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(300);
    connect(&m_delay, &QTimer::timeout, this, &PlaceSearch::ask);
    connect(&m_reading, &QFutureWatcher<SourceSnapshot>::finished, this, [this] {
        // Most used first.
        QHash<QString, int> uses;
        for (const Event &e : m_reading.result().events) {
            const QString place = e.location.simplified();
            if (!place.isEmpty() && !place.startsWith(u"http"_s))
                ++uses[place];
        }
        m_past = uses.keys();
        std::sort(m_past.begin(), m_past.end(), [&uses](const QString &a, const QString &b) {
            return uses[a] != uses[b] ? uses[a] > uses[b] : a < b;
        });
        matchPast();
        if (!m_text.isEmpty())
            show();
    });
}

void PlaceSearch::setServer(const QUrl &url)
{
    m_server = url;
    // Turned off, nothing already waiting goes out.
    if (!m_server.isValid()) {
        m_delay.stop();
        if (m_reply)
            m_reply->abort();
        setSearching(false);
    }
}

void PlaceSearch::setSource(CalendarSource *source)
{
    if (m_source == source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    m_pastRead = false;
    if (m_source)
        connect(m_source, &CalendarSource::changed, this, [this] { m_pastRead = false; });
    Q_EMIT sourceChanged();
}

void PlaceSearch::search(const QString &text)
{
    m_text = text.trimmed();
    if (m_reply)
        m_reply->abort();
    if (m_text.isEmpty()) {
        clear();
        return;
    }
    // Read when first wanted, and again once the events change.
    if (!m_pastRead && m_source && !m_reading.isRunning()) {
        m_pastRead = true;
        const QDateTime now = QDateTime::currentDateTime();
        m_reading.setFuture(m_source->load(now.addDays(-kDaysAround), now.addDays(kDaysAround),
                                           QTimeZone::systemTimeZone()));
    }
    // OpenStreetMap's last places stay while it is asked again, so the list
    // does not empty and refill with every letter.
    const bool online = m_text.size() >= kMinLetters && m_server.isValid();
    if (!online)
        m_remote.clear();
    matchPast();
    show();
    if (online)
        m_delay.start();
    else
        m_delay.stop();
    setSearching(online);
}

void PlaceSearch::clear()
{
    m_delay.stop();
    if (m_reply)
        m_reply->abort();
    m_text.clear();
    m_pastMatches.clear();
    m_remote.clear();
    setSearching(false);
    if (m_results.isEmpty())
        return;
    m_results.clear();
    Q_EMIT resultsChanged();
}

void PlaceSearch::ask()
{
    QUrl url = m_server.resolved(QUrl(u"api/"_s));
    QUrlQuery query;
    query.addQueryItem(u"q"_s, m_text);
    query.addQueryItem(u"limit"_s, QString::number(kLimit));
    url.setQuery(query);
    QNetworkRequest request(url);
    // Photon's public server asks callers to say who they are.
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        u"Callie/%1 (https://callieapp.org)"_s.arg(QCoreApplication::applicationVersion()));
    QNetworkReply *reply = m_network.get(request);
    m_reply = reply;
    const QString asked = m_text;
    connect(reply, &QNetworkReply::finished, this, [this, reply, asked] {
        reply->deleteLater();
        // An answer to text since changed, or to a search asked again, is old,
        // and a canceled one is no answer.
        if (asked != m_text || m_delay.isActive() ||
            reply->error() == QNetworkReply::OperationCanceledError)
            return;
        setSearching(false);
        m_remote.clear();
        if (reply->error() != QNetworkReply::NoError) {
            show();
            return;
        }
        const QJsonArray features =
            QJsonDocument::fromJson(reply->readAll()).object()[u"features"].toArray();
        for (const QJsonValue &feature : features) {
            const QString label = labelOf(feature[u"properties"].toObject());
            if (!label.isEmpty() && !m_remote.contains(label))
                m_remote << label;
        }
        show();
    });
}

void PlaceSearch::setSearching(bool searching)
{
    if (m_searching == searching)
        return;
    m_searching = searching;
    Q_EMIT searchingChanged();
}

void PlaceSearch::matchPast()
{
    m_pastMatches.clear();
    for (const QString &place : std::as_const(m_past)) {
        if (place.contains(m_text, Qt::CaseInsensitive) && m_pastMatches.size() < kLimit)
            m_pastMatches << place;
    }
}

void PlaceSearch::show()
{
    QVariantList results;
    for (const QString &place : std::as_const(m_pastMatches))
        results << QVariantMap{{u"label"_s, place}, {u"past"_s, true}};
    for (const QString &place : std::as_const(m_remote)) {
        if (!m_pastMatches.contains(place))
            results << QVariantMap{{u"label"_s, place}, {u"past"_s, false}};
    }
    if (results == m_results)
        return;
    m_results = results;
    Q_EMIT resultsChanged();
}

} // namespace callie
