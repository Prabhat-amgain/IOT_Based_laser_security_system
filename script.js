/**
 * ═══════════════════════════════════════════════════════════════════════════
 *  ESP32 LASER IDS — Security Operations Dashboard
 *  script.js — Complete vanilla JS engine
 *
 *  Namespace map:
 *    App             — Boot, orchestration, wall-clock, uptime, FPS counter
 *    State           — Single authoritative telemetry state object
 *    UI              — All DOM mutation / rendering
 *    Sparkline       — Canvas-based LDR scrolling trend chart
 *    Audio           — Web Audio API procedural alert tone
 *    Logger          — FIFO event log (max 50 entries)
 *    ModeManager     — Connection state machine
 *    Simulator       — Synthetic 500 ms telemetry loop
 *    SerialConnection — Web Serial API integration
 *    WSConnection    — WebSocket with heartbeat reconnect
 * ═══════════════════════════════════════════════════════════════════════════
 */
'use strict';

/* ─── TELEMETRY SCHEMA ─────────────────────────────────────────────────── */
/**
 * @typedef {Object} Telemetry
 * @property {boolean} armed
 * @property {boolean} intruder
 * @property {boolean} laser
 * @property {boolean} beam
 * @property {number}  ldr        — ADC value 0–4095
 * @property {boolean} buzzer
 * @property {number}  wifi       — RSSI in dBm (negative integer)
 * @property {string}  mode       — "simulation" | "serial" | "websocket"
 * @property {number}  timestamp  — Unix epoch seconds
 */

/* ═══════════════════════════════════════════════════════════════════════════
   STATE — Single source of truth
   ═══════════════════════════════════════════════════════════════════════════ */
