/* Quadra site behavior: instrument tabs, audio player (one at a time),
   language switcher, manual TOC filter + scrollspy. No dependencies. */
(function () {
  "use strict";

  /* ---- instrument tabs ---- */
  var tabButtons = document.querySelectorAll(".tabs button[data-tab]");
  function selectTab(id) {
    tabButtons.forEach(function (b) {
      b.setAttribute("aria-selected", b.getAttribute("data-tab") === id ? "true" : "false");
    });
    document.querySelectorAll(".panel[data-panel]").forEach(function (p) {
      p.classList.toggle("active", p.getAttribute("data-panel") === id);
    });
    stopAllAudio();
  }
  tabButtons.forEach(function (b) {
    b.addEventListener("click", function () { selectTab(b.getAttribute("data-tab")); });
  });

  /* ---- audio: one track at a time ---- */
  var currentAudio = null;
  var currentBtn = null;

  function stopAllAudio() {
    if (currentAudio) {
      currentAudio.pause();
      currentAudio.currentTime = 0;
    }
    if (currentBtn) {
      currentBtn.closest(".track").classList.remove("playing");
    }
    currentAudio = null;
    currentBtn = null;
  }

  document.querySelectorAll(".track").forEach(function (track) {
    var btn = track.querySelector("button.play");
    var audio = track.querySelector("audio");
    if (!btn || !audio) return;
    btn.addEventListener("click", function () {
      if (currentAudio === audio && !audio.paused) {
        stopAllAudio();
        return;
      }
      stopAllAudio();
      currentAudio = audio;
      currentBtn = btn;
      track.classList.add("playing");
      audio.play().catch(function () {
        track.classList.remove("playing");
      });
      audio.onended = stopAllAudio;
    });
  });

  /* ---- language switcher ---- */
  document.querySelectorAll("select.lang").forEach(function (sel) {
    sel.addEventListener("change", function () {
      var target = sel.options[sel.selectedIndex].getAttribute("data-href");
      if (target) window.location.href = target;
    });
  });

  /* ---- manual TOC filter + scrollspy ---- */
  var filter = document.querySelector(".toc input.filter");
  if (filter) {
    filter.addEventListener("input", function () {
      var q = filter.value.trim().toLowerCase();
      document.querySelectorAll(".toc li").forEach(function (li) {
        var text = li.textContent.toLowerCase();
        li.classList.toggle("hidden", q.length > 0 && text.indexOf(q) === -1);
      });
    });
  }

  var tocLinks = Array.prototype.slice.call(document.querySelectorAll(".toc a[href^='#']"));
  var sections = tocLinks.map(function (a) {
    return document.querySelector(a.getAttribute("href"));
  });

  function onScroll() {
    var pos = window.scrollY + 90;
    var best = -1;
    sections.forEach(function (sec, i) {
      if (sec && sec.offsetTop <= pos) best = i;
    });
    tocLinks.forEach(function (a, i) {
      a.classList.toggle("active", i === best);
    });
  }
  if (tocLinks.length) {
    window.addEventListener("scroll", onScroll, { passive: true });
    onScroll();
  }
})();
