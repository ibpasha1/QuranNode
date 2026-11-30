"use client";

import { useEffect, useRef } from "react";
import { TESTIMONIALS } from "@/lib/content";

export default function Testimonials() {
  const trackRef = useRef<HTMLDivElement | null>(null);

  const scrollBy = (dir: 1 | -1) => {
    const el = trackRef.current;
    if (!el) return;
    const amount = Math.min(el.clientWidth * 0.8, 420);
    el.scrollBy({ left: dir * amount, behavior: "smooth" });
  };

  // gentle auto-advance, pauses on hover
  useEffect(() => {
    const el = trackRef.current;
    if (!el) return;
    let paused = false;
    const enter = () => (paused = true);
    const leave = () => (paused = false);
    el.addEventListener("pointerenter", enter);
    el.addEventListener("pointerleave", leave);
    const id = window.setInterval(() => {
      if (paused) return;
      const atEnd = el.scrollLeft + el.clientWidth >= el.scrollWidth - 8;
      if (atEnd) el.scrollTo({ left: 0, behavior: "smooth" });
      else el.scrollBy({ left: 340, behavior: "smooth" });
    }, 4200);
    return () => {
      window.clearInterval(id);
      el.removeEventListener("pointerenter", enter);
      el.removeEventListener("pointerleave", leave);
    };
  }, []);

  return (
    <section className="bg-paper-2 text-ink">
      <div className="mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <div className="mb-12 flex items-end justify-between gap-4">
          <div>
            <h2 className="display text-5xl font-bold text-ink sm:text-6xl">
              Time well spent
            </h2>
          </div>
          <div className="hidden gap-2 sm:flex">
            <button
              aria-label="Previous"
              onClick={() => scrollBy(-1)}
              className="grid h-11 w-11 place-items-center rounded-full border border-ink/20 text-ink-soft transition-colors hover:border-ink/50 hover:text-ink"
            >
              ←
            </button>
            <button
              aria-label="Next"
              onClick={() => scrollBy(1)}
              className="grid h-11 w-11 place-items-center rounded-full border border-ink/20 text-ink-soft transition-colors hover:border-ink/50 hover:text-ink"
            >
              →
            </button>
          </div>
        </div>

        <div
          ref={trackRef}
          className="flex snap-x snap-mandatory gap-5 overflow-x-auto pb-4 [scrollbar-width:none] [&::-webkit-scrollbar]:hidden"
        >
          {TESTIMONIALS.map((t, i) => (
            <figure
              key={i}
              className="flex min-w-[280px] max-w-[340px] shrink-0 snap-start flex-col justify-between rounded-2xl border border-line bg-sage p-8"
            >
              <blockquote className="display text-xl leading-snug text-ink">
                &ldquo;{t.quote}&rdquo;
              </blockquote>
              <figcaption className="mt-8 flex items-center gap-3">
                <span className="grid h-10 w-10 place-items-center rounded-full bg-ink text-sm font-semibold text-paper">
                  {t.name.replace(/^A\s+/, "").charAt(0).toUpperCase()}
                </span>
                <span className="leading-tight">
                  <span className="block text-sm font-medium text-ink">
                    {t.name}
                  </span>
                  <span className="block text-xs text-ink-soft">{t.detail}</span>
                </span>
              </figcaption>
            </figure>
          ))}
        </div>
        <p className="mt-4 text-xs text-ink-soft/70">
          Reflections representative of early testers.
        </p>
      </div>
    </section>
  );
}
