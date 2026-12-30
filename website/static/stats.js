(function () {
  "use strict";

  // Live download stats, pulled straight from the GitHub REST API in the
  // browser. The API allows unauthenticated CORS requests (60/h per IP),
  // which is plenty for a fan stats page. We cache the last good result in
  // localStorage so a refresh is instant and a rate-limit/offline hiccup
  // still shows numbers instead of an error.

  var REPO = "mszula/wacki";
  var API = "https://api.github.com/repos/" + REPO + "/releases?per_page=100";
  var CACHE_KEY = "wacki-stats-v2";
  var CACHE_TTL_MS = 10 * 60 * 1000; // 10 min; stale cache still beats nothing

  // name-substring → platform bucket. The list comes straight from Hugo
  // (window.WACKI_PLATFORMS, injected from content/platformy/*.md) so the
  // counter shares the site's single source of truth: add a platform there and
  // it buckets here for free.
  var PLATFORMS = window.WACKI_PLATFORMS || [];
  var OTHER = { key: "other", label: "Inne", kind: "pc" };

  // Hardware families, for the higher-level "by family" split. Comes from Hugo
  // (window.WACKI_FAMILIES, injected from data/families.yaml). Order = display
  // order of the split.
  var FAMILIES = window.WACKI_FAMILIES || [];

  // The Assets Explorer is released in the same repository, but it is not the
  // game: its downloads are counted apart.
  var EXPLORER_TAG = /^assets-explorer/;

  // itch.io downloads, baked in at build time as one number for the whole game.
  // Added when rendering, not in aggregate(), so the cached GitHub data never
  // carries an old itch.io number. 0 = unknown: the page is GitHub only.
  var ITCH = window.WACKI_ITCH || { downloads: 0, url: "" };

  function platformFor(assetName) {
    var n = (assetName || "").toLowerCase();
    for (var i = 0; i < PLATFORMS.length; i++) {
      var p = PLATFORMS[i];
      for (var j = 0; j < p.match.length; j++) {
        if (n.indexOf(p.match[j]) !== -1) return p;
      }
    }
    return OTHER;
  }

  function el(id) { return document.getElementById(id); }

  function fmt(n) {
    // Polish thousands separator (non-breaking space).
    return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, " ");
  }

  function aggregate(releases) {
    var perPlatform = {};
    var byKind = { pc: 0, handheld: 0, console: 0, mobile: 0 };
    var perRelease = [];
    var total = 0;
    var explorer = 0;
    var firstAssetDate = null;

    releases.forEach(function (rel) {
      if (rel.draft) return;
      if (EXPLORER_TAG.test(rel.tag_name)) {
        (rel.assets || []).forEach(function (a) { explorer += a.download_count || 0; });
        return;
      }
      var relTotal = 0;
      (rel.assets || []).forEach(function (a) {
        var c = a.download_count || 0;
        var p = platformFor(a.name);
        perPlatform[p.key] = perPlatform[p.key] || { meta: p, count: 0 };
        perPlatform[p.key].count += c;
        // Guarded so a platform whose kind isn't pre-seeded (a new family) adds
        // up instead of producing NaN.
        byKind[p.kind] = (byKind[p.kind] || 0) + c;
        relTotal += c;
        total += c;
        if (a.created_at && (!firstAssetDate || a.created_at < firstAssetDate)) {
          firstAssetDate = a.created_at;
        }
      });
      perRelease.push({
        tag: rel.tag_name,
        url: rel.html_url,
        published: rel.published_at,
        prerelease: !!rel.prerelease,
        count: relTotal
      });
    });

    var platforms = [];
    [OTHER].concat(PLATFORMS).forEach(function (p) {
      var e = perPlatform[p.key];
      if (e && e.count > 0) platforms.push(e);
    });
    platforms.sort(function (a, b) { return b.count - a.count; });

    return {
      total: total,
      explorer: explorer,
      platforms: platforms,
      byKind: byKind,
      perRelease: perRelease,
      releaseCount: perRelease.length,
      latest: perRelease.length ? perRelease[0] : null,
      firstAssetDate: firstAssetDate
    };
  }

  // ---- rendering -----------------------------------------------------------

  var reduceMotion =
    window.matchMedia &&
    window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  // The big number, one digit on each drum like in the old visitor counters.
  function digits(node, n) {
    node.textContent = "";
    String(n).split("").forEach(function (d) {
      var drum = document.createElement("span");
      drum.setAttribute("aria-hidden", "true");
      drum.textContent = d;
      node.appendChild(drum);
    });
  }

  function countUp(node, to) {
    node.setAttribute("aria-label", fmt(to));
    if (reduceMotion || to <= 0 || document.hidden) { digits(node, to); return; }
    var dur = 900;
    var start = null;
    function frame(ts) {
      if (start === null) start = ts;
      var t = Math.min((ts - start) / dur, 1);
      var eased = 1 - Math.pow(1 - t, 3); // easeOutCubic
      digits(node, Math.round(to * eased));
      if (t < 1) requestAnimationFrame(frame);
    }
    requestAnimationFrame(frame);
    // Safety net: rAF is throttled/paused in background tabs, so guarantee
    // the final value lands even if the animation never gets to run.
    setTimeout(function () { digits(node, to); }, dur + 250);
  }

  function percent(count, total) {
    if (!total) return "0%";
    return ((count / total) * 100).toFixed(1).replace(".", ",") + "%";
  }

  // The bars are drawn against the longest one, the percentage is a share of all.
  function bars(host, rows, total) {
    var most = Math.max.apply(null, rows.map(function (r) { return r.count; }));
    host.textContent = "";
    rows.forEach(function (r) {
      var li = document.createElement("li");
      li.innerHTML =
        '<span class="slupki__n"></span>' +
        '<span class="slupki__t"><span></span></span>' +
        '<span class="slupki__w"><b></b> <span class="cichy"></span></span>';
      var name = li.querySelector(".slupki__n");
      if (r.href) {
        var a = document.createElement("a");
        a.href = r.href;
        a.target = "_blank";
        a.rel = "noopener";
        a.textContent = r.label;
        name.appendChild(a);
      } else {
        name.textContent = r.label;
      }
      li.querySelector(".slupki__t span").style.width = (most ? (r.count / most) * 100 : 0) + "%";
      li.querySelector("b").textContent = fmt(r.count);
      li.querySelector(".cichy").textContent = percent(r.count, total);
      host.appendChild(li);
    });
  }

  function render(data) {
    el("stats-state").hidden = true;
    el("stats-lead").hidden = false;
    el("stats-body").hidden = false;

    // data.total is GitHub alone; the lists below that split it by platform,
    // family and release stay a share of that.
    var grandTotal = data.total + ITCH.downloads;

    countUp(el("total-num"), grandTotal);
    el("stats-since").textContent = new Date(data.firstAssetDate)
      .toLocaleDateString("pl-PL", { day: "numeric", month: "long", year: "numeric" });

    el("sc-total").textContent = fmt(grandTotal);
    el("sc-releases-num").textContent = fmt(data.releaseCount);
    el("sc-latest").textContent = data.latest ? data.latest.tag.replace(/^v/, "") : "-";
    el("sc-top").textContent = data.platforms.length ? data.platforms[0].meta.label : "-";

    bars(el("platform-bars"), data.platforms.map(function (p) {
      return { label: p.meta.label, count: p.count };
    }), data.total);

    bars(el("release-bars"), data.perRelease.map(function (r) {
      return { label: r.tag.replace(/^v/, ""), count: r.count, href: r.url };
    }), data.total);

    // The same downloads rolled up into the families from data/families.yaml,
    // as one stacked bar. Families with zero downloads are dropped, so it shows
    // only what people actually play on.
    var split = el("split-bar");
    var legend = el("split-legend");
    var said = [];
    split.textContent = "";
    legend.textContent = "";
    FAMILIES.forEach(function (f) {
      var count = data.byKind[f.key] || 0;
      if (count <= 0) return;
      var seg = document.createElement("span");
      seg.style.flex = count + " 0 0";
      seg.style.background = f.color;
      split.appendChild(seg);

      var item = document.createElement("li");
      var dot = document.createElement("i");
      dot.style.background = f.color;
      var text = document.createElement("span");
      var name = document.createElement("b");
      name.textContent = f.label;
      text.appendChild(name);
      text.appendChild(document.createTextNode(" " + fmt(count) + ", " + percent(count, data.total)));
      item.appendChild(dot);
      item.appendChild(text);
      legend.appendChild(item);
      said.push(f.label + " " + percent(count, data.total));
    });
    split.setAttribute("aria-label", said.join(", "));

    if (ITCH.downloads > 0) {
      bars(el("source-bars"), [
        { label: "GitHub", count: data.total, href: "https://github.com/" + REPO + "/releases" },
        { label: "itch.io", count: ITCH.downloads, href: ITCH.url }
      ], grandTotal);
      el("source-section").hidden = false;
    }

    if (data.explorer > 0) {
      el("stats-explorer-num").textContent = fmt(data.explorer);
      el("stats-explorer").hidden = false;
    }

    el("stats-stamp").textContent = new Date()
      .toLocaleTimeString("pl-PL", { hour: "2-digit", minute: "2-digit" });
  }

  function showError() {
    var state = el("stats-state");
    state.hidden = false;
    state.innerHTML =
      "GitHub nie odpowiada, więc nie policzę. Spróbuj za chwilę albo zajrzyj na " +
      '<a href="https://github.com/' + REPO + '/releases" target="_blank" rel="noopener">' +
      "stronę wydań</a>.";
  }

  function readCache() {
    try {
      var raw = localStorage.getItem(CACHE_KEY);
      if (!raw) return null;
      return JSON.parse(raw);
    } catch (e) { return null; }
  }
  function writeCache(data) {
    try {
      localStorage.setItem(CACHE_KEY, JSON.stringify({ t: Date.now(), data: data }));
    } catch (e) { /* private mode / quota — ignore */ }
  }

  function load() {
    // Instant paint from fresh-enough cache, then refresh in background.
    var cached = readCache();
    if (cached && cached.data) {
      render(cached.data);
      if (Date.now() - cached.t < CACHE_TTL_MS) return; // still fresh, skip refetch
    }

    fetch(API, { headers: { Accept: "application/vnd.github+json" } })
      .then(function (r) {
        if (!r.ok) throw new Error("HTTP " + r.status);
        return r.json();
      })
      .then(function (releases) {
        if (!Array.isArray(releases)) throw new Error("bad payload");
        var data = aggregate(releases);
        writeCache(data);
        render(data);
      })
      .catch(function () {
        if (!(cached && cached.data)) showError();
      });
  }

  load();
})();
