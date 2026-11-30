"use client";

import { useMemo, useState } from "react";
import {
  COLOURWAYS,
  DEFAULT_CONFIG,
  DEPOSIT_CENTS,
  ENGRAVING_MAX,
  RECITERS,
  STORAGE,
  TRANSLATIONS,
  balanceCents,
  computeTotalCents,
  formatUSD,
  type DeviceConfig,
} from "@/lib/products";

const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;

export default function Configurator() {
  const [config, setConfig] = useState<DeviceConfig>(DEFAULT_CONFIG);
  const [name, setName] = useState("");
  const [email, setEmail] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const total = useMemo(() => computeTotalCents(config), [config]);
  const balance = balanceCents(total);

  function set<K extends keyof DeviceConfig>(key: K, value: DeviceConfig[K]) {
    setConfig((c) => ({ ...c, [key]: value }));
  }

  async function reserve() {
    setError(null);
    if (name.trim().length < 2) return setError("Please enter your name.");
    if (!EMAIL_RE.test(email.trim())) return setError("Please enter a valid email address.");

    setBusy(true);
    try {
      const res = await fetch("/api/checkout", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ name: name.trim(), email: email.trim(), config }),
      });
      const data = (await res.json()) as { url?: string; error?: string };
      if (!res.ok || !data.url) {
        setError(data.error ?? "Something went wrong. Please try again.");
        setBusy(false);
        return;
      }
      window.location.assign(data.url);
    } catch {
      setError("Network error. Please try again.");
      setBusy(false);
    }
  }

  return (
    <div className="rounded-3xl border border-line bg-white p-6 shadow-[0_24px_60px_-30px_rgba(12,21,19,0.35)] sm:p-8">
      <h2 className="display text-2xl font-semibold text-ink">Configure your device</h2>
      <p className="mt-1 text-sm text-ink/55">
        Each unit is hand-built to your specification.
      </p>

      {/* Colourway */}
      <Field label="Colourway">
        <div className="grid gap-3">
          {COLOURWAYS.map((c) => (
            <button
              key={c.id}
              type="button"
              onClick={() => set("colourway", c.id)}
              aria-pressed={config.colourway === c.id}
              className={`flex items-center gap-3 rounded-2xl border p-3 text-left transition-colors ${
                config.colourway === c.id
                  ? "border-ink bg-ink/5 ring-1 ring-ink/20"
                  : "border-line hover:border-ink/20"
              }`}
            >
              <span className="flex -space-x-1.5">
                <span className="h-6 w-6 rounded-full border-2 border-white bg-[#16302b]" />
                <span className="h-6 w-6 rounded-full border-2 border-white bg-[#f2eddf]" />
                <span className="h-6 w-6 rounded-full border-2 border-white bg-[#c6a15b]" />
              </span>
              <span>
                <span className="block text-sm font-medium text-ink">{c.label}</span>
                {c.note && <span className="block text-xs text-ink/50">{c.note}</span>}
              </span>
            </button>
          ))}
        </div>
      </Field>

      {/* Storage */}
      <Field label="Storage">
        <div className="grid grid-cols-2 gap-3">
          {STORAGE.map((s) => (
            <button
              key={s.id}
              type="button"
              onClick={() => set("storage", s.id)}
              aria-pressed={config.storage === s.id}
              className={`rounded-2xl border p-4 text-left transition-colors ${
                config.storage === s.id
                  ? "border-ink bg-ink/5 ring-1 ring-ink/20"
                  : "border-line hover:border-ink/20"
              }`}
            >
              <span className="block text-sm font-semibold text-ink">{s.label}</span>
              {s.note && <span className="mt-0.5 block text-xs text-ink/50">{s.note}</span>}
              <span className="mt-2 block text-xs font-semibold text-moss">
                {s.priceCents === 0 ? "Included" : `+ ${formatUSD(s.priceCents)}`}
              </span>
            </button>
          ))}
        </div>
      </Field>

      {/* Reciter */}
      <Field label="Preloaded reciter" hint="Included — add more anytime over Wi-Fi">
        <Select
          value={config.reciter}
          onChange={(v) => set("reciter", v)}
          options={RECITERS.map((r) => ({
            value: r.id,
            label: r.note ? `${r.label} · ${r.note}` : r.label,
          }))}
        />
      </Field>

      {/* Translation */}
      <Field label="Preloaded translation" hint="Included">
        <Select
          value={config.translation}
          onChange={(v) => set("translation", v)}
          options={TRANSLATIONS.map((t) => ({ value: t.id, label: t.label }))}
        />
      </Field>

      {/* Engraving */}
      <Field label="Back engraving" hint="Optional — printed beside the star emblem">
        <div className="relative">
          <input
            type="text"
            value={config.engraving}
            maxLength={ENGRAVING_MAX}
            onChange={(e) => set("engraving", e.target.value)}
            placeholder="A name, or leave blank"
            className="w-full rounded-xl border border-line bg-white px-4 py-3 pr-14 text-sm text-ink outline-none transition-colors placeholder:text-ink/35 focus:border-ink"
          />
          <span className="pointer-events-none absolute right-3 top-1/2 -translate-y-1/2 font-mono text-xs text-ink/35">
            {config.engraving.length}/{ENGRAVING_MAX}
          </span>
        </div>
      </Field>

      {/* Details */}
      <div className="mt-6 border-t border-line pt-6">
        <p className="text-xs uppercase tracking-[0.22em] text-ink/40">Your details</p>
        <div className="mt-3 grid gap-3">
          <input
            type="text"
            value={name}
            onChange={(e) => setName(e.target.value)}
            placeholder="Full name"
            autoComplete="name"
            className="w-full rounded-xl border border-line bg-white px-4 py-3 text-sm text-ink outline-none transition-colors placeholder:text-ink/35 focus:border-ink"
          />
          <input
            type="email"
            inputMode="email"
            value={email}
            onChange={(e) => setEmail(e.target.value)}
            placeholder="you@example.com"
            autoComplete="email"
            className="w-full rounded-xl border border-line bg-white px-4 py-3 text-sm text-ink outline-none transition-colors placeholder:text-ink/35 focus:border-ink"
          />
          <p className="text-xs text-ink/45">
            We’ll collect your shipping address securely on the next step.
          </p>
        </div>
      </div>

      {/* Price summary */}
      <div className="mt-6 rounded-2xl bg-ink px-5 py-5 text-white">
        <div className="flex items-baseline justify-between text-sm text-white/70">
          <span>Device total</span>
          <span className="font-medium text-white">{formatUSD(total)}</span>
        </div>
        <div className="mt-2 flex items-baseline justify-between">
          <span className="text-sm text-white/70">Refundable deposit today</span>
          <span className="display text-2xl font-semibold text-gold">{formatUSD(DEPOSIT_CENTS)}</span>
        </div>
        <div className="mt-1 flex items-baseline justify-between text-sm text-white/50">
          <span>Balance before shipping</span>
          <span>{formatUSD(balance)}</span>
        </div>
      </div>

      {error && (
        <p className="mt-4 rounded-xl border border-red-300/60 bg-red-50 px-4 py-3 text-sm text-red-700">
          {error}
        </p>
      )}

      <button
        type="button"
        onClick={reserve}
        disabled={busy}
        className="mt-4 w-full rounded-full bg-ink px-7 py-4 text-sm font-semibold text-paper transition-colors hover:bg-moss disabled:cursor-not-allowed disabled:opacity-60"
      >
        {busy ? "Starting secure checkout…" : `Reserve with a ${formatUSD(DEPOSIT_CENTS)} deposit`}
      </button>

      <p className="mt-3 text-center text-xs leading-relaxed text-ink/45">
        Fully refundable until your unit enters production. Secure payment by Stripe.
        <br />
        You won’t be charged the balance until your device is ready to ship.
      </p>
    </div>
  );
}

