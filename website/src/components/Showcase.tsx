import Image from "next/image";
import { SHOWCASE } from "@/lib/content";
import Reveal from "./Reveal";

export default function Showcase() {
  return (
    <section className="relative bg-paper text-ink">
      <div className="relative mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <Reveal className="mb-14 max-w-3xl">
          <h2 className="display text-5xl font-bold sm:text-6xl">
            Made for reading, not scrolling
          </h2>
        </Reveal>

        <div className="grid gap-6 md:grid-cols-3">
          {SHOWCASE.map((s, i) => (
            <Reveal
              key={s.title}
              delay={i * 90}
              as="article"
              className="group flex flex-col"
            >
              <div className="overflow-hidden rounded-2xl border border-line bg-sage">
                <Image
                  src={s.src}
                  alt={s.title}
                  width={1400}
                  height={1050}
                  className="h-auto w-full object-cover transition-transform duration-500 group-hover:scale-[1.03]"
                />
              </div>
              <h3 className="display mt-5 text-lg font-semibold text-ink">
                {s.title}
              </h3>
              <p className="mt-2 text-sm leading-relaxed text-ink-soft">
                {s.body}
              </p>
            </Reveal>
          ))}
        </div>
      </div>
    </section>
  );
}
