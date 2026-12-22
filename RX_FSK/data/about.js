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
        ['fa-signal', 'RS41, RS92, DFM, M10/M20, MP3H and iMet-4 (experimental) decoders'],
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
        ['fa-signal', 'Dekoder für RS41, RS92, DFM, M10/M20, MP3H und iMet-4 (experimentell)'],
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


  /* The dialog carries its own stylesheet and markup, so index.html,
     livemap.html and dashboard.html all get the identical About box from one
     <script> tag - they used to have three different ones built on three
     different CSS frameworks. */
  var CSS = '.ab-back {\ndisplay: none;\nposition: fixed;\ninset: 0;\nz-index: 2000;\nbackground: rgba(26, 32, 44, 0.55);\nalign-items: flex-start;\njustify-content: center;\npadding: 4vh 12px;\noverflow-y: auto;\ntext-align: left;\n}\n.ab-dialog {\nbackground: #fff;\nwidth: 100%;\nmax-width: 820px;\nborder-radius: 15px;\nbox-shadow: 0 18px 50px rgba(0,0,0,0.35);\nfont-family: \'Segoe UI\', Tahoma, Geneva, Verdana, sans-serif;\ncolor: #2d3748;\noverflow: hidden;\n}\n.ab-head {\ndisplay: flex;\nalign-items: center;\ngap: 12px;\npadding: 16px 22px;\nborder-bottom: 1px solid #e2e8f0;\n}\n.ab-head h5 { flex: 1; margin: 0; font-size: 19px; font-weight: 700; }\n.ab-head h5 .fa { color: #667eea; margin-right: 6px; }\n.ab-langs { display: inline-flex; border: 1px solid #cbd5e0; border-radius: 6px; overflow: hidden; }\n.ab-lang {\npadding: 3px 11px;\nfont-size: 12px;\nfont-weight: 600;\ncolor: #4a5568;\ntext-decoration: none;\nbackground: #fff;\n}\n.ab-lang.active { background: #667eea; color: #fff; }\n.ab-x { font-size: 26px; line-height: 1; color: #a0aec0; text-decoration: none; padding: 0 2px; }\n.ab-x:hover { color: #2d3748; }\n.ab-body { padding: 18px 22px 6px; max-height: 68vh; overflow-y: auto; font-size: 14px; }\n.ab-body h6 {\nmargin: 20px 0 8px;\nfont-size: 15px;\nfont-weight: 600;\ncolor: #4a5568;\n}\n.ab-body h6:first-child { margin-top: 0; }\n.ab-body p, .ab-body li { margin: 0 0 6px; font-size: 14px; line-height: 1.55; }\n.ab-body a { color: #667eea; }\n.ab-table { width: 100%; border-collapse: collapse; margin-bottom: 4px; }\n.ab-table th, .ab-table td {\nborder: 1px solid #e2e8f0;\npadding: 7px 12px;\ntext-align: left;\nfont-size: 13px;\nbackground: #fff;\n}\n.ab-table th { width: 190px; font-weight: 600; background: #f7fafc; }\n.ab-feat { margin: 0; padding-left: 20px; line-height: 1.9; }\n.ab-feat .fa { color: #667eea; width: 18px; }\n.ab-love {\nmargin: 18px 0 4px;\npadding: 10px;\nborder-radius: 8px;\nbackground: #fff5f5;\ncolor: #4a5568;\ntext-align: center;\nfont-size: 13px;\n}\n.ab-love .fa { color: #e53e3e; }\n.ab-foot {\ndisplay: flex;\njustify-content: flex-end;\ngap: 12px;\npadding: 14px 22px 18px;\nborder-top: 1px solid #e2e8f0;\n}\n.ab-btn {\npadding: 7px 18px;\nborder-radius: 6px;\nbackground: #6c757d;\ncolor: #fff;\nfont-size: 14px;\ntext-decoration: none;\n}\n.ab-btn:hover { background: #5a6268; color: #fff; }\n.ab-btn-upd { background: #667eea; }\n.ab-btn-upd:hover { background: #5a6fd6; }\n@media (max-width: 600px) {\n.ab-table th { width: 120px; }\n.ab-body { padding: 14px 14px 4px; }\n.ab-head{background:#222;border-bottom:none;}\n.ab-head h5{color:#4DA6FF;}\n.ab-head h5 .fa{color:#4DA6FF;}\n.ab-open{color:#4DA6FF;}\n.ab-wx{color:#ffffff;}\n.ab-langs{border-color:#4a5568;}\n.ab-lang{background:#2d3748;color:#cbd5e0;}\n.ab-lang.active{background:#4DA6FF;color:#fff;}\n.ab-x{color:#cbd5e0;}\n.ab-x:hover{color:#ffffff;}';

  function boot() {
    if (document.getElementById('aboutModal')) return;
    if (!document.querySelector('link[href*="font-awesome"]')) {
      var fa = document.createElement('link');
      fa.rel = 'stylesheet';
      fa.href = 'https://maxcdn.bootstrapcdn.com/font-awesome/4.7.0/css/font-awesome.min.css';
      document.head.appendChild(fa);
    }
    var st = document.createElement('style');
    st.textContent = CSS;
    document.head.appendChild(st);

    var d = document.createElement('div');
    d.id = 'aboutModal';
    d.className = 'ab-back';
    d.innerHTML =
      '<div class="ab-dialog">' +
        '<div class="ab-head">' +
          '<h5 id="aboutTitle"></h5>' +
          '<span class="ab-langs">' +
            '<a href="#" id="ablang-en" class="ab-lang active">EN</a>' +
            '<a href="#" id="ablang-de" class="ab-lang">DE</a>' +
          '</span>' +
          '<a href="#" class="ab-x" id="aboutX" aria-label="Close">&times;</a>' +
        '</div>' +
        '<div class="ab-body" id="aboutBody"></div>' +
        '<div class="ab-foot"><a href="#" class="ab-btn" id="aboutClose">Close</a></div>' +
      '</div>';
    document.body.appendChild(d);

    document.getElementById('ablang-en').onclick = function () { return aboutLang('en'); };
    document.getElementById('ablang-de').onclick = function () { return aboutLang('de'); };
    document.getElementById('aboutX').onclick = hideAbout;
    document.getElementById('aboutClose').onclick = hideAbout;
    d.onclick = function (e) { if (e.target === d) hideAbout(); };
  }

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
    /* Header in the livemap style: dark bar, blue brand, the WiFi glyph
       between OpenWX and TTGO. */
    document.getElementById('aboutTitle').innerHTML =
      '<i class="fa fa-info-circle"></i> <span class="ab-open">Open</span>' +
      '<span class="ab-wx">WX</span> <i class="fa fa-wifi ab-open"></i> ' +
      '<span class="ab-open">TTGO</span>';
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

  boot();
  load();
})();
