import Image from "next/image";

export default function Hero() {
  return (
    <section id="top" className="relative overflow-hidden bg-paper text-ink">
      <div className="pointer-events-none absolute inset-0 dot-grid opacity-50" />

      <div className="relative mx-auto max-w-7xl px-5 pb-16 pt-32 sm:px-8 lg:pt-40">
        <div className="grid items-center gap-12 lg:grid-cols-[1.1fr_1fr]">
          {/* copy + CTA */}
          <div className="max-w-2xl">
            <p className="mb-6 inline-flex items-center gap-2 rounded-full border border-ink/15 px-3.5 py-1.5 text-xs font-medium text-ink-soft">
              <span className="h-1.5 w-1.5 rounded-full bg-moss" />
              Founders Edition · Built to order
            </p>

            <h1 className="display text-6xl font-bold text-ink sm:text-7xl lg:text-[5.5rem]">
              The Qur&apos;an,
              <br />
              nothing else.
            </h1>

            <p className="mt-7 max-w-xl text-lg leading-relaxed text-ink-soft">
              A small, focused handheld for reading, listening to, and
              memorizing the Qur&apos;an. No feeds. No notifications. No apps
              fighting for your attention — just the Book, anywhere you go.
            </p>

            <div className="mt-8 flex flex-wrap items-center gap-3">
              <a
                href="/preorder"
                className="inline-flex items-center gap-3 rounded-full bg-ink px-7 py-3.5 text-base font-semibold text-paper transition-colors hover:bg-moss"
              >
                Pre-order now
                <span className="rounded-full bg-paper/15 px-2.5 py-0.5 text-xs">
                  $25 deposit
                </span>
              </a>
              <a
                href="#design"
                className="inline-flex items-center gap-2 rounded-full border border-ink/25 px-7 py-3.5 text-base font-medium text-ink transition-colors hover:border-ink/60"
              >
                Explore the device
              </a>
            </div>

            <div className="mt-8 flex flex-wrap items-center gap-x-5 gap-y-2 text-sm text-ink-soft">
              <span className="font-semibold text-ink">$129 Founders</span>
              <span className="h-3 w-px bg-ink/20" />
              <span>Refundable deposit</span>
              <span className="h-3 w-px bg-ink/20" />
              <span>Ships 2026</span>
            </div>
          </div>

          {/* device */}
          <div className="relative">
            <div className="relative mx-auto max-w-sm overflow-hidden rounded-[2rem] border border-line bg-sage shadow-[0_30px_80px_-30px_rgba(55,52,43,0.35)]">
              <Image
                src="/renders/front.png"
                alt="PalmQuran — Founders Edition"
                width={1400}
                height={1800}
                priority
                className="h-auto w-full"
              />
            </div>
            <p className="arabic mt-5 text-center text-xl text-ink/35">
              بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ
            </p>
          </div>
        </div>
      </div>
    </section>
  );
}
