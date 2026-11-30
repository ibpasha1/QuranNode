import type { Metadata } from "next";
import Link from "next/link";
import PageHeader from "@/components/PageHeader";
import Footer from "@/components/Footer";
import { stripe, shippingFromSession } from "@/lib/stripe";
import {
  confirmDeposit,
  getByOrderNo,
  getBySession,
  toPublicOrder,
} from "@/lib/orders";
import type { OrderRow } from "@/lib/db";
import { formatUSD } from "@/lib/products";

export const metadata: Metadata = {
  title: "Order reserved — PalmQuran",
  robots: { index: false },
};

// Confirms the Stripe deposit and writes to the DB on render — always per-request.
export const dynamic = "force-dynamic";

export default async function SuccessPage({
  searchParams,
}: {
  searchParams: Promise<{ session_id?: string; order?: string }>;
}) {
  const sp = await searchParams;
  let order: OrderRow | null = null;

  if (sp.session_id && stripe) {
    try {
      const session = await stripe.checkout.sessions.retrieve(sp.session_id);
      if (session.payment_status === "paid") {
        const { shipName, shipAddress } = shippingFromSession(session);
        confirmDeposit(session.id, {
          paymentIntent:
            typeof session.payment_intent === "string" ? session.payment_intent : null,
          shipName,
          shipAddress,
        });
      }
      order = getBySession(session.id);
    } catch {
      order = null;
    }
  } else if (sp.order) {
    order = getByOrderNo(sp.order);
  }

  return (
    <>
      <PageHeader />
      <main className="bg-paper text-ink">
        <div className="mx-auto max-w-2xl px-5 py-20 sm:px-8">
          {!order ? (
            <Fallback />
          ) : order.deposit_paid !== 1 ? (
            <Pending orderNo={order.id} />
          ) : (
            <Confirmed order={order} />
          )}
        </div>
      </main>
      <Footer />
    </>
  );
}

function Confirmed({ order }: { order: OrderRow }) {
  const pub = toPublicOrder(order);
  return (
    <div className="text-center">
      <span className="mx-auto grid h-16 w-16 place-items-center rounded-full bg-sage text-moss">
        <svg
          viewBox="0 0 24 24"
          className="h-8 w-8"
          fill="none"
          stroke="currentColor"
          strokeWidth="2"
          strokeLinecap="round"
          strokeLinejoin="round"
        >
          <path d="m5 12.5 4.5 4.5L19 7" />
        </svg>
      </span>
      <p className="arabic mt-6 text-xl text-ink/50">جزاك الله خيرًا</p>
      <h1 className="mt-2 display text-3xl font-bold text-ink sm:text-4xl">Your spot is reserved</h1>
      <p className="mx-auto mt-3 max-w-md text-ink/60">
        Your deposit is in and your place in the build queue is held. We’ve sent a confirmation
        to <span className="font-medium text-ink">{order.email}</span>.
      </p>

      <div className="mx-auto mt-8 inline-flex flex-col items-center rounded-2xl border border-line bg-white px-8 py-6">
        <span className="text-xs uppercase tracking-[0.25em] text-ink/40">Your order number</span>
        <span className="mt-1 font-mono text-3xl tracking-tight text-ink">{order.id}</span>
        <span className="mt-1 text-xs text-ink/45">Keep this to track your build.</span>
      </div>

      <div className="mt-8 rounded-2xl border border-line bg-white p-6 text-left">
        <div className="grid gap-6 sm:grid-cols-2">
          <div>
            <p className="mb-2 text-xs uppercase tracking-[0.22em] text-ink/40">Configuration</p>
            <dl className="space-y-1.5 text-sm">
              {pub.config.map((row) => (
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
                <dd className="font-medium text-ink">{formatUSD(pub.totals.totalCents)}</dd>
              </div>
              <div className="flex justify-between gap-4">
                <dt className="text-ink/50">Deposit paid</dt>
                <dd className="font-medium text-moss">
                  {formatUSD(pub.totals.depositCents)}
                </dd>
              </div>
              <div className="flex justify-between gap-4 border-t border-line pt-1.5">
                <dt className="text-ink/50">Balance before shipping</dt>
                <dd className="font-semibold text-ink">{formatUSD(pub.totals.balanceCents)}</dd>
              </div>
            </dl>
          </div>
        </div>
      </div>

      <div className="mt-8 flex flex-col items-center gap-3 sm:flex-row sm:justify-center">
        <Link
          href={`/track?order=${encodeURIComponent(order.id)}`}
          className="w-full rounded-full bg-ink px-7 py-3 text-sm font-semibold text-paper transition-colors hover:bg-moss sm:w-auto"
        >
          Track your order
        </Link>
        <Link
          href="/"
          className="w-full rounded-full border border-line px-7 py-3 text-sm font-medium text-ink/70 transition-colors hover:border-ink/30 sm:w-auto"
        >
          Back to home
        </Link>
      </div>
    </div>
  );
}

function Pending({ orderNo }: { orderNo: string }) {
  return (
    <div className="text-center">
      <h1 className="display text-3xl font-bold text-ink">Finishing up…</h1>
      <p className="mx-auto mt-3 max-w-md text-ink/60">
        Your payment for <span className="font-mono text-ink">{orderNo}</span> is still being
        confirmed. This usually takes a moment — refresh this page shortly, or check your email
        for confirmation.
      </p>
      <Link
        href={`/track?order=${encodeURIComponent(orderNo)}`}
        className="mt-6 inline-block rounded-full border border-line px-7 py-3 text-sm font-medium text-ink/70 hover:border-ink/30"
      >
        Go to tracking
      </Link>
    </div>
  );
}

function Fallback() {
  return (
    <div className="text-center">
      <h1 className="display text-3xl font-bold text-ink">We couldn’t load that order</h1>
      <p className="mx-auto mt-3 max-w-md text-ink/60">
        If you just completed checkout, your confirmation email has your order number. You can
        look up your order’s status anytime.
      </p>
      <Link
        href="/track"
        className="mt-6 inline-block rounded-full bg-ink px-7 py-3 text-sm font-semibold text-paper hover:bg-moss"
      >
        Track an order
      </Link>
    </div>
  );
}
