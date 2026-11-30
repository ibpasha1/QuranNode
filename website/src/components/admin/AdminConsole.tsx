"use client";

import { useEffect, useMemo, useState } from "react";
import { STAGES } from "@/lib/pipeline";
import { formatUSD } from "@/lib/products";
import type { AdminOrder } from "@/lib/orders";

export default function AdminConsole() {
  const [orders, setOrders] = useState<AdminOrder[]>([]);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState("");

  useEffect(() => {
    (async () => {
      try {
        const res = await fetch("/api/admin/orders");
        if (!res.ok) throw new Error();
        const data = (await res.json()) as { orders: AdminOrder[] };
        setOrders(data.orders);
      } catch {
        setError("Could not load orders.");
      } finally {
        setLoading(false);
      }
    })();
  }, []);

  function replace(updated: AdminOrder) {
    setOrders((list) => list.map((o) => (o.seq === updated.seq ? updated : o)));
  }

  async function logout() {
    await fetch("/api/admin/logout", { method: "POST" });
    window.location.reload();
  }

  const stats = useMemo(() => {
    const paid = orders.filter((o) => o.totals.depositPaid);
    const by = (s: string) => paid.filter((o) => o.status === s).length;
    const deposits = paid.reduce((sum, o) => sum + o.totals.depositCents, 0);
    return {
      total: paid.length,
      queue: by("reserved") + by("prebuild") + by("production"),
      production: by("production"),
      shipped: by("shipping"),
      delivered: by("delivered"),
      deposits,
    };
  }, [orders]);

  return (
    <div className="mx-auto max-w-5xl px-5 py-12 sm:px-8">
      <div className="flex flex-wrap items-center justify-between gap-4">
        <div>
          <h1 className="display text-3xl font-bold text-ink">Build console</h1>
          <p className="text-sm text-ink/55">Manage pre-orders and advance the build queue.</p>
        </div>
        <button
          type="button"
          onClick={logout}
          className="rounded-full border border-line px-5 py-2 text-sm font-medium text-ink/70 hover:border-ink/30"
        >
          Sign out
        </button>
      </div>

      {/* stats */}
      <div className="mt-8 grid grid-cols-2 gap-3 sm:grid-cols-3 lg:grid-cols-6">
        <Stat label="Paid orders" value={String(stats.total)} />
        <Stat label="In queue" value={String(stats.queue)} />
        <Stat label="In production" value={String(stats.production)} />
        <Stat label="Shipped" value={String(stats.shipped)} />
        <Stat label="Delivered" value={String(stats.delivered)} />
        <Stat label="Deposits" value={formatUSD(stats.deposits)} />
      </div>

      {loading && <p className="mt-10 text-sm text-ink/50">Loading orders…</p>}
      {error && <p className="mt-10 text-sm text-red-600">{error}</p>}
      {!loading && !error && orders.length === 0 && (
        <p className="mt-10 text-sm text-ink/50">No orders yet.</p>
      )}

      <div className="mt-6 space-y-4">
        {orders.map((o) => (
          <OrderCard key={o.seq} order={o} onChange={replace} />
        ))}
      </div>
    </div>
  );
}

function Stat({ label, value }: { label: string; value: string }) {
  return (
    <div className="rounded-2xl border border-line bg-white px-4 py-3">
      <p className="text-xs uppercase tracking-[0.18em] text-ink/40">{label}</p>
      <p className="mt-1 font-mono text-xl text-ink">{value}</p>
    </div>
  );
}

function fmtDateTime(ms: number): string {
  return new Date(ms).toLocaleString("en-US", {
    month: "short",
    day: "numeric",
    hour: "numeric",
    minute: "2-digit",
  });
}

