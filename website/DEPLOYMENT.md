# Deploying PalmQuran (Raspberry Pi 5 · Docker)

The site is a single Next.js 16 app that serves the marketing pages, the pre-order
checkout, the customer order-tracker, and an admin build console. Orders live in a
SQLite database on a mounted volume, so they survive restarts and rebuilds.

```
/preorder          → configure a device, pay a refundable deposit (Stripe)
/preorder/success  → confirms the deposit, shows the order number
/track             → customer looks up status by order # + email
/admin             → password-gated console to advance the build & add tracking
/api/*             → checkout, Stripe webhook, tracking, admin
```

## 1. Configure environment

```bash
cp .env.example .env
# then edit .env
```

| Variable | What it is |
| --- | --- |
| `SITE_URL` | Public URL, e.g. `https://palmquran.com`. Used for Stripe redirects. If empty, the request origin is used. |
| `STRIPE_SECRET_KEY` | Stripe secret key. Start with a **test** key (`sk_test_…`). |
| `STRIPE_WEBHOOK_SECRET` | Signing secret of your webhook endpoint (`whsec_…`). See step 2. |
| `ADMIN_PASSWORD` | Password for the `/admin` console. Pick something strong. |
| `ADMIN_SESSION_SECRET` | (Optional) secret used to sign the admin cookie. Defaults to `ADMIN_PASSWORD`. |
| `DATABASE_PATH` | Where the SQLite file lives. In Docker this is `/data/orders.db` (set by compose). |

> **Before Stripe is set up:** with no `STRIPE_SECRET_KEY`, checkout runs in a *simulated*
> (no‑charge) mode so you can click through the whole flow in development. In production
> this is **off** unless you explicitly set `ALLOW_FAKE_CHECKOUT=1`. Leave it unset for live.

## 2. Set up Stripe (refundable deposit)

1. Create an account at [stripe.com](https://stripe.com) and stay in **Test mode** while you try it.
2. **Developers → API keys** → copy the *Secret key* into `STRIPE_SECRET_KEY`.
3. **Developers → Webhooks → Add endpoint**:
   - URL: `https://<your-domain>/api/stripe/webhook`
   - Events: `checkout.session.completed` (and optionally `checkout.session.async_payment_succeeded`).
   - After creating it, copy the **Signing secret** (`whsec_…`) into `STRIPE_WEBHOOK_SECRET`.
4. The deposit amount and device pricing are code, not Stripe products — edit
   `src/lib/products.ts` (`DEPOSIT_CENTS`, `EDITION.basePriceCents`, storage upgrades).
5. **Refunds** (while the deposit is "refundable until production") are issued from the
   Stripe dashboard on that payment. The order's status in `/admin` is managed separately.

The success page also confirms the deposit directly (as a fallback), so a missed webhook
won't lose an order — but the webhook is what catches customers who close the tab.

## 3. Build & run with Docker

On the Pi (arm64), from this `website/` directory:

```bash
docker compose up -d --build
```

- Serves on `http://<pi-ip>:3000`.
- The SQLite DB persists in the named volume `mpq-data` (at `/data/orders.db`).
- `restart: unless-stopped` brings it back after reboots.

Update after pulling new code:

```bash
docker compose up -d --build
```

View logs: `docker compose logs -f web`

## 4. Expose it to the internet

Stripe needs to reach `/api/stripe/webhook`, and customers need to reach the site, over
HTTPS. On a home server the simplest options are:

- **Cloudflare Tunnel** (`cloudflared`) — no port forwarding, free TLS. Point a tunnel at
  `http://localhost:3000` and map your domain. Set `SITE_URL` to that domain.
- **Reverse proxy** (Caddy or nginx) on the Pi terminating TLS in front of port 3000, with
  your router forwarding 80/443.

Either way, set `SITE_URL=https://your-domain` in `.env` and point the Stripe webhook there.

## 5. Back up the database

The whole store is one SQLite file. To copy it out of the named volume:

```bash
docker compose cp web:/data/orders.db ./orders-backup-$(date +%F).db
```

(Or switch the compose volume to a bind mount like `./data:/data` to keep the file on the
host directly.) WAL files (`-wal`, `-shm`) are fine to leave; copying the `.db` while the
app is briefly stopped gives the cleanest snapshot.

## 6. Everyday operations

- **Advance a build:** sign in at `/admin`, change an order's stage, and (when shipping) add
  the carrier + tracking number. Customers see it immediately on `/track`.
- **Queue position** is computed automatically — a unit is "in the queue" through the
  *Reserved → Pre-build → In production* stages and drops out once it's shipped.
- **Change what's offered / priced:** `src/lib/products.ts`.
- **Change the build stages / wording:** `src/lib/pipeline.ts`.

## Local development

```bash
npm install
npm run dev     # http://localhost:3000  (simulated checkout, no Stripe needed)
# optional: ADMIN_PASSWORD=dev npm run dev   to try /admin
```

The dev DB defaults to `./.data/orders.db` (git-ignored).
