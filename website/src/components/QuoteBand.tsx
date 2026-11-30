import { CLOSING_STATS } from "@/lib/content";
import Reveal from "./Reveal";

export default function QuoteBand() {
  return (
    <section id="learn" className="relative overflow-hidden bg-ink text-paper">
      <div className="relative mx-auto max-w-5xl px-5 py-24 text-center sm:px-8 sm:py-32">
        <Reveal>
          <p className="arabic mx-auto max-w-2xl text-3xl leading-relaxed text-gold sm:text-4xl">
            وَنُنَزِّلُ مِنَ الْقُرْآنِ مَا هُوَ شِفَاءٌ وَرَحْمَةٌ لِّلْمُؤْمِنِينَ
          </p>
          <p className="mx-auto mt-7 max-w-xl text-lg leading-relaxed text-paper/75">
            &ldquo;And We send down of the Qur&apos;an that which is a healing and
            a mercy for the believers.&rdquo;
          </p>
          <p className="mt-4 text-xs tracking-wide text-paper/45">
            Surah Al-Isra · 17:82
          </p>
        </Reveal>

        <Reveal delay={120} className="mt-16 grid grid-cols-3 gap-6 border-t border-paper/15 pt-12">
          {CLOSING_STATS.map((s) => (
            <div key={s.label}>
              <div className="display text-5xl font-bold text-paper sm:text-6xl">
                {s.value}
              </div>
              <div className="mt-3 text-xs tracking-wide text-paper/55">
                {s.label}
              </div>
            </div>
          ))}
        </Reveal>
      </div>
    </section>
  );
}
