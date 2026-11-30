import { type NextRequest, NextResponse } from "next/server";
import {
  stripe,
  stripeConfigured,
  allowSimulatedCheckout,
  SHIP_COUNTRIES,
} from "@/lib/stripe";
import {
  CURRENCY,
  DEPOSIT_CENTS,
  EDITION,
  computeTotalCents,
  balanceCents,
  formatUSD,
  normaliseConfig,
  type DeviceConfig,
} from "@/lib/products";
import { attachSession, confirmDeposit, createPendingOrder } from "@/lib/orders";

const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;

function origin(req: NextRequest): string {
  return (
    process.env.SITE_URL ||
    req.headers.get("origin") ||
    req.nextUrl.origin
  ).replace(/\/$/, "");
}

export async function POST(req: NextRequest) {
  let body: { name?: string; email?: string; config?: Partial<DeviceConfig> };
  try {
    body = await req.json();
  } catch {
    return NextResponse.json({ error: "Invalid request." }, { status: 400 });
  }

  const name = (body.name ?? "").trim();
  const email = (body.email ?? "").trim();
  if (name.length < 2) {
    return NextResponse.json({ error: "Please enter your name." }, { status: 400 });
  }
  if (!EMAIL_RE.test(email)) {
    return NextResponse.json({ error: "Please enter a valid email address." }, { status: 400 });
  }

  const config = normaliseConfig(body.config);
  const totalCents = computeTotalCents(config);

  const order = createPendingOrder({
    name,
    email,
    config,
    totalCents,
    depositCents: DEPOSIT_CENTS,
  });

  const base = origin(req);

  // --- Dev / pre-Stripe simulated checkout (no charge) ---------------------
  if (!stripeConfigured) {
    if (!allowSimulatedCheckout) {
      return NextResponse.json(
        { error: "Pre-orders aren’t open just yet. Please check back soon." },
        { status: 503 }
      );
    }
    const fakeSession = `sim_${order.token}`;
    attachSession(order.seq, fakeSession);
    confirmDeposit(fakeSession, { paymentIntent: "sim_pi" });
    return NextResponse.json({
      url: `${base}/preorder/success?order=${order.id}&dev=1`,
    });
  }

  // --- Live Stripe Checkout ------------------------------------------------
  try {
    const session = await stripe!.checkout.sessions.create({
      mode: "payment",
      customer_email: email,
      client_reference_id: order.id,
      line_items: [
        {
          quantity: 1,
          price_data: {
            currency: CURRENCY,
            unit_amount: DEPOSIT_CENTS,
            product_data: {
              name: `PalmQuran — ${EDITION.name}`,
              description: `Refundable deposit for order ${order.id}. Balance of ${formatUSD(
                balanceCents(totalCents)
              )} due before your unit ships.`,
            },
          },
        },
      ],
      shipping_address_collection: { allowed_countries: SHIP_COUNTRIES },
      phone_number_collection: { enabled: true },
      metadata: { orderNo: order.id },
      payment_intent_data: { metadata: { orderNo: order.id } },
      success_url: `${base}/preorder/success?session_id={CHECKOUT_SESSION_ID}`,
      cancel_url: `${base}/preorder?canceled=1`,
    });

    attachSession(order.seq, session.id);

    if (!session.url) {
      return NextResponse.json({ error: "Could not start checkout." }, { status: 502 });
    }
    return NextResponse.json({ url: session.url });
  } catch (err) {
    console.error("[checkout] Stripe error:", err);
    return NextResponse.json(
      { error: "Payment couldn’t be started. Please try again." },
      { status: 502 }
    );
  }
}
