import QtQuick 2.0
import AndroidCompatibilityLayer.Preview 1.0

Item {
    id: root
    property var clipPath: null
    property bool complexClip: false
    default property alias content: clipped.data

    SceneClipMask {
        id: clipped
        anchors.fill: parent
        clip: true
        path: root.clipPath
        layer.enabled: root.complexClip
        layer.effect: ShaderEffect {
            property variant source
            property variant maskSource: maskSourceItem
            fragmentShader: "
                varying highp vec2 qt_TexCoord0;
                uniform sampler2D source;
                uniform sampler2D maskSource;
                uniform lowp float qt_Opacity;
                void main() {
                    gl_FragColor = texture2D(source, qt_TexCoord0)
                        * texture2D(maskSource, qt_TexCoord0).a * qt_Opacity;
                }"
        }
    }
    SceneClipMask {
        id: mask
        anchors.fill: parent
        path: root.clipPath
        drawMask: true
        visible: root.complexClip
    }
    ShaderEffectSource {
        id: maskSourceItem
        sourceItem: mask
        hideSource: true
        live: true
        visible: false
    }
}
