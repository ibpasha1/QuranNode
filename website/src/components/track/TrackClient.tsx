"use client";

import { useState, type FormEvent } from "react";
import Pipeline from "@/components/Pipeline";
import type { PublicOrder } from "@/lib/orders";

export default function TrackClient({ initialOrder = "" }: { initialOrder?: string }) {
  const [orderNo, setOrderNo] = useState(initialOrder);
  const [email, setEmail] = useState("");
  const [state, setState] = useState<"idle" | "loading" | "error">("idle");
  const [errorMsg, setErrorMsg] = useState("");
  const [order, setOrder] = useState<PublicOrder | null>(null);

  async function lookup(e: FormEvent) {
    e.preventDefault();
    setState("loading");
    setErrorMsg("");
    try {
      const res = await fetch("/api/track", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ orderNo: orderNo.trim(), email: email.trim() }),
      });
      const data = (await res.json()) as { order?: PublicOrder; error?: string };
      if (!res.ok || !data.order) {
        setState("error");
        setErrorMsg(data.error ?? "We couldn’t find that order.");
        return;
      }
      setOrder(data.order);
      setState("idle");
    } catch {
      setState("error");
      setErrorMsg("Network error. Please try again.");
    }
  }

  function reset() {
    setOrder(null);
    setEmail("");
    setState("idle");
    setErrorMsg("");
  }

  if (order) {
    return (
      <div className="mx-auto max-w-2xl">
        <div className="mb-5 flex items-center justify-between">
          <p className="text-sm text-ink/55">
            Showing live status for{" "}
            <span className="font-mono text-ink">{order.orderNo}</span>
          </p>
          <button
            type="button"
            onClick={reset}
            className="text-sm font-medium text-moss hover:text-ink"
          >
            Look up another
          </button>
        </div>
        <Pipeline order={order} />
      </div>
    );
  }

  return (
    <div className="mx-auto max-w-md">
      <form
        onSubmit={lookup}
        className="rounded-3xl border border-line bg-white p-6 shadow-[0_24px_60px_-30px_rgba(12,21,19,0.3)] sm:p-8"
      >
        <div className="space-y-4">
          <div>
            <label htmlFor="orderNo" className="mb-1.5 block text-sm font-medium text-ink">
              Order number
            </label>
            <input
              id="orderNo"
              type="text"
              value={orderNo}
              onChange={(e) => setOrderNo(e.target.value)}
              placeholder="PQ-1001"
              autoComplete="off"
              className="w-full rounded-xl border border-line bg-white px-4 py-3 font-mono text-sm uppercase text-ink outline-none transition-colors placeholder:font-mono placeholder:text-ink/35 focus:border-ink"
            />
          </div>
          <div>
            <label htmlFor="email" className="mb-1.5 block text-sm font-medium text-ink">
              Email on the order
            </label>
            <input
              id="email"
              type="email"
              inputMode="email"
              value={email}
              onChange={(e) => setEmail(e.target.value)}
              placeholder="you@example.com"
              autoComplete="email"
              className="w-full rounded-xl border border-line bg-white px-4 py-3 text-sm text-ink outline-none transition-colors placeholder:text-ink/35 focus:border-ink"
            />
          </div>
        </div>

        {state === "error" && (
          <p className="mt-4 rounded-xl border border-red-300/60 bg-red-50 px-4 py-3 text-sm text-red-700">
            {errorMsg}
          </p>
        )}

        <button
          type="submit"
          disabled={state === "loading"}
          className="mt-5 w-full rounded-full bg-ink px-7 py-3.5 text-sm font-semibold text-paper transition-colors hover:bg-moss disabled:cursor-not-allowed disabled:opacity-60"
        >
          {state === "loading" ? "Looking up…" : "Track my order"}
        </button>
      </form>
      <p className="mt-4 text-center text-xs text-ink/45">
        Your order number is in your confirmation email, beginning with{" "}
        <span className="font-mono">PQ-</span>.
      </p>
    </div>
  );
}