function OrderCard({
  order,
  onChange,
}: {
  order: AdminOrder;
  onChange: (o: AdminOrder) => void;
}) {
  const [status, setStatus] = useState<string>(order.status);
  const [note, setNote] = useState("");
  const [carrier, setCarrier] = useState(order.tracking?.carrier ?? "");
  const [number, setNumber] = useState(order.tracking?.number ?? "");
  const [url, setUrl] = useState(order.tracking?.url ?? "");
  const [busy, setBusy] = useState<"status" | "tracking" | null>(null);
  const [msg, setMsg] = useState("");

  async function post(body: Record<string, unknown>) {
    const res = await fetch("/api/admin/orders/update", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ seq: order.seq, ...body }),
    });
    const data = (await res.json()) as { order?: AdminOrder; error?: string };
    if (!res.ok || !data.order) throw new Error(data.error ?? "Update failed.");
    return data.order;
  }

  async function saveStatus() {
    setBusy("status");
    setMsg("");
    try {
      const updated = await post({ action: "status", status, note });
      onChange(updated);
      setNote("");
      setMsg("Stage updated.");
    } catch (e) {
      setMsg(e instanceof Error ? e.message : "Update failed.");
    } finally {
      setBusy(null);
    }
  }

  async function saveTracking() {
    setBusy("tracking");
    setMsg("");
    try {
      const updated = await post({ action: "tracking", carrier, number, url });
      onChange(updated);
      setMsg("Tracking saved.");
    } catch (e) {
      setMsg(e instanceof Error ? e.message : "Update failed.");
    } finally {
      setBusy(null);
    }
  }

  const paid = order.totals.depositPaid;

  return (
    <div className="rounded-2xl border border-line bg-white p-5 sm:p-6">
      <div className="flex flex-wrap items-start justify-between gap-3">
        <div>
          <div className="flex items-center gap-3">
            <span className="font-mono text-lg text-ink">{order.orderNo}</span>
            {paid ? (
              <span className="rounded-full bg-ink px-3 py-0.5 text-xs font-medium text-white">
                {STAGES.find((s) => s.key === order.status)?.label ?? order.status}
              </span>
            ) : (
              <span className="rounded-full bg-gold/20 px-3 py-0.5 text-xs font-medium text-[color:var(--color-gold)]">
                Awaiting payment
              </span>
            )}
            {order.queue && (
              <span className="text-xs text-ink/45">
                queue #{order.queue.position}/{order.queue.total}
              </span>
            )}
          </div>
          <p className="mt-1 text-sm text-ink/70">
            {order.name} · {order.email}
          </p>
          <p className="text-xs text-ink/45">Placed {fmtDateTime(order.placedAt)}</p>
        </div>
        <div className="text-right text-sm">
          <p className="text-ink/50">
            {formatUSD(order.totals.totalCents)} ·{" "}
            <span className="text-moss">{formatUSD(order.totals.depositCents)} paid</span>
          </p>
          <p className="text-xs text-ink/45">
            balance {formatUSD(order.totals.balanceCents)}
          </p>
        </div>
      </div>

      <div className="mt-3 grid gap-4 text-sm sm:grid-cols-2">
        <div>
          <p className="text-xs uppercase tracking-[0.18em] text-ink/40">Config</p>
          <ul className="mt-1 text-ink/70">
            {order.config.map((c) => (
              <li key={c.label}>
                <span className="text-ink/45">{c.label}:</span> {c.value}
              </li>
            ))}
          </ul>
        </div>
        <div>
          <p className="text-xs uppercase tracking-[0.18em] text-ink/40">Ship to</p>
          <p className="mt-1 whitespace-pre-line text-ink/70">
            {order.shipAddress
              ? `${order.shipName ? order.shipName + "\n" : ""}${order.shipAddress}`
              : "—"}
          </p>
        </div>
      </div>

      {/* controls */}
      <div className="mt-4 grid gap-4 border-t border-line pt-4 lg:grid-cols-2">
        <div>
          <p className="mb-1.5 text-xs uppercase tracking-[0.18em] text-ink/40">
            Advance stage
          </p>
          <div className="flex flex-wrap gap-2">
            <select
              value={status}
              onChange={(e) => setStatus(e.target.value)}
              className="rounded-lg border border-line bg-white px-3 py-2 text-sm text-ink outline-none focus:border-ink"
            >
              {STAGES.map((s) => (
                <option key={s.key} value={s.key}>
                  {s.label}
                </option>
              ))}
            </select>
            <input
              type="text"
              value={note}
              onChange={(e) => setNote(e.target.value)}
              placeholder="Note (optional)"
              className="min-w-0 flex-1 rounded-lg border border-line bg-white px-3 py-2 text-sm text-ink outline-none focus:border-ink"
            />
            <button
              type="button"
              onClick={saveStatus}
              disabled={busy === "status"}
              className="rounded-lg bg-ink px-4 py-2 text-sm font-semibold text-paper hover:bg-moss disabled:opacity-60"
            >
              {busy === "status" ? "…" : "Update"}
            </button>
          </div>
        </div>

        <div>
          <p className="mb-1.5 text-xs uppercase tracking-[0.18em] text-ink/40">
            Shipping tracking
          </p>
          <div className="flex flex-wrap gap-2">
            <input
              type="text"
              value={carrier}
              onChange={(e) => setCarrier(e.target.value)}
              placeholder="Carrier"
              className="w-28 rounded-lg border border-line bg-white px-3 py-2 text-sm text-ink outline-none focus:border-ink"
            />
            <input
              type="text"
              value={number}
              onChange={(e) => setNumber(e.target.value)}
              placeholder="Tracking #"
              className="min-w-0 flex-1 rounded-lg border border-line bg-white px-3 py-2 text-sm text-ink outline-none focus:border-ink"
            />
            <input
              type="url"
              value={url}
              onChange={(e) => setUrl(e.target.value)}
              placeholder="Tracking URL (optional)"
              className="w-full rounded-lg border border-line bg-white px-3 py-2 text-sm text-ink outline-none focus:border-ink"
            />
            <button
              type="button"
              onClick={saveTracking}
              disabled={busy === "tracking"}
              className="rounded-lg border border-ink/20 px-4 py-2 text-sm font-medium text-ink hover:bg-ink hover:text-white disabled:opacity-60"
            >
              {busy === "tracking" ? "…" : "Save"}
            </button>
          </div>
        </div>
      </div>

      {msg && <p className="mt-3 text-xs text-moss">{msg}</p>}
    </div>
  );
}
