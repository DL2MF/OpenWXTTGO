/*
 * OpenWX TTGO LiveMap
 *
 * Data source: /live.json served by the TTGO itself (polled once per second).
 * Optionally also subscribes to an MQTT broker over WebSocket to show sondes
 * received elsewhere; mqtt.js is loaded lazily, only when that is enabled.
 *
 * Layout and sidebar follow mqtt.openwx.de; the receiver marker and its popup
 * follow OpenWXSDR 1.0.62.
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

  var SONDE_ACTIVE_MS = 300000;      /* 5 min: counts as "active" */
  var SONDE_RETENTION_MS = 3600000;  /* 60 min: keep the tile visible */
  var GW_ACTIVE_MS = 300000;         /* 5 min: gateway considered active */
  var RX_HISTORY_MS = 8 * 3600000;   /* 8 h: "Received (last 8h)" window */

  var SONDE_COLORS = { RS41: '#3f84dd', RS92: '#4DA6FF', DFM: '#4facfe', DFM09: '#4facfe', DFM17: '#2f6fd0', M10: '#43e97b', M20: '#38d9a9', MP3H: '#f6a5c0', iMet: '#f6c343' };
  function sondeTypeColor(type) {
    if (!type) return '#6c757d';
    var base = String(type).trim().split('-')[0].toUpperCase();
    return SONDE_COLORS[base] || SONDE_COLORS[String(type).trim().toUpperCase()] || '#6c757d';
  }

  var OPT_KEY = 'owx_livemap_opts';
  var opts = {
    follow: false, labels: true, retention: 60,
    mqtt: false, mqttUrl: '', mqttTopics: 'owx_ttgo:data'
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

  var map = L.map('map', { zoomControl: true }).setView([48, 13], 9);
  map.zoomControl.setPosition('topleft');
  var homeView = [48, 13], homeZoom = 9;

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
    opts.follow = !opts.follow; saveOpts(); updateFollowButton();
  }, 'Follow the tuned sonde').addTo(map);
  L.easyButton('fa-cog', function () { loadSettingsForm(); $('#settingsModal').modal('show'); }, 'Settings').addTo(map);
  setTimeout(function () { map.invalidateSize(); }, 300);
  $(window).on('resize', function () { map.invalidateSize(); });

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
  /* Ascending / descending markers, served from SPIFFS so they are also
     available when the TTGO runs as a standalone access point. */
  function pngIcon(url, w, h) {
    return L.icon({ iconUrl: url, iconSize: [w, h], iconAnchor: [w / 2, h], popupAnchor: [0, -h] });
  }
  var balloonIcon = pngIcon('balloon.png', 23, 42);
  var chuteIcon = pngIcon('chute.png', 23, 42);
  var trackStartIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 12 12">' +
    '<circle cx="6" cy="6" r="5" fill="#00ff88" stroke="#0a3d24" stroke-width="1.5"/></svg>', 12, 12, 6);
  /* Receiver / gateway marker, OpenWXSDR 1.0.62 style: blue disc, white broadcast glyph */
  var gatewayIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 34 34">' +
    '<circle cx="17" cy="17" r="15" fill="#2f7fd6" stroke="#ffffff" stroke-width="3"/>' +
    '<circle cx="17" cy="19" r="2.6" fill="#ffffff"/>' +
    '<path d="M11.6 13.6a7.6 7.6 0 0 1 10.8 0" fill="none" stroke="#ffffff" stroke-width="2" stroke-linecap="round"/>' +
    '<path d="M14.3 16.3a3.8 3.8 0 0 1 5.4 0" fill="none" stroke="#ffffff" stroke-width="2" stroke-linecap="round"/>' +
    '<path d="M17 21.4 L17 25.6" stroke="#ffffff" stroke-width="2" stroke-linecap="round"/></svg>', 34, 34, 17);

  /* Last known position of a sonde that is no longer being received: a muted
     grey pin, so it reads as history next to the live balloon/chute markers. */
  var storedIcon = svgIcon(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 32">' +
    '<path d="M12 1C6.8 1 2.6 5.2 2.6 10.4c0 7 9.4 20.6 9.4 20.6s9.4-13.6 9.4-20.6C21.4 5.2 17.2 1 12 1z"' +
    ' fill="#8d99ae" stroke="#ffffff" stroke-width="1.6"/>' +
    '<circle cx="12" cy="10.4" r="3.6" fill="#ffffff"/></svg>', 20, 27, 27);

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
  /* live.json and api/lastsondes both carry the horizontal speed in m/s
     (SondeInfo.hs); the sidebar shows km/h. */
  function fmtSpeed(v) { return v == null ? 'N/A' : (Number(v) * 3.6).toFixed(1) + ' km/h'; }
  function fmtClimb(v) { return v == null ? 'N/A' : Number(v).toFixed(1) + ' m/s'; }
  function climbIconFor(v) { return v == null ? 'fa-arrows-v' : (Number(v) >= 0 ? 'fa-arrow-up' : 'fa-arrow-down'); }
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
  function fmtUtcTime(tSec) {
    if (!tSec) return '-';
    return new Date(Number(tSec) * 1000).toISOString().slice(11, 19) + 'Z';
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
  function fmtNum(n) {
    return Number(n || 0).toLocaleString('de-DE');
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
  var COMPASS = ['N', 'NNE', 'NE', 'ENE', 'E', 'ESE', 'SE', 'SSE', 'S', 'SSW', 'SW', 'WSW', 'W', 'WNW', 'NW', 'NNW'];
  function compass(deg) { return COMPASS[Math.round(deg / 22.5) % 16]; }
  /* elevation angle of the sonde above the receiver horizon, in degrees */
  function elevation(distM, altSonde, altRx) {
    if (distM == null || altSonde == null) return null;
    var dh = Number(altSonde) - (altRx != null ? Number(altRx) : 0);
    return Math.atan2(dh, Math.max(distM, 1)) * 180 / Math.PI;
  }
  function fmtDist(m) {
    if (m == null) return '-';
    return m < 1000 ? Math.round(m) + ' m' : (m / 1000).toFixed(m < 10000 ? 2 : 1) + ' km';
  }
  var RES_TEXT = ['OK', 'Timeout', 'CRC error', '-', 'No position'];
  var RES_LABEL = ['label-success', 'label-default', 'label-danger', 'label-default', 'label-warning'];

  /* ---------------------------------------------------------------- state */

  var sondes = {};        /* id -> {marker, track, points, data, lastSeen, source} */
  var gwRegistry = {};    /* name -> {name, lastMs, frames, sondes:{}, source} */
  var rxHistory = {};     /* id -> last reception details, for the gateway popup */
  var keptTracks = {};    /* id -> polyline of a sonde that has gone inactive */
  var keptStarts = {};    /* id -> its start marker, removed with the polyline */
  var gatewayMarkers = {};
  var lastRx = null;      /* [lat, lon] of the receiver */
  var lastRxAlt = null;
  var lastFrameMs = 0;
  var lastRxInfo = {};    /* the "rx" object from live.json */
  var rxOnline = false;

  function touchGateway(name, o) {
    if (!name || name === '-' || name === '---') return null;
    o = o || {};
    var g = gwRegistry[name] || (gwRegistry[name] = { name: name, lastMs: 0, frames: 0, sondes: {}, source: o.source || 'mqtt' });
    g.lastMs = Date.now();
    if (o.source) g.source = o.source;
    if (o.frames != null) g.frames = o.frames;
    if (o.sondeId) { g.sondes[o.sondeId] = Date.now(); if (o.frames == null) g.frames++; }
    return g;
  }
  function gwActiveSondeCount(g) {
    var now = Date.now(), n = 0;
    Object.keys(g.sondes).forEach(function (id) { if (now - g.sondes[id] < SONDE_ACTIVE_MS) n++; });
    return n;
  }

  /* -------------------------------------------------------------- markers */

  function popupHtml(id, d) {
    var freq = d.freq != null ? Number(d.freq).toFixed(3) : '-';
    var alt = d.alt != null ? Number(d.alt).toFixed(0) : '-';
    var dist = '';
    if (lastRx && d.lat != null) {
      var m = haversine(lastRx[0], lastRx[1], Number(d.lat), Number(d.lon));
      dist = '<br>Distance: ' + fmtDist(m) + ' @ ' + Math.round(bearing(lastRx[0], lastRx[1], Number(d.lat), Number(d.lon))) + '&deg;';
    }
    return '<div class="std-popup">' +
      '<div class="popup-hdr"><strong>' + esc(id) + '</strong> - ' + freq + ' MHz - ' + esc(d.type || '-') + '</div>' +
      fmtLocalTs(d.time) + '<br>' + fmtLatLon(d.lat, d.lon) + '<br>' +
      'Alt=' + alt + ' m | Frame# ' + (d.frame != null ? d.frame : '-') +
      (d.temp != null ? '<br>Temp: ' + Number(d.temp).toFixed(1) + ' &deg;C' : '') +
      (d.hum != null ? ' | Hum: ' + Number(d.hum).toFixed(0) + ' %' : '') +
      (d.pressure != null ? '<br>Pressure: ' + Number(d.pressure).toFixed(1) + ' hPa' : '') +
      dist + '<br>via: ' + esc(d.gw || lastRxInfo.call || 'this receiver') +
      '</div>';
  }
  /* Same shape and type size as a live sonde's popup - an imported track is
     the same data, only older. `pt` is the point the popup hangs on (null for
     the line itself), `meta` the whole-track summary (null for a waypoint). */
  function importedPopupHtml(name, fname, meta, pt) {
    var head = String(name || fname || 'Imported').trim();
    var rows = '';
    if (pt) {
      if (pt.t) rows += fmtLocalTs(pt.t / 1000) + '<br>';
      rows += fmtLatLon(pt.lat, pt.lon) + '<br>';
      if (pt.alt != null && isFinite(pt.alt)) rows += 'Alt=' + Math.round(pt.alt) + ' m';
    }
    if (meta) {
      if (rows && !/<br>$/.test(rows)) rows += '<br>';
      rows += 'Points: ' + meta.points;
      if (meta.dist) rows += ' | Path: ' + fmtDist(meta.dist);
      if (meta.maxAlt != null) rows += '<br>Alt range: ' + Math.round(meta.minAlt) +
        ' &ndash; ' + Math.round(meta.maxAlt) + ' m';
      if (meta.first && meta.first.t && meta.last && meta.last.t) {
        rows += '<br>' + fmtLocalTs(meta.first.t / 1000) + ' &rarr; ' +
          fmtLocalTs(meta.last.t / 1000);
        var mins = (meta.last.t - meta.first.t) / 60000;
        if (mins >= 1) rows += ' (' + Math.round(mins) + ' min)';
      }
    }
    var ref = pt || (meta && meta.last);
    if (lastRx && ref && ref.lat != null) {
      rows += '<br>Distance: ' + fmtDist(haversine(lastRx[0], lastRx[1], ref.lat, ref.lon)) +
        ' @ ' + Math.round(bearing(lastRx[0], lastRx[1], ref.lat, ref.lon)) + '&deg;';
    }
    return '<div class="std-popup imported-popup">' +
      '<div class="popup-hdr"><strong>' + esc(head) + '</strong></div>' +
      rows + '<br>from: ' + esc(fname || 'imported GPX') +
      '</div>';
  }

  function tooltipHtml(id, d) {
    var freq = d.freq != null ? Number(d.freq).toFixed(3) : '-';
    var alt = d.alt != null ? Number(d.alt).toFixed(0) : '0';
    var climb = d.climb != null ? Number(d.climb).toFixed(1) : '0.0';
    var speed = d.speed != null ? (Number(d.speed) * 3.6).toFixed(1) : '0.0';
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
      /* Coming back after going quiet: drop the dimmed history track, the live
         one below replaces it rather than doubling up. */
      if (keptTracks[id]) {
        try { map.removeLayer(keptTracks[id]); } catch (x) {}
        delete keptTracks[id];
      }
      if (keptStarts[id]) {
        try { map.removeLayer(keptStarts[id]); } catch (x) {}
        delete keptStarts[id];
      }
      e = sondes[id] = {
        data: d, source: source, lastSeen: Date.now(), points: [], firstSeen: Date.now(),
        startMarker: null, startTime: d.time, startAlt: d.alt,
        track: L.polyline([], { color: trackColor(source), weight: 3, opacity: 0.9 }).addTo(map),
        marker: L.marker([lat, lon], { icon: sondeIconFor(d) }).addTo(map)
          .on('popupopen', function () { this.closeTooltip(); })
          .on('popupclose', function () { if (opts.labels) { this.openTooltip(); } })
      };
      e.marker.bindPopup(popupHtml(id, d), { closeButton: false });
      if (opts.labels) {
        e.marker.bindTooltip(tooltipHtml(id, d), { permanent: true, direction: 'right', offset: [10, 0], className: 'sonde-tooltip' });
      }
      /* The start marker is NOT placed here. This is only where the sonde
         happened to be when the page loaded, which for one that is about to
         go quiet is its last position - so the marker landed on top of the
         "last known position" marker and claimed to be the launch point. It
         is placed below, once the sonde has actually moved. */
    } else {
      e.data = d; e.source = source; e.lastSeen = Date.now();
      /* live.json is polled once a second and repeats the last frame while
         nothing is being received. Touching the marker, its popup and its
         tooltip on every one of those repeats is pure churn, so only do it
         when something actually changed. */
      var sig = lat + ',' + lon + ',' + d.frame + ',' + d.alt + ',' + d.climb + ',' + d.speed + ',' + d.type + ',' + opts.labels;
      if (e.sig !== sig) {
        e.sig = sig;
        e.marker.setLatLng([lat, lon]).setIcon(sondeIconFor(d));
        e.marker.setPopupContent(popupHtml(id, d));
        if (opts.labels) {
          if (e.marker.getTooltip()) { e.marker.setTooltipContent(tooltipHtml(id, d)); }
          else { e.marker.bindTooltip(tooltipHtml(id, d), { permanent: true, direction: 'right', offset: [10, 0], className: 'sonde-tooltip' }); }
        } else if (e.marker.getTooltip()) {
          e.marker.unbindTooltip();
        }
      }
    }

    var last = e.points.length ? e.points[e.points.length - 1] : null;
    if (!last || last.lat !== lat || last.lon !== lon) {
      e.points.push({ lat: lat, lon: lon, t: Date.now() });
      pruneTrack(e);
    }

    /* Mark where this browser picked the sonde up, but only once it has
       actually moved - a single repeated point is not a track and does not
       deserve a marker. The label says what it is: the first position seen
       here, not the launch site, which is only known when the receiver has a
       stored track going back that far. */
    if (!e.startMarker && e.points.length === 2) {
      var p0 = e.points[0];
      e.startMarker = L.marker([p0.lat, p0.lon], { icon: trackStartIcon }).addTo(map)
        .bindPopup('<div class="std-popup"><div class="popup-hdr"><strong>' + esc(id) +
          '</strong> - First position seen</div>' +
          '<em>Where this browser started following it</em><br>' +
          fmtLocalTs(e.startTime) + '<br>' + fmtLatLon(p0.lat, p0.lon) +
          (e.startAlt != null ? '<br>Alt=' + Number(e.startAlt).toFixed(0) + ' m' : '') +
          '</div>', { closeButton: false });
    }

    /* remember the reception for the gateway popup's "last 4h" list */
    var gwName = d.gw || lastRxInfo.call || 'TTGO';
    var distM = lastRx ? haversine(lastRx[0], lastRx[1], lat, lon) : null;
    rxHistory[id] = {
      id: id, type: d.type || '', gw: gwName, ms: Date.now(),
      time: d.time, lat: lat, lon: lon, alt: d.alt != null ? Number(d.alt) : null,
      batt: d.batt != null ? Number(d.batt) : null,
      dist: distM, brg: lastRx ? bearing(lastRx[0], lastRx[1], lat, lon) : null,
      el: elevation(distM, d.alt, lastRxAlt)
    };
    if (opts.follow && d.tuned) { map.panTo([lat, lon]); }
  }

  function pruneTrack(e) {
    if (opts.retention > 0) {
      var cutoff = Date.now() - opts.retention * 60000;
      while (e.points.length > 1 && e.points[0].t < cutoff) { e.points.shift(); }
    }
    e.track.setLatLngs(e.points.map(function (p) { return [p.lat, p.lon]; }));
  }

  function focusSonde(id) {
    var e = sondes[id];
    if (!e) return;
    map.setView(e.marker.getLatLng(), Math.max(map.getZoom(), 11));
    e.marker.openPopup();
  }
  window.focusSonde = focusSonde;

  /* --------------------------------- receiver marker, OpenWXSDR 1.0.62 look */

  function gatewayPopupHtml(name) {
    var rx = lastRxInfo || {};
    var now = Date.now();
    var sondeCount = Object.keys(sondes).filter(function (id) {
      return sondes[id].source === 'ttgo' && now - sondes[id].lastSeen < SONDE_ACTIVE_MS;
    }).length;

    var recent = Object.keys(rxHistory)
      .map(function (id) { return rxHistory[id]; })
      .filter(function (h) { return now - h.ms < RX_HISTORY_MS; })
      .sort(function (a, b) { return b.ms - a.ms; })
      .slice(0, 8);

    var lines = recent.length ? recent.map(function (h) {
      var bits = [fmtUtcTime(h.time)];
      if (h.dist != null) bits.push((h.dist / 1000).toFixed(1) + ' km');
      if (h.el != null) bits.push('el ' + h.el.toFixed(1) + '&deg;');
      if (h.brg != null) bits.push(Math.round(h.brg) + '&deg; ' + compass(h.brg));
      if (h.alt != null) bits.push(Math.round(h.alt) + ' m');
      if (h.batt != null) bits.push(h.batt.toFixed(2) + ' V');
      /* one bold "TYPE SERIAL" line, one grey detail line - the type is
          omitted rather than shown as a dash when it is not decoded yet */
      var head = h.type ? esc(h.type) + ' ' + esc(h.id) : esc(h.id);
      /* from flash rather than from this session - the same reception, but
         worth marking so an old list does not look like live traffic */
      if (h.stored) head += ' <span class="gw-rx-stored">stored</span>';
      return '<div class="gw-rx"><span class="gw-rx-id">' + head + '</span>' +
             '<span class="gw-rx-line">' + bits.join(' &middot; ') + '</span></div>';
    }).join('') : '<div class="gw-none">Nothing received in the last 8 hours.</div>';

    return '<div class="gw-popup">' +
      '<div class="gw-hdr"><i class="fa fa-podcast"></i>Gateway: ' + esc(name) + '</div>' +
      '<div><span class="gw-key">Status:</span> <span class="' + (rxOnline ? 'gw-online">online' : 'gw-offline">offline') + '</span></div>' +
      '<div><span class="gw-key">Receiver:</span> <b>' + esc(rx.radio || 'SX1276/78 FSK') + '</b>' +
        (rx.antenna ? ' &nbsp;|&nbsp; <span class="gw-key">Antenna:</span> <b>' + esc(rx.antenna) + '</b>' : '') + '</div>' +
      '<div><span class="gw-key">Sondes:</span> <b>' + sondeCount + '</b> &nbsp;|&nbsp; ' +
        '<span class="gw-key">Frames:</span> <b>' + fmtNum(rx.frames) + '</b></div>' +
      '<div><span class="gw-key">HW:</span> <b>' + esc(rx.board || '-') + '</b></div>' +
      '<div><span class="gw-key">Version:</span> <b>' + esc(rx.sw || ((rx.name || '') + ' ' + (rx.version || ''))) + '</b></div>' +
      '<hr>' +
      '<div class="gw-sub"><i class="fa fa-clock-o"></i>Received (last 8h)</div>' +
      lines +
      '</div>';
  }

  function updateGatewayMarker(g) {
    if (!g || g.lat == null) return;
    lastRx = [Number(g.lat), Number(g.lon)];
    lastRxAlt = g.alt != null ? Number(g.alt) : null;
    var name = lastRxInfo.call || 'TTGO';
    var html = gatewayPopupHtml(name);
    if (gatewayMarkers[name]) {
      gatewayMarkers[name].setLatLng(lastRx).setPopupContent(html);
    } else {
      gatewayMarkers[name] = L.marker(lastRx, { icon: gatewayIcon }).addTo(map)
        .bindPopup(html, { maxWidth: 340 });
    }
  }

  /* ------------------------------------------------------------- sidebar */

  function sondeGatewaysHtml(id, source) {
    var names = [];
    Object.keys(gwRegistry).forEach(function (n) {
      if (gwRegistry[n].sondes[id]) names.push(n);
    });
    if (!names.length) names.push(source === 'mqtt' ? 'remote' : (lastRxInfo.call || 'TTGO'));
    return '<i class="fa fa-server"></i>' + names.map(function (n) {
      return '<span class="gw-name">' + esc(n) + '</span>';
    }).join(', ');
  }

  function renderSondeCards() {
    if (menuIsOpen()) { renderPending = true; return; }
    var now = Date.now();
    var list = [];
    Object.keys(sondes).forEach(function (id) {
      var e = sondes[id];
      var ageSec = Math.floor((now - e.lastSeen) / 1000);
      if (ageSec * 1000 > SONDE_RETENTION_MS) {
        /* Keep the track. A sonde going quiet is exactly when its path is worth
           looking at - the descent and the landing run - and an orphaned
           polyline costs nothing. It is dimmed and dashed so it reads as
           history, and goes away on the next page load like everything else.
           "Remove" in the tile menu still takes it off deliberately. */
        map.removeLayer(e.marker);
        if (e.track && !keptTracks[id]) {
          try { e.track.setStyle({ opacity: 0.85, weight: 2.5, dashArray: '6 5' }); } catch (x) {}
          keptTracks[id] = e.track;
          if (e.startMarker) keptStarts[id] = e.startMarker;
        } else if (e.startMarker) {
          try { map.removeLayer(e.startMarker); } catch (x) {}
        }
        delete sondes[id];
        return;
      }
      list.push({ id: id, d: e.data, age: ageSec, source: e.source });
    });
    list.sort(function (a, b) { return a.id.localeCompare(b.id); });

    var container = $('#sondesList');
    if (!list.length) {
      container.html('<div class="no-sondes"><i class="fa fa-search"></i><p>No active radiosondes received</p><small>Waiting for TTGO data&hellip;</small></div>');
      return;
    }
    container.html(list.map(function (s) {
      var d = s.d;
      var typeFull = d.type || '-';
      var color = sondeTypeColor(typeFull);
      var freq = d.freq != null ? Number(d.freq).toFixed(3) + ' MHz' : 'N/A';
      var climbIcon = climbIconFor(d.climb);
      var climb = fmtClimb(d.climb);
      var speed = fmtSpeed(d.speed);
      var alt = d.alt != null ? Math.round(Number(d.alt)) + ' m' : 'N/A';
      var frame = d.frame != null ? '#' + d.frame : '&ndash;';
      var activeClass = s.age < 120 ? ' active-decode' : '';
      return '<div class="sonde-card' + activeClass + '" onclick="focusSonde(\'' + esc(s.id) + '\')">' +
        '<div class="sonde-header">' +
          '<div><span class="sonde-serial">' + esc(s.id) + '</span><span class="sonde-meta">' + fmtLocalTs(d.time) + '</span></div>' +
          '<div style="display:flex;align-items:center">' +
            '<span class="sonde-type" style="background:' + color + '">' + esc(typeFull) + '</span>' +
            sondeMenuHtml(s.id, false) +
          '</div>' +
        '</div>' +
        '<div class="sonde-data">' +
          '<div class="data-item"><i class="fa fa-rss"></i><span class="data-value">' + freq + '</span></div>' +
          '<div class="data-item"><i class="fa ' + climbIcon + '"></i><span class="data-value">' + climb + '</span></div>' +
          '<div class="data-item"><i class="fa fa-tachometer"></i><span class="data-value">' + speed + '</span></div>' +
          '<div class="data-item"><i class="fa fa-map-marker"></i><span class="data-value">' + alt + '</span></div>' +
          '<div class="data-item"><i class="fa fa-hashtag"></i><span class="data-value">' + frame + '</span></div>' +
          '<div class="data-item"><i class="fa fa-clock-o"></i><span class="data-value">' + s.age + 's</span></div>' +
        '</div>' +
        '<div class="sonde-gateways">' + sondeGatewaysHtml(s.id, s.source) + '</div>' +
      '</div>';
    }).join(''));
  }

  /* Three-dot menu on a sonde tile. Removing is useful when the track
     retention is 0 (keep forever) and old sondes pile up in the list. */
  function sondeMenuHtml(id, stored) {
    var j = esc(id).replace(/'/g, "\\'");
    return '<span class="sonde-menu" onclick="event.stopPropagation()">' +
      '<i class="fa fa-ellipsis-v sonde-dots" onclick="toggleSondeMenu(this)"></i>' +
      '<span class="sonde-pop">' +
        '<a href="#" onclick="return sondeAction(\'' + (stored ? 'focusStored' : 'focus') + '\',\'' + j + '\')">' +
          '<i class="fa fa-crosshairs"></i> Centre on map</a>' +
        '<a href="#" onclick="return sondeAction(\'' + (stored ? 'forget' : 'remove') + '\',\'' + j + '\')">' +
          '<i class="fa fa-trash-o"></i> ' + (stored ? 'Forget' : 'Remove') + '</a>' +
      '</span></span>';
  }

  /* A menu lives inside the card HTML, so any re-render closes it. The lists
     are rebuilt once a second, which made the menu almost impossible to click.
     While one is open the list rebuilds are held back and run once on close. */
  var menuOpen = false, renderPending = false;
  function menuIsOpen() { return menuOpen; }

  window.toggleSondeMenu = function (el) {
    var pop = el.nextSibling;
    var wasOpen = pop.className.indexOf('open') >= 0;
    /* Do not flush a deferred rebuild here: it would replace the card HTML and
       leave us setting a class on a node that is no longer in the document. */
    closeSondeMenus(true);
    if (!wasOpen) { pop.className = 'sonde-pop open'; menuOpen = true; }
    return false;
  };
  function closeSondeMenus(keepPending) {
    var l = document.querySelectorAll('.sonde-pop.open');
    for (var i = 0; i < l.length; i++) l[i].className = 'sonde-pop';
    menuOpen = false;
    if (renderPending && !keepPending) { renderPending = false; renderSondeCards(); renderStored(); }
  }
  document.addEventListener('click', function (e) {
    if (!e.target || String(e.target.className).indexOf('sonde-dots') < 0) closeSondeMenus();
  });

  window.sondeAction = function (what, id) {
    closeSondeMenus();
    if (what === 'focus') { focusSonde(id); return false; }
    if (what === 'focusStored') { focusStored(id); return false; }
    if (what === 'remove') {
      var e = sondes[id];
      if (e) {
        try {
          map.removeLayer(e.marker); map.removeLayer(e.track);
          if (e.startMarker) map.removeLayer(e.startMarker);
        } catch (x) {}
        delete sondes[id];
      }
      if (keptTracks[id]) {
        try { map.removeLayer(keptTracks[id]); } catch (x) {}
        delete keptTracks[id];
      }
      if (keptStarts[id]) {
        try { map.removeLayer(keptStarts[id]); } catch (x) {}
        delete keptStarts[id];
      }
      delete rxHistory[id];
      refreshSidebar();
      return false;
    }
    if (what === 'forget') {
      if (storedTracks[id]) {
        try { map.removeLayer(storedTracks[id]); } catch (x) {}
        delete storedTracks[id];
      }
      /* also drop it from the receiver's persistent list */
      $.post('api/lastsondes', { del: id }).always(loadStored);
      return false;
    }
    return false;
  };

  /* ------------------------------------------------ recently received list */

  var storedSondes = [];
  var storedMarkers = {};     /* serial -> Leaflet marker for its last position */
  var storedTracks = {};      /* serial -> polyline of the tail kept in flash */
  var storedHtml = null;      /* last rendered list, to skip identical redraws */

  function loadStored() {
    $.getJSON('api/lastsondes')
      .done(function (j) {
        storedSondes = (j && j.sondes) || [];
        seedRxHistory(storedSondes);
        renderStored();
        var gw = lastRxInfo.call || 'TTGO';
        if (gatewayMarkers[gw]) gatewayMarkers[gw].setPopupContent(gatewayPopupHtml(gw));
      })
      .fail(function () { /* endpoint missing on an older firmware: ignore */ });
  }

  /* The gateway popup's "Received (last 8h)" list is built from receptions
     this page has seen, so after a reload it was empty until the next frame
     arrived - even though the receiver had a whole night of them in flash.
     Seed it from the stored sondes, and let a live reception overwrite the
     entry when one turns up. */
  function seedRxHistory(rows) {
    var now = Date.now();
    (rows || []).forEach(function (r) {
      if (!r.serial || !r.time) return;
      var ms = r.time * 1000;
      if (now - ms > RX_HISTORY_MS) return;
      var have = rxHistory[r.serial];
      if (have && have.ms >= ms) return;      /* live data is never older */
      var lat = r.lat != null ? Number(r.lat) : null;
      var lon = r.lon != null ? Number(r.lon) : null;
      var distM = (lastRx && lat != null) ? haversine(lastRx[0], lastRx[1], lat, lon) : null;
      rxHistory[r.serial] = {
        id: r.serial, type: (r.type || '').trim(), gw: lastRxInfo.call || 'TTGO',
        ms: ms, time: r.time, lat: lat, lon: lon,
        alt: r.alt != null ? Number(r.alt) : null, batt: null,
        dist: distM,
        brg: (lastRx && lat != null) ? bearing(lastRx[0], lastRx[1], lat, lon) : null,
        el: elevation(distM, r.alt, lastRxAlt),
        stored: true
      };
    });
  }

  /* The entries that are not currently live above, newest first. */
  function storedList() {
    return storedSondes
      .filter(function (s) { return s.serial && !sondes[s.serial]; })
      .sort(function (a, b) { return (b.time || 0) - (a.time || 0); });
  }

  /* The six values an active tile shows, in the same order, with the last
     position in place of the age. */
  function storedItemsHtml(s) {
    var freq = s.freq ? Number(s.freq).toFixed(3) + ' MHz' : 'N/A';
    var alt = s.alt != null ? Math.round(s.alt) + ' m' : 'N/A';
    var pos = (s.lat != null && s.lon != null)
      ? Number(s.lat).toFixed(4) + ', ' + Number(s.lon).toFixed(4) : 'N/A';
    return '<div class="data-item"><i class="fa fa-rss"></i><span class="data-value">' + freq + '</span></div>' +
      '<div class="data-item"><i class="fa ' + climbIconFor(s.climb) + '"></i><span class="data-value">' + fmtClimb(s.climb) + '</span></div>' +
      '<div class="data-item"><i class="fa fa-tachometer"></i><span class="data-value">' + fmtSpeed(s.speed) + '</span></div>' +
      '<div class="data-item"><i class="fa fa-map-marker"></i><span class="data-value">' + alt + '</span></div>' +
      '<div class="data-item"><i class="fa fa-hashtag"></i><span class="data-value">#' + (s.frames || 0) + '</span></div>' +
      '<div class="data-item wide"><i class="fa fa-crosshairs"></i><span class="data-value">' + pos + '</span></div>';
  }

  function renderStored() {
    if (menuIsOpen()) { renderPending = true; return; }
    var box = $('#storedList');
    var list = storedList();
    if (!list.length) { if (storedHtml !== '') { box.empty(); storedHtml = ''; } syncStoredMarkers(list); return; }
    var html = '<div class="hist-hdr"><i class="fa fa-history"></i>Recently received</div>' +
      list.map(function (s) {
        var color = sondeTypeColor(s.type || '-');
        return '<div class="sonde-card stored" onclick="focusStored(\'' + esc(s.serial) + '\')">' +
          '<div class="sonde-header">' +
            '<div><span class="sonde-serial">' + esc(s.serial) + '</span>' +
              '<span class="sonde-meta">' + fmtLocalTs(s.time) + '</span></div>' +
            '<div style="display:flex;align-items:center">' +
              '<span class="sonde-type" style="background:' + color + '">' + esc(s.type || '-') + '</span>' +
              sondeMenuHtml(s.serial, true) +
            '</div>' +
          '</div>' +
          '<div class="sonde-data">' + storedItemsHtml(s) + '</div>' +
        '</div>';
      }).join('');
    /* Rewriting identical HTML would tear down an open three-dot menu for
       nothing, and this list only changes once a minute. */
    if (html !== storedHtml) { box.html(html); storedHtml = html; }
    syncStoredMarkers(list);
  }

  /* Popup for the marker: the same values as the tile, plus range and bearing
     from the receiver when its position is known. */
  function storedPopupHtml(s) {
    var lat = Number(s.lat), lon = Number(s.lon);
    var dist = '';
    if (lastRx && isFinite(lat)) {
      var m = haversine(lastRx[0], lastRx[1], lat, lon);
      dist = '<br>Distance: ' + fmtDist(m) + ' @ ' + Math.round(bearing(lastRx[0], lastRx[1], lat, lon)) + '&deg;';
    }
    return '<div class="std-popup">' +
      '<div class="popup-hdr"><strong>' + esc(s.serial) + '</strong> - ' +
        (s.freq ? Number(s.freq).toFixed(3) + ' MHz - ' : '') + esc(s.type || '-') + '</div>' +
      '<em>Last known position</em><br>' +
      fmtLocalTs(s.time) + '<br>' + fmtLatLon(lat, lon) + '<br>' +
      'Alt=' + (s.alt != null ? Math.round(s.alt) : '-') + ' m | ' +
      fmtClimb(s.climb) + ' | ' + fmtSpeed(s.speed) +
      '<br>Frames: ' + (s.frames || 0) + dist +
      '</div>';
  }

  /* One marker per entry in the list; anything no longer listed (gone live
     again, forgotten, or aged out) loses its marker. */
  function syncStoredMarkers(list) {
    var keep = {};
    list.forEach(function (s) {
      var lat = Number(s.lat), lon = Number(s.lon);
      if (!isFinite(lat) || !isFinite(lon) || (lat === 0 && lon === 0)) return;
      keep[s.serial] = 1;
      var m = storedMarkers[s.serial];
      if (!m) {
        m = storedMarkers[s.serial] = L.marker([lat, lon], { icon: storedIcon, zIndexOffset: -200 }).addTo(map);
        m.bindPopup(storedPopupHtml(s), { closeButton: false });
        m._sig = '';
      }
      var sig = lat + ',' + lon + ',' + s.time + ',' + s.frames;
      if (m._sig !== sig) {
        m.setLatLng([lat, lon]);
        m.setPopupContent(storedPopupHtml(s));
        m._sig = sig;
      }
      syncStoredTrack(s, lat, lon);
    });
    Object.keys(storedMarkers).forEach(function (ser) {
      if (keep[ser]) return;
      try { map.removeLayer(storedMarkers[ser]); } catch (x) {}
      delete storedMarkers[ser];
    });
    Object.keys(storedTracks).forEach(function (ser) {
      if (keep[ser]) return;
      try { map.removeLayer(storedTracks[ser]); } catch (x) {}
      delete storedTracks[ser];
    });
  }

  /* The receiver stores the whole flight, sampled by phase - one point a
     minute on the way up, one a second in the last 250 m. That is a few
     hundred points per sonde, so it is fetched from /api/track once per
     serial (and again only when the point count changes) rather than being
     carried in every poll. Drawn like an inactive live track: dimmed and
     dashed, with the last position appended so the line reaches the marker. */
  var trackCache = {};      /* serial -> {points: n, pts: [[lat,lon,alt,t],...]} */
  var trackPending = {};

  function syncStoredTrack(s, lat, lon) {
    var have = trackCache[s.serial];
    if (!have || have.points !== (s.points || 0)) {
      fetchStoredTrack(s, lat, lon);
      if (!have) return;
    }
    /* Leaflet takes [lat,lon] or [lat,lon,alt]; a four-element point (the
       stored ones carry a timestamp too) makes L.latLng return null and the
       whole polyline throws on projection. */
    /* Points carry a unix time; draw them in that order whatever order the
       file happened to be read in. */
    var src = have.pts.slice().sort(function (a, b) { return (a[3] || 0) - (b[3] || 0); });
    var pts = src.map(function (p) { return [p[0], p[1]]; });
    var last = src.length ? src[src.length - 1] : null;
    /* The entry's own last position closes the track, but only if it really
       is newer than the last sampled point - appending an older one draws a
       leg back to where the sonde had already been. */
    var lastT = last ? (last[3] || 0) : 0;
    if (!last || ((s.time || 0) >= lastT && (last[0] !== lat || last[1] !== lon)))
      pts.push([lat, lon]);
    if (pts.length < 2) return;
    /* A sonde that went quiet leaves its live polyline behind as history, and
       the receiver's stored track for the same serial is about to be drawn on
       top of it. Two lines for one flight is what made V0921313 look like it
       carried on past its last known position and then jumped back: the kept
       line came from another gateway over MQTT and ran further along the
       flight than anything this receiver heard. Keep one - the receiver's own
       - so the drawn path and the "last known position" marker always agree. */
    if (keptTracks[s.serial]) {
      try { map.removeLayer(keptTracks[s.serial]); } catch (x) {}
      delete keptTracks[s.serial];
    }
    if (keptStarts[s.serial]) {
      try { map.removeLayer(keptStarts[s.serial]); } catch (x) {}
      delete keptStarts[s.serial];
    }

    var sig = pts.length + ':' + s.time;
    var t = storedTracks[s.serial];
    if (!t) {
      t = storedTracks[s.serial] = L.polyline(pts, {
        color: sondeTypeColor(s.type || '-'), weight: 2.5,
        opacity: 0.85, dashArray: '6 5'
      }).addTo(map);
      t._sig = sig;
      return;
    }
    if (t._sig !== sig) { t.setLatLngs(pts); t._sig = sig; }
  }

  /* "lat,lon,alt,unixtime" per line. Parsed here rather than server-side
     because the receiver can stream the file for free but cannot build the
     JSON without a buffer it does not have. */
  function parseTrackCsv(text) {
    var out = [];
    (text || '').split('\n').forEach(function (line) {
      if (!line) return;
      var f = line.split(',');
      var la = parseFloat(f[0]), lo = parseFloat(f[1]);
      if (!isFinite(la) || !isFinite(lo) || (la === 0 && lo === 0)) return;
      out.push([la, lo, parseFloat(f[2]), parseInt(f[3], 10)]);
    });
    return out;
  }

  function fetchStoredTrack(s, lat, lon, cb) {
    var ser = s.serial;
    if (trackPending[ser]) return;
    trackPending[ser] = 1;
    $.ajax({ url: 'api/track?ser=' + encodeURIComponent(ser), dataType: 'text' })
      .done(function (txt) {
        trackCache[ser] = { points: s.points || 0, pts: parseTrackCsv(txt) };
        if (cb) cb(trackCache[ser].pts);
        else if (lat != null) syncStoredTrack(s, lat, lon);
      })
      .fail(function () { if (cb) cb([]); })
      .always(function () { delete trackPending[ser]; });
  }

  window.focusStored = function (ser) {
    for (var i = 0; i < storedSondes.length; i++) {
      var s = storedSondes[i];
      if (s.serial === ser && s.lat != null && s.lon != null) {
        map.setView([Number(s.lat), Number(s.lon)], Math.max(map.getZoom(), 11));
        var m = storedMarkers[ser];
        if (m) m.openPopup();
        return;
      }
    }
  };

  loadStored();
  setInterval(loadStored, 60000);


  /* One System Health row driven by a -1/0/1 state from live.json. */
  function healthRow(key, state, upText, downText, detail) {
    if (state == null || state < 0) { $('#health-' + key + '-row').hide(); return; }
    $('#health-' + key + '-row').show();
    $('#health-' + key).text(detail || (state ? upText : downText));
    $('#dot-' + key).attr('class',
      'status-indicator ' + (state ? 'status-healthy' : 'status-error'));
  }

  function activeSondeIds() {
    var now = Date.now();
    return Object.keys(sondes).filter(function (id) { return now - sondes[id].lastSeen < SONDE_ACTIVE_MS; });
  }

  /* ------------------------------------------------- statistics tiles */

  /* Which metric each switchable tile shows. Kept per browser, because it is
     a preference about this screen, not about the receiver. */
  var TILE_KEY = 'owx_livemap_tiles';
  var tileMetric = { sondes: 'active', frames: 'total' };
  try {
    var tm = JSON.parse(localStorage.getItem(TILE_KEY) || '{}');
    if (tm.sondes) tileMetric.sondes = tm.sondes;
    if (tm.frames) tileMetric.frames = tm.frames;
  } catch (e) { }

  /* Frames since 00:00 UTC, counted by the receiver: a page opened at noon
     cannot know what arrived before it was opened, and a browser-side
     baseline would read 0 for the rest of the day. Older firmware does not
     send it, and there the tile falls back to the total. */
  function todaysFrames() {
    return lastRxInfo.today != null ? lastRxInfo.today : null;
  }

  /* Every serial the map knows about: live now, gone quiet, or only in the
     receiver's flash. */
  function totalSondeCount() {
    var seen = {};
    Object.keys(sondes).forEach(function (id) { seen[id] = 1; });
    storedSondes.forEach(function (s) { if (s.serial) seen[s.serial] = 1; });
    return Object.keys(seen).length;
  }

  function renderSystemStats() {
    var ids = activeSondeIds();

    if (tileMetric.sondes === 'total') {
      $('#stat-active-sondes').text(totalSondeCount());
      $('#stat-sondes-label').text('Total Sondes');
    } else {
      $('#stat-active-sondes').text(ids.length);
      $('#stat-sondes-label').text('Active Sondes');
    }

    if (tileMetric.frames === 'today') {
      var td = todaysFrames();
      $('#stat-total-frames').text(td == null ? fmtNum(lastRxInfo.frames) : fmtNum(td));
      $('#stat-frames-label').text(td == null ? 'Total Frames' : "Today's Frames")
        .attr('title', td == null ? '' : 'Since 00:00 UTC');
    } else {
      $('#stat-total-frames').text(fmtNum(lastRxInfo.frames));
      $('#stat-frames-label').text('Total Frames').attr('title', 'Since the last reboot');
    }

    var freqs = {};
    ids.forEach(function (id) {
      var f = sondes[id].data.freq;
      if (f != null) freqs[Number(f).toFixed(3)] = true;
    });
    var list = Object.keys(freqs).sort();
    $('#stat-frequencies').html(list.length ? list.map(function (f) { return f + ' MHz'; }).join('<br>') : '&ndash;');

    /* CPU is measured on the receiver from the idle tasks of both cores;
       memory is the heap, which is what actually runs out on an ESP32. */
    var cpu = lastRxInfo.cpu, heap = lastRxInfo.heap, hsize = lastRxInfo.heapsize;
    var parts = [];
    parts.push('CPU: ' + (cpu != null && cpu >= 0 ? cpu + '%' : '&ndash;'));
    if (hsize) parts.push('RAM: ' + Math.round(100 - heap * 100 / hsize) + '%');
    else if (heap != null) parts.push('Heap: ' + Math.round(heap / 1024) + ' kB');
    $('#stat-load').html(parts.join('<br>'));
  }

  /* --- the three-dot pickers on the two switchable tiles --- */
  function closeTilePops() { $('.tile-pop').removeClass('open'); }
  function paintTilePops() {
    $('.tile-pop a').each(function () {
      var a = $(this);
      a.toggleClass('sel', tileMetric[a.data('tile')] === a.data('metric'));
    });
  }
  $(document).on('click', '.tile-dots', function (e) {
    e.stopPropagation();
    var pop = $('#tilepop-' + $(this).data('tile'));
    var wasOpen = pop.hasClass('open');
    closeTilePops();
    if (!wasOpen) { paintTilePops(); pop.addClass('open'); }
  });
  $(document).on('click', '.tile-pop a', function (e) {
    e.preventDefault();
    tileMetric[$(this).data('tile')] = $(this).data('metric');
    try { localStorage.setItem(TILE_KEY, JSON.stringify(tileMetric)); } catch (x) { }
    closeTilePops();
    renderSystemStats();
    return false;
  });
  $(document).on('click', function () { closeTilePops(); });

  function renderHealth() {
    var now = Date.now();
    $('#health-rx').text(rxOnline ? 'Connected' : 'Offline')
      .css('color', rxOnline ? '#28a745' : '#dc3545');
    $('#dot-rx').attr('class', 'status-indicator ' + (rxOnline ? 'status-healthy' : 'status-error'));

    var activeGw = Object.keys(gwRegistry).filter(function (n) { return now - gwRegistry[n].lastMs < GW_ACTIVE_MS; }).length;
    $('#health-gateways').text(activeGw);
    $('#dot-gateways').attr('class', 'status-indicator ' + (activeGw > 0 ? 'status-healthy' : 'status-error'));

    /* MQTT and SondeHub: the row only appears when the feature is built in and
       switched on. rx.mqtt / rx.shub are -1 (off), 0 (configured, not up),
       1 (up). */
    healthRow('mqtt', lastRxInfo.mqtt, 'connected', 'not connected');
    healthRow('shub', lastRxInfo.shub, 'active', 'offline', lastRxInfo.shubinfo);

    if (!lastFrameMs) {
      $('#health-lastframe').text('Never');
      $('#dot-lastframe').attr('class', 'status-indicator status-error');
    } else {
      var age = Math.floor((now - lastFrameMs) / 1000);
      $('#health-lastframe').text(age <= 1 ? 'just now' : age + 's ago');
      $('#dot-lastframe').attr('class', 'status-indicator ' + (age < 60 ? 'status-healthy' : (age < 180 ? 'status-warning' : 'status-error')));
    }
  }

  function renderGwDevices() {
    var now = Date.now();
    var names = Object.keys(gwRegistry).sort();
    var tb = $('#gwDevicesBody');
    if (!names.length) {
      tb.html('<tr><td colspan="6" style="padding:15px;text-align:center;color:#adb5bd;">No gateways yet&hellip;</td></tr>');
      return;
    }
    tb.html(names.map(function (n) {
      var g = gwRegistry[n];
      var ageMs = now - g.lastMs;
      var dotClass = ageMs < 60000 ? 'status-healthy' : (ageMs < GW_ACTIVE_MS ? 'status-warning' : 'status-error');
      var statusTxt = ageMs < 60000 ? 'Online' : (ageMs < GW_ACTIVE_MS ? 'Idle' : 'Offline');
      var ageTxt = ageMs < 2000 ? '0s' : Math.floor(ageMs / 1000) + 's';
      var sondeCount = gwActiveSondeCount(g);
      var rowClass = sondeCount > 0 && ageMs < 60000 ? ' class="gw-decoding"' : '';
      return '<tr' + rowClass + '>' +
        '<td style="text-align:center;"><span class="status-indicator ' + dotClass + '"></span></td>' +
        '<td><span class="gw-dev-name">' + esc(n) + '</span></td>' +
        '<td>' + sondeCount + '</td>' +
        '<td class="mono">' + fmtNum(g.frames) + '</td>' +
        '<td>' + statusTxt + '</td>' +
        '<td class="mono">' + ageTxt + '</td></tr>';
    }).join(''));
  }

  /* The tune dialog offers these as one-click shortcuts. */
  var lastScanList = [];

  function renderScanTable(sondeList) {
    lastScanList = sondeList || [];
    var tb = $('#scanTable tbody').empty();
    if (!sondeList || !sondeList.length) {
      tb.append('<tr><td colspan="9" class="text-muted text-center">No data yet.</td></tr>');
      return;
    }
    sondeList.forEach(function (s) {
      var res = (s.res != null && s.res < RES_TEXT.length) ? s.res : 3;
      /* light green while a sonde is decoding, light blue on the tuned channel */
      var cls = (s.state === 1 ? 'scan-decoding' : (s.tuned ? 'scan-tuned' : ''));
      if (s.tuned) cls += ' scan-bold';
      tb.append('<tr' + (cls ? ' class="' + cls + '"' : '') + '>' +
        '<td>' + (s.ch + 1) + '</td>' +
        '<td>' + Number(s.freq).toFixed(3) + '</td>' +
        '<td>' + esc(s.type) + '</td>' +
        '<td>' + esc(s.launchsite || '-') + '</td>' +
        '<td>' + esc(s.id || '-') + '</td>' +
        '<td>' + (s.alt != null ? Number(s.alt).toFixed(0) + ' m' : '-') + '</td>' +
        '<td>' + (s.rssi != null ? (s.rssi / -2).toFixed(0) + ' dBm' : '-') + '</td>' +
        '<td>' + (s.since != null ? fmtDuration(s.since) : '-') + '</td>' +
        '<td><span class="label ' + (s.state === 1 ? 'label-success' : s.state === 0 ? 'label-warning' : 'label-default') + '">' +
        (s.state === 1 ? 'RX' : s.state === 0 ? 'no signal' : 'idle') + '</span> ' +
        '<span class="label ' + RES_LABEL[res] + '">' + RES_TEXT[res] + '</span></td></tr>');
    });
  }

  function renderReceiverModal(j) {
    var rx = j.rx || {};
    $('#rx-state').removeClass('label-default label-danger label-success').addClass('label-success').text('online');
    $('#rx-call').text(rx.call || '-');
    $('#rx-fw').text((rx.name || '-') + ' ' + (rx.version || ''));
    $('#rx-fs').text(rx.fs || '-');
    $('#rx-board').text(rx.board || '-');
    $('#rx-uptime').text(rx.uptime != null ? fmtDuration(rx.uptime) : '-');
    $('#rx-heap').text(rx.heap != null ? (rx.heap / 1024).toFixed(1) + ' kB' : '-');
    $('#rx-ip').text((rx.ip || '-') + (rx.ap ? ' (AP)' : ''));
    $('#rx-wifirssi').text(rx.wifirssi != null ? rx.wifirssi + ' dBm' : '-');
    $('#rx-eph').text(rx.eph || '-');
    /* Callsign and the short version the map popup uses ("2.46"), not the
       build identifier - "DL2MF-7 - v2.46". */
    var shortVer = String(rx.sw || '').replace(/^\S+\s+/, '');
    if (rx.call || shortVer) {
      $('#nav-version').text((rx.call || '') + (shortVer ? ' \u2013 v' + shortVer : ''));
    }

    var cur = j.sonde || {};
    $('#cur-ch').text(rx.current != null ? rx.current + 1 : '-');
    $('#cur-freq').text(cur.freq != null ? Number(cur.freq).toFixed(3) + ' MHz' : '-');
    $('#cur-type').text(cur.type || '-');
    $('#cur-site').text(cur.launchsite || '-');
    $('#cur-id').text(cur.id || '-');
    $('#cur-rssi').text(cur.rssi != null ? (cur.rssi / -2).toFixed(0) + ' dBm' : '-');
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
      } else { $('#gps-dist,#gps-bear').text('-'); }
    } else {
      $('#gps-src').text('none');
      $('#gps-lat,#gps-lon,#gps-alt,#gps-sat,#gps-hdop,#gps-dist,#gps-bear').text('-');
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

  var failCount = 0, firstFix = true, lastFrameCount = null;
  /* One live.json request at a time, and fewer after errors. Overlapping
     polls on a slow link piled up replies on the TTGO until its heap ran out
     and the web server aborted. A 503 means "busy, ask again later". */
  var pollBusy = false, pollSkip = 0;

  function poll() {
    if (pollBusy) return;
    if (pollSkip > 0) { pollSkip--; return; }
    pollBusy = true;
    $.ajax({ url: 'live.json', dataType: 'json', cache: false, timeout: 4000 })
      .always(function () { pollBusy = false; })
      .done(function (j) {
        failCount = 0;
        rxOnline = true;
        wifiBlink();
        setBadge('TTGO connected', 'label-success');
        lastRxInfo = j.rx || {};

        if (lastRxInfo.frames != null && lastRxInfo.frames !== lastFrameCount) {
          if (lastFrameCount !== null) lastFrameMs = Date.now();
          lastFrameCount = lastRxInfo.frames;
        }

        renderReceiverModal(j);
        if (j.gps && j.gps.lat != null) { updateGatewayMarker(j.gps); }
        renderScanTable(j.sondes);

        var list = j.sondes || [];
        var gwName = lastRxInfo.call || 'TTGO';
        var g = touchGateway(gwName, { source: 'ttgo', frames: lastRxInfo.frames });
        list.forEach(function (s) {
          if (!s.id || s.lat == null) return;
          if (s.freq != null) { s.freq = Number(s.freq); }
          upsertSonde(s.id, s, 'ttgo');
          if (g) g.sondes[s.id] = Date.now();
        });
        if (!list.length && j.sonde && j.sonde.id && j.sonde.lat != null) {
          var d = j.sonde; d.tuned = 1;
          upsertSonde(d.id, d, 'ttgo');
          if (g) g.sondes[d.id] = Date.now();
        }
        if (firstFix && lastRx) { map.setView(lastRx, 9); homeView = lastRx; firstFix = false; }
        refreshSidebar();
      })
      .fail(function (xhr, textStatus) {
        pollSkip = Math.min(failCount + 1, 5);
        if (xhr && xhr.status === 503) return;   /* busy, not offline */
        if (++failCount > 2) {
          rxOnline = false;
          /* separate a broken document from a dead link: a parsererror means the
             TTGO answered but live.json was not valid JSON */
          if (textStatus === 'parsererror') {
            setBadge('live.json invalid', 'label-warning');
            console.error('live.json did not parse:', xhr && xhr.responseText ? xhr.responseText.slice(0, 400) : '(empty)');
          } else {
            setBadge('TTGO unreachable', 'label-danger');
          }
          $('#rx-state').removeClass('label-success').addClass('label-danger').text('offline');
          renderHealth();
        }
      });
  }

  function refreshSidebar() {
    renderSondeCards();
    renderStored();
    renderSystemStats();
    renderHealth();
    renderGwDevices();
    var name = lastRxInfo.call || 'TTGO';
    if (gatewayMarkers[name]) gatewayMarkers[name].setPopupContent(gatewayPopupHtml(name));
  }

  setInterval(poll, 1000);
  /* poll() refreshes the sidebar itself on every successful reply, so the
     separate one second timer only duplicated the work. The ages still tick
     because a poll arrives every second. */
  poll();

  /* ------------------------------------------------------------ MQTT (opt) */

  var mqttClient = null;

  /* Family a subtype belongs to, e.g. DFM17 -> DFM, RS41-SGP -> RS41. */
  function typeFromSubtype(st) {
    if (!st) return undefined;
    st = String(st).toUpperCase();
    if (st.indexOf('DFM') === 0 || st.indexOf('DF') === 0) return 'DFM';
    if (st.indexOf('RS41') === 0) return 'RS41';
    if (st.indexOf('RS92') === 0) return 'RS92';
    if (st.indexOf('M10') === 0) return 'M10';
    if (st.indexOf('M20') === 0) return 'M20';
    if (st.indexOf('PS15') === 0) return 'DFM';
    if (st.indexOf('MRZ') === 0 || st.indexOf('MP3H') === 0) return 'MP3H';
    if (st.indexOf('IMET') === 0 || st.indexOf('IMT') === 0) return 'iMet';
    return undefined;
  }

  function normalizePayload(d) {
    if (d.id === undefined) { d.id = d.ser || d.serial || d.sondeid || d.name; }
    /* Older gateways publish only "subtype"; derive the family from it so the
       sonde still gets a type badge instead of a grey dash. */
    if (!d.type) { d.type = typeFromSubtype(d.subtype); }
    if (d.climb === undefined && d.vs !== undefined) { d.climb = d.vs; }
    if (d.speed === undefined && d.hs !== undefined) { d.speed = d.hs; }
    if (d.time === undefined) { d.time = Math.floor(Date.now() / 1000); }
    if (d.freq !== undefined) { d.freq = Number(d.freq); }
    if (d.alt !== undefined) { d.alt = Number(d.alt); }
    return d;
  }

  function setMqttHealth(text, cls) {
    $('#health-mqtt-row').show();
    $('#health-mqtt').text(text).css('color', cls === 'status-healthy' ? '#28a745' : (cls === 'status-warning' ? '#ffc107' : '#dc3545'));
    $('#dot-mqtt').attr('class', 'status-indicator ' + cls);
  }

  function startMqtt() {
    if (!opts.mqtt || !opts.mqttUrl) return;
    setMqttHealth('Connecting', 'status-warning');
    if (typeof mqtt === 'undefined') {
      var sc = document.createElement('script');
      sc.src = 'https://unpkg.com/mqtt/dist/mqtt.min.js';
      sc.onload = startMqtt;
      sc.onerror = function () { setMqttHealth('Library blocked', 'status-error'); };
      document.head.appendChild(sc);
      return;
    }
    try {
      mqttClient = mqtt.connect(opts.mqttUrl, {
        connectTimeout: 8000, reconnectPeriod: 10000,
        clientId: 'owxttgo_' + Math.random().toString(16).substr(2, 8), clean: true, keepalive: 60
      });
      mqttClient.on('connect', function () {
        setMqttHealth('Connected', 'status-healthy');
        opts.mqttTopics.split(',').forEach(function (t) {
          t = t.trim();
          if (t) mqttClient.subscribe(t);
        });
      });
      mqttClient.on('reconnect', function () { setMqttHealth('Reconnecting', 'status-warning'); });
      mqttClient.on('close', function () { setMqttHealth('Disconnected', 'status-error'); });
      mqttClient.on('error', function () { setMqttHealth('Error', 'status-error'); });
      mqttClient.on('message', function (topic, msg) {
        wifiBlink();
        var d;
        try { d = JSON.parse(msg.toString()); } catch (e) { return; }
        d = normalizePayload(d);
        if (!d.id || d.lat == null) return;
        touchGateway(d.gw || d.user || 'remote', { source: 'mqtt', sondeId: d.id });
        if (sondes[d.id] && sondes[d.id].source === 'ttgo') return;  /* local data wins */
        upsertSonde(d.id, d, 'mqtt');
      });
    } catch (e) { setMqttHealth('Error', 'status-error'); }
  }
  function stopMqtt() {
    if (mqttClient) {
      try { mqttClient.end(true); } catch (e) {}
      mqttClient = null;
    }
    $('#health-mqtt-row').hide();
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

  /* --------------------------------------------------- header dropdowns */
  function closeMenus(except) {
    $('.owx-dd').each(function () { if (this !== except) $(this).removeClass('open'); });
  }
  $('#nav-menu, #nav-system').on('click', function (e) {
    e.stopPropagation();
    var dd = $(this).parent();
    var wasOpen = dd.hasClass('open');
    closeMenus();
    if (!wasOpen) dd.addClass('open');
  });
  /* Bound on the anchors themselves, not delegated: the item handlers below
     return false, which stops propagation before a delegated handler on the
     menu would ever see the click - and the menu would stay open. */
  $('.owx-dd-menu a').on('click', function () { closeMenus(); });
  $(document).on('click', function () { closeMenus(); });

  $('#mi-receiver').on('click', function () { $('#receiverStatusModal').modal('show'); return false; });
  $('#mi-channels').on('click', function () { $('#scanListModal').modal('show'); return false; });
  $('#mi-settings').on('click', function () { loadSettingsForm(); $('#settingsModal').modal('show'); return false; });
  $('#mi-config').on('click', function () {
    /* ?embed=1: the config page then renders only the tabs and the form, and
       its Close asks us to hide the modal rather than navigating this page to
       index.html - which is what its standalone Close does. */
    $('#configFrame').attr('src', 'config.html?embed=1');
    $('#configModal').modal('show');
    return false;
  });
  $('#configModal').on('hidden.bs.modal', function () { $('#configFrame').attr('src', ''); });
  window.addEventListener('message', function (e) {
    if (e.data === 'owx-cfg-close') $('#configModal').modal('hide');
  });

  /* Start Scanning: release any manual pin, then the same action as a double
     keypress on button 1. */
  $('#mi-scan').on('click', function () {
    $.getJSON('api/rxcontrol?do=scan')
      .done(function () { flashBadge('Scanner restarted'); })
      .fail(function () { flashBadge('Receiver did not answer'); });
    return false;
  });

  /* A short toast over the map. The status badge is rewritten by the live
     poll every second, so it cannot carry a message. */
  function flashBadge(text) {
    var t = $('#owx-toast');
    if (!t.length) {
      t = $('<div id="owx-toast"></div>').appendTo('.map-pane');
    }
    t.text(text).stop(true, true).fadeIn(120).delay(2200).fadeOut(400);
  }

  /* ------------------------------------------------- Enter Frequency */
  $('#mi-freq').on('click', function () {
    refreshTuneState();
    /* Offer the channels the receiver already knows, so the common case is
       one click rather than typing a frequency. */
    var seen = {}, html = '';
    (lastScanList || []).forEach(function (c) {
      if (!c.freq || seen[c.freq]) return;
      seen[c.freq] = 1;
      html += '<button type="button" class="btn btn-default btn-xs tune-quick" data-f="' +
        Number(c.freq).toFixed(3) + '" data-t="' + esc((c.type || '').trim()) +
        '" style="margin:0 4px 4px 0;">' + Number(c.freq).toFixed(3) + '</button>';
    });
    $('#tune-quick').html(html);
    $('#tuneModal').modal('show');
    return false;
  });
  $('#tune-quick').on('click', '.tune-quick', function () {
    $('#tune-freq').val($(this).data('f'));
    var t = String($(this).data('t') || '').trim();
    if (t) $('#tune-type').val(t);
  });
  function refreshTuneState() {
    $.getJSON('api/tune').done(function (j) {
      $('#tune-state').html(j && j.pinned
        ? '<i class="fa fa-lock" style="color:#d9534f"></i> Held on <b>' +
          Number(j.freq).toFixed(3) + ' MHz</b> (' + esc(String(j.type).trim()) + ')'
        : '<i class="fa fa-refresh"></i> Scanning the channel list.');
    }).fail(function () { $('#tune-state').text(''); });
  }
  $('#tune-apply').on('click', function () {
    var f = parseFloat($('#tune-freq').val());
    if (!isFinite(f) || f < 400 || f > 406) {
      $('#tune-msg').text('Enter a frequency between 400 and 406 MHz.');
      return;
    }
    $('#tune-msg').text('Tuning\u2026');
    $.getJSON('api/tune?f=' + f.toFixed(3) + '&type=' + encodeURIComponent($('#tune-type').val()))
      .done(function (j) {
        $('#tune-msg').text(j && j.ok ? 'Tuned.' : ((j && j.error) || 'Rejected.'));
        setTimeout(refreshTuneState, 1200);
      })
      .fail(function () { $('#tune-msg').text('Receiver did not answer.'); });
  });
  $('#tune-release').on('click', function () {
    $.getJSON('api/tune?release=1').always(function () {
      $('#tune-msg').text('Released.');
      setTimeout(refreshTuneState, 1200);
    });
  });

  /* ------------------------------------------------------- Spectrum */
  $('#mi-spectrum').on('click', function () {
    $('#spectrumModal').modal('show');
    loadSpectrum(0);
    return false;
  });
  $('#spec-rescan').on('click', function () {
    $('#spec-msg').text('Sweeping\u2026');
    loadSpectrum(1);
    /* The sweep runs on the main loop, so the fresh result only shows up on
       the next poll. */
    setTimeout(function () { loadSpectrum(0); }, 3000);
  });
  $('#spectrumModal').on('shown.bs.modal', function () { drawSpectrum(lastSpectrum); });

  var lastSpectrum = null;
  function loadSpectrum(rescan) {
    $.getJSON('api/spectrum' + (rescan ? '?scan=1' : ''))
      .done(function (j) {
        lastSpectrum = j;
        $('#spec-msg').text('');
        $('#spec-age').text(j && j.age_s >= 0 ? 'swept ' + j.age_s + ' s ago' : 'no sweep yet');
        drawSpectrum(j);
      })
      .fail(function () { $('#spec-msg').text('Receiver did not answer.'); });
  }

  /* Plain canvas rather than a charting library: this page is served from the
     TTGO's own flash and every kB of SPIFFS counts. */
  function drawSpectrum(j) {
    var cv = document.getElementById('specCanvas');
    if (!cv) return;
    var ratio = window.devicePixelRatio || 1;
    var w = cv.clientWidth || 900, h = cv.clientHeight || 340;
    cv.width = w * ratio; cv.height = h * ratio;
    var g = cv.getContext('2d');
    g.setTransform(ratio, 0, 0, ratio, 0, 0);
    g.clearRect(0, 0, w, h);
    g.fillStyle = '#0e1621'; g.fillRect(0, 0, w, h);
    if (!j || !j.power_db || !j.power_db.length) {
      g.fillStyle = '#8a94a2'; g.font = '13px sans-serif'; g.textAlign = 'center';
      g.fillText('No sweep taken yet - press "New sweep".', w / 2, h / 2);
      return;
    }
    var pow = j.power_db, frq = j.freqs_mhz || [];
    var L = 46, R = 12, T = 12, B = 26;
    var pw = w - L - R, ph = h - T - B;
    var lo = Math.min.apply(null, pow), hi = Math.max.apply(null, pow);
    if (hi - lo < 6) { hi = lo + 6; }
    lo -= 2; hi += 2;
    var x = function (i) { return L + (pow.length < 2 ? 0 : i * pw / (pow.length - 1)); };
    var y = function (v) { return T + ph - (v - lo) * ph / (hi - lo); };

    g.strokeStyle = '#1d2a3a'; g.lineWidth = 1;
    g.fillStyle = '#8a94a2'; g.font = '11px sans-serif';
    g.textAlign = 'right'; g.textBaseline = 'middle';
    for (var k = 0; k <= 4; k++) {
      var v = lo + (hi - lo) * k / 4, yy = Math.round(y(v)) + 0.5;
      g.beginPath(); g.moveTo(L, yy); g.lineTo(w - R, yy); g.stroke();
      g.fillText(v.toFixed(0), L - 6, yy);
    }
    g.textAlign = 'center'; g.textBaseline = 'top';
    for (var k2 = 0; k2 <= 5 && frq.length; k2++) {
      var idx = Math.round((pow.length - 1) * k2 / 5);
      g.fillText(Number(frq[idx]).toFixed(2), x(idx), h - B + 6);
    }

    function hline(val, color) {
      if (val == null || !isFinite(val)) return;
      g.save(); g.strokeStyle = color; g.setLineDash([5, 4]);
      var yy = Math.round(y(val)) + 0.5;
      g.beginPath(); g.moveTo(L, yy); g.lineTo(w - R, yy); g.stroke(); g.restore();
    }
    /* The SX1278 scanner uses one number for both: config.noisefloor is the
       level a bin has to beat to count as a signal. */
    hline(j.noise_floor, '#d9b451');

    g.strokeStyle = '#4da3ff'; g.lineWidth = 1.2;
    g.beginPath();
    for (var i = 0; i < pow.length; i++) {
      if (i === 0) g.moveTo(x(i), y(pow[i])); else g.lineTo(x(i), y(pow[i]));
    }
    g.stroke();

    (j.signals || []).forEach(function (sig) {
      var f = Number(sig.frequency_mhz != null ? sig.frequency_mhz : sig.freq);
      if (!isFinite(f) || !frq.length) return;
      var best = 0, bd = 1e9;
      for (var i = 0; i < frq.length; i++) {
        var d = Math.abs(frq[i] - f);
        if (d < bd) { bd = d; best = i; }
      }
      var px = x(best), py = y(pow[best]);
      g.fillStyle = '#7ee787';
      g.beginPath(); g.arc(px, py, 4, 0, Math.PI * 2); g.fill();
      g.fillStyle = '#9be9a8'; g.font = '11px sans-serif';
      g.textAlign = 'left'; g.textBaseline = 'bottom';
      g.fillText(f.toFixed(3) + ' MHz', px + 7, py - 3);
    });
  }

  /* -------------------------------------------------------- Logfile */
  $('#mi-logfile').on('click', function () { loadLogTable(); $('#logModal').modal('show'); return false; });
  $('#log-refresh').on('click', loadLogTable);

  var logRows = [];        /* the last /api/lastsondes reply, for the GPX export */

  function loadLogTable() {
    $('#log-msg').text('');
    $.getJSON('api/lastsondes').done(function (j) {
      logRows = (j && j.sondes) || [];
      if (!logRows.length) {
        $('#logTable tbody').html('<tr><td colspan="10" class="text-muted text-center">Nothing stored yet.</td></tr>');
        showFlashUsage();
        return;
      }
      logRows.sort(function (a, b) { return (b.time || 0) - (a.time || 0); });
      $('#logTable tbody').html(logRows.map(function (r, i) {
        var pos = (r.lat != null && r.lon != null)
          ? Number(r.lat).toFixed(4) + ', ' + Number(r.lon).toFixed(4) : '-';
        var n = r.points || 0;
        return '<tr>' +
          '<td><b>' + esc(r.serial) + '</b></td>' +
          '<td>' + esc((r.type || '-').trim()) + '</td>' +
          '<td>' + (r.freq ? Number(r.freq).toFixed(3) : '-') + '</td>' +
          '<td>' + pos + '</td>' +
          '<td>' + (r.alt != null ? Math.round(r.alt) + ' m' : '-') + '</td>' +
          '<td>' + fmtClimb(r.climb) + '</td>' +
          '<td>' + (r.frames || 0) + '</td>' +
          '<td>' + (n ? n + ' pts' : '&ndash;') + '</td>' +
          '<td>' + fmtLocalTs(r.time) + '</td>' +
          '<td class="text-right"><button type="button" class="btn btn-xs btn-default log-gpx" ' +
            'data-i="' + i + '" title="Download this track as GPX">' +
            '<i class="fa fa-download"></i> GPX</button></td></tr>';
      }).join(''));
      $('#log-msg').text(logRows.length + ' stored, kept up to ' + (j.max_age_h || 72) + ' h');
      showFlashUsage();
    }).fail(function () {
      $('#logTable tbody').html('<tr><td colspan="10" class="text-danger text-center">Receiver did not answer.</td></tr>');
    });
  }

  /* How much of the receiver's flash filesystem the stored data is using, so
     the retention settings can be judged against something real. */
  function showFlashUsage() {
    var t = lastRxInfo.fstotal, u = lastRxInfo.fsused;
    if (!t) { $('#log-space').text(''); return; }
    var kb = function (b) { return (b / 1024).toFixed(0) + ' kB'; };
    $('#log-space').html('<i class="fa fa-hdd-o"></i> Receiver flash: ' + kb(u) + ' of ' +
      kb(t) + ' used, <b>' + kb(t - u) + ' free</b> for stored sonde data.');
  }

  /* ------------------------------------------------- GPX export/import */

  /* One track per sonde, plus a waypoint on the last known position - that is
     the one a navigation app shows when you go looking for the sonde. */
  function sondeGpx(r, track) {
    var esx = function (v) {
      return String(v == null ? '' : v).replace(/[&<>"]/g, function (c) {
        return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c];
      });
    };
    var iso = function (t) { return t ? new Date(t * 1000).toISOString() : ''; };
    var pts = (track || []).filter(function (p) {
      return p && isFinite(p[0]) && isFinite(p[1]) && !(p[0] === 0 && p[1] === 0);
    }).slice();
    /* the stored last position is newer than every sampled point */
    if (r.lat != null && r.lon != null) {
      var last = pts[pts.length - 1];
      if (!last || last[0] !== r.lat || last[1] !== r.lon)
        pts.push([r.lat, r.lon, r.alt, r.time]);
    }
    var name = esx(r.serial) + ' ' + esx((r.type || '').trim());
    var x = '<?xml version="1.0" encoding="UTF-8"?>\n' +
      '<gpx version="1.1" creator="OpenWXTTGO" xmlns="http://www.topografix.com/GPX/1/1">\n' +
      '  <metadata><name>' + name + '</name>' +
      (r.time ? '<time>' + iso(r.time) + '</time>' : '') + '</metadata>\n';
    if (r.lat != null && r.lon != null) {
      x += '  <wpt lat="' + Number(r.lat).toFixed(6) + '" lon="' + Number(r.lon).toFixed(6) + '">' +
        '<name>' + name + ' last</name>' +
        (r.alt != null ? '<ele>' + Number(r.alt).toFixed(0) + '</ele>' : '') +
        (r.time ? '<time>' + iso(r.time) + '</time>' : '') +
        '<desc>Last position received by the TTGO</desc></wpt>\n';
    }
    x += '  <trk><name>' + name +
      (r.freq ? ' ' + Number(r.freq).toFixed(3) + ' MHz' : '') + '</name>\n    <trkseg>\n';
    pts.forEach(function (p) {
      x += '      <trkpt lat="' + Number(p[0]).toFixed(6) + '" lon="' + Number(p[1]).toFixed(6) + '">';
      if (p[2] != null) x += '<ele>' + Number(p[2]).toFixed(0) + '</ele>';
      if (p[3]) x += '<time>' + iso(p[3]) + '</time>';
      x += '</trkpt>\n';
    });
    return x + '    </trkseg>\n  </trk>\n</gpx>\n';
  }

  function download(name, text, mime) {
    var blob = new Blob([text], { type: mime || 'application/octet-stream' });
    var url = URL.createObjectURL(blob);
    var a = document.createElement('a');
    a.href = url; a.download = name;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    setTimeout(function () { URL.revokeObjectURL(url); }, 4000);
  }

  $('#logTable').on('click', '.log-gpx', function () {
    var r = logRows[Number($(this).data('i'))];
    if (!r) return;
    var btn = $(this).prop('disabled', true);
    $('#log-msg').text('Reading the track from the receiver\u2026');
    /* The track lives in its own file on the receiver, so the export fetches
       it rather than exporting whatever the list happened to carry. */
    fetchStoredTrack(r, null, null, function (pts) {
      var d = r.time ? new Date(r.time * 1000) : new Date();
      var stamp = d.getUTCFullYear() +
        ('0' + (d.getUTCMonth() + 1)).slice(-2) + ('0' + d.getUTCDate()).slice(-2);
      download(String(r.serial).replace(/[^A-Za-z0-9_-]/g, '') + '-' + stamp + '.gpx',
               sondeGpx(r, pts), 'application/gpx+xml');
      $('#log-msg').text('Exported ' + r.serial + ' (' + pts.length + ' points)');
      btn.prop('disabled', false);
    });
  });

  /* Imported tracks are a browser-side overlay: the file is read here and
     drawn on the map, and nothing is written back to the receiver. */
  var importedTracks = [];

  $('#log-import').on('click', function () { $('#log-import-file').val('').click(); });
  $('#log-import-file').on('change', function () {
    var files = this.files;
    if (!files || !files.length) return;
    var done = 0, added = 0, failed = 0;
    $('#log-msg').text('Reading ' + files.length + ' file(s)\u2026');
    Array.prototype.forEach.call(files, function (f) {
      var rd = new FileReader();
      rd.onload = function () {
        try { added += drawImportedGpx(rd.result, f.name); }
        catch (e) { failed++; }
        if (++done === files.length) finish();
      };
      rd.onerror = function () { failed++; if (++done === files.length) finish(); };
      rd.readAsText(f);
    });
    function finish() {
      $('#log-msg').text(added
        ? ('Imported ' + added + ' track(s)' + (failed ? ', ' + failed + ' file(s) unreadable' : ''))
        : 'No tracks found in the selected file(s).');
      if (added) {
        $('#logModal').modal('hide');
        flashBadge('Imported ' + added + ' track(s)');
        showImportedCtl();
      }
    }
  });

  function drawImportedGpx(text, fname) {
    var doc = new DOMParser().parseFromString(text, 'application/xml');
    if (doc.getElementsByTagName('parsererror').length) throw new Error('not XML');
    var trks = doc.getElementsByTagName('trk'), n = 0, bounds = [];
    for (var t = 0; t < trks.length; t++) {
      var nameEl = trks[t].getElementsByTagName('name')[0];
      var name = nameEl ? nameEl.textContent : fname.replace(/\.gpx$/i, '');
      var tps = trks[t].getElementsByTagName('trkpt'), pts = [];
      /* Everything the file can tell us about the flight, so the popup says
         as much as a live sonde's does instead of just "imported". */
      var meta = { points: 0, first: null, last: null, maxAlt: null, minAlt: null, dist: 0 };
      for (var i = 0; i < tps.length; i++) {
        var la = parseFloat(tps[i].getAttribute('lat')), lo = parseFloat(tps[i].getAttribute('lon'));
        if (!isFinite(la) || !isFinite(lo)) continue;
        var eleEl = tps[i].getElementsByTagName('ele')[0];
        var timEl = tps[i].getElementsByTagName('time')[0];
        var pt = {
          lat: la, lon: lo,
          alt: eleEl ? parseFloat(eleEl.textContent) : null,
          t: timEl ? Date.parse(timEl.textContent) : null
        };
        if (pts.length) {
          var prev = pts[pts.length - 1];
          meta.dist += haversine(prev[0], prev[1], la, lo);
        }
        if (pt.alt != null && isFinite(pt.alt)) {
          if (meta.maxAlt == null || pt.alt > meta.maxAlt) meta.maxAlt = pt.alt;
          if (meta.minAlt == null || pt.alt < meta.minAlt) meta.minAlt = pt.alt;
        }
        if (!meta.first) meta.first = pt;
        meta.last = pt;
        meta.points++;
        pts.push([la, lo]); bounds.push([la, lo]);
      }
      if (pts.length < 2) continue;
      var line = L.polyline(pts, { color: '#e8590c', weight: 3, opacity: 1, dashArray: '7 5' }).addTo(map);
      line.bindPopup(importedPopupHtml(name, fname, meta, null), { maxWidth: 340 });
      var end = L.circleMarker(pts[pts.length - 1], {
        radius: 5, color: '#e8590c', fillColor: '#e8590c', fillOpacity: 0.9
      }).addTo(map);
      end.bindPopup(importedPopupHtml(name, fname, meta, meta.last), { maxWidth: 340 });
      importedTracks.push(line, end);
      n++;
    }
    /* Waypoints carry the landing position an exported file was made for. */
    var wpts = doc.getElementsByTagName('wpt');
    for (var w = 0; w < wpts.length; w++) {
      var wla = parseFloat(wpts[w].getAttribute('lat')), wlo = parseFloat(wpts[w].getAttribute('lon'));
      if (!isFinite(wla) || !isFinite(wlo)) continue;
      var wn = wpts[w].getElementsByTagName('name')[0];
      var wEle = wpts[w].getElementsByTagName('ele')[0];
      var wTim = wpts[w].getElementsByTagName('time')[0];
      var m = L.marker([wla, wlo], { icon: storedIcon, zIndexOffset: -150 }).addTo(map);
      m.bindPopup(importedPopupHtml(wn ? wn.textContent : 'Imported waypoint', fname, null, {
        lat: wla, lon: wlo,
        alt: wEle ? parseFloat(wEle.textContent) : null,
        t: wTim ? Date.parse(wTim.textContent) : null
      }), { maxWidth: 340 });
      importedTracks.push(m);
      bounds.push([wla, wlo]);
    }
    if (bounds.length) { try { map.fitBounds(bounds, { padding: [40, 40] }); } catch (e) { } }
    return n;
  }

  /* A badge over the map while imported tracks are shown - without it there
     is no way to tell them from the receiver's own, or to get rid of them. */
  function showImportedCtl() {
    var n = importedTracks.length;
    if (!n) { $('#importedCtl').remove(); return; }
    if (!$('#importedCtl').length) {
      $('<div id="importedCtl"><i class="fa fa-upload"></i> ' +
        '<span id="importedCount"></span> ' +
        '<a href="#" onclick="return clearImported()">clear</a></div>').appendTo('.map-pane');
    }
    $('#importedCount').text('imported tracks shown');
  }

  /* Imported tracks are overlay only, so a single control clears them all. */
  window.clearImported = function () {
    importedTracks.forEach(function (l) { try { map.removeLayer(l); } catch (e) { } });
    importedTracks = [];
    $('#importedCtl').remove();
    return false;
  };

  /* Edit: swap the live table for the receiver's own QRG page, so the channel
     list can be changed on the fly. The iframe is same-origin (both are served
     by the TTGO) and saving there is the normal qrg.html POST. */
  $('#scanEditBtn').on('click', function () {
    var editing = $('#scanEditor').is(':visible');
    if (editing) {
      $('#scanFrame').attr('src', '');
      $('#scanEditor').hide();
      $('#scanView').show();
      $(this).html('<i class="fa fa-pencil"></i> Edit');
      $('#scanMsg').text('');
    } else {
      $('#scanFrame').attr('src', 'qrg.html');
      $('#scanView').hide();
      $('#scanEditor').show();
      $(this).html('<i class="fa fa-list"></i> Status');
      $('#scanMsg').text('Save in the editor to apply the channel list.');
    }
  });

  /* Scan: same action as a double keypress on button 1 (Scanner). */
  $('#scanRestartBtn').on('click', function () {
    var btn = $(this).prop('disabled', true);
    $('#scanMsg').text('Restarting the scanner\u2026');
    $.post('control.html', { scan: '1' })
      .done(function () { $('#scanMsg').text('Scanner restarted.'); })
      .fail(function () { $('#scanMsg').text('Receiver did not answer.'); })
      .always(function () {
        setTimeout(function () {
          btn.prop('disabled', false);
          $('#scanMsg').text('');
        }, 2500);
      });
  });

  /* Never leave the editor loaded in the background. */
  $('#scanListModal').on('hidden.bs.modal', function () {
    $('#scanFrame').attr('src', '');
    $('#scanEditor').hide();
    $('#scanView').show();
    $('#scanEditBtn').html('<i class="fa fa-pencil"></i> Edit');
    $('#scanMsg').text('');
  });
  /* The About box is about.js's now - the same one index.html and the
     dashboard show, so there is one dialog to maintain instead of three. */
  $('#nav-about').on('click', function () { return showAbout(); });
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
