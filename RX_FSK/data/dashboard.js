/*
 * OpenWXTTGO local dashboard.
 *
 * Reads /live.json from the TTGO once every 5 seconds. Layout and styling
 * follow the OpenWXSDR dashboard; the data is entirely local.
 */
(function () {
  'use strict';

  var REFRESH_MS = 5000;
  var uniqueSondes = {};   /* every sonde id seen since the page was opened */
  var highlightId = null;  /* ?sonde=<id> from the Data page link */

  try {
    var m = /[?&]sonde=([^&]+)/.exec(location.search);
    if (m) highlightId = decodeURIComponent(m[1]);
  } catch (e) { /* no query string */ }

  function esc(v) {
    return String(v == null ? '' : v)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;').replace(/'/g, '&#039;');
  }
  function txt(id, v) {
    var el = document.getElementById(id);
    if (el) el.textContent = (v == null || v === '') ? '-' : v;
  }
  function fmtUptime(sec) {
    sec = Math.max(0, Math.floor(Number(sec) || 0));
    var d = Math.floor(sec / 86400), h = Math.floor(sec % 86400 / 3600), m = Math.floor(sec % 3600 / 60);
    if (d) return d + 'd ' + h + 'h';
    if (h) return h + 'h ' + m + 'm';
    return m + 'm ' + (sec % 60) + 's';
  }
  function fmtNum(n) { return Number(n || 0).toLocaleString('de-DE'); }
  function badgeClass(type) {
    var b = String(type || '').trim().toUpperCase().split('-')[0];
    if (b.indexOf('RS41') === 0) return 'badge-rs41';
    if (b.indexOf('RS92') === 0) return 'badge-rs92';
    if (b.indexOf('DFM') === 0) return 'badge-dfm';
    if (b.indexOf('M10') === 0) return 'badge-m10';
    if (b.indexOf('M20') === 0 || b.indexOf('MXX') === 0) return 'badge-m20';
    if (b.indexOf('MP3H') === 0) return 'badge-mp3h';
    if (b.indexOf('IMET') === 0 || b.indexOf('IMT') === 0) return 'badge-imet';
    return 'badge-none';
  }
  /* live.json reports state -1 idle, 0 no signal, 1 receiving */
  function channelState(s) {
    if (s.state === 1) return { cls: 'decoding', label: 'Decoding', badge: 'status-decoding' };
    if (s.state === 0) return { cls: 'scanning', label: 'Scanning', badge: 'status-scanning' };
    return { cls: 'idle', label: 'Idle', badge: 'status-idle' };
  }

  function renderStats(j) {
    var rx = j.rx || {};
    var list = j.sondes || [];
    var active = list.filter(function (s) { return s.id && s.state === 1; }).length;
    list.forEach(function (s) { if (s.id) uniqueSondes[s.id] = true; });

    txt('totalSondes', active);
    txt('totalFrames', fmtNum(rx.frames));
    txt('uniqueSondes', Object.keys(uniqueSondes).length);
    txt('uptime', rx.uptime != null ? fmtUptime(rx.uptime) : '-');
    txt('stationName', rx.call || '-');
  }

  function renderChannels(j) {
    var list = (j.sondes || []).slice().sort(function (a, b) { return a.ch - b.ch; });
    var grid = document.getElementById('receiversGrid');
    if (!list.length) {
      grid.innerHTML = '<div class="empty-note"><i class="bi bi-slash-circle"></i>' +
        'No channel is active. Enable one on the QRG page.</div>';
      return;
    }
    grid.innerHTML = list.map(function (s) {
      var st = channelState(s);
      var rows = '';
      function row(k, v) { rows += '<div class="info-row"><span class="info-label">' + k + '</span><span class="info-value">' + v + '</span></div>'; }
      row('Type', '<span class="badge-sonde-type ' + badgeClass(s.type) + '">' + esc(s.type) + '</span>');
      row('Launch site', esc(s.launchsite || '-'));
      row('Sonde ID', s.id ? esc(s.id) : '&mdash;');
      row('RSSI', s.rssi != null ? (s.rssi / -2).toFixed(0) + ' dBm' : '-');
      if (s.alt != null) row('Altitude', Math.round(s.alt) + ' m');
      row(s.state === 1 ? 'Receiving for' : 'No signal for', s.since != null ? fmtUptime(s.since) : '-');
      return '<div class="receiver-card ' + st.cls + '">' +
        '<div class="receiver-header">' +
          '<span class="receiver-name">' + Number(s.freq).toFixed(3) + ' MHz</span>' +
          '<span class="receiver-status ' + st.badge + '">' + st.label + '</span>' +
        '</div><div class="receiver-info">' + rows + '</div></div>';
    }).join('');
  }

  function renderConfig(j) {
    var rx = j.rx || {}, g = j.gps || {};
    txt('configCallsign', rx.call);
    txt('configRadio', rx.radio);
    txt('configAntenna', rx.antenna);
    txt('configHardware', rx.board);
    txt('configFirmware', (rx.name || '') + ' ' + (rx.version || ''));
    txt('configFs', rx.fs);
    txt('configIp', (rx.ip || '-') + (rx.ap ? ' (AP)' : ''));
    txt('configWifi', rx.wifirssi != null ? rx.wifirssi + ' dBm' : '-');
    txt('configHeap', rx.heap != null ? (rx.heap / 1024).toFixed(1) + ' kB' : '-');
    txt('configPos', g.lat != null ? Number(g.lat).toFixed(5) + ', ' + Number(g.lon).toFixed(5) +
        (g.sat ? ' (GPS, ' + g.sat + ' sats)' : ' (fixed)') : '-');
    txt('configEph', rx.eph);
    txt('configChannels', (j.sondes || []).length + ' of ' + (rx.nsonde != null ? rx.nsonde : '?'));
  }

  function renderSondes(j) {
    var list = (j.sondes || []).filter(function (s) { return s.id; });
    var box = document.getElementById('sondesContainer');
    if (!list.length) {
      box.innerHTML = '<div class="empty-note"><i class="bi bi-search"></i>' +
        'No radiosonde decoded yet.</div>';
      return;
    }
    var rows = list.map(function (s) {
      var hl = (highlightId && s.id === highlightId) ? ' class="highlight"' : '';
      var pos = (s.lat != null && s.lon != null)
        ? Number(s.lat).toFixed(5) + ', ' + Number(s.lon).toFixed(5) : '&mdash;';
      return '<tr' + hl + '>' +
        '<td><strong>' + esc(s.id) + '</strong></td>' +
        '<td><span class="badge-sonde-type ' + badgeClass(s.type) + '">' + esc(s.type) + '</span></td>' +
        '<td>' + Number(s.freq).toFixed(3) + ' MHz</td>' +
        '<td>' + pos + '</td>' +
        '<td>' + (s.alt != null ? Math.round(s.alt) + ' m' : '&mdash;') + '</td>' +
        '<td>' + (s.climb != null ? Number(s.climb).toFixed(1) + ' m/s' : '&mdash;') + '</td>' +
        '<td>' + (s.speed != null ? Number(s.speed).toFixed(1) + ' km/h' : '&mdash;') + '</td>' +
        '<td>' + (s.frame != null ? s.frame : '&mdash;') + '</td>' +
        '<td>' + (s.batt != null ? Number(s.batt).toFixed(2) + ' V' : '&mdash;') + '</td>' +
        '</tr>';
    }).join('');
    box.innerHTML = '<div class="table-responsive"><table class="sondes-table">' +
      '<thead><tr><th>Sonde ID</th><th>Type</th><th>Frequency</th><th>Position</th><th>Altitude</th>' +
      '<th>Climb</th><th>Speed</th><th>Frame</th><th>Battery</th></tr></thead>' +
      '<tbody>' + rows + '</tbody></table></div>';
  }

  function refresh() {
    fetch('live.json', { cache: 'no-store' })
      .then(function (r) { return r.json(); })
      .then(function (j) {
        renderStats(j);
        renderChannels(j);
        renderConfig(j);
        renderSondes(j);
        txt('lastUpdate', new Date().toLocaleString());
      })
      .catch(function (e) {
        console.error('dashboard: live.json failed', e);
        txt('lastUpdate', 'receiver not reachable');
      });
  }

  /* The About box is about.js's now - the same one index.html and the live
     map show, so there is one dialog to maintain instead of three. */
  document.getElementById('aboutBtn').addEventListener('click', function () {
    showAbout();
  });

  refresh();
  setInterval(refresh, REFRESH_MS);
})();
