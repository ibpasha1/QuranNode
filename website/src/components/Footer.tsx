const COLUMNS = [
  {
    title: "Product",
    links: ["Overview", "Features", "Specifications", "Reserve"],
  },
  {
    title: "Learn",
    links: ["How it works", "Reading", "Memorization", "Recitation"],
  },
  {
    title: "Company",
    links: ["About", "Contact", "Support", "Privacy"],
  },
];

export default function Footer() {
  return (
    <footer className="border-t border-line bg-paper text-ink">
      <div className="mx-auto max-w-7xl px-5 py-16 sm:px-8">
        <div className="grid gap-12 md:grid-cols-[1.4fr_1fr_1fr_1fr]">
          <div>
            <div className="flex items-center gap-2.5">
              <span className="grid h-9 w-9 place-items-center rounded-lg bg-ink text-paper">
                <span className="arabic text-xl leading-none">ق</span>
              </span>
              <span className="display text-[17px] font-bold tracking-tight text-ink">
                PalmQuran
              </span>
            </div>
            <p className="mt-5 max-w-xs text-sm leading-relaxed text-ink-soft">
              The Qur&apos;an. A brighter you. A distraction-free device that
              keeps the Book always within reach.
            </p>
          </div>

          {COLUMNS.map((col) => (
            <div key={col.title}>
              <h3 className="mb-4 text-xs font-semibold uppercase tracking-[0.12em] text-moss">
                {col.title}
              </h3>
              <ul className="space-y-2.5">
                {col.links.map((l) => (
                  <li key={l}>
                    <a
                      href="#top"
                      className="text-sm text-ink-soft transition-colors hover:text-ink"
                    >
                      {l}
                    </a>
                  </li>
                ))}
              </ul>
            </div>
          ))}
        </div>

        <div className="mt-14 flex flex-col items-start justify-between gap-4 border-t border-line pt-8 sm:flex-row sm:items-center">
          <p className="text-xs text-ink-soft">
            © {new Date().getFullYear()} PalmQuran. Made with sincerity.
          </p>
          <p className="arabic text-sm text-ink-soft">
            وَبِاللَّهِ التَّوْفِيق
          </p>
        </div>
      </div>
    </footer>
  );
}
