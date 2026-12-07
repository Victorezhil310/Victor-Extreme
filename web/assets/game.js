/* VICTOR EXTREME — playable coastal combat racer (pseudo-3D behind-car view)
   Endless highway, live traffic, dual cannons, nitro, coins + gems, police,
   helicopter, coastal city backdrop. Full start -> mode -> level -> play -> over flow. */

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
     Content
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
    { id: "combat",  name: "COMBAT RUN",      icon: "\uD83D\uDD2B",       desc: "Heavy traffic and hot cannons. Every takedown pays double.", timeLimit: 0, nitroRate: 8,  killMult: 2.0, hull: 3 },
    { id: "nitro",   name: "NITRO RUSH",      icon: "\u26A1",             desc: "Faster world, rapid nitro recharge. Hold the line.", timeLimit: 0, nitroRate: 20, killMult: 1.0, hull: 2 }
  ];

  /* =========================================================
     Canvas + projection
     ========================================================= */
  var canvas = document.getElementById("game");
  var ctx = canvas.getContext("2d");
  var W = 0, H = 0, DPR = 1;

  var LANES = 4;
  var CRUISE = 120;            // world units / second at level 1 (road scroll)
  var FOCAL = 300;             // perspective focal length
  var PLAYER_Z = 14;           // player distance from camera
  var State = { ATTRACT: "attract", MODES: "modes", LEVELS: "levels", PLAY: "play", PAUSE: "pause", OVER: "over" };
  var state = State.ATTRACT;

  var proj = { horizonY: 0, roadHalf: 0 };

  function resize() {
    DPR = Math.min(window.devicePixelRatio || 1, 2);
    W = canvas.clientWidth || window.innerWidth;
    H = canvas.clientHeight || window.innerHeight;
    canvas.width = Math.max(1, Math.floor(W * DPR));
    canvas.height = Math.max(1, Math.floor(H * DPR));
    ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
    proj.horizonY = H * 0.42;
    proj.roadHalf = W * 0.46;
  }
  window.addEventListener("resize", resize);
  window.addEventListener("orientationchange", function () { setTimeout(resize, 250); });

  function project(z, laneX) {
    var scale = FOCAL / (FOCAL + z);
    return {
      x: W / 2 + laneX * proj.roadHalf * scale,
      y: proj.horizonY + (H - proj.horizonY) * scale,
      s: scale
    };
  }

  function laneCenterX(i) {
    // i in [0, LANES-1] -> laneX in [-1, 1]
    var half = (LANES - 1) / 2;
    return (i - half) / half;
  }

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

  /* =========================================================
     World state
     ========================================================= */
  var player, traffic, bullets, coins, gems, parts, explosions, cfg;
  var distance, score, kills, coinCount, gemCount, runTime, hull, nitro, shake;
  var fireCd, coinTimer, autopilotTimer, autopilotLane, flash, scrollZ;
  var mode = MODES[0], level = LEVELS()[0];
  var heli = { x: 0.35, y: 0, z: 600, ph: 0 };

  function resetWorld(attract) {
    scrollZ = 0; distance = 0; score = 0; kills = 0;
    coinCount = 0; gemCount = 0; runTime = 0;
    hull = cfg ? cfg.mode.hull : 3;
    nitro = 100; shake = 0; flash = 0;
    fireCd = 0; coinTimer = 0.6; autopilotTimer = 0; autopilotLane = 1;
    traffic = []; bullets = []; coins = []; gems = []; parts = []; explosions = [];
    player = {
      x: laneCenterX(1),
      z: PLAYER_Z,
      speed: attract ? CRUISE : CRUISE * 0.6,
      vx: 0, invuln: attract ? 999 : 1.0, tilt: 0
    };
    heli.ph = Math.random() * 6.28;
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
     Audio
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
    } else if (kind === "boom") {
      o.type = "sawtooth"; o.frequency.setValueAtTime(160, t);
      o.frequency.exponentialRampToValueAtTime(40, t + 0.3);
      g.gain.setValueAtTime(v * 1.6, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.32);
    } else if (kind === "coin") {
      o.type = "triangle"; o.frequency.setValueAtTime(920, t);
      o.frequency.exponentialRampToValueAtTime(1500, t + 0.09);
      g.gain.setValueAtTime(v * 0.8, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.12);
    } else if (kind === "gem") {
      o.type = "triangle"; o.frequency.setValueAtTime(1100, t);
      o.frequency.exponentialRampToValueAtTime(2200, t + 0.12);
      g.gain.setValueAtTime(v * 0.9, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.16);
    } else if (kind === "crash") {
      o.type = "square"; o.frequency.setValueAtTime(300, t);
      o.frequency.exponentialRampToValueAtTime(50, t + 0.4);
      g.gain.setValueAtTime(v * 1.4, t); g.gain.exponentialRampToValueAtTime(0.0001, t + 0.42);
    }
    o.connect(g).connect(actx.destination); o.start(t); o.stop(t + 0.45);
  }
  function startEngine() {
    if (!soundOn || !actx || engOsc) return;
    try {
      engOsc = actx.createOscillator();
      engFilter = actx.createBiquadFilter();
      engGain = actx.createGain();
      engOsc.type = "sawtooth"; engOsc.frequency.value = 70;
      engFilter.type = "lowpass"; engFilter.frequency.value = 420;
      engGain.gain.value = 0;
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
  var CAR_COLORS = ["#d8dee8", "#3f7fd0", "#e0b03a", "#5b6472", "#8a4fd8", "#2fb27a", "#c8543c", "#2a3142"];

  function laneBusy(lane, z, within) {
    for (var i = 0; i < traffic.length; i++) {
      var c = traffic[i];
      if (c.lane === lane && Math.abs(c.z - z) < within) return true;
    }
    return false;
  }

  function spawnTraffic() {
    var lane = (Math.random() * LANES) | 0;
    var z = 700 + Math.random() * 400;
    var tries = 0;
    while (laneBusy(lane, z, 70) && tries++ < 12) {
      lane = (Math.random() * LANES) | 0;
      z = 700 + Math.random() * 500;
    }
    var police = Math.random() < 0.14;
    traffic.push({
      lane: lane, x: laneCenterX(lane), z: z,
      speed: (40 + Math.random() * 55) * (cfg ? cfg.level.speed : 1),
      color: police ? "#f2f5fa" : CAR_COLORS[(Math.random() * CAR_COLORS.length) | 0],
      police: police, wob: Math.random() * 6.28
    });
  }

  function spawnCoinLine() {
    var lane = (Math.random() * LANES) | 0;
    var n = 2 + ((Math.random() * 3) | 0);
    var z = 600;
    var isGem = Math.random() < 0.12;
    for (var i = 0; i < n; i++) {
      if (isGem && i === (n >> 1)) gems.push({ x: laneCenterX(lane), z: z + i * 22, ph: Math.random() * 6.28 });
      else coins.push({ x: laneCenterX(lane), z: z + i * 22, ph: Math.random() * 6.28 });
    }
  }

  function spawnGem() {
    var lane = (Math.random() * LANES) | 0;
    gems.push({ x: laneCenterX(lane), z: 650 + Math.random() * 200, ph: Math.random() * 6.28 });
  }

  function burst(laneX, z, n, color, power) {
    var count = reduceMotion ? Math.max(2, (n / 2) | 0) : n;
    for (var i = 0; i < count; i++) {
      var a = Math.random() * Math.PI * 2, s = (0.3 + Math.random()) * (power || 160);
      parts.push({
        x: laneX, y: z, vx: Math.cos(a) * s, vy: Math.sin(a) * s,
        life: 0, max: 0.45 + Math.random() * 0.5,
        size: 2 + Math.random() * 4, color: color
      });
    }
  }

  function explode(laneX, z) {
    explosions.push({ x: laneX, z: z, life: 0, max: 0.6 });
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
    showHUD(true);
    unlockAudio();
    if (soundOn) startEngine();
  }

  function endRun(reason) {
    state = State.OVER;
    stopEngine();
    showHUD(false);

    var gained = Math.floor(score);
    var record = gained > bestScore;
    if (record) { bestScore = gained; saveJSON(HS_KEY, bestScore); }

    if (!progress.best[level.id] || gained > progress.best[level.id]) progress.best[level.id] = gained;
    lastRank = gained;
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
    document.getElementById("over-gems").textContent = String(gemCount);
    document.getElementById("over-time").textContent = Math.floor(runTime) + "s";

    updateStartStats();
    show("screen-over");
  }

  function toMenu() {
    state = State.ATTRACT;
    stopEngine();
    showHUD(false);
    resetWorld(true);
    updateStartStats();
    show("screen-start");
  }

  function togglePause() {
    if (state === State.PLAY) {
      state = State.PAUSE; stopEngine(); show("screen-pause");
    } else if (state === State.PAUSE) {
      state = State.PLAY; hideAllScreens(); if (soundOn) startEngine();
    }
  }

  /* =========================================================
     Update
     ========================================================= */
  function update(dt) {
    var attract = (state === State.ATTRACT);

    if (attract) {
      player.speed = CRUISE * 1.0;
      autopilot(dt);
    } else {
      // steering (laneX space)
      var steer = (input.left ? -1 : 0) + (input.right ? 1 : 0);
      var maxLat = 1.6;
      var targetVx = steer * maxLat;
      player.vx += (targetVx - player.vx) * Math.min(1, 9 * dt);
      player.x += player.vx * dt;
      var limit = 1 - 0.18;
      if (player.x < -limit) { player.x = -limit; player.vx *= -0.2; }
      if (player.x > limit) { player.x = limit; player.vx *= -0.2; }
      player.tilt += ((player.vx / maxLat) * 0.12 - player.tilt) * Math.min(1, 8 * dt);

      var boosting = input.nitro && nitro > 1;
      if (boosting) nitro = Math.max(0, nitro - 34 * dt);
      else nitro = Math.min(100, nitro + cfg.mode.nitroRate * dt);

      var maxSpeed = CRUISE * level.speed * (boosting ? 1.8 : 1) * (cfg.mode.id === "nitro" ? 1.12 : 1);
      var throttle = input.brake ? 0.5 : (input.accel ? 1.0 : 0.9);
      var target = maxSpeed * throttle;
      var accel = input.brake ? 3.2 : 1.6;
      player.speed += (target - player.speed) * Math.min(1, accel * dt);

      runTime += dt;
      if (cfg.mode.timeLimit > 0 && runTime >= cfg.mode.timeLimit) { endRun("time"); return; }

      if (player.invuln > 0) player.invuln = Math.max(0, player.invuln - dt);

      fireCd -= dt;
      if (input.fire && fireCd <= 0) {
        fireCd = 0.16;
        bullets.push({ x: player.x - 0.16, z: player.z - 2, vz: 520, life: 0 });
        bullets.push({ x: player.x + 0.16, z: player.z - 2, vz: 520, life: 0 });
        if (soundOn) sfx("fire", 0.05);
      }
    }

    score += player.speed * dt * 0.55 * ((input.nitro && nitro > 1 && !attract) ? 1.6 : 1);
    distance += player.speed * dt * 0.9;
    scrollZ += player.speed * dt;

    // traffic
    var difficulty = 1 + runTime / 60;
    var targetCars = Math.round((5 + 4 * level.density) * Math.min(difficulty, 2.6) * (cfg.mode.id === "combat" ? 1.3 : 1));
    targetCars = Math.min(targetCars, 18);
    while (traffic.length < targetCars) spawnTraffic();

    for (var i = traffic.length - 1; i >= 0; i--) {
      var c = traffic[i];
      c.z -= (player.speed - c.speed) * dt;
      c.wob += dt * 1.4;
      if (c.z < -60) { traffic.splice(i, 1); continue; }

      if (!attract && player.invuln <= 0) {
        if (Math.abs(c.z - player.z) < 14 && Math.abs(c.x - player.x) < 0.42) {
          crash();
          if (state !== State.PLAY) return;
        }
      }
    }

    // bullets
    for (var b = bullets.length - 1; b >= 0; b--) {
      var bl = bullets[b];
      bl.z += bl.vz * dt; bl.life += dt;
      var dead = bl.z > 1400 || bl.life > 2.5;
      if (!dead) {
        for (var k = traffic.length - 1; k >= 0; k--) {
          var t = traffic[k];
          if (Math.abs(t.z - bl.z) < 16 && Math.abs(t.x - bl.x) < 0.32) {
            explode(t.x, t.z);
            burst(t.x, t.z, 18, "#ffb347", 220);
            burst(t.x, t.z, 9, "#ff5a3c", 160);
            traffic.splice(k, 1);
            kills++;
            score += 50 * cfg.mode.killMult;
            nitro = Math.min(100, nitro + 4);
            if (soundOn) sfx("boom", 0.05);
            if (!reduceMotion) shake = Math.min(5, shake + 2);
            dead = true;
            break;
          }
        }
      }
      if (dead) bullets.splice(b, 1);
    }

    // coins / gems
    if (!attract) {
      coinTimer -= dt;
      if (coinTimer <= 0) {
        coinTimer = 0.8 + Math.random() * 1.1;
        if (Math.random() < 0.85) spawnCoinLine(); else spawnGem();
      }
    }
    function pickupLoop(arr, isGem) {
      for (var ci = arr.length - 1; ci >= 0; ci--) {
        var co = arr[ci];
        co.z -= player.speed * dt;
        co.ph += dt * 4;
        if (co.z < -40) { arr.splice(ci, 1); continue; }
        if (!attract && Math.abs(co.z - player.z) < 12 && Math.abs(co.x - player.x) < 0.34) {
          arr.splice(ci, 1);
          if (isGem) { gemCount++; score += 100; if (soundOn) sfx("gem", 0.05); burst(co.x, co.z, 10, "#c068ff", 140); }
          else { coinCount++; score += 25; nitro = Math.min(100, nitro + 1.5); if (soundOn) sfx("coin", 0.05); burst(co.x, co.z, 6, "#ffd465", 90); }
        }
      }
    }
    pickupLoop(coins, false);
    pickupLoop(gems, true);

    // particles (screen-space-ish)
    for (var p = parts.length - 1; p >= 0; p--) {
      var pt = parts[p];
      pt.life += dt;
      if (pt.life >= pt.max) { parts.splice(p, 1); continue; }
      pt.x += pt.vx * dt * 0.001; pt.y += pt.vy * dt * 0.05;
      pt.vx *= 0.94; pt.vy *= 0.94;
    }

    // explosions
    for (var e = explosions.length - 1; e >= 0; e--) {
      explosions[e].life += dt;
      if (explosions[e].life >= explosions[e].max) explosions.splice(e, 1);
    }

    // helicopter hover
    heli.ph += dt * 0.6;

    // fx decay
    if (shake > 0) shake = Math.max(0, shake - dt * 14);
    if (flash > 0) flash = Math.max(0, flash - dt * 2.5);

    if (engOsc) tuneEngine(player.speed, CRUISE * 1.9);

    if (input.nitro && nitro > 1 && !attract) {
      for (var n = 0; n < 2; n++) {
        parts.push({
          x: player.x + (n === 0 ? -0.16 : 0.16),
          y: player.z + 4,
          vx: (Math.random() - 0.5) * 30, vy: 180 + Math.random() * 140,
          life: 0, max: 0.26, size: 3 + Math.random() * 4, color: "#4fe8ff"
        });
      }
    }
  }

  function autopilot(dt) {
    autopilotTimer -= dt;
    if (autopilotTimer <= 0) { autopilotTimer = 1.8 + Math.random() * 2.2; autopilotLane = (Math.random() * LANES) | 0; }
    var tx = laneCenterX(autopilotLane);
    player.x += (tx - player.x) * Math.min(1, 1.6 * dt);
    player.tilt += ((-(tx - player.x)) * 0.06 - player.tilt) * Math.min(1, 4 * dt);
    for (var i = 0; i < traffic.length; i++) {
      var c = traffic[i];
      if (Math.abs(c.z - player.z) < 30 && Math.abs(c.x - player.x) < 0.35) {
        player.x += (player.x < c.x ? -1 : 1) * 0.8 * dt;
      }
    }
  }

  function crash() {
    hull--;
    player.invuln = 1.35;
    player.speed *= 0.45;
    explode(player.x, player.z - 4);
    burst(player.x, player.z, 22, "#ff8a3c", 240);
    burst(player.x, player.z, 11, "#ffffff", 180);
    flash = 0.9;
    if (!reduceMotion) shake = 10;
    if (soundOn) sfx("crash", 0.07);
    if (hull <= 0) endRun("crash");
  }

  /* =========================================================
     Render — pseudo-3D behind-car
     ========================================================= */
  function render() {
    var sx = 0, sy = 0;
    if (shake > 0 && !reduceMotion) { sx = (Math.random() - 0.5) * shake; sy = (Math.random() - 0.5) * shake; }
    ctx.save();
    ctx.translate(sx, sy);

    drawSky();
    drawOcean();
    drawCityBackdrop();
    drawHelicopter();
    drawRoad();
    drawRoadside();

    // gather world objects for depth sort
    var objs = [];
    for (var i = 0; i < traffic.length; i++) {
      var c = traffic[i]; if (c.z > -20 && c.z < 1500) objs.push({ kind: "car", z: c.z, ref: c });
    }
    for (var ci = 0; ci < coins.length; ci++) { var co = coins[ci]; if (co.z > -20 && co.z < 1500) objs.push({ kind: "coin", z: co.z, ref: co }); }
    for (var gi = 0; gi < gems.length; gi++) { var gm = gems[gi]; if (gm.z > -20 && gm.z < 1500) objs.push({ kind: "gem", z: gm.z, ref: gm }); }
    for (var bi = 0; bi < bullets.length; bi++) { var bl = bullets[bi]; if (bl.z > -20 && bl.z < 1500) objs.push({ kind: "bullet", z: bl.z, ref: bl }); }
    for (var ei = 0; ei < explosions.length; ei++) { var ex = explosions[ei]; if (ex.z > -20 && ex.z < 1500) objs.push({ kind: "boom", z: ex.z, ref: ex }); }
    objs.sort(function (a, b) { return b.z - a.z; });
    for (var o = 0; o < objs.length; o++) {
      var it = objs[o];
      if (it.kind === "car") drawTrafficCar(it.ref);
      else if (it.kind === "coin") drawCoin(it.ref);
      else if (it.kind === "gem") drawGem(it.ref);
      else if (it.kind === "bullet") drawBullet(it.ref);
      else if (it.kind === "boom") drawExplosion(it.ref);
    }

    if (state !== State.PAUSE && state !== State.OVER) drawPlayer();

    drawParticles();
    ctx.restore();

    if (flash > 0) { ctx.fillStyle = "rgba(255,255,255," + (flash * 0.35) + ")"; ctx.fillRect(0, 0, W, H); }

    updateHUD();
  }

  function drawSky() {
    var g = ctx.createLinearGradient(0, 0, 0, proj.horizonY);
    g.addColorStop(0, "#6ec6ff");
    g.addColorStop(0.6, "#a7dcff");
    g.addColorStop(1, "#dff3ff");
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, W, proj.horizonY + 4);
    // sun
    ctx.fillStyle = "rgba(255,244,214,.9)";
    ctx.beginPath(); ctx.arc(W * 0.78, proj.horizonY * 0.55, Math.min(W, H) * 0.05, 0, Math.PI * 2); ctx.fill();
    var sg = ctx.createRadialGradient(W * 0.78, proj.horizonY * 0.55, 4, W * 0.78, proj.horizonY * 0.55, Math.min(W, H) * 0.3);
    sg.addColorStop(0, "rgba(255,240,190,.5)"); sg.addColorStop(1, "rgba(255,240,190,0)");
    ctx.fillStyle = sg; ctx.fillRect(0, 0, W, proj.horizonY);
  }

  function drawOcean() {
    var l = W / 2 - proj.roadHalf * 0.18;
    var g = ctx.createLinearGradient(l, proj.horizonY, 0, proj.horizonY);
    g.addColorStop(0, "#2aa6d6"); g.addColorStop(1, "#1e7fb8");
    ctx.fillStyle = g;
    ctx.fillRect(0, proj.horizonY, l, H - proj.horizonY);
    ctx.strokeStyle = "rgba(255,255,255,.22)"; ctx.lineWidth = 1.5;
    var step = 22, off = (scrollZ * 0.4) % step;
    for (var y = proj.horizonY; y < H; y += step) {
      ctx.beginPath();
      for (var x = 0; x <= l; x += 16) ctx.lineTo(x, y + Math.sin(x * 0.08 + off * 0.1) * 2.5);
      ctx.stroke();
    }
  }

  function drawCityBackdrop() {
    var rBase = W / 2 + proj.roadHalf * 0.18;
    var w = W - rBase;
    if (w <= 10) return;

    // sand + sea far right
    var g = ctx.createLinearGradient(rBase, proj.horizonY, W, proj.horizonY);
    g.addColorStop(0, "#2aa6d6"); g.addColorStop(0.35, "#7fd0e6"); g.addColorStop(0.55, "#e7d5a8"); g.addColorStop(1, "#d9c190");
    ctx.fillStyle = g;
    ctx.fillRect(rBase, proj.horizonY, w, H - proj.horizonY);

    // distant skyline at horizon
    ctx.fillStyle = "rgba(120,150,180,.5)";
    var bw = 16;
    for (var x = rBase; x < W; x += bw) {
      var seed = Math.abs(Math.sin(x * 12.9898) * 43758.5453) % 1;
      var bh = 14 + seed * 46;
      ctx.fillRect(x, proj.horizonY - bh, bw - 2, bh);
    }

    // Ferris wheel
    drawFerris(rBase + w * 0.55, proj.horizonY + (H - proj.horizonY) * 0.18, Math.min(w * 0.30, 70));

    // nearer buildings scrolling
    ctx.save();
    ctx.beginPath(); ctx.rect(rBase, proj.horizonY, w, H - proj.horizonY); ctx.clip();
    var spacing = 120;
    var off = (scrollZ * 0.7) % spacing;
    for (var y = proj.horizonY - spacing + off; y < H + spacing; y += spacing) {
      var idx = Math.round((y - proj.horizonY - off) / spacing);
      var s = Math.abs(Math.sin(idx * 9301 + 49297) * 233280) % 1;
      var bw2 = w * (0.32 + s * 0.4);
      var bh2 = 40 + s * 70;
      var bx = rBase + 6 + ((1 - s) * (w - bw2 - 10));
      ctx.fillStyle = s > 0.5 ? "rgba(226,206,168,.95)" : "rgba(205,180,140,.95)";
      rr(bx, y, bw2, bh2, 4); ctx.fill();
      ctx.fillStyle = "rgba(110,88,60,.55)";
      for (var wy = y + 8; wy < y + bh2 - 8; wy += 14) {
        for (var wx = bx + 6; wx < bx + bw2 - 8; wx += 14) ctx.fillRect(wx, wy, 6, 7);
      }
    }
    ctx.restore();
  }

  function drawFerris(cx, cy, r) {
    if (r < 10) return;
    var rot = (performance.now() / 5200) % (Math.PI * 2);
    ctx.save();
    ctx.globalAlpha = 0.9;
    ctx.strokeStyle = "#7a6a52"; ctx.lineWidth = 2.5;
    ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.stroke();
    ctx.beginPath(); ctx.arc(cx, cy, r * 0.72, 0, Math.PI * 2); ctx.stroke();
    for (var i = 0; i < 12; i++) {
      var a = rot + (i / 12) * Math.PI * 2;
      ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(cx + Math.cos(a) * r, cy + Math.sin(a) * r); ctx.stroke();
      ctx.fillStyle = i % 3 === 0 ? "#ff6a1a" : "#1e3a5c";
      ctx.beginPath(); ctx.arc(cx + Math.cos(a) * r, cy + Math.sin(a) * r, 3.2, 0, Math.PI * 2); ctx.fill();
    }
    ctx.fillStyle = "#7a6a52";
    ctx.beginPath(); ctx.arc(cx, cy, 3, 0, Math.PI * 2); ctx.fill();
    ctx.restore();
  }

  function drawHelicopter() {
    var p = project(heli.z, heli.x);
    var cy = proj.horizonY - 10 + Math.sin(heli.ph) * 6;
    var s = Math.max(0.6, p.s) * 0.9;
    var bw = 90 * s, bh = 34 * s;
    ctx.save();
    ctx.translate(p.x, cy);
    // body
    ctx.fillStyle = "#2a2f3a";
    rr(-bw / 2, -bh / 2, bw * 0.7, bh, bh * 0.4); ctx.fill();
    // tail
    ctx.fillRect(bw * 0.15, -bh * 0.12, bw * 0.45, bh * 0.24);
    ctx.fillStyle = "#1a1f28";
    ctx.fillRect(bw * 0.55, -bh * 0.18, bw * 0.06, bh * 0.36);
    // cockpit
    ctx.fillStyle = "rgba(140,200,230,.8)";
    rr(-bw * 0.3, -bh * 0.35, bw * 0.28, bh * 0.5, 6); ctx.fill();
    // rotor
    var rspin = performance.now() * 0.04;
    ctx.strokeStyle = "rgba(40,40,40,.5)"; ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(-bw * 0.55, -bh * 0.6);
    ctx.lineTo(bw * 0.55, -bh * 0.6 + Math.sin(rspin) * 2);
    ctx.stroke();
    ctx.beginPath(); ctx.arc(0, -bh * 0.6, 3, 0, Math.PI * 2); ctx.fillStyle = "#111"; ctx.fill();
    // skids
    ctx.strokeStyle = "#1a1f28"; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.moveTo(-bw * 0.25, bh * 0.45); ctx.lineTo(bw * 0.1, bh * 0.45); ctx.stroke();
    ctx.restore();
  }

  function drawRoad() {
    var farZ = 1500;
    var pFar = project(farZ, 0);
    var pNear = project(0, 0);
    var farHalf = proj.roadHalf * pFar.s;
    var nearHalf = proj.roadHalf * pNear.s;

    // asphalt trapezoid
    var g = ctx.createLinearGradient(0, pFar.y, 0, H);
    g.addColorStop(0, "#3a414c"); g.addColorStop(1, "#48515e");
    ctx.fillStyle = g;
    ctx.beginPath();
    ctx.moveTo(W / 2 - farHalf, pFar.y);
    ctx.lineTo(W / 2 + farHalf, pFar.y);
    ctx.lineTo(W / 2 + nearHalf, H);
    ctx.lineTo(W / 2 - nearHalf, H);
    ctx.closePath(); ctx.fill();

    // edge lines
    ctx.fillStyle = "#e8edf5";
    ctx.beginPath();
    ctx.moveTo(W / 2 - farHalf + 3 * pFar.s, pFar.y);
    ctx.lineTo(W / 2 - farHalf + 7 * pFar.s, pFar.y);
    ctx.lineTo(W / 2 - nearHalf + 7, H);
    ctx.lineTo(W / 2 - nearHalf + 3, H);
    ctx.closePath(); ctx.fill();
    ctx.beginPath();
    ctx.moveTo(W / 2 + farHalf - 3 * pFar.s, pFar.y);
    ctx.lineTo(W / 2 + farHalf - 7 * pFar.s, pFar.y);
    ctx.lineTo(W / 2 + nearHalf - 7, H);
    ctx.lineTo(W / 2 + nearHalf - 3, H);
    ctx.closePath(); ctx.fill();

    // center yellow line
    ctx.strokeStyle = "rgba(255,210,90,.8)"; ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(W / 2, pFar.y); ctx.lineTo(W / 2, H);
    ctx.stroke();

    // lane dashes (between lanes)
    ctx.fillStyle = "rgba(245,247,252,.78)";
    var dashZ = 30, gapZ = 30, period = dashZ + gapZ;
    var off = scrollZ % period;
    for (var li = 1; li < LANES; li++) {
      if (li === LANES / 2) continue; // center is yellow
      var laneX = -1 + (li / LANES) * 2;
      for (var z = -period + off; z < farZ; z += period) {
        var p1 = project(z, laneX);
        var p2 = project(z + dashZ, laneX);
        var w1 = Math.max(1.5, 5 * p1.s);
        var w2 = Math.max(1, 5 * p2.s);
        ctx.beginPath();
        ctx.moveTo(p1.x - w1, p1.y);
        ctx.lineTo(p1.x + w1, p1.y);
        ctx.lineTo(p2.x + w2, p2.y);
        ctx.lineTo(p2.x - w2, p2.y);
        ctx.closePath(); ctx.fill();
      }
    }
  }

  function drawRoadside() {
    // guardrails + palms along both edges
    var farZ = 1500, period = 50, off = scrollZ % period;
    for (var z = -period + off; z < farZ; z += period) {
      var pl = project(z, -1.02);
      var pr = project(z, 1.02);
      // rail post
      ctx.fillStyle = "rgba(150,165,185,.6)";
      ctx.fillRect(pl.x - 2 * pl.s, pl.y - 8 * pl.s, 4 * pl.s, 10 * pl.s);
      ctx.fillRect(pr.x - 2 * pr.s, pr.y - 8 * pr.s, 4 * pr.s, 10 * pr.s);
      // palms every other
      if (((Math.round((z - off) / period)) & 1) === 0) {
        drawPalm(pl.x - 18 * pl.s, pl.y, pl.s, -1);
        drawPalm(pr.x + 18 * pr.s, pr.y, pr.s, 1);
      }
    }
    // continuous rail bar
    var pFar = project(farZ, -1.02);
    var pNear = project(0, -1.02);
    ctx.strokeStyle = "rgba(200,210,225,.6)"; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.moveTo(pFar.x, pFar.y - 6 * pFar.s); ctx.lineTo(pNear.x, pNear.y - 6 * pNear.s); ctx.stroke();
    pFar = project(farZ, 1.02); pNear = project(0, 1.02);
    ctx.beginPath(); ctx.moveTo(pFar.x, pFar.y - 6 * pFar.s); ctx.lineTo(pNear.x, pNear.y - 6 * pNear.s); ctx.stroke();
  }

  function drawPalm(x, y, s, dir) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(dir * s, s);
    ctx.fillStyle = "#6b4a2a";
    ctx.fillRect(-2, -40, 4, 42);
    ctx.fillStyle = "#1f6b3a";
    for (var i = 0; i < 6; i++) {
      ctx.save();
      ctx.translate(0, -40);
      ctx.rotate((-1.1) + (i / 5) * 2.2);
      ctx.beginPath(); ctx.ellipse(14, 0, 16, 4, 0, 0, Math.PI * 2); ctx.fill();
      ctx.restore();
    }
    ctx.restore();
  }

  function drawTrafficCar(c) {
    var p = project(c.z, c.x);
    var w = 70 * p.s, h = 46 * p.s;
    drawCarRear(p.x, p.y, w, h, c.color, c.police, p.s);
  }

  function drawCarRear(x, y, w, h, color, police, s) {
    ctx.save();
    ctx.translate(x, y);
    // shadow
    ctx.fillStyle = "rgba(0,0,0,.3)";
    rr(-w / 2 + 2, -h / 2 + 4, w, h, 8 * s); ctx.fill();

    var g = ctx.createLinearGradient(0, -h / 2, 0, h / 2);
    g.addColorStop(0, shade(color, -0.15)); g.addColorStop(0.5, color); g.addColorStop(1, shade(color, -0.35));
    ctx.fillStyle = g;
    rr(-w / 2, -h / 2, w, h, 9 * s); ctx.fill();

    // rear window
    ctx.fillStyle = "rgba(20,30,46,.85)";
    rr(-w / 2 + w * 0.12, -h / 2 + h * 0.08, w * 0.76, h * 0.26, 5 * s); ctx.fill();
    // roof line
    ctx.fillStyle = "rgba(255,255,255,.06)";
    rr(-w / 2 + w * 0.14, -h / 2 + h * 0.36, w * 0.72, h * 0.2, 4 * s); ctx.fill();
    // tail lights
    ctx.fillStyle = "rgba(255,60,60,.9)";
    ctx.fillRect(-w / 2 + w * 0.06, h / 2 - h * 0.16, w * 0.18, h * 0.1);
    ctx.fillRect(w / 2 - w * 0.24, h / 2 - h * 0.16, w * 0.18, h * 0.1);
    // bumper
    ctx.fillStyle = "rgba(20,25,32,.85)";
    ctx.fillRect(-w / 2 + w * 0.05, h / 2 - h * 0.05, w * 0.9, h * 0.05);

    if (police) {
      var blink = (Math.sin(performance.now() / 90) > 0);
      ctx.fillStyle = blink ? "rgba(60,110,255,.95)" : "rgba(60,110,255,.25)";
      ctx.fillRect(-w * 0.22, -h / 2 + h * 0.02, w * 0.16, h * 0.07);
      ctx.fillStyle = blink ? "rgba(240,60,60,.25)" : "rgba(240,60,60,.95)";
      ctx.fillRect(w * 0.06, -h / 2 + h * 0.02, w * 0.16, h * 0.07);
    }
    ctx.restore();
  }

  function drawPlayer() {
    var p = project(player.z, player.x);
    var w = W * 0.30, h = w * 0.62;
    // shadow
    ctx.fillStyle = "rgba(0,0,0,.4)";
    ctx.beginPath();
    ctx.ellipse(p.x, p.y + h * 0.42, w * 0.48, h * 0.16, 0, 0, Math.PI * 2);
    ctx.fill();

    var boosting = input.nitro && nitro > 1;
    if (boosting) {
      var fl = 30 + Math.random() * 26;
      var g = ctx.createLinearGradient(0, p.y + h * 0.4, 0, p.y + h * 0.4 + fl);
      g.addColorStop(0, "rgba(120,240,255,.95)"); g.addColorStop(1, "rgba(60,140,255,0)");
      ctx.fillStyle = g;
      ctx.beginPath();
      ctx.moveTo(p.x - w * 0.18, p.y + h * 0.36);
      ctx.lineTo(p.x + w * 0.18, p.y + h * 0.36);
      ctx.lineTo(p.x, p.y + h * 0.4 + fl);
      ctx.closePath(); ctx.fill();
    }

    // body
    var body = "#e2231a";
    ctx.save();
    ctx.translate(p.x, p.y);
    ctx.rotate(player.tilt);
    // main body
    var bg = ctx.createLinearGradient(0, -h / 2, 0, h / 2);
    bg.addColorStop(0, shade(body, 0.12)); bg.addColorStop(0.5, body); bg.addColorStop(1, shade(body, -0.4));
    ctx.fillStyle = bg;
    rr(-w / 2, -h / 2, w, h, 14); ctx.fill();
    // racing stripe
    ctx.fillStyle = "rgba(20,20,28,.55)";
    ctx.fillRect(-w * 0.05, -h / 2, w * 0.1, h);
    // rear window
    ctx.fillStyle = "rgba(18,26,40,.88)";
    rr(-w / 2 + w * 0.1, -h / 2 + h * 0.06, w * 0.8, h * 0.28, 8); ctx.fill();
    // roof
    ctx.fillStyle = "rgba(255,255,255,.06)";
    rr(-w / 2 + w * 0.12, -h / 2 + h * 0.36, w * 0.76, h * 0.2, 6); ctx.fill();
    // spoiler
    ctx.fillStyle = "#161922";
    ctx.fillRect(-w / 2 + w * 0.08, h / 2 - h * 0.1, w * 0.84, h * 0.07);
    ctx.fillRect(-w / 2 + w * 0.18, h / 2 - h * 0.18, w * 0.08, h * 0.12);
    ctx.fillRect(w / 2 - w * 0.26, h / 2 - h * 0.18, w * 0.08, h * 0.12);
    // tail lights (glowing)
    ctx.fillStyle = "rgba(255,80,80,.95)";
    ctx.shadowColor = "rgba(255,60,60,.9)"; ctx.shadowBlur = 12;
    ctx.fillRect(-w / 2 + w * 0.06, h / 2 - h * 0.2, w * 0.22, h * 0.07);
    ctx.fillRect(w / 2 - w * 0.28, h / 2 - h * 0.2, w * 0.22, h * 0.07);
    ctx.shadowBlur = 0;
    // underbody blue glow
    ctx.fillStyle = "rgba(80,180,255,.6)";
    ctx.fillRect(-w * 0.3, h / 2 - h * 0.02, w * 0.6, h * 0.03);

    // DUAL CANNONS on the sides
    drawCannon(-w / 2 - 6, -h * 0.05, w, h, boosting);
    drawCannon(w / 2 + 6, -h * 0.05, w, h, boosting);
    ctx.restore();

    // muzzle flash when firing
    if (input.fire && fireCd > 0.1) {
      ctx.fillStyle = "rgba(255,180,60,.9)";
      ctx.beginPath(); ctx.arc(p.x - w * 0.42, p.y - h * 0.5, 10 + Math.random() * 6, 0, Math.PI * 2); ctx.fill();
      ctx.beginPath(); ctx.arc(p.x + w * 0.42, p.y - h * 0.5, 10 + Math.random() * 6, 0, Math.PI * 2); ctx.fill();
    }
  }

  function drawCannon(ox, oy, w, h, boosting) {
    ctx.save();
    ctx.translate(ox, oy);
    // mount
    ctx.fillStyle = "#2b3440";
    rr(-7, -8, 14, 18, 3); ctx.fill();
    // barrel pointing forward (up)
    ctx.fillStyle = "#3a4452";
    ctx.fillRect(-4, -28, 8, 22);
    ctx.fillStyle = "#1a1f28";
    ctx.fillRect(-5, -30, 10, 5);
    // flame
    if (boosting) {
      ctx.fillStyle = "rgba(255,170,60,.85)";
      ctx.beginPath();
      ctx.moveTo(-5, -30); ctx.lineTo(5, -30); ctx.lineTo(0, -42 - Math.random() * 10);
      ctx.closePath(); ctx.fill();
    }
    ctx.restore();
  }

  function drawBullet(bl) {
    var p = project(bl.z, bl.x);
    var len = 26 * p.s;
    var g = ctx.createLinearGradient(p.x, p.y, p.x, p.y + len);
    g.addColorStop(0, "rgba(255,240,200,0)"); g.addColorStop(0.5, "rgba(255,180,60,.95)"); g.addColorStop(1, "rgba(255,90,30,.95)");
    ctx.fillStyle = g;
    ctx.beginPath();
    ctx.ellipse(p.x, p.y + len / 2, Math.max(1.5, 3.5 * p.s), len / 2, 0, 0, Math.PI * 2);
    ctx.fill();
  }

  function drawCoin(co) {
    var p = project(co.z, co.x);
    var r = Math.max(3, 14 * p.s);
    var wob = Math.abs(Math.sin(co.ph)) * 0.7 + 0.3;
    ctx.fillStyle = "rgba(0,0,0,.3)";
    ctx.beginPath(); ctx.ellipse(p.x + 1.5, p.y + 2, r * wob, r, 0, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = "#ffce4a";
    ctx.beginPath(); ctx.ellipse(p.x, p.y, r * wob, r, 0, 0, Math.PI * 2); ctx.fill();
    ctx.strokeStyle = "#c98f12"; ctx.lineWidth = 1.4; ctx.stroke();
    // star
    ctx.fillStyle = "#fff6c8";
    ctx.beginPath();
    var sr = r * 0.4 * wob;
    for (var i = 0; i < 5; i++) {
      var a = -Math.PI / 2 + i * (Math.PI * 2 / 5);
      var rr2 = (i % 2 === 0) ? sr : sr * 0.45;
      var px = p.x + Math.cos(a) * rr2, py = p.y + Math.sin(a) * rr2 * (wob < 0.5 ? wob : 1);
      if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
    }
    ctx.closePath(); ctx.fill();
  }

  function drawGem(gm) {
    var p = project(gm.z, gm.x);
    var r = Math.max(3, 13 * p.s);
    ctx.save();
    ctx.translate(p.x, p.y);
    ctx.fillStyle = "rgba(0,0,0,.3)";
    ctx.beginPath(); ctx.ellipse(1.5, 2, r * 0.8, r, 0, 0, Math.PI * 2); ctx.fill();
    var g = ctx.createLinearGradient(0, -r, 0, r);
    g.addColorStop(0, "#e8b3ff"); g.addColorStop(0.5, "#a255e6"); g.addColorStop(1, "#5b1f9e");
    ctx.fillStyle = g;
    ctx.beginPath();
    ctx.moveTo(0, -r);
    ctx.lineTo(r * 0.85, -r * 0.25);
    ctx.lineTo(r * 0.6, r);
    ctx.lineTo(-r * 0.6, r);
    ctx.lineTo(-r * 0.85, -r * 0.25);
    ctx.closePath(); ctx.fill();
    ctx.strokeStyle = "rgba(255,255,255,.6)"; ctx.lineWidth = 1; ctx.stroke();
    ctx.fillStyle = "rgba(255,255,255,.7)";
    ctx.beginPath(); ctx.moveTo(-r * 0.3, -r * 0.6); ctx.lineTo(0, -r * 0.15); ctx.lineTo(-r * 0.1, r * 0.2); ctx.closePath(); ctx.fill();
    ctx.restore();
  }

  function drawExplosion(ex) {
    var p = project(ex.z, ex.x);
    var t = ex.life / ex.max;
    var r = Math.max(6, 50 * p.s * (0.5 + t));
    var g = ctx.createRadialGradient(p.x, p.y, 1, p.x, p.y, r);
    g.addColorStop(0, "rgba(255,250,220," + (1 - t) + ")");
    g.addColorStop(0.3, "rgba(255,170,60," + (0.9 - t * 0.6) + ")");
    g.addColorStop(0.7, "rgba(255,80,30," + (0.6 - t * 0.5) + ")");
    g.addColorStop(1, "rgba(80,30,10,0)");
    ctx.fillStyle = g;
    ctx.beginPath(); ctx.arc(p.x, p.y, r, 0, Math.PI * 2); ctx.fill();
  }

  function drawParticles() {
    for (var i = 0; i < parts.length; i++) {
      var pt = parts[i];
      var p = project(pt.y, pt.x);
      var a = 1 - (pt.life / pt.max);
      ctx.globalAlpha = Math.max(0, a);
      ctx.fillStyle = pt.color;
      ctx.beginPath(); ctx.arc(p.x, p.y, pt.size * p.s * 0.5, 0, Math.PI * 2); ctx.fill();
    }
    ctx.globalAlpha = 1;
  }

  function shade(hex, amt) {
    var c = hex.replace("#", "");
    if (c.length === 3) c = c[0] + c[0] + c[1] + c[1] + c[2] + c[2];
    var r = parseInt(c.substr(0, 2), 16), g = parseInt(c.substr(2, 2), 16), b = parseInt(c.substr(4, 2), 16);
    function f(v) { return Math.max(0, Math.min(255, Math.round(v + (amt < 0 ? v * amt : (255 - v) * amt)))); }
    return "rgb(" + f(r) + "," + f(g) + "," + f(b) + ")";
  }

  /* =========================================================
     DOM HUD update
     ========================================================= */
  function showHUD(on) {
    var el = document.getElementById("hud");
    if (!el) return;
    if (on) el.removeAttribute("hidden"); else el.setAttribute("hidden", "");
    showTouch(on);
  }

  function updateHUD() {
    if (state !== State.PLAY && state !== State.PAUSE) return;
    var s = Math.floor(score);
    document.getElementById("hud-score").textContent = fmt(s);
    document.getElementById("hud-dist").textContent = (distance / 1000).toFixed(1) + " km";
    document.getElementById("hud-coins").textContent = String(coinCount);
    document.getElementById("hud-gems").textContent = String(gemCount);
    // hull pips
    var hullEl = document.getElementById("hud-hull");
    if (hullEl) {
      var need = cfg.mode.hull;
      if (hullEl.childElementCount !== need) {
        hullEl.innerHTML = "";
        for (var i = 0; i < need; i++) { var d = document.createElement("div"); d.className = "pip"; hullEl.appendChild(d); }
      }
      var pips = hullEl.children;
      for (var k = 0; k < pips.length; k++) pips[k].classList.toggle("on", k < hull);
    }
    // nitro
    var nEl = document.getElementById("hud-nitro");
    if (nEl) nEl.style.width = Math.max(0, Math.min(100, nitro)) + "%";
  }

  function fmt(n) { return String(Math.floor(n)).replace(/\B(?=(\d{3})+(?!\d))/g, ","); }

  /* =========================================================
     Screens
     ========================================================= */
  var SCREENS = ["screen-start", "screen-modes", "screen-levels", "screen-pause", "screen-over"];
  function hideAllScreens() { SCREENS.forEach(function (id) { document.getElementById(id).classList.remove("show"); }); }
  function show(id) { hideAllScreens(); document.getElementById(id).classList.add("show"); }

  var COARSE = false;
  try { COARSE = !!(window.matchMedia && window.matchMedia("(hover: none) and (pointer: coarse)").matches); } catch (e) {}
  function showTouch(on) { /* touch controls are part of HUD and always render on coarse devices */ }

  function updateStartStats() {
    document.getElementById("hs-start").textContent = fmt(bestScore);
    document.getElementById("lv-start").textContent = progress.unlocked + " / " + LEVELS().length;
    document.getElementById("rk-start").textContent = lastRank > 0 ? fmt(lastRank) : "\u2014";
  }

  var selectedMode = null;
  function openModes() {
    state = State.MODES; hideAllScreens();
    document.getElementById("screen-modes").classList.add("show");
    buildModes();
  }
  function buildModes() {
    var wrap = document.getElementById("modes-wrap");
    wrap.innerHTML = "";
    MODES.forEach(function (m) {
      var b = document.createElement("button");
      b.type = "button"; b.className = "mode-card";
      b.innerHTML = "<b>" + m.icon + " " + m.name + "</b><span>" + m.desc + "</span>";
      b.addEventListener("click", function () { selectedMode = m; openLevels(); });
      wrap.appendChild(b);
    });
  }
  function openLevels() {
    state = State.LEVELS; hideAllScreens();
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
      b.type = "button"; b.className = "mode-card" + (unlocked ? "" : " locked");
      var best = progress.best[l.id] || 0;
      var head = unlocked ? "LEVEL " + l.id + " \u00B7 " + l.name : "\uD83D\uDD12 LEVEL " + l.id + " \u00B7 " + l.name;
      var tail = unlocked
        ? "<em>BEST " + fmt(best) + (l.target > 0 ? " \u00B7 CLEAR " + fmt(l.target) : " \u00B7 FINAL") + "</em>"
        : "<em class='lock'>LOCKED \u2014 clear earlier levels</em>";
      b.innerHTML = "<b>" + head + "</b><span>" + l.sub + "</span>" + tail;
      if (unlocked) b.addEventListener("click", function () { startRun(selectedMode || MODES[0], l); });
      wrap.appendChild(b);
    });
  }

  /* =========================================================
     Wire DOM
     ========================================================= */
  function on(id, ev, fn) { var el = document.getElementById(id); if (el) el.addEventListener(ev, fn); }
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
  on("btn-tilt", "click", function () { unlockAudio(); });

  bindHold(document.getElementById("t-left"), "left");
  bindHold(document.getElementById("t-right"), "right");
  bindHold(document.getElementById("t-fire"), "fire");
  bindHold(document.getElementById("t-nitro"), "nitro");

  /* =========================================================
     Boot + loop
     ========================================================= */
  resize();
  cfg = { mode: MODES[0], level: LEVELS()[0] };
  mode = MODES[0]; level = LEVELS()[0];
  resetWorld(true);
  updateStartStats();

  var last = performance.now();
  function loop(now) {
    var dt = (now - last) / 1000; last = now;
    if (dt > 0.05) dt = 0.05;

    if (state === State.PLAY || state === State.ATTRACT) update(dt);
    else if (state === State.OVER) {
      for (var p = parts.length - 1; p >= 0; p--) {
        var pt = parts[p]; pt.life += dt;
        if (pt.life >= pt.max) { parts.splice(p, 1); continue; }
        pt.x += pt.vx * dt * 0.001; pt.y += pt.vy * dt * 0.05;
        pt.vx *= 0.94; pt.vy *= 0.94;
      }
      for (var e = explosions.length - 1; e >= 0; e--) {
        explosions[e].life += dt;
        if (explosions[e].life >= explosions[e].max) explosions.splice(e, 1);
      }
      if (shake > 0) shake = Math.max(0, shake - dt * 14);
      if (flash > 0) flash = Math.max(0, flash - dt * 2.5);
    }

    render();
    requestAnimationFrame(loop);
  }
  requestAnimationFrame(loop);
})();
