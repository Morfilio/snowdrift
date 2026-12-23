import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons as Commons

// The native program in native/ does all the drawing. This starts one per
// screen and tells it about the theme and the weather.
Item {
  id: root

  property var shell: null
  property var manifest: null

  readonly property bool light: Commons.Color.background.hslLightness > 0.5
  property bool configured: false
  property bool followWeather: true
  property string outside: "0.65 0"
  readonly property string weather: followWeather ? outside : "1 0"

  function local(name) { return String(Qt.resolvedUrl(name)).replace(/^file:\/\//, "") }

  // "weather": false on the plugin's entry in shell.json turns the weather off.
  FileView {
    id: config
    path: Quickshell.env("HOME") + "/.config/omarchy/shell.json"
    blockLoading: true
    watchChanges: true
    onFileChanged: reload()
    onLoaded: root.readConfig()
  }
  function readConfig() {
    try {
      var entries = JSON.parse(config.text()).plugins || []
      var mine = entries.filter(function(entry) { return entry && entry.id === "io.github.morfilio.snowdrift" })[0]
      followWeather = !mine || mine.weather !== false
      configured = true
    } catch (error) {
      // Half-written; the next change brings the whole file.
    }
  }

  Process {
    id: forecast
    command: [root.local("weather.sh")]
    stdout: StdioCollector {
      onStreamFinished: {
        var said = text.trim()
        if (/^[\d.]+ -?\d+$/.test(said)) root.outside = said
        else soon.restart()
      }
    }
  }
  Timer {
    interval: 15 * 60 * 1000
    running: root.configured && root.followWeather
    repeat: true
    triggeredOnStart: true
    onTriggered: forecast.running = true
  }
  // The network is often not up yet right after login or waking.
  Timer {
    id: soon
    interval: 60 * 1000
    onTriggered: if (root.followWeather) forecast.running = true
  }

  Variants {
    model: Quickshell.screens

    Process {
      id: snow

      required property var modelData

      running: !Commons.Style.reduceMotion
      stdinEnabled: true
      command: [root.local("start.sh"), modelData.name]
      onStarted: { tellTheme(); tellWeather() }

      function tellTheme() { write("light " + (root.light ? 1 : 0) + "\n") }
      function tellWeather() { write("weather " + root.weather + "\n") }

      property Connections news: Connections {
        target: root
        function onLightChanged() { if (snow.running) snow.tellTheme() }
        function onWeatherChanged() { if (snow.running) snow.tellWeather() }
      }
    }
  }
}
