import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";
import PageHeader from "@/components/PageHeader";
import Footer from "@/components/Footer";
import Configurator from "@/components/preorder/Configurator";
import { STAGES } from "@/lib/pipeline";
import { DEPOSIT_CENTS, EDITION, computeTotalCents, formatUSD } from "@/lib/products";

export const metadata: Metadata = {
  title: "Pre-order — PalmQuran",
  description:
    "Reserve your Founders Edition PalmQuran. Hand-built to order with a small refundable deposit, then tracked through every stage of the build.",
};

const INCLUDED = [
  "The device — ivory face, Madinah Green body, brass dial",
  "microSD preloaded with the full mushaf, your reciter & translation",
  "Braided USB-C charging cable",
  "Numbered Founders certificate & du‘ā card",
  "Lifetime over-the-air firmware updates",
  "One-year limited warranty",
];

const STEPS = [
  {
    n: "01",
    title: "Reserve",
    body: "A small, fully refundable deposit holds your place in the build queue.",
  },
  {
    n: "02",
    title: "We build",
    body: "Your unit is assembled, flashed, and hand-checked. Follow every stage live.",
  },
  {
    n: "03",
    title: "Ship",
    body: "We charge the balance only when it’s ready, then send it with tracking.",
  },
];

export default async function PreorderPage({
  searchParams,
}: {
  searchParams: Promise<{ canceled?: string }>;
}) {
  const sp = await searchParams;
  const canceled = sp.canceled === "1";
  const basePrice = computeTotalCents({ storage: "16" });

  return (
    <>
      <PageHeader />
      <main className="bg-paper text-ink">
        {/* Intro band */}
        <section className="relative overflow-hidden bg-paper">
          <div className="pointer-events-none absolute inset-0 dot-grid opacity-50" />
          <div className="relative mx-auto max-w-7xl px-5 pb-10 pt-28 sm:px-8 sm:pt-32">
            <p className="mb-5 inline-flex items-center gap-2 rounded-full border border-ink/15 px-3.5 py-1.5 text-xs font-medium text-ink-soft">
              <span className="h-1.5 w-1.5 rounded-full bg-moss" />
              {EDITION.name} · built to order
            </p>
            <h1 className="display max-w-2xl text-5xl font-bold text-ink sm:text-6xl">
              Reserve your PalmQuran
            </h1>
            <p className="mt-5 max-w-xl text-lg text-ink-soft">
              Each unit is built by hand, one at a time. Place a small refundable deposit to
              claim your spot — then watch yours move through the build.
            </p>
            <p className="mt-6 text-sm text-ink-soft">
              From <span className="font-semibold text-ink">{formatUSD(basePrice)}</span> ·{" "}
              {formatUSD(DEPOSIT_CENTS)} deposit today · balance before shipping
            </p>
          </div>
        </section>

        {canceled && (
          <div className="mx-auto max-w-6xl px-5 pt-6 sm:px-8">
            <div className="rounded-2xl border border-gold/40 bg-gold/10 px-5 py-4 text-sm text-ink/75">
              Checkout was cancelled — nothing was charged. Your configuration is still here
              whenever you’re ready.
            </div>
          </div>
        )}

        {/* Configure */}
        <section className="mx-auto max-w-6xl px-5 py-14 sm:px-8 sm:py-20">
          <div className="grid gap-10 lg:grid-cols-[1fr_minmax(0,27rem)] lg:gap-14">
            {/* Left — device + what's included */}
            <div className="lg:sticky lg:top-24 lg:self-start">
              <div className="overflow-hidden rounded-3xl border border-line bg-sage">
                <Image
                  src="/renders/front.png"
                  alt="PalmQuran — Founders Edition, front view"
                  width={1400}
                  height={1800}
                  priority
                  className="h-auto w-full"
                />
              </div>
              <div className="mt-3 grid grid-cols-3 gap-3">
                {[
                  { src: "/renders/back.png", alt: "Back", w: 1400, h: 1800 },
                  { src: "/renders/exploded.png", alt: "Exploded view", w: 1500, h: 2100 },
                  { src: "/renders/ports.png", alt: "Ports", w: 1600, h: 900 },
                ].map((img) => (
                  <div
                    key={img.src}
                    className="overflow-hidden rounded-2xl border border-line bg-sage"
                  >
                    <Image
                      src={img.src}
                      alt={`PalmQuran — ${img.alt}`}
                      width={img.w}
                      height={img.h}
                      className="h-full w-full object-cover"
                    />
                  </div>
                ))}
              </div>

              <div className="mt-8">
                <p className="text-xs uppercase tracking-[0.22em] text-ink/40">
                  In the box
                </p>
                <ul className="mt-3 space-y-2.5">
                  {INCLUDED.map((item) => (
                    <li key={item} className="flex gap-3 text-sm text-ink/70">
                      <svg
                        aria-hidden
                        viewBox="0 0 24 24"
                        className="mt-0.5 h-4 w-4 shrink-0 text-moss"
                        fill="none"
                        stroke="currentColor"
                        strokeWidth="2"
                        strokeLinecap="round"
                        strokeLinejoin="round"
                      >
                        <path d="m5 12.5 4.5 4.5L19 7" />
                      </svg>
                      {item}
                    </li>
                  ))}
                </ul>
              </div>
            </div>

            {/* Right — configurator */}
            <div>
              <Configurator />
            </div>
          </div>
        </section>

        {/* How pre-order works */}
        <section className="border-t border-line bg-paper-2">
          <div className="mx-auto max-w-6xl px-5 py-16 sm:px-8">
            <h2 className="display text-2xl font-semibold text-ink sm:text-3xl">How pre-ordering works</h2>
            <div className="mt-8 grid gap-6 sm:grid-cols-3">
              {STEPS.map((s) => (
                <div
                  key={s.n}
                  className="rounded-2xl border border-line bg-white p-6"
                >
                  <span className="font-mono text-sm text-moss-dim">{s.n}</span>
                  <h3 className="mt-2 text-lg font-medium text-ink">{s.title}</h3>
                  <p className="mt-1.5 text-sm leading-relaxed text-ink/60">{s.body}</p>
                </div>
              ))}
            </div>

            {/* The build journey */}
            <div className="mt-12 rounded-3xl border border-line bg-white p-6 sm:p-8">
              <p className="text-xs uppercase tracking-[0.22em] text-ink/40">
                The build journey you’ll follow
              </p>
              <ol className="mt-5 flex flex-col gap-4 sm:flex-row sm:items-start sm:gap-2">
                {STAGES.map((stage, i) => (
                  <li key={stage.key} className="flex flex-1 items-start gap-3 sm:flex-col">
                    <span className="flex items-center gap-2 sm:w-full">
                      <span className="grid h-7 w-7 shrink-0 place-items-center rounded-full bg-ink font-mono text-xs text-white">
                        {i + 1}
                      </span>
                      <span className="hidden h-px flex-1 bg-line sm:block" />
                    </span>
                    <span>
                      <span className="block text-sm font-medium text-ink">{stage.label}</span>
                      <span className="mt-0.5 hidden text-xs leading-snug text-ink/50 sm:block">
                        {stage.blurb}
                      </span>
                    </span>
                  </li>
                ))}
              </ol>
              <p className="mt-6 text-sm text-ink/60">
                Already reserved?{" "}
                <Link href="/track" className="font-medium text-moss-dim hover:text-moss">
                  Track your order →
                </Link>
              </p>
            </div>
          </div>
        </section>
      </main>
      <Footer />
    </>
  );
}
