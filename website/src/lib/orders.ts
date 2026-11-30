// Order lifecycle: create (pending) → confirm deposit (reserved) → build stages → delivered.
// Server-only. All reads/writes go through better-sqlite3 (synchronous).

import { randomBytes } from "node:crypto";
import { db, type OrderRow, type EventRow } from "./db";
import {
  balanceCents,
  describeConfig,
  EDITION,
  type DeviceConfig,
} from "./products";
import { QUEUE_STAGES, STAGE_KEYS, stageMeta, type StageKey } from "./pipeline";

const ORDER_NO_BASE = 1000; // first order is PQ-1001

function orderNoFromSeq(seq: number): string {
  return `PQ-${ORDER_NO_BASE + seq}`;
}

function now(): number {
  return Date.now();
}

export type CreateOrderInput = {
  name: string;
  email: string;
  config: DeviceConfig;
  totalCents: number;
  depositCents: number;
};

// Creates a `pending` order (not yet paid) and returns it with its assigned order number.
export function createPendingOrder(input: CreateOrderInput): OrderRow {
  const d = db();
  const token = randomBytes(12).toString("hex");
  const ts = now();

  const tx = d.transaction(() => {
    const info = d
      .prepare(
        `INSERT INTO orders
          (id, token, created_at, updated_at, email, email_lc, name,
           edition, colourway, storage, reciter, translation, engraving,
           total_cents, deposit_cents, status)
         VALUES
          (@id, @token, @ts, @ts, @email, @email_lc, @name,
           @edition, @colourway, @storage, @reciter, @translation, @engraving,
           @total, @deposit, 'pending')`
      )
      .run({
        id: "PENDING", // placeholder; replaced with the seq-derived number below
        token,
        ts,
        email: input.email,
        email_lc: input.email.trim().toLowerCase(),
        name: input.name,
        edition: EDITION.id,
        colourway: input.config.colourway,
        storage: input.config.storage,
        reciter: input.config.reciter,
        translation: input.config.translation,
        engraving: input.config.engraving || null,
        total: input.totalCents,
        deposit: input.depositCents,
      });

    const seq = Number(info.lastInsertRowid);
    const id = orderNoFromSeq(seq);
    d.prepare(`UPDATE orders SET id = ? WHERE seq = ?`).run(id, seq);
    return seq;
  });

  const seq = tx();
  return getBySeq(seq)!;
}

export function attachSession(seq: number, sessionId: string): void {
  db()
    .prepare(`UPDATE orders SET stripe_session_id = ?, updated_at = ? WHERE seq = ?`)
    .run(sessionId, now(), seq);
}

export type ConfirmInput = {
  paymentIntent?: string | null;
  shipName?: string | null;
  shipAddress?: string | null;
};

// Marks an order paid and moves it into the build queue. Idempotent per session id.
export function confirmDeposit(sessionId: string, info: ConfirmInput = {}): OrderRow | null {
  const d = db();
  const order = getBySession(sessionId);
  if (!order) return null;
  if (order.deposit_paid === 1) return order; // already confirmed — no duplicate event

  const ts = now();
  const tx = d.transaction(() => {
    d.prepare(
      `UPDATE orders
         SET deposit_paid = 1,
             status = 'reserved',
             stripe_payment_intent = COALESCE(?, stripe_payment_intent),
             ship_name = COALESCE(?, ship_name),
             ship_address = COALESCE(?, ship_address),
             updated_at = ?
       WHERE seq = ?`
    ).run(
      info.paymentIntent ?? null,
      info.shipName ?? null,
      info.shipAddress ?? null,
      ts,
      order.seq
    );
    addEvent(order.seq, "reserved", "Deposit received — place in queue held.", ts);
  });
  tx();
  return getBySeq(order.seq);
}

function addEvent(orderSeq: number, status: string, note: string | null, at = now()): void {
  db()
    .prepare(`INSERT INTO status_events (order_seq, status, at, note) VALUES (?, ?, ?, ?)`)
    .run(orderSeq, status, at, note);
}

export function getBySeq(seq: number): OrderRow | null {
  return (db().prepare(`SELECT * FROM orders WHERE seq = ?`).get(seq) as OrderRow) ?? null;
}

export function getByOrderNo(id: string): OrderRow | null {
  return (
    (db().prepare(`SELECT * FROM orders WHERE id = ?`).get(id.trim().toUpperCase()) as OrderRow) ??
    null
  );
}

export function getBySession(sessionId: string): OrderRow | null {
  return (
    (db()
      .prepare(`SELECT * FROM orders WHERE stripe_session_id = ?`)
      .get(sessionId) as OrderRow) ?? null
  );
}

// Customer-facing lookup: order number + matching email, and only once paid.
export function findForTracking(orderNo: string, email: string): OrderRow | null {
  const order = getByOrderNo(orderNo);
  if (!order) return null;
  if (order.email_lc !== email.trim().toLowerCase()) return null;
  if (order.deposit_paid !== 1) return null;
  return order;
}