const State = (() => {
  /** @type {Telemetry} */
  let _current = {
    armed: false, intruder: false, laser: false, beam: false,
    ldr: 0, buzzer: false, wifi: 0, mode: 'simulation', timestamp: 0
  };
  let _activeMode = 'simulation'; // "simulation" | "serial" | "websocket"

  return {
    get()           { return { ..._current }; },
    set(data)       { _current = { ..._current, ...data }; },
    getMode()       { return _activeMode; },
    setMode(m)      { _activeMode = m; },
  };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   LOGGER — FIFO event console, max 50 entries
   ═══════════════════════════════════════════════════════════════════════════ */
const Logger = (() => {
  const MAX = 50;
  const _el = () => document.getElementById('logConsole');

  function _pad(n) { return String(n).padStart(2, '0'); }
  function _ts() {
    const d = new Date();
    return `[${_pad(d.getHours())}:${_pad(d.getMinutes())}:${_pad(d.getSeconds())}]`;
  }

  /**
   * @param {string} msg
   * @param {'info'|'ok'|'warn'|'alert'} [level='info']
   */
  function log(msg, level = 'info') {
    const el = _el();
    if (!el) return;

    // Trim to max
    while (el.children.length >= MAX) {
      el.removeChild(el.firstChild);
    }

    const entry = document.createElement('div');
    entry.className = `log-entry level-${level}`;
    entry.innerHTML = `<span class="log-ts">${_ts()}</span><span class="log-msg">${msg}</span>`;
    el.appendChild(entry);
    el.scrollTop = el.scrollHeight;
  }

  function clear() {
    const el = _el();
    if (el) el.innerHTML = '';
    log('Log cleared.', 'info');
  }

  return { log, clear };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   AUDIO — Procedural Web Audio API alert tones (no external files)
   ═══════════════════════════════════════════════════════════════════════════ */
const Audio = (() => {
  let _ctx = null;
  let _alertInterval = null;
  let _active = false;

  function _getCtx() {
    if (!_ctx) _ctx = new (window.AudioContext || window.webkitAudioContext)();
    // Resume if browser suspended it
    if (_ctx.state === 'suspended') _ctx.resume();
    return _ctx;
  }

  /** Play a single rhythmic warning beep at the given frequency */
  function _beep(freq = 880, duration = 0.12, gain = 0.35) {
    try {
      const ctx = _getCtx();
      const osc = ctx.createOscillator();
      const gn  = ctx.createGain();
      osc.type = 'square';
      osc.frequency.setValueAtTime(freq, ctx.currentTime);
      gn.gain.setValueAtTime(gain, ctx.currentTime);
      gn.gain.exponentialRampToValueAtTime(0.001, ctx.currentTime + duration);
      osc.connect(gn);
      gn.connect(ctx.destination);
      osc.start(ctx.currentTime);
      osc.stop(ctx.currentTime + duration);
    } catch (e) {
      // Silently fail if Web Audio is blocked
    }
  }

  /** Start the repeating intrusion alarm pattern */
  function startAlert() {
    if (_active) return;
    _active = true;
    // Alternating two-tone siren: 880 Hz → 660 Hz repeating
    let toggle = false;
    _alertInterval = setInterval(() => {
      _beep(toggle ? 880 : 660, 0.15, 0.4);
      toggle = !toggle;
    }, 300);
  }

  /** Stop the alarm */
  function stopAlert() {
    _active = false;
    if (_alertInterval) { clearInterval(_alertInterval); _alertInterval = null; }
  }

  /** Single feedback click for control buttons */
  function click() { _beep(1200, 0.04, 0.15); }

  return { startAlert, stopAlert, click };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   SPARKLINE — Canvas LDR trend chart, last 30 data points
   ═══════════════════════════════════════════════════════════════════════════ */
const Sparkline = (() => {
  const HISTORY_LEN = 30;
  const _history = [];
  let _canvas = null;
  let _ctx = null;
  let _animFrame = null;

  function init() {
    _canvas = document.getElementById('sparklineCanvas');
    if (!_canvas) return;
    _ctx = _canvas.getContext('2d');
    // Make canvas fill its CSS box
    const ro = new ResizeObserver(_resize);
    ro.observe(_canvas);
    _resize();
  }

  function _resize() {
    if (!_canvas) return;
    const rect = _canvas.getBoundingClientRect();
    _canvas.width  = rect.width  * window.devicePixelRatio;
    _canvas.height = rect.height * window.devicePixelRatio;
    _draw();
  }

  /** Push a new LDR value and redraw */
  function push(val) {
    _history.push(val);
    if (_history.length > HISTORY_LEN) _history.shift();
    if (_animFrame) cancelAnimationFrame(_animFrame);
    _animFrame = requestAnimationFrame(_draw);
  }

  function _draw() {
    if (!_canvas || !_ctx) return;
    const dpr = window.devicePixelRatio || 1;
    const W = _canvas.width;
    const H = _canvas.height;
    const style = getComputedStyle(document.documentElement);

    const cLine  = style.getPropertyValue('--chart-line').trim()  || '#58a6ff';
    const cFill  = style.getPropertyValue('--chart-fill').trim()  || 'rgba(88,166,255,0.08)';
    const cGrid  = style.getPropertyValue('--chart-grid').trim()  || 'rgba(48,54,61,0.7)';
    const cBg    = style.getPropertyValue('--chart-bg').trim()    || '#0d1117';
    const cLabel = style.getPropertyValue('--text-muted').trim()  || '#484f58';

    _ctx.clearRect(0, 0, W, H);

    // Background
    _ctx.fillStyle = cBg;
    _ctx.fillRect(0, 0, W, H);

    const PAD = { top: 18 * dpr, right: 10 * dpr, bottom: 28 * dpr, left: 44 * dpr };
    const chartW = W - PAD.left - PAD.right;
    const chartH = H - PAD.top  - PAD.bottom;
    if (chartW <= 0 || chartH <= 0) return;

    const MIN_LDR = 0, MAX_LDR = 4095;
    const data = _history.length > 0 ? _history : [0];

    // Grid lines (horizontal)
    const gridLines = [0, 1024, 2048, 3072, 4095];
    _ctx.strokeStyle = cGrid;
    _ctx.lineWidth = 0.8 * dpr;
    _ctx.setLineDash([3 * dpr, 4 * dpr]);
    _ctx.font = `${9 * dpr}px SF Mono, ui-monospace, monospace`;
    _ctx.fillStyle = cLabel;
    _ctx.textAlign = 'right';

    gridLines.forEach(v => {
      const y = PAD.top + chartH - ((v - MIN_LDR) / (MAX_LDR - MIN_LDR)) * chartH;
      _ctx.beginPath();
      _ctx.moveTo(PAD.left, y);
      _ctx.lineTo(PAD.left + chartW, y);
      _ctx.stroke();
      _ctx.fillText(v, PAD.left - 5 * dpr, y + 3 * dpr);
    });
    _ctx.setLineDash([]);

    // Plot line
    const step = data.length > 1 ? chartW / (HISTORY_LEN - 1) : chartW;

    const xOf = i => PAD.left + (i / (HISTORY_LEN - 1)) * chartW;
    const yOf = v => PAD.top + chartH - ((Math.max(MIN_LDR, Math.min(MAX_LDR, v)) - MIN_LDR) / (MAX_LDR - MIN_LDR)) * chartH;

    // Use actual data positions offset to right edge
    const offset = HISTORY_LEN - data.length;

    // Fill area
    _ctx.beginPath();
    data.forEach((v, i) => {
      const x = xOf(offset + i);
      const y = yOf(v);
      if (i === 0) _ctx.moveTo(x, y);
      else _ctx.lineTo(x, y);
    });
    _ctx.lineTo(xOf(offset + data.length - 1), PAD.top + chartH);
    _ctx.lineTo(xOf(offset), PAD.top + chartH);
    _ctx.closePath();
    _ctx.fillStyle = cFill;
    _ctx.fill();

    // Line itself
    _ctx.beginPath();
    data.forEach((v, i) => {
      const x = xOf(offset + i);
      const y = yOf(v);
      if (i === 0) _ctx.moveTo(x, y);
      else _ctx.lineTo(x, y);
    });
    _ctx.strokeStyle = cLine;
    _ctx.lineWidth = 2 * dpr;
    _ctx.lineJoin = 'round';
    _ctx.stroke();

    // Latest value dot
    if (data.length > 0) {
      const lx = xOf(offset + data.length - 1);
      const ly = yOf(data[data.length - 1]);
      _ctx.beginPath();
      _ctx.arc(lx, ly, 4 * dpr, 0, Math.PI * 2);
      _ctx.fillStyle = cLine;
      _ctx.fill();
    }

    // X-axis label
    _ctx.fillStyle = cLabel;
    _ctx.textAlign = 'center';
    _ctx.font = `${8 * dpr}px SF Mono, ui-monospace, monospace`;
    _ctx.fillText(`← ${HISTORY_LEN} READINGS →`, PAD.left + chartW / 2, H - 6 * dpr);
  }

  return { init, push };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   UI — All DOM updates driven by a Telemetry frame
   ═══════════════════════════════════════════════════════════════════════════ */
const UI = (() => {
  // Cache DOM references once
  const $ = id => document.getElementById(id);

  let _prevArmed    = null;
  let _prevIntruder = null;
  let _prevBeam     = null;

  /** Master render — call with every new telemetry frame */
  function render(t) {
    _renderArmStatus(t.armed);
    _renderIntruder(t.armed, t.intruder);
    _renderLaser(t.laser);
    _renderBeam(t.beam);
    _renderLDR(t.ldr);
    _renderWifi(t.wifi);
    _renderBuzzer(t.buzzer);
    _renderFooter(t);
    Sparkline.push(t.ldr);

    // --- Derive log events from state transitions ---
    if (_prevArmed !== null && _prevArmed !== t.armed) {
      Logger.log(t.armed ? 'SYSTEM ARMED' : 'SYSTEM DISARMED', t.armed ? 'ok' : 'warn');
    }
    if (_prevIntruder !== null && !_prevIntruder && t.intruder) {
      Logger.log('⚠ ALERT: INTRUSION DETECTED', 'alert');
    }
    if (_prevIntruder !== null && _prevIntruder && !t.intruder) {
      Logger.log('Intrusion cleared', 'ok');
    }
    if (_prevBeam !== null && _prevBeam && !t.beam) {
      Logger.log('⚠ ALERT: BEAM BROKEN', 'alert');
    }
    if (_prevBeam !== null && !_prevBeam && t.beam) {
      Logger.log('Beam alignment restored', 'ok');
    }

    _prevArmed    = t.armed;
    _prevIntruder = t.intruder;
    _prevBeam     = t.beam;
  }

  function _renderArmStatus(armed) {
    const card  = $('cardArm');
    const text  = $('armStatusText');
    const sub   = $('armStatusSub');
    const dot   = $('statusDot');
    const pill  = $('systemStatusText');
    if (!card || !text) return;

    text.textContent = armed ? 'ARMED' : 'DISARMED';
    sub.textContent  = armed ? 'Monitoring active' : 'System is not monitoring';
    card.className   = `card card--arm ${armed ? 'state-armed' : 'state-disarmed'}`;
    dot.className    = `status-dot ${armed ? 'armed' : 'disarmed'}`;
    if (pill) pill.textContent = armed ? '● SYSTEM ARMED' : '○ DISARMED';
  }

  function _renderIntruder(armed, intruder) {
    const card = $('cardIntrusion');
    const text = $('intruderStatusText');
    const sub  = $('intruderStatusSub');
    const dot  = $('statusDot');
    const pill = $('systemStatusText');
    const banner = $('alertBanner');
    if (!card || !text) return;

    const breach = armed && intruder;

    text.textContent = breach ? '!!! INTRUSION DETECTED !!!' : 'SYSTEM SAFE';
    sub.textContent  = breach ? 'Perimeter breach — respond immediately' : 'No movement detected';
    card.className   = `card card--intrusion ${breach ? 'state-breach' : 'state-safe'}`;

    if (breach) {
      dot.className = 'status-dot alert';
      if (pill) pill.textContent = '⚠ INTRUSION DETECTED';
      if (banner) banner.hidden = false;
      document.body.classList.add('intrusion-active');
      Audio.startAlert();
    } else {
      if (banner) banner.hidden = true;
      document.body.classList.remove('intrusion-active');
      Audio.stopAlert();
    }
  }

  function _renderLaser(on) {
    const badge = $('laserBadge');
    const dot   = $('laserDot');
    const val   = $('laserVal');
    if (!badge) return;
    badge.className = `sensor-badge ${on ? 'state-on' : 'state-off'}`;
    dot.style.background = on ? 'var(--color-laser)' : '';
    val.textContent = on ? 'ACTIVE' : 'OFF';
  }

  function _renderBeam(ok) {
    const badge = $('beamBadge');
    const dot   = $('beamDot');
    const val   = $('beamVal');
    if (!badge) return;
    badge.className = `sensor-badge ${ok ? 'state-on' : 'state-broken'}`;
    val.textContent = ok ? 'ALIGNED' : 'BROKEN';
  }

  function _renderLDR(ldr) {
    const el   = $('ldrVal');
    const live = $('ldrLive');
    const bar  = $('ldrBarFill');
    if (el)   el.textContent   = String(ldr).padStart(4, '0');
    if (live) live.textContent = String(ldr).padStart(4, '0');
    if (bar) {
      const pct = Math.min(100, (ldr / 4095) * 100);
      bar.style.width = pct + '%';
    }
  }

  function _renderWifi(rssi) {
    const el = $('wifiVal');
    if (el) el.textContent = `${rssi} dBm`;

    // Determine active bar count from RSSI
    // > -55 = 4 bars, -55 to -70 = 3, -70 to -85 = 2, < -85 = 1
    let bars = 0;
    if (rssi > -55)       bars = 4;
    else if (rssi > -70)  bars = 3;
    else if (rssi > -85)  bars = 2;
    else if (rssi > -100) bars = 1;

    document.querySelectorAll('.rssi-bar').forEach(b => {
      const n = parseInt(b.dataset.bar, 10);
      b.classList.toggle('active', n <= bars);
    });
  }

  function _renderBuzzer(on) {
    const el = $('buzzerStatus');
    if (el) el.textContent = `BUZZER: ${on ? 'ON' : 'OFF'}`;
  }

  function _renderFooter(t) {
    const src  = $('telemSource');
    const last = $('telemLastFrame');
    const ts   = $('telemTimestamp');
    if (src)  src.textContent  = t.mode;
    if (last) last.textContent = new Date().toLocaleTimeString();
    if (ts)   ts.textContent   = t.timestamp ? new Date(t.timestamp * 1000).toLocaleTimeString() : '---';
  }

  /** Update the mode indicator badge in the mode bar */
  function setModeLabel(label) {
    const el = document.getElementById('modeIndicatorLabel');
    if (el) el.textContent = label.toUpperCase();
  }

  /** Flip all control buttons between enabled / disabled states */
  function setControlsEnabled(enabled) {
    ['btnArm', 'btnDisarm', 'btnReset'].forEach(id => {
      const btn = $(id);
      if (btn) btn.disabled = !enabled;
    });
  }

  return { render, setModeLabel, setControlsEnabled };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   SIMULATOR — 500 ms synthetic telemetry loop
   ═══════════════════════════════════════════════════════════════════════════ */
const Simulator = (() => {
  let _interval   = null;
  let _ldrBase    = 3200;
  let _noise      = 120;
  let _forceBreak = false;
  let _armed      = false;
  let _testBreachTimer = null;

  function _rng(min, max) {
    return Math.floor(Math.random() * (max - min + 1)) + min;
  }

  function _tick() {
    const noise = _rng(-_noise, _noise);
    const ldr   = Math.max(0, Math.min(4095, _ldrBase + noise));
    const beam  = !_forceBreak;
    const intruder = !beam && _armed;

    /** @type {Telemetry} */
    const frame = {
      armed:     _armed,
      intruder:  intruder,
      laser:     true,
      beam:      beam,
      ldr:       ldr,
      buzzer:    intruder,
      wifi:      _rng(-68, -45),
      mode:      'simulation',
      timestamp: Math.floor(Date.now() / 1000),
    };

    State.set(frame);
    UI.render(frame);
  }

  function start() {
    stop();
    _interval = setInterval(_tick, 500);
    Logger.log('Simulation mode started', 'info');
    Logger.log('Telemetry running @ 2 Hz', 'info');
  }

  function stop() {
    if (_interval) { clearInterval(_interval); _interval = null; }
    if (_testBreachTimer) { clearTimeout(_testBreachTimer); _testBreachTimer = null; }
  }

  /** Process ARM/DISARM/RESET commands in simulation mode */
  function handleCommand(cmd) {
    if (cmd === 'ARM')    { _armed = true;  Logger.log('CMD → ARM received', 'ok'); }
    if (cmd === 'DISARM') { _armed = false; Logger.log('CMD → DISARM received', 'warn'); }
    if (cmd === 'RESET')  {
      _forceBreak = false;
      Logger.log('CMD → RESET received', 'info');
    }
  }

  /** Inject a 3-second beam break for demonstration */
  function testBreach() {
    if (_testBreachTimer) return; // Already running
    _forceBreak = true;
    Logger.log('TEST: Beam break injected', 'alert');
    _testBreachTimer = setTimeout(() => {
      _forceBreak = false;
      _testBreachTimer = null;
      Logger.log('TEST: Beam restored', 'ok');
    }, 3000);
  }

  function setLdrBase(v)    { _ldrBase = parseInt(v, 10); }
  function setNoise(v)      { _noise = parseInt(v, 10); }
  function setForceBreak(v) { _forceBreak = v; }

  return { start, stop, handleCommand, testBreach, setLdrBase, setNoise, setForceBreak };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   SERIAL CONNECTION — Web Serial API
   ═══════════════════════════════════════════════════════════════════════════ */
const SerialConnection = (() => {
  let _port   = null;
  let _reader = null;
  let _writer = null;
  let _open   = false;
  let _lineBuffer = '';

  async function connect() {
    try {
      _port = await navigator.serial.requestPort();
      await _port.open({ baudRate: 115200 });
      _open = true;
      _reader = _port.readable.getReader();
      _writer = _port.writable.getWriter();
      Logger.log('Serial port opened @ 115200 baud', 'ok');
      _updateBadge('Connected', true);
      _readLoop();
    } catch (err) {
      Logger.log(`Serial error: ${err.message}`, 'alert');
      _updateBadge('Error', false, true);
    }
  }

  async function _readLoop() {
    const decoder = new TextDecoder();
    try {
      while (_open) {
        const { value, done } = await _reader.read();
        if (done) break;
        _lineBuffer += decoder.decode(value, { stream: true });
        const lines = _lineBuffer.split('\n');
        _lineBuffer = lines.pop(); // keep incomplete line
        lines.forEach(_parseLine);
      }
    } catch (err) {
      if (_open) Logger.log(`Serial read error: ${err.message}`, 'warn');
    }
  }

  function _parseLine(line) {
    line = line.trim();
    if (!line || !line.startsWith('{')) return;
    try {
      const frame = JSON.parse(line);
      frame.mode = 'serial';
      State.set(frame);
      UI.render(frame);
    } catch (e) {
      // Ignore malformed lines
    }
  }

  async function send(jsonStr) {
    if (!_writer) return;
    try {
      const enc = new TextEncoder();
      await _writer.write(enc.encode(jsonStr + '\n'));
    } catch (e) {
      Logger.log(`Serial write error: ${e.message}`, 'warn');
    }
  }

  async function disconnect() {
    _open = false;
    try {
      if (_reader) { await _reader.cancel(); _reader.releaseLock(); _reader = null; }
      if (_writer) { await _writer.close();   _writer.releaseLock(); _writer = null; }
      if (_port)   { await _port.close();     _port = null; }
    } catch (e) { /* ignore during teardown */ }
    _updateBadge('Disconnected', false);
    Logger.log('Serial port closed', 'info');
  }

  function _updateBadge(text, connected, error = false) {
    const badge = document.getElementById('serialBadge');
    if (!badge) return;
    badge.textContent = text;
    badge.className = `ws-status-badge ${connected ? 'connected' : ''} ${error ? 'error' : ''}`;
  }

  return { connect, disconnect, send };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   WS CONNECTION — WebSocket with 3-second heartbeat reconnect
   ═══════════════════════════════════════════════════════════════════════════ */
const WSConnection = (() => {
  let _ws          = null;
  let _url         = '';
  let _reconnTimer = null;
  let _intentional = false;
  let _retryCount  = 0;

  function connect(url) {
    _url = url;
    _intentional = false;
    _clearReconnect();
    _open();
  }

  function _open() {
    try {
      _ws = new WebSocket(_url);

      _ws.onopen = () => {
        _retryCount = 0;
        Logger.log(`WebSocket connected → ${_url}`, 'ok');
        _updateBadge('Connected', true);
      };

      _ws.onmessage = evt => {
        try {
          const frame = JSON.parse(evt.data);
          frame.mode = 'websocket';
          State.set(frame);
          UI.render(frame);
        } catch (e) { /* ignore parse errors */ }
      };

      _ws.onclose = () => {
        _updateBadge('Disconnected', false);
        if (!_intentional) {
          _retryCount++;
          const wait = Math.min(3000, 1000 * _retryCount);
          Logger.log(`WS closed — retrying in ${wait / 1000}s (attempt ${_retryCount})`, 'warn');
          _reconnTimer = setTimeout(() => { if (!_intentional) _open(); }, wait);
        }
      };

      _ws.onerror = () => {
        Logger.log('WebSocket error', 'alert');
        _updateBadge('Error', false, true);
      };

    } catch (e) {
      Logger.log(`WS init error: ${e.message}`, 'alert');
    }
  }

  function send(jsonStr) {
    if (_ws && _ws.readyState === WebSocket.OPEN) {
      _ws.send(jsonStr);
    } else {
      Logger.log('WS: Cannot send — not connected', 'warn');
    }
  }

  function disconnect() {
    _intentional = true;
    _clearReconnect();
    if (_ws) { _ws.close(); _ws = null; }
    _updateBadge('Disconnected', false);
    Logger.log('WebSocket disconnected', 'info');
  }

  function _clearReconnect() {
    if (_reconnTimer) { clearTimeout(_reconnTimer); _reconnTimer = null; }
  }

  function _updateBadge(text, connected, error = false) {
    const badge = document.getElementById('wsBadge');
    if (!badge) return;
    badge.textContent = text;
    badge.className = `ws-status-badge ${connected ? 'connected' : ''} ${error ? 'error' : ''}`;
  }

  return { connect, disconnect, send };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   MODE MANAGER — Connection state machine
   ═══════════════════════════════════════════════════════════════════════════ */
const ModeManager = (() => {
  let _current = 'simulation';

  function switchTo(mode) {
    if (mode === _current) return;
    _teardown(_current);
    _current = mode;
    State.setMode(mode);
    _setup(mode);
    _updateModeBtns(mode);
    UI.setModeLabel(mode);
    UI.setControlsEnabled(mode === 'simulation');
    document.body.className = document.body.className
      .replace(/\bmode-\S+/g, '').trim() + ` mode-${mode}`;
    Logger.log(`Mode switched → ${mode.toUpperCase()}`, 'info');
  }

  function _teardown(mode) {
    if (mode === 'simulation') Simulator.stop();
    if (mode === 'serial')     SerialConnection.disconnect();
    if (mode === 'websocket')  WSConnection.disconnect();
    // Hide mode-specific config panels
    document.getElementById('wsConfig')?.setAttribute('hidden', '');
    document.getElementById('serialConfig')?.setAttribute('hidden', '');
    Audio.stopAlert();
  }

  function _setup(mode) {
    if (mode === 'simulation') {
      Simulator.start();
      UI.setControlsEnabled(true);
    }
    if (mode === 'serial') {
      document.getElementById('serialConfig')?.removeAttribute('hidden');
      UI.setControlsEnabled(true);
    }
    if (mode === 'websocket') {
      document.getElementById('wsConfig')?.removeAttribute('hidden');
      UI.setControlsEnabled(true);
    }
  }

  function _updateModeBtns(mode) {
    document.querySelectorAll('.mode-btn').forEach(btn => {
      btn.classList.toggle('active', btn.dataset.mode === mode);
    });
  }

  /** Send a command string via the active connection */
  function sendCommand(cmd) {
    const payload = JSON.stringify({ cmd });
    Audio.click();
    Logger.log(`→ CMD: ${cmd}`, 'info');
    if (_current === 'simulation') { Simulator.handleCommand(cmd); return; }
    if (_current === 'serial')     { SerialConnection.send(payload); return; }
    if (_current === 'websocket')  { WSConnection.send(payload); return; }
  }

  function current() { return _current; }

  return { switchTo, sendCommand, current };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   APP — Boot, orchestration, FPS counter, wall-clock
   ═══════════════════════════════════════════════════════════════════════════ */
const App = (() => {
  let _startTime   = Date.now();
  let _frameCount  = 0;
  let _lastFpsTime = Date.now();
  let _fps         = 0;

  /** Wire all event listeners */
  function _bindEvents() {
    // ── Mode buttons ──
    document.getElementById('btnSimMode')?.addEventListener('click', () => ModeManager.switchTo('simulation'));
    document.getElementById('btnSerialMode')?.addEventListener('click', () => {
      if (!navigator.serial) return;
      ModeManager.switchTo('serial');
    });
    document.getElementById('btnWsMode')?.addEventListener('click', () => ModeManager.switchTo('websocket'));

    // ── WebSerial: disable if unsupported ──
    const serialBtn  = document.getElementById('btnSerialMode');
    const serialWarn = document.getElementById('serialUnsupportedBadge');
    if (!navigator.serial) {
      if (serialBtn)  { serialBtn.disabled = true; serialBtn.title = 'Requires Chrome, Edge, or Opera'; }
      if (serialWarn)   serialWarn.hidden = false;
    }

    // ── Serial connect button ──
    document.getElementById('serialConnectBtn')?.addEventListener('click', () => {
      SerialConnection.connect();
    });

    // ── WS connect button ──
    document.getElementById('wsConnectBtn')?.addEventListener('click', () => {
      const url = document.getElementById('wsUrl')?.value?.trim();
      if (!url) { Logger.log('Enter a WebSocket URL first', 'warn'); return; }
      WSConnection.connect(url);
    });

    // ── Control buttons ──
    document.getElementById('btnArm')?.addEventListener('click', () => ModeManager.sendCommand('ARM'));
    document.getElementById('btnDisarm')?.addEventListener('click', () => ModeManager.sendCommand('DISARM'));
    document.getElementById('btnReset')?.addEventListener('click', () => ModeManager.sendCommand('RESET'));
    document.getElementById('btnTestBreach')?.addEventListener('click', () => {
      if (ModeManager.current() !== 'simulation') return;
      Simulator.testBreach();
    });

    // ── Log clear ──
    document.getElementById('btnClearLog')?.addEventListener('click', () => Logger.clear());

    // ── Simulation sliders ──
    document.getElementById('simLdrBase')?.addEventListener('input', e => {
      document.getElementById('simLdrBaseVal').textContent = e.target.value;
      Simulator.setLdrBase(e.target.value);
    });
    document.getElementById('simNoise')?.addEventListener('input', e => {
      document.getElementById('simNoiseVal').textContent = e.target.value;
      Simulator.setNoise(e.target.value);
    });
    document.getElementById('simForceBreak')?.addEventListener('change', e => {
      Simulator.setForceBreak(e.target.checked);
      Logger.log(e.target.checked ? 'Sim: Beam break forced ON' : 'Sim: Beam break released', 'warn');
    });

    // ── Theme toggle ──
    document.getElementById('themeToggle')?.addEventListener('click', _toggleTheme);
  }

  /** Toggle light/dark and persist to localStorage */
  function _toggleTheme() {
    const html = document.documentElement;
    const isDark = html.dataset.theme === 'dark';
    html.dataset.theme = isDark ? 'light' : 'dark';
    localStorage.setItem('ids-theme', html.dataset.theme);
    Logger.log(`Theme: ${html.dataset.theme}`, 'info');
    // Redraw chart with new theme colors
    Sparkline.push(State.get().ldr);
  }

  /** Restore theme from localStorage on load */
  function _restoreTheme() {
    const saved = localStorage.getItem('ids-theme');
    if (saved) document.documentElement.dataset.theme = saved;
  }

  /** Update wall-clock in topbar */
  function _clockTick() {
    const el = document.getElementById('wallClock');
    if (!el) return;
    const d = new Date();
    const p = n => String(n).padStart(2, '0');
    el.textContent = `${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`;
  }

  /** Update uptime counter and FPS in footer */
  function _telemetryTick() {
    // Uptime
    const elapsed = Math.floor((Date.now() - _startTime) / 1000);
    const hh = Math.floor(elapsed / 3600);
    const mm = Math.floor((elapsed % 3600) / 60);
    const ss = elapsed % 60;
    const el = document.getElementById('telemUptime');
    if (el) el.textContent = `${String(hh).padStart(2,'0')}:${String(mm).padStart(2,'0')}:${String(ss).padStart(2,'0')}`;

    // FPS (count frames in last second)
    const now = Date.now();
    if (now - _lastFpsTime >= 1000) {
      _fps = _frameCount;
      _frameCount = 0;
      _lastFpsTime = now;
      const fpsEl = document.getElementById('telemFPS');
      if (fpsEl) fpsEl.textContent = String(_fps);
    }
  }

  /** Boot sequence */
  function init() {
    _restoreTheme();
    _bindEvents();
    Sparkline.init();

    // Start wall clock
    _clockTick();
    setInterval(_clockTick, 1000);
    setInterval(_telemetryTick, 1000);

    // Count render frames for FPS
    const origRender = UI.render.bind(UI);
    UI.render = function(t) { _frameCount++; origRender(t); };

    // Patch Document body class for simulation mode default
    document.body.classList.add('mode-simulation');

    // Start in simulation mode
    ModeManager.switchTo('simulation');

    Logger.log('Dashboard initialized ✓', 'ok');
    Logger.log('Running in SIMULATION mode', 'info');
    Logger.log('Connect hardware via USB Serial or WebSocket WiFi', 'info');
  }

  return { init };
})();


/* ═══════════════════════════════════════════════════════════════════════════
   ENTRY POINT
   ═══════════════════════════════════════════════════════════════════════════ */
if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', App.init);
} else {
  App.init();
}
