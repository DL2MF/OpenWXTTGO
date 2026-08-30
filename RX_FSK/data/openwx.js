var cfgs = [
[ "", "General configuration", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/General-configuration" ],
[ "wifi", "Wifi mode (0=off, 1=client, 2=AP, 3=client or AP autoselect on startup)" ],
[ "mdnsname", "Network mDNS name"],
[ "ephftp", "FTP server download ephemeris RINEX data (gssc.esa.int/gnss/data/daily/ used by RS92 decoder)"],
[ "debug", "Debug mode (0/1)" ],
[ "maxsonde", "Maximum number of QRG entries (must be &leq; 50)" ],
[ "rxlat", "Receiver fixed latitude"],
[ "rxlon", "Receiver fixed longitude"],
[ "rxalt", "Receiver fixed altitude"],
[ "", "OpenWX settings", "https://github.com/dl2mf/rdz_ttgo_sonde/wiki/OpenWX-settings"],
[ "openwx.active", "OWX Network connect (0=off, 1=active)"],
[ "openwx.host", "OWX API server URL (default: api.opnwx.de)"],
[ "openwx.status", "Station info update (0=off, 1=fixed, 2=GPS, 3=auto)"],
[ "openwx.password", "OWX login password"],
[ "openwx.antenna", "Station/antenna info (optional, shown on map)"],
[ "openwx.email", "Admin email (optional, contact only in case of emergency upload errors)"],
[ "", "Frequency import API", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/SondeHub-import" ],
[ "sondeapi.fiactive", "Internet API auto channel import (0=disabled, 1=active)" ],
[ "sondeapi.host", "API server URL (default: api.opnwx.de)"],
[ "sondeapi.fiinterval", "Check interval in minutes (&geq; 5 Min.)" ],
[ "sondeapi.fimaxdist", "Max. distance (km, &leq; 150km)" ],
[ "sondeapi.fimaxage", "Max. elapsed time (hours, &leq; 24h)" ],
[ "", "MQTT data feed setup", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/MQTT-configuration"],
[ "mqtt.active", "MQTT active (0=disable 1=active) [needs reboot]"],
[ "mqtt.id", "MQTT client ID"],
[ "mqtt.host", "MQTT server hostname/IP"],
[ "mqtt.port", "MQTT port"],
[ "mqtt.username", "MQTT username"],
[ "mqtt.password", "MQTT password"],
[ "mqtt.prefix", "MQTT message prefix"],
[ "", "IoT/AWTRIX setup", "https://blueforcer.github.io/awtrix-light/#/quickstart"],
[ "iot.active", "IoT/AWTRIX active (0=disable 1=active) [needs reboot]"],
[ "iot.host", "IoT/AWTRIX broker"],
[ "iot.port", "IoT/AWTRIX port"],
[ "iot.username", "IoT/AWTRIX username"],
[ "iot.password", "IoT/AWTRIX password"],
[ "iot.prefix", "IoT/AWTRIX message prefix"],
[ "iot.iconid", "IoT/AWTRIX Icon (https://developer.lametric.com/icons)"],
[ "iot.iconmode", "IoT/AWTRIX Icon mode [0=fix 1=once 2=move]"],
[ "iot.repeat", "IoT/AWTRIX Msg repeat [1-10x]"],
[ "iot.hold", "IoT/AWTRIX Msg hold [0=false 1=true]"],
[ "iot.lat1", "Geofence Area Lat 1"],
[ "iot.lon1", "Geofence Area Lon 1"],
[ "iot.lat2", "Geofence Area Lat 2"],
[ "iot.lon2", "Geofence Area Lon 2"],
[ "iot.info_alt", "IoT/AWTRIX INFO altitude"],
[ "iot.alarm_alt", "IoT/AWTRIX ALARM altitude"],
[ "", "Hardware configuration [needs reboot]", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/Hardware-configuration"],
[ "disptype", "Display type (0=OLED/SSD1306, 1=ILI9225, 2=OLED/SH1106, 3=ILI9341, 4=ILI9342)"],
[ "oled_sda", "OLED SDA/TFT SDA"],
[ "oled_scl", "OLED SCL/TFT CLK"],
[ "oled_rst", "OLED RST/TFT RST [needs reboot]"],
[ "tft_rs", "TFT RS"],
[ "tft_cs", "TFT CS"],
[ "tft_spifreq", "TFT SPI speed"],
[ "button_pin", "Button input port"],
[ "button2_pin", "Button 2 input port"],
[ "button2_axp", "Use AXP192 PWR as Button 2"],
[ "touch_thresh", "Touch button threshold<br>&nbsp;&nbsp;&nbsp;&nbsp;\u25B8&nbsp;(0 for calib mode)"],
[ "power_pout", "Power control port"],
[ "led_pout", "LED output port"],
[ "gps_rxd", "GPS RXD pin (-1 to disable)"],
[ "gps_txd", "GPS TXD pin (not really needed)"],
[ "batt_adc", "Battery measurement pin"],
[ "sx1278_ss", "SX1278 SS"],
[ "sx1278_miso", "SX1278 MISO"],
[ "sx1278_mosi", "SX1278 MOSI"],
[ "sx1278_sck", "SX1278 SCK"],
[ "", "OLED/TFT display configuration", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/Display-configuration" ],
[ "screenfile", "Screen config (0=automatic; 1-5=predefined; other=custom)" ],
[ "display", "Display screens (scan, default, ...)" ],
[ "norx_timeout", "No-RX-timeout in seconds (-1=disabled)"],
[ "tft_orient", "TFT orientation (0=\u21D1 1=\u21D2 2=\u21D3 3=\u21D0), OLED flip=3"],
[ "", "Spectrum display configuration", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/Spectrum-configuration" ],
[ "spectrum", "Show spectrum on start (-1=no, 0=forever, >0=time [sec])" ],
[ "startfreq", "Start frequency (MHz, default 400)" ],
[ "channelbw", "Bandwidth (kHz)" ],
[ "marker", "Spectrum MHz marker" ],   // maybe remove, assume always ==1?
[ "noisefloor", "Spectrum noisefloor" ],
[ "", "Receiver configuration", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/Receiver-configuration" ],
[ "freqofs", "RX frequency offset (Hz)"],
[ "rxgain", "RX LNA gain (0=auto|1=max ... 6=min)"],
[ "rs41.agcbw", "RS41 AGC bandwidth"],
[ "rs41.rxbw", "RS41 RX bandwidth"],
[ "rs92.rxbw", "RS92 RX (and AGC) bandwidth"],
[ "rs92.alt2d", "RS92 2D fix default altitude"],
[ "dfm.agcbw", "DFM AGC bandwidth"],
[ "dfm.rxbw", "DFM RX bandwidth"],
[ "m10m20.agcbw", "M10/M20 AGC bandwidth"],
[ "m10m20.rxbw", "M10/M20 RX bandwidth"],
[ "mp3h.agcbw", "MP3H AGC bandwidth"],
[ "mp3h.rxbw", "MP3H RX bandwidth"],
[ "", "<hr>", ""],
/*
[ "", "SondeHub settings", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/SondeHub-settings"],
[ "sondehub.active", "SondeHub reporting (0=disabled, 1=active)"],
[ "sondehub.chase", "SondeHub location reporting (0=off, 1=fixed, 2=chase/GPS, 3=auto)"],
[ "sondehub.host", "SondeHub host (DO NOT CHANGE)"],
[ "sondehub.callsign", "Callsign"],
[ "sondehub.antenna", "Antenna (optional, visisble on SondeHub tracker)"],
[ "sondehub.email", "SondeHub email (optional, only used to contact in case of upload errors)"],
[ "", "SondeHub frequency import", "https://github.com/dl9rdz/rdz_ttgo_sonde/wiki/SondeHub-import" ],
[ "sondehub.fiactive", "SondeHub frequency import active (0=disabled, 1=active)" ],
[ "sondehub.fiinterval", "Import frequency (minutes, &geq; 5)" ],
[ "sondehub.fimaxdist", "Import maximum distance (km, &leq; 150)" ],
[ "sondehub.fimaxage", "Import maximum age (hours, &leq; 24)" ],
*/
];

function mkcfg(id, key, label, value) {
 return "<div class=\"cfgrow\"><label for=\"c_"+key+"\">"+label+"</label>"+
        "<input id=\"c_"+key+"\" name=\""+key+"\" type=\"text\" value=\""+value+"\"/></div>\n";
}
function mkcfgbtn(id, key, label, value) {
  var touch = "";
  var v = value;
  if(v != -1 && (v&128)) { touch = " checked"; v = v & 127; }
  return "<div class=\"cfgrow\"><label for=\"c_"+key+"\">"+label+"</label>"+
         "<span class=\"cfgpin\"><input id=\"c_"+key+"\" name=\""+key+"\" type=\"text\" value=\""+v+"\"/>"+
         "<label class=\"cfgtouch\"><input type=\"checkbox\" name=\""+key+"#\""+touch+"> Touch</label></span></div>\n";
}
function mksep(id, label, url) {
  if(label=="<hr>") return "";
  var wiki = url ? " <a class=\"cfgwiki\" href=\""+url+"\" target=\"_blank\">wiki</a>" : "";
  return "</div></section>\n<section class=\"cfgsec\"><div class=\"cfghdr\"><span class=\"cfgcaret\"></span>"+
         label+wiki+"</div><div class=\"cfgbody\">\n";
}
function mknote(text) {
  return "<div class=\"cfgnote\">"+text+"</div>\n";
}

function configTable() {
  var tab = "<section class=\"cfgsec cfgfirst\"><div class=\"cfghdr\"></div><div class=\"cfgbody\">\n";
  var id = 0;
  for(i=0; i<cfgs.length; i++) {
    var key = cfgs[i][0];
    var lbl = cfgs[i][1];
    if(key) {
      if(key=="button_pin" || key=="button2_pin") {
        tab += mkcfgbtn("s"+id, key, lbl, cf.get(key));
      } else if(key=="display") {
        tab += mkcfg("s"+id, key, lbl, cf.get(key));
        tab += mknote(scr);
      } else {
        tab += mkcfg("s"+id, key, lbl, cf.get(key));
      }
    } else {
      id++;
      tab += mksep("s"+id, lbl, cfgs[i][2]);
    }
  }
  tab += "</div></section>";
  var cfgdiv = document.getElementById("cfgtab");
  cfgdiv.innerHTML = tab;

  // drop the empty leading section produced by the first separator
  var first = cfgdiv.querySelector(".cfgfirst");
  if(first && !first.querySelector(".cfgrow")) first.remove();

  // collapse / expand
  var secs = cfgdiv.getElementsByClassName("cfgsec");
  for(i=0; i<secs.length; i++) {
    secs[i].getElementsByClassName("cfghdr")[0].addEventListener("click", function(e) {
      if(e.target.nodeName=="A") return;
      this.parentNode.classList.toggle("open");
    });
  }
  if(secs.length) secs[0].classList.add("open");
}
