pragma ComponentBehavior: Bound
import Callie.Ui
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

/// Renames a calendar or an account in Callie, and recolors a calendar. A
/// CalDAV calendar takes the change to its server; for the others it stays on
/// this computer, and Google keeps its own names and colors.
Popup {
    id: root

    /// A calendar's id, or an account's when `account` is set.
    property string targetId
    property bool account: false
    property string name
    // A CalDAV calendar's color becomes its own at once, leaving no look.
    property string picked

    readonly property string chosenColor: Settings.calendarLooks[targetId] ? (
                                                                                 Settings.calendarLooks[targetId].color
                                                                                 || picked) : picked

    function editCalendar(id, name) {
        account = false
        picked = ""
        targetId = id
        root.name = name
        open()
    }

    function editAccount(id) {
        account = true
        targetId = id
        // A Microsoft account's key is not its name; its address is.
        root.name = Settings.accountNames[id] || id.replace(/^microsoft:/, "")
        open()
    }

    // Only a name the user typed is kept, so an unchanged one keeps following
    // the calendar's own if that is renamed later.
    function saveName() {
        if (field.text.trim() === name.trim())
            return
        if (account)
            Settings.setAccountName(targetId, field.text)
        else
            Settings.setCalendarName(targetId, field.text)
    }

    width: 300
    // Kept inside the window, however low the row it opens beside.
    margins: Theme.space3
    padding: Theme.space5
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Scrim {}
    onOpened: {
        field.text = name
        field.selectAll()
        field.forceActiveFocus()
    }
    // Leaving the box any way keeps what was typed.
    onClosed: saveName()

    background: Rectangle {
        radius: Theme.radiusXl
        color: Theme.surface
        border.color: Theme.border

        SoftShadow {
            anchors.fill: parent
            radius: parent.radius
        }
    }

    contentItem: Column {
        spacing: Theme.space4

        Item {
            width: parent.width
            height: lookClose.height

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.account ? qsTr("Account name") : qsTr("Calendar name")
                color: Theme.textFaint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textXs
                font.weight: Theme.weightHeavy
                font.letterSpacing: 0.6
            }
            CloseButton {
                id: lookClose
                anchors.right: parent.right
                onClicked: root.close()
            }
        }
        Field {
            id: field
            width: parent.width
            placeholderText: root.account ? root.targetId.replace(/^microsoft:/, "") : qsTr(
                                                "Its own name")
            Accessible.name: root.account ? qsTr("Account name") : qsTr("Calendar name")
            onAccepted: root.close()
        }
        // The id, for debugging, with developer mode on.
        Row {
            visible: Settings.developerMode
            width: parent.width
            spacing: Theme.space2

            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - copyId.width - parent.spacing
                text: root.targetId
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.textMuted
                font.family: Theme.monoFontFamily
                font.pixelSize: Theme.textXs
            }
            PillButton {
                id: copyId
                anchors.verticalCenter: parent.verticalCenter
                label: qsTr("Copy")
                Accessible.name: qsTr("Copy the id")
                onClicked: Support.copyText(root.targetId)
            }
        }

        Grid {
            visible: !root.account
            columns: 6
            spacing: Theme.space2

            Repeater {
                model: AppTheme.calendarPalette

                AbstractButton {
                    id: swatch

                    required property string modelData
                    readonly property bool chosen: root.chosenColor === modelData

                    width: Theme.space7
                    height: Theme.space7
                    Accessible.name: qsTr("Color %1").arg(modelData)
                    Accessible.checked: chosen
                    onClicked: {
                        root.picked = modelData
                        Settings.setCalendarColor(root.targetId, modelData)
                    }

                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                    }

                    background: Rectangle {
                        radius: Theme.radiusMd
                        color: AppTheme.calendarColor(swatch.modelData, AppTheme.calendar)
                        border.width: swatch.chosen || swatch.visualFocus ? 2 : 0
                        border.color: Theme.text
                    }
                    contentItem: Item {
                        Glyph {
                            anchors.centerIn: parent
                            visible: swatch.chosen
                            name: "check"
                            color: AppTheme.calendarInk(swatch.modelData, AppTheme.calendar)
                        }
                    }
                }
            }
        }

        StickerButton {
            visible: !root.account
            text: qsTr("Save as .ics")
            onClicked: {
                saveDialog.selectedFile = Exporter.suggestedFile(root.name)
                saveDialog.open()
            }
        }

        // Shown with a look to undo; a CalDAV calendar takes its look as its own.
        StickerButton {
            visible: root.account || Settings.calendarLooks[root.targetId] !== undefined
            text: root.account ? qsTr("Use the account's own name") : qsTr(
                                     "Use the calendar's own name and color")
            onClicked: {
                field.text = ""
                if (root.account)
                    Settings.setAccountName(root.targetId, "")
                else
                    Settings.resetCalendarLook(root.targetId)
                root.close()
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save the calendar")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "ics"
        nameFilters: [qsTr("Calendar files (*.ics)")]
        onAccepted: Exporter.save(root.targetId, "", selectedFile)
    }
}
