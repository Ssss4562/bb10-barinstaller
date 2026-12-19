import bb.cascades 1.4

Page {
    id: rootPage
    titleBar: TitleBar {
        title: "BAR Installer"
    }

    content: Container {
        layout: StackLayout {
            orientation: LayoutOrientation.TopToBottom
        }

        Container {
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            horizontalAlignment: HorizontalAlignment.Fill
            topPadding: 20
            leftPadding: 20
            rightPadding: 20
            bottomPadding: 10

            Button {
                text: "Refresh"
                onClicked: {
                    rootPage.loadList();
                }
            }
            Label {
                id: statusLabel
                text: "Starting..."
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                textStyle {
                    base: SystemDefaults.TextStyles.BodyText
                    color: Color.White
                }
            }
        }

        ListView {
            id: barList
            dataModel: ArrayDataModel {
                id: barModel
            }
            onTriggered: {
                var item = dataModel.data(indexPath);
                if (item && item.path) {
                    rootPage.installBar(item.path, item.name);
                }
            }
            listItemComponents: [
                ListItemComponent {
                    type: "item"
                    StandardListItem {
                        title: ListItemData.name
                        description: ListItemData.sizeText + " - tap to install"
                    }
                }
            ]
        }
    }

    onCreationCompleted: {
        rootPage.loadList();
    }

    function loadList() {
        console.log("BARINSTALLER: loadList called");
        statusLabel.text = "Scanning...";
        var xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function() {
            if (xhr.readyState === 4) {
                console.log("BARINSTALLER: DONE status=" + xhr.status);
                if (xhr.status === 200) {
                    barModel.clear();
                    var lines = xhr.responseText.split("\n");
                    var count = 0;
                    for (var i = 0; i < lines.length; i++) {
                        var line = lines[i];
                        if (!line || line.length < 3) continue;
                        var parts = line.split("\t");
                        if (parts.length >= 3) {
                            var sz = parseInt(parts[2], 10);
                            var stext = parts[2] + " bytes";
                            if (!isNaN(sz)) {
                                if (sz >= 1048576) stext = (Math.round(sz / 104857.6) / 10) + " MB";
                                else if (sz >= 1024) stext = Math.round(sz / 1024) + " KB";
                            }
                            barModel.append({ path: parts[0], name: parts[1], sizeText: stext });
                            count++;
                        }
                    }
                    statusLabel.text = "Found " + count + " BAR file(s)";
                } else {
                    statusLabel.text = "Backend unavailable (" + xhr.status + ")";
                }
            }
        };
        xhr.open("GET", "http://127.0.0.1:8765/list", true);
        xhr.send();
    }

    function installBar(path, name) {
        statusLabel.text = "Installing " + name + "...";
        var xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function() {
            if (xhr.readyState === 4) {
                if (xhr.status === 200) {
                    statusLabel.text = xhr.responseText;
                } else {
                    statusLabel.text = "HTTP " + xhr.status + ": " + xhr.responseText;
                }
            }
        };
        xhr.open("GET", "http://127.0.0.1:8765/install?path=" + encodeURIComponent(path) + "&name=" + encodeURIComponent(name), true);
        xhr.send();
    }
}
