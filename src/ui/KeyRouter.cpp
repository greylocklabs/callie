#include "KeyRouter.h"

#include <QKeySequence>

using namespace Qt::StringLiterals;

namespace callie {

KeyRouter::KeyRouter(QObject *parent) : greylock::ui::KeyEngine(parent) {}

QList<KeyAction> KeyRouter::actions()
{
    return keyActionsFor(KeyAction::Where::App);
}

QVariantList KeyRouter::actionList()
{
    QVariantList list;
    for (const KeyAction &action : actions()) {
        QStringList keys;
        for (const QVariant &key : action.standard) {
            const QKeySequence sequence = key.typeId() == QMetaType::Int
                                              ? QKeySequence(QKeySequence::StandardKey(key.toInt()))
                                              : QKeySequence(key.toString());
            if (!sequence.isEmpty())
                keys << sequence.toString(QKeySequence::NativeText);
        }
        list << QVariantMap{{u"id"_s, action.id},
                            {u"label"_s, action.label},
                            {u"group"_s, action.group},
                            {u"standard"_s, action.standard},
                            {u"keys"_s, keys},
                            {u"vi"_s, action.vi},
                            {u"leader"_s, action.leader},
                            {u"inCard"_s, action.inCard}};
    }
    return list;
}

QString KeyRouter::leaderAction(const QString &key) const
{
    for (const KeyAction &action : actions()) {
        if (action.leader == key)
            return action.id;
    }
    return {};
}

QString KeyRouter::viAction(const QString &keys, bool *partial) const
{
    QString found;
    bool longer = false;
    for (const KeyAction &action : actions()) {
        if (action.vi == keys && found.isEmpty())
            found = action.id;
        else if (action.vi.size() > keys.size() && action.vi.startsWith(keys))
            longer = true;
    }
    if (partial)
        *partial = longer;
    return found;
}

} // namespace callie
