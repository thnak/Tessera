// SPDX-License-Identifier: MIT
import QtQuick

// 1000 rows of 40 px; main.cpp advances contentY by a fixed pixel step per frame.
Rectangle {
    width: 800
    height: 600
    color: "#202124"

    ListView {
        id: list
        objectName: "list"
        anchors.fill: parent
        model: 1000
        interactive: false
        delegate: Rectangle {
            width: list.width
            height: 40
            color: index % 2 === 0 ? "#2b2d31" : "#232427"

            Rectangle {
                width: 24
                height: 24
                radius: 12
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                color: index % 3 === 0 ? "#34a853" : "#fbbc04"
            }
            Text {
                x: 44
                anchors.verticalCenter: parent.verticalCenter
                text: "Row " + index
                color: "#ffffff"
                font.pixelSize: 16
            }
        }
    }
}
