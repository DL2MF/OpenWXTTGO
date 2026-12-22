/*
 * OpenWXTTGO configuration modal.
 *
 * The firmware ships nothing but cf.set("key","value") lines, so every label,
 * help text, unit and control type lives in this file on SPIFFS. That keeps
 * the generated page (and the ESP32 message buffer) small.
 *
 * Section entry:  [ title, bootstrap-icon, [ field, ... ] ]
 * Field entry:    [ key, label, type, extra, help, columns ]
 *   type "num"  extra = [min, max, step]
 *        "sel"  extra = [[value, text], ...]
 *        "sw"   0/1 switch          "pw"  password
 *        "pin"  GPIO pin + touch    "txt" (default) plain text
 *        "ro"   read-only mirror of a value owned by another tab: rendered
 *               disabled, so the browser does not submit it twice
 *   key ""      -> subheading, label is the caption
 *   key "!"     -> info box,    label is the text ("!!" = warning)
 * A field whose key is unknown to the firmware (feature compiled out) is
 * skipped, so the same file works for every build configuration.
 */

var CFG = [

["General", "bi-sliders", [
  ["wifi", "WiFi mode", "sel", [[0,"Off"],[1,"Client"],[2,"Access point"],[3,"Client, access point on failure"]],
   "How the receiver joins the network at boot.", 6],
  ["mdnsname", "mDNS name", "txt", 0, "Reachable as http://&lt;name&gt;.local", 6],
  ["maxsonde", "Scan list size", "num", [1,50,1], "Number of channels on the QRG page (max. 50)", 4],
  ["debug", "Debug mode", "sw", 0, "Verbose output on the serial console", 4],
  ["", "Ephemeris download", 0, 0, 0, 12],
  ["ephftp", "RINEX FTP server", "txt", 0, "Only used by the RS92 decoder", 12]
]],

["Station", "bi-broadcast-pin", [
  ["call", "Gateway callsign", "txt", 0,
   "How this station names itself everywhere: MQTT topic and gateway_id, the map, and the uplinks.", 6],
  ["rxgps", "Use GPS position", "sw", 0, "Report the GPS fix instead of the fixed position below.", 6],
  ["", "Fixed receiver position", 0, 0, 0, 12],
  ["rxlat", "Latitude", "txt", 0, 0, 4],
  ["rxlon", "Longitude", "txt", 0, 0, 4],
  ["rxalt", "Altitude (m)", "txt", 0, 0, 4],
  ["!", "Used for the station report, for distance calculation and for the import API. With <b>Use GPS position</b> on, a valid fix takes precedence; the fixed position stays as the fallback.", 0, 0, 0, 12],
  ["openwx.antenna", "Antenna", "txt", 0, "Free text, shown next to the receiver on the map", 12],
  ["", "OpenWX upload", 0, 0, 0, 12],
  ["openwx.active", "Enable OpenWX upload", "sw", 0, "Send decoded telemetry to the OpenWX network.", 12],
  ["openwx.host", "OpenWX server", "txt", 0, "Default: api.opnwx.de", 8],
  ["openwx.status", "Station report", "sel", [[0,"Off"],[1,"Fixed position"],[2,"GPS position"],[3,"Auto"]],
   "Which position is published", 4],
  ["openwx.password", "Login password", "pw", 0, 0, 6],
  ["openwx.email", "Admin e-mail", "txt", 0, "Contact address, used only for upload problems", 6]
]],

["Import API", "bi-cloud-download", [
  ["sondeapi.fiactive", "Enable Import API", "sw", 0,
   "Automatically detect nearby sondes using an external API and assign them to free scan list slots.", 12],
  ["sondeapi.host", "API Base URL", "sel",
   [["api.opnwx.de","api.opnwx.de"],["api.v2.sondehub.org","api.v2.sondehub.org"],["api.wettersonde.net","api.wettersonde.net"]],
   "Base URL for the sonde import API (without https://)", 8],
  ["sondeapi.fiinterval", "Check Interval (min)", "num", [1,1440,1], "How often to poll the API", 4],
  ["sondeapi.fimaxdist", "Max. Distance (km)", "num", [1,999,10], "Maximum 199 km", 4],
  ["sondeapi.fimaxage", "Time Range (hours)", "num", [1,24,1], "Import sondes active within this window", 4],
  ["sondeapi.active", "Upload to this server", "sw", 0, "Also send telemetry to the import server", 4],
  ["!", "Imported channels take free scan list slots and are labelled with the server tag (*OWX_, *SH_, *WS_). Entries you named yourself are never overwritten.", 0, 0, 0, 12]
]],

["TTGO-SDR", "bi-usb-plug", [
  ["freqofs", "RX frequency offset (Hz)", "num", [-10000,10000,100], "Corrects the crystal error of the SX1278", 6],
  ["rxgain", "LNA gain", "sel", [[0,"Automatic"],[1,"1 - maximum"],[2,"2"],[3,"3"],[4,"4"],[5,"5"],[6,"6 - minimum"]], 0, 6],
  ["", "Decoder bandwidth", 0, 0, 0, 12],
  ["rs41.agcbw", "RS41 AGC", "num", 0, 0, 3],
  ["rs41.rxbw", "RS41 RX", "num", 0, 0, 3],
  ["rs92.rxbw", "RS92 RX/AGC", "num", 0, 0, 3],
  ["rs92.alt2d", "RS92 2D altitude", "num", 0, 0, 3],
  ["dfm.agcbw", "DFM AGC", "num", 0, 0, 3],
  ["dfm.rxbw", "DFM RX", "num", 0, 0, 3],
  ["m10m20.agcbw", "M10/M20 AGC", "num", 0, 0, 3],
  ["m10m20.rxbw", "M10/M20 RX", "num", 0, 0, 3],
  ["mp3h.agcbw", "MP3H AGC", "num", 0, 0, 3],
  ["mp3h.rxbw", "MP3H RX", "num", 0, 0, 3],
  ["imet4.agcbw", "iMet-4 AGC", "num", 0, 0, 3],
  ["imet4.rxbw", "iMet-4 RX", "num", 0, 0, 3],
  ["!", "Bandwidths are in Hz and are rounded to the nearest value the SX1278 supports.", 0, 0, 0, 12]
]],

["Bluetooth", "bi-bluetooth", [
  ["mysondy.active", "Serial protocol on the USB port", "sw", 0,
   "Speaks MySondy Go v4.1 at 9600 8N1 over the USB cable, for the phone app's serial mode and for desktop tools. <b>This takes the USB port away from the debug log</b> - the firmware's serial output stops when it is on. Needs a reboot.", 12],
  ["mysondy.ble", "Also serve it over BLE", "sw", 0,
   "Nordic UART service, for the MySondy app over Bluetooth Low Energy. Only has an effect on a build with FEATURE_MYSONDY_BLE=1 and the NimBLE-Arduino library. <b>WiFi and BLE cannot run together.</b> With this on, the receiver keeps WiFi and the WebUI up for the delay below, then <b>reboots</b> and comes back with BLE on and WiFi off - BLE only gets the contiguous memory it needs on a freshly booted heap. Power-cycle the receiver to get the WebUI back.", 12],
  ["mysondy.bledelay", "Seconds before switching to BLE", "num", 0,
   "How long WiFi and the WebUI stay up after boot before the receiver reboots into BLE. Your window to turn BLE off again if you changed your mind.", 6],
  ["mysondy.call", "MYCALL", "txt", 0, "Shown by the app, max 8 characters. The BLE device name is separate (MySondyGO-&lt;chip id&gt;).", 6],
  ["!", "An app command that sets a frequency pins the receiver to it and stops the channel scan; a keypress on the device takes it back.", 0, 0, 0, 12]
]],

["MQTT", "bi-cloud-upload", [
  ["mqtt.active", "Enable MQTT", "sw", 0, "Publish decoded frames and receiver status. Needs a reboot.", 12],
  ["mqtt.host", "Broker host", "txt", 0, 0, 8],
  ["mqtt.port", "Port", "num", [1,65535,1], 0, 4],
  ["mqtt.prefix", "Topic prefix", "txt", 0,
   "Ends with \"/\" - one is added if you leave it off.", 6],
  ["call", "Gateway callsign", "ro", 0, "Set on the Station tab", 6],
  ["mqtt.id", "Client ID", "txt", 0, "Identifies the connection to the broker, not the topic", 4],
  ["mqtt.username", "Username", "txt", 0, 0, 4],
  ["mqtt.password", "Password", "pw", 0, 0, 4],
  ["", "AWTRIX / IoT display", 0, 0, 0, 12],
  ["iot.active", "Enable AWTRIX", "sw", 0, "Push sonde alerts to an AWTRIX matrix display.", 12],
  ["iot.host", "AWTRIX host", "txt", 0, 0, 8],
  ["iot.port", "Port", "num", [1,65535,1], 0, 4],
  ["iot.username", "Username", "txt", 0, 0, 6],
  ["iot.password", "Password", "pw", 0, 0, 6],
  ["iot.prefix", "Topic prefix", "txt", 0, 0, 6],
  ["iot.iconid", "Icon ID", "num", 0, 0, 3],
  ["iot.iconmode", "Icon mode", "num", 0, 0, 3],
  ["iot.repeat", "Repeat", "num", 0, 0, 3],
  ["iot.hold", "Hold (s)", "num", 0, 0, 3],
  ["iot.lat1", "Area latitude 1", "txt", 0, 0, 3],
  ["iot.lon1", "Area longitude 1", "txt", 0, 0, 3],
  ["iot.lat2", "Area latitude 2", "txt", 0, 0, 3],
  ["iot.lon2", "Area longitude 2", "txt", 0, 0, 3],
  ["iot.info_alt", "Info altitude (m)", "num", 0, 0, 6],
  ["iot.alarm_alt", "Alarm altitude (m)", "num", 0, 0, 6]
]],

["Display", "bi-display", [
  ["owxscreens", "Screen style", "sel", [[1,"OpenWX (built in)"],[0,"Screen set files"]],
   "OpenWX: fixed modern screens (TFT, M5, OLED). The screen set still decides key actions and timers.", 4],
  ["screenfile", "Screen set", "sel", [[0,"Automatic"],[1,"1"],[2,"2"],[3,"3"],[4,"4"],[5,"5"]],
   "One set per display controller and orientation; Automatic picks by board.", 4],
  ["norx_timeout", "No-RX timeout (s)", "num", [-1,3600,1], "-1 disables the timeout", 4],
  ["tft_orient", "TFT orientation", "sel", [[0,"0 - portrait"],[1,"1 - landscape"],[2,"2 - portrait flipped"],[3,"3 - landscape flipped"]],
   "OLED: 3 flips the panel", 4],
  ["display", "Screen sequence", "txt", 0,
   "Layout numbers from the list below. The <b>first</b> is the scanner screen the receiver returns to (a double keypress, and the No-RX timeout); the <b>second</b> is the screen shown while a sonde decodes; the rest are cycled by a double press of button 2.", 12],
  ["", "Spectrum display", 0, 0, 0, 12],
  ["spectrum", "Show on start", "num", [-1,600,1], "-1 = never, 0 = until a button is pressed, &gt;0 = seconds", 4],
  ["startfreq", "Start frequency (MHz)", "num", [400,406,1], 0, 4],
  ["channelbw", "Bandwidth (kHz)", "num", 0, 0, 4],
  ["marker", "MHz marker", "sw", 0, 0, 6],
  ["noisefloor", "Noise floor", "num", 0, "Reference level of the spectrum plot", 6]
]],

["Sondehub", "bi-globe", [
  ["sondehub.active", "Enable SondeHub upload", "sw", 0, "Report decoded telemetry to SondeHub v2.", 12],
  ["sondehub.chase", "Location reporting", "sel", [[0,"Off"],[1,"Fixed station"],[2,"Chase / GPS"],[3,"Auto"]], 0, 6],
  ["sondehub.host", "SondeHub host", "txt", 0, "Do not change unless you know why", 6],
  ["sondehub.callsign", "Callsign", "txt", 0, 0, 6],
  ["sondehub.email", "E-mail", "txt", 0, "Used only to contact you about upload errors", 6],
  ["sondehub.antenna", "Antenna", "txt", 0, "Shown on the SondeHub tracker", 12],
  ["!", "Channel import is handled by the Import API section; select api.v2.sondehub.org there to import from SondeHub.", 0, 0, 0, 12]
]],

["Hardware", "bi-cpu", [
  ["!!", "These settings describe the board itself. A wrong value can leave the receiver without a display or without radio. Every change needs a reboot.", 0, 0, 0, 12],
  ["board", "Board", "sel", [[0,"Autodetect"],[3,"TTGO LoRa32 v1 / Heltec"],[4,"TTGO LoRa32 v2.1"],[5,"T-Beam v1.0/v1.1 + OLED"],[6,"T-Beam v1.0/v1.1 + SPI TFT"],[7,"T-Beam v0.7 + OLED"],[8,"T-Beam v0.7 + SPI TFT"],[1,"M5Stack Core2"],[2,"M5Stack Core Basic/Gray"]],
   "Forces one board's complete pinout. Autodetection reads GPIO levels at boot, and GPIO12 is a strapping pin whose level is marginal - if it reads differently one morning the board is identified as a different model and the display goes blank. Pin your board here and that cannot happen.", 6],
  ["disptype", "Display type", "sel", [[0,"OLED SSD1306"],[1,"TFT ILI9225"],[2,"OLED SH1106"],[3,"TFT ILI9341"],[4,"TFT ILI9342"]], 0, 6],
  ["tft_spifreq", "TFT SPI clock", "num", 0, 0, 6],
  ["oled_sda", "OLED SDA / TFT SDA", "num", 0, 0, 3],
  ["oled_scl", "OLED SCL / TFT CLK", "num", 0, 0, 3],
  ["oled_rst", "OLED RST / TFT RST", "num", 0, 0, 3],
  ["tft_rs", "TFT RS", "num", 0, 0, 3],
  ["tft_cs", "TFT CS", "num", 0, 0, 3],
  ["", "Buttons", 0, 0, 0, 12],
  ["button_pin", "Button 1", "pin", 0, 0, 4],
  ["button2_pin", "Button 2", "pin", 0, 0, 4],
  ["touch_thresh", "Touch threshold", "num", 0, "0 enters the calibration mode", 4],
  ["button2_axp", "AXP192 PWR as button 2", "sw", 0, 0, 12],
  ["", "Peripherals", 0, 0, 0, 12],
  ["power_pout", "Power control pin", "num", 0, 0, 3],
  ["led_pout", "LED pin", "num", 0, 0, 3],
  ["gps_rxd", "GPS RXD", "num", 0, "-1 disables the GPS", 3],
  ["gps_txd", "GPS TXD", "num", 0, 0, 3],
  ["batt_adc", "Battery ADC pin", "num", 0, 0, 3],
  ["", "SX1278 radio", 0, 0, 0, 12],
  ["sx1278_ss", "SS", "num", 0, 0, 3],
  ["sx1278_miso", "MISO", "num", 0, 0, 3],
  ["sx1278_mosi", "MOSI", "num", 0, 0, 3],
  ["sx1278_sck", "SCK", "num", 0, 0, 3]
]]

];

