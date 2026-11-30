import Image from "next/image";

const HIGHLIGHTS = [
  {
    title: "Warm materials",
    body: "An ivory face, a deep Madinah-green body, and a machined brass dial that invites the thumb.",
  },
  {
    title: "Quiet details",
    body: "A geometric speaker grille and an eight-point star, embossed into the back plate.",
  },
  {
    title: "Made to last",
    body: "USB-C charging, a snap-fit serviceable shell, and a replaceable microSD card.",
  },
];

function Figure({
  src,
  alt,
  w,
  h,
  className = "",
}: {
  src: string;
  alt: string;
  w: number;
  h: number;
  className?: string;
}) {
  return (
    <figure
      className={`overflow-hidden rounded-2xl border border-line bg-sage ${className}`}
    >
      <Image src={src} alt={alt} width={w} height={h} className="h-full w-full object-contain" />
    </figure>
  );
}

export default function DeviceGallery() {
  return (
    <section id="design" className="bg-paper-2 text-ink">
      <div className="mx-auto max-w-7xl px-5 py-24 sm:px-8 sm:py-32">
        <h2 className="display max-w-3xl text-5xl font-bold text-ink sm:text-6xl">
          Considered, down to the last detail
        </h2>
        <p className="mt-6 max-w-xl text-lg leading-relaxed text-ink-soft">
          Small enough to disappear into a pocket, yet made to be kept. Every surface is chosen
          to feel calm in the hand and worthy of the words it carries.
        </p>

        <div className="mt-14 grid gap-4 lg:grid-cols-2">
          <Figure
            src="/renders/exploded.png"
            alt="PalmQuran — exploded view of the enclosure and mainboard"
            w={1500}
            h={2100}
            className="aspect-[4/5] lg:aspect-auto"
          />
          <div className="flex flex-col gap-4">
            <Figure
              src="/renders/back.png"
              alt="PalmQuran — back plate with speaker grille and star emblem"
              w={1400}
              h={1800}
              className="aspect-[4/3]"
            />
            <div className="grid grid-cols-2 gap-4">
              <Figure src="/renders/top.png" alt="PalmQuran — top edge and dial" w={1600} h={900} className="aspect-[16/10]" />
              <Figure src="/renders/ports.png" alt="PalmQuran — USB-C and headphone ports" w={1600} h={900} className="aspect-[16/10]" />
            </div>
          </div>
        </div>

        <div className="mt-14 grid gap-8 border-t border-line pt-10 sm:grid-cols-3">
          {HIGHLIGHTS.map((h) => (
            <div key={h.title}>
              <h3 className="display text-lg font-semibold text-ink">{h.title}</h3>
              <p className="mt-2 text-sm leading-relaxed text-ink-soft">{h.body}</p>
            </div>
          ))}
        </div>
      </div>
    </section>
  );
}
