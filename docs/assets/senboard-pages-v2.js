(() => {
  const LANGS = window.SENBOARD_LANGS || [
    { code: "en", short: "EN", native: "English" },
    { code: "vi", short: "VI", native: "Tiếng Việt" },
    { code: "es", short: "ES", native: "Español" },
    { code: "pt", short: "PT", native: "Português" },
    { code: "fr", short: "FR", native: "Français" },
    { code: "de", short: "DE", native: "Deutsch" },
    { code: "id", short: "ID", native: "Bahasa Indonesia" },
    { code: "it", short: "IT", native: "Italiano" },
    { code: "zh-hans", short: "简中", native: "简体中文" },
    { code: "zh-hant", short: "繁中", native: "繁體中文" },
    { code: "ja", short: "日本語", native: "日本語" },
    { code: "ko", short: "한국어", native: "한국어" },
    { code: "ar", short: "العربية", native: "العربية" },
    { code: "th", short: "ไทย", native: "ไทย" },
    { code: "ru", short: "РУ", native: "Русский" }
  ];
  const CODES = new Set(LANGS.map(l => l.code));
  const query = new URLSearchParams(location.search);

  const normalizeLang = raw => {
    if (!raw) return null;
    const s = String(raw).toLowerCase().trim().replace(/_/g, "-");
    if (s === "zh-hant" || s === "zh-tw" || s === "zh-hk" || s === "zh-mo") return "zh-hant";
    if (s === "zh-hans" || s === "zh-cn" || s === "zh-sg" || s === "zh") return "zh-hans";
    const base = s.split("-")[0];
    if (base === "in") return "id";
    return CODES.has(base) ? base : null;
  };

  const savedLanguage = () => {
    try {
      return normalizeLang(localStorage.getItem("senboard_lang"));
    } catch (_) {
      return null;
    }
  };

  const initialLanguage = () => {
    const requested = normalizeLang(query.get("lang"));
    if (requested) return requested;
    const stored = savedLanguage();
    if (stored) return stored;
    return "en";
  };

  const localizedPages = ["index", "support", "privacy", "terms", "feedback", "research", "showcase"];
  function updateLinks(lang) {
    const code = normalizeLang(lang) || "en";
    document.querySelectorAll("a[href]").forEach(link => {
      const href = link.getAttribute("href");
      if (!href || href.startsWith("#")) return;
      let target;
      try {
        target = new URL(href, location.href);
      } catch (_) {
        return;
      }
      if (target.origin !== location.origin) return;
      const name = target.pathname === "/" ? "index" : target.pathname.split("/").pop().replace(/\.html$/, "");
      if (!localizedPages.includes(name)) return;
      if (location.hostname === "senboard.app") target.pathname = name === "index" ? "/" : "/" + name;
      if (code === "en") {
        target.searchParams.delete("lang");
      } else {
        target.searchParams.set("lang", code);
      }
      link.href = target.href;
    });
  }

  function rememberLanguage(lang, updateAddress) {
    const code = normalizeLang(lang) || "en";
    document.documentElement.dir = code === "ar" ? "rtl" : "ltr";
    if (updateAddress) {
      try {
        localStorage.setItem("senboard_lang", code);
      } catch (_) {}
      if (["http:", "https:"].includes(location.protocol)) {
        const url = new URL(location.href);
        if (code === "en") {
          url.searchParams.delete("lang");
        } else {
          url.searchParams.set("lang", code);
        }
        history.replaceState(null, "", url);
      }
    }
  }

  function buildSubpageSelector(container, onChange) {
    if (!container) return null;
    let sel = container.querySelector("select.sb-lang-select");
    if (!sel) {
      container.innerHTML =
        '<span class="sb-locale-label" aria-hidden="true">EN</span>' +
        '<svg class="sb-locale-caret" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><polyline points="6 9 12 15 18 9"></polyline></svg>';
      sel = document.createElement("select");
      sel.className = "sb-lang-select";
      sel.setAttribute("aria-label", "Language");
      LANGS.forEach(item => {
        const opt = document.createElement("option");
        opt.value = item.code;
        opt.textContent = item.native;
        sel.appendChild(opt);
      });
      container.appendChild(sel);
      sel.addEventListener("change", () => onChange(sel.value));
    }
    return sel;
  }

  function syncLanguageOnlyElements(lang) {
    const code = normalizeLang(lang) || "en";
    document.querySelectorAll("[data-vi-only]").forEach(node => {
      node.hidden = code !== "vi";
    });
  }

  function setSubpageLanguage(lang, updateAddress = false) {
    const code = normalizeLang(lang) || "en";
    const contentFallback = code === "vi" ? "vi" : "en";
    const subDict = (window.SENBOARD_SUB_I18N && (window.SENBOARD_SUB_I18N[code] || window.SENBOARD_SUB_I18N.en)) || null;

    document.documentElement.lang = code;
    rememberLanguage(code, updateAddress);
    syncLanguageOnlyElements(code);

    document.querySelectorAll("[data-lang-content]").forEach(node => {
      const hasExact = !!node.parentElement && !!node.parentElement.querySelector('[data-lang-content="' + code + '"]');
      const activeLang = hasExact ? code : contentFallback;
      node.hidden = node.dataset.langContent !== activeLang;
    });

    document.querySelectorAll("[data-en]").forEach(node => {
      node.textContent = node.dataset[code] || node.dataset[contentFallback] || node.dataset.en;
    });

    if (subDict) {
      document.querySelectorAll("[data-sub-i18n]").forEach(node => {
        const key = node.getAttribute("data-sub-i18n");
        if (subDict[key]) node.textContent = subDict[key];
      });
      const pageKey = document.body.dataset.sbPage;
      if (pageKey && subDict[pageKey + "_title"]) {
        document.title = subDict[pageKey + "_title"];
      }
      const sel = document.querySelector("select.sb-lang-select");
      if (sel) {
        sel.value = code;
        if (subDict.lang_label) sel.setAttribute("aria-label", subDict.lang_label);
      }
      const lbl = document.querySelector(".sb-locale-label");
      const langObj = LANGS.find(l => l.code === code);
      if (lbl) lbl.textContent = langObj ? langObj.native : code.toUpperCase();
    }

    document.querySelectorAll("[data-en-placeholder]").forEach(node => {
      node.placeholder = node.dataset[code + "Placeholder"] || node.dataset[contentFallback + "Placeholder"] || node.dataset.enPlaceholder;
    });
    document.querySelectorAll("[data-en-label]").forEach(node => {
      node.setAttribute("aria-label", node.dataset[code + "Label"] || node.dataset[contentFallback + "Label"] || node.dataset.enLabel);
    });

    const title = document.querySelector("title[data-title-en]");
    if (title && (!subDict || !document.body.dataset.sbPage)) {
      document.title = title.dataset[contentFallback === "en" ? "titleEn" : "titleVi"];
    }

    updateLinks(code);
    document.dispatchEvent(new CustomEvent("senboard:language", { detail: code }));
  }

  window.SenBoardSite = {
    languages: LANGS,
    normalizeLang,
    initialLanguage,
    updateLinks,
    rememberLanguage,
    syncLanguageOnlyElements
  };

  if (!document.body.classList.contains("sb-page")) return;
  const localeBox = document.querySelector(".sb-locale");
  buildSubpageSelector(localeBox, nextLang => setSubpageLanguage(nextLang, true));
  setSubpageLanguage(initialLanguage(), false);
})();
