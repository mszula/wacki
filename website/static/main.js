(function () {
  "use strict";

  // Platform metadata is injected by Hugo (partials/platforms-data.html) from
  // the content/platformy/*.md single source. Names and links come from there;
  // only the UA sniff stays in JS, because order matters (Android UA also
  // contains "linux", so it must be checked first; data weight order can't
  // guarantee that).
  var PLATFORMS = window.WACKI_PLATFORMS || [];

  function platformByKey(key) {
    for (var i = 0; i < PLATFORMS.length; i++) {
      if (PLATFORMS[i].key === key) return PLATFORMS[i];
    }
    return null;
  }

  // Returns a platform key matching content/platformy/<key>.md (and the card's
  // data-platform attribute), or null when unknown. An iPhone has no package of
  // its own, so there it is the browser version. An iPad calls itself a Mac, but
  // no Mac has a touch screen.
  function detectPlatform() {
    var ua = navigator.userAgent || "";
    var p = (navigator.userAgentData && navigator.userAgentData.platform) ||
            navigator.platform || "";
    var s = (ua + " " + p).toLowerCase();

    if (/android/.test(s)) return "android";
    if (/iphone|ipad|ipod/.test(s)) return "przegladarka";
    if (/win/.test(s)) return "windows";
    if (/mac/.test(s)) return navigator.maxTouchPoints > 1 ? "przegladarka" : "macos";
    if (/linux|x11|cros/.test(s)) return "linux";
    return null;
  }

  function sticker(text) {
    var span = document.createElement("span");
    span.className = "naklejka";
    span.textContent = text;
    return span;
  }

  var platform = detectPlatform();
  var meta = platformByKey(platform);

  if (platform) {
    var card = document.querySelector('.karta[data-platform="' + platform + '"]');
    // At the top of /platformy/ the big panel already says it.
    if (card && !document.querySelector("[data-yours]")) {
      card.classList.add("karta--twoja");
      card.prepend(sticker("Twój system"));
      // A phone shows only the first two cards on the home page: the browser and
      // the visitor's own system.
      var short = card.closest(".siatka--skrot");
      if (short && card !== short.firstElementChild) short.firstElementChild.after(card);
    }

    // The home page downloads the package for the detected system in one click.
    // The cards lead to the platform pages; this is the express lane.
    var download = document.getElementById("hero-download");
    if (download && meta) {
      download.textContent = "Pobierz " + meta.onto;
      download.href = meta.dl;
      download.setAttribute("data-umami-event", "download");
      download.setAttribute("data-umami-event-platform", meta.key);
      var own = document.querySelector('[data-hero-platform="' + meta.key + '"]');
      if (own) own.hidden = true;
    }
  }

  // The panel at the top of /platformy/ starts with the most popular system.
  var yours = document.querySelector("[data-yours]");
  if (yours && platform) {
    var part = function (name) { return yours.querySelector("[data-yours-" + name + "]"); };
    var get = part("get");
    part("tag").textContent = "Twój system";
    if (meta) {
      part("name").textContent = meta.label;
      part("pitch").textContent = meta.pitch;
      part("guide").href = meta.url;
      get.href = meta.dl;
      get.setAttribute("data-umami-event-platform", meta.key);
    } else {
      part("name").textContent = "iPhone i iPad";
      part("pitch").textContent = "Tu gra działa od razu w przeglądarce. Nic nie instalujesz i nie szukasz plików.";
      part("guide").hidden = true;
      get.textContent = "Graj";
      get.href = yours.getAttribute("data-play");
      get.classList.replace("btn--pobierz", "btn--graj");
      get.setAttribute("data-umami-event", "hub-graj");
    }
  }

  // A click on a hero (or on "Powiedz coś") shows his next line in the bubble.
  document.querySelectorAll("[data-speaks]").forEach(function (button) {
    var bubble = document.getElementById(button.getAttribute("data-speaks"));
    var lines = JSON.parse(button.getAttribute("data-lines"));
    var said = 0;
    if (!bubble) return;
    button.addEventListener("click", function () {
      var scene = button.closest("[data-stage]");
      // On the home page only one bubble shows at a time. The one that was hidden
      // starts with the line it already has.
      if (!scene || getComputedStyle(bubble).display !== "none") said = (said + 1) % lines.length;
      if (scene) scene.setAttribute("data-speaker", bubble.id.replace("mowi-", ""));
      bubble.textContent = lines[said];
      bubble.classList.remove("dymek--pop");
      void bubble.offsetWidth;               // restarts the animation
      bubble.classList.add("dymek--pop");
    });
  });

  // The pocket: a clicked item says what it is.
  document.querySelectorAll("[data-pocket]").forEach(function (pocket) {
    var name = pocket.querySelector(".kieszen__metka b");
    var about = pocket.querySelector(".kieszen__metka span");
    var items = pocket.querySelectorAll(".rzecz");
    pocket.addEventListener("click", function (e) {
      var item = e.target.closest(".rzecz");
      if (!item) return;
      items.forEach(function (i) { i.setAttribute("aria-pressed", i === item ? "true" : "false"); });
      name.textContent = item.getAttribute("data-name");
      about.textContent = item.getAttribute("data-about");
    });
  });

  // One stage's pocket at a time on /swiat/.
  var stages = document.querySelector("[data-stages]");
  if (stages) {
    var buttons = stages.querySelectorAll("button");
    var pick = function (chosen) {
      buttons.forEach(function (b) {
        b.setAttribute("aria-pressed", b === chosen ? "true" : "false");
        document.getElementById(b.getAttribute("data-stage-of")).hidden = b !== chosen;
      });
    };
    stages.hidden = false;
    pick(buttons[0]);
    stages.addEventListener("click", function (e) {
      var b = e.target.closest("button");
      if (b) pick(b);
    });
  }

  var menu = document.querySelector(".nav__mobi");
  if (menu) {
    document.addEventListener("click", function (e) {
      if (menu.open && (!menu.contains(e.target) || e.target.closest("a"))) menu.open = false;
    });
    document.addEventListener("keydown", function (e) {
      if (e.key !== "Escape" || !menu.open) return;
      menu.open = false;
      menu.querySelector("summary").focus();
    });
  }

  var toTop = document.querySelector(".totop");
  if (toTop) {
    var onScroll = function () { toTop.classList.toggle("show", window.scrollY > 600); };
    window.addEventListener("scroll", onScroll, { passive: true });
    onScroll();
  }
})();

(function () {
  "use strict";
  if (!window.matchMedia || !window.matchMedia("(hover: hover) and (pointer: fine)").matches) return;

  var img = new Image();
  img.onload = init;
  img.src = window.WACKI_CURSOR_SHEET || "assets/cursor-pencil-sheet.png";

  function init() {
    var cur = document.createElement("div");
    cur.className = "cursor";
    cur.setAttribute("aria-hidden", "true");
    document.body.appendChild(cur);
    document.body.classList.add("has-cursor");

    var INTERACTIVE = "a, button, summary, label, [role='button']";
    var shown = false;

    window.addEventListener("pointermove", function (e) {
      if (e.pointerType && e.pointerType !== "mouse") return;
      if (e.target.id === "canvas") return hide();   // the game draws the same pencil itself
      cur.style.transform = "translate(" + e.clientX + "px," + e.clientY + "px)";
      if (!shown) { cur.style.display = "block"; shown = true; }
      var hot = e.target && e.target.closest && e.target.closest(INTERACTIVE);
      cur.classList.toggle("is-anim", !!hot);
    }, { passive: true });

    document.addEventListener("mouseleave", hide);
    window.addEventListener("blur", hide);
    function hide() { cur.style.display = "none"; shown = false; }
  }
})();
