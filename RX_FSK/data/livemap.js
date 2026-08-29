/*
 * OpenWX TTGO LiveMap
 *
 * Data source: /live.json served by the TTGO itself (polled once per second).
 * Optionally also subscribes to an MQTT broker over WebSocket to show sondes
 * received elsewhere; mqtt.js is loaded lazily, only when that is enabled.
 */
(function () {
  'use strict';

  if (typeof L === 'undefined' || typeof $ === 'undefined') {
    document.addEventListener('DOMContentLoaded', function () {
      document.body.insertAdjacentHTML('beforeend',
        '<div class="owx-nomap"><h3>Map libraries could not be loaded</h3>' +
        '<p>The live map needs an internet connection for the map tiles and libraries.</p>' +
        '<p><a href="livemap.html">retry</a> &middot; <a href="index.html">go back</a></p></div>');
    });
    return;
  }

  /* ---------------------------------------------------------------- config */

  var OPT_KEY = 'owx_livemap_opts';
  var opts = {
    follow: false,
    labels: true,
    retention: 60,
    mqtt: false,
    mqttUrl: '',
    mqttTopics: 'owx_ttgo:data'
  };
  try {
    var stored = window.localStorage.getItem(OPT_KEY);
    if (stored) {
      var o = JSON.parse(stored);
      for (var k in o) { if (k in opts) opts[k] = o[k]; }
    }
  } catch (e) { /* private mode or storage disabled: defaults are fine */ }

  function saveOpts() {
    try { window.localStorage.setItem(OPT_KEY, JSON.stringify(opts)); } catch (e) {}
  }

  /* ------------------------------------------------------------------ map */

  var center = (typeof mapcenter !== 'undefined' && mapcenter.length === 2) ? mapcenter : [48, 13];
  var map = L.map('map', { zoomControl: true }).setView(center, 9);
  map.zoomControl.setPosition('topleft');
  var homeView = center, homeZoom = 9;

  var osmLayer = L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors', maxZoom: 19
  });
  var topoLayer = L.tileLayer('https://{s}.tile.opentopomap.org/{z}/{x}/{y}.png', {
    attribution: '&copy; <a href="https://opentopomap.org">OpenTopoMap</a>', maxZoom: 17
  });
  var satelliteLayer = L.tileLayer('https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}', {
    attribution: '&copy; <a href="https://www.esri.com">Esri</a>', maxZoom: 19
  });
  osmLayer.addTo(map);
  L.control.layers({ 'OpenStreetMap': osmLayer, 'OpenTopoMap': topoLayer, 'Satellite': satelliteLayer }, null, { position: 'bottomleft' }).addTo(map);
  L.control.scale().addTo(map);

  L.easyButton('fa-home', function (btn, mp) { mp.setView(homeView, homeZoom); }, 'Home').addTo(map);
  L.easyButton('fa-crosshairs', function () {
    opts.follow = !opts.follow;
    saveOpts();
    updateFollowButton();
  }, 'Follow the tuned sonde').addTo(map);
  L.easyButton('fa-cog', function () { $('#settingsModal').modal('show'); }, 'Settings').addTo(map);
  setTimeout(function () { map.invalidateSize(); }, 300);

  function updateFollowButton() {
    $('.easy-button-button .fa-crosshairs').css('color', opts.follow ? '#d9534f' : '');
  }

  /* ---------------------------------------------------------------- icons */
  /* Inline SVG, so the map still works when the TTGO runs as a standalone AP. */

  function svgIcon(svg, w, h, anchorY) {
    return L.icon({
      iconUrl: 'data:image/svg+xml;base64,' + btoa(svg),
      iconSize: [w, h], iconAnchor: [w / 2, anchorY], popupAnchor: [0, -anchorY]
    });
  }
  var balloonIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 23 42">' +
    '<ellipse cx="11.5" cy="14" rx="10" ry="13" fill="#4DA6FF" stroke="#1b4f80" stroke-width="1.5"/>' +
    '<path d="M11.5 27 L8 32 h7 z" fill="#1b4f80"/>' +
    '<line x1="11.5" y1="32" x2="11.5" y2="37" stroke="#1b4f80" stroke-width="1.5"/>' +
    '<rect x="8.5" y="36" width="6" height="5" rx="1" fill="#f0f0f0" stroke="#1b4f80" stroke-width="1.2"/></svg>', 23, 42, 42);
  var chuteIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 23 42">' +
    '<path d="M1.5 15 A10 10 0 0 1 21.5 15 z" fill="#ff9f43" stroke="#8a4b00" stroke-width="1.5"/>' +
    '<path d="M1.5 15 L11.5 30 L21.5 15" fill="none" stroke="#8a4b00" stroke-width="1.2"/>' +
    '<path d="M8.2 15 L11.5 30 M14.8 15 L11.5 30" fill="none" stroke="#8a4b00" stroke-width="1"/>' +
    '<rect x="8.5" y="30" width="6" height="6" rx="1" fill="#f0f0f0" stroke="#8a4b00" stroke-width="1.2"/></svg>', 23, 42, 42);
  var trackStartIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 12 12">' +
    '<circle cx="6" cy="6" r="5" fill="#00ff88" stroke="#0a3d24" stroke-width="1.5"/></svg>', 12, 12, 6);
  var rxIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 19 34">' +
    '<line x1="9.5" y1="10" x2="9.5" y2="33" stroke="#222" stroke-width="2"/>' +
    '<path d="M9.5 10 L3 2 M9.5 10 L16 2 M9.5 10 L9.5 1" stroke="#d9534f" stroke-width="2" fill="none"/>' +
    '<circle cx="9.5" cy="10" r="2.5" fill="#d9534f"/></svg>', 19, 34, 34);

  function sondeIconFor(d) {
    var v = d.climb != null ? Number(d.climb) : 0;
    return v >= 0 ? balloonIcon : chuteIcon;
  }

  /* -------------------------------------------------------------- helpers */

  function esc(v) {
    return String(v == null ? '' : v)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;').replace(/'/g, '&#039;');
  }
  function fmtLatLon(lat, lon) {
    if (lat == null || lon == null) return '-';
    var a = Number(lat), o = Number(lon);
    return 'Lat: ' + (a >= 0 ? 'N' : 'S') + Math.abs(a).toFixed(5) +
           ' Lon: ' + (o >= 0 ? 'E' : 'W') + Math.abs(o).toFixed(5);
  }
  function fmtLocalTs(tSec) {
    if (!tSec) return '-';
    return new Date(Number(tSec) * 1000)
      .toLocaleString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric', hour: '2-digit', minute: '2-digit', second: '2-digit' })
      .replace(',', '');
  }
  function fmtDuration(sec) {
    sec = Math.max(0, Math.floor(Number(sec) || 0));
    var d = Math.floor(sec / 86400), h = Math.floor(sec % 86400 / 3600),
        m = Math.floor(sec % 3600 / 60), s = sec % 60;
    if (d) return d + 'd ' + h + 'h ' + m + 'm';
    if (h) return h + 'h ' + m + 'm ' + s + 's';
    if (m) return m + 'm ' + s + 's';
    return s + 's';
  }
  /* great-circle distance in metres */
  function haversine(lat1, lon1, lat2, lon2) {
    var R = 6371000, rad = Math.PI / 180;
    var dLat = (lat2 - lat1) * rad, dLon = (lon2 - lon1) * rad;
    var a = Math.sin(dLat / 2) * Math.sin(dLat / 2) +
            Math.cos(lat1 * rad) * Math.cos(lat2 * rad) * Math.sin(dLon / 2) * Math.sin(dLon / 2);
    return 2 * R * Math.atan2(Math.sqrt(a), Math.sqrt(1 - a));
  }
  function bearing(lat1, lon1, lat2, lon2) {
    var rad = Math.PI / 180;
    var y = Math.sin((lon2 - lon1) * rad) * Math.cos(lat2 * rad);
    var x = Math.cos(lat1 * rad) * Math.sin(lat2 * rad) -
            Math.sin(lat1 * rad) * Math.cos(lat2 * rad) * Math.cos((lon2 - lon1) * rad);
    return (Math.atan2(y, x) / rad + 360) % 360;
  }
  function fmtDist(m) {
    if (m == null) return '-';
    return m < 1000 ? Math.round(m) + ' m' : (m / 1000).toFixed(m < 10000 ? 2 : 1) + ' km';
  }
  var RES_TEXT = ['OK', 'Timeout', 'CRC error', '-', 'No position'];
  var RES_LABEL = ['label-success', 'label-default', 'label-danger', 'label-default', 'label-warning'];

  /* -------------------------------------------------------------- markers */

  var sondes = {};          /* id -> {marker, track, points, data, lastSeen, source} */
  var rxMarker = null;
  var lastRx = null;        /* receiver position, used for distance and bearing */

  function popupHtml(id, d) {
    var freq = d.freq != null ? Number(d.freq).toFixed(3) : '-';
    var alt = d.alt != null ? Number(d.alt).toFixed(0) : '-';
    var dist = '';
    if (lastRx && d.lat != null) {
      dist = '<br>Distance: ' + fmtDist(haversine(lastRx[0], lastRx[1], Number(d.lat), Number(d.lon))) +
             ' @ ' + Math.round(bearing(lastRx[0], lastRx[1], Number(d.lat), Number(d.lon))) + '&deg;';
    }
    return '<div class="std-popup">' +
      '<div class="popup-hdr"><strong>' + esc(id) + '</strong> - ' + freq + ' MHz - ' + esc(d.type || '-') + '</div>' +
      fmtLocalTs(d.time) + '<br>' +
      fmtLatLon(d.lat, d.lon) + '<br>' +
      'Alt=' + alt + ' m | Frame# ' + (d.frame != null ? d.frame : '-') +
      (d.temp != null ? '<br>Temp: ' + Number(d.temp).toFixed(1) + ' &deg;C' : '') +
      (d.hum != null ? ' | Hum: ' + Number(d.hum).toFixed(0) + ' %' : '') +
      (d.pressure != null ? '<br>Pressure: ' + Number(d.pressure).toFixed(1) + ' hPa' : '') +
      dist +
      '<br>via: ' + esc(d.gw || 'this receiver') +
      '</div>';
  }
  function tooltipHtml(id, d) {
    var freq = d.freq != null ? Number(d.freq).toFixed(3) : '-';
    var alt = d.alt != null ? Number(d.alt).toFixed(0) : '0';
    var climb = d.climb != null ? Number(d.climb).toFixed(1) : '0.0';
    var speed = d.speed != null ? Number(d.speed).toFixed(1) : '0.0';
    return '<div class="tooltip-container">' + esc(id) + ' - ' + freq + ' MHz - ' + esc(d.type || '-') +
      '<div style="color:#3f84dd;">' + alt + ' m ' + climb + ' m/s ' + speed + ' km/h</div></div>';
  }

  function trackColor(source) { return source === 'mqtt' ? '#ff9f43' : '#4DA6FF'; }

  function upsertSonde(id, d, source) {
    if (d.lat == null || d.lon == null) return;
    var lat = Number(d.lat), lon = Number(d.lon);
    if (!isFinite(lat) || !isFinite(lon) || (lat === 0 && lon === 0)) return;

    var e = sondes[id];
    if (!e) {
      e = sondes[id] = {
        data: d, source: source, lastSeen: Date.now(), points: [],
        track: L.polyline([], { color: trackColor(source), weight: 3, opacity: 0.9 }).addTo(map),
        marker: L.marker([lat, lon], { icon: sondeIconFor(d) }).addTo(map)
          .on('popupopen', function () { this.closeTooltip(); })
          .on('popupclose', function () { if (opts.labels) { this.openTooltip(); } })
      };
      e.marker.bindPopup(popupHtml(id, d), { closeButton: false });
      if (opts.labels) {
        e.marker.bindTooltip(tooltipHtml(id, d), { permanent: true, direction: 'right', offset: [10, 0], className: 'sonde-tooltip' });
      }
      L.marker([lat, lon], { icon: trackStartIcon }).addTo(map).bindPopup(
        '<div class="std-popup"><div class="popup-hdr"><strong>' + esc(id) + '</strong> - Track start</div>' +
        fmtLocalTs(d.time) + '<br>' + fmtLatLon(lat, lon) +
        (d.alt != null ? '<br>Alt=' + Number(d.alt).toFixed(0) + ' m' : '') + '</div>', { closeButton: false });
    } else {
      e.data = d; e.source = source; e.lastSeen = Date.now();
      e.marker.setLatLng([lat, lon]).setIcon(sondeIconFor(d));
      e.marker.setPopupContent(popupHtml(id, d));
      if (opts.labels) {
        if (e.marker.getTooltip()) { e.marker.setTooltipContent(tooltipHtml(id, d)); }
        else { e.marker.bindTooltip(tooltipHtml(id, d), { permanent: true, direction: 'right', offset: [10, 0], className: 'sonde-tooltip' }); }
      } else if (e.marker.getTooltip()) {
        e.marker.unbindTooltip();
      }
    }

    var last = e.points.length ? e.points[e.points.length - 1] : null;
    if (!last || last.lat !== lat || last.lon !== lon) {
      e.points.push({ lat: lat, lon: lon, t: Date.now() });
      pruneTrack(e);
    }
    if (opts.follow && d.tuned) { map.panTo([lat, lon]); }
  }

  function pruneTrack(e) {
    if (opts.retention > 0) {
      var cutoff = Date.now() - opts.retention * 60000;
      while (e.points.length > 1 && e.points[0].t < cutoff) { e.points.shift(); }
    }
    e.track.setLatLngs(e.points.map(function (p) { return [p.lat, p.lon]; }));
  }

  function zoomToSonde(id) {
    var e = sondes[id];
    if (!e) return;
    map.setView(e.marker.getLatLng(), Math.max(map.getZoom(), 11));
    e.marker.openPopup();
  }
  window.owxZoomToSonde = zoomToSonde;

  /* -------------------------------------------------------- panel + modals */

  function renderLivePanel() {
    var now = Date.now();
    var list = [];
    Object.keys(sondes).forEach(function (id) {
      var e = sondes[id];
      var age = Math.floor((now - e.lastSeen) / 1000);
      if (age > 900) {            /* 15 minutes silent: drop it from the map */
        map.removeLayer(e.marker);
        map.removeLayer(e.track);
        delete sondes[id];
        return;
      }
      list.push({ id: id, d: e.data, age: age, source: e.source, tuned: !!e.data.tuned });
    });
    list.sort(function (a, b) { return a.id.localeCompare(b.id); });

    $('#owxlive-count').text(list.length);
    var body = $('#owxlive-body');
    if (!list.length) {
      body.html('<div style="text-align:center;color:#888;font-size:11px;margin-top:5px;">No active sondes</div>');
      return;
    }
    var html = '<table><thead><tr><th>ID</th><th>Freq</th><th>Type</th><th>Alt</th><th>RSSI</th><th>Last</th></tr></thead><tbody>';
    list.slice(0, 20).forEach(function (s) {
      var cls = s.age > 60 ? 'owx-time-stale' : (s.age > 30 ? 'owx-time-warn' : 'owx-time-fresh');
      html += '<tr' + (s.tuned ? ' class="tuned"' : '') + ' onclick="owxZoomToSonde(\'' + esc(s.id) + '\')">' +
        '<td><span class="owx-sonde-id">' + esc(s.id) + '</span></td>' +
        '<td style="color:#fff;">' + (s.d.freq != null ? Number(s.d.freq).toFixed(3) : '-') + '</td>' +
        '<td style="color:orange;">' + esc(s.d.type || '-') + '</td>' +
        '<td style="color:#cfc;">' + (s.d.alt != null ? Number(s.d.alt).toFixed(0) : '-') + '</td>' +
        '<td class="owx-rssi">' + (s.d.rssi != null ? (s.d.rssi / 2).toFixed(0) : '-') + '</td>' +
        '<td class="' + cls + '">' + s.age + 's</td></tr>';
    });
    body.html(html + '</tbody></table>');
  }

  function renderScanTable(sondeList) {
    var tb = $('#scanTable tbody').empty();
    if (!sondeList || !sondeList.length) {
      tb.append('<tr><td colspan="9" class="text-muted text-center">No data yet.</td></tr>');
      return;
    }
    sondeList.forEach(function (s) {
      var res = (s.res != null && s.res < RES_TEXT.length) ? s.res : 3;
      tb.append('<tr' + (s.tuned ? ' style="font-weight:600;"' : '') + '>' +
        '<td>' + (s.ch + 1) + '</td>' +
        '<td>' + Number(s.freq).toFixed(3) + '</td>' +
        '<td>' + esc(s.type) + '</td>' +
        '<td>' + esc(s.launchsite || '-') + '</td>' +
        '<td>' + esc(s.id || '-') + '</td>' +
        '<td>' + (s.alt != null ? Number(s.alt).toFixed(0) + ' m' : '-') + '</td>' +
        '<td>' + (s.rssi != null ? (s.rssi / 2).toFixed(0) + ' dBm' : '-') + '</td>' +
        '<td>' + (s.since != null ? fmtDuration(s.since) : '-') + '</td>' +
        '<td><span class="label ' + (s.state === 1 ? 'label-success' : s.state === 0 ? 'label-warning' : 'label-default') + '">' +
        (s.state === 1 ? 'RX' : s.state === 0 ? 'no signal' : 'idle') + '</span> ' +
        '<span class="label ' + RES_LABEL[res] + '">' + RES_TEXT[res] + '</span></td></tr>');
    });
  }

  function renderReceiver(j) {
    var rx = j.rx || {};
    $('#rx-state').removeClass('label-default label-danger').addClass('label-success').text('online');
    $('#rx-fw').text((rx.name || '-') + ' ' + (rx.version || ''));
    $('#rx-fs').text(rx.fs || '-');
    $('#rx-uptime').text(rx.uptime != null ? fmtDuration(rx.uptime) : '-');
    $('#rx-heap').text(rx.heap != null ? (rx.heap / 1024).toFixed(1) + ' kB' : '-');
    $('#rx-ip').text((rx.ip || '-') + (rx.ap ? ' (AP)' : ''));
    $('#rx-wifirssi').text(rx.wifirssi != null ? rx.wifirssi + ' dBm' : '-');
    $('#rx-eph').text(rx.eph || '-');
    $('#about-fw-en,#about-fw-de').text((rx.name || '-') + ' ' + (rx.version || '') + ' / ' + (rx.fs || ''));
    $('#about-ip-en,#about-ip-de').text(rx.ip || '-');
    if (rx.version) { $('#nav-version').text('DL2MF – ' + rx.version); }

    var cur = j.sonde || {};
    $('#cur-ch').text(rx.current != null ? rx.current + 1 : '-');
    $('#cur-freq').text(cur.freq != null ? Number(cur.freq).toFixed(3) + ' MHz' : '-');
    $('#cur-type').text(cur.type || '-');
    $('#cur-site').text(cur.launchsite || '-');
    $('#cur-id').text(cur.id || '-');
    $('#cur-rssi').text(cur.rssi != null ? (cur.rssi / 2).toFixed(0) + ' dBm' : '-');
    $('#cur-frame').text(cur.vframe != null ? cur.vframe : '-');
    var cres = (cur.res != null && cur.res < RES_TEXT.length) ? cur.res : 3;
    $('#cur-res').html('<span class="label ' + RES_LABEL[cres] + '">' + RES_TEXT[cres] + '</span>');

    var g = j.gps;
    if (g && g.lat != null) {
      $('#gps-src').text(g.sat > 0 ? 'GPS' : 'fixed position');
      $('#gps-lat').text(Number(g.lat).toFixed(5));
      $('#gps-lon').text(Number(g.lon).toFixed(5));
      $('#gps-alt').text(g.alt != null ? g.alt + ' m' : '-');
      $('#gps-sat').text(g.sat != null ? g.sat : '-');
      $('#gps-hdop').text(g.hdop != null ? (g.hdop / 10).toFixed(1) : '-');
      if (cur.lat != null) {
        $('#gps-dist').text(fmtDist(haversine(g.lat, g.lon, cur.lat, cur.lon)));
        $('#gps-bear').text(Math.round(bearing(g.lat, g.lon, cur.lat, cur.lon)) + '°');
      } else {
        $('#gps-dist,#gps-bear').text('-');
      }
    } else {
      $('#gps-src').text('none');
      $('#gps-lat,#gps-lon,#gps-alt,#gps-sat,#gps-hdop,#gps-dist,#gps-bear').text('-');
    }
  }

  function updateRxMarker(g) {
    if (!g || g.lat == null) return;
    lastRx = [Number(g.lat), Number(g.lon)];
    var html = '<div class="std-popup"><div class="popup-hdr"><strong>Receiver</strong></div>' +
      fmtLatLon(g.lat, g.lon) + (g.alt != null ? '<br>Alt=' + g.alt + ' m' : '') +
      (g.sat ? '<br>Satellites: ' + g.sat : '') + '</div>';
    if (rxMarker) {
      rxMarker.setLatLng(lastRx).setPopupContent(html);
    } else {
      rxMarker = L.marker(lastRx, { icon: rxIcon }).addTo(map).bindPopup(html, { closeButton: false });
    }
  }

  /* ---------------------------------------------------------------- badge */

  function setBadge(text, cls) {
    $('#owx-badge').removeClass('label-success label-warning label-danger label-default').addClass(cls).text(text);
  }
  var wifiFlashing = false;
  function wifiBlink() {
    if (wifiFlashing) return;
    var el = document.getElementById('wifi-activity');
    if (!el) return;
    wifiFlashing = true;
    el.classList.add('wifi-active');
    setTimeout(function () {
      el.classList.remove('wifi-active');
      setTimeout(function () { wifiFlashing = false; }, 120);
    }, 150);
  }

  /* -------------------------------------------------------- device polling */

  var failCount = 0, firstFix = true;

  function poll() {
    $.ajax({ url: 'live.json', dataType: 'json', cache: false, timeout: 4000 })
      .done(function (j) {
        failCount = 0;
        wifiBlink();
        setBadge('TTGO connected', 'label-success');
        renderReceiver(j);
        updateRxMarker(j.gps);
        renderScanTable(j.sondes);

        var list = j.sondes || [];
        list.forEach(function (s) {
          if (!s.id || s.lat == null) return;
          if (s.freq != null) { s.freq = Number(s.freq); }
          upsertSonde(s.id, s, 'ttgo');
        });
        /* fall back to the single tuned sonde when the firmware is older */
        if (!list.length && j.sonde && j.sonde.id && j.sonde.lat != null) {
          var d = j.sonde;
          d.tuned = 1;
          upsertSonde(d.id, d, 'ttgo');
        }
        if (firstFix && lastRx) {
          map.setView(lastRx, 9);
          homeView = lastRx;
          firstFix = false;
        }
        renderLivePanel();
      })
      .fail(function () {
        if (++failCount > 2) {
          setBadge('TTGO unreachable', 'label-danger');
          $('#rx-state').removeClass('label-success').addClass('label-danger').text('offline');
        }
      });
  }
  setInterval(poll, 1000);
  setInterval(renderLivePanel, 1000);
  poll();

  /* ------------------------------------------------------------ MQTT (opt) */

  var mqttClient = null;

  function normalizePayload(d) {
    if (d.id === undefined) { d.id = d.ser || d.serial || d.sondeid || d.name; }
    if (d.climb === undefined && d.vs !== undefined) { d.climb = d.vs; }
    if (d.speed === undefined && d.hs !== undefined) { d.speed = d.hs; }
    if (d.time === undefined) { d.time = Math.floor(Date.now() / 1000); }
    if (d.freq !== undefined) { d.freq = Number(d.freq); }
    if (d.alt !== undefined) { d.alt = Number(d.alt); }
    return d;
  }

  function startMqtt() {
    if (!opts.mqtt || !opts.mqttUrl) return;
    if (typeof mqtt === 'undefined') {
      var sc = document.createElement('script');
      sc.src = 'https://unpkg.com/mqtt/dist/mqtt.min.js';
      sc.onload = startMqtt;
      sc.onerror = function () { setBadge('MQTT library blocked', 'label-warning'); };
      document.head.appendChild(sc);
      return;
    }
    try {
      mqttClient = mqtt.connect(opts.mqttUrl, {
        connectTimeout: 8000, reconnectPeriod: 10000,
        clientId: 'owxttgo_' + Math.random().toString(16).substr(2, 8), clean: true, keepalive: 60
      });
      mqttClient.on('connect', function () {
        opts.mqttTopics.split(',').forEach(function (t) {
          t = t.trim();
          if (t) mqttClient.subscribe(t);
        });
      });
      mqttClient.on('message', function (topic, msg) {
        wifiBlink();
        var d;
        try { d = JSON.parse(msg.toString()); } catch (e) { return; }
        d = normalizePayload(d);
        if (!d.id || d.lat == null) return;
        if (sondes[d.id] && sondes[d.id].source === 'ttgo') return;  /* local data wins */
        upsertSonde(d.id, d, 'mqtt');
      });
      mqttClient.on('error', function () { /* keep the local map running */ });
    } catch (e) { /* keep the local map running */ }
  }
  function stopMqtt() {
    if (mqttClient) {
      try { mqttClient.end(true); } catch (e) {}
      mqttClient = null;
    }
  }

  /* ------------------------------------------------------------- settings */

  function loadSettingsForm() {
    $('#opt-follow').prop('checked', opts.follow);
    $('#opt-labels').prop('checked', opts.labels);
    $('#opt-retention').val(opts.retention);
    $('#opt-mqtt').prop('checked', opts.mqtt);
    $('#opt-mqtt-url').val(opts.mqttUrl);
    $('#opt-mqtt-topics').val(opts.mqttTopics);
  }
  $('#settings-save').on('click', function () {
    var wasMqtt = opts.mqtt, wasUrl = opts.mqttUrl, wasTopics = opts.mqttTopics;
    opts.follow = $('#opt-follow').prop('checked');
    opts.labels = $('#opt-labels').prop('checked');
    opts.retention = Math.max(0, parseInt($('#opt-retention').val(), 10) || 0);
    opts.mqtt = $('#opt-mqtt').prop('checked');
    opts.mqttUrl = $.trim($('#opt-mqtt-url').val());
    opts.mqttTopics = $.trim($('#opt-mqtt-topics').val()) || 'owx_ttgo:data';
    saveOpts();
    updateFollowButton();
    Object.keys(sondes).forEach(function (id) { pruneTrack(sondes[id]); });
    if (wasMqtt !== opts.mqtt || wasUrl !== opts.mqttUrl || wasTopics !== opts.mqttTopics) {
      stopMqtt();
      if (opts.mqtt) startMqtt();
    }
    $('#settingsModal').modal('hide');
  });

  $('#nav-receiver-status').on('click', function () { $('#receiverStatusModal').modal('show'); });
  $('#nav-scanlist').on('click', function () { $('#scanListModal').modal('show'); });
  $('#nav-settings').on('click', function () { loadSettingsForm(); $('#settingsModal').modal('show'); });
  $('#nav-about').on('click', function () { $('#aboutModal').modal('show'); });
  $('.lang-btn').on('click', function () {
    var lang = $(this).data('lang');
    $('.lang-btn').removeClass('active');
    $(this).addClass('active');
    $('.lang-content').hide();
    $('.lang-content[data-lang="' + lang + '"]').show();
  });

  updateFollowButton();
  if (opts.mqtt) startMqtt();
})();
