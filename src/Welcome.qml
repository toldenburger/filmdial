import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What's inside the introduction: three pages, each a picture drawn here and
// three short lines. Main.qml makes it only when it's shown, and passes in
// the window and the page.
ColumnLayout {
    id: welcome
    required property var win
    property int page: 0
    spacing: 16
    LayoutMirroring.enabled: win.rightToLeft
    LayoutMirroring.childrenInherit: true

    // The colors of a roll of film rather than the theme's: a photo looks the
    // same in every look.
    component Photo: Rectangle {
        id: photo
        property color sky: "#a9cbd9"
        property color sun: "#fff3cf"
        property color far: "#6d9a86"
        property color near: "#3f6b52"
        radius: Math.min(3, theme.radius)
        color: "#fbf9f3"
        border.color: win.wash(0.25)
        Rectangle {
            anchors.fill: parent
            anchors.margins: 3
            color: photo.sky
            clip: true
            Rectangle { x: parent.width * 0.66; y: parent.height * 0.14; width: parent.height * 0.24; height: width; radius: width / 2; color: photo.sun }
            Rectangle { x: parent.width * 0.3; y: parent.height * 0.5; width: parent.width; height: width; radius: width / 2; color: photo.far }
            Rectangle { x: -parent.width * 0.35; y: parent.height * 0.6; width: parent.width * 1.1; height: width; radius: width / 2; color: photo.near }
        }
    }
    component Dot: Rectangle {
        implicitWidth: 5
        implicitHeight: 5
        radius: 2.5
        color: theme.accent
    }
    component Dots: Row {
        spacing: 6
        Repeater { model: 5; delegate: Dot { opacity: 0.35 + index * 0.16; required property int index } }
    }
    // A picture of 440 by 130, made smaller where there's less room, in a
    // frame, over the page's lines.
    component Page: Item {
        id: sheet
        default property alias drawing: canvas.data
        property var lines: []
        implicitWidth: sheetColumn.implicitWidth
        implicitHeight: sheetColumn.implicitHeight
        ColumnLayout {
            id: sheetColumn
            anchors.fill: parent
            spacing: 12
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 70
                Layout.preferredHeight: 170
                Layout.bottomMargin: 4
                radius: Math.min(8, theme.radius)
                color: win.panel
                clip: true
                Item {
                    id: canvas
                    anchors.centerIn: parent
                    width: 440
                    height: 130
                    scale: Math.min(1, (parent.width - 16) / width, (parent.height - 16) / height)
                }
            }
            Repeater {
                model: sheet.lines
                delegate: RowLayout {
                    id: line
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 12
                    Dot { Layout.alignment: Qt.AlignTop; Layout.topMargin: 7 }
                    Label {
                        objectName: "welcomeLine"
                        Layout.fillWidth: true
                        text: line.modelData
                        textFormat: Text.StyledText
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignLeft
                    }
                }
            }
        }
    }
    // Names of buttons and of the camera's modes, never broken over two lines.
    function named(text) { return "<font color=\"" + theme.accent + "\">" + text.replace(/ /g, "&nbsp;") + "</font>" }

    StackLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: welcome.page

        // The camera, its cable, and the photos on the computer.
        Page {
            lines: [
                qsTr("Bring in the photos from your Fujifilm camera, and see them with other film recipes."),
                qsTr("To bring in photos, set PC CONNECTION MODE on the camera to %1.").arg(welcome.named("USB CARD READER")),
                qsTr("For recipes and converting, set it to %1.").arg(welcome.named("USB RAW CONV./BACKUP RESTORE"))
            ]
            Row {
                anchors.centerIn: parent
                spacing: 18
                Item {
                    width: 136
                    height: 100
                    anchors.verticalCenter: parent.verticalCenter
                    // Dials, the viewfinder, the body, its grip, the lens.
                    Rectangle { x: 14; y: 12; width: 24; height: 10; radius: 2; color: win.muted }
                    Rectangle { x: 98; y: 12; width: 24; height: 10; radius: 2; color: theme.accent }
                    Rectangle { x: 46; y: 4; width: 44; height: 26; radius: 6; color: "#3a3c39"; border.color: "#6a6d68" }
                    Rectangle { y: 20; width: 136; height: 76; radius: 9; color: "#3a3c39"; border.color: "#6a6d68" }
                    Rectangle { x: 1; y: 36; width: 134; height: 44; color: "#232522" }
                    Rectangle {
                        x: 36
                        y: 26
                        width: 64
                        height: 64
                        radius: 32
                        color: "#161816"
                        border.color: "#8b8e88"
                        border.width: 3
                        Rectangle { anchors.centerIn: parent; width: 38; height: 38; radius: 19; color: "#2d4a5a" }
                        Rectangle { x: 20; y: 19; width: 11; height: 11; radius: 5.5; color: "#a9cbd9" }
                    }
                }
                Dots { anchors.verticalCenter: parent.verticalCenter }
                Rectangle {
                    width: 176
                    height: 116
                    anchors.verticalCenter: parent.verticalCenter
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.color: win.wash(0.35)
                    Grid {
                        anchors.centerIn: parent
                        columns: 2
                        spacing: 8
                        Photo { width: 72; height: 46 }
                        Photo { width: 72; height: 46; sky: "#f1c08a"; far: "#b46a4c"; near: "#5e3a3c" }
                        Photo { width: 72; height: 46; sky: "#d5d5d2"; sun: "#ffffff"; far: "#8b8b88"; near: "#3d3d3b" }
                        Photo { width: 72; height: 46; sky: "#8fb7c9"; far: "#c99a4e"; near: "#7d5a2c" }
                    }
                }
            }
        }

        // One photo with three recipes, one of them chosen, and its settings.
        Page {
            lines: [
                qsTr("Open a photo, press %1, and click a recipe to see your photo with it.").arg(welcome.named(qsTr("Try recipes"))),
                qsTr("Change a setting, and the picture follows. The camera makes it, so keep it connected."),
                qsTr("Just try things. Nothing changes on the camera until you save, and your photo stays as it is.")
            ]
            Row {
                anchors.centerIn: parent
                spacing: 18
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Repeater {
                        model: [{ film: 17, ink: 46 }, { film: 11, ink: 58 }, { film: 12, ink: 38 }]
                        delegate: Rectangle {
                            id: recipe
                            required property int index
                            required property var modelData
                            width: 96
                            height: 32
                            radius: Math.min(6, theme.radius)
                            color: win.wash(0.08)
                            border.width: index === 0 ? 2 : 0
                            border.color: theme.accent
                            Row {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8
                                Rectangle { width: 10; height: 10; radius: 5; color: win.filmColor(recipe.modelData.film) }
                                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: recipe.modelData.ink; height: 4; radius: 2; color: win.wash(0.45) }
                            }
                        }
                    }
                }
                Photo {
                    width: 172
                    height: 116
                    anchors.verticalCenter: parent.verticalCenter
                    sky: "#f1c08a"
                    far: "#b46a4c"
                    near: "#5e3a3c"
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 18
                    Repeater {
                        model: [0.7, 0.35, 0.55]
                        delegate: Rectangle {
                            id: track
                            required property real modelData
                            width: 96
                            height: 4
                            radius: 2
                            color: win.wash(0.2)
                            Rectangle { anchors.left: parent.left; width: parent.width * track.modelData; height: 4; radius: 2; color: theme.accent }
                            Rectangle {
                                anchors.left: parent.left
                                anchors.leftMargin: parent.width * track.modelData - 7
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14
                                height: 14
                                radius: 7
                                color: theme.foreground
                            }
                        }
                    }
                }
            }
        }

        // A favorite recipe on its way to C1 to C4.
        Page {
            lines: [
                qsTr("Keep the picture with %1, or open a photo and press %2.").arg(welcome.named(qsTr("Save photo"))).arg(welcome.named(qsTr("Convert on camera"))),
                qsTr("On the Recipes page, paste one with %1 as text or a picture. Star the best, and send one to C1, C2, C3 or C4.").arg(welcome.named(backend.keys("Ctrl+V"))),
                qsTr("Press %1 for all shortcuts, and to see this introduction again.").arg(welcome.named("?"))
            ]
            Row {
                anchors.centerIn: parent
                spacing: 18
                Rectangle {
                    width: 150
                    height: 116
                    anchors.verticalCenter: parent.verticalCenter
                    radius: Math.min(8, theme.radius)
                    color: theme.background
                    border.color: win.wash(0.35)
                    Photo { anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 10; width: 76; height: 52; sky: "#f1c08a"; far: "#b46a4c"; near: "#5e3a3c" }
                    Label {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        text: "★"
                        font.pixelSize: 26
                        color: win.filmColor(17)
                    }
                    Column {
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.margins: 12
                        spacing: 7
                        Repeater {
                            model: [110, 84, 98]
                            delegate: Rectangle { required property int modelData; width: modelData; height: 4; radius: 2; color: win.wash(0.4) }
                        }
                    }
                }
                Dots { anchors.verticalCenter: parent.verticalCenter }
                Grid {
                    anchors.verticalCenter: parent.verticalCenter
                    columns: 2
                    spacing: 8
                    Repeater {
                        model: 4
                        delegate: Rectangle {
                            id: slot
                            required property int index
                            width: 62
                            height: 50
                            radius: Math.min(8, theme.radius)
                            color: index === 0 ? theme.accent : win.wash(0.08)
                            Label {
                                anchors.centerIn: parent
                                text: "C" + (slot.index + 1)
                                font.family: win.display
                                font.pixelSize: 22
                                color: slot.index === 0 ? theme.accentForeground : theme.foreground
                            }
                        }
                    }
                }
            }
        }
    }
}
