import { BULLETS } from "@/lib/content";
import { BULLET_ICONS } from "./icons";
import Reveal from "./Reveal";

export default function FeatureBullets() {
  return (
    <section id="overview" className="bg-paper text-ink">
      <div className="mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <Reveal className="mb-14 max-w-3xl">
          <h2 className="display text-5xl font-bold text-ink sm:text-6xl">
            One device, one purpose
          </h2>
          <p className="mt-6 max-w-xl text-lg text-ink-soft">
            Built to bring you back to the Qur&apos;an — without anything getting
            in the way.
          </p>
        </Reveal>

        <div className="grid gap-px overflow-hidden rounded-2xl border border-line bg-line sm:grid-cols-2 lg:grid-cols-5">
          {BULLETS.map((b, i) => {
            const Icon = BULLET_ICONS[b.icon];
            return (
              <Reveal
                key={b.title}
                delay={i * 60}
                className="flex flex-col items-start bg-sage p-7 transition-colors hover:bg-sage-2"
              >
                <span className="mb-5 grid h-11 w-11 place-items-center rounded-xl bg-ink text-paper">
                  <Icon className="h-5 w-5" />
                </span>
                <h3 className="display text-lg font-semibold text-ink">{b.title}</h3>
                <p className="mt-2 text-sm leading-relaxed text-ink-soft">
                  {b.body}
                </p>
              </Reveal>
            );
          })}
        </div>
      </div>
    </section>
  );
}