export function queueInfo(order: OrderRow): { position: number; total: number } | null {
  if (!(QUEUE_STAGES as string[]).includes(order.status)) return null;
  const d = db();
  const placeholders = QUEUE_STAGES.map(() => "?").join(",");
  const ahead = d
    .prepare(
      `SELECT COUNT(*) AS n FROM orders
        WHERE deposit_paid = 1 AND status IN (${placeholders}) AND seq < ?`
    )
    .get(...QUEUE_STAGES, order.seq) as { n: number };
  const total = d
    .prepare(
      `SELECT COUNT(*) AS n FROM orders
        WHERE deposit_paid = 1 AND status IN (${placeholders})`
    )
    .get(...QUEUE_STAGES) as { n: number };
  return { position: ahead.n + 1, total: total.n };
}

export function eventsFor(orderSeq: number): EventRow[] {
  return db()
    .prepare(`SELECT * FROM status_events WHERE order_seq = ? ORDER BY at ASC, id ASC`)
    .all(orderSeq) as EventRow[];
}

export function listOrders(): OrderRow[] {
  return db().prepare(`SELECT * FROM orders ORDER BY seq DESC`).all() as OrderRow[];
}

export function updateStatus(seq: number, status: StageKey, note?: string): OrderRow | null {
  const order = getBySeq(seq);
  if (!order) return null;
  const ts = now();
  const tx = db().transaction(() => {
    db()
      .prepare(`UPDATE orders SET status = ?, updated_at = ? WHERE seq = ?`)
      .run(status, ts, seq);
    addEvent(seq, status, note ?? stageMeta(status).label, ts);
  });
  tx();
  return getBySeq(seq);
}

export function setTracking(
  seq: number,
  carrier: string,
  number: string,
  url: string
): OrderRow | null {
  const order = getBySeq(seq);
  if (!order) return null;
  db()
    .prepare(
      `UPDATE orders SET tracking_carrier = ?, tracking_number = ?, tracking_url = ?, updated_at = ?
         WHERE seq = ?`
    )
    .run(carrier || null, number || null, url || null, now(), seq);
  return getBySeq(seq);
}

function configFromRow(order: OrderRow): DeviceConfig {
  return {
    colourway: order.colourway ?? "",
    storage: order.storage ?? "",
    reciter: order.reciter ?? "",
    translation: order.translation ?? "",
    engraving: order.engraving ?? "",
  };
}

// ---- Serialisation ---------------------------------------------------------

export type PublicOrder = {
  orderNo: string;
  edition: string;
  status: StageKey;
  placedAt: number;
  updatedAt: number;
  config: { label: string; value: string }[];
  queue: { position: number; total: number } | null;
  tracking: { carrier: string | null; number: string | null; url: string | null } | null;
  totals: {
    totalCents: number;
    depositCents: number;
    balanceCents: number;
    depositPaid: boolean;
  };
  events: { status: string; label: string; at: number; note: string | null }[];
};

// Safe view for the customer tracking page — no email, no Stripe ids, no internal notes.
export function toPublicOrder(order: OrderRow): PublicOrder {
  const status = (STAGE_KEYS as string[]).includes(order.status)
    ? (order.status as StageKey)
    : "reserved";
  const hasTracking =
    order.tracking_number || order.tracking_url || order.tracking_carrier;
  return {
    orderNo: order.id,
    edition: EDITION.name,
    status,
    placedAt: order.created_at,
    updatedAt: order.updated_at,
    config: describeConfig(configFromRow(order)),
    queue: queueInfo(order),
    tracking: hasTracking
      ? {
          carrier: order.tracking_carrier,
          number: order.tracking_number,
          url: order.tracking_url,
        }
      : null,
    totals: {
      totalCents: order.total_cents,
      depositCents: order.deposit_cents,
      balanceCents: balanceCents(order.total_cents),
      depositPaid: order.deposit_paid === 1,
    },
    events: eventsFor(order.seq).map((e) => ({
      status: e.status,
      label: stageMeta(e.status).label,
      at: e.at,
      note: e.note,
    })),
  };
}

export type AdminOrder = PublicOrder & {
  seq: number;
  name: string;
  email: string;
  shipName: string | null;
  shipAddress: string | null;
  notes: string | null;
  stripeSessionId: string | null;
};

export function toAdminOrder(order: OrderRow): AdminOrder {
  return {
    ...toPublicOrder(order),
    // admin sees status even when pending (unpaid)
    status: order.status as StageKey,
    seq: order.seq,
    name: order.name,
    email: order.email,
    shipName: order.ship_name,
    shipAddress: order.ship_address,
    notes: order.notes,
    stripeSessionId: order.stripe_session_id,
  };
}
