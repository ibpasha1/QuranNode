// SQLite store (better-sqlite3). Server-only — never import from a Client Component.
// The database file lives at DATABASE_PATH (default ./.data/orders.db). In Docker this
// is a mounted volume (e.g. /data/orders.db) so orders survive container restarts.

import Database from "better-sqlite3";
import { existsSync, mkdirSync } from "node:fs";
import { dirname, resolve } from "node:path";

const DB_PATH = resolve(/* turbopackIgnore: true */ process.env.DATABASE_PATH ?? ".data/orders.db");

let instance: Database.Database | null = null;

export function db(): Database.Database {
  if (instance) return instance;

  const dir = dirname(DB_PATH);
  if (!existsSync(dir)) mkdirSync(dir, { recursive: true });

  const d = new Database(DB_PATH);
  d.pragma("journal_mode = WAL");
  d.pragma("foreign_keys = ON");
  migrate(d);

  instance = d;
  return d;
}

function migrate(d: Database.Database): void {
  d.exec(`
    CREATE TABLE IF NOT EXISTS orders (
      seq                   INTEGER PRIMARY KEY AUTOINCREMENT,
      id                    TEXT UNIQUE NOT NULL,
      token                 TEXT NOT NULL,
      created_at            INTEGER NOT NULL,
      updated_at            INTEGER NOT NULL,
      email                 TEXT NOT NULL,
      email_lc              TEXT NOT NULL,
      name                  TEXT NOT NULL,
      ship_name             TEXT,
      ship_address          TEXT,
      edition               TEXT NOT NULL,
      colourway             TEXT,
      storage               TEXT,
      reciter               TEXT,
      translation           TEXT,
      engraving             TEXT,
      total_cents           INTEGER NOT NULL,
      deposit_cents         INTEGER NOT NULL,
      deposit_paid          INTEGER NOT NULL DEFAULT 0,
      stripe_session_id     TEXT UNIQUE,
      stripe_payment_intent TEXT,
      status                TEXT NOT NULL DEFAULT 'pending',
      tracking_carrier      TEXT,
      tracking_number       TEXT,
      tracking_url          TEXT,
      notes                 TEXT
    );

    CREATE INDEX IF NOT EXISTS idx_orders_email ON orders(email_lc);
    CREATE INDEX IF NOT EXISTS idx_orders_status ON orders(status);

    CREATE TABLE IF NOT EXISTS status_events (
      id        INTEGER PRIMARY KEY AUTOINCREMENT,
      order_seq INTEGER NOT NULL REFERENCES orders(seq) ON DELETE CASCADE,
      status    TEXT NOT NULL,
      at        INTEGER NOT NULL,
      note      TEXT
    );

    CREATE INDEX IF NOT EXISTS idx_events_order ON status_events(order_seq);
  `);
}

export type OrderRow = {
  seq: number;
  id: string;
  token: string;
  created_at: number;
  updated_at: number;
  email: string;
  email_lc: string;
  name: string;
  ship_name: string | null;
  ship_address: string | null;
  edition: string;
  colourway: string | null;
  storage: string | null;
  reciter: string | null;
  translation: string | null;
  engraving: string | null;
  total_cents: number;
  deposit_cents: number;
  deposit_paid: number;
  stripe_session_id: string | null;
  stripe_payment_intent: string | null;
  status: string;
  tracking_carrier: string | null;
  tracking_number: string | null;
  tracking_url: string | null;
  notes: string | null;
};

export type EventRow = {
  id: number;
  order_seq: number;
  status: string;
  at: number;
  note: string | null;
};
