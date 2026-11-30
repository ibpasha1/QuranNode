import { FEATURE_CARDS } from "@/lib/content";
import { CARD_ART } from "./icons";
import Reveal from "./Reveal";

export default function FeatureCards() {
  return (
    <section id="features" className="bg-paper text-ink">
      <div className="mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <Reveal className="mb-12 flex flex-col gap-5 sm:flex-row sm:items-end sm:justify-between">
          <div className="max-w-2xl">
            <h2 className="display text-5xl font-bold text-ink sm:text-6xl">
              Read. Listen. Learn. Grow.
            </h2>
          </div>
          <p className="max-w-sm text-sm text-ink-soft">
            Four quiet tools, each designed to keep you with the Qur&apos;an a
            little longer than yesterday.
          </p>
        </Reveal>

        <div className="grid gap-5 md:grid-cols-2">
          {FEATURE_CARDS.map((c, i) => {
            const Art = CARD_ART[c.art];
            return (
              <Reveal
                key={c.title}
                delay={(i % 2) * 80}
                as="article"
                className="group flex flex-col justify-between rounded-2xl border border-line bg-sage p-8 transition-colors hover:bg-sage-2 sm:p-10"
              >
                <div>
                  <p className="mb-3 text-xs font-semibold uppercase tracking-[0.12em] text-moss">
                    {c.eyebrow}
                  </p>
                  <h3 className="display text-2xl font-semibold text-ink sm:text-3xl">
                    {c.title}
                  </h3>
                </div>
                <div className="my-8 text-moss">
                  <Art className="h-32 w-full" />
                </div>
                <p className="text-sm leading-relaxed text-ink-soft">{c.body}</p>
              </Reveal>
            );
          })}
        </div>
      </div>
    </section>
  );
}
