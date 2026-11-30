import Image from "next/image";
import { SPECS } from "@/lib/content";
import Reveal from "./Reveal";

export default function Specs() {
  return (
    <section id="specs" className="bg-paper text-ink">
      <div className="mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <div className="grid gap-12 lg:grid-cols-[1fr_1.3fr] lg:gap-16">
          <Reveal className="lg:sticky lg:top-28 lg:self-start">
            <h2 className="display text-5xl font-bold text-ink sm:text-6xl">
              Tech specs
            </h2>
            <p className="mt-6 max-w-md text-ink-soft">
              Purpose-built hardware — a colour display, real speaker, and
              microSD storage carrying the entire mushaf and its recitation,
              fully offline.
            </p>
            <div className="mt-8 overflow-hidden rounded-2xl border border-line bg-sage">
              <Image
                src="/assets/device-menu.png"
                alt="PalmQuran main menu"
                width={1400}
                height={1050}
                className="h-auto w-full object-cover"
              />
            </div>
          </Reveal>

          <Reveal delay={100} className="space-y-8">
            {SPECS.map((group) => (
              <div key={group.group}>
                <h3 className="display mb-2 text-lg font-semibold text-ink">{group.group}</h3>
                <dl className="space-y-1.5">
                  {group.items.map((it) => (
                    <div
                      key={it.k}
                      className="flex flex-col gap-1 rounded-lg bg-sage px-4 py-3 sm:flex-row sm:items-baseline sm:justify-between sm:gap-6"
                    >
                      <dt className="text-sm font-medium text-ink-soft">{it.k}</dt>
                      <dd className="text-sm text-ink sm:text-right">{it.v}</dd>
                    </div>
                  ))}
                </dl>
              </div>
            ))}
          </Reveal>
        </div>
      </div>
    </section>
  );
}
