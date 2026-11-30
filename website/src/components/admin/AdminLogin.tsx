"use client";

import { useState, type FormEvent } from "react";

export default function AdminLogin() {
  const [password, setPassword] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");

  async function submit(e: FormEvent) {
    e.preventDefault();
    setBusy(true);
    setError("");
    try {
      const res = await fetch("/api/admin/login", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ password }),
      });
      if (!res.ok) {
        const data = (await res.json()) as { error?: string };
        setError(data.error ?? "Login failed.");
        setBusy(false);
        return;
      }
      window.location.reload();
    } catch {
      setError("Network error. Please try again.");
      setBusy(false);
    }
  }

  return (
    <div className="mx-auto max-w-sm px-5 py-24">
      <h1 className="text-center display text-3xl font-bold text-ink">Build console</h1>
      <p className="mt-2 text-center text-sm text-ink/55">
        Sign in to manage pre-orders and the build queue.
      </p>
      <form
        onSubmit={submit}
        className="mt-8 rounded-3xl border border-line bg-white p-6 shadow-[0_24px_60px_-30px_rgba(12,21,19,0.3)]"
      >
        <label htmlFor="pw" className="mb-1.5 block text-sm font-medium text-ink">
          Admin password
        </label>
        <input
          id="pw"
          type="password"
          value={password}
          onChange={(e) => setPassword(e.target.value)}
          autoComplete="current-password"
          className="w-full rounded-xl border border-line bg-white px-4 py-3 text-sm text-ink outline-none transition-colors focus:border-ink"
        />
        {error && <p className="mt-3 text-sm text-red-600">{error}</p>}
        <button
          type="submit"
          disabled={busy}
          className="mt-5 w-full rounded-full bg-ink px-7 py-3 text-sm font-medium text-white transition-colors hover:bg-moss disabled:opacity-60"
        >
          {busy ? "Signing in…" : "Sign in"}
        </button>
      </form>
    </div>
  );
}
