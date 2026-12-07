#pragma once

#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

namespace callie {

/// Every release's notes, as the app's menu and the terminal calendar open them.
inline QUrl releaseNotesLink()
{
    return QUrl(QStringLiteral("https://github.com/greylocklabs/callie/blob/main/CHANGELOG.md"));
}

/// A mailto: link to `guests`, with `summary` as its subject; none without guests.
inline QUrl mailGuestsLink(const QStringList &guests, const QString &summary)
{
    if (guests.isEmpty())
        return {};
    QUrl url;
    url.setScheme(QStringLiteral("mailto"));
    url.setPath(guests.join(u','));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("subject"),
                       QString::fromUtf8(QUrl::toPercentEncoding(summary)));
    url.setQuery(query.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return url;
}

} // namespace callie
