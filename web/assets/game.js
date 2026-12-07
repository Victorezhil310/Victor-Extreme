/* VICTOR EXTREME — playable coastal combat racer
   Self-contained canvas engine: road streaming, live traffic, roof cannon,
   nitro, collisions, score + on-device record, and the full screen flow. */

(function () {
  "use strict";

  /* =========================================================
     Storage
     ========================================================= */
  var PREFS_KEY = "ve_prefs_v1";
  var HS_KEY = "ve_hiscore_v1";
  var PROG_KEY = "ve_progress_v1";

  function loadJSON(key, def) {
    try { var raw = localStorage.getItem(key); return raw ? JSON.parse(raw) : def; }
    catch (e) { return def; }
  }
  function saveJSON(key, v) { try { localStorage.setItem(key, JSON.stringify(v)); } catch (e) {} }

  var prefs = loadJSON(PREFS_KEY, {}) || {};
  var reduceMotion = !!prefs.reduceMotion;
  var soundOn = prefs.uiSounds !== false;

  var bestScore = Number(loadJSON(HS_KEY, 0)) || 0;
  var lastRank = Number(loadJSON("ve_lastrank_v1", 0)) || 0;

  var progress = loadJSON(PROG_KEY, null);
  if (!progress || typeof progress !== "object") progress = { unlocked: 1, best: {} };
  if (!progress.best) progress.best = {};
  progress.unlocked = Math.max(1, Math.min(LEVELS().length, Number(progress.unlocked) || 1));

  /* =========================================================
     Content definitions
     ========================================================= */
  function LEVELS() {
    return [
      { id: 1, name: "COASTAL HIGHWAY",  sub: "Sunny opener",       density: 0.85, speed: 1.00, target: 2500 },
      { id: 2, name: "MARINA DISTRICT",  sub: "Tighter gaps",       density: 1.10, speed: 1.08, target: 5000 },
      { id: 3, name: "SUNSET BOULEVARD", sub: "Rush hour",          density: 1.35, speed: 1.16, target: 8000 },
      { id: 4, name: "FERRIS PIER",      sub: "Evening traffic",    density: 1.60, speed: 1.26, target: 12000 },
      { id: 5, name: "SKYLINE MILE",     sub: "Maximum congestion", density: 1.90, speed: 1.38, target: 0 }
    ];
  }

  var MODES = [
    { id: "endless", name: "ENDLESS HIGHWAY", icon: "\uD83D\uDEE3\uFE0F", desc: "Survive as long as you can. Traffic builds the longer you last.", timeLimit: 0, nitroRate: 9,  killMult: 1.0, hull: 3 },
    { id: "time",    name: "TIME ATTACK",     icon: "\u23F1\uFE0F",       desc: "90 seconds on the clock. Bank the biggest score before time runs out.", timeLimit: 90, nitroRate: 11, killMult: 1.0, hull: 3 },
    { id: "combat",  name: "COMBAT RUN",      icon: "\uD83D\uDD2B",       desc: "Heavy traffic and a hot cannon. Every takedown pays double.", timeLimit: 0, nitroRate: 8,  killMult: 2.0, hull: 3 },
    { id: "nitro",   name: "NITRO RUSH",      icon: "\u26A1",             desc: "Faster world, rapid nitro recharge. Hold the line.", timeLimit: 0, nitroRate: 20, killMult: 1.0, hull: 2 }
  ];

  /* =========================================================
     Canvas
     ========================================================= */
  var canvas = document.getElementById("game");
  var ctx = canvas.getContext("2d");
  var W = 0, H = 0, DPR = 1;
  var G = {};

  function rr(x, y, w, h, r) {
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    r = Math.min(r, w / 2, h / 2);
    ctx.beginPath();
    ctx.moveTo(x + r, y);
    ctx.lineTo(x + w - r, y);
    ctx.quadraticCurveTo(x + w, y, x + w, y + r);
    ctx.lineTo(x + w, y + h - r);
    ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
    ctx.lineTo(x + r, y + h);
    ctx.quadraticCurveTo(x, y + h, x, y + h - r);
    ctx.lineTo(x, y + r);
    ctx.quadraticCurveTo(x, y, x + r, y);
    ctx.closePath();
  }

  function computeGeometry() {
    var roadW = Math.min(W * 0.60, 560);
    roadW = Math.max(roadW, Math.min(W - 8, 220));
    var roadLeft = (W - roadW) / 2;
    G.roadW = roadW;
    G.roadLeft = roadLeft;
    G.roadRight = roadLeft + roadW;
    G.laneW = roadW / LANES;
    G.laneCenters = [];
    for (var i = 0; i < LANES; i++) G.laneCenters.push(roadLeft + G.laneW * (i + 0.5));
    G.playerY = H - Math.max(130, H * 0.24);
    G.carW = Math.min(G.laneW * 0.70, 54);
    G.carH = G.carW * 1.85;
  }

  function resize() {
    DPR = Math.min(window.devicePixelRatio || 1, 2);
    W = canvas.clientWidth || window.innerWidth;
    H = canvas.clientHeight || window.innerHeight;
    canvas.width = Math.max(1, Math.floor(W * DPR));
    canvas.height = Math.max(1, Math.floor(H * DPR));
    ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
    computeGeometry();
  }
  window.addEventListener("resize", resize);
  window.addEventListener("orientationchange", function () { setTimeout(resize, 250); });

  /* =========================================================
     World constants + state
     ========================================================= */
  var LANES = 4;
  var CRUISE = 640;            // px/s world scroll speed at level 1
  var MAX_LATERAL = 470;       // px/s side-to-side
  var State = { ATTRACT: "attract", MODES: "modes", LEVELS: "levels", PLAY: "play", PAUSE: "pause", OVER: "over" };
  var state = State.ATTRACT;

  var player, traffic, bullets, coins, parts, cfg;
  var roadScroll, sideScroll, distance, score, kills, coinCount, runTime, hull, nitro, shake;
  var fireCd, coinTimer, autopilotTimer, autopilotLane, flash, lastRankShown;
  var mode = MODES[0];
  var level = LEVELS()[0];

  function resetWorld(attract) {
    roadScroll = 0; sideScroll = 0;
    distance = 0; score = 0; kills = 0; coinCount = 0; runTime = 0;
    hull = cfg ? cfg.mode.hull : 3;
    nitro = 100; shake = 0; flash = 0;
    fireCd = 0; coinTimer = 1.0; autopilotTimer = 0; autopilotLane = 1;
    traffic = []; bullets = []; coins = []; parts = [];
    player = {
      x: G.laneCenters ? G.laneCenters[1] : W / 2,
      y: G.playerY,
      w: G.carW, h: G.carH,
      speed: attract ? CRUISE : CRUISE * 0.5,
      vx: 0, invuln: attract ? 999 : 1.0, tilt: 0
    };
    lastRankShown = 0;
  }

  /* =========================================================
     Input
     ========================================================= */
  var input = { left: false, right: false, accel: false, brake: false, fire: false, nitro: false };

  var KEYMAP = {
    ArrowLeft: "left", KeyA: "left",
    ArrowRight: "right", KeyD: "right",
    ArrowUp: "accel", KeyW: "accel",
    ArrowDown: "brake", KeyS: "brake",
    Space: "fire",
    ShiftLeft: "nitro", ShiftRight: "nitro", KeyF: "nitro"
  };

  window.addEventListener("keydown", function (e) {
    var a = KEYMAP[e.code];
    if (a) { input[a] = true; e.preventDefault(); }
    if (e.code === "KeyP" || e.code === "Escape") { e.preventDefault(); togglePause(); }
    if (e.code === "Enter" && state === State.ATTRACT) { e.preventDefault(); openModes(); }
    unlockAudio();
  });
  window.addEventListener("keyup", function (e) {
    var a = KEYMAP[e.code];
    if (a) { input[a] = false; e.preventDefault(); }
  });
  window.addEventListener("blur", function () {
    input.left = input.right = input.accel = input.brake = input.fire = input.nitro = false;
    if (state === State.PLAY) togglePause();
  });

  function bindHold(el, key) {
    if (!el) return;
    var on = function (e) { e.preventDefault(); input[key] = true; el.classList.add("down"); unlockAudio(); };
    var off = function (e) { e.preventDefault(); input[key] = false; el.classList.remove("down"); };
    el.addEventListener("touchstart", on, { passive: false });
    el.addEventListener("touchend", off, { passive: false });
    el.addEventListener("touchcancel", off, { passive: false });
    el.addEventListener("mousedown", on);
    el.addEventListener("mouseup", off);
    el.addEventListener("mouseleave", off);
  }

  /* =========================================================
     Audio (WebAudio, no assets)
     ========================================================= */
  var actx = null, engOsc = null, engGain = null, engFilter = null;
  function unlockAudio() {
    if (actx) { if (actx.state === "suspended") { try { actx.resume(); } catch (e) {} } return; }
    try {
      var AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return;
      actx = new AC();
    } catch (e) { actx = null; }
  }
  function sfx(kind, vol) {
    if (!soundOn || !actx) return;
    var t = actx.currentTime;
    var o = actx.createOscillator(), g = actx.createGain();
    var v = (vol == null ? 0.06 : vol);
    if (kind === "fire") {
      o.type = "square"; o.frequency.setValueAtTime(880, t);
      o.frequency.exponentialRampToValueAtTime(180, t + 0.08);
      g.gain.setValueAtTime(v, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.09);
      o.connect(g).connect(actx.destination); o.start(t); o.stop(t + 0.1);
    } else if (kind === "boom") {
      o.type = "sawtooth"; o.frequency.setValueAtTime(160, t);
      o.frequency.exponentialRampToValueAtTime(40, t + 0.3);
      g.gain.setValueAtTime(v * 1.6, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.32);
      o.connect(g).connect(actx.destination); o.start(t); o.stop(t + 0.34);
    } else if (kind === "coin") {
      o.type = "triangle"; o.frequency.setValueAtTime(920, t);
      o.frequency.exponentialRampToValueAtTime(1500, t + 0.09);
      g.gain.setValueAtTime(v * 0.8, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.12);
      o.connect(g).connect(actx.destination); o.start(t); o.stop(t + 0.13);
    } else if (kind === "crash") {
      o.type = "square"; o.frequency.setValueAtTime(300, t);
      o.frequency.exponentialRampToValueAtTime(50, t + 0.4);
      g.gain.setValueAtTime(v * 1.4, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.42);
      o.connect(g).connect(actx.destination); o.start(t); o.stop(t + 0.44);
    }
  }
  function startEngine() {
    if (!soundOn || !actx || engOsc) return;
    try {
      engOsc = actx.createOscillator();
      engFilter = actx.createBiquadFilter();
      engGain = actx.createGain();
      engOsc.type = "sawtooth";
      engOsc.frequency.value = 70;
      engFilter.type = "lowpass";
      engFilter.frequency.value = 420;
      engGain.gain.value = 0.0;
      engOsc.connect(engFilter).connect(engGain).connect(actx.destination);
      engOsc.start();
      engGain.gain.setTargetAtTime(0.035, actx.currentTime, 0.3);
    } catch (e) { engOsc = null; }
  }
  function stopEngine() {
    if (!engOsc) return;
    try {
      engGain.gain.setTargetAtTime(0, actx.currentTime, 0.15);
      var osc = engOsc; engOsc = null;
      setTimeout(function () { try { osc.stop(); } catch (e) {} }, 500);
    } catch (e) { engOsc = null; }
  }
  function tuneEngine(speed, max) {
    if (!engOsc) return;
    var f = 62 + (speed / max) * 150;
    try {
      engOsc.frequency.setTargetAtTime(f, actx.currentTime, 0.08);
      engFilter.frequency.setTargetAtTime(340 + (speed / max) * 900, actx.currentTime, 0.1);
    } catch (e) {}
  }

  /* =========================================================
     Spawning
     ========================================================= */
  var CAR_COLORS = ["#d8dee8", "#3f7fd0", "#e0b03a", "#5b6472", "#8a4fd8", "#2fb27a", "#c8543c"];
  function laneCenter(i) { return G.laneCenters[i]; }

  function laneBusy(lane, y) {
    for (var i = 0; i < traffic.length; i++) {
      var c = traffic[i];
      if (c.lane === lane && Math.abs(c.y - y) < G.carH * 2.6) return true;
    }
    return false;
  }

  function spawnTraffic() {
    var lane = (Math.random() * LANES) | 0;
    var y = -G.carH - Math.random() * 260;
    var tries = 0;
    while (laneBusy(lane, y) && tries++ < 12) {
      lane = (Math.random() * LANES) | 0;
      y = -G.carH - Math.random() * 420;
    }
    var police = Math.random() < 0.12;
    traffic.push({
      lane: lane,
      x: laneCenter(lane) + (Math.random() - 0.5) * (G.laneW * 0.12),
      y: y,
      w: G.carW, h: G.carH,
      speed: (240 + Math.random() * 230) * (cfg ? cfg.level.speed : 1),
      color: police ? "#f2f5fa" : CAR_COLORS[(Math.random() * CAR_COLORS.length) | 0],
      police: police,
      wob: Math.random() * 6.28
    });
  }

  function spawnCoins() {
    var lane = (Math.random() * LANES) | 0;
    var n = 2 + ((Math.random() * 3) | 0);
    var y = -30;
    for (var i = 0; i < n; i++) {
      coins.push({ x: laneCenter(lane), y: y - i * 40, r: 11, ph: Math.random() * 6.28 });
    }
  }

  function burst(x, y, n, color, power) {
    var count = reduceMotion ? Math.max(2, (n / 2) | 0) : n;
    for (var i = 0; i < count; i++) {
      var a = Math.random() * Math.PI * 2, s = (0.3 + Math.random()) * (power || 160);
      parts.push({
        x: x, y: y, vx: Math.cos(a) * s, vy: Math.sin(a) * s,
        life: 0, max: 0.45 + Math.random() * 0.5,
        size: 2 + Math.random() * 4, color: color
      });
    }
  }

  /* =========================================================
     Run control
     ========================================================= */
  function startRun(m, lv) {
    mode = m; level = lv;
    cfg = { mode: m, level: lv };
    resetWorld(false);
    state = State.PLAY;
    hideAllScreens();
    document.getElementById("topbuttons").classList.add("show");
    showTouch(true);
    unlockAudio();
    if (soundOn) { startEngine(); }
  }

  function endRun(reason) {
    state = State.OVER;
    stopEngine();
    document.getElementById("topbuttons").classList.remove("show");
    showTouch(false);

    var gained = Math.floor(score);
    var record = gained > bestScore;
    if (record) { bestScore = gained; saveJSON(HS_KEY, bestScore); }

    if (!progress.best[level.id] || gained > progress.best[level.id]) progress.best[level.id] = gained;
    lastRankShown = gained;
    saveJSON("ve_lastrank_v1", gained);

    var cleared = false;
    if (level.target > 0 && gained >= level.target && level.id < LEVELS().length) {
      if (progress.unlocked < level.id + 1) { progress.unlocked = level.id + 1; cleared = true; }
    }
    saveJSON(PROG_KEY, progress);

    var title = document.getElementById("over-title");
    var sub = document.getElementById("over-sub");
    if (reason === "time") { title.textContent = "TIME UP"; sub.textContent = "Clock beat you to the line — score banked."; }
    else { title.textContent = "RUN OVER"; sub.textContent = "You ran out of hull. The coast wins this time."; }
    if (cleared) sub.textContent = "Level cleared — next stretch of coast unlocked.";

    document.getElementById("over-record").classList.toggle("show", record);
    document.getElementById("over-score").textContent = fmt(gained);
    document.getElementById("over-best").textContent = fmt(bestScore);
    document.getElementById("over-dist").textContent = Math.floor(distance) + " m";
    document.getElementById("over-kills").textContent = String(kills);
    document.getElementById("over-coins").textContent = String(coinCount);
    document.getElementById("over-time").textContent = Math.floor(runTime) + "s";

    updateStartStats();
    show("screen-over");
  }

  function toMenu() {
    state = State.ATTRACT;
    stopEngine();
    document.getElementById("topbuttons").classList.remove("show");
    showTouch(false);
    resetWorld(true);
    updateStartStats();
    show("screen-start");
  }

  function togglePause() {
    if (state === State.PLAY) {
      state = State.PAUSE;
      stopEngine();
      show("screen-pause");
    } else if (state === State.PAUSE) {
      state = State.PLAY;
      hideAllScreens();
      if (soundOn) startEngine();
    }
  }

  /* =========================================================
     Update
     ========================================================= */
  function update(dt) {
    var attract = (state === State.ATTRACT);

    if (attract) {
      player.speed = CRUISE * 0.9;
      autopilot(dt);
    } else {
      // ---- steering
      var steer = (input.left ? -1 : 0) + (input.right ? 1 : 0);
      var targetVx = steer * MAX_LATERAL;
      player.vx += (targetVx - player.vx) * Math.min(1, 9 * dt);
      player.x += player.vx * dt;
      var minX = G.roadLeft + player.w / 2 + 6;
      var maxX = G.roadRight - player.w / 2 - 6;
      if (player.x < minX) { player.x = minX; player.vx *= -0.2; }
      if (player.x > maxX) { player.x = maxX; player.vx *= -0.2; }
      player.tilt += ((player.vx / MAX_LATERAL) * 0.16 - player.tilt) * Math.min(1, 8 * dt);

      // ---- speed + nitro
      var boosting = input.nitro && nitro > 1;
      if (boosting) nitro = Math.max(0, nitro - 34 * dt);
      else nitro = Math.min(100, nitro + cfg.mode.nitroRate * dt);

      var maxSpeed = CRUISE * level.speed * (boosting ? 1.78 : 1) * (cfg.mode.id === "nitro" ? 1.12 : 1);
      var throttle = input.brake ? 0.52 : (input.accel ? 1.0 : 0.9);
      var target = maxSpeed * throttle;
      var accel = input.brake ? 3.4 : 1.6;
      player.speed += (target - player.speed) * Math.min(1, accel * dt);

      // ---- timer
      runTime += dt;
      if (cfg.mode.timeLimit > 0 && runTime >= cfg.mode.timeLimit) { endRun("time"); return; }

      // ---- hull / invuln
      if (player.invuln > 0) player.invuln = Math.max(0, player.invuln - dt);

      // ---- weapon
      fireCd -= dt;
      if (input.fire && fireCd <= 0) {
        fireCd = 0.145;
        bullets.push({ x: player.x, y: player.y - player.h * 0.5, vy: -1250, w: 5, h: 20, life: 0 });
        if (soundOn) sfx("fire", 0.045);
      }
    }

    // ---- score + distance
    score += player.speed * dt * 0.08 * ((input.nitro && nitro > 1 && !attract) ? 1.6 : 1);
    distance += player.speed * dt / 12;

    // ---- scroll
    roadScroll += player.speed * dt;
    sideScroll += player.speed * 0.5 * dt;

    // ---- traffic
    var difficulty = 1 + runTime / 70;
    var targetCars = Math.round((3 + 3.2 * level.density) * Math.min(difficulty, 2.6) * (cfg.mode.id === "combat" ? 1.3 : 1));
    targetCars = Math.min(targetCars, 15);
    while (traffic.length < targetCars) spawnTraffic();

    for (var i = traffic.length - 1; i >= 0; i--) {
      var c = traffic[i];
      c.y += (player.speed - c.speed) * dt;
      c.wob += dt * 1.4;
      c.x += Math.sin(c.wob) * 6 * dt;

      if (c.y - c.h / 2 > H + 60 || c.y + c.h < -520) { traffic.splice(i, 1); continue; }

      if (!attract && player.invuln <= 0) {
        if (Math.abs(c.x - player.x) < (c.w + player.w) / 2 * 0.86 &&
            Math.abs(c.y - player.y) < (c.h + player.h) / 2 * 0.88) {
          crash();
          if (state !== State.PLAY) return;
        }
      }
    }

    // ---- bullets
    for (var b = bullets.length - 1; b >= 0; b--) {
      var bl = bullets[b];
      bl.y += bl.vy * dt; bl.life += dt;
      var dead = bl.y < -30;
      if (!dead) {
        for (var k = traffic.length - 1; k >= 0; k--) {
          var t = traffic[k];
          if (Math.abs(t.x - bl.x) < (t.w + bl.w) / 2 && Math.abs(t.y - bl.y) < (t.h + bl.h) / 2) {
            burst(t.x, t.y, 16, "#ffb347", 220);
            burst(t.x, t.y, 8, "#ff5a3c", 160);
            traffic.splice(k, 1);
            kills++;
            score += 50 * cfg.mode.killMult;
            nitro = Math.min(100, nitro + 4);
            if (soundOn) sfx("boom", 0.05);
            if (!reduceMotion) shake = Math.min(6, shake + 2.5);
            dead = true;
            break;
          }
        }
      }
      if (dead) bullets.splice(b, 1);
    }

    // ---- coins
    if (!attract) {
      coinTimer -= dt;
      if (coinTimer <= 0) { coinTimer = 1.1 + Math.random() * 1.5; spawnCoins(); }
    }
    for (var ci = coins.length - 1; ci >= 0; ci--) {
      var co = coins[ci];
      co.y += player.speed * dt;
      co.ph += dt * 4;
      if (co.y > H + 40) { coins.splice(ci, 1); continue; }
      if (!attract && Math.abs(co.x - player.x) < (player.w / 2 + co.r) &&
          Math.abs(co.y - player.y) < (player.h / 2 + co.r)) {
        coins.splice(ci, 1);
        coinCount++;
        score += 25;
        nitro = Math.min(100, nitro + 2);
        burst(co.x, co.y, 6, "#ffd465", 90);
        if (soundOn) sfx("coin", 0.05);
      }
    }

    // ---- particles
    for (var p = parts.length - 1; p >= 0; p--) {
      var pt = parts[p];
      pt.life += dt;
      if (pt.life >= pt.max) { parts.splice(p, 1); continue; }
      pt.x += pt.vx * dt; pt.y += pt.vy * dt;
      pt.vx *= 0.94; pt.vy *= 0.94;
    }

    // ---- fx decay
    if (shake > 0) shake = Math.max(0, shake - dt * 14);
    if (flash > 0) flash = Math.max(0, flash - dt * 2.5);

    if (engOsc) tuneEngine(player.speed, CRUISE * 1.9);
    if (input.nitro && nitro > 1 && !attract && Math.random() < 0.6) {
      parts.push({
        x: player.x + (Math.random() - 0.5) * player.w * 0.6,
        y: player.y + player.h * 0.5,
        vx: (Math.random() - 0.5) * 40, vy: 220 + Math.random() * 160,
        life: 0, max: 0.28, size: 3 + Math.random() * 4, color: "#4fe8ff"
      });
    }
  }

  function autopilot(dt) {
    autopilotTimer -= dt;
    if (autopilotTimer <= 0) { autopilotTimer = 1.8 + Math.random() * 2.2; autopilotLane = (Math.random() * LANES) | 0; }
    var tx = laneCenter(autopilotLane);
    player.x += (tx - player.x) * Math.min(1, 1.6 * dt);
    player.tilt += ((-(tx - player.x) / G.laneW) * 0.1 - player.tilt) * Math.min(1, 4 * dt);
    traffic.forEach(function (c) {
      if (Math.abs(c.y - player.y) < G.carH * 2 && Math.abs(c.x - player.x) < G.carW * 1.1) {
        player.x += (player.x < c.x ? -1 : 1) * 60 * dt;
      }
    });
  }

  function crash() {
    hull--;
    player.invuln = 1.35;
    player.speed *= 0.45;
    burst(player.x, player.y, 20, "#ff8a3c", 240);
    burst(player.x, player.y, 10, "#ffffff", 180);
    flash = 0.9;
    if (!reduceMotion) shake = 12;
    if (soundOn) sfx("crash", 0.07);
    if (hull <= 0) endRun("crash");
  }

  /* =========================================================
     Render
     ========================================================= */
  function render() {
    var sx = 0, sy = 0;
    if (shake > 0 && !reduceMotion) {
      sx = (Math.random() - 0.5) * shake;
      sy = (Math.random() - 0.5) * shake;
    }
    ctx.save();
    ctx.translate(sx, sy);

    drawOcean();
    drawCity();
    drawRoad();
    drawRoadside();
    drawCoins();
    drawTraffic();
    drawBullets();

    if (state !== State.PAUSE && state !== State.OVER) drawPlayer();

    drawParticles();

    ctx.restore();

    if (flash > 0) {
      ctx.fillStyle = "rgba(255,255,255," + (flash * 0.35) + ")";
      ctx.fillRect(0, 0, W, H);
    }

    if (state === State.PLAY || state === State.PAUSE || state === State.OVER) drawHUD();

    ctx.fillStyle = "rgba(0,0,0,.28)";
    ctx.fillRect(0, 0, W, 3);
  }

  function drawOcean() {
    var left = G.roadLeft;
    var g = ctx.createLinearGradient(0, 0, left, 0);
    g.addColorStop(0, "#0a4f86");
    g.addColorStop(0.6, "#0f7fb5");
    g.addColorStop(1, "#1aa7c4");
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, left, H);

    // sun glow
    var sg = ctx.createRadialGradient(left * 0.5, H * 0.10, 8, left * 0.5, H * 0.10, Math.max(left, 120) * 0.9);
    sg.addColorStop(0, "rgba(255,214,150,.55)");
    sg.addColorStop(0.35, "rgba(255,160,90,.16)");
    sg.addColorStop(1, "rgba(255,160,90,0)");
    ctx.fillStyle = sg;
    ctx.fillRect(0, 0, left, H);

    // waves
    ctx.strokeStyle = "rgba(255,255,255,.14)";
    ctx.lineWidth = 2;
    var step = 46;
    var off = (sideScroll * 0.6) % step;
    for (var y = -step + off; y < H + step; y += step) {
      ctx.beginPath();
      for (var x = 0; x <= left; x += 18) {
        var yy = y + Math.sin((x * 0.05) + (y * 0.03)) * 3.5;
        if (x === 0) ctx.moveTo(x, yy); else ctx.lineTo(x, yy);
      }
      ctx.stroke();
    }
  }

  function drawCity() {
    var right = G.roadRight;
    var w = W - right;
    if (w <= 0) return;

    // sand strip
    var g = ctx.createLinearGradient(right, 0, W, 0);
    g.addColorStop(0, "#e2c98f");
    g.addColorStop(1, "#c9ab72");
    ctx.fillStyle = g;
    ctx.fillRect(right, 0, w, H);

    // ferris wheel
    drawFerris(right + w * 0.55, H * 0.22, Math.min(w * 0.34, 46));

    // buildings
    var spacing = 150;
    var off = (sideScroll * 0.75) % spacing;
    ctx.save();
    ctx.beginPath(); ctx.rect(right, 0, w, H); ctx.clip();
    for (var y = -spacing + off; y < H + spacing; y += spacing) {
      var idx = Math.round((y - off) / spacing);
      var seed = Math.abs((idx * 9301 + 49297) % 233280) / 233280;
      var bw = w * (0.35 + seed * 0.4);
      var bh = 54 + seed * 78;
      var bx = right + 6 + ((1 - seed) * (w - bw - 10));
      ctx.fillStyle = seed > 0.5 ? "rgba(226,206,168,.95)" : "rgba(210,186,146,.95)";
      rr(bx, y, bw, bh, 4); ctx.fill();
      ctx.fillStyle = "rgba(120,96,64,.5)";
      for (var wy = y + 8; wy < y + bh - 8; wy += 14) {
        for (var wx = bx + 6; wx < bx + bw - 8; wx += 14) {
          ctx.fillRect(wx, wy, 6, 7);
        }
      }
    }
    ctx.restore();
  }

  function drawFerris(cx, cy, r) {
    if (r < 12) return;
    var rot = (performance.now() / 5200) % (Math.PI * 2);
    ctx.save();
    ctx.globalAlpha = 0.85;
    ctx.strokeStyle = "#7a6a52";
    ctx.lineWidth = 3;
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.stroke();
    ctx.beginPath(); ctx.arc(cx, cy, r * 0.72, 0, Math.PI * 2); ctx.stroke();
    for (var i = 0; i < 12; i++) {
      var a = rot + (i / 12) * Math.PI * 2;
      ctx.beginPath();
      ctx.moveTo(cx, cy);
      ctx.lineTo(cx + Math.cos(a) * r, cy + Math.sin(a) * r);
      ctx.stroke();
      ctx.fillStyle = i % 3 === 0 ? "#ff6a1a" : "#1e3a5c";
      ctx.beginPath();
      ctx.arc(cx + Math.cos(a) * r, cy + Math.sin(a) * r, 3.6, 0, Math.PI * 2);
      ctx.fill();
    }
    ctx.fillStyle = "#7a6a52";
    ctx.beginPath(); ctx.arc(cx, cy, 3.5, 0, Math.PI * 2); ctx.fill();
    ctx.restore();
  }

  function drawRoad() {
    var l = G.roadLeft, r = G.roadRight, w = G.roadW;

    // asphalt
    var g = ctx.createLinearGradient(l, 0, r, 0);
    g.addColorStop(0, "#31363d");
    g.addColorStop(0.5, "#3b414a");
    g.addColorStop(1, "#31363d");
    ctx.fillStyle = g;
    ctx.fillRect(l, 0, w, H);

    // edge lines
    ctx.fillStyle = "#e8edf5";
    ctx.fillRect(l + 5, 0, 4, H);
    ctx.fillRect(r - 9, 0, 4, H);

    // lane dashes
    ctx.fillStyle = "rgba(240,244,250,.75)";
    var dash = 46, gap = 40, period = dash + gap;
    var off = roadScroll % period;
    for (var i = 1; i < LANES; i++) {
      var x = l + G.laneW * i - 2.5;
      for (var y = -period + off; y < H + period; y += period) {
        ctx.fillRect(x, y, 5, dash);
      }
    }

    // subtle speed streaks
    ctx.fillStyle = "rgba(255,255,255,.045)";
    var sp = 220, soff = (roadScroll * 1.6) % sp;
    for (var k = 0; k < LANES; k++) {
      var cx = G.laneCenters[k] - G.laneW * 0.12;
      ctx.fillRect(cx, soff, G.laneW * 0.24, 90);
    }
  }

  function drawRoadside() {
    var l = G.roadLeft, r = G.roadRight;

    // guardrails
    ctx.fillStyle = "rgba(210,220,235,.55)";
    ctx.fillRect(l - 10, 0, 4, H);
    ctx.fillRect(r + 6, 0, 4, H);

    var spacing = 92;
    var off = roadScroll % spacing;
    ctx.fillStyle = "rgba(180,192,210,.45)";
    for (var y = -spacing + off; y < H + spacing; y += spacing) {
      ctx.fillRect(l - 12, y, 8, 5);
      ctx.fillRect(r + 4, y, 8, 5);
    }

    // palms
    var ps = 190;
    var po = (roadScroll * 1.05) % ps;
    for (var py = -ps + po; py < H + ps; py += ps) {
      drawPalm(l - 34, py, 1);
      drawPalm(r + 34, py + ps * 0.5, -1);
    }
  }

  function drawPalm(x, y, dir) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(dir, 1);
    ctx.fillStyle = "#1f4d3a";
    ctx.fillRect(-2.5, -6, 5, 46);
    ctx.fillStyle = "#276b4a";
    for (var i = 0; i < 6; i++) {
      var a = (-Math.PI * 0.9) + (i / 5) * Math.PI * 0.85;
      ctx.save();
      ctx.translate(0, -6);
      ctx.rotate(a * 0.5);
      ctx.beginPath();
      ctx.ellipse(15, 0, 17, 4.4, 0, 0, Math.PI * 2);
      ctx.fill();
      ctx.restore();
    }
    ctx.restore();
  }

  function drawCoins() {
    ctx.save();
    for (var i = 0; i < coins.length; i++) {
      var c = coins[i];
      var wob = Math.abs(Math.sin(c.ph)) * 0.7 + 0.3;
      ctx.fillStyle = "rgba(0,0,0,.25)";
      ctx.beginPath(); ctx.ellipse(c.x + 2, c.y + 3, c.r * wob, c.r, 0, 0, Math.PI * 2); ctx.fill();
      ctx.fillStyle = "#ffce4a";
      ctx.beginPath(); ctx.ellipse(c.x, c.y, c.r * wob, c.r, 0, 0, Math.PI * 2); ctx.fill();
      ctx.strokeStyle = "#c98f12"; ctx.lineWidth = 1.6; ctx.stroke();
      ctx.fillStyle = "rgba(255,255,255,.5)";
      ctx.beginPath(); ctx.ellipse(c.x - c.r * 0.25 * wob, c.y - c.r * 0.3, c.r * 0.22 * wob, c.r * 0.3, 0, 0, Math.PI * 2); ctx.fill();
    }
    ctx.restore();
  }

  function drawCar(x, y, w, h, color, opt) {
    opt = opt || {};
    ctx.save();
    ctx.translate(x, y);
    if (opt.tilt) ctx.rotate(opt.tilt);

    ctx.fillStyle = "rgba(0,0,0,.34)";
    rr(-w / 2 + 2, -h / 2 + 4, w, h, 9); ctx.fill();

    var g = ctx.createLinearGradient(-w / 2, 0, w / 2, 0);
    g.addColorStop(0, shade(color, -0.28));
    g.addColorStop(0.45, color);
    g.addColorStop(1, shade(color, -0.3));
    ctx.fillStyle = g;
    rr(-w / 2, -h / 2, w, h, 9); ctx.fill();
    ctx.strokeStyle = "rgba(255,255,255,.18)"; ctx.lineWidth = 1.4; ctx.stroke();

    // windshield
    ctx.fillStyle = "rgba(14,22,36,.8)";
    rr(-w / 2 + 5, -h * 0.30, w - 10, h * 0.20, 4); ctx.fill();
    // roof
    ctx.fillStyle = "rgba(255,255,255,.07)";
    rr(-w / 2 + 5, -h * 0.06, w - 10, h * 0.20, 4); ctx.fill();
    // rear window
    ctx.fillStyle = "rgba(14,22,36,.6)";
    rr(-w / 2 + 6, h * 0.17, w - 12, h * 0.15, 4); ctx.fill();

    // wheels
    ctx.fillStyle = "#0b0e13";
    ctx.fillRect(-w / 2 - 2.5, -h * 0.33, 5, h * 0.19);
    ctx.fillRect(w / 2 - 2.5, -h * 0.33, 5, h * 0.19);
    ctx.fillRect(-w / 2 - 2.5, h * 0.14, 5, h * 0.19);
    ctx.fillRect(w / 2 - 2.5, h * 0.14, 5, h * 0.19);

    // lights
    ctx.fillStyle = "rgba(255,246,214,.9)";
    ctx.fillRect(-w / 2 + 5, -h / 2 + 2, w * 0.2, 3.5);
    ctx.fillRect(w / 2 - 5 - w * 0.2, -h / 2 + 2, w * 0.2, 3.5);
    ctx.fillStyle = "rgba(255,60,60,.85)";
    ctx.fillRect(-w / 2 + 5, h / 2 - 5, w * 0.2, 3.5);
    ctx.fillRect(w / 2 - 5 - w * 0.2, h / 2 - 5, w * 0.2, 3.5);

    if (opt.police) {
      ctx.fillStyle = "rgba(40,90,220,.9)";
      ctx.fillRect(-w * 0.3, -h * 0.05, w * 0.24, 7);
      ctx.fillStyle = "rgba(240,60,60,.9)";
      ctx.fillRect(w * 0.06, -h * 0.05, w * 0.24, 7);
    }
    if (opt.weapon) {
      ctx.fillStyle = "#2b3440";
      rr(-3, -h / 2 - 12, 6, 14, 2); ctx.fill();
      ctx.fillStyle = "#556070";
      ctx.fillRect(-2, -h / 2 - 12, 4, 4);
    }
    ctx.restore();
  }

  function shade(hex, amt) {
    var c = hex.replace("#", "");
    if (c.length === 3) c = c[0] + c[0] + c[1] + c[1] + c[2] + c[2];
    var r = parseInt(c.substr(0, 2), 16), g = parseInt(c.substr(2, 2), 16), b = parseInt(c.substr(4, 2), 16);
    function f(v) { return Math.max(0, Math.min(255, Math.round(v + (amt < 0 ? v * amt : (255 - v) * amt)))); }
    return "rgb(" + f(r) + "," + f(g) + "," + f(b) + ")";
  }

  function drawTraffic() {
    for (var i = 0; i < traffic.length; i++) {
      var c = traffic[i];
      drawCar(c.x, c.y, c.w, c.h, c.color, { police: c.police });
    }
  }

  function drawBullets() {
    ctx.save();
    for (var i = 0; i < bullets.length; i++) {
      var b = bullets[i];
      ctx.fillStyle = "rgba(255,190,90,.35)";
      rr(b.x - b.w, b.y - 6, b.w * 2, b.h + 14, 4); ctx.fill();
      ctx.fillStyle = "#ffd76a";
      rr(b.x - b.w / 2, b.y - b.h / 2, b.w, b.h, 2.5); ctx.fill();
      ctx.fillStyle = "#fff6d8";
      ctx.fillRect(b.x - 1, b.y - b.h / 2 + 2, 2, b.h - 4);
    }
    ctx.restore();
  }

  function drawPlayer() {
    var boosting = input.nitro && nitro > 1;
    if (boosting) {
      ctx.save();
      var fl = 26 + Math.random() * 22;
      var g = ctx.createLinearGradient(0, player.y + player.h * 0.5, 0, player.y + player.h * 0.5 + fl);
      g.addColorStop(0, "rgba(120,240,255,.95)");
      g.addColorStop(1, "rgba(60,140,255,0)");
      ctx.fillStyle = g;
      ctx.beginPath();
      ctx.moveTo(player.x - player.w * 0.3, player.y + player.h * 0.48);
      ctx.lineTo(player.x + player.w * 0.3, player.y + player.h * 0.48);
      ctx.lineTo(player.x, player.y + player.h * 0.5 + fl);
      ctx.closePath(); ctx.fill();
      ctx.restore();
    }
    drawCar(player.x, player.y, player.w, player.h, "#e2231a", { tilt: player.tilt, weapon: true });
  }

  function drawParticles() {
    for (var i = 0; i < parts.length; i++) {
      var p = parts[i];
      var a = 1 - (p.life / p.max);
      ctx.globalAlpha = Math.max(0, a);
      ctx.fillStyle = p.color;
      ctx.beginPath(); ctx.arc(p.x, p.y, p.size * (0.5 + a * 0.8), 0, Math.PI * 2); ctx.fill();
    }
    ctx.globalAlpha = 1;
  }

  /* ---------------- HUD ---------------- */
  function drawHUD() {
    var pad = 16;
    ctx.save();
    ctx.textBaseline = "top";

    // score
    ctx.font = "800 30px Orbitron, sans-serif";
    ctx.fillStyle = "#ffffff";
    ctx.fillText(fmt(Math.floor(score)), pad, pad);
    ctx.font = "700 12px Inter, sans-serif";
    ctx.fillStyle = "rgba(180,198,222,.9)";
    ctx.fillText("BEST " + fmt(bestScore), pad, pad + 36);

    // hull pips
    var hy = pad + 58;
    ctx.fillText("HULL", pad, hy);
    for (var i = 0; i < cfg.mode.hull; i++) {
      ctx.fillStyle = i < hull ? "#ff4d5e" : "rgba(255,77,94,.22)";
      rr(pad + 42 + i * 16, hy - 1, 11, 12, 3); ctx.fill();
    }

    // nitro bar
    var ny = pad + 80;
    ctx.fillStyle = "rgba(180,198,222,.9)";
    ctx.fillText("NITRO", pad, ny);
    ctx.fillStyle = "rgba(255,255,255,.12)";
    rr(pad + 52, ny + 2, 120, 9, 4); ctx.fill();
    var ng = ctx.createLinearGradient(pad + 52, 0, pad + 172, 0);
    ng.addColorStop(0, "#16d3b6"); ng.addColorStop(1, "#4fe8ff");
    ctx.fillStyle = ng;
    rr(pad + 52, ny + 2, Math.max(0, 120 * (nitro / 100)), 9, 4); ctx.fill();

    // level / mode
    ctx.textAlign = "center";
    ctx.font = "800 15px Orbitron, sans-serif";
    ctx.fillStyle = "#ffffff";
    ctx.fillText("LEVEL " + level.id + " \u00B7 " + level.name, W / 2, pad);
    ctx.font = "700 11px Inter, sans-serif";
    ctx.fillStyle = "rgba(180,198,222,.85)";
    ctx.fillText(mode.icon + " " + mode.name, W / 2, pad + 22);

    // right read-out
    ctx.textAlign = "right";
    ctx.font = "800 18px Orbitron, sans-serif";
    if (cfg.mode.timeLimit > 0) {
      var left = Math.max(0, Math.ceil(cfg.mode.timeLimit - runTime));
      ctx.fillStyle = left <= 10 ? "#ff6a6a" : "#ffffff";
      ctx.fillText(left + "s", W - pad, 66);
    } else {
      ctx.fillStyle = "#ffffff";
      ctx.fillText(Math.floor(distance) + " m", W - pad, 66);
    }
    ctx.font = "700 12px Inter, sans-serif";
    ctx.fillStyle = "rgba(180,198,222,.9)";
    ctx.fillText(Math.round(player.speed / 6) + " KM/H", W - pad, 92);
    ctx.fillText("BEST " + fmt(bestScore), W - pad, 110);

    if (state === State.OVER) {
      ctx.fillStyle = "rgba(4,8,15,.35)";
      ctx.fillRect(0, 0, W, H);
    }
    ctx.restore();
  }

  function fmt(n) {
    return String(Math.floor(n)).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
  }

  /* =========================================================
     Screens
     ========================================================= */
  var SCREENS = ["screen-start", "screen-modes", "screen-levels", "screen-pause", "screen-over"];
  function hideAllScreens() {
    SCREENS.forEach(function (id) { document.getElementById(id).classList.remove("show"); });
  }
  function show(id) {
    hideAllScreens();
    document.getElementById(id).classList.add("show");
  }

  function showTouch(on) {
    document.getElementById("touch").classList.toggle("show", !!on && COARSE);
  }

  function updateStartStats() {
    document.getElementById("hs-start").textContent = fmt(bestScore);
    document.getElementById("lv-start").textContent = progress.unlocked + " / " + LEVELS().length;
    document.getElementById("rk-start").textContent = lastRankShown > 0 ? fmt(lastRankShown) : "\u2014";
  }

  var selectedMode = null;

  function openModes() {
    state = State.MODES;
    hideAllScreens();
    document.getElementById("screen-modes").classList.add("show");
    buildModes();
  }

  function buildModes() {
    var wrap = document.getElementById("modes-wrap");
    wrap.innerHTML = "";
    MODES.forEach(function (m) {
      var b = document.createElement("button");
      b.type = "button";
      b.className = "mode-card";
      b.innerHTML = "<b>" + m.icon + " " + m.name + "</b><span>" + m.desc + "</span>";
      b.addEventListener("click", function () { selectedMode = m; openLevels(); });
      wrap.appendChild(b);
    });
  }

  function openLevels() {
    state = State.LEVELS;
    hideAllScreens();
    document.getElementById("screen-levels").classList.add("show");
    document.getElementById("levels-mode").textContent =
      (selectedMode ? selectedMode.name : "ENDLESS") + " \u2014 choose a stretch of coast";
    buildLevels();
  }

  function buildLevels() {
    var wrap = document.getElementById("levels-wrap");
    wrap.innerHTML = "";
    var lv = LEVELS();
    lv.forEach(function (l, idx) {
      var unlocked = (idx + 1) <= progress.unlocked;
      var b = document.createElement("button");
      b.type = "button";
      b.className = "mode-card" + (unlocked ? "" : " locked");
      var best = progress.best[l.id] || 0;
      var head = unlocked ? "LEVEL " + l.id + " \u00B7 " + l.name : "\uD83D\uDD12 LEVEL " + l.id + " \u00B7 " + l.name;
      var tail = unlocked
        ? "<em>BEST " + fmt(best) + (l.target > 0 ? " \u00B7 CLEAR " + fmt(l.target) : " \u00B7 FINAL") + "</em>"
        : "<em class='lock'>LOCKED \u2014 clear earlier levels</em>";
      b.innerHTML = "<b>" + head + "</b><span>" + l.sub + "</span>" + tail;
      if (unlocked) {
        b.addEventListener("click", function () { startRun(selectedMode || MODES[0], l); });
      }
      wrap.appendChild(b);
    });
  }

  /* =========================================================
     Wire the DOM
     ========================================================= */
  function on(id, ev, fn) {
    var el = document.getElementById(id);
    if (el) el.addEventListener(ev, fn);
  }

  on("btn-start", "click", function () { unlockAudio(); openModes(); });
  on("btn-modes-back", "click", toMenu);
  on("btn-levels-back", "click", openModes);
  on("btn-resume", "click", togglePause);
  on("btn-restart", "click", function () { startRun(mode, level); });
  on("btn-quit", "click", toMenu);
  on("btn-again", "click", function () { startRun(mode, level); });
  on("btn-change-mode", "click", openModes);
  on("btn-menu", "click", toMenu);
  on("btn-pause", "click", togglePause);
  on("btn-sound", "click", function () {
    soundOn = !soundOn;
    prefs.uiSounds = soundOn;
    saveJSON(PREFS_KEY, prefs);
    document.getElementById("btn-sound").innerHTML = soundOn ? "&#128266;" : "&#128263;";
    if (soundOn) { unlockAudio(); if (state === State.PLAY) startEngine(); } else { stopEngine(); }
  });

  bindHold(document.getElementById("t-left"), "left");
  bindHold(document.getElementById("t-right"), "right");
  bindHold(document.getElementById("t-fire"), "fire");
  bindHold(document.getElementById("t-nitro"), "nitro");

  var COARSE = false;
  try {
    COARSE = !!(window.matchMedia && window.matchMedia("(hover: none) and (pointer: coarse)").matches);
  } catch (e) { COARSE = false; }
  if (COARSE) showTouch(false);

  /* =========================================================
     Boot + loop
     ========================================================= */
  document.getElementById("btn-sound").innerHTML = soundOn ? "&#128266;" : "&#128263;";
  resize();
  cfg = { mode: MODES[0], level: LEVELS()[0] };
  mode = MODES[0];
  level = LEVELS()[0];
  resetWorld(true);
  updateStartStats();

  var last = performance.now();
  function loop(now) {
    var dt = (now - last) / 1000;
    last = now;
    if (dt > 0.05) dt = 0.05;

    if (state === State.PLAY || state === State.ATTRACT) {
      update(dt);
    } else if (state === State.OVER) {
      // keep particles alive for a moment after the run ends
      for (var p = parts.length - 1; p >= 0; p--) {
        var pt = parts[p]; pt.life += dt;
        if (pt.life >= pt.max) { parts.splice(p, 1); continue; }
        pt.x += pt.vx * dt; pt.y += pt.vy * dt;
        pt.vx *= 0.94; pt.vy *= 0.94;
      }
      if (shake > 0) shake = Math.max(0, shake - dt * 14);
      if (flash > 0) flash = Math.max(0, flash - dt * 2.5);
    }

    render();
    requestAnimationFrame(loop);
  }
  requestAnimationFrame(loop);
})();
