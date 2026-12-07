/* VICTOR EXTREME — site behavior
   Real, dependency-free: theme persistence, settings toggles, form handling, toasts. */

(function () {
  "use strict";

  var STORE_KEY = "ve_prefs_v1";

  var defaults = {
    theme: "dark",
    reduceMotion: false,
    uiSounds: true,
    analyticsOptIn: false
  };

  function readPrefs() {
    try {
      var raw = localStorage.getItem(STORE_KEY);
      if (!raw) return Object.assign({}, defaults);
      return Object.assign({}, defaults, JSON.parse(raw));
    } catch (e) {
      return Object.assign({}, defaults);
    }
  }

  function writePrefs(p) {
    try { localStorage.setItem(STORE_KEY, JSON.stringify(p)); } catch (e) {}
  }

  var prefs = readPrefs();

  function applyPrefs() {
    document.documentElement.setAttribute("data-theme", prefs.theme === "light" ? "light" : "dark");
    document.body.classList.toggle("reduce-motion", !!prefs.reduceMotion);
    var meta = document.querySelector('meta[name="theme-color"]');
    if (meta) meta.setAttribute("content", prefs.theme === "light" ? "#f4f7fc" : "#070b14");
  }

  /* ---------- Toast ---------- */
  var toastEl, toastTimer;
  function toast(msg) {
    if (!toastEl) {
      toastEl = document.createElement("div");
      toastEl.className = "toast";
      toastEl.setAttribute("role", "status");
      toastEl.setAttribute("aria-live", "polite");
      document.body.appendChild(toastEl);
    }
    toastEl.textContent = msg;
    toastEl.classList.add("show");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(function () { toastEl.classList.remove("show"); }, 2600);
  }

  /* ---------- Optional UI click sound (WebAudio, no assets) ---------- */
  var audioCtx = null;
  function blip() {
    if (!prefs.uiSounds) return;
    try {
      if (!audioCtx) {
        var AC = window.AudioContext || window.webkitAudioContext;
        if (!AC) return;
        audioCtx = new AC();
      }
      var t = audioCtx.currentTime;
      var osc = audioCtx.createOscillator();
      var gain = audioCtx.createGain();
      osc.type = "square";
      osc.frequency.setValueAtTime(520, t);
      osc.frequency.exponentialRampToValueAtTime(260, t + 0.09);
      gain.gain.setValueAtTime(0.05, t);
      gain.gain.exponentialRampToValueAtTime(0.0001, t + 0.11);
      osc.connect(gain).connect(audioCtx.destination);
      osc.start(t); osc.stop(t + 0.12);
    } catch (e) {}
  }

  /* ---------- Mark current nav item ---------- */
  function markNav() {
    var here = location.pathname.split("/").pop() || "index.html";
    document.querySelectorAll(".nav-links a").forEach(function (a) {
      var target = a.getAttribute("href");
      if (target === here) a.setAttribute("aria-current", "page");
    });
  }

  /* ---------- Settings page wiring ---------- */
  function wireSettings() {
    var form = document.getElementById("settings-form");
    if (!form) return;

    // Hydrate controls from stored prefs.
    var themeSel = form.querySelector('[name="theme"]');
    var motion = form.querySelector('[name="reduceMotion"]');
    var sounds = form.querySelector('[name="uiSounds"]');
    var analytics = form.querySelector('[name="analyticsOptIn"]');

    if (themeSel) themeSel.value = prefs.theme;
    if (motion) motion.checked = prefs.reduceMotion;
    if (sounds) sounds.checked = prefs.uiSounds;
    if (analytics) analytics.checked = prefs.analyticsOptIn;

    function commit(showToast) {
      prefs.theme = themeSel ? themeSel.value : prefs.theme;
      prefs.reduceMotion = motion ? motion.checked : prefs.reduceMotion;
      prefs.uiSounds = sounds ? sounds.checked : prefs.uiSounds;
      prefs.analyticsOptIn = analytics ? analytics.checked : prefs.analyticsOptIn;
      writePrefs(prefs);
      applyPrefs();
      if (showToast) toast("Settings saved to this device.");
    }

    form.addEventListener("change", function () { commit(true); });
    form.addEventListener("submit", function (e) { e.preventDefault(); commit(true); });

    var reset = document.getElementById("reset-prefs");
    if (reset) {
      reset.addEventListener("click", function () {
        prefs = Object.assign({}, defaults);
        writePrefs(prefs);
        applyPrefs();
        if (themeSel) themeSel.value = prefs.theme;
        if (motion) motion.checked = prefs.reduceMotion;
        if (sounds) sounds.checked = prefs.uiSounds;
        if (analytics) analytics.checked = prefs.analyticsOptIn;
        toast("Local settings cleared.");
      });
    }
  }

  /* ---------- Contact form ---------- */
  function wireContact() {
    var form = document.getElementById("contact-form");
    if (!form) return;
    form.addEventListener("submit", function (e) {
      e.preventDefault();
      var data = new FormData(form);
      var name = (data.get("name") || "").toString().trim();
      var email = (data.get("email") || "").toString().trim();
      var message = (data.get("message") || "").toString().trim();

      if (!name || !email || !message) { toast("Please fill in every field."); return; }
      if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) { toast("Please enter a valid email address."); return; }

      // No backend is configured, so hand off to the visitor's mail client.
      var subject = encodeURIComponent("[VICTOR EXTREME] " + (data.get("topic") || "Message") + " from " + name);
      var body = encodeURIComponent(message + "\n\n— " + name + " (" + email + ")");
      window.location.href = "mailto:support@victorextreme.app?subject=" + subject + "&body=" + body;
      toast("Opening your email app…");
      form.reset();
    });
  }

  /* ---------- Boot ---------- */
  function boot() {
    applyPrefs();
    markNav();
    wireSettings();
    wireContact();
    document.addEventListener("click", function (e) {
      if (e.target.closest(".btn")) blip();
    });
    var y = document.getElementById("year");
    if (y) y.textContent = String(new Date().getFullYear());
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", boot);
  } else {
    boot();
  }
})();
