import { STAGES, stageIndex } from "@/lib/pipeline";
import { formatUSD } from "@/lib/products";
import { STAGE_ICONS } from "@/components/StageIcons";
import type { PublicOrder } from "@/lib/orders";

function fmtDate(ms: number): string {
  return new Date(ms).toLocaleDateString("en-US", {
    month: "short",
    day: "numeric",
    year: "numeric",
  });
}

export default function Pipeline({ order }: { order: PublicOrder }) {
  const currentIdx = stageIndex(order.status);
  const eventAt = new Map<string, number>();
  order.events.forEach((e) => eventAt.set(e.status, e.at));

  return (
    <div className="overflow-hidden rounded-3xl border border-line bg-white shadow-[0_24px_60px_-30px_rgba(12,21,19,0.3)]">
      {/* header */}
      <div className="flex flex-wrap items-start justify-between gap-4 border-b border-line bg-sage/50 px-6 py-6 sm:px-8">
        <div>
          <p className="text-xs uppercase tracking-[0.25em] text-ink/40">Order</p>
          <p className="font-mono text-2xl tracking-tight text-ink">{order.orderNo}</p>
          <p className="mt-1 text-sm text-ink/55">
            {order.edition} · reserved {fmtDate(order.placedAt)}
          </p>
        </div>
        <span className="rounded-full bg-ink px-4 py-1.5 text-sm font-medium text-white">
          {STAGES[currentIdx]?.label ?? "Reserved"}
        </span>
      </div>

      <div className="px-6 py-8 sm:px-8">
        {order.queue && (
          <div className="mb-8 flex items-center gap-4 rounded-2xl border border-gold/40 bg-gold/10 px-5 py-4">
            <span className="font-mono text-3xl font-semibold text-gold [color:var(--color-gold)]">
              #{order.queue.position}
            </span>
            <div className="text-sm leading-snug text-ink/70">
              <p className="font-medium text-ink">Your place in the build queue</p>
              <p>
                {order.queue.position === 1
                  ? "You’re next up to be built."
                  : `${order.queue.position - 1} ${
                      order.queue.position - 1 === 1 ? "unit is" : "units are"
                    } ahead of yours.`}{" "}
                {order.queue.total} in the queue right now.
              </p>
            </div>
          </div>
        )}

        {/* stepper */}
        <ol className="relative">
          {STAGES.map((stage, i) => {
            const state = i < currentIdx ? "done" : i === currentIdx ? "current" : "todo";
            const Icon = STAGE_ICONS[stage.icon];
            const at = eventAt.get(stage.key);
            const notLast = i < STAGES.length - 1;
            return (
              <li key={stage.key} className="relative flex gap-4 pb-8 last:pb-0">
                {notLast && (
                  <span
                    aria-hidden
                    className={`absolute left-[18px] top-10 bottom-0 w-[2px] -translate-x-1/2 ${
                      i < currentIdx ? "bg-ink" : "bg-line"
                    }`}
                  />
                )}
                <span
                  className={`relative z-10 grid h-9 w-9 shrink-0 place-items-center rounded-full border transition-colors ${
                    state === "done"
                      ? "border-ink bg-ink text-paper"
                      : state === "current"
                        ? "border-gold bg-gold/15 text-[color:var(--color-gold)] ring-4 ring-gold/15"
                        : "border-line bg-paper text-ink/30"
                  }`}
                >
                  <Icon className="h-[18px] w-[18px]" />
                </span>

                <div className="flex-1 pt-0.5">
                  <div className="flex flex-wrap items-baseline justify-between gap-x-4">
                    <h4
                      className={`text-base font-medium ${
                        state === "todo" ? "text-ink/40" : "text-ink"
                      }`}
                    >
                      {stage.label}
                      {state === "current" && (
                        <span className="ml-2 align-middle text-xs font-normal uppercase tracking-wider text-[color:var(--color-gold)]">
                          Now
                        </span>
                      )}
                    </h4>
                    {at && state !== "todo" && (
                      <time className="font-mono text-xs text-ink/40">{fmtDate(at)}</time>
                    )}
                  </div>
                  <p
                    className={`mt-1 max-w-prose text-sm leading-relaxed ${
                      state === "todo" ? "text-ink/35" : "text-ink/60"
                    }`}
                  >
                    {stage.blurb}
                  </p>

                  {stage.key === "shipping" && state !== "todo" && order.tracking && (
                    <div className="mt-3 rounded-xl border border-line bg-sage/50 px-4 py-3 text-sm">
                      <p className="text-ink/55">
                        {order.tracking.carrier ?? "Carrier"} ·{" "}
                        <span className="font-mono text-ink">
                          {order.tracking.number ?? "—"}
                        </span>
                      </p>
                      {order.tracking.url && (
                        <a
                          href={order.tracking.url}
                          target="_blank"
                          rel="noopener noreferrer"
                          className="mt-1 inline-flex items-center gap-1 font-medium text-moss hover:text-ink"
                        >
                          Track the shipment →
                        </a>
                      )}
                    </div>
                  )}
                </div>
              </li>
            );
          })}
        </ol>

        {/* summary */}
        <div className="mt-8 grid gap-6 border-t border-line pt-6 sm:grid-cols-2">
          <div>
            <p className="mb-2 text-xs uppercase tracking-[0.22em] text-ink/40">
              Your configuration
            </p>
            <dl className="space-y-1.5 text-sm">
              {order.config.map((row) => (
                <div key={row.label} className="flex justify-between gap-4">
                  <dt className="text-ink/50">{row.label}</dt>
                  <dd className="text-right font-medium text-ink">{row.value}</dd>
                </div>
              ))}
            </dl>
          </div>
          <div>
            <p className="mb-2 text-xs uppercase tracking-[0.22em] text-ink/40">Payment</p>
            <dl className="space-y-1.5 text-sm">
              <div className="flex justify-between gap-4">
                <dt className="text-ink/50">Device total</dt>
                <dd className="font-medium text-ink">{formatUSD(order.totals.totalCents)}</dd>
              </div>
              <div className="flex justify-between gap-4">
                <dt className="text-ink/50">Deposit paid</dt>
                <dd className="font-semibold text-moss">
                  −{formatUSD(order.totals.depositCents)}
                </dd>
              </div>
              <div className="flex justify-between gap-4 border-t border-line pt-1.5">
                <dt className="text-ink/50">Balance before shipping</dt>
                <dd className="font-semibold text-ink">
                  {formatUSD(order.totals.balanceCents)}
                </dd>
              </div>
            </dl>
          </div>
        </div>
      </div>
    </div>
  );
}
