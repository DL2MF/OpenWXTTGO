/*
 * About dialog for the OpenWXTTGO setup interface.
 *
 * An overlay modal, not a tab: it is drawn on top of whatever page the user is
 * on. All live values come from /live.json, so index.html needs no template
 * placeholders and can be served straight from SPIFFS.
 */
(function () {
  'use strict';

  var LANG = 'en';
  var RX = {};

  var T = {
    en: {
      title: 'About OpenWXTTGO',
      sysinfo: 'System Information',
      application: 'Application', version: 'Version', station: 'Station',
      hardware: 'Hardware', host: 'Hostname / IP', radio: 'Radio', eph: 'RS92 ephemeris',
      batt: 'Battery', nmea: 'Last GPS sentence', build: 'Build',
      appname: 'OpenWX.de Radiosonde Receiver (TTGO Gateway)',
      description: 'Description',
      descText: 'OpenWXTTGO turns a LilyGO TTGO board with an SX1276/78 transceiver into a ' +
                'standalone radiosonde receiver. Telemetry is decoded on the ESP32 itself and ' +
                'shown on the built-in display, in this web interface and on the live map.',
      features: 'Key Features',
      feat: [
        ['fa-map-marker', 'Live map with the track of every decoded sonde'],
        ['fa-list', 'Scans up to 50 channels, nearby sondes imported automatically'],
        ['fa-wifi', 'MQTT and HTTP upload to OpenWX.de and SondeHub'],
        ['fa-signal', 'RS41, RS92, DFM, M10/M20 and MP3H decoders'],
        ['fa-desktop', 'OLED and TFT display, runs from battery in the field']
      ],
      license: 'Copyright &amp; License',
      licText: 'This software is free software; you may redistribute and modify it under the ' +
               'terms of the GNU General Public License v2.0 or later.',
      credits: 'Credits',
      creditsText: 'with contributions by Vigor and Xavier (M20 support), ' +
        '<a href="https://github.com/LukePrior" target="_blank">Luke Prior</a> and ' +
        '<a href="https://github.com/oh3bsg" target="_blank">OH3BSG</a> (SondeHub support), ' +
        '<a href="https://github.com/bazjo" target="_blank">Johannes</a>, ' +
        '<a href="https://github.com/puspis" target="_blank">Josema</a>, Robert Stefanowicz, ' +
        'and probably some more people we forgot to mention here.',
      contact: 'Contact &amp; Support',
      mail: 'E-Mail', web: 'Website',
      love: 'Made with love for the amateur radio community',
      update: 'Check for update', close: 'Close',
      updHint: 'requires an internet connection over WiFi'
    },
    de: {
      title: 'Über OpenWXTTGO',
      sysinfo: 'Systeminformation',
      application: 'Anwendung', version: 'Version', station: 'Station',
      hardware: 'Hardware', host: 'Hostname / IP', radio: 'Funkmodul', eph: 'RS92-Ephemeriden',
      batt: 'Batterie', nmea: 'Letzter GPS-Satz', build: 'Build',
      appname: 'OpenWX.de Radiosonden-Empfänger (TTGO Gateway)',
      description: 'Beschreibung',
      descText: 'OpenWXTTGO macht aus einem LilyGO-TTGO-Board mit SX1276/78-Transceiver einen ' +
                'eigenständigen Radiosonden-Empfänger. Die Telemetrie wird direkt auf dem ESP32 ' +
                'dekodiert und auf dem Display, in dieser Weboberfläche und auf der Live-Karte gezeigt.',
      features: 'Funktionen',
      feat: [
        ['fa-map-marker', 'Live-Karte mit der Spur jeder dekodierten Sonde'],
        ['fa-list', 'Scannt bis zu 50 Kanäle, Sonden in der Nähe werden automatisch importiert'],
        ['fa-wifi', 'MQTT- und HTTP-Upload zu OpenWX.de und SondeHub'],
        ['fa-signal', 'Dekoder für RS41, RS92, DFM, M10/M20 und MP3H'],
        ['fa-desktop', 'OLED- und TFT-Display, Akkubetrieb im Feld']
      ],
      license: 'Copyright &amp; Lizenz',
      licText: 'Diese Software ist freie Software; sie darf unter den Bedingungen der GNU General ' +
               'Public License v2.0 oder später weitergegeben und verändert werden.',
      credits: 'Mitwirkende',
      creditsText: 'mit Beiträgen von Vigor und Xavier (M20-Unterstützung), ' +
        '<a href="https://github.com/LukePrior" target="_blank">Luke Prior</a> und ' +
        '<a href="https://github.com/oh3bsg" target="_blank">OH3BSG</a> (SondeHub), ' +
        '<a href="https://github.com/bazjo" target="_blank">Johannes</a>, ' +
        '<a href="https://github.com/puspis" target="_blank">Josema</a>, Robert Stefanowicz ' +
        'und wahrscheinlich weiteren, die hier vergessen wurden.',
      contact: 'Kontakt &amp; Support',
      mail: 'E-Mail', web: 'Webseite',
      love: 'Mit Liebe für die Funkamateur-Gemeinschaft gemacht',
      update: 'Auf Update prüfen', close: 'Schließen',
      updHint: 'benötigt eine Internetverbindung über WLAN'
    }
  };

  function esc(v) {
    return String(v == null ? '' : v).replace(/&/g, '&amp;').replace(/</g, '&lt;')
           .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  function val(v) { return (v == null || v === '') ? '&mdash;' : esc(v); }

  function render() {
    var t = T[LANG], b = document.getElementById('aboutBody');
    if (!b) return;

    function row(k, v) {
      return '<tr><th>' + k + '</th><td>' + v + '</td></tr>';
    }
    var ip = RX.ip ? esc(RX.ip) + (RX.ap ? ' (AP)' : '') : '&mdash;';
    var ver = RX.sw ? esc(RX.sw) : (RX.version ? esc(RX.version) : '&mdash;');
    var build = RX.version ? esc(RX.version) + (RX.fs ? ' (SPIFFS ' + esc(RX.fs) + ')' : '') : '&mdash;';

    var html =
      '<h6>' + t.sysinfo + '</h6>' +
      '<table class="ab-table">' +
        row(t.application, esc(RX.name || 'OpenWXTTGO') + ' &ndash; ' + t.appname) +
        row(t.version, ver) +
        row(t.build, build) +
        row(t.station, val(RX.call)) +
        row(t.hardware, val(RX.board)) +
        row(t.host, val(RX.host) + ' / ' + ip) +
        row(t.radio, val(RX.radio)) +
        row(t.batt, RX.batt != null && RX.batt > 0 ? esc(RX.batt.toFixed(2)) + ' V' : '&mdash;') +
        row(t.eph, val(RX.eph)) +
        (RX.nmea ? row(t.nmea, '<code>' + esc(RX.nmea) + '</code>') : '') +
      '</table>' +

      '<h6>' + t.description + '</h6><p>' + t.descText + '</p>' +

      '<h6>' + t.features + '</h6><ul class="ab-feat">' +
      t.feat.map(function (f) {
        return '<li><i class="fa ' + f[0] + '"></i> ' + f[1] + '</li>';
      }).join('') + '</ul>' +

      '<h6>' + t.license + '</h6>' +
      '<p><b>Copyright &copy; 2019-2022 by Hansi Reiser, DL9RDZ</b><br>' +
      '<b>Copyright &copy; 2022-2026 by Meinhard Günther, DL2MF</b><br>' + t.licText + '<br>' +
      '<a href="https://www.gnu.org/licenses/gpl-2.0.txt" target="_blank">gnu.org/licenses/gpl-2.0.txt</a></p>' +

      '<h6>' + t.credits + '</h6><p>' + t.creditsText + '</p>' +

      '<h6>' + t.contact + '</h6>' +
      '<p><i class="fa fa-envelope-o"></i> ' + t.mail + ': <a href="mailto:dl2mf@darc.de">dl2mf@darc.de</a><br>' +
      '<i class="fa fa-globe"></i> ' + t.web + ': <a href="https://openwx.de" target="_blank">openwx.de</a></p>' +

      '<div class="ab-love"><i class="fa fa-heart"></i> ' + t.love + '</div>';

    b.innerHTML = html;
    document.getElementById('aboutTitle').innerHTML = '<i class="fa fa-info-circle"></i> ' + t.title;
    var u = document.getElementById('aboutUpdate');
    u.innerHTML = '<i class="fa fa-download"></i> ' + t.update;
    u.title = t.updHint;
    document.getElementById('aboutClose').textContent = t.close;
    document.getElementById('ablang-en').className = 'ab-lang' + (LANG === 'en' ? ' active' : '');
    document.getElementById('ablang-de').className = 'ab-lang' + (LANG === 'de' ? ' active' : '');
  }

  function load() {
    fetch('live.json', { cache: 'no-store' })
      .then(function (r) { return r.json(); })
      .then(function (j) {
        RX = j.rx || {};
        var v = document.getElementById('navVersion');
        if (v) v.textContent = RX.version || '';
        var m = document.getElementById('navMap');
        if (m && RX.map) m.innerHTML = '<i class="fa fa-globe"></i> ' + esc(RX.map);
        render();
      })
      .catch(function () {
        /* receiver unreachable: still show the static part of the dialog */
        render();
      });
  }

  window.showAbout = function () {
    document.getElementById('aboutModal').style.display = 'flex';
    render();
    return false;
  };
  window.hideAbout = function () {
    document.getElementById('aboutModal').style.display = 'none';
    return false;
  };
  window.aboutLang = function (l) { LANG = l; render(); return false; };

  document.addEventListener('keydown', function (e) {
    if (e.key === 'Escape') hideAbout();
  });

  load();
})();
