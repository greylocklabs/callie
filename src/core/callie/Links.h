#pragma once

#include <QUrl>

namespace callie {

/// Every release's notes, as the app's menu and the terminal calendar open them.
inline QUrl releaseNotesLink()
{
    return QUrl(QStringLiteral("https://github.com/greylocklabs/callie/blob/main/CHANGELOG.md"));
}

} // namespace callie