function cfesc(v) {
  return String(v == null ? "" : v).replace(/&/g, "&amp;").replace(/</g, "&lt;")
         .replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

function cfhelp(t) { return t ? '<div class="form-text">' + t + '</div>' : ''; }

function cffield(f) {
  var key = f[0], lbl = f[1], typ = f[2], ex = f[3], help = f[4], col = f[5] || 6;
  var open = '<div class="col-md-' + col + '">', close = '</div>';

  if (key === "") return '<div class="col-12"><hr class="my-1"><h6 class="fw-semibold mb-0">' + lbl + '</h6></div>';
  if (key === "!" || key === "!!")
    return '<div class="col-12"><div class="alert alert-' + (key === "!" ? "info" : "warning") +
           ' small py-2 mb-0"><i class="bi bi-' + (key === "!" ? "info-circle" : "exclamation-triangle") +
           '"></i> ' + lbl + '</div></div>';

  var v = cf.get(key), id = "c_" + key.replace(/\./g, "_");

  if (typ === "sw") {
    var on = (v !== "0" && v !== "" && v != null);
    return open +
      '<input type="hidden" name="' + key + '" id="' + id + '" value="' + (on ? 1 : 0) + '">' +
      '<div class="form-check form-switch config-upload-toggle">' +
      '<input class="form-check-input" type="checkbox" role="switch" id="' + id + '_s"' + (on ? ' checked' : '') +
      ' onchange="document.getElementById(\'' + id + '\').value = this.checked ? 1 : 0">' +
      '<label class="form-check-label fw-semibold" for="' + id + '_s">' + lbl + '</label></div>' +
      cfhelp(help) + close;
  }

  var head = '<label for="' + id + '" class="form-label">' + lbl + '</label>';

  if (typ === "ro") {
    /* No name and disabled: this is a second view of a value another tab
       owns, and a submitted duplicate would fight with the real field. */
    return open + '<label class="form-label">' + lbl + '</label>' +
      '<input type="text" class="form-control" id="' + id + '_ro" value="' + cfesc(v) +
      '" disabled>' + cfhelp(help) + close;
  }

  if (typ === "sel") {
    var o = '';
    for (var i = 0; i < ex.length; i++)
      o += '<option value="' + cfesc(ex[i][0]) + '"' +
           (String(ex[i][0]) === String(v) ? ' selected' : '') + '>' + cfesc(ex[i][1]) + '</option>';
    /* an unset value takes the first entry; an unknown one is kept verbatim */
    if (o.indexOf('selected') < 0) {
      if (v == null || v === "") o = o.replace('<option', '<option selected');
      else o = '<option value="' + cfesc(v) + '" selected>' + cfesc(v) + '</option>' + o;
    }
    return open + head + '<select class="form-select" id="' + id + '" name="' + key + '">' + o + '</select>' +
           cfhelp(help) + close;
  }

  if (typ === "pin") {
    var touch = '', pv = v;
    if (pv != -1 && (pv & 128)) { touch = ' checked'; pv = pv & 127; }
    return open + head + '<div class="input-group">' +
      '<input type="number" class="form-control" id="' + id + '" name="' + key + '" value="' + cfesc(pv) + '">' +
      '<span class="input-group-text"><input class="form-check-input mt-0 me-1" type="checkbox" name="' + key + '#"' +
      touch + '> Touch</span></div>' + cfhelp(help) + close;
  }

  /* The topic is built from two fields on two different tabs, so show what
     they add up to. Getting this wrong is how the heartbeat ended up on
     "OPENWXTTGO/DL2MF-7status" - a sibling of the station's tree. */
  if (key === "mqtt.prefix") {
    return open + head +
      '<input type="text" class="form-control" id="' + id + '" name="' + key +
      '" value="' + cfesc(v) + '" oninput="cfTopicPreview()">' +
      cfhelp(help) +
      '<div class="form-text" id="cfTopicPreview"></div>' + close;
  }

  /* step="any" on purpose: a declared step turns a stored value that does not
   * sit on the grid (freqofs -1450 with step 100) into an invalid control, and
   * because it lives on a hidden tab the browser cannot focus it to complain --
   * it just cancels the submit without a word. The firmware clamps anyway. */
  var attr = '';
  if (typ === "num" && ex) attr = ' min="' + ex[0] + '" max="' + ex[1] + '" step="any"';
  var it = (typ === "num") ? "number" : (typ === "pw" ? "password" : "text");
  return open + head + '<input type="' + it + '" class="form-control" id="' + id + '" name="' + key +
         '" value="' + cfesc(v) + '"' + attr + '>' + cfhelp(help) + close;
}

/* Close the dialog.
 * config.html is normally loaded into the iframe of the setup shell, so
 * navigating to index.html here would nest the whole interface inside the
 * modal. Hand control back to the parent tab bar instead. */
function cfClose(embed) {
  /* Inside the live map's Configuration modal there is nowhere to navigate to:
   * the map is the shell. Ask it to close the modal and leave the page alone. */
  if (embed) {
    try { window.parent.postMessage("owx-cfg-close", "*"); } catch (e) { }
    return false;
  }
  /* Reload the shell itself, never this frame: calling the parent's selTab()
   * from in here would tear down the very frame running the call. */
  try {
    if (window.parent !== window) { window.parent.location.href = "index.html"; return false; }
  } catch (e) { /* different origin, fall through */ }
  location.href = "index.html";
  return false;
}

/* Banner above the tabs: save confirmation, or an error. */
function cfNote(html, kind) {
  var m = document.getElementById("cfgMsg");
  if (!m) return;
  m.innerHTML = '<div class="alert alert-' + kind + ' cfg-note py-2 mb-0">' + html + '</div>';
  if (kind === "success") setTimeout(function () { m.innerHTML = ""; }, 8000);
}

/* GPIO fields that must not share a pin. sd.* are not configurable here, but
 * the list is kept in the upstream order so it stays easy to compare. */
var CFPINS = ["oled_sda", "oled_scl", "oled_rst", "tft_rs", "tft_cs",
              "button_pin", "button2_pin", "led_pout", "power_pout",
              "gps_rxd", "gps_txd", "batt_adc",
              "sx1278_ss", "sx1278_miso", "sx1278_mosi", "sx1278_sck"];

/* Warn before saving a hardware config that assigns one pin twice; a wrong
 * value here can leave the receiver without a display or without radio. */
function cfCheckPins() {
  var seen = {}, dup = [];
  for (var i = 0; i < CFPINS.length; i++) {
    var el = document.getElementsByName(CFPINS[i])[0];
    if (!el) continue;
    var v = parseInt(el.value, 10);
    if (isNaN(v) || v === -1 || v === 255) continue;
    var label = "";
    for (var s = 0; s < CFG.length && !label; s++)
      for (var j = 0; j < CFG[s][2].length; j++)
        if (CFG[s][2][j][0] === CFPINS[i]) { label = CFG[s][2][j][1]; break; }
    if (seen[v]) dup.push("Pin " + v + ": " + seen[v] + " and " + label);
    else seen[v] = label;
  }
  if (!dup.length) return true;
  return confirm("The same pin is assigned more than once:\n\n" + dup.join("\n") +
                 "\n\nSave anyway?");
}

/* Submitting posts the whole form and the firmware re-renders the page, which
 * takes a moment on the ESP32. Show that something is happening. */
function cfSubmit(btn) {
  var f = btn.form;
  if (f.dataset.busy) return false;
  if (!cfCheckPins()) return false;
  f.dataset.busy = "1";
  btn.disabled = true;
  btn.innerHTML = '<span class="cfg-spin"></span> Saving\u2026';
  cfNote('<span class="cfg-spin"></span> Writing the configuration to the receiver\u2026', "info");
  setTimeout(function () { f.submit(); }, 30);
  return false;
}

/* prefix + callsign + leaf, the same way MQTT::buildTopic() does it. */
function cfTopicPreview() {
  var box = document.getElementById("cfTopicPreview");
  if (!box) return;
  var el = document.getElementById("c_mqtt_prefix");
  var p = el ? el.value : (cf.get("mqtt.prefix") || "");
  var call = cf.get("call") || "";
  var sep = (p === "" || p.slice(-1) === "/" || p.slice(-1) === ":") ? "" : "/";
  var base = p + sep + call;
  box.innerHTML = call
    ? 'Publishes to <code>' + cfesc(base) + '/data</code> and <code>' +
      cfesc(base) + '/status</code>'
    : 'Set a gateway callsign on the Station tab.';
}

function cfselTab(n) {
  var t = document.querySelectorAll("#cfgTabs .nav-link");
  var p = document.querySelectorAll("#cfgPanes .tab-pane");
  for (var i = 0; i < t.length; i++) {
    t[i].className = "nav-link" + (i === n ? " active" : "");
    p[i].className = "tab-pane fade" + (i === n ? " show active" : "");
  }
  try { sessionStorage.setItem("owxcfgtab", n); } catch (e) { }
}

/* Does the group starting after index j contain a key this firmware knows? */
function cfgroupUsed(list, j) {
  for (var k = j + 1; k < list.length; k++) {
    var key = list[k][0];
    if (key === "") return false;          /* next subheading, nothing in between */
    if (key && key !== "!" && key !== "!!" && cf.has(key)) return true;
  }
  return false;
}

function configModal() {
  var tabs = '', panes = '', n = 0;
  for (var i = 0; i < CFG.length; i++) {
    var sec = CFG[i], rows = '', used = 0, groupOn = true;
    for (var j = 0; j < sec[2].length; j++) {
      var f = sec[2][j];
      if (f[0] === "") {
        /* drop a subheading whose whole group is compiled out */
        groupOn = cfgroupUsed(sec[2], j);
        if (!groupOn) continue;
      } else if (!groupOn) continue;
      if (f[0] && f[0] !== "!" && f[0] !== "!!" && !cf.has(f[0])) continue;
      if (f[0] && f[0] !== "!" && f[0] !== "!!") used++;
      rows += cffield(f);
      if (f[0] === "display" && typeof scr !== "undefined")
        rows += '<div class="col-12"><div class="form-text">' + scr + '</div></div>';
    }
    if (!used) continue;   /* whole section compiled out */
    tabs += '<li class="nav-item" role="presentation"><button type="button" class="nav-link' +
            (n === 0 ? ' active' : '') + '" onclick="cfselTab(' + n + ')"><i class="bi ' + sec[1] + '"></i> ' +
            sec[0] + '</button></li>';
    panes += '<div class="tab-pane fade' + (n === 0 ? ' show active' : '') +
             '" role="tabpanel"><div class="row g-3 mt-1">' + rows + '</div></div>';
    n++;
  }
  document.getElementById("cfgTabs").innerHTML = tabs;
  document.getElementById("cfgPanes").innerHTML = panes;
  if (typeof cfsaved !== "undefined" && cfsaved) cfNote(
    '<i class="bi bi-check-circle-fill"></i> Configuration saved to <code>config.txt</code>. ' +
    'Settings marked as needing a reboot take effect after a restart.', "success");
  cfTopicPreview();
  try {
    var s = parseInt(sessionStorage.getItem("owxcfgtab"), 10);
    if (s > 0 && s < n) cfselTab(s);
  } catch (e) { }
}
