# The QML files sit at this module's root, which is what Qt expects. Keeping
# them in a subdirectory would require a hand-written qmldir (policy QTP0004).
qt_add_qml_module(callieui
    URI Callie.Ui
    VERSION 1.0
    STATIC
    # qmllint and qmlls expect the output path to mirror the module URI.
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Callie/Ui
    # Theme exposes QColor properties; older qmllint only maps them to QML's
    # color type when QtQuick is a declared dependency.
    DEPENDENCIES QtQuick
    # The theme and components shared with Jot, which every file here sees without
    # importing it itself.
    IMPORTS Greylock.Ui
    SOURCES
        AccountsController.h
        AccountsController.cpp
        LocalController.h
        LocalController.cpp
        ExportController.h
        ExportController.cpp
        ServerCalendarsController.h
        ServerCalendarsController.cpp
        ImportController.h
        ImportController.cpp
        SubscriptionsController.h
        SubscriptionsController.cpp
        Clock.h
        Clock.cpp
        Composer.h
        Composer.cpp
        EventActions.h
        EventActions.cpp
        KeyRouter.h
        KeyRouter.cpp
        PointerWatch.h
        PointerWatch.cpp
        EventModelForeign.h
        Reminders.h
        Reminders.cpp
        CallOffer.h
        CallOffer.cpp
        StartAtLoginSetting.h
        SupportActions.h
        SupportActions.cpp
        ReleaseInfo.h
        ReleaseInfo.cpp
        AppTheme.h
        AppTheme.cpp
        DesktopTextScale.h
        DesktopTextScale.cpp
        ThemesController.h
        ThemesController.cpp
        WindowButtons.h
        WindowButtons.cpp
        Views.h
        Views.cpp
    QML_FILES
        Main.qml
        WeekView.qml
        MonthView.qml
        AgendaView.qml
        QuickAddPopup.qml
        Sidebar.qml
        EventBlock.qml
        EventTip.qml
        EventDetails.qml
        SelectableText.qml
        Stripes.qml
        CalendarMark.qml
        PillButton.qml
        StickerButton.qml
        CloseButton.qml
        DialogHeader.qml
        RoundPhoto.qml
        DangerButton.qml
        Logo.qml
        AboutDialog.qml
        WhatsNewDialog.qml
        MenuEntry.qml
        MenuCard.qml
        MoveChoice.qml
        DragPager.qml
        EventMover.qml
        Scrim.qml
        WhichKey.qml
        KeyHelp.qml
        AllDayChip.qml
        ZonePicker.qml
        TimePicker.qml
        Dropdown.qml
        PickerButton.qml
        LocalSection.qml
        CalDavCalendarList.qml
        CalDavForm.qml
        ImportDialog.qml
        ReportDialog.qml
        SubscribeDialog.qml
        SubscriptionsSection.qml
        DatePicker.qml
        CustomRepeat.qml
        SuggestionPopup.qml
        EventEditor.qml
        InvitesTray.qml
        CallCard.qml
        LookEditor.qml
        SearchPopup.qml
        UndoToast.qml
        UpdateDialog.qml
        SettingsDialog.qml
        AccountsSection.qml
        ThemeEditor.qml
)

qt_add_resources(callieui "callie_logo"
    PREFIX "/callie"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES "${PROJECT_SOURCE_DIR}/assets/logo.png"
)

target_include_directories(callieui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(callieui
    PUBLIC
        greylock::ui
        greylock_uiplugin
        Qt6::Quick
        Qt6::DBus
        calliecore
)
