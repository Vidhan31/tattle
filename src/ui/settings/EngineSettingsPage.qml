pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Tattle
import "../controls"

Item {
    id: root

    signal navigateRequested(string target)

    implicitWidth: 500
    implicitHeight: contentColumn.implicitHeight

    ColumnLayout {
        id: contentColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: Theme.spacingLg

        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.spacingXs
            Layout.bottomMargin: Theme.spacingSm
            spacing: 4

            StyledText {
                text: qsTr("Transcription Mode")
                variant: "heading"
            }

            StyledText {
                text: qsTr("Choose how your speech is converted to text, and set up automatic offline mode")
                variant: "caption"
                colorRole: "secondary"
            }
        }

        EngineModeSwitcherCard {
            Layout.fillWidth: true
        }

        StyledCard {
            title: qsTr("Text Cleanup")
            description: qsTr(
                             "Choose how transcripts are cleaned up after recognition. Cloud transcription still sends audio to your selected provider.")

            ListModel {
                id: cleanupModeOptionsModel
                ListElement {
                    name: "Off"
                    code: "Off"
                }
                ListElement {
                    name: "On device · English"
                    code: "Local"
                }
                ListElement {
                    name: "Groq · Cloud transcription only"
                    code: "Groq"
                }
            }

            PreferenceRow {
                title: qsTr("Cleanup Mode")
                description: AppSettings.cleanupMode === "Local" ? qsTr(
                                                                       "Removes fillers, stutters, and self-corrections locally. No transcript upload. May edit verbatim output.") :
                                                                   (AppSettings.cleanupMode === "Groq" ? qsTr(
                                                                                                             "Polishes cloud transcripts with Groq using your preset and prompt.") :
                                                                                                         qsTr("Keeps provider output as returned, including formatting the provider already performed."))
                layoutVertical: true

                StyledComboBox {
                    id: cleanupModeCombo
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "code"
                    model: cleanupModeOptionsModel
                    currentIndex: {
                        const idx = indexOfValue(AppSettings.cleanupMode);
                        return idx >= 0 ? idx : 0;
                    }
                    onActivated: {
                        AppSettings.cleanupMode = currentValue;
                    }
                }
            }

            StyledDivider {
                visible: AppSettings.cleanupMode === "Local"
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                visible: AppSettings.cleanupMode === "Local"

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacingMd

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        StyledText {
                            text: qsTr("CleanupTagger V3.1 (INT8 ONNX)")
                            variant: "body"
                            customWeight: Font.Medium
                        }

                        StyledText {
                            variant: "caption"
                            colorRole: "secondary"
                            text: {
                                if (!ModelClient.cleanupBackendAvailable) {
                                    return qsTr("ONNX Runtime backend is not compiled into this build");
                                }
                                if (ModelClient.cleanupModelDownloading) {
                                    return qsTr("Downloading… %1").arg(ModelClient.cleanupModelBytes);
                                }
                                if (ModelClient.cleanupModelState === "warming") {
                                    return qsTr("Warming up model…");
                                }
                                if (ModelClient.cleanupModelState === "ready") {
                                    return qsTr("Ready · Runs on CPU");
                                }
                                if (ModelClient.cleanupModelState === "error") {
                                    return ModelClient.cleanupModelError.length > 0 ? ModelClient.cleanupModelError :
                                                                                      qsTr("Failed to load model");
                                }
                                if (ModelClient.cleanupModelInstalled) {
                                    return qsTr("Installed · Waiting to warm up");
                                }
                                return qsTr("Not downloaded · %1").arg(ModelClient.cleanupModelBytes.length > 0
                                                                       ? ModelClient.cleanupModelBytes : "25.7 MiB");
                            }
                        }
                    }

                    StyledButton {
                        visible: ModelClient.cleanupBackendAvailable && !ModelClient.cleanupModelInstalled &&
                                 !ModelClient.cleanupModelDownloading
                        text: ModelClient.cleanupModelError.length > 0 ? qsTr("Retry") : qsTr("Download")
                        variant: "primary"
                        onClicked: ModelClient.startCleanupModelDownload()
                    }

                    StyledButton {
                        visible: ModelClient.cleanupModelDownloading
                        text: qsTr("Cancel")
                        variant: "secondary"
                        onClicked: ModelClient.cancelCleanupModelDownload()
                    }

                    StyledButton {
                        visible: ModelClient.cleanupModelInstalled && !ModelClient.cleanupModelDownloading
                        text: qsTr("Remove")
                        variant: "secondary"
                        onClicked: ModelClient.removeCleanupModel()
                    }
                }

                ProgressBar {
                    Layout.fillWidth: true
                    visible: ModelClient.cleanupModelDownloading
                    from: 0.0
                    to: 1.0
                    value: ModelClient.cleanupModelProgress
                }

                StyledText {
                    Layout.fillWidth: true
                    visible: !ModelClient.cleanupModelDownloading && ModelClient.cleanupModelError.length > 0
                             && ModelClient.cleanupModelState !== "error"
                    text: ModelClient.cleanupModelError
                    variant: "caption"
                    colorRole: "danger"
                    wrapMode: Text.Wrap
                }
            }
        }

        StyledCard {
            title: qsTr("More Settings")
            description: DaemonClient.activeBackend === DaemonClient.Cloud ? qsTr(
                                                                                 "Set up your cloud account, choose a provider, and configure text cleanup") :
                                                                             qsTr("Manage downloaded speech models and hardware acceleration")

            StyledButton {
                text: DaemonClient.activeBackend === DaemonClient.Cloud ? qsTr("Cloud Settings") : qsTr(
                                                                              "Offline Settings")
                iconSource: DaemonClient.activeBackend === DaemonClient.Cloud
                            ? "qrc:/qt/qml/Tattle/assets/icons/cloud.svg" : "qrc:/qt/qml/Tattle/assets/icons/cpu.svg"
                variant: "secondary"
                Layout.fillWidth: true
                onClicked: root.navigateRequested(DaemonClient.activeBackend === DaemonClient.Cloud ? "cloud" :
                                                                                                      "offline")
            }
        }
    }
}