function Field({
  label,
  hint,
  children,
}: {
  label: string;
  hint?: string;
  children: React.ReactNode;
}) {
  return (
    <div className="mt-6">
      <div className="mb-2 flex items-baseline justify-between">
        <label className="text-sm font-medium text-ink">{label}</label>
        {hint && <span className="text-xs text-ink/45">{hint}</span>}
      </div>
      {children}
    </div>
  );
}

function Select({
  value,
  onChange,
  options,
}: {
  value: string;
  onChange: (v: string) => void;
  options: { value: string; label: string }[];
}) {
  return (
    <div className="relative">
      <select
        value={value}
        onChange={(e) => onChange(e.target.value)}
        className="w-full appearance-none rounded-xl border border-line bg-white px-4 py-3 pr-10 text-sm text-ink outline-none transition-colors focus:border-ink"
      >
        {options.map((o) => (
          <option key={o.value} value={o.value}>
            {o.label}
          </option>
        ))}
      </select>
      <svg
        aria-hidden
        viewBox="0 0 24 24"
        className="pointer-events-none absolute right-3 top-1/2 h-4 w-4 -translate-y-1/2 text-ink/40"
        fill="none"
        stroke="currentColor"
        strokeWidth="1.8"
        strokeLinecap="round"
        strokeLinejoin="round"
      >
        <path d="m6 9 6 6 6-6" />
      </svg>
    </div>
  );
}
