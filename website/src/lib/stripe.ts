// Stripe client. Server-only. When STRIPE_SECRET_KEY is unset we run in a dev
// "simulated checkout" mode (see /api/checkout) so the full flow can be exercised
// locally and on the Pi before live keys are added.

import Stripe from "stripe";

const key = process.env.STRIPE_SECRET_KEY;

export const stripe: Stripe | null = key ? new Stripe(key) : null;

export const stripeConfigured = Boolean(key);

// Allow the simulated (no-charge) checkout only outside production, unless explicitly enabled.
export const allowSimulatedCheckout =
  !stripeConfigured &&
  (process.env.NODE_ENV !== "production" || process.env.ALLOW_FAKE_CHECKOUT === "1");

type StripeAddress = {
  line1?: string | null;
  line2?: string | null;
  city?: string | null;
  state?: string | null;
  postal_code?: string | null;
  country?: string | null;
};

function formatAddress(addr: StripeAddress, phone?: string | null): string {
  const parts = [
    addr.line1,
    addr.line2,
    [addr.postal_code, addr.city].filter(Boolean).join(" "),
    [addr.state, addr.country].filter(Boolean).join(", "),
    phone ? `Tel: ${phone}` : null,
  ].filter((p) => p && String(p).trim());
  return parts.join("\n");
}

// Stripe moves shipping details between fields across API versions; read them defensively.
export function shippingFromSession(
  session: Stripe.Checkout.Session
): { shipName: string | null; shipAddress: string | null } {
  const s = session as unknown as {
    customer_details?: { name?: string | null; address?: StripeAddress | null; phone?: string | null };
    shipping_details?: { name?: string | null; address?: StripeAddress | null };
    collected_information?: { shipping_details?: { name?: string | null; address?: StripeAddress | null } };
  };
  const ship = s.collected_information?.shipping_details ?? s.shipping_details ?? null;
  const name = ship?.name ?? s.customer_details?.name ?? null;
  const addr = ship?.address ?? s.customer_details?.address ?? null;
  return {
    shipName: name,
    shipAddress: addr ? formatAddress(addr, s.customer_details?.phone) : null,
  };
}

// Countries we're prepared to ship the Founders Edition to (Stripe shipping collection).
export const SHIP_COUNTRIES = [
  "US", "CA", "GB", "IE", "FR", "DE", "NL", "BE", "ES", "IT", "PT", "SE", "NO",
  "DK", "FI", "AT", "CH", "PL", "AU", "NZ", "AE", "SA", "QA", "KW", "BH", "OM",
  "MY", "SG", "ID", "PK", "BD", "TR", "ZA", "JP",
] as Stripe.Checkout.SessionCreateParams.ShippingAddressCollection.AllowedCountry[];
