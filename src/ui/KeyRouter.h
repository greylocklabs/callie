#pragma once

#include "callie/KeyActions.h"
#include "greylock/ui/KeyEngine.h"

#include <QQmlEngine>
#include <QVariantList>

namespace callie {

/// Turns typed keys into Callie's actions. Standard shortcuts are left to QML's Shortcut, made
/// from actions(); in vi mode single keys act too, and the leader key starts a second key for the
/// commands that have none of their own.
class KeyRouter : public greylock::ui::KeyEngine
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit KeyRouter(QObject *parent = nullptr);

    [[nodiscard]] static QList<KeyAction> actions();
    /// actions() for QML: maps with the fields of KeyAction, plus `keys`, the
    /// standard shortcuts as the platform writes them.
    [[nodiscard]] static QVariantList actionList();

    [[nodiscard]] QVariantList keyActions() const override { return actionList(); }

protected:
    // From actions() rather than keyActions(), which writes out every shortcut on each key.
    [[nodiscard]] QString leaderAction(const QString &key) const override;
    [[nodiscard]] QString viAction(const QString &keys, bool *partial) const override;
};

} // namespace callie
