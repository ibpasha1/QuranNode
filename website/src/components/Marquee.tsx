const ITEMS = [
  "114 Surahs",
  "6,236 Ayat",
  "Fully offline",
  "Word-synced recitation",
  "Hifz drills",
  "Khatm tracking",
  "No notifications",
  "USB-C",
  "Built to order",
];

export default function Marquee() {
  // duplicated once so the -50% translate loops seamlessly
  const row = [...ITEMS, ...ITEMS];
  return (
    <section className="overflow-hidden bg-ink py-4 text-paper">
      <div className="marquee-track">
        {row.map((item, i) => (
          <span
            key={i}
            className="flex items-center text-sm font-medium"
          >
            <span className="px-7">{item}</span>
            <span aria-hidden className="text-paper/35">
              ✦
            </span>
          </span>
        ))}
      </div>
    </section>
  );
}
