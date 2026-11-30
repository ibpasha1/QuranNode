import { type NextRequest, NextResponse } from "next/server";
import type Stripe from "stripe";
import { stripe, shippingFromSession } from "@/lib/stripe";
import { confirmDeposit } from "@/lib/orders";

// Stripe requires the raw, unparsed body to verify the signature.
export async function POST(req: NextRequest) {
  const secret = process.env.STRIPE_WEBHOOK_SECRET;
  if (!stripe || !secret) {
    return NextResponse.json({ error: "Webhook not configured." }, { status: 503 });
  }

  const sig = req.headers.get("stripe-signature");
  if (!sig) {
    return NextResponse.json({ error: "Missing signature." }, { status: 400 });
  }

  let event: Stripe.Event;
  try {
    const raw = await req.text();
    event = stripe.webhooks.constructEvent(raw, sig, secret);
  } catch (err) {
    console.error("[webhook] signature verification failed:", err);
    return NextResponse.json({ error: "Invalid signature." }, { status: 400 });
  }

  if (
    event.type === "checkout.session.completed" ||
    event.type === "checkout.session.async_payment_succeeded"
  ) {
    const session = event.data.object as Stripe.Checkout.Session;
    if (session.payment_status === "paid") {
      const { shipName, shipAddress } = shippingFromSession(session);
      confirmDeposit(session.id, {
        paymentIntent:
          typeof session.payment_intent === "string" ? session.payment_intent : null,
        shipName,
        shipAddress,
      });
    }
  }

  return NextResponse.json({ received: true });
}
