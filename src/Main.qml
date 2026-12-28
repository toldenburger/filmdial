import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win

    // A recipe's name behind a dot in its film's colour.
    component FilmChip: Rectangle {
        id: chip
        property int film: 0
        property string text: ""
        property color textColor: theme.foreground
        // Layouts round widths down to whole pixels, and a label short of a
        // fraction of one loses half its word.
        implicitWidth: Math.ceil(chipText.implicitWidth) + 30
        implicitHeight: 22
        radius: 11
        color: win.wash(0.08)
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8
                height: 8
                radius: 4
                color: win.filmColor(chip.film)
            }
            Label {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                id: chipText
                objectName: "chipText"
                width: Math.min(implicitWidth, chip.width - 30)
                text: chip.text
                elide: Text.ElideRight
                font.pixelSize: 12
                color: chip.textColor
            }
        }
    }

    // Who made a recipe, leading to the page it's from.
    component Credit: Label {
        textFormat: Text.PlainText  // names are never markup
        id: credit
        property var recipe: ({})
        readonly property string page: backend.webAddress(recipe.link || "")
        readonly property string site: page === "" ? "" : page.replace(/^https?:\/\/(www\.)?/, "").split("/")[0]
        visible: text !== ""
        text: recipe.maker ? (site ? qsTr("By %1, %2").arg(recipe.maker).arg(site) : qsTr("By %1").arg(recipe.maker)) : site
        font.pixelSize: 12
        font.underline: creditHover.hovered && page !== ""
        color: page !== "" ? theme.accent : win.muted
        elide: Text.ElideRight
        HoverHandler {
            id: creditHover
            cursorShape: credit.page !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
        TapHandler {
            enabled: credit.page !== ""
            onTapped: Qt.openUrlExternally(credit.page)
        }
        ToolTip.visible: creditHover.hovered && page !== ""
        ToolTip.delay: 500
        ToolTip.text: page
    }

    // Every button in the app. One primary at most per page or dialog;
    // `quiet` for the lesser ones, `danger` for what can't be undone.
    component ActionButton: Button {
        id: action
        property bool primary: false
        property bool quiet: false
        property bool danger: false
        property string hint: ""
        readonly property color ink: !enabled ? win.wash(0.38)
            : primary || checked ? theme.accentForeground
            : danger ? win.red : theme.foreground
        focusPolicy: Qt.NoFocus
        implicitHeight: 36
        implicitWidth: Math.max(36, Math.ceil(label.implicitWidth) + leftPadding + rightPadding)
        topInset: 0
        bottomInset: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: quiet ? 10 : 14
        rightPadding: leftPadding
        font.pixelSize: 13
        font.weight: Font.Medium
        background: Rectangle {
            radius: Math.min(8, theme.radius)
            color: (action.primary && action.enabled) || action.checked
                   ? (action.down ? Qt.darker(theme.accent, 1.2) : action.hovered ? Qt.lighter(theme.accent, 1.08) : theme.accent)
                   : win.wash(action.down ? 0.18 : action.hovered && action.enabled ? 0.13 : action.quiet ? 0 : 0.07)
            border.width: action.visualFocus ? 2 : 0
            border.color: action.primary ? theme.foreground : theme.accent
        }
        contentItem: Label {
            id: label
            text: action.text
            font: action.font
            color: action.ink
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        ToolTip.visible: hint !== "" && hovered
        ToolTip.delay: 500
        ToolTip.text: hint
    }

    // The box a value sits in, the same for lists and steppers.
    component FieldBox: Rectangle {
        property bool lit: false
        radius: Math.min(8, theme.radius)
        color: win.wash(0.05)
        border.width: 1
        border.color: lit ? theme.accent : win.wash(0.16)
    }
    component Picker: ComboBox {
        id: picker
        property int listWidth: 184
        implicitHeight: 36
        topInset: 0
        bottomInset: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: mirrored ? 32 : 12
        rightPadding: mirrored ? 12 : 32
        font.pixelSize: 13
        Material.roundedScale: theme.radius
        background: FieldBox { lit: picker.visualFocus || picker.popup.visible }
        contentItem: Label {
            text: picker.displayText
            font: picker.font
            color: picker.enabled ? theme.foreground : win.wash(0.38)
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            required property var modelData
            width: ListView.view ? ListView.view.width : 0
            height: 34
            text: picker.textRole ? modelData[picker.textRole] : modelData
            highlighted: picker.highlightedIndex === index
            background: Rectangle {
                radius: Math.min(4, theme.radius)
                color: win.wash(option.highlighted || option.hovered ? 0.10 : 0)
            }
            contentItem: Label {
                text: option.text
                font.pixelSize: 13
                font.weight: picker.currentIndex === option.index ? Font.DemiBold : Font.Normal
                color: picker.currentIndex === option.index ? theme.accent : theme.foreground
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }
        popup: Popup {
            y: picker.height + 4
            // A narrow field still opens a list wide enough to read.
            width: Math.max(picker.width, picker.listWidth)
            height: Math.min(options.contentHeight + 10, win.height - 120)
            margins: 8
            padding: 5
            background: Rectangle {
                color: theme.background
                border.color: win.wash(0.25)
                radius: Math.min(8, theme.radius)
            }
            contentItem: RowLayout {
                spacing: 2
                ListView {
                    id: options
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: optionsBar
                    model: picker.delegateModel
                    currentIndex: picker.highlightedIndex
                    highlightMoveDuration: 0
                }
                Scroller {
                    id: optionsBar
                    Layout.fillHeight: true
                }
            }
        }
    }
    // A folder on the Photos page: its name and what's in it.
    component FolderTile: AbstractButton {
        id: tile
        property var folder: ({})
        objectName: "folder:" + (folder.imported ? "" : folder.name)
        height: 60
        focusPolicy: Qt.NoFocus
        text: folder.imported ? qsTr("Imported photos") : folder.name
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: win.wash(tile.hovered ? 0.12 : 0.06)
        }
        contentItem: Item {
            Item {
                id: icon
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 30
                height: 24
                opacity: tile.folder.missing || (tile.folder.raws === 0 && tile.folder.folders === 0) ? 0.35 : 1
                Rectangle { width: 14; height: 8; radius: 2; color: theme.accent }
                Rectangle { y: 4; width: 30; height: 20; radius: 2; color: theme.accent }
            }
            Column {
                anchors.left: icon.right
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Label {
                    width: parent.width
                    text: tile.text
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideMiddle
                }
                Label {
                    width: parent.width
                    text: {
                        if (tile.folder.missing)
                            return qsTr("Not found")
                        const parts = []
                        if (tile.folder.raws > 0)
                            parts.push(qsTr("%Ln photos", "", tile.folder.raws))
                        if (tile.folder.folders > 0)
                            parts.push(qsTr("%Ln folders", "", tile.folder.folders))
                        return parts.length > 0 ? parts.join(" · ") : qsTr("No RAW photos")
                    }
                    font.pixelSize: 12
                    color: win.muted
                    elide: Text.ElideRight
                }
            }
        }
        ToolTip.visible: hovered && !folder.imported
        ToolTip.delay: 600
        ToolTip.text: folder.path || ""
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    component Step: Label {
        textFormat: Text.PlainText  // names are never markup
        property bool usable: true
        property bool hot: false
        width: 32
        height: 32
        font.pixelSize: 17
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: usable ? (hot ? theme.accent : theme.foreground) : win.wash(0.25)
    }
    // A few choices side by side, one click each.
    component Segments: Item {
        id: segments
        property var options: []
        property int currentIndex: -1
        signal activated(int index)
        implicitHeight: 28
        FieldBox { anchors.fill: parent }
        Row {
            anchors.fill: parent
            Repeater {
                model: segments.options
                delegate: AbstractButton {
                    id: segment
                    required property int index
                    required property var modelData
                    readonly property bool on: segments.currentIndex === index
                    objectName: "segment" + index
                    width: segments.width / segments.options.length
                    height: segments.height
                    focusPolicy: Qt.TabFocus
                    // "DR" is in the setting's name already.
                    text: modelData.text.replace(/^DR/, "")
                    onClicked: segments.activated(index)
                    background: Rectangle {
                        radius: Math.min(8, theme.radius)
                        color: segment.on ? theme.accent : win.wash(segment.hovered ? 0.10 : 0)
                        border.width: segment.visualFocus ? 2 : 0
                        border.color: theme.foreground
                    }
                    contentItem: Label {
                        text: segment.text
                        font.pixelSize: 12
                        font.weight: segment.on ? Font.DemiBold : Font.Normal
                        color: segment.on ? theme.accentForeground : theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
            }
        }
    }
    // A number to drag, filled from zero, so its sign shows at a glance.
    component Tuner: Slider {
        id: tuner
        // Its ends' colours, for a setting that moves between two.
        property color low: "transparent"
        property color high: "transparent"
        readonly property bool isTuner: true
        readonly property bool tinted: low.a > 0
        readonly property real zero: Math.max(0, Math.min(1, (0 - from) / (to - from)))
        function along(position) { return tuner.mirrored ? 1 - position : position }
        implicitHeight: 28
        padding: 0
        leftPadding: 7
        rightPadding: 7
        focusPolicy: Qt.TabFocus
        snapMode: Slider.SnapAlways
        background: Item {
            Rectangle {
                id: track
                x: tuner.leftPadding
                anchors.verticalCenter: parent.verticalCenter
                width: tuner.availableWidth
                height: 4
                radius: 2
                color: win.wash(0.16)
                gradient: tuner.tinted ? tint : null
                Gradient {
                    id: tint
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: tuner.mirrored ? tuner.high : tuner.low }
                    GradientStop { position: 1; color: tuner.mirrored ? tuner.low : tuner.high }
                }
                Rectangle {
                    readonly property real a: tuner.along(tuner.zero) * track.width
                    readonly property real b: tuner.along(tuner.position) * track.width
                    visible: !tuner.tinted
                    x: Math.min(a, b)
                    width: Math.abs(a - b)
                    height: 4
                    radius: 2
                    color: theme.accent
                }
                Rectangle {
                    x: tuner.along(tuner.zero) * track.width - 1
                    y: -3
                    width: 2
                    height: 10
                    color: win.wash(0.35)
                }
            }
        }
        handle: Rectangle {
            x: tuner.leftPadding + tuner.along(tuner.position) * tuner.availableWidth - width / 2
            y: (tuner.height - height) / 2
            width: 14
            height: 14
            radius: 7
            color: theme.foreground
            border.width: tuner.visualFocus || tuner.pressed || tuner.hovered ? 3 : 0
            border.color: theme.accent
        }
    }
    // Its mark reads on every accent, as Material's white one doesn't.
    component Tick: CheckBox {
        id: tick
        indicator: Rectangle {
            x: tick.mirrored ? tick.width - width - tick.rightPadding : tick.leftPadding
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            radius: Math.min(4, theme.radius)
            color: tick.checked ? theme.accent : "transparent"
            border.width: tick.visualFocus ? 2 : 1
            border.color: tick.visualFocus ? theme.foreground : tick.checked ? theme.accent : win.wash(0.5)
            Label {
                anchors.centerIn: parent
                visible: tick.checked
                text: "✓"
                font.pixelSize: 13
                font.bold: true
                color: theme.accentForeground
            }
        }
    }
    component Stepper: SpinBox {
        id: stepper
        signal typed(string text)
        implicitHeight: 32
        topInset: 0
        bottomInset: 0
        padding: 0
        font.pixelSize: 13
        background: FieldBox { lit: stepper.activeFocus }
        contentItem: TextInput {
            text: stepper.displayText
            font: stepper.font
            color: theme.foreground
            selectionColor: theme.accent
            selectedTextColor: theme.accentForeground
            selectByMouse: true
            readOnly: !stepper.editable
            validator: stepper.validator
            onTextEdited: stepper.typed(text)
            Keys.onEscapePressed: { text = Qt.binding(() => stepper.displayText); slotForm.forceActiveFocus() }
            // Whatever was typed gives way to the value it left.
            onEditingFinished: Qt.callLater(() => { if (stepper) text = Qt.binding(() => stepper.displayText) })
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        up.indicator: Step {
            x: stepper.mirrored ? 0 : stepper.width - width
            text: "+"
            usable: stepper.value < stepper.to
            hot: stepper.up.hovered
        }
        down.indicator: Step {
            x: stepper.mirrored ? stepper.width - width : 0
            text: "−"
            usable: stepper.value > stepper.from
            hot: stepper.down.hovered
        }
    }

    // A scroll bar that stays in sight while there is more than fits. It gets
    // a place beside its list, so it never covers anything.
    component Scroller: ScrollBar {
        id: scroller
        policy: size > 0 && size < 0.999 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        minimumSize: 0.08
        padding: 2
        contentItem: Rectangle {
            implicitWidth: 6
            implicitHeight: 6
            radius: Math.min(3, theme.radius)
            color: scroller.pressed ? theme.accent : win.wash(scroller.hovered ? 0.5 : 0.3)
        }
        background: Rectangle {
            radius: Math.min(5, theme.radius)
            color: win.wash(0.06)
        }
    }
    // The mouse wheel moves a film strip sideways.
    component StripWheel: WheelHandler {
        required property ListView strip
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => {
            const by = (event.angleDelta.y || event.angleDelta.x) * (win.rightToLeft ? -1 : 1)
            const end = strip.originX + Math.max(0, strip.contentWidth - strip.width)
            strip.contentX = Math.max(strip.originX, Math.min(end, strip.contentX - by))
        }
    }
    // A recipe's or slot's name.
    component NameField: TextField {
        id: named
        property string what: ""
        implicitHeight: 36
        topInset: 0
        bottomInset: 0
        topPadding: 0
        bottomPadding: 0
        leftPadding: 12
        rightPadding: 12
        verticalAlignment: TextInput.AlignVCenter
        font.pixelSize: 15
        font.weight: Font.DemiBold
        selectByMouse: true
        background: FieldBox { lit: named.activeFocus }
        Accessible.name: what
        ToolTip.visible: hovered && !activeFocus
        ToolTip.delay: 600
        ToolTip.text: what
        Label {
            anchors.fill: parent
            leftPadding: 12
            rightPadding: 12
            visible: named.text === ""
            verticalAlignment: Text.AlignVCenter
            text: named.what
            font.pixelSize: 15
            color: win.wash(0.5)
        }
    }

    // A star on a picture. The empty one shows where it can be of use.
    component StarButton: AbstractButton {
        id: starButton
        property bool on: false
        width: 32
        height: 32
        focusPolicy: Qt.NoFocus
        Accessible.name: ToolTip.text
        ToolTip.visible: hovered
        ToolTip.delay: 500
        ToolTip.text: on ? qsTr("Remove the star") : qsTr("Star this photo")
        background: Rectangle {
            radius: 16
            color: starButton.hovered ? "#d0000000" : "#90000000"
        }
        contentItem: Label {
            text: starButton.on ? "★" : "☆"
            font.pixelSize: 17
            color: starButton.on ? "#ffd34d" : "white"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    // A wastebasket, drawn: fonts have it in color or not at all.
    component TrashButton: ActionButton {
        id: trashButton
        implicitWidth: 36
        hint: qsTr("Move to the trash…")
        Accessible.name: hint
        contentItem: Item {
            Item {
                anchors.centerIn: parent
                width: 14
                height: 16
                Rectangle { x: 4.5; y: 0; width: 5; height: 2; color: trashButton.ink }
                Rectangle { x: 0; y: 2; width: 14; height: 1.5; color: trashButton.ink }
                Rectangle {
                    x: 1.5; y: 5; width: 11; height: 11
                    color: "transparent"
                    border.width: 1.5
                    border.color: trashButton.ink
                    Rectangle { x: 3.5; y: 3; width: 1; height: 5; color: trashButton.ink }
                    Rectangle { x: 6.5; y: 3; width: 1; height: 5; color: trashButton.ink }
                }
            }
        }
    }
    component AppDialog: Dialog {
        id: box
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        font.pixelSize: 13
        padding: 20
        topPadding: 0
        background: Rectangle {
            color: theme.background
            border.color: win.wash(0.2)
            radius: Math.min(12, theme.radius)
        }
        header: Label {
            text: box.title
            font.family: win.display
            font.pixelSize: 18
            padding: 20
            bottomPadding: 14
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
            LayoutMirroring.enabled: win.rightToLeft
        }
        Overlay.modal: Rectangle { color: "#99000000" }
    }
    // A dialog's buttons, at its end, the main one last.
    component DialogActions: Item {
        default property alias actions: actionRow.data
        implicitHeight: 72
        implicitWidth: actionRow.implicitWidth + 40
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true
        Separator { width: parent.width; height: 1 }
        RowLayout {
            id: actionRow
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
        }
    }
    component PaneTitle: Label {
        textFormat: Text.PlainText  // names are never markup
        font.family: win.display
        font.pixelSize: 16
        elide: Text.ElideRight
    }
    component Separator: Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: win.wash(0.10)
    }
    // Words over a picture.
    component Caption: Label {
        textFormat: Text.PlainText  // names are never markup
        padding: 6
        color: "white"
        font.pixelSize: 12
        background: Rectangle { color: "#99000000"; radius: Math.min(4, theme.radius) }
    }

    // What an empty page says: the icon, a title, a line, and the way out.
    component EmptyState: ColumnLayout {
        id: empty
        property string title: ""
        property string body: ""
        property string action: ""
        signal triggered()
        width: Math.min(parent.width - 64, 480)
        spacing: 12
        Image {
            Layout.alignment: Qt.AlignHCenter
            source: "qrc:/filmdial.svg"
            sourceSize: Qt.size(72, 72)
            opacity: 0.85
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: empty.title
            font.family: win.display
            font.pixelSize: 22
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: empty.body
            wrapMode: Text.Wrap
            color: win.muted
        }
        ActionButton {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            visible: empty.action !== ""
            text: empty.action
            onClicked: empty.triggered()
        }
    }
    width: 1240
    height: 800
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: "Filmdial"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // Many themes' own muted is too close to the background to read.
    readonly property color muted: Qt.rgba(theme.foreground.r * 0.68 + theme.background.r * 0.32,
                                           theme.foreground.g * 0.68 + theme.background.g * 0.32,
                                           theme.foreground.b * 0.68 + theme.background.b * 0.32, 1)
    readonly property color red: theme.colors.red || theme.accent
    // Titles and names of recipes, as on a camera's display. It has one
    // weight, and is sharpest at 11 and 22 pixels.
    FontLoader { id: displayFont; source: "qrc:/DepartureMono-Regular.otf" }
    readonly property string display: displayFont.name
    Binding { target: theme; property: "look"; value: backend.settings.look }
    readonly property color panel: theme.colors.lighter_background || theme.background
    readonly property bool canImport: backend.cardFound && backend.newCount > 0 && !backend.importing
    readonly property bool canSave: win.editor.dirty && (win.onRecipes || (backend.cameraMode === 1 && !backend.writing && !backend.converting))
    // "camera" shows its custom slots, "photos" the library, "recipes" the
    // saved recipes, "viewer" one photo and its conversions, and "four" one
    // photo in four recipes.
    property string page: "camera"
    // The slots and the saved recipes are edited on the same page.
    readonly property bool onRecipes: win.page === "recipes"
    readonly property bool editing: win.page === "camera" || win.onRecipes
    readonly property var editor: win.onRecipes ? backend.savedEditor : backend.editor
    readonly property var cards: win.onRecipes ? backend.savedCards : backend.slotCards
    readonly property bool canSend: backend.savedCards.length > 0 && backend.slotCards.length > 0
                                    && backend.cameraMode === 1 && !backend.writing && !backend.converting
    // Whether recipe `index` is among those searched for.
    // To the next one in the list as it is, searched or not.
    function stepRecipe(by) {
        for (let i = win.editor.current + by; i >= 0 && i < win.editor.names.length; i += by) {
            if (win.found(i)) {
                win.editor.current = i
                return
            }
        }
    }
    readonly property bool recipeInList: win.onRecipes && backend.savedCards.length > 0 && win.found(backend.savedEditor.current)
    function found(index) {
        const words = win.onRecipes && recipeSearch.visible ? recipeSearch.text.trim().toLowerCase() : ""
        if (words === "")
            return true
        const card = win.cards[index] || {}
        const text = ((win.editor.names[index] || "") + " " + (card.filmName || "") + " " + (card.maker || "")).toLowerCase()
        return words.split(/\s+/).every(word => text.indexOf(word) >= 0)
    }
    // The heading over a recipe: it's the first shown of the favorites, or of
    // the others. None without favorites.
    function headingOf(index) {
        if (!win.onRecipes || !win.cards.some(card => card.favorite))
            return ""
        const favorite = (win.cards[index] || {}).favorite === true
        for (let i = 0; i < index; ++i)
            if ((win.cards[i] || {}).favorite === favorite && win.found(i))
                return ""
        return favorite ? qsTr("Favorites") : qsTr("Other recipes")
    }
    // The list stays where it was scrolled to while a recipe changes place.
    function toggleFavorite(index) {
        const y = slotList.contentY
        backend.toggleFavorite(index)
        slotList.forceLayout()
        slotList.contentY = Math.max(slotList.originY, Math.min(y, slotList.originY + slotList.contentHeight - slotList.height))
    }
    function saveEdits() {
        if (win.onRecipes)
            backend.updateRecipe()
        else
            backend.saveSlot()
    }
    // The render on screen can be saved, or the camera can make one to save.
    readonly property bool canKeep: !backend.previewSaving && (win.canPreview || (backend.previewPicture !== "" && !backend.previewStale))
    readonly property bool canConvert: backend.viewingRaw && backend.cameraMode === 1 && !backend.converting
                                       && !backend.writing && backend.convertNames.length > 0
    // Each film simulation's colour, for its chip: warm negatives amber,
    // chromes teal, slides saturated, monochrome greys. Same in every theme,
    // as a film's look doesn't change with it.
    function filmColor(film) {
        switch (film) {
        case 1: return "#5b8def"   // Provia
        case 2: return "#d9467a"   // Velvia
        case 3: return "#e79bb0"   // Astia
        case 4: return "#c98b6b"   // Pro Neg. Hi
        case 5: return "#b8a48f"   // Pro Neg. Std
        case 10: return "#a57c52"  // Sepia
        case 11: return "#4fb3a9"  // Classic Chrome
        case 16: return "#6fa3a0"  // Eterna
        case 17: return "#f0a23b"  // Classic Neg.
        case 18: return "#8fa6a3"  // Eterna Bleach Bypass
        case 19: return "#e0864a"  // Nostalgic Neg.
        case 20: return "#7fbf6a"  // Reala Ace
        }
        if (film >= 12 && film <= 15) return "#6f6f78"  // Acros
        if (film >= 6 && film <= 9) return "#9a9a9a"    // Monochrome
        return win.muted
    }
    // A photo's small copy, for where it's shown small: quick to read.
    readonly property string smallPictures: backend.smallPictures(win)
    function small(picture) { return picture ? win.smallPictures + encodeURIComponent(picture) : "" }
    // Stands in for a tile whose row is changing.
    readonly property var noPhoto: ({ path: "", name: "", label: "", film: 0, details: [], conversions: 0, picture: "", time: "" })
    // A wash of the foreground, for chips and pills on any theme.
    function wash(alpha) { return Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, alpha) }

    // The preview can render: a test RAF, a slot, and the camera in RAW CONV.
    readonly property bool canPreview: backend.previewRaw !== "" && win.editor.names.length > 0
                                       && backend.cameraMode === 1
    readonly property string previewStatus: {
        if (backend.previewRaw === "")
            return ""
        if (backend.previewing)
            return qsTr("Rendering on the camera…")
        if (backend.cameraMode !== 1)
            return backend.cameraMode === 0 ? qsTr("Connect the camera in USB RAW CONV. mode to preview")
                                            : qsTr("Set the camera to USB RAW CONV. to preview")
        if (backend.previewPicture === "")
            return backend.livePreview ? qsTr("Starting…") : qsTr("Press Render")
        return backend.previewStale ? qsTr("Changed since this render") : qsTr("Up to date")
    }
    // A narrow window has room for the settings alone.
    readonly property bool showPreview: win.width >= 860
    // The backend renders only while someone can see it.
    Binding { target: backend; property: "previewShown"; value: win.editing && win.showPreview }
    Binding { target: backend; property: "previewSaved"; value: win.onRecipes }

    // Single-key shortcuts are off while the slot name has the keyboard.
    readonly property var focused: win.activeFocusItem
    readonly property bool typing: win.focused !== null && win.focused.cursorPosition !== undefined
    // The arrow keys move a slider that Tab went to, not the test photo.
    readonly property bool tuning: win.focused !== null && win.focused.isTuner === true
    // Space presses a button that Tab went to.
    readonly property bool onButton: win.focused !== null && win.focused.clicked !== undefined
    property bool quitting: false
    // Tab may go to a control scrolled out of sight.
    function reveal(view) {
        const at = win.focused
        for (let i = at; i; i = i.parent) {
            if (i !== view.contentItem)
                continue
            const y = at.mapToItem(view.contentItem, 0, 0).y, top = view.originY || 0
            if (y < view.contentY)
                view.contentY = Math.max(top, y - 12)
            else if (y + at.height > view.contentY + view.height)
                view.contentY = Math.min(top + view.contentHeight - view.height, y + at.height + 12 - view.height)
            return
        }
    }
    onFocusedChanged: {
        if (settingsDialog.opened)
            win.reveal(settingsView)
        else if (win.editing)
            win.reveal(slotForm)
    }

    // One line on what the camera is doing, in the top bar.
    // qsTr bindings re-render on a language switch by themselves.
    readonly property string cameraStatus: {
        if (win.page === "four")
            return backend.cameraMode === 1 ? qsTr("Camera connected")
                 : backend.cameraMode === 0 ? qsTr("Connect the camera in USB RAW CONV. mode to preview")
                                            : qsTr("Set the camera to USB RAW CONV. to preview")
        if ((win.page === "viewer" || win.page === "crop") && backend.viewingRaw) {
            if (backend.converting)
                return qsTr("Converting on the camera…")
            return backend.cameraMode === 1 ? qsTr("Camera connected") : qsTr("Set the camera to USB RAW CONV. to convert")
        }
        if (win.editing && !backend.importing && !backend.cardFound) {
            if (backend.writing)
                return qsTr("Saving to the camera…")
            return backend.cameraMode === 1 ? qsTr("Camera connected")
                 : backend.cameraMode === 0 ? qsTr("No camera connected") : qsTr("Set the camera to USB RAW CONV. to save recipes")
        }
        if (backend.importing)
            return qsTr("Importing %1 of %2").arg(backend.importDone).arg(backend.importTotal)
        if (backend.cardFound)
            return backend.newCount > 0 ? qsTr("%Ln new photos on the card", "", backend.newCount)
                                        : qsTr("Card up to date · %Ln photos", "", backend.cardCount)
        if (backend.cameraMode === 2)
            return qsTr("Opening the camera's card…")
        if (backend.cameraMode === 1)
            return qsTr("Set the camera to USB CARD READER to import")
        return qsTr("Connect the camera in USB CARD READER mode to import")
    }
    // Where that is in the camera's menu, on hovering the line.
    readonly property string cameraHint: {
        if (backend.cardFound || backend.importing)
            return ""
        if (win.page === "photos")
            return qsTr("On the camera, set PC CONNECTION MODE to USB CARD READER")
        return backend.cameraMode === 1 ? "" : qsTr("On the camera, set PC CONNECTION MODE to USB RAW CONV./BACKUP RESTORE")
    }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: win.close() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: win.page = "camera" }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: win.page = "photos" }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: win.page = "recipes" }
    Shortcut { sequence: "Space"; enabled: !win.typing && !win.onButton && win.canImport; onActivated: backend.importNew() }
    Shortcut { sequence: "Home"; enabled: win.page === "photos"; onActivated: rows.positionViewAtBeginning() }
    Shortcut { sequence: "End"; enabled: win.page === "photos"; onActivated: rows.positionViewAtEnd() }
    Shortcut { sequence: "PgDown"; enabled: win.page === "photos"; onActivated: rows.flick(0, -2500) }
    Shortcut { sequence: "PgUp"; enabled: win.page === "photos"; onActivated: rows.flick(0, 2500) }
    Shortcut { sequence: "Ctrl+F"; enabled: win.onRecipes && recipeSearch.visible; onActivated: recipeSearch.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+PgUp"; enabled: win.editing; onActivated: win.stepRecipe(-1) }
    Shortcut { sequence: "Ctrl+PgDown"; enabled: win.editing; onActivated: win.stepRecipe(1) }
    Shortcut { sequence: "Ctrl+S"; enabled: win.editing && win.canSave; onActivated: win.saveEdits() }
    Shortcut { sequence: "Ctrl+Return"; enabled: win.onRecipes && win.canSend; onActivated: sendDialog.open() }
    Shortcut { sequence: "F"; enabled: win.recipeInList && !win.typing; onActivated: win.toggleFavorite(backend.savedEditor.current) }
    Shortcut { sequence: "Ctrl+D"; enabled: win.page === "camera" && backend.editor.names.length > 0; onActivated: backend.saveSlotAsRecipe() }
    Shortcut { sequence: "Delete"; enabled: win.recipeInList && !win.typing; onActivated: deleteDialog.open() }
    // A Mac laptop has no Delete key; there Command with Backspace deletes.
    Shortcut { sequence: "Ctrl+Backspace"; enabled: backend.mac && win.recipeInList && !win.typing; onActivated: deleteDialog.open() }
    Shortcut { sequence: "Ctrl+R"; enabled: win.editing && win.canPreview && !backend.previewing; onActivated: backend.renderPreview() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: win.editing && win.canKeep; onActivated: win.savePhoto() }
    Shortcut { sequence: "Ctrl+V"; enabled: win.editing && !win.typing && !pasteDialog.visible; onActivated: pasteDialog.open() }
    // What Omarchy's Super+V sends.
    Shortcut { sequence: "Shift+Ins"; enabled: win.editing && !win.typing && !pasteDialog.visible; onActivated: pasteDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+C"; enabled: win.recipeInList; onActivated: cardDialog.open() }
    Shortcut { sequence: "Ctrl+Z"; enabled: win.editing && win.editor.dirty; onActivated: win.editor.revert() }
    Shortcut { sequence: "Escape"; enabled: win.page === "viewer"; onActivated: win.page = "photos" }
    Shortcut { sequence: "Escape"; enabled: win.page === "photos" && win.selection.length > 0; onActivated: win.selection = [] }
    Shortcut { sequence: "Escape"; enabled: win.page === "photos" && win.selection.length === 0 && backend.photos.filtered; onActivated: win.showRecipe("") }
    Shortcut { sequence: "F"; enabled: !win.typing && win.subject.length > 0; onActivated: backend.toggleStars(win.subject) }
    Shortcut { sequence: "Delete"; enabled: !win.typing && win.subject.length > 0 && !backend.trashing; onActivated: win.askTrash() }
    Shortcut { sequence: "Ctrl+Backspace"; enabled: backend.mac && !win.typing && win.subject.length > 0 && !backend.trashing; onActivated: win.askTrash() }
    Shortcut { sequences: ["Backspace", "Alt+Up"]; enabled: win.page === "photos" && !win.typing && backend.place !== ""; onActivated: win.goUp() }
    Shortcut { sequence: "Ctrl+A"; enabled: win.page === "photos" && !win.typing; onActivated: win.selection = backend.photos.paths() }
    Shortcut { sequence: "Ctrl+E"; enabled: win.page === "photos" && win.selection.length > 0 && !backend.exporting; onActivated: exportDialog.open() }
    Shortcut { sequence: "Ctrl+Return"; enabled: win.page === "photos" && win.selection.length > 0 && !backend.converting; onActivated: convertDialog.open() }
    Shortcut { sequence: "Ctrl+O"; enabled: win.page === "photos"; onActivated: backend.chooseFolder() }
    Shortcut { sequence: "T"; enabled: !win.typing && win.triable !== ""; onActivated: win.tryOn(win.triable) }
    Shortcut { sequence: "4"; enabled: !win.typing && win.fourable !== ""; onActivated: win.openFour(win.fourable) }
    Shortcut { sequence: "Escape"; enabled: win.page === "four"; onActivated: win.page = win.fourFrom }
    Shortcut { sequence: "S"; enabled: win.page === "four" && four.canShuffle; onActivated: four.shuffle() }
    Shortcut { sequence: "Left"; enabled: win.page === "four"; onActivated: four.step(win.rightToLeft ? 1 : -1) }
    Shortcut { sequence: "Right"; enabled: win.page === "four"; onActivated: four.step(win.rightToLeft ? -1 : 1) }
    Shortcut { sequence: "Up"; enabled: win.page === "four"; onActivated: four.step(-2) }
    Shortcut { sequence: "Down"; enabled: win.page === "four"; onActivated: four.step(2) }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: win.page === "four" && four.canSave; onActivated: four.save() }
    Shortcut { sequence: "Left"; enabled: win.editing && !win.typing && !win.tuning; onActivated: backend.stepRaw(-1) }
    Shortcut { sequence: "Right"; enabled: win.editing && !win.typing && !win.tuning; onActivated: backend.stepRaw(1) }
    Shortcut { sequence: "R"; enabled: win.page === "viewer" && win.croppable; onActivated: win.openCrop() }
    Shortcut { sequence: "Escape"; enabled: win.page === "crop"; onActivated: win.page = "viewer" }
    Shortcut { sequences: ["Return", "Enter"]; enabled: win.page === "crop" && !win.typing && cropPage.canSave; onActivated: backend.saveCrop() }
    Shortcut { sequence: "X"; enabled: win.page === "crop" && !win.typing; onActivated: backend.crop.turn() }
    Shortcut { sequence: "0"; enabled: win.page === "crop" && !win.typing; onActivated: backend.crop.reset() }
    Shortcut { sequence: "Left"; enabled: win.page === "crop" && !win.typing; onActivated: backend.crop.angle -= 0.1 }
    Shortcut { sequence: "Right"; enabled: win.page === "crop" && !win.typing; onActivated: backend.crop.angle += 0.1 }
    Shortcut { sequence: "Left"; enabled: win.page === "viewer"; onActivated: viewer.current = Math.max(0, viewer.current - 1) }
    Shortcut { sequence: "Right"; enabled: win.page === "viewer"; onActivated: viewer.current = Math.min(backend.versions.length - 1, viewer.current + 1) }
    Shortcut { sequence: "C"; enabled: win.page === "viewer" && !win.typing; onActivated: win.compareVersions(!viewer.compare) }
    Shortcut { sequence: "Z"; enabled: win.page === "viewer" && !win.typing; onActivated: stage.toggleFull(stage.width / 2, stage.height / 2) }
    Shortcut { sequences: ["+", "="]; enabled: win.page === "viewer" && !win.typing; onActivated: stage.zoomTo(stage.zoom * 1.25, stage.width / 2, stage.height / 2) }
    Shortcut { sequence: "-"; enabled: win.page === "viewer" && !win.typing; onActivated: stage.zoomTo(stage.zoom * 0.8, stage.width / 2, stage.height / 2) }
    Shortcut { sequence: "0"; enabled: win.page === "viewer" && !win.typing; onActivated: stage.zoomTo(1, stage.width / 2, stage.height / 2) }
    Shortcut { sequence: "Ctrl+Return"; enabled: win.page === "viewer" && win.canConvert && convertSlot.currentIndex >= 0; onActivated: win.convertViewed() }

    // The photos picked in the library, by path, for exporting. Reassigned
    // whole on every change, so bindings on it update.
    property var selection: []
    property string anchorPath: ""
    function isSelected(path) { return win.selection.indexOf(path) >= 0 }
    // Ctrl toggles one photo, Shift takes the run from the last one picked.
    function pick(path, modifiers) {
        if (modifiers & Qt.ShiftModifier && win.anchorPath !== "") {
            const all = backend.photos.paths()
            const a = all.indexOf(win.anchorPath), b = all.indexOf(path)
            if (a >= 0 && b >= 0) {
                const run = all.slice(Math.min(a, b), Math.max(a, b) + 1)
                win.selection = win.selection.concat(run.filter(p => !win.isSelected(p)))
                return
            }
        }
        win.selection = win.isSelected(path) ? win.selection.filter(p => p !== path) : win.selection.concat([path])
        win.anchorPath = path
    }

    // The photos a recipe was used on, or every photo with an empty name.
    function showRecipe(name) {
        win.selection = []
        backend.photos.recipe = name
        win.page = "photos"
        rows.positionViewAtBeginning()
    }
    function showStarred() {
        win.selection = []
        backend.photos.starred = true
        rows.positionViewAtBeginning()
    }
    // The photo open, or the ones picked; for the trash, the version shown.
    readonly property var subject: win.page === "viewer" ? [backend.viewing] : win.page === "photos" ? win.selection : []
    function askTrash() {
        const version = win.page === "viewer" && viewer.current > 0
        trashDialog.paths = version ? [viewer.shown.path] : win.subject
        trashDialog.version = version
        trashDialog.open()
    }
    Connections {
        target: backend
        function onViewingTrashed() {
            if (win.page === "viewer")
                win.page = "photos"
            backend.viewing = ""
        }
    }

    // Into a folder on the Photos page, or back out of it.
    function openPlace(place) {
        win.selection = []
        win.anchorPath = ""
        backend.openPlace(place)
        rows.positionViewAtBeginning()
    }
    function goUp() {
        win.openPlace(backend.trail.length > 1 ? backend.trail[backend.trail.length - 2].path : "")
    }

    // From a photo to the recipes, to see them on it.
    function tryOn(path) {
        if (!backend.tryOn(path))
            return
        win.selection = []
        win.page = backend.savedCards.length > 0 ? "recipes" : "camera"
    }
    readonly property string triable: {
        if (!win.showPreview)
            return ""  // no room to see it
        const path = win.page === "viewer" ? backend.viewing
                   : win.page === "photos" && win.selection.length === 1 ? win.selection[0] : ""
        return path !== "" && backend.rawsOf([path]).length > 0 ? path : ""
    }

    // One photo in four recipes, from wherever it was picked.
    property string fourFrom: "photos"
    function openFour(path) {
        if (!backend.openFour(path))
            return
        win.fourFrom = win.page
        four.chosen = -1
        win.page = "four"
    }
    readonly property string fourable: {
        const path = win.page === "viewer" ? backend.viewing
                   : win.page === "photos" && win.selection.length === 1 ? win.selection[0] : ""
        return path !== "" && backend.convertNames.length > 1 && backend.rawsOf([path]).length > 0 ? path : ""
    }

    // Opened with a photo: show it.
    Component.onCompleted: {
        const start = backend.settings.startPage
        win.page = backend.viewing !== "" ? "viewer" : start === "last" ? backend.settings.lastPage : start
        win.started = true
        win.introduce = win.greets && backend.viewing === "" && !backend.settings.introduced
    }
    property bool started: false
    onPageChanged: {
        if (win.page !== "four") {
            backend.stopSuggesting()
            backend.four.close()
        }
        if (win.started && win.page !== "viewer" && win.page !== "four" && win.page !== "crop")
            backend.settings.lastPage = win.page
    }

    readonly property string lookNote: {
        const look = backend.settings.look
        return look === "darkroom" ? qsTr("Greys only, so nothing colors how you see the photo.")
             : look === "desktop" ? qsTr("Follows your desktop's theme.") : ""
    }

    // A folder as people write it.
    function shortPath(path) {
        const home = backend.home
        return path === home || path.startsWith(home + "/") ? "~" + path.slice(home.length) : path
    }
    // Calls save(folder) with where photos go, empty for beside the RAF,
    // asking first unless there's a default. A default folder that has gone
    // is asked about too, before the camera spends its time.
    function saveTo(action, save) {
        const place = backend.settings.convertPlace
        if (place === "beside")
            save("")
        else if (place === "folder" && backend.isFolder(backend.settings.convertFolder))
            save(backend.settings.convertFolder)
        else
            placeDialog.ask(action, save)
    }
    readonly property bool croppable: !!viewer.shown.picture && !backend.cropping
    function openCrop() {
        if (backend.openCrop(viewer.current))
            win.page = "crop"
    }
    // The copy comes into view when it's there.
    Connections {
        target: backend
        function onCropSaved(path) {
            const at = backend.versions.findIndex(version => version.path === path)
            if (win.page === "crop" && at >= 0) {
                viewer.compare = false
                viewer.current = at
                win.page = "viewer"
            }
        }
    }
    // As shot against itself shows nothing, so it goes to the newest version.
    function compareVersions(on) {
        if (on && viewer.current === 0)
            viewer.current = backend.versions.length - 1
        viewer.compare = on
    }
    function savePhoto() { win.saveTo(qsTr("Save"), folder => backend.savePreview(folder)) }
    function convertViewed() {
        const recipe = convertSlot.currentIndex
        win.saveTo(qsTr("Convert"), folder => backend.convertViewing(recipe, folder))
    }

    readonly property bool unsaved: backend.editor.anyDirty || backend.savedEditor.anyDirty
    readonly property bool unfinished: backend.convertTotal > 0 || backend.previewSaving
    // Nothing left to ask about.
    onUnfinishedChanged: if (!unfinished && !unsaved && quitDialog.opened) quitDialog.close()
    // Unsaved recipe changes, and photos still to convert, are asked about
    // before quitting.
    onClosing: (close) => {
        if ((win.unsaved || win.unfinished) && !win.quitting) {
            close.accepted = false
            quitDialog.open()
        } else {
            backend.windowClosed()
        }
    }
    // The first time, or again while an import was still going on.
    onVisibleChanged: if (visible) { win.quitting = false; backend.windowShown() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // The camera, what it's doing, and the page's main action.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                color: win.panel

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 16

                    Row {
                        spacing: 10
                        Image {
                            anchors.verticalCenter: parent.verticalCenter
                            source: "qrc:/filmdial.svg"
                            sourceSize: Qt.size(28, 28)
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Filmdial"
                            font.family: win.display
                            font.pixelSize: 22
                        }
                    }
                    TabBar {
                        id: tabs
                        objectName: "tabs"
                        // The viewer belongs to Photos.
                        currentIndex: win.page === "camera" ? 0 : win.onRecipes ? 2 : 1
                        contentHeight: 56
                        background: null
                        TabButton { text: qsTr("Camera"); width: implicitWidth; focusPolicy: Qt.NoFocus; onClicked: win.page = "camera" }
                        TabButton { text: qsTr("Photos"); width: implicitWidth; focusPolicy: Qt.NoFocus; onClicked: win.page = "photos" }
                        TabButton { text: qsTr("Recipes"); width: implicitWidth; focusPolicy: Qt.NoFocus; onClicked: win.page = "recipes" }
                    }
                    // The camera's state, and the one thing it can ask for.
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            width: Math.min(parent.width, statusText.implicitWidth + 40)
                            height: 28
                            radius: 14
                            color: win.wash(0.07)
                            Rectangle {
                                id: statusDot
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                width: 8
                                height: 8
                                radius: 4
                                color: backend.cardFound || (backend.cameraMode === 1 && win.cameraHint === "") ? (theme.colors.green || theme.accent)
                                     : backend.cameraMode > 0 ? (theme.colors.yellow || theme.accent) : win.wash(0.4)
                            }
                            Label {
                                id: statusText
                                objectName: "status"
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: statusDot.right
                                anchors.leftMargin: 8
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                text: win.cameraStatus
                                elide: Text.ElideRight
                                font.pixelSize: 12
                                color: backend.cardFound || backend.cameraMode > 0 ? theme.foreground : win.muted
                            }
                            HoverHandler { id: statusHover }
                            ToolTip.visible: statusHover.hovered && (win.cameraHint !== "" || statusText.truncated)
                            ToolTip.delay: 300
                            ToolTip.text: (statusText.truncated ? win.cameraStatus + (win.cameraHint !== "" ? "\n" : "") : "") + win.cameraHint
                        }
                    }
                    ActionButton {
                        objectName: "importButton"
                        // Only there while a card is: a greyed-out button says nothing.
                        visible: backend.cardFound
                        text: qsTr("Import")
                        enabled: win.canImport
                        primary: true
                        onClicked: backend.importNew()
                    }
                    ActionButton {
                        objectName: "settingsButton"
                        id: settingsButton
                        quiet: true
                        implicitWidth: 36
                        // Drawn: fonts only have the gear as a colored emoji.
                        contentItem: Item {
                            Repeater {
                                model: [0.7, 0.25, 0.6]
                                delegate: Rectangle {
                                    required property int index
                                    required property real modelData
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: parent.height / 2 - 6 + index * 5
                                    width: 16
                                    height: 2
                                    color: settingsButton.ink
                                    Rectangle {
                                        x: parent.modelData * parent.width - 2
                                        y: -1
                                        width: 4
                                        height: 4
                                        radius: 2
                                        color: settingsButton.ink
                                    }
                                }
                            }
                        }
                        hint: qsTr("Settings")
                        Accessible.name: hint
                        onClicked: settingsDialog.open()
                    }
                    ActionButton {
                        objectName: "helpButton"
                        text: "?"
                        quiet: true
                        hint: qsTr("Keyboard shortcuts")
                        onClicked: help.open()
                    }
                }
            }
            Separator {}

            ProgressBar {
                Layout.fillWidth: true
                visible: backend.importing || backend.writing || backend.exporting
                indeterminate: backend.writing
                from: 0
                to: Math.max(1, backend.exporting ? backend.exportTotal : backend.importTotal)
                value: backend.exporting ? backend.exportDone : backend.importDone
            }

            // Converting a selection takes a few seconds a photo.
            RowLayout {
                objectName: "convertProgress"
                Layout.fillWidth: true
                Layout.margins: 8
                Layout.leftMargin: 16
                visible: backend.convertTotal > 0
                spacing: 12
                Label {
                    text: qsTr("Converting on the camera: %1 of %2 done").arg(backend.convertDone).arg(backend.convertTotal)
                }
                ProgressBar {
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, backend.convertTotal)
                    value: backend.convertDone
                }
                ActionButton {
                    objectName: "stopConverting"
                    text: qsTr("Stop")
                    hint: qsTr("Stop after the photo being converted now")
                    onClicked: backend.stopConverting()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: messageText.implicitHeight + 16
                visible: backend.message !== ""
                color: backend.messageIsError ? Qt.rgba(win.red.r, win.red.g, win.red.b, 0.14) : win.wash(0.06)
                Label {
                    id: messageText
                    objectName: "message"
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: dismiss.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: backend.message
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                    color: backend.messageIsError ? win.red : theme.foreground
                }
                ActionButton {
                    id: dismiss
                    objectName: "dismiss"
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    height: 28
                    text: "✕"
                    quiet: true
                    onClicked: backend.dismissMessage()
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.page === "photos" ? 0 : win.editing ? 1 : win.page === "four" ? 2 : win.page === "crop" ? 4 : 3

                // The library: a heading per day, then rows of photos.
                Item {
                    // What the page can do; with photos picked, what can be
                    // done with them, in the same place.
                    Rectangle {
                        id: photoBar
                        objectName: "photoBar"
                        readonly property bool picking: win.selection.length > 0
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 52
                        color: picking ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16) : "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 20
                            anchors.rightMargin: 20
                            spacing: 8
                            PaneTitle {
                                Layout.fillWidth: true
                                visible: photoBar.picking
                                text: qsTr("%Ln selected", "", win.selection.length)
                            }
                            // Where this is, each step a way back.
                            Row {
                                id: trail
                                visible: !photoBar.picking
                                Layout.leftMargin: -10
                                // A long way down keeps its first step and its last two.
                                readonly property var steps: {
                                    const all = [{ name: qsTr("Photos"), path: "" }].concat(
                                        backend.photos.filtered ? [{ name: backend.photos.starred ? qsTr("Starred") : backend.photos.recipe, path: "" }]
                                                                : backend.trail)
                                    return all.length <= (win.width < 800 ? 3 : 5) ? all
                                         : [all[0], { name: "…", path: all[all.length - 3].path }].concat(all.slice(-2))
                                }
                                Repeater {
                                    model: trail.steps
                                    delegate: Row {
                                        id: step
                                        required property var modelData
                                        required property int index
                                        readonly property bool here: index === trail.steps.length - 1
                                        Label {
                                            visible: step.index > 0
                                            height: 36
                                            verticalAlignment: Text.AlignVCenter
                                            text: win.rightToLeft ? "‹" : "›"
                                            font.pixelSize: 15
                                            color: win.muted
                                        }
                                        AbstractButton {
                                            id: stepButton
                                            objectName: "step" + step.index
                                            height: 36
                                            leftPadding: 10
                                            rightPadding: 10
                                            focusPolicy: Qt.NoFocus
                                            enabled: !step.here
                                            text: step.modelData.name
                                            onClicked: win.openPlace(step.modelData.path)
                                            contentItem: Label {
                                                text: stepButton.text
                                                font.pixelSize: 15
                                                font.weight: step.here ? Font.Bold : Font.Normal
                                                color: step.here || stepButton.hovered ? theme.foreground : win.muted
                                                verticalAlignment: Text.AlignVCenter
                                                elide: Text.ElideMiddle
                                                width: Math.min(implicitWidth, 220)
                                            }
                                            background: Rectangle {
                                                radius: Math.min(4, theme.radius)
                                                color: win.wash(stepButton.hovered ? 0.08 : 0)
                                            }
                                            HoverHandler { cursorShape: step.here ? Qt.ArrowCursor : Qt.PointingHandCursor }
                                        }
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !photoBar.picking
                                text: backend.photos.photoCount > 0 ? qsTr("%Ln photos", "", backend.photos.photoCount) : ""
                                font.pixelSize: 13
                                color: win.muted
                                elide: Text.ElideRight
                            }
                            // Every folder's photos with a star, or made with a recipe.
                            Picker {
                                objectName: "photoFilter"
                                visible: !photoBar.picking && (count > 1 || backend.photos.filtered)
                                Layout.preferredWidth: win.width >= 860 ? 190 : 150
                                listWidth: 280
                                focusPolicy: Qt.NoFocus
                                textRole: "text"
                                readonly property var choices: {
                                    const photos = backend.photos
                                    const all = [{ text: qsTr("All photos"), name: "" }]
                                    if (photos.starredCount > 0 || photos.starred)
                                        all.push({ text: "★ " + qsTr("Starred") + " (" + photos.starredCount.toLocaleString(Qt.locale(), 'f', 0) + ")", star: true })
                                    return all.concat(photos.recipes.map(r => ({ text: r.name + " (" + r.count.toLocaleString(Qt.locale(), 'f', 0) + ")", name: r.name })))
                                }
                                model: choices
                                currentIndex: Math.max(0, choices.findIndex(c => backend.photos.starred ? c.star === true : c.name === backend.photos.recipe))
                                displayText: backend.photos.filtered && choices[currentIndex] ? choices[currentIndex].text : qsTr("All photos")
                                onActivated: (i) => {
                                    if (choices[i].star)
                                        win.showStarred()
                                    else
                                        win.showRecipe(choices[i].name)
                                    currentIndex = Qt.binding(() => Math.max(0, choices.findIndex(c => backend.photos.starred ? c.star === true : c.name === backend.photos.recipe)))
                                }
                            }
                            ActionButton {
                                objectName: "removeFolderButton"
                                visible: !photoBar.picking && !backend.photos.filtered && backend.folders.indexOf(backend.place) >= 0
                                text: qsTr("Remove from library")
                                quiet: true
                                hint: qsTr("The photos stay in the folder")
                                onClicked: {
                                    const gone = backend.place
                                    win.openPlace("")
                                    backend.removeFolder(gone)
                                }
                            }
                            ActionButton {
                                objectName: "addFolderButton"
                                visible: !photoBar.picking && (backend.place === "" || win.width >= 800)
                                text: qsTr("Add folder…")
                                onClicked: backend.chooseFolder()
                            }
                            ActionButton {
                                visible: photoBar.picking && win.width >= 1040
                                text: qsTr("Select all")
                                quiet: true
                                onClicked: win.selection = backend.photos.paths()
                            }
                            ActionButton {
                                visible: photoBar.picking
                                text: qsTr("Clear")
                                quiet: true
                                onClicked: win.selection = []
                            }
                            ActionButton {
                                objectName: "starSelected"
                                visible: photoBar.picking
                                text: "★"
                                font.pixelSize: 16
                                implicitWidth: 36
                                leftPadding: 0
                                hint: qsTr("Star the photos, or remove their stars")
                                Accessible.name: hint
                                onClicked: backend.toggleStars(win.selection)
                            }
                            TrashButton {
                                objectName: "trashSelected"
                                visible: photoBar.picking
                                enabled: !backend.trashing
                                onClicked: win.askTrash()
                            }
                            ActionButton {
                                objectName: "fourSelected"
                                visible: photoBar.picking && win.fourable !== "" && win.width >= 860
                                text: qsTr("Four recipes")
                                hint: qsTr("See this photo in four recipes side by side")
                                onClicked: win.openFour(win.fourable)
                            }
                            ActionButton {
                                objectName: "trySelected"
                                visible: photoBar.picking && win.triable !== ""
                                text: qsTr("Try recipes")
                                primary: true
                                hint: qsTr("See this photo with your recipes, without saving anything")
                                onClicked: win.tryOn(win.triable)
                            }
                            ActionButton {
                                objectName: "convertSelected"
                                visible: photoBar.picking
                                text: qsTr("Convert…")
                                enabled: !backend.converting
                                onClicked: convertDialog.open()
                            }
                            ActionButton {
                                objectName: "exportButton"
                                visible: photoBar.picking
                                text: qsTr("Export…")
                                enabled: !backend.exporting
                                primary: win.triable === ""
                                onClicked: exportDialog.open()
                            }
                        }
                    }
                    Scroller {
                        id: rowsBar
                        anchors.top: rows.top
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        anchors.right: parent.right
                        anchors.rightMargin: 5
                    }
                    ListView {
                        id: rows
                        objectName: "rows"
                        anchors.fill: parent
                        anchors.topMargin: 52
                        anchors.leftMargin: 20
                        anchors.rightMargin: 20
                        clip: true
                        model: backend.photos
                        reuseItems: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: rowsBar

                        readonly property int spacingX: 12
                        readonly property real cell: (width - spacingX * (backend.photos.columns - 1)) / backend.photos.columns
                        readonly property int fitting: width > 0 ? Math.max(2, Math.floor((width + spacingX) / (backend.settings.tileSize + spacingX))) : 0
                        onFittingChanged: if (fitting > 0) backend.photos.columns = fitting

                        // A photo coming in, or the window's width changing,
                        // leaves the photos in view where they were. Which
                        // ones is kept until the next scroll, or each photo
                        // coming in would move them a little.
                        property string shownPlace: ""
                        property string anchor: ""
                        property real below: 0   // the top edge, from its row's
                        property real leftAt: -1
                        property bool returning: false
                        Connections {
                            target: backend.photos
                            function onModelAboutToBeReset() {
                                const top = rows.contentY
                                if (rows.returning)
                                    return  // not back there yet
                                if (rows.count === 0 || rows.shownPlace !== backend.place || top <= rows.originY + 1) {
                                    rows.anchor = ""
                                } else if (rows.anchor === "" || top !== rows.leftAt) {
                                    const at = rows.indexAt(rows.width / 2, top + 1), first = at < 0 ? null : rows.itemAtIndex(at)
                                    rows.anchor = first ? backend.photos.photoFrom(at) : ""
                                    rows.below = first ? top - first.y : 0
                                }
                            }
                            function onModelReset() {
                                if (rows.shownPlace !== backend.place)
                                    rows.anchor = ""
                                rows.shownPlace = backend.place
                                if (rows.anchor === "") {
                                    rows.positionViewAtBeginning()
                                } else if (!rows.returning) {
                                    // The list itself goes to its top first.
                                    rows.returning = true
                                    Qt.callLater(goBack)
                                }
                            }
                            function goBack() {
                                rows.returning = false
                                const to = rows.anchor === "" ? -1 : backend.photos.rowOf(rows.anchor)
                                if (to < 0) {
                                    rows.anchor = ""
                                    rows.positionViewAtBeginning()
                                    return
                                }
                                rows.positionViewAtIndex(to, ListView.Beginning)
                                const row = rows.itemAtIndex(to)
                                if (row)
                                    rows.contentY = row.y + rows.below
                                rows.leftAt = rows.contentY
                            }
                        }

                        delegate: Item {
                            id: row
                            required property string kind
                            required property string day
                            required property var folders
                            required property var photos
                            width: ListView.view.width
                            height: kind === "day" ? 40 : kind === "folders" ? 72 : rows.cell * 2 / 3 + 48

                            Label {
                                visible: row.kind === "day"
                                anchors.left: parent.left
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 10
                                // Reading translator.language re-renders the date
                                // in the new language's format after a switch.
                                text: translator.language === "" || row.day === "" ? row.day
                                    : Date.fromLocaleString(Qt.locale("C"), row.day, "yyyy-MM-dd")
                                          .toLocaleDateString(Qt.locale(), Locale.LongFormat)
                                font.pixelSize: 14
                                font.bold: true
                            }

                            Row {
                                visible: row.kind === "folders"
                                anchors.left: parent.left
                                spacing: rows.spacingX
                                Repeater {
                                    model: row.folders
                                    delegate: FolderTile {
                                        required property var modelData
                                        width: rows.cell
                                        folder: modelData
                                        onClicked: win.openPlace(modelData.path)
                                    }
                                }
                            }

                            Row {
                                visible: row.kind === "photos"
                                // Anchored, so right-to-left languages start a short
                                // row at the right edge too.
                                anchors.left: parent.left
                                spacing: rows.spacingX

                                Repeater {
                                    // By number: a tile stays, its picture too,
                                    // when its label comes in.
                                    model: row.photos.length
                                    delegate: Column {
                                        required property int index
                                        readonly property var modelData: row.photos[index] || win.noPhoto
                                        width: rows.cell
                                        spacing: 6

                                        Rectangle {
                                            width: parent.width
                                            height: rows.cell * 2 / 3
                                            radius: Math.min(4, theme.radius)
                                            color: theme.colors.lighter_background || Qt.darker(theme.background, 1.2)
                                            clip: true

                                            // The preview inside the RAF.
                                            Image {
                                                anchors.fill: parent
                                                source: win.small(modelData.picture)
                                                sourceSize.width: 400
                                                asynchronous: true
                                                cache: false
                                                // Whole: cropped to a tile lying down, an upright
                                                // photo loses the faces in it.
                                                fillMode: Image.PreserveAspectFit
                                            }
                                            // The recipe, after a moment's hover.
                                            HoverHandler { id: tileHover }
                                            ToolTip.visible: tileHover.hovered && modelData.details.length > 0
                                            ToolTip.delay: 600
                                            ToolTip.text: modelData.label + "\n" + modelData.details.join("\n")
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: (mouse) => {
                                                    if (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)
                                                            || win.selection.length > 0) {
                                                        win.pick(modelData.path, mouse.modifiers)
                                                        return
                                                    }
                                                    backend.viewing = modelData.path
                                                    viewer.current = 0
                                                    win.page = "viewer"
                                                }
                                            }
                                            Rectangle {
                                                anchors.fill: parent
                                                visible: win.isSelected(modelData.path)
                                                color: "transparent"
                                                radius: parent.radius
                                                border.width: 3
                                                border.color: theme.accent
                                                Rectangle {
                                                    anchors.top: parent.top
                                                    anchors.left: parent.left
                                                    anchors.margins: 8
                                                    width: 22
                                                    height: 22
                                                    radius: 11
                                                    color: theme.accent
                                                    Label {
                                                        anchors.centerIn: parent
                                                        text: "✓"
                                                        color: theme.accentForeground
                                                        font.bold: true
                                                    }
                                                }
                                            }
                                            StarButton {
                                                objectName: "tileStar"
                                                anchors.top: parent.top
                                                anchors.right: parent.right
                                                anchors.margins: 6
                                                on: modelData.starred
                                                opacity: on || tileHover.hovered ? 1 : 0
                                                onClicked: backend.toggleStars([modelData.path])
                                            }
                                            Label {
                                                anchors.centerIn: parent
                                                visible: modelData.picture === ""
                                                text: "RAF"
                                                color: win.muted
                                            }
                                            Label {
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                anchors.margins: 6
                                                visible: modelData.conversions > 0
                                                text: qsTr("%Ln conversions", "", modelData.conversions)
                                                font.pixelSize: 10
                                                font.bold: true
                                                padding: 3
                                                color: "white"
                                                background: Rectangle { color: "#80000000"; radius: Math.min(3, theme.radius) }
                                            }
                                        }
                                        RowLayout {
                                            width: parent.width
                                            spacing: 6
                                            FilmChip {
                                                visible: modelData.label !== ""
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 40
                                                Layout.maximumWidth: implicitWidth
                                                film: modelData.film
                                                text: modelData.label
                                            }
                                            Label {
                                                visible: modelData.label === ""
                                                Layout.fillWidth: true
                                                textFormat: Text.PlainText
                                                text: modelData.name
                                                elide: Text.ElideRight
                                                font.pixelSize: 12
                                                color: win.muted
                                            }
                                            Item { Layout.fillWidth: modelData.label !== "" }
                                            Label {
                                                text: modelData.time
                                                color: win.muted
                                                font.pixelSize: 12
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // An empty library says what to do, never a blank pane.
                    EmptyState {
                        objectName: "empty"
                        anchors.centerIn: parent
                        visible: !backend.reading && !backend.photos.filtered && backend.place === "" && backend.photos.folderCount === 0
                        title: qsTr("No photos yet")
                        body: qsTr("Set the camera's PC CONNECTION MODE to USB CARD READER and plug it in: new photos are copied to %1, one folder per day. Nothing on the card is deleted.").arg(backend.library)
                        action: qsTr("Add a folder you have already")
                        onTriggered: backend.chooseFolder()
                    }
                    // A folder on another computer can take a while. A quick
                    // one is there before this shows.
                    ColumnLayout {
                        objectName: "readingFolder"
                        anchors.centerIn: parent
                        spacing: 12
                        visible: backend.reading && backend.photos.photoCount === 0 && backend.photos.folderCount === 0
                        opacity: 0
                        onVisibleChanged: opacity = 0
                        SequentialAnimation on opacity {
                            running: backend.reading
                            PauseAnimation { duration: 300 }
                            NumberAnimation { to: 1; duration: 150 }
                        }
                        BusyIndicator { Layout.alignment: Qt.AlignHCenter; running: parent.visible }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Reading the folder…")
                            font.pixelSize: 13
                            color: win.muted
                        }
                    }
                    EmptyState {
                        objectName: "nothingFound"
                        anchors.centerIn: parent
                        visible: !backend.reading && backend.photos.filtered && backend.photos.photoCount === 0
                        title: backend.photos.starred ? qsTr("No starred photos") : qsTr("No photos with %1").arg(backend.photos.recipe)
                        body: qsTr("Folders inside your folders count too, once you have opened them.")
                        action: qsTr("Show all photos")
                        onTriggered: win.showRecipe("")
                    }
                    EmptyState {
                        objectName: "emptyFolder"
                        anchors.centerIn: parent
                        visible: !backend.reading && !backend.photos.filtered && backend.place !== "" && backend.photos.photoCount === 0 && backend.photos.folderCount === 0
                        title: backend.placeMissing ? qsTr("Folder not found") : qsTr("No RAW photos here")
                        body: backend.placeMissing ? qsTr("%1 isn't there now. Is its disk connected?").arg(backend.place)
                                                   : qsTr("Only RAFs are shown, because recipes can't be used on JPEGs.")
                    }
                }

                // The camera's custom slots, or the saved recipes: the list
                // on the left, the settings of the one picked on the right.
                Item {
                    Rectangle {
                        anchors.right: parent.right
                        width: settings.width
                        height: parent.height
                        visible: win.showPreview && win.editor.names.length > 0
                        color: win.panel
                    }
                    RowLayout {
                        anchors.fill: parent
                        spacing: 0
                        visible: win.editor.names.length > 0

                        Rectangle {
                            Layout.preferredWidth: win.width >= 1040 ? 256 : 224
                            Layout.fillHeight: true
                            color: win.panel

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 0

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 52
                                    Layout.leftMargin: win.width >= 1040 ? 16 : 12
                                    Layout.rightMargin: 12
                                    spacing: win.width >= 1040 ? 8 : 4
                                    PaneTitle { text: win.onRecipes ? qsTr("Recipes") : qsTr("Slots"); font.pixelSize: win.width >= 1040 ? 16 : 14 }
                                    Label {
                                        Layout.fillWidth: true
                                        // Not where a long title needs the room.
                                        opacity: width >= implicitWidth + 4 ? 1 : 0
                                        visible: win.onRecipes
                                        text: win.editor.names.length
                                        font.pixelSize: 13
                                        color: win.muted
                                    }
                                    Item { Layout.fillWidth: true; visible: !win.onRecipes }
                                    ActionButton {
                                        objectName: "pasteButton"
                                        text: win.onRecipes ? qsTr("Add recipe") : qsTr("Paste…")
                                        hint: qsTr("Add a recipe from the clipboard: its text, or a picture of it")
                                        onClicked: pasteDialog.open()
                                    }
                                }

                                NameField {
                                    id: recipeSearch
                                    objectName: "recipeSearch"
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    Layout.bottomMargin: 8
                                    implicitHeight: 32
                                    visible: win.onRecipes && backend.savedCards.length > 8
                                    font.pixelSize: 13
                                    font.weight: Font.Normal
                                    what: qsTr("Search by name or film")
                                    Keys.onEscapePressed: { text = ""; slotForm.forceActiveFocus() }
                                    // Enter takes the first one found.
                                    onAccepted: {
                                        const first = win.editor.names.findIndex((name, i) => win.found(i))
                                        if (first >= 0)
                                            win.editor.current = first
                                        slotForm.forceActiveFocus()
                                    }
                                }

                                // A row each: the newest photo made with it, or
                                // its film's colour, then its name and its film.
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.leftMargin: 8
                                    Layout.rightMargin: slotBar.visible ? 4 : 8
                                    Layout.bottomMargin: 8
                                    spacing: 4
                                    ListView {
                                        id: slotList
                                        objectName: "slotList"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        boundsBehavior: Flickable.StopAtBounds
                                        ScrollBar.vertical: slotBar
                                        Label {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: 24
                                            visible: win.onRecipes && recipeSearch.text !== "" && !win.editor.names.some((name, i) => win.found(i))
                                            text: qsTr("No recipe found")
                                            font.pixelSize: 13
                                            color: win.muted
                                        }
                                        // Their number: a rename leaves the list where it is.
                                        model: win.editor.names.length
                                        currentIndex: win.editor.current
                                        // By its speed alone the last of many takes seconds.
                                        highlightMoveDuration: 150
                                        delegate: Item {
                                            id: card
                                            required property int index
                                            readonly property string name: win.editor.names[index] || ""
                                            readonly property var info: win.cards[index] || ({})
                                            readonly property bool current: ListView.isCurrentItem
                                            width: ListView.view.width
                                            height: visible ? 124 + headingLabel.height : 0
                                            visible: win.found(index)

                                            Label {
                                                id: headingLabel
                                                objectName: "recipeHeading"
                                                anchors.left: parent.left
                                                anchors.leftMargin: 8
                                                height: text !== "" ? 28 : 0
                                                verticalAlignment: Text.AlignVCenter
                                                text: win.headingOf(card.index)
                                                font.pixelSize: 12
                                                font.bold: true
                                                color: win.muted
                                            }

                                            // A picture made with the recipe, as on a
                                            // contact sheet, or its film's color.
                                            Rectangle {
                                                id: cardBack
                                                anchors.fill: parent
                                                anchors.topMargin: headingLabel.height
                                                anchors.bottomMargin: 6
                                                radius: Math.min(8, theme.radius)
                                                clip: true
                                                gradient: Gradient {
                                                    GradientStop { position: 0; color: Qt.darker(win.filmColor(card.info.film || 0), 1.3) }
                                                    GradientStop { position: 1; color: Qt.darker(win.filmColor(card.info.film || 0), 2.2) }
                                                }
                                                Image {
                                                    anchors.fill: parent
                                                    source: win.small(card.info.picture)
                                                    sourceSize.width: 520
                                                    asynchronous: true
                                                    fillMode: Image.PreserveAspectCrop
                                                }
                                                // White reads on any photo over this.
                                                Rectangle {
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.bottom: parent.bottom
                                                    height: 76
                                                    gradient: Gradient {
                                                        GradientStop { position: 0; color: "transparent" }
                                                        GradientStop { position: 0.45; color: "#a0000000" }
                                                        GradientStop { position: 1; color: "#e0000000" }
                                                    }
                                                }
                                                Caption {
                                                    anchors.top: parent.top
                                                    anchors.left: parent.left
                                                    anchors.margins: 8
                                                    visible: !win.onRecipes
                                                    text: "C" + (card.info.number || card.index + 1)
                                                    font.family: win.display
                                                    font.pixelSize: 11
                                                    padding: 3
                                                    leftPadding: 6
                                                    rightPadding: 6
                                                }
                                                ColumnLayout {
                                                    anchors.left: parent.left
                                                    anchors.right: parent.right
                                                    anchors.bottom: parent.bottom
                                                    anchors.margins: 10
                                                    spacing: 2
                                                    Label {
                                                        Layout.fillWidth: true
                                                        // With edits not yet saved.
                                                        text: card.name || qsTr("Unnamed")
                                                        font.family: win.display
                                                        font.pixelSize: 16
                                                        color: "white"
                                                        elide: Text.ElideRight
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        text: card.info.filmName || ""
                                                        font.pixelSize: 12
                                                        color: "#d8ffffff"
                                                        elide: Text.ElideRight
                                                    }
                                                }
                                            }
                                            // Over the picture, so it shows on any.
                                            Rectangle {
                                                anchors.fill: cardBack
                                                radius: cardBack.radius
                                                color: "transparent"
                                                border.width: card.current ? 3 : cardHover.hovered ? 1 : 0
                                                border.color: card.current ? theme.accent : "#a0ffffff"
                                            }
                                            HoverHandler { id: cardHover }
                                            ToolTip {
                                                visible: cardHover.hovered && !star.hovered && (card.info.details || []).length > 0
                                                delay: 600
                                                text: (card.info.details || []).join("\n")
                                            }
                                            MouseArea {
                                                anchors.fill: cardBack
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    win.editor.current = card.index
                                                    slotForm.forceActiveFocus()
                                                }
                                            }
                                            AbstractButton {
                                                id: star
                                                objectName: "star" + card.index
                                                readonly property bool on: card.info.favorite === true
                                                anchors.right: cardBack.right
                                                anchors.top: cardBack.top
                                                anchors.margins: 6
                                                width: 32
                                                height: 32
                                                visible: win.onRecipes
                                                // The empty one shows where it can be of use.
                                                opacity: on || card.current || cardHover.hovered ? 1 : 0
                                                focusPolicy: Qt.NoFocus
                                                onClicked: win.toggleFavorite(card.index)
                                                Accessible.name: ToolTip.text
                                                ToolTip.visible: hovered
                                                ToolTip.delay: 500
                                                ToolTip.text: on ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                                                background: Rectangle {
                                                    radius: 16
                                                    color: star.hovered ? "#d0000000" : "#90000000"
                                                }
                                                contentItem: Label {
                                                    text: star.on ? "★" : "☆"
                                                    font.pixelSize: 17
                                                    color: star.on ? "#ffd34d" : "white"
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                }
                                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                            }
                                        }
                                    }
                                    Scroller {
                                        id: slotBar
                                        objectName: "slotBar"
                                        Layout.fillHeight: true
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: 1
                            Layout.fillHeight: true
                            visible: win.showPreview
                            color: win.wash(0.10)
                        }

                        // The live preview: a test RAF rendered by the camera
                        // with the slot as it is on screen, saved or not.
                        ColumnLayout {
                            objectName: "previewPane"
                            visible: win.showPreview
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 16
                            Layout.rightMargin: 16
                            Layout.bottomMargin: 12
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 52
                                Layout.bottomMargin: -10
                                spacing: 8
                                PaneTitle {
                                    Layout.fillWidth: true
                                    text: backend.previewRaw !== "" ? backend.previewRaw.split("/").pop() : qsTr("Preview")
                                    elide: Text.ElideMiddle
                                }
                                Label {
                                    text: qsTr("Live")
                                    font.pixelSize: 13
                                    color: win.muted
                                }
                                Switch {
                                    id: live
                                    objectName: "liveSwitch"
                                    padding: 0
                                    implicitWidth: 36
                                    contentItem: null
                                    checked: backend.livePreview
                                    focusPolicy: Qt.NoFocus
                                    onToggled: backend.livePreview = checked
                                    Accessible.name: qsTr("Live")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: qsTr("Render again a moment after each change")
                                    indicator: Rectangle {
                                        x: live.leftPadding
                                        y: (live.height - height) / 2
                                        implicitWidth: 36
                                        implicitHeight: 20
                                        radius: 10
                                        color: live.checked ? theme.accent : win.wash(0.25)
                                        Rectangle {
                                            x: live.checked !== win.rightToLeft ? 18 : 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 16
                                            height: 16
                                            radius: 8
                                            color: live.checked ? theme.accentForeground : theme.background
                                            Behavior on x { NumberAnimation { duration: 100 } }
                                        }
                                    }
                                }
                                ActionButton {
                                    objectName: "renderButton"
                                    // Live renders by itself; a failed one can be tried again.
                                    visible: !backend.livePreview || (win.canPreview && backend.previewStale && !backend.previewing && backend.message !== "" && backend.messageIsError)
                                    text: qsTr("Render")
                                    enabled: win.canPreview && !backend.previewing
                                    onClicked: backend.renderPreview()
                                }
                                ActionButton {
                                    objectName: "savePreview"
                                    text: qsTr("Save photo")
                                    enabled: win.canKeep
                                    hint: qsTr("Save this render as a full-size JPEG")
                                    onClicked: win.savePhoto()
                                }
                            }

                            Rectangle {
                                objectName: "previewStage"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: "#1d1d1f"
                                radius: Math.min(8, theme.radius)
                                clip: true

                                // Held down, it shows the photo as shot.
                                readonly property bool asShot: holdShot.pressed || backend.previewPicture === ""
                                Image {
                                    id: previewImage
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    source: parent.asShot ? backend.previewShot : backend.previewPicture
                                    autoTransform: true
                                    sourceSize.width: 1800
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                    mipmap: true
                                }
                                Label {
                                    anchors.centerIn: parent
                                    visible: previewImage.source.toString() === ""
                                    width: parent.width - 48
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: backend.previewRaw === "" ? qsTr("Import a RAF, or add a folder of them, to preview recipes on.")
                                                                  : qsTr("No preview of this photo yet")
                                    color: "#a0a0a6"
                                }
                                Caption {
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.margins: 12
                                    visible: previewImage.source.toString() !== ""
                                    text: parent.asShot ? qsTr("As shot") : win.editor.name || qsTr("Preview")
                                }
                                BusyIndicator {
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 6
                                    width: 40
                                    height: 40
                                    running: backend.previewing
                                }
                                // What's going on; nothing to say, how to compare.
                                Caption {
                                    objectName: "previewStatus"
                                    readonly property bool current: backend.previewPicture !== "" && !backend.previewStale && !backend.previewing
                                    anchors.bottom: parent.bottom
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.margins: 12
                                    width: Math.min(implicitWidth, parent.width - 24)
                                    visible: text !== "" && !holdShot.pressed && previewImage.source.toString() !== ""
                                    text: !current ? win.previewStatus : backend.previewNote !== "" ? backend.previewNote
                                        : stageHover.hovered ? qsTr("Hold to see it as shot") : ""
                                    wrapMode: Text.Wrap
                                    horizontalAlignment: Text.AlignHCenter
                                }
                                HoverHandler { id: stageHover }
                                MouseArea {
                                    id: holdShot
                                    anchors.fill: parent
                                }
                            }

                            // The test photo: any RAF of the folder picked here.
                            RowLayout {
                                Layout.fillWidth: true
                                visible: backend.previewRaw !== ""
                                spacing: 6
                                Picker {
                                    id: folderPicker
                                    objectName: "folderPicker"
                                    listWidth: 340
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 60
                                    Layout.maximumWidth: 240
                                    // The whole way in the list, the folder's own name here.
                                    textRole: "trail"
                                    valueRole: "path"
                                    model: backend.rawFolders
                                    currentIndex: backend.rawFolders.findIndex(f => f.path === backend.rawFolder)
                                    displayText: currentIndex >= 0 ? backend.rawFolders[currentIndex].name : ""
                                    onActivated: (i) => win.openPlace(backend.rawFolders[i].path)
                                    ToolTip.visible: hovered && !popup.visible && backend.rawFolder !== ""
                                    ToolTip.delay: 500
                                    ToolTip.text: backend.rawFolder
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    objectName: "rawPlace"
                                    visible: backend.rawIndex >= 0 && rawStrip.width >= 280
                                    text: qsTr("%1 of %2").arg(Number(backend.rawIndex + 1).toLocaleString(Qt.locale(), 'f', 0))
                                                          .arg(backend.raws.count.toLocaleString(Qt.locale(), 'f', 0))
                                    font.pixelSize: 12
                                    color: win.muted
                                }
                                ActionButton {
                                    objectName: "previousRaw"
                                    text: win.rightToLeft ? "›" : "‹"
                                    font.pixelSize: 18
                                    enabled: backend.rawIndex > 0
                                    hint: qsTr("Previous photo")
                                    Accessible.name: hint
                                    onClicked: backend.stepRaw(-1)
                                }
                                ActionButton {
                                    objectName: "nextRaw"
                                    text: win.rightToLeft ? "‹" : "›"
                                    font.pixelSize: 18
                                    enabled: backend.rawIndex < backend.raws.count - 1
                                    hint: qsTr("Next photo")
                                    Accessible.name: hint
                                    onClicked: backend.stepRaw(1)
                                }
                            }
                            ListView {
                                id: rawStrip
                                objectName: "previewRaws"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 62
                                visible: count > 0
                                orientation: ListView.Horizontal
                                spacing: 6
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.horizontal: rawBar
                                StripWheel { strip: rawStrip }
                                model: backend.raws
                                currentIndex: backend.rawIndex
                                highlightMoveDuration: 150
                                highlightMoveVelocity: -1
                                delegate: Rectangle {
                                    id: rawThumb
                                    required property string path
                                    required property string picture
                                    width: 90
                                    height: 62
                                    radius: Math.min(4, theme.radius)
                                    color: win.wash(0.06)
                                    border.width: 2
                                    border.color: path === backend.previewRaw ? theme.accent : "transparent"
                                    Image {
                                        anchors.fill: parent
                                        anchors.margins: 3
                                        source: win.small(rawThumb.picture)
                                        sourceSize.width: 180
                                        asynchronous: true
                                        fillMode: Image.PreserveAspectCrop
                                    }
                                    Label {
                                        anchors.centerIn: parent
                                        visible: rawThumb.picture === ""
                                        text: "RAF"
                                        font.pixelSize: 11
                                        color: win.muted
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: backend.previewRaw = rawThumb.path
                                    }
                                    ToolTip.visible: thumbHover.hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: rawThumb.path.split("/").pop()
                                    HoverHandler { id: thumbHover }
                                }
                            }
                            Scroller {
                                id: rawBar
                                objectName: "rawBar"
                                orientation: Qt.Horizontal
                                Layout.fillWidth: true
                                Layout.topMargin: -4
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: 1
                            Layout.fillHeight: true
                            visible: win.showPreview
                            color: win.wash(0.10)
                        }

                        // The one picked: its name, its settings, and below
                        // them what can be done with it.
                        ColumnLayout {
                            id: settings
                            objectName: "settings"
                            Layout.preferredWidth: win.width >= 1040 ? 348 : 324
                            Layout.minimumWidth: win.showPreview ? Layout.preferredWidth : 0
                            Layout.maximumWidth: win.showPreview ? Layout.preferredWidth : 640
                            Layout.fillWidth: !win.showPreview
                            Layout.fillHeight: true
                            spacing: 0

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 52
                                Layout.leftMargin: 16
                                Layout.rightMargin: win.onRecipes ? 8 : 16
                                spacing: 4
                                NameField {
                                    id: nameField
                                    objectName: "nameField"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36
                                    what: win.onRecipes ? qsTr("Recipe name") : qsTr("Slot name")
                                    text: win.editor.name
                                    maximumLength: win.editor.maxNameLength
                                    // The camera takes plain ASCII names.
                                    // The camera knows plain letters only.
                                    validator: RegularExpressionValidator { regularExpression: win.onRecipes ? /[^\x00-\x1f]*/ : /[ -~]*/ }
                                    onTextEdited: win.editor.name = text
                                    Keys.onEscapePressed: slotForm.forceActiveFocus()
                                    onAccepted: slotForm.forceActiveFocus()
                                }
                                ActionButton {
                                    objectName: "deleteButton"
                                    visible: win.onRecipes
                                    text: qsTr("Delete…")
                                    quiet: true
                                    danger: true
                                    onClicked: deleteDialog.open()
                                }
                            }
                            RowLayout {
                                visible: win.onRecipes
                                Layout.fillWidth: true
                                Layout.leftMargin: 28
                                Layout.rightMargin: 8
                                Layout.topMargin: -6
                                Layout.bottomMargin: 4
                                spacing: 4
                                Credit {
                                    objectName: "recipeCredit"
                                    Layout.fillWidth: true
                                    recipe: win.onRecipes ? (backend.savedCards[win.editor.current] || {}) : {}
                                }
                                Item { Layout.fillWidth: true; visible: !creditButton.credited }
                                ActionButton {
                                    id: creditButton
                                    objectName: "creditButton"
                                    readonly property var recipe: backend.savedCards[win.editor.current] || {}
                                    readonly property bool credited: !!(recipe.maker || recipe.link)
                                    implicitHeight: 26
                                    font.pixelSize: 12
                                    quiet: true
                                    text: credited ? qsTr("Edit") : qsTr("Add who made it…")
                                    onClicked: creditDialog.open()
                                }
                            }

                            // Straight to the photos it was used on.
                            ActionButton {
                                objectName: "showPhotos"
                                readonly property var used: win.onRecipes ? backend.photos.recipes.find(r => r.name === (backend.savedCards[win.editor.current] || {}).name) : undefined
                                visible: used !== undefined
                                Layout.leftMargin: 18
                                Layout.bottomMargin: 4
                                implicitHeight: 26
                                font.pixelSize: 12
                                quiet: true
                                text: used ? qsTr("Show %Ln photos", "", used.count) : ""
                                onClicked: win.showRecipe(used.name)
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.leftMargin: 16
                                Layout.rightMargin: 3
                                spacing: 3
                                ListView {
                                    id: slotForm
                                    objectName: "slotForm"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    boundsBehavior: Flickable.StopAtBounds
                                    ScrollBar.vertical: formBar
                                    model: win.editor
                                    section.property: "group"
                                    section.delegate: Item {
                                        id: heading
                                        required property string section
                                        width: ListView.view.width
                                        height: 30
                                        Rectangle {
                                            width: parent.width
                                            y: 3
                                            height: 1
                                            visible: heading.section !== qsTr("Film")
                                            color: win.wash(0.10)
                                        }
                                        Label {
                                            anchors.left: parent.left
                                            anchors.bottom: parent.bottom
                                            anchors.bottomMargin: 4
                                            text: heading.section
                                            font.pixelSize: 12
                                            font.bold: true
                                            color: win.muted
                                        }
                                    }

                                    delegate: Item {
                                        id: field
                                        required property int code
                                        // Whose setting this is. A field left by going to
                                        // another recipe still reports what was typed.
                                        property int madeFor: -1
                                        property var madeIn: null
                                        function mine() { return madeIn === win.editor && madeFor === win.editor.current }
                                        Component.onCompleted: { madeFor = win.editor.current; madeIn = win.editor }
                                        required property string label
                                        required property bool choice
                                        required property var options
                                        required property int optionIndex
                                        required property int minimum
                                        required property int maximum
                                        required property int step
                                        required property int divisor
                                        required property int value
                                        required property bool applies
                                        required property bool edited
                                        required property string shortLabel
                                        required property int saved
                                        required property string savedText
                                        readonly property bool kelvin: code === 0xD19C
                                        readonly property bool short: choice && options.length <= 4
                                        width: ListView.view.width
                                        // A setting that means nothing with this
                                        // slot (Kelvin with Auto white balance) isn't shown.
                                        height: applies ? 36 : 0
                                        visible: applies

                                        RowLayout {
                                            anchors.fill: parent
                                            spacing: 4

                                            Label {
                                                Layout.preferredWidth: 104
                                                text: field.shortLabel
                                                font.pixelSize: 13
                                                font.weight: field.edited ? Font.DemiBold : Font.Normal
                                                elide: Text.ElideRight
                                                HoverHandler { id: labelHover }
                                                ToolTip.visible: labelHover.hovered && (truncated || field.label !== field.shortLabel)
                                                ToolTip.delay: 500
                                                ToolTip.text: field.label
                                            }
                                            // Changed and not yet saved: a way back.
                                            AbstractButton {
                                                id: undo
                                                objectName: "undo" + field.code
                                                Layout.preferredWidth: 20
                                                Layout.preferredHeight: 28
                                                opacity: field.edited ? 1 : 0
                                                enabled: field.edited
                                                focusPolicy: Qt.TabFocus
                                                onClicked: win.editor.setValue(field.code, field.saved)
                                                Accessible.name: ToolTip.text
                                                ToolTip.visible: hovered
                                                ToolTip.delay: 400
                                                ToolTip.text: qsTr("Back to %1").arg(field.savedText)
                                                contentItem: Label {
                                                    text: "↺"
                                                    font.pixelSize: 15
                                                    color: undo.hovered || undo.visualFocus ? theme.foreground : theme.accent
                                                    horizontalAlignment: Text.AlignHCenter
                                                    verticalAlignment: Text.AlignVCenter
                                                }
                                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                            }
                                            // Only the control it needs: a picker with
                                            // its list, for one, is a lot to make for nothing.
                                            Loader {
                                                Layout.fillWidth: true
                                                sourceComponent: field.short ? segmentsField : field.choice ? pickerField
                                                               : field.kelvin ? stepperField : tunerField
                                            }
                                            Component {
                                                id: segmentsField
                                                Segments {
                                                    options: field.options
                                                    currentIndex: field.optionIndex
                                                    onActivated: (i) => win.editor.setValue(field.code, field.options[i].value)
                                                }
                                            }
                                            Component {
                                                id: pickerField
                                                Picker {
                                                    implicitHeight: 32
                                                    model: field.options
                                                    textRole: "text"
                                                    valueRole: "value"
                                                    currentIndex: field.optionIndex
                                                    onActivated: (i) => win.editor.setValue(field.code, field.options[i].value)
                                                }
                                            }
                                            Component {
                                                id: stepperField
                                                Stepper {
                                                    objectName: "kelvin"
                                                    editable: true
                                                    from: field.minimum
                                                    to: field.maximum
                                                    stepSize: 50
                                                    value: field.value
                                                    validator: RegularExpressionValidator { regularExpression: /[^A-JL-Za-jl-z]*K?/ }
                                                    textFromValue: (v, locale) => Number(v).toLocaleString(locale, 'f', 0) + " K"
                                                    // Typed with or without separators; the
                                                    // camera takes tens.
                                                    valueFromText: (text) => {
                                                        const digits = text.replace(/[^0-9]/g, "")
                                                        return digits === "" ? field.value : Math.round(Number(digits) / 10) * 10
                                                    }
                                                    onValueModified: if (field.mine()) win.editor.setValue(field.code, value)
                                                    // At once, so it can be saved, or left, without Enter.
                                                    onTyped: (text) => {
                                                        const kelvin = valueFromText(text)
                                                        if (field.mine() && kelvin >= from && kelvin <= to)
                                                            win.editor.setValue(field.code, kelvin)
                                                    }
                                                }
                                            }
                                            Component {
                                                id: tunerField
                                                Tuner {
                                                    objectName: "tuner" + field.code
                                                    from: field.minimum
                                                    to: field.maximum
                                                    stepSize: field.step
                                                    value: field.value
                                                    low: field.code === 0xD19A ? "#3aa6a6" : field.code === 0xD19B ? "#c9a227" : "transparent"
                                                    high: field.code === 0xD19A ? "#d0473f" : field.code === 0xD19B ? "#3f6fd8" : "transparent"
                                                    onMoved: win.editor.setValue(field.code, Math.round(value))
                                                    Accessible.name: field.label
                                                }
                                            }
                                            Label {
                                                visible: !field.choice && !field.kelvin
                                                Layout.preferredWidth: 32
                                                horizontalAlignment: Text.AlignRight
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                // Signed steps, halves where the camera has them.
                                                text: {
                                                    const shown = Number(field.value / field.divisor)
                                                        .toLocaleString(Qt.locale(), 'f', field.value % field.divisor ? 1 : 0)
                                                    return field.value > 0 ? "+" + shown : shown
                                                }
                                            }
                                        }
                                    }
                                }
                                // Keeps its place, so the values line up with the name.
                                Item {
                                    Layout.preferredWidth: 10
                                    Layout.fillHeight: true
                                    Scroller {
                                        id: formBar
                                        anchors.fill: parent
                                    }
                                }
                            }

                            Separator {}
                            RowLayout {
                                objectName: "actions"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 56
                                Layout.leftMargin: 6
                                Layout.rightMargin: 16
                                spacing: 6
                                ActionButton {
                                    objectName: "keepButton"
                                    visible: !win.onRecipes
                                    text: qsTr("Save to Recipes")
                                    quiet: true
                                    hint: qsTr("Keeps this slot's recipe on the Recipes page")
                                    onClicked: backend.saveSlotAsRecipe()
                                }
                                ActionButton {
                                    objectName: "cardButton"
                                    // Changes to save need the room in a narrow window.
                                    visible: win.onRecipes && !(win.editor.dirty && win.showPreview && win.width < 1040)
                                    text: qsTr("Share recipe")
                                    quiet: true
                                    hint: qsTr("Makes a picture of the recipe to share")
                                    onClicked: cardDialog.open()
                                }
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    objectName: "revertButton"
                                    visible: win.editor.dirty
                                    // The sign alone where the words don't fit.
                                    readonly property bool small: win.onRecipes || (win.showPreview && win.width < 1040)
                                    text: small ? "↺" : qsTr("Revert")
                                    font.pixelSize: small ? 17 : 13
                                    quiet: true
                                    hint: qsTr("Back to what was saved")
                                    Accessible.name: qsTr("Revert")
                                    onClicked: win.editor.revert()
                                }
                                ActionButton {
                                    objectName: "updateButton"
                                    visible: win.onRecipes && win.editor.dirty
                                    text: qsTr("Save")
                                    onClicked: backend.updateRecipe()
                                }
                                ActionButton {
                                    objectName: "sendButton"
                                    visible: win.onRecipes
                                    text: qsTr("Send to camera…")
                                    enabled: win.canSend
                                    primary: true
                                    hint: qsTr("Puts the recipe, as shown here, in one of the camera's slots")
                                    onClicked: sendDialog.open()
                                }
                                ActionButton {
                                    objectName: "saveButton"
                                    visible: !win.onRecipes
                                    text: qsTr("Save to camera")
                                    enabled: win.canSave
                                    primary: true
                                    hint: qsTr("Backs up the camera's settings first, then writes only what changed")
                                    onClicked: backend.saveSlot()
                                }
                            }
                        }
                    }

                    // No slots yet: say how to get them.
                    EmptyState {
                        objectName: "noSlots"
                        anchors.centerIn: parent
                        visible: win.editor.names.length === 0 && !win.onRecipes
                        title: qsTr("No recipes read yet")
                        body: qsTr("Connect the camera once with PC CONNECTION MODE set to USB RAW CONV./BACKUP RESTORE to read its custom slots.")
                    }
                    EmptyState {
                        objectName: "noRecipes"
                        anchors.centerIn: parent
                        visible: win.onRecipes && backend.savedCards.length === 0
                        title: qsTr("No saved recipes yet")
                        body: qsTr("Copy a recipe from a web page, or a picture of one, and paste it here. On the Camera page, Save to Recipes keeps the recipe in a slot.")
                        action: qsTr("Add recipe")
                        onTriggered: pasteDialog.open()
                    }
                }

                // One photo in four recipes, to choose between.
                Item {
                    id: four
                    objectName: "four"
                    property int chosen: -1
                    readonly property var cells: backend.four.cells
                    readonly property bool canSave: chosen >= 0 && cells[chosen].picture !== ""
                    readonly property bool canShuffle: backend.convertNames.length > 4
                    readonly property bool failed: cells.some(cell => cell.error !== "")
                    // The choice was of a look, not of a corner.
                    function shuffle() {
                        chosen = -1
                        backend.four.shuffle()
                    }
                    function step(by) {
                        const to = chosen < 0 ? 0 : chosen + by
                        if (to >= 0 && to < 4 && cells[to].index >= 0)
                            chosen = to
                    }
                    function save() {
                        // Asking for a place takes a while; the choice made now counts.
                        const cell = chosen
                        win.saveTo(qsTr("Save"), folder => backend.saveFour(cell, folder))
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        anchors.topMargin: 8
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            ActionButton {
                                objectName: "fourBack"
                                text: (win.rightToLeft ? "→  " : "←  ") + (win.fourFrom === "viewer" ? qsTr("Photo") : qsTr("Photos"))
                                onClicked: win.page = win.fourFrom
                            }
                            PaneTitle {
                                Layout.fillWidth: true
                                text: backend.four.raf.split("/").pop()
                                elide: Text.ElideMiddle
                            }
                            ActionButton {
                                visible: four.failed
                                text: qsTr("Try again")
                                onClicked: backend.four.retry()
                            }
                            BusyIndicator {
                                Layout.preferredWidth: 30
                                Layout.preferredHeight: 30
                                visible: backend.suggesting
                                running: visible
                            }
                            ActionButton {
                                objectName: "suggestButton"
                                visible: backend.settings.tips
                                text: backend.suggesting ? qsTr("Stop") : qsTr("Suggest")
                                enabled: four.canShuffle
                                hint: backend.suggesting ? qsTr("The model is looking at the photo") : qsTr("The model on this computer picks four recipes for this photo")
                                onClicked: {
                                    if (backend.suggesting) {
                                        backend.stopSuggesting()
                                    } else {
                                        four.chosen = -1
                                        backend.suggestFour()
                                    }
                                }
                            }
                            ActionButton {
                                objectName: "shuffleButton"
                                text: qsTr("Shuffle")
                                enabled: four.canShuffle
                                hint: qsTr("Four other recipes")
                                onClicked: four.shuffle()
                            }
                            ActionButton {
                                objectName: "saveFour"
                                text: qsTr("Save chosen")
                                primary: true
                                enabled: four.canSave
                                hint: four.chosen < 0 ? qsTr("Click the one you like first") : ""
                                onClicked: four.save()
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            columns: 2
                            uniformCellWidths: true
                            uniformCellHeights: true
                            rowSpacing: 12
                            columnSpacing: 12
                            Repeater {
                                model: 4
                                delegate: Rectangle {
                                    id: look
                                    required property int index
                                    readonly property var cell: four.cells[index]
                                    readonly property bool chosen: four.chosen === index
                                    objectName: "look" + index
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    color: "#1d1d1f"
                                    radius: Math.min(8, theme.radius)
                                    border.width: chosen ? 3 : 0
                                    border.color: theme.accent

                                    Image {
                                        anchors.fill: lookImage
                                        visible: lookImage.status !== Image.Ready && look.cell.index >= 0
                                        source: visible ? backend.four.shot : ""
                                        asynchronous: true
                                        autoTransform: true
                                        fillMode: Image.PreserveAspectFit
                                        sourceSize.width: 1200
                                        opacity: 0.3
                                    }
                                    Image {
                                        id: lookImage
                                        objectName: "lookImage"
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.bottom: lookBar.top
                                        anchors.margins: 6
                                        source: look.cell.picture
                                        asynchronous: true
                                        autoTransform: true
                                        fillMode: Image.PreserveAspectFit
                                        sourceSize.width: 1600
                                    }
                                    BusyIndicator {
                                        anchors.centerIn: lookImage
                                        running: look.cell.waiting && backend.cameraMode === 1
                                    }
                                    Caption {
                                        anchors.centerIn: lookImage
                                        width: Math.min(implicitWidth, parent.width - 24)
                                        visible: text !== ""
                                        text: look.cell.error !== "" ? look.cell.error
                                            : look.cell.index < 0 ? qsTr("Save more recipes to fill this place")
                                            : look.cell.waiting && backend.cameraMode !== 1 ? win.cameraStatus : ""
                                        wrapMode: Text.Wrap
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    Caption {
                                        anchors.bottom: lookImage.bottom
                                        anchors.horizontalCenter: lookImage.horizontalCenter
                                        anchors.margins: 8
                                        width: Math.min(implicitWidth, parent.width - 24)
                                        visible: text !== ""
                                        text: look.cell.note !== "" ? look.cell.note : look.cell.why
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: look.cell.index >= 0
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: four.chosen = look.index
                                    }
                                    Rectangle {
                                        anchors.top: parent.top
                                        anchors.right: parent.right
                                        anchors.margins: 12
                                        visible: look.chosen
                                        width: chosenText.implicitWidth + 24
                                        height: 26
                                        radius: 13
                                        color: theme.accent
                                        Label {
                                            id: chosenText
                                            anchors.centerIn: parent
                                            text: qsTr("Chosen")
                                            color: theme.accentForeground
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                        }
                                    }
                                    RowLayout {
                                        id: lookBar
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 8
                                        height: 36
                                        spacing: 10
                                        visible: look.cell.index >= 0
                                        Rectangle {
                                            Layout.leftMargin: 6
                                            implicitWidth: 10
                                            implicitHeight: 10
                                            radius: 5
                                            color: win.filmColor(look.cell.film || 0)
                                        }
                                        Label {
                                            objectName: "lookName"
                                            Layout.fillWidth: true
                                            text: look.cell.name
                                            font.family: win.display
                                            font.pixelSize: 16
                                            color: "#f2f2ee"
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            visible: look.width >= 420
                                            text: look.cell.filmName || ""
                                            font.pixelSize: 12
                                            color: "#a0a0a6"
                                        }
                                        // Another recipe here; its name is beside it already.
                                        Picker {
                                            id: lookPicker
                                            objectName: "lookPicker"
                                            listWidth: 260
                                            focusPolicy: Qt.NoFocus
                                            Layout.preferredWidth: 104
                                            model: backend.convertNames
                                            currentIndex: look.cell.index
                                            displayText: qsTr("Change")
                                            contentItem: Label {
                                                text: lookPicker.displayText
                                                font: lookPicker.font
                                                color: "#f2f2ee"
                                                elide: Text.ElideRight
                                                verticalAlignment: Text.AlignVCenter
                                            }
                                            onActivated: (i) => {
                                                backend.four.setRecipe(look.index, i)
                                                currentIndex = Qt.binding(() => look.cell.index)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // One photo: as shot and each conversion of it, one big or
                // two side by side, with the camera converting on request.
                Item {
                    id: viewer
                    objectName: "viewer"
                    // Which version is shown, 0 being as shot.
                    property int current: 0
                    property bool compare: false
                    readonly property var shown: backend.versions[Math.min(current, backend.versions.length - 1)] || ({})
                    readonly property var shot: backend.versions[0] || ({})
                    property int seen: 0

                    // Beside the photo when there's room, else a line under it.
                    readonly property bool roomy: width >= 1000
                    readonly property bool panel: roomy && !!shown.label

                    component ExampleButton: ActionButton {
                        // Read again when recipes or labels change.
                        readonly property bool on: backend.savedCards.length > 0 && backend.isExample(viewer.shown.path || "")
                        visible: !viewer.shown.shot && (on || (backend.savedCards.length > 0 && viewer.shown.label !== undefined
                                                              && backend.recipeOf(viewer.shown.path || "") >= 0))
                        text: on ? qsTr("★ Recipe's picture") : qsTr("Use as recipe's picture")
                        hint: on ? qsTr("Show the recipe with its newest photo again")
                                 : qsTr("Always show this recipe with this photo")
                        onClicked: backend.setExample(viewer.shown.path, !on)
                    }

                    // A new conversion comes into view as it arrives.
                    Connections {
                        target: backend
                        function onVersionsChanged() {
                            if (backend.versions.length > viewer.seen && viewer.seen > 0)
                                viewer.current = backend.versions.length - 1
                            viewer.seen = backend.versions.length
                            viewer.current = Math.min(viewer.current, Math.max(0, backend.versions.length - 1))
                        }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        anchors.topMargin: 8
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: win.width < 760 ? 6 : 12

                            ActionButton {
                                objectName: "backButton"
                                text: (win.rightToLeft ? "→  " : "←  ") + qsTr("Photos")
                                onClicked: win.page = "photos"
                            }
                            PaneTitle {
                                Layout.fillWidth: true
                                text: viewer.shown.path ? viewer.shown.path.split("/").pop() : ""
                                elide: Text.ElideMiddle
                            }
                            ActionButton {
                                objectName: "starButton"
                                text: backend.viewingStarred ? "★" : "☆"
                                font.pixelSize: 16
                                implicitWidth: 36
                                leftPadding: 0
                                visible: backend.viewingRaw
                                hint: backend.viewingStarred ? qsTr("Remove the star") : qsTr("Star this photo")
                                Accessible.name: hint
                                onClicked: backend.toggleStars([backend.viewing])
                            }
                            TrashButton {
                                objectName: "trashButton"
                                enabled: !backend.trashing
                                onClicked: win.askTrash()
                            }
                            ActionButton {
                                objectName: "compareButton"
                                text: qsTr("Compare")
                                checkable: true
                                checked: viewer.compare
                                // A cropped copy doesn't lie on top of the whole photo.
                                enabled: backend.versions.length > 1 && !viewer.shown.cropped
                                hint: qsTr("Compare with the photo as shot")
                                onToggled: win.compareVersions(checked)
                            }
                            ActionButton {
                                objectName: "cropButton"
                                text: qsTr("Crop")
                                enabled: win.croppable
                                hint: qsTr("Crop and straighten a copy of this photo")
                                onClicked: win.openCrop()
                            }
                            ActionButton {
                                objectName: "fourButton"
                                visible: win.fourable !== "" && win.width >= 1040
                                text: qsTr("Four recipes")
                                hint: qsTr("See this photo in four recipes side by side")
                                onClicked: win.openFour(win.fourable)
                            }
                            ActionButton {
                                objectName: "tryButton"
                                visible: win.triable !== ""
                                text: qsTr("Try recipes")
                                primary: true
                                hint: qsTr("See this photo with your recipes, without saving anything")
                                onClicked: win.tryOn(win.triable)
                            }
                            Rectangle {
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: 24
                                visible: backend.viewingRaw
                                color: win.wash(0.16)
                            }
                            Picker {
                                id: convertSlot
                                objectName: "convertSlot"
                                visible: backend.viewingRaw
                                Layout.preferredWidth: win.width >= 1040 ? 220 : win.width >= 760 ? 140 : 110
                                model: backend.convertNames
                                focusPolicy: Qt.NoFocus
                                // The one picked stays picked when recipes come,
                                // go or change places.
                                property string picked: ""
                                onActivated: picked = currentText
                                onModelChanged: Qt.callLater(() => { if (picked !== "") currentIndex = find(picked) })
                            }
                            ActionButton {
                                objectName: "convertButton"
                                visible: backend.viewingRaw
                                text: win.width >= 1000 ? qsTr("Convert on camera") : qsTr("Convert")
                                enabled: win.canConvert && convertSlot.currentIndex >= 0
                                primary: win.triable === ""
                                onClicked: win.convertViewed()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 12

                            // The photo on a neutral grey, whatever the theme: a
                            // coloured background tints how colours read. Comparing
                            // puts as shot left of a line you drag, the chosen
                            // version right of it; the wheel zooms where it points.
                            Rectangle {
                                id: stage
                                objectName: "stage"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: "#1d1d1f"
                                radius: Math.min(8, theme.radius)
                                clip: true

                                readonly property var after: viewer.shown
                                readonly property var before: viewer.shot
                                readonly property bool wipe: viewer.compare && viewer.current > 0 && !viewer.shown.cropped
                                readonly property real aspect: after.width > 0 && after.height > 0 ? after.width / after.height : 1.5
                                // The picture fitted, with a margin; zoom 1 is that.
                                readonly property real fitW: Math.max(1, Math.min(width - 32, (height - 32) * aspect))
                                readonly property real fitH: fitW / aspect
                                property real zoom: 1
                                property real panX: 0
                                property real panY: 0
                                readonly property real dispW: fitW * zoom
                                readonly property real dispH: fitH * zoom
                                readonly property real imgX: (width - dispW) / 2 + panX
                                readonly property real imgY: (height - dispH) / 2 + panY
                                // The zoom at which one photo pixel is one screen pixel.
                                readonly property real fullZoom: after.width > 0 ? Math.max(1, after.width / fitW) : 1
                                readonly property real maxZoom: Math.max(2, fullZoom * 2)
                                // Past what the scaled copy holds, load the full file.
                                // It's 50 MB and more, so only while it's looked at.
                                readonly property bool sharp: dispW > 2000 && win.page === "viewer"
                                property real split: 0.5
                                property string lastPath: ""

                                function clampPan() {
                                    const mx = Math.max(0, (dispW - width) / 2), my = Math.max(0, (dispH - height) / 2)
                                    panX = Math.max(-mx, Math.min(mx, panX))
                                    panY = Math.max(-my, Math.min(my, panY))
                                }
                                // Zooms keeping the photo's point under (px, py) in place.
                                function zoomTo(z, px, py) {
                                    z = Math.max(1, Math.min(maxZoom, z))
                                    const fx = (px - imgX) / dispW, fy = (py - imgY) / dispH
                                    zoom = z
                                    panX = px - fx * dispW - (width - dispW) / 2
                                    panY = py - fy * dispH - (height - dispH) / 2
                                    clampPan()
                                }
                                function toggleFull(px, py) {
                                    if (zoom > 1.01) { zoom = 1; panX = 0; panY = 0 }
                                    else zoomTo(fullZoom, px, py)
                                }
                                onWidthChanged: clampPan()
                                onHeightChanged: clampPan()

                                // A new photo starts fitted; switching versions keeps
                                // the zoom, to compare one spot.
                                Connections {
                                    target: backend
                                    function onViewingChanged() {
                                        if (backend.viewing !== stage.lastPath) {
                                            stage.lastPath = backend.viewing
                                            stage.zoom = 1
                                            stage.panX = 0
                                            stage.panY = 0
                                        }
                                    }
                                }

                                // The chosen version, and over it, cut at the line,
                                // as shot.
                                Item {
                                    x: stage.imgX
                                    y: stage.imgY
                                    width: stage.dispW
                                    height: stage.dispH
                                    Image {
                                        id: afterImage
                                        anchors.fill: parent
                                        source: stage.after.picture || ""
                                        autoTransform: true
                                        sourceSize.width: 2400
                                        asynchronous: true
                                        mipmap: true
                                    }
                                    Image {
                                        anchors.fill: parent
                                        source: stage.sharp ? (stage.after.picture || "") : ""
                                        autoTransform: true
                                        asynchronous: true
                                        cache: false
                                        visible: status === Image.Ready
                                    }
                                }
                                Item {
                                    width: stage.wipe ? stage.split * stage.width : 0
                                    height: stage.height
                                    clip: true
                                    visible: stage.wipe
                                    Item {
                                        x: stage.imgX
                                        y: stage.imgY
                                        width: stage.dispW
                                        height: stage.dispH
                                        Image {
                                            anchors.fill: parent
                                            source: stage.wipe ? (stage.before.picture || "") : ""
                                            autoTransform: true
                                            sourceSize.width: 2400
                                            asynchronous: true
                                            mipmap: true
                                        }
                                        Image {
                                            anchors.fill: parent
                                            source: stage.wipe && stage.sharp ? (stage.before.picture || "") : ""
                                            autoTransform: true
                                            asynchronous: true
                                            cache: false
                                            visible: status === Image.Ready
                                        }
                                    }
                                }

                                BusyIndicator {
                                    anchors.centerIn: parent
                                    running: afterImage.status === Image.Loading
                                }
                                Label {
                                    anchors.centerIn: parent
                                    visible: !stage.after.picture
                                    text: qsTr("No preview yet")
                                    color: "#a0a0a6"
                                }

                                // Dragging pans a zoomed photo; double-click and Z
                                // switch between fitted and 100%; the wheel zooms.
                                MouseArea {
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton
                                    cursorShape: stage.zoom > 1 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
                                    property real lastX: 0
                                    property real lastY: 0
                                    onPressed: (mouse) => { lastX = mouse.x; lastY = mouse.y }
                                    onPositionChanged: (mouse) => {
                                        stage.panX += mouse.x - lastX
                                        stage.panY += mouse.y - lastY
                                        lastX = mouse.x
                                        lastY = mouse.y
                                        stage.clampPan()
                                    }
                                    onDoubleClicked: (mouse) => stage.toggleFull(mouse.x, mouse.y)
                                    onWheel: (wheel) => stage.zoomTo(stage.zoom * (wheel.angleDelta.y > 0 ? 1.25 : 0.8), wheel.x, wheel.y)
                                }

                                // The line between as shot and the version, with a
                                // handle to drag it by.
                                Rectangle {
                                    visible: stage.wipe
                                    x: stage.split * stage.width - 1
                                    width: 2
                                    y: Math.max(0, stage.imgY)
                                    height: Math.min(stage.height, stage.imgY + stage.dispH) - y
                                    color: "#f2f2f2"
                                }
                                Rectangle {
                                    objectName: "wipeHandle"
                                    visible: stage.wipe
                                    x: stage.split * stage.width - width / 2
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 34
                                    height: 34
                                    radius: 17
                                    color: "#f2f2f2"
                                    Label {
                                        anchors.centerIn: parent
                                        text: "‹ ›"
                                        color: "#1d1d1f"
                                        font.bold: true
                                    }
                                }
                                MouseArea {
                                    visible: stage.wipe
                                    x: stage.split * stage.width - 20
                                    width: 40
                                    height: stage.height
                                    cursorShape: Qt.SplitHCursor
                                    preventStealing: true
                                    onPositionChanged: (mouse) => {
                                        if (pressed)
                                            stage.split = Math.max(0.02, Math.min(0.98, (x + mouse.x) / stage.width))
                                    }
                                }

                                // Which side is which.
                                Caption {
                                    visible: stage.wipe
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.margins: 12
                                    text: qsTr("As shot")
                                }
                                Caption {
                                    visible: stage.wipe
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 12
                                    text: stage.after.label || ""
                                }
                                Caption {
                                    objectName: "zoomLevel"
                                    anchors.bottom: parent.bottom
                                    anchors.right: parent.right
                                    anchors.margins: 12
                                    text: stage.zoom <= 1.001 ? qsTr("Fit")
                                        : Math.round(stage.dispW / Math.max(1, stage.after.width) * 100) + "%"
                                }
                            }

                            // The version's recipe, by name and in the editor's order.
                            Rectangle {
                                objectName: "recipePanel"
                                visible: viewer.panel
                                Layout.preferredWidth: 300
                                Layout.fillHeight: true
                                radius: Math.min(8, theme.radius)
                                color: win.wash(0.05)
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 16
                                    spacing: 4
                                    Label {
                                        text: stage.after.shot ? qsTr("As shot") : qsTr("Converted with")
                                        font.pixelSize: 12
                                        color: win.muted
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10
                                        Rectangle {
                                            Layout.preferredWidth: 12
                                            Layout.preferredHeight: 12
                                            radius: 6
                                            color: win.filmColor(stage.after.film || 0)
                                        }
                                        Label {
                                            objectName: "recipePanelName"
                                            Layout.fillWidth: true
                                            text: stage.after.label || ""
                                            font.family: win.display
                                            font.pixelSize: 22
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 3
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Credit {
                                        objectName: "recipePanelCredit"
                                        Layout.fillWidth: true
                                        recipe: viewer.panel && !!stage.after.label
                                                ? (backend.savedCards[backend.recipeOf(stage.after.path || "")] || {}) : {}
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Layout.topMargin: 4
                                        Layout.rightMargin: panelBar.policy === ScrollBar.AlwaysOn ? -10 : 0
                                        spacing: 4
                                        ListView {
                                            id: panelRows
                                            objectName: "recipePanelRows"
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            clip: true
                                            boundsBehavior: Flickable.StopAtBounds
                                            ScrollBar.vertical: panelBar
                                            model: viewer.panel ? backend.grouped(stage.after.details || []) : []
                                            delegate: Column {
                                                id: setting
                                                required property var modelData
                                                required property int index
                                                width: ListView.view.width
                                                Item {
                                                    width: parent.width
                                                    height: 32
                                                    visible: setting.modelData.group !== ""
                                                    Rectangle {
                                                        width: parent.width
                                                        y: 6
                                                        height: 1
                                                        color: win.wash(0.10)
                                                    }
                                                    Label {
                                                        anchors.left: parent.left
                                                        anchors.bottom: parent.bottom
                                                        anchors.bottomMargin: 3
                                                        text: setting.modelData.group
                                                        font.pixelSize: 12
                                                        font.bold: true
                                                        color: win.muted
                                                    }
                                                }
                                                RowLayout {
                                                    width: parent.width
                                                    height: 23
                                                    spacing: 12
                                                    Label {
                                                        text: setting.modelData.label
                                                        font.pixelSize: 13
                                                        color: win.muted
                                                    }
                                                    Label {
                                                        Layout.fillWidth: true
                                                        horizontalAlignment: Text.AlignRight
                                                        text: setting.modelData.value
                                                        font.pixelSize: 13
                                                        font.weight: Font.Medium
                                                        elide: Text.ElideRight
                                                    }
                                                }
                                            }
                                        }
                                        Scroller {
                                            id: panelBar
                                            Layout.fillHeight: true
                                        }
                                    }
                                    ExampleButton {
                                        objectName: "exampleButton"
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }

                        // The same in a line, where a panel would squeeze the photo.
                        RowLayout {
                            visible: !viewer.panel
                            Layout.fillWidth: true
                            spacing: 10
                            FilmChip {
                                visible: !!stage.after.label
                                film: stage.after.film || 0
                                text: (stage.after.shot ? qsTr("As shot · %1") : "%1").arg(stage.after.label || "")
                            }
                            Label {
                                Layout.fillWidth: true
                                text: (stage.after.details || []).map(d => d.replace(": ", " ")).join("  ·  ")
                                elide: Text.ElideRight
                                color: win.muted
                                font.pixelSize: 12
                                ToolTip.visible: detailsHover.hovered && (stage.after.details || []).length > 0
                                ToolTip.text: (stage.after.details || []).join("\n")
                                HoverHandler { id: detailsHover }
                            }
                            ExampleButton { objectName: "exampleLineButton" }
                        }

                        // Every version, to pick from.
                        ListView {
                            id: versionStrip
                            objectName: "versions"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 116
                            orientation: ListView.Horizontal
                            spacing: 8
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.horizontal: versionBar
                            StripWheel { strip: versionStrip }
                            model: backend.versions
                            currentIndex: viewer.current
                            delegate: Rectangle {
                                id: thumb
                                required property var modelData
                                required property int index
                                width: 150
                                height: 116
                                radius: Math.min(4, theme.radius)
                                color: "transparent"
                                border.width: 2
                                border.color: index === viewer.current ? theme.accent : "transparent"

                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    anchors.bottomMargin: 24
                                    source: win.small(thumb.modelData.picture)
                                    sourceSize.width: 300
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectCrop
                                }
                                // The film's dot, then the name, centred together.
                                Row {
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 5
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 6
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 8
                                        height: 8
                                        radius: 4
                                        visible: (thumb.modelData.film || 0) > 0
                                        color: win.filmColor(thumb.modelData.film || 0)
                                    }
                                    Label {
                                        width: Math.min(implicitWidth, thumb.width - 24)
                                        text: thumb.modelData.shot ? qsTr("As shot") : (thumb.modelData.label || "")
                                        elide: Text.ElideRight
                                        font.pixelSize: 12
                                    }
                                }
                                Caption {
                                    visible: thumb.modelData.cropped === true
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 8
                                    padding: 4
                                    font.pixelSize: 11
                                    text: qsTr("Cropped")
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: viewer.current = thumb.index
                                }
                            }
                        }
                        Scroller {
                            id: versionBar
                            objectName: "versionBar"
                            orientation: Qt.Horizontal
                            Layout.fillWidth: true
                            Layout.topMargin: -6
                        }
                    }
                }

                // One version of a photo under a frame, to crop and straighten.
                Item {
                    id: cropPage
                    objectName: "cropPage"
                    readonly property var crop: backend.crop
                    readonly property bool canSave: crop.cropped && !backend.cropping
                    // The shapes in a panel when there's room, else in a menu.
                    readonly property bool roomy: width >= 900
                    // As the frame has it: 5:4 is 4:5 when it's upright.
                    function shape(ratio) {
                        return ratio === "shot" ? qsTr("As shot") : ratio === "free" ? qsTr("Free")
                             : crop.upright ? ratio.split(":").reverse().join(":") : ratio
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        anchors.topMargin: 8
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            ActionButton {
                                objectName: "cropBack"
                                text: (win.rightToLeft ? "→  " : "←  ") + qsTr("Photo")
                                onClicked: win.page = "viewer"
                            }
                            PaneTitle {
                                Layout.fillWidth: true
                                text: cropPage.crop.path.split("/").pop()
                                elide: Text.ElideMiddle
                            }
                            Label {
                                objectName: "cropSize"
                                visible: win.width >= 760
                                text: cropPage.crop.size.width + " × " + cropPage.crop.size.height
                                color: win.muted
                                font.pixelSize: 13
                            }
                            Picker {
                                objectName: "cropRatio"
                                visible: !cropPage.roomy
                                Layout.preferredWidth: 120
                                focusPolicy: Qt.NoFocus
                                Accessible.name: qsTr("Shape of the frame")
                                model: cropPage.crop.ratios.map(cropPage.shape)
                                currentIndex: cropPage.crop.ratios.indexOf(cropPage.crop.ratio)
                                displayText: cropPage.shape(cropPage.crop.ratio)
                                onActivated: (index) => cropPage.crop.ratio = cropPage.crop.ratios[index]
                            }
                            ActionButton {
                                objectName: "cropTurn"
                                visible: !cropPage.roomy
                                text: qsTr("Turn frame")
                                hint: qsTr("Upright or lying down")
                                onClicked: cropPage.crop.turn()
                            }
                            ActionButton {
                                objectName: "cropSave"
                                text: backend.cropping ? qsTr("Saving…") : qsTr("Save copy")
                                primary: true
                                enabled: cropPage.canSave
                                hint: qsTr("The photo itself stays as it is")
                                onClicked: backend.saveCrop()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 12

                            Rectangle {
                                id: cropStage
                                objectName: "cropStage"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: "#1d1d1f"
                                radius: Math.min(8, theme.radius)
                                clip: true
                                enabled: !backend.cropping

                                // Pixels on screen for one photo width. The frame is in
                                // whole ones, or a line of light shows beside it.
                                readonly property real unit: Math.max(1, Math.min(width - 64, (height - 64) * cropPage.crop.aspect))
                                readonly property real frameX: Math.round(width / 2 + cropPage.crop.frame.x * unit)
                                readonly property real frameY: Math.round(height / 2 + cropPage.crop.frame.y * unit)
                                readonly property real frameW: Math.round(cropPage.crop.frame.width * unit)
                                readonly property real frameH: Math.round(cropPage.crop.frame.height * unit)

                                Image {
                                    id: cropImage
                                    anchors.centerIn: parent
                                    width: cropStage.unit
                                    height: cropStage.unit / cropPage.crop.aspect
                                    source: win.page === "crop" ? cropPage.crop.picture : ""
                                    autoTransform: true
                                    sourceSize.width: 2400
                                    asynchronous: true
                                    mipmap: true
                                    antialiasing: true
                                    rotation: cropPage.crop.angle
                                }
                                BusyIndicator {
                                    anchors.centerIn: parent
                                    running: cropImage.status === Image.Loading || backend.cropping
                                    z: 1
                                }

                                // What falls away, darkened: above, below, left and right.
                                Repeater {
                                    model: [
                                        Qt.rect(0, 0, cropStage.width, cropStage.frameY),
                                        Qt.rect(0, cropStage.frameY + cropStage.frameH, cropStage.width, cropStage.height),
                                        Qt.rect(0, cropStage.frameY, cropStage.frameX, cropStage.frameH),
                                        Qt.rect(cropStage.frameX + cropStage.frameW, cropStage.frameY, cropStage.width, cropStage.frameH)
                                    ]
                                    delegate: Rectangle {
                                        required property rect modelData
                                        x: modelData.x
                                        y: modelData.y
                                        width: modelData.width
                                        height: modelData.height
                                        color: "#b01d1d1f"
                                    }
                                }

                                Item {
                                    x: cropStage.frameX
                                    y: cropStage.frameY
                                    width: cropStage.frameW
                                    height: cropStage.frameH
                                    // Thirds to place things by, and closer lines to
                                    // straighten by.
                                    Repeater {
                                        model: straighten.pressed ? 11 : 2
                                        delegate: Rectangle {
                                            required property int index
                                            x: parent.width * (index + 1) / (straighten.pressed ? 12 : 3)
                                            width: 1
                                            height: parent.height
                                            color: "#70ffffff"
                                        }
                                    }
                                    Repeater {
                                        model: straighten.pressed ? 7 : 2
                                        delegate: Rectangle {
                                            required property int index
                                            y: parent.height * (index + 1) / (straighten.pressed ? 8 : 3)
                                            width: parent.width
                                            height: 1
                                            color: "#70ffffff"
                                        }
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        color: "transparent"
                                        border.width: 1
                                        border.color: "white"
                                    }
                                }

                                // One area for it all: it takes the corner or side
                                // that's near, else the whole frame.
                                MouseArea {
                                    id: cropMouse
                                    objectName: "cropMouse"
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    preventStealing: true
                                    property var held: null
                                    property real offX: 0
                                    property real offY: 0
                                    function near(at, low, size) {
                                        const reach = Math.min(18, size / 3)
                                        return Math.abs(at - low) <= reach ? -1 : Math.abs(at - low - size) <= reach ? 1 : 0
                                    }
                                    function grip(x, y) {
                                        const s = cropStage, out = 18
                                        if (x < s.frameX - out || x > s.frameX + s.frameW + out || y < s.frameY - out || y > s.frameY + s.frameH + out)
                                            return null
                                        const side = { x: near(x, s.frameX, s.frameW), y: near(y, s.frameY, s.frameH) }
                                        // With a fixed shape only the corners resize.
                                        if (cropPage.crop.ratio !== "free" && (side.x === 0 || side.y === 0))
                                            return { x: 0, y: 0 }
                                        return side
                                    }
                                    readonly property var under: held || grip(mouseX, mouseY)
                                    cursorShape: !under ? Qt.ArrowCursor
                                        : under.x === 0 && under.y === 0 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                                        : under.y === 0 ? Qt.SizeHorCursor : under.x === 0 ? Qt.SizeVerCursor
                                        : under.x === under.y ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                                    onPressed: (mouse) => {
                                        const s = cropStage
                                        held = grip(mouse.x, mouse.y)
                                        if (!held)
                                            return
                                        // Where in the handle, or the frame, it was taken.
                                        offX = mouse.x - (s.frameX + s.frameW * (held.x + 1) / 2)
                                        offY = mouse.y - (s.frameY + s.frameH * (held.y + 1) / 2)
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (!pressed || !held)
                                            return
                                        const x = (mouse.x - offX - cropStage.width / 2) / cropStage.unit
                                        const y = (mouse.y - offY - cropStage.height / 2) / cropStage.unit
                                        if (held.x === 0 && held.y === 0)
                                            cropPage.crop.moveTo(x, y)
                                        else
                                            cropPage.crop.drag(held.x, held.y, x, y)
                                    }
                                    onReleased: held = null
                                    onCanceled: held = null
                                }

                                // The corners, thick enough to see where to pull.
                                Repeater {
                                    model: [[-1, -1], [1, -1], [-1, 1], [1, 1]]
                                    delegate: Item {
                                        id: corner
                                        required property var modelData
                                        x: cropStage.frameX + (modelData[0] > 0 ? cropStage.frameW - 20 : 0)
                                        y: cropStage.frameY + (modelData[1] > 0 ? cropStage.frameH - 20 : 0)
                                        width: 20
                                        height: 20
                                        Rectangle { width: 20; height: 3; y: corner.modelData[1] > 0 ? 17 : 0; color: "white" }
                                        Rectangle { width: 3; height: 20; x: corner.modelData[0] > 0 ? 17 : 0; color: "white" }
                                    }
                                }
                            }

                            // The shapes, with any other under them.
                            Rectangle {
                                objectName: "cropPanel"
                                visible: cropPage.roomy
                                Layout.preferredWidth: 252
                                Layout.fillHeight: true
                                color: win.panel
                                radius: Math.min(8, theme.radius)

                                ColumnLayout {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 16
                                    spacing: 8
                                    PaneTitle { text: qsTr("Shape") }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 3
                                        uniformCellWidths: true
                                        rowSpacing: 8
                                        columnSpacing: 8
                                        Repeater {
                                            model: cropPage.crop.ratios
                                            delegate: ActionButton {
                                                required property string modelData
                                                objectName: "shape:" + modelData
                                                Layout.fillWidth: true
                                                leftPadding: 4
                                                rightPadding: 4
                                                text: cropPage.shape(modelData)
                                                checked: cropPage.crop.ratio === modelData
                                                enabled: !backend.cropping
                                                onClicked: cropPage.crop.ratio = modelData
                                            }
                                        }
                                    }
                                    Label {
                                        Layout.topMargin: 8
                                        text: qsTr("Your own")
                                        color: win.muted
                                        font.pixelSize: 13
                                    }
                                    // Always width first, also right to left.
                                    RowLayout {
                                        Layout.fillWidth: true
                                        LayoutMirroring.enabled: false
                                        LayoutMirroring.childrenInherit: true
                                        spacing: 8
                                        component SideField: NameField {
                                            property int side: 0
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            font.pixelSize: 13
                                            validator: IntValidator { bottom: 1; top: 99999 }
                                            enabled: !backend.cropping
                                            // What's typed, until the frame says otherwise.
                                            function follow() { text = cropPage.crop.custom ? cropPage.shape(cropPage.crop.ratio).split(":")[side] : "" }
                                            onTextEdited: cropPage.crop.setCustom(Number(ownWidth.text), Number(ownHeight.text))
                                            onAccepted: focus = false
                                            Connections {
                                                target: cropPage.crop
                                                function onChanged() { if (!ownWidth.activeFocus && !ownHeight.activeFocus) follow() }
                                            }
                                        }
                                        SideField {
                                            id: ownWidth
                                            objectName: "ownWidth"
                                            side: 0
                                            what: qsTr("Width")
                                        }
                                        Label { text: "×"; color: win.muted }
                                        SideField {
                                            id: ownHeight
                                            objectName: "ownHeight"
                                            side: 1
                                            what: qsTr("Height")
                                        }
                                    }
                                    ActionButton {
                                        objectName: "panelTurn"
                                        Layout.fillWidth: true
                                        Layout.topMargin: 8
                                        text: qsTr("Turn frame")
                                        hint: qsTr("Upright or lying down")
                                        enabled: !backend.cropping
                                        onClicked: { win.contentItem.forceActiveFocus(); cropPage.crop.turn() }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 640
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 12
                            Label {
                                text: qsTr("Straighten")
                                font.pixelSize: 13
                            }
                            Tuner {
                                id: straighten
                                objectName: "straighten"
                                Layout.fillWidth: true
                                from: -15
                                to: 15
                                stepSize: 0.1
                                enabled: !backend.cropping
                                Accessible.name: qsTr("Straighten")
                                onMoved: cropPage.crop.angle = value
                                Binding on value { value: cropPage.crop.angle; when: !straighten.pressed }
                            }
                            Label {
                                objectName: "cropAngle"
                                Layout.preferredWidth: 52
                                horizontalAlignment: Text.AlignRight
                                text: (cropPage.crop.angle > 0 ? "+" : "") + cropPage.crop.angle.toLocaleString(Qt.locale(), "f", 1) + "°"
                                font.pixelSize: 13
                            }
                            ActionButton {
                                objectName: "cropReset"
                                text: qsTr("Reset")
                                quiet: true
                                enabled: cropPage.canSave
                                onClicked: cropPage.crop.reset()
                            }
                        }
                    }
                }
            }
        }
    }

    // What to export; where to comes from the desktop's file chooser.
    AppDialog {
        id: exportDialog
        objectName: "exportDialog"
        width: Math.min(win.width - 48, 460)
        title: qsTr("Export %Ln photos", "", win.selection.length)

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 4
            Tick {
                id: exportRaw
                objectName: "exportRaw"
                leftPadding: 0
                text: qsTr("Original RAW (RAF)")
                checked: true
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 26
                text: qsTr("The camera's file, copied as is.")
                wrapMode: Text.Wrap
                color: win.muted
            }
            Tick {
                id: exportJxl
                objectName: "exportJxl"
                leftPadding: 0
                text: qsTr("JPEG XL")
                checked: true
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 26
                text: qsTr("The camera's JPEG and every conversion, re-encoded at quality %1, recipe and EXIF kept.").arg(backend.settings.jxlQuality)
                wrapMode: Text.Wrap
                color: win.muted
            }
        }

        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: exportDialog.reject()
            }
            ActionButton {
                objectName: "exportChoose"
                text: backend.settings.exportFolder !== "" ? qsTr("Export") : qsTr("Choose folder…")
                enabled: exportRaw.checked || exportJxl.checked
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: exportDialog.accept()
            }
        }
        onAccepted: backend.exportPhotos(win.selection, exportRaw.checked, exportJxl.checked)
    }

    AppDialog {
        id: convertDialog
        objectName: "convertDialog"
        width: Math.min(win.width - 48, 460)
        // Counted as it opens: a photo and its conversions share one RAF.
        property int raws: 0
        onAboutToShow: raws = backend.rawsOf(win.selection).length
        title: qsTr("Convert %Ln photos", "", raws)

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 12
            Picker {
                id: batchSlot
                objectName: "batchSlot"
                Layout.fillWidth: true
                model: backend.convertNames
                property string picked: ""
                onActivated: picked = currentText
                onModelChanged: Qt.callLater(() => { if (picked !== "") currentIndex = find(picked) })
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The camera renders each photo's RAF with this recipe. Nothing is overwritten.")
                wrapMode: Text.Wrap
                color: win.muted
            }
            Label {
                objectName: "convertHint"
                Layout.fillWidth: true
                visible: text !== ""
                text: convertDialog.raws === 0 ? qsTr("None of the selected photos has a RAF to convert.")
                    : backend.cameraMode !== 1 ? qsTr("Set PC CONNECTION MODE to USB RAW CONV./BACKUP RESTORE to convert on the camera") : ""
                wrapMode: Text.Wrap
                color: theme.accent
            }
        }

        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: convertDialog.reject()
            }
            ActionButton {
                objectName: "convertStart"
                text: qsTr("Convert")
                enabled: convertDialog.raws > 0 && backend.cameraMode === 1 && !backend.converting && batchSlot.currentIndex >= 0
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: convertDialog.accept()
            }
        }
        onAccepted: {
            const photos = win.selection, recipe = batchSlot.currentIndex
            win.saveTo(qsTr("Convert"), folder => backend.convertPhotos(photos, recipe, folder))
        }
    }

    // A recipe from a web page or a picture of one: what was understood is
    // shown before it goes in the slot, and it goes in as unsaved edits.
    AppDialog {
        id: pasteDialog
        objectName: "pasteDialog"
        width: Math.min(win.width - 48, 860)
        height: Math.min(win.height - 48, 640)
        title: win.onRecipes ? qsTr("Add recipe") : qsTr("Paste a recipe")

        property var found: backend.readRecipe("", !win.onRecipes)
        property var doubtful: []
        property string error: ""
        property bool nameTyped: false
        readonly property string slotTitle: (backend.editor.slotTitles[backend.editor.current] || "").replace(/\s+/g, " ")

        function understand() {
            found = backend.readRecipe(pasteText.text, !win.onRecipes)
            if (!nameTyped)
                pasteName.text = found.name
        }
        // A picture on the clipboard is read; text is pasted as it is.
        function paste() {
            doubtful = []
            error = ""
            if (backend.readClipboardPicture()) {
                pasteText.clear()
            } else {
                backend.dropPicture()
                pasteText.paste()
            }
        }
        onAboutToShow: {
            nameTyped = false
            pasteText.clear()
            paste()
            // Something else was on the clipboard: start empty.
            if (found.count === 0)
                pasteText.clear()
            understand()
            pasteText.forceActiveFocus()
        }
        onClosed: backend.dropPicture()
        // Saving lands on the new recipe, using it on the slot it went in.
        function save() {
            if (backend.saveRecipe(pasteText.text, pasteName.text)) {
                pasteDialog.close()
                recipeSearch.clear()  // it may hide the new one
                win.page = "recipes"
            }
        }
        onAccepted: {
            backend.useRecipe(pasteText.text, pasteName.text)
            win.page = "camera"
        }

        Connections {
            target: backend
            function onRecipeTextRead(text, doubtful, error) {
                pasteText.text = text
                pasteDialog.doubtful = doubtful
                pasteDialog.error = error
            }
        }

        RowLayout {
            anchors.fill: parent
            spacing: 20
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10
                Image {
                    objectName: "pastedPicture"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 1
                    visible: backend.recipePicture !== ""
                    source: backend.recipePicture
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    cache: false
                    mipmap: true
                    BusyIndicator {
                                        running: backend.readingPicture
                    }
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 1
                    TextArea {
                        id: pasteText
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.tab: pasteName
                        objectName: "pasteText"
                        font.pixelSize: 13
                        topInset: 0
                        bottomInset: 0
                        topPadding: 12
                        bottomPadding: 12
                        leftPadding: 12
                        rightPadding: 12
                        background: FieldBox { lit: pasteText.activeFocus }
                        Label {
                            anchors.fill: parent
                            padding: 12
                            visible: pasteText.text === ""
                            wrapMode: Text.Wrap
                            color: win.wash(0.5)
                            text: backend.readingPicture ? qsTr("Reading the picture…") : qsTr("Paste a recipe here: its text, or a picture of it")
                        }
                        wrapMode: TextArea.Wrap
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        onTextChanged: pasteDialog.understand()
                        Keys.onPressed: event => {
                            if (event.matches(StandardKey.Paste) && backend.readClipboardPicture()) {
                                pasteDialog.doubtful = []
                                pasteDialog.error = ""
                                clear()
                                event.accepted = true
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10
                NameField {
                    id: pasteName
                    objectName: "pasteName"
                    Layout.fillWidth: true
                    what: qsTr("Recipe name")
                    maximumLength: backend.editor.maxNameLength
                    onTextEdited: pasteDialog.nameTyped = true
                }
                ScrollView {
                    id: foundScroll
                    ScrollBar.vertical: Scroller {
                        parent: foundScroll
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                    }
                    rightPadding: 14
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: foundScroll.availableWidth
                        spacing: 8
                        component Lines: ColumnLayout {
                            id: block
                            property string heading: ""
                            property var lines: []
                            property color tint: theme.foreground
                            Layout.fillWidth: true
                            visible: lines.length > 0
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: block.heading
                                wrapMode: Text.Wrap
                                font.bold: true
                                color: block.tint
                            }
                            Label {
                                Layout.fillWidth: true
                                text: block.lines.join("\n")
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: block.tint
                            }
                        }
                        Label {
                            objectName: "pasteError"
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: pasteDialog.error !== "" ? pasteDialog.error
                                : pasteText.text !== "" && pasteDialog.found.count === 0 ? qsTr("No recipe settings found in this text.") : ""
                            wrapMode: Text.Wrap
                            color: win.red
                        }
                        Lines {
                            heading: qsTr("Hard to read: check these against the picture")
                            lines: pasteDialog.doubtful
                            tint: theme.accent
                        }
                        Lines {
                            heading: qsTr("Not used")
                            lines: pasteDialog.found.problems
                            tint: win.red
                        }
                        Lines { heading: qsTr("Recipe"); lines: pasteDialog.found.settings }
                        Lines {
                            // In a picture it's more likely missed than absent.
                            heading: backend.recipePicture !== "" ? qsTr("Not found in the picture, so set to neutral: check these")
                                                                  : qsTr("Not mentioned, so set to neutral")
                            lines: pasteDialog.found.neutral
                            tint: backend.recipePicture !== "" ? theme.accent : win.muted
                        }
                        Lines {
                            heading: qsTr("Set these yourself when shooting")
                            lines: pasteDialog.found.shooting
                            tint: win.muted
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: pasteDialog.found.count > 0 && !pasteDialog.found.whole
                    text: qsTr("Without a film simulation it isn't a whole recipe to save, but its settings can be used in a slot.")
                    wrapMode: Text.Wrap
                    color: win.muted
                }
                Label {
                    Layout.fillWidth: true
                    visible: backend.editor.dirty
                    text: qsTr("Using it replaces the unsaved changes in %1.").arg(pasteDialog.slotTitle)
                    wrapMode: Text.Wrap
                    color: theme.accent
                }
            }
        }

        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: pasteDialog.reject()
            }
            ActionButton {
                objectName: "pasteUse"
                text: qsTr("Use in %1").arg(pasteDialog.slotTitle)
                visible: pasteDialog.slotTitle !== ""
                enabled: pasteDialog.found.count > 0 && pasteDialog.slotTitle !== "" && !backend.readingPicture
                focusPolicy: Qt.StrongFocus
                onClicked: pasteDialog.accept()
            }
            ActionButton {
                objectName: "pasteSave"
                text: qsTr("Save to Recipes")
                enabled: pasteDialog.found.whole && !backend.readingPicture
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: pasteDialog.save()
            }
        }
    }

    // Which slot a saved recipe goes to, and what becomes of the one there.
    // The recipe as a picture, to copy or save.
    AppDialog {
        id: cardDialog
        objectName: "cardDialog"
        title: qsTr("Share %1").arg(backend.savedEditor.name)
        onAboutToShow: backend.makeCard()
        // The picture keeps its shape, in what the window leaves.
        readonly property real pictureHeight: Math.max(200, Math.min(win.height - 260, 640))
        width: Math.min(win.width - 48, Math.max(420, pictureHeight * 0.8 + 40))
        contentItem: ColumnLayout {
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Image {
                objectName: "cardPicture"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: cardDialog.pictureHeight
                Layout.preferredWidth: cardDialog.pictureHeight * 0.8
                source: backend.card
                asynchronous: true
                mipmap: true
                fillMode: Image.PreserveAspectFit
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Anyone with Filmdial can paste this picture on their Recipes page to use the recipe.")
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: win.muted
            }
        }
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: cardDialog.close()
            }
            ActionButton {
                objectName: "cardSave"
                text: qsTr("Save…")
                focusPolicy: Qt.StrongFocus
                onClicked: {
                    backend.chooseCardFolder()
                    cardDialog.close()
                }
            }
            ActionButton {
                objectName: "cardCopy"
                text: qsTr("Copy")
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: {
                    backend.copyCard()
                    cardDialog.close()
                }
            }
        }
    }

    AppDialog {
        id: sendDialog
        objectName: "sendDialog"
        width: Math.min(win.width - 48, 460)
        title: qsTr("Send %1 to the camera").arg(backend.savedEditor.name)
        property int slot: 0
        property bool kept: true
        readonly property var target: backend.slotCards[slot] || ({})
        function pick(index) {
            slot = index
            kept = backend.slotIsSaved(index)
        }
        onAboutToShow: {
            pick(Math.min(slot, backend.slotCards.length - 1))
            keepOld.checked = true
        }

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 4
            Repeater {
                model: backend.slotCards
                RadioButton {
                    required property int index
                    required property var modelData
                    objectName: "sendSlot" + index
                    Layout.fillWidth: true
                    implicitHeight: 38
                    leftPadding: 0
                    text: "C" + modelData.number + "   " + (modelData.name || modelData.filmName)
                    checked: index === sendDialog.slot
                    onClicked: sendDialog.pick(index)
                }
            }
            Tick {
                id: keepOld
                objectName: "keepOld"
                Layout.fillWidth: true
                leftPadding: 0
                visible: !sendDialog.kept
                text: qsTr("Keep %1 in Recipes first").arg(sendDialog.target.name || sendDialog.target.filmName || "")
            }
            Label {
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: sendDialog.kept ? qsTr("The recipe now in C%1 is among your saved recipes.").arg(sendDialog.target.number || 0)
                    : keepOld.checked ? "" : qsTr("The recipe now in C%1 is replaced, and not saved in Recipes.").arg(sendDialog.target.number || 0)
                visible: text !== ""
                wrapMode: Text.Wrap
                color: sendDialog.kept ? win.muted : theme.accent
            }
            Label {
                Layout.fillWidth: true
                visible: !!sendDialog.target.rangePriority
                text: qsTr("This slot uses D-Range priority, which overrides the recipe's highlight and shadow. Turn it off on the camera first.")
                wrapMode: Text.Wrap
                color: theme.accent
            }
        }

        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: sendDialog.reject()
            }
            ActionButton {
                objectName: "sendStart"
                text: qsTr("Replace C%1").arg(sendDialog.target.number || 0)
                enabled: win.canSend
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: sendDialog.accept()
            }
        }
        onAccepted: backend.sendRecipe(sendDialog.slot, !sendDialog.kept && keepOld.checked)
    }

    AppDialog {
        id: creditDialog
        objectName: "creditDialog"
        width: Math.min(win.width - 48, 460)
        title: qsTr("Who made %1?").arg(backend.savedEditor.name)
        property int recipe: -1
        onAboutToShow: {
            recipe = backend.savedEditor.current
            const card = backend.savedCards[recipe] || {}
            creditMaker.text = card.maker || ""
            creditLink.text = card.link || ""
        }
        onOpened: creditMaker.forceActiveFocus()
        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 12
            NameField {
                id: creditMaker
                objectName: "creditMaker"
                Layout.fillWidth: true
                what: qsTr("Name of the maker")
                maximumLength: 80
                onAccepted: creditDialog.accept()
            }
            NameField {
                id: creditLink
                objectName: "creditLink"
                Layout.fillWidth: true
                what: qsTr("Link to the recipe's page")
                maximumLength: 500
                onAccepted: if (creditSave.enabled) creditDialog.accept()
            }
            Label {
                Layout.fillWidth: true
                visible: creditLink.text.trim() !== "" && backend.webAddress(creditLink.text) === ""
                text: qsTr("This isn't a web address.")
                font.pixelSize: 12
                color: win.red
            }
        }
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: creditDialog.reject()
            }
            ActionButton {
                id: creditSave
                objectName: "creditSave"
                text: qsTr("Save")
                primary: true
                enabled: creditLink.text.trim() === "" || backend.webAddress(creditLink.text) !== ""
                focusPolicy: Qt.StrongFocus
                onClicked: creditDialog.accept()
            }
        }
        onAccepted: backend.setCredit(recipe, creditMaker.text, creditLink.text)
    }

    AppDialog {
        id: deleteDialog
        objectName: "deleteDialog"
        width: Math.min(win.width - 48, 420)
        title: qsTr("Delete %1?").arg(backend.savedEditor.name)
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("It is removed from your saved recipes. Photos made with it and the camera's slots stay as they are.")
            LayoutMirroring.enabled: win.rightToLeft
        }
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: deleteDialog.reject()
            }
            ActionButton {
                text: qsTr("Delete")
                danger: true
                focusPolicy: Qt.StrongFocus
                onClicked: deleteDialog.accept()
            }
        }
        onAccepted: backend.deleteRecipe()
    }

    AppDialog {
        id: trashDialog
        objectName: "trashDialog"
        width: Math.min(win.width - 48, 440)
        property var paths: []
        property bool version: false
        property int extra: 0
        onAboutToShow: extra = backend.trashFiles(paths).length - paths.length
        title: version ? qsTr("Move this version to the trash?") : qsTr("Move %Ln photos to the trash?", "", paths.length)
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: (trashDialog.version ? qsTr("The photo itself and its other versions stay.") + " "
                   : trashDialog.extra > 0 ? qsTr("%Ln JPEGs made from them go along.", "", trashDialog.extra) + " " : "")
                  + qsTr("You can restore them from your desktop's trash.")
            LayoutMirroring.enabled: win.rightToLeft
        }
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: trashDialog.reject()
            }
            ActionButton {
                objectName: "trashConfirm"
                text: qsTr("Move to the trash")
                danger: true
                focusPolicy: Qt.StrongFocus
                onClicked: trashDialog.accept()
            }
        }
        onAccepted: {
            if (!version)
                win.selection = []
            backend.moveToTrash(paths)
        }
    }

    // A choice and what it means, in the settings.
    component Setting: ColumnLayout {
        id: setting
        property string name: ""
        property string note: ""
        default property alias control: holder.data
        Layout.fillWidth: true
        spacing: 4
        GridLayout {
            Layout.fillWidth: true
            columns: settingsDialog.wide ? 2 : 1
            columnSpacing: 16
            rowSpacing: 6
            Label {
                Layout.fillWidth: true
                text: setting.name
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            RowLayout {
                id: holder
                Layout.preferredWidth: settingsDialog.wide ? 330 : -1
                Layout.fillWidth: !settingsDialog.wide
                spacing: 8
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text !== ""
            text: setting.note
            font.pixelSize: 12
            color: win.muted
            wrapMode: Text.Wrap
        }
    }
    // A folder that was picked, and the button to pick another.
    component FolderChoice: RowLayout {
        id: folderChoice
        property string path: ""
        property string what: ""
        Layout.fillWidth: true
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: win.shortPath(folderChoice.path)
            font.pixelSize: 13
            elide: Text.ElideMiddle
            color: backend.isFolder(folderChoice.path) ? theme.foreground : win.red
            HoverHandler { id: pathHover }
            ToolTip.visible: pathHover.hovered && truncated
            ToolTip.delay: 500
            ToolTip.text: folderChoice.path
        }
        ActionButton {
            objectName: folderChoice.what + "Folder"
            text: qsTr("Change…")
            focusPolicy: Qt.StrongFocus
            onClicked: backend.chooseFolderFor(folderChoice.what)
        }
    }

    // Where to save photos made with a recipe, until there's a default.
    AppDialog {
        id: placeDialog
        objectName: "placeDialog"
        width: Math.min(win.width - 48, 520)
        title: qsTr("Where to save?")
        property string action: ""
        property var save: null
        property string folder: backend.settings.convertFolder
        property var was: ({})
        // Cancelled, nothing chosen here is kept.
        onRejected: {
            if (backend.settings.convertFolder !== was.folder)
                backend.settings.convertFolder = was.folder
            if (backend.settings.recipeFolders !== was.perRecipe)
                backend.settings.recipeFolders = was.perRecipe
        }
        function ask(action, save) {
            placeDialog.action = action
            placeDialog.save = save
            placeAlways.checked = false
            placeDialog.was = { folder: backend.settings.convertFolder, perRecipe: backend.settings.recipeFolders }
            placeBeside.checked = backend.settings.lastPlace === "beside"
            placeFolder.checked = !placeBeside.checked
            placeDialog.open()
        }
        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 4
            RadioButton {
                id: placeFolder
                objectName: "placeFolder"
                leftPadding: 0
                text: qsTr("In a folder")
            }
            FolderChoice {
                Layout.leftMargin: 26
                enabled: placeFolder.checked
                opacity: enabled ? 1 : 0.5
                path: placeDialog.folder
                what: "convert"
            }
            Label {
                objectName: "placeMissing"
                Layout.fillWidth: true
                Layout.leftMargin: 26
                visible: placeFolder.checked && !backend.isFolder(placeDialog.folder)
                text: qsTr("This folder wasn't found. Choose another.")
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: win.red
            }
            Tick {
                objectName: "placePerRecipe"
                Layout.leftMargin: 18
                enabled: placeFolder.checked
                text: qsTr("A folder per recipe")
                checked: backend.settings.recipeFolders
                onToggled: backend.settings.recipeFolders = checked
            }
            RadioButton {
                id: placeBeside
                objectName: "placeBeside"
                leftPadding: 0
                text: qsTr("Beside the original RAW photo")
            }
            Separator { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 8; Layout.bottomMargin: 4 }
            Tick {
                id: placeAlways
                objectName: "placeAlways"
                leftPadding: 0
                text: qsTr("Always save here")
            }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 26
                text: qsTr("Stops asking. You can change it in Settings.")
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: win.muted
            }
        }
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: placeDialog.reject()
            }
            ActionButton {
                objectName: "placeSave"
                text: placeDialog.action
                primary: true
                enabled: placeBeside.checked || backend.isFolder(placeDialog.folder)
                focusPolicy: Qt.StrongFocus
                onClicked: placeDialog.accept()
            }
        }
        onAccepted: {
            const place = placeBeside.checked ? "beside" : "folder"
            backend.settings.lastPlace = place
            if (placeAlways.checked)
                backend.settings.convertPlace = place
            placeDialog.save(place === "beside" ? "" : placeDialog.folder)
        }
    }

    // Each choice counts, and is kept, as soon as it's made.
    AppDialog {
        id: settingsDialog
        objectName: "settingsDialog"
        width: Math.min(win.width - 48, 640)
        height: Math.min(win.height - 48, settingsColumn.implicitHeight + 150)
        title: qsTr("Settings")
        readonly property bool wide: width >= 560
        readonly property var settings: backend.settings
        Flickable {
            id: settingsView
            anchors.fill: parent
            anchors.rightMargin: -18
            contentHeight: settingsColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: ScrollBar { policy: settingsView.contentHeight > settingsView.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            ColumnLayout {
                id: settingsColumn
                width: settingsView.width - 20
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true
                spacing: 12

                PaneTitle { text: qsTr("Photos made with a recipe") }
                Setting {
                    name: qsTr("Save them")
                    Segments {
                        readonly property var places: ["ask", "beside", "folder"]
                        objectName: "convertPlace"
                        Layout.fillWidth: true
                        options: [{ text: qsTr("Ask me") }, { text: qsTr("Beside the RAW") }, { text: qsTr("In a folder") }]
                        currentIndex: places.indexOf(settingsDialog.settings.convertPlace)
                        onActivated: index => settingsDialog.settings.convertPlace = places[index]
                    }
                }
                Setting {
                    visible: settingsDialog.settings.convertPlace !== "beside"
                    name: qsTr("Folder")
                    FolderChoice { path: settingsDialog.settings.convertFolder; what: "convert" }
                }
                Setting {
                    visible: settingsDialog.settings.convertPlace !== "beside"
                    name: qsTr("A folder per recipe")
                    note: qsTr("Inside that folder, named after the recipe.")
                    Item { Layout.fillWidth: true }
                    Switch {
                        objectName: "recipeFolders"
                        checked: settingsDialog.settings.recipeFolders
                        onToggled: settingsDialog.settings.recipeFolders = checked
                        Accessible.name: qsTr("A folder per recipe")
                    }
                }

                Separator { Layout.fillWidth: true; Layout.preferredHeight: 1 }
                PaneTitle { text: qsTr("Import from the camera") }
                Setting {
                    name: qsTr("Folder")
                    note: qsTr("One folder per day. Photos imported before stay where they are.")
                    FolderChoice { path: backend.library; what: "import" }
                }
                Setting {
                    name: qsTr("Import new photos when the camera connects")
                    Item { Layout.fillWidth: true }
                    Switch {
                        objectName: "autoImport"
                        checked: settingsDialog.settings.autoImport
                        onToggled: settingsDialog.settings.autoImport = checked
                        Accessible.name: qsTr("Import new photos when the camera connects")
                    }
                }

                Separator { Layout.fillWidth: true; Layout.preferredHeight: 1 }
                PaneTitle { text: qsTr("Export") }
                Setting {
                    name: qsTr("Export to")
                    Segments {
                        objectName: "exportPlace"
                        Layout.fillWidth: true
                        options: [{ text: qsTr("Ask me") }, { text: qsTr("In a folder") }]
                        currentIndex: settingsDialog.settings.exportFolder === "" ? 0 : 1
                        onActivated: index => {
                            if (index === 0)
                                settingsDialog.settings.exportFolder = ""
                            else if (currentIndex === 0)
                                backend.chooseFolderFor("export")
                        }
                    }
                }
                Setting {
                    visible: settingsDialog.settings.exportFolder !== ""
                    name: qsTr("Folder")
                    FolderChoice { path: settingsDialog.settings.exportFolder; what: "export" }
                }
                Setting {
                    name: qsTr("JPEG XL quality")
                    note: qsTr("90 looks the same as the JPEG at about a third of the size.")
                    Segments {
                        readonly property var qualities: [80, 90, 95, 100]
                        objectName: "jxlQuality"
                        Layout.fillWidth: true
                        options: qualities.map(quality => ({ text: String(quality) }))
                        currentIndex: qualities.indexOf(settingsDialog.settings.jxlQuality)
                        onActivated: index => settingsDialog.settings.jxlQuality = qualities[index]
                    }
                }

                Separator { Layout.fillWidth: true; Layout.preferredHeight: 1 }
                PaneTitle { text: qsTr("Window") }
                Setting {
                    name: qsTr("Colors")
                    note: win.lookNote
                    Segments {
                        readonly property var looks: ["filmbox", "darkroom", "paper", "desktop"]
                        objectName: "look"
                        Layout.fillWidth: true
                        // macOS has no themes to follow.
                        options: [{ text: qsTr("Film box") }, { text: qsTr("Darkroom") }, { text: qsTr("Paper") }].concat(backend.mac ? [] : [{ text: qsTr("Desktop") }])
                        currentIndex: looks.indexOf(settingsDialog.settings.look)
                        onActivated: index => settingsDialog.settings.look = looks[index]
                    }
                }
                Setting {
                    name: qsTr("Open on")
                    Segments {
                        readonly property var pages: ["camera", "photos", "recipes", "last"]
                        objectName: "startPage"
                        Layout.fillWidth: true
                        options: [{ text: qsTr("Camera") }, { text: qsTr("Photos") }, { text: qsTr("Recipes") }, { text: qsTr("Last used") }]
                        currentIndex: pages.indexOf(settingsDialog.settings.startPage)
                        onActivated: index => settingsDialog.settings.startPage = pages[index]
                    }
                }
                Setting {
                    name: qsTr("Photo size on the Photos page")
                    Segments {
                        readonly property var sizes: [160, 220, 340]
                        objectName: "tileSize"
                        Layout.fillWidth: true
                        options: [{ text: qsTr("Small") }, { text: qsTr("Medium") }, { text: qsTr("Large") }]
                        currentIndex: sizes.indexOf(settingsDialog.settings.tileSize)
                        onActivated: index => settingsDialog.settings.tileSize = sizes[index]
                    }
                }
                Setting {
                    name: qsTr("How Filmdial works")
                    ActionButton {
                        objectName: "settingsWelcome"
                        text: qsTr("Show the introduction")
                        focusPolicy: Qt.StrongFocus
                        onClicked: {
                            settingsDialog.close()
                            win.introduce = true
                        }
                    }
                }

                Separator { Layout.fillWidth: true; Layout.preferredHeight: 1 }
                PaneTitle { text: qsTr("Recipe tips") }
                Setting {
                    name: qsTr("Suggest recipes for a photo")
                    note: qsTr("Adds a Suggest button to Four recipes. A model on this computer looks at the photo; the photo isn't sent anywhere else. You need a program such as llama.cpp, Ollama or LM Studio, with a model that can see pictures.")
                    Item { Layout.fillWidth: true }
                    Switch {
                        objectName: "tips"
                        checked: settingsDialog.settings.tips
                        onToggled: settingsDialog.settings.tips = checked
                        Accessible.name: qsTr("Suggest recipes for a photo")
                    }
                }
                Setting {
                    visible: settingsDialog.settings.tips
                    name: qsTr("Address of the model's server")
                    note: tipsServer.wrong ? qsTr("This has to be an address on this computer, such as http://127.0.0.1:8080.") : ""
                    NameField {
                        id: tipsServer
                        objectName: "tipsServer"
                        readonly property bool wrong: !backend.isLocalServer(text)
                        Layout.fillWidth: true
                        font.pixelSize: 13
                        font.weight: Font.Normal
                        what: qsTr("Address of the model's server")
                        text: settingsDialog.settings.tipsServer
                        // Only one that works is kept.
                        onEditingFinished: if (!wrong) settingsDialog.settings.tipsServer = text.trim()
                    }
                }

                Separator { Layout.fillWidth: true; Layout.preferredHeight: 1 }
                PaneTitle { text: qsTr("About the recipes") }
                Label {
                    objectName: "recipeCredits"
                    Layout.fillWidth: true
                    text: qsTr("Many recipes come from Fuji X Weekly, film.recipes, Instagram and other places online, and belong to the people who made them. Is one of them yours, and you'd rather not have it in Filmdial? Write to me and I'll remove it.")
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Made a recipe you're proud of? Send it to me too, and I will include it in the collection.")
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "makers"
                    // Everyone credited, most recipes first; "A & B" are two.
                    readonly property string names: {
                        const count = {}
                        for (const card of backend.savedCards)
                            for (const name of (card.maker || "").split(/\s*[&,]\s*/))
                                if (name)
                                    count[name] = (count[name] || 0) + 1
                        return Object.keys(count).sort((a, b) => count[b] - count[a] || a.localeCompare(b)).join(", ")
                    }
                    Layout.fillWidth: true
                    visible: names !== ""
                    text: qsTr("Thanks to %1.").arg(names)
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
                ActionButton {
                    objectName: "writeToMe"
                    text: "filmdial@mailbox.org"
                    focusPolicy: Qt.StrongFocus
                    hint: qsTr("Write an email")
                    onClicked: Qt.openUrlExternally("mailto:filmdial@mailbox.org")
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Filmdial is an independent app, not made or endorsed by Fujifilm.")
                    font.pixelSize: 12
                    color: win.muted
                    wrapMode: Text.Wrap
                }
            }
        }
        footer: DialogActions {
            ActionButton {
                objectName: "settingsDone"
                text: qsTr("Done")
                primary: true
                focusPolicy: Qt.StrongFocus
                onClicked: settingsDialog.close()
            }
        }
    }

    // The introduction opens by itself once, unless the app was started with
    // a photo. main.cpp asks for that; tests start without it.
    property bool greets: false
    // It's wanted: it opens as soon as no dialog, list or tip is open.
    property bool introduce: false
    readonly property bool introducing: win.introduce && !Overlay.overlay.visible
    onIntroducingChanged: Qt.callLater(win.openWelcome)
    function openWelcome() {
        if (!win.introducing)
            return
        win.introduce = false
        welcomeLoader.active = true
    }
    // Made when it's shown, and gone after, so it costs a start nothing.
    Loader {
        id: welcomeLoader
        active: false
        sourceComponent: AppDialog {
            id: welcome
            objectName: "welcome"
            property int page: 0
            readonly property int last: 2
            readonly property var titles: [qsTr("Welcome to Filmdial"), qsTr("Try recipes on a photo"), qsTr("Keep what you like")]
            function go(to) {
                const onBack = welcomeBack.activeFocus
                page = Math.max(0, Math.min(last, to))
                // Back goes away on the first page, and would take the keyboard with it.
                if (page === 0 && onBack)
                    welcomeNext.forceActiveFocus()
            }
            title: titles[page]
            width: Math.min(win.width - 48, 580)
            height: Math.min(win.height - 48, implicitHeight)
            Component.onCompleted: open()
            onOpened: welcomeNext.forceActiveFocus()
            // Skipped or read, it's been seen.
            onClosed: {
                backend.settings.introduced = true
                Qt.callLater(() => welcomeLoader.active = false)
            }
            // Buttons answer to Space by themselves, not to Enter.
            Shortcut { sequences: ["Return", "Enter"]; enabled: welcome.opened && win.onButton; onActivated: win.focused.click() }
            Shortcut { sequence: "Left"; enabled: welcome.opened; onActivated: welcome.go(welcome.page + (win.rightToLeft ? 1 : -1)) }
            Shortcut { sequence: "Right"; enabled: welcome.opened; onActivated: welcome.go(welcome.page + (win.rightToLeft ? -1 : 1)) }
            Loader {
                id: welcomePages
                anchors.fill: parent
                Component.onCompleted: setSource("qrc:/Welcome.qml", { win: win })
                Binding { target: welcomePages.item; property: "page"; value: welcome.page }
            }
            footer: DialogActions {
                RowLayout {
                    Layout.preferredWidth: welcome.width - 40
                    spacing: 8
                    // The sides are as wide as each other, so the dots stay in the middle.
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        ActionButton {
                            objectName: "welcomeSkip"
                            text: qsTr("Skip")
                            quiet: true
                            focusPolicy: Qt.StrongFocus
                            onClicked: welcome.close()
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Repeater {
                        model: welcome.last + 1
                        delegate: AbstractButton {
                            id: pageDot
                            required property int index
                            objectName: "welcomeDot" + index
                            implicitWidth: 24
                            implicitHeight: 24
                            focusPolicy: Qt.TabFocus
                            Accessible.name: welcome.titles[index]
                            onClicked: welcome.go(index)
                            contentItem: Item {
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 10
                                    height: 10
                                    radius: 5
                                    color: pageDot.index === welcome.page ? theme.accent : win.wash(pageDot.hovered ? 0.5 : 0.25)
                                }
                            }
                            background: Rectangle {
                                radius: 12
                                color: "transparent"
                                border.width: pageDot.visualFocus ? 2 : 0
                                border.color: theme.accent
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: 8
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            id: welcomeBack
                            objectName: "welcomeBack"
                            // Keeps its place, so nothing moves.
                            enabled: welcome.page > 0
                            opacity: enabled ? 1 : 0
                            text: qsTr("Back")
                            focusPolicy: Qt.StrongFocus
                            onClicked: welcome.go(welcome.page - 1)
                        }
                        ActionButton {
                            id: welcomeNext
                            objectName: "welcomeNext"
                            text: welcome.page === welcome.last ? qsTr("Get started") : qsTr("Next")
                            primary: true
                            focusPolicy: Qt.StrongFocus
                            onClicked: welcome.page === welcome.last ? welcome.close() : welcome.go(welcome.page + 1)
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        // The window's own shortcuts are off under it.
        Shortcut { sequence: "?"; enabled: help.opened; onActivated: help.close() }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: win.wash(0.2)
            radius: Math.min(12, theme.radius)
        }
        Overlay.modal: Rectangle { color: "#99000000" }

        component KeyGroup: ColumnLayout {
            id: group
            property string heading: ""
            property var keys: []
            Layout.alignment: Qt.AlignTop
            spacing: 6
            PaneTitle { text: group.heading }
            Repeater {
                model: group.keys
                delegate: RowLayout {
                    required property var modelData
                    spacing: 12
                    Label {
                        Layout.preferredWidth: 116
                        text: backend.keys(modelData.keys)
                        color: theme.accent
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.preferredWidth: 270
                        text: modelData.action
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
        Flickable {
            id: helpView
            implicitWidth: Math.min(win.width - 80, helpColumns.implicitWidth + 14)
            implicitHeight: Math.min(win.height - 80, helpColumns.implicitHeight)
            contentWidth: helpColumns.implicitWidth
            contentHeight: helpColumns.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: Scroller {}
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            GridLayout {
                id: helpColumns
                columns: win.width >= 940 ? 2 : 1
                columnSpacing: 32
                rowSpacing: 20
                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    spacing: 20
                    KeyGroup {
                        heading: qsTr("Everywhere")
                        keys: [
                            { keys: "1  2  3", action: qsTr("Camera, photos or recipes") },
                            { keys: "Space", action: qsTr("Import new photos from the card") },
                            { keys: "?", action: qsTr("Show or hide the shortcuts") },
                            { keys: "Ctrl+,", action: qsTr("Settings") },
                            { keys: "Q", action: qsTr("Quit") }
                        ]
                    }
                    ActionButton {
                        objectName: "helpWelcome"
                        text: qsTr("Show the introduction")
                        focusPolicy: Qt.StrongFocus
                        onClicked: {
                            help.close()
                            win.introduce = true
                        }
                    }
                    KeyGroup {
                        heading: qsTr("Camera and Recipes")
                        keys: [
                            { keys: "Ctrl+PgUp PgDn", action: qsTr("Previous or next slot or recipe") },
                            { keys: "F", action: qsTr("On Recipes: add to favorites, or remove") },
                            { keys: "Ctrl+F", action: qsTr("Search the recipes") },
                            { keys: "Ctrl+S", action: qsTr("Save the slot to the camera, or the recipe") },
                            { keys: "Ctrl+Z", action: qsTr("Revert the changes") },
                            { keys: "Ctrl+V", action: qsTr("Paste a recipe, as text or a picture") },
                            { keys: "Ctrl+D", action: qsTr("Save the slot's recipe to Recipes") },
                            { keys: "Ctrl+Enter", action: qsTr("On Recipes: send to a slot on the camera") },
                            { keys: "Ctrl+Shift+C", action: qsTr("On Recipes: make a picture of the recipe to share") },
                            { keys: "Delete", action: qsTr("On Recipes: delete the recipe") },
                            { keys: "← →", action: qsTr("Previous or next photo to try recipes on") },
                            { keys: "Ctrl+R", action: qsTr("Render the preview now") },
                            { keys: "Ctrl+Shift+S", action: qsTr("Save the preview as a photo") }
                        ]
                    }
                }
                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    spacing: 20
                    KeyGroup {
                        heading: qsTr("Photos")
                        keys: [
                            { keys: "Ctrl+Click", action: qsTr("Select a photo; Shift+Click selects a run") },
                            { keys: "T", action: qsTr("Try recipes on the open or selected photo") },
                            { keys: "4", action: qsTr("See the photo in four recipes side by side") },
                            { keys: "F", action: qsTr("Star the open or selected photos, or remove their stars") },
                            { keys: "Delete", action: qsTr("Move the open or selected photos to the trash") },
                            { keys: "Ctrl+A", action: qsTr("Select every photo") },
                            { keys: "Ctrl+Enter", action: qsTr("Convert the photo, or the selected ones, on the camera") },
                            { keys: "Ctrl+E", action: qsTr("Export the selected photos") },
                            { keys: "Ctrl+O", action: qsTr("Add a folder of photos") },
                            { keys: "Backspace", action: qsTr("Up to the folder around this one") },
                            { keys: "PgUp PgDn", action: qsTr("Scroll the library") },
                            { keys: "Home End", action: qsTr("Newest or oldest photos") }
                        ]
                    }
                    KeyGroup {
                        heading: qsTr("One photo")
                        keys: [
                            { keys: "← →", action: qsTr("Previous or next version of a photo") },
                            { keys: "C", action: qsTr("Compare with the photo as shot") },
                            { keys: "R", action: qsTr("Crop and straighten a copy") },
                            { keys: "Z", action: qsTr("Fit or 100%; the wheel zooms, dragging pans") },
                            { keys: "+  −  0", action: qsTr("Zoom in, out, or fit") },
                            { keys: "Esc", action: qsTr("Back to the library") }
                        ]
                    }
                }
            }
        }
    }

    AppDialog {
        id: quitDialog
        objectName: "quitDialog"
        title: win.unsaved ? qsTr("Quit without saving?") : qsTr("Stop converting?")
        // Escape cancels: the answer that loses nothing.
        footer: DialogActions {
            ActionButton {
                text: qsTr("Cancel")
                quiet: true
                focusPolicy: Qt.StrongFocus
                onClicked: quitDialog.reject()
            }
            ActionButton {
                text: win.unsaved ? qsTr("Quit without saving") : qsTr("Stop and quit")
                danger: true
                focusPolicy: Qt.StrongFocus
                onClicked: quitDialog.discarded()
            }
        }
        onDiscarded: {
            win.quitting = true
            backend.stopConverting()
            quitDialog.close()
            // Not Qt.quit(): what must be finished goes on without the window.
            win.close()
        }

        width: 420

        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: (win.unsaved ? qsTr("Some recipe changes aren't saved yet. They are lost if you quit now.") : "")
                  + (win.unsaved && win.unfinished ? "\n\n" : "")
                  + (backend.convertTotal > 0 ? qsTr("Photos are still being converted. The one the camera is at is finished, the rest aren't converted.")
                     : backend.previewSaving ? qsTr("A photo is still being made to save. It isn't saved if you quit now.") : "")
            LayoutMirroring.enabled: win.rightToLeft
        }
    }
}
