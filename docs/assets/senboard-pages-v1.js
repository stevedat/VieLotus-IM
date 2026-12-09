(() => {
  const query = new URLSearchParams(location.search);
  const valid = value => value === "vi" || value === "en";
  const savedLanguage = () => {
    try {
      return localStorage.getItem("senboard_lang") || localStorage.getItem("vielotus_lang");
    } catch (_) {
      return null;
    }
  };
  const initialLanguage = () => {
    const requested = query.get("lang");
    const stored = savedLanguage();
    if (valid(requested)) return requested;
    if (valid(stored)) return stored;
    return /^vi\b/i.test(navigator.language) ? "vi" : "en";
  };

  const localizedPages = ["index", "support", "privacy", "terms", "feedback", "research", "showcase"];
  function updateLinks(lang) {
    document.querySelectorAll("a[href]").forEach(link => {
      const href = link.getAttribute("href");
      if (!href || href.startsWith("#")) return;
      const target = new URL(href, location.href);
      if (target.origin !== location.origin) return;
      const name = target.pathname === "/" ? "index" : target.pathname.split("/").pop().replace(/\.html$/, "");
      if (!localizedPages.includes(name)) return;
      if (location.hostname === "senboard.app") target.pathname = name === "index" ? "/" : "/" + name;
      target.searchParams.set("lang", lang);
      link.href = target.href;
    });
  }

  function rememberLanguage(lang, updateAddress) {
    try {
      localStorage.setItem("senboard_lang", lang);
    } catch (_) {}
    if (updateAddress && ["http:", "https:"].includes(location.protocol)) {
      const url = new URL(location.href);
      url.searchParams.set("lang", lang);
      history.replaceState(null, "", url);
    }
  }

  function setLanguage(lang, updateAddress = false) {
    document.documentElement.lang = lang;
    rememberLanguage(lang, updateAddress);
    document.querySelectorAll("[data-lang-content]").forEach(node => {
      node.hidden = node.dataset.langContent !== lang;
    });
    document.querySelectorAll("[data-en]").forEach(node => {
      node.textContent = node.dataset[lang];
    });
    document.querySelectorAll("[data-en-placeholder]").forEach(node => {
      node.placeholder = node.dataset[lang + "Placeholder"];
    });
    document.querySelectorAll("[data-en-label]").forEach(node => {
      node.setAttribute("aria-label", node.dataset[lang + "Label"]);
    });
    document.querySelectorAll("[data-site-lang]").forEach(button => {
      button.setAttribute("aria-pressed", button.dataset.siteLang === lang);
    });
    const title = document.querySelector("title[data-title-en]");
    if (title) document.title = title.dataset[lang === "en" ? "titleEn" : "titleVi"];
    updateLinks(lang);
    document.dispatchEvent(new CustomEvent("senboard:language", { detail: lang }));
  }

  window.SenBoardSite = { initialLanguage, updateLinks, rememberLanguage };
  if (!document.body.classList.contains("sb-page")) return;
  document.querySelectorAll("[data-site-lang]").forEach(button => {
    button.addEventListener("click", () => setLanguage(button.dataset.siteLang, true));
  });
  setLanguage(initialLanguage());
})();
