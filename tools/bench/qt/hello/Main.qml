// SPDX-License-Identifier: MIT
import QtQuick

// One rotating rectangle plus a label: the smallest scene that keeps presenting frames.
Rectangle {
    width: 800
    height: 600
    color: "#202124"

    Text {
        anchors.centerIn: parent
        text: "Hello, Qt Quick"
        color: "#ffffff"
        font.pixelSize: 32
    }

    Rectangle {
        width: 120
        height: 120
        radius: 12
        color: "#4285f4"
        x: 40
        y: 40
        RotationAnimation on rotation {
            from: 0
            to: 360
            duration: 2000
            loops: Animation.Infinite
        }
    }
}
