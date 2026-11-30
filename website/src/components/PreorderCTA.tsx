import Link from "next/link";
import { DEPOSIT_CENTS, EDITION, computeTotalCents, formatUSD } from "@/lib/products";

export default function PreorderCTA() {
  const basePrice = computeTotalCents({ storage: "16" });

  return (
    <section id="reserve" className="relative overflow-hidden bg-sage text-ink">
      <div className="relative mx-auto max-w-4xl px-5 py-28 text-center sm:px-8 sm:py-36">
        <p className="mb-5 text-sm font-semibold text-moss">
          {EDITION.name} · built to order
        </p>
        <h2 className="display text-6xl font-bold text-ink sm:text-7xl lg:text-8xl">
          Reserve your unit
        </h2>
        <p className="mx-auto mt-7 max-w-lg text-lg text-ink-soft">
          Each unit is built by hand, one at a time. Place a small refundable deposit to claim
          your place in the queue — then follow yours through every stage of the build.
        </p>

        <div className="mt-10 flex flex-col items-center justify-center gap-3 sm:flex-row">
          <Link
            href="/preorder"
            className="inline-flex w-full items-center justify-center gap-3 rounded-full bg-ink px-8 py-4 text-base font-semibold text-paper transition-colors hover:bg-moss sm:w-auto"
          >
            Pre-order now
            <span className="rounded-full bg-paper/15 px-2.5 py-0.5 text-xs">
              {formatUSD(DEPOSIT_CENTS)}
            </span>
          </Link>
          <Link
            href="/track"
            className="inline-flex w-full items-center justify-center rounded-full border border-ink/25 px-8 py-4 text-base font-medium text-ink transition-colors hover:border-ink/60 sm:w-auto"
          >
            Track your order
          </Link>
        </div>

        <p className="mt-8 text-sm text-ink-soft">
          From {formatUSD(basePrice)} · refundable until production · ships worldwide
        </p>
      </div>
    </section>
  );
}
