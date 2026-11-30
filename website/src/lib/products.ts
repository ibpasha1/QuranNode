// Single source of truth for the product, its configurable options, and pricing.
// Edit these values to change what the pre-order configurator offers and charges.
// All money is stored in integer cents to avoid floating-point drift.

export const CURRENCY = "usd";

export type PricedOption = {
  id: string;
  label: string;
  priceCents: number;
  note?: string;
};

export type PickOption = {
  id: string;
  label: string;
  note?: string;
};

export const EDITION = {
  id: "founders",
  name: "Founders Edition",
  tagline: "The first production run — hand-built, numbered, and signed.",
  basePriceCents: 12900,
} as const;

// Refundable deposit taken at pre-order to hold a place in the build queue.
export const DEPOSIT_CENTS = 2500;

export const COLOURWAYS: PricedOption[] = [
  {
    id: "madinah-green",
    label: "Madinah Green",
    priceCents: 0,
    note: "Deep green body, ivory face, brass dial",
  },
];

export const STORAGE: PricedOption[] = [
  { id: "16", label: "16 GB", priceCents: 0, note: "Full mushaf + one reciter" },
  {
    id: "32",
    label: "32 GB",
    priceCents: 1500,
    note: "Room for several reciters & translations",
  },
];

// One reciter is preloaded on the SD card, included at no cost.
export const RECITERS: PickOption[] = [
  { id: "abdul-basit", label: "Abdul Basit ʿAbd us-Samad", note: "Murattal" },
  { id: "alafasy", label: "Mishary Rashid Alafasy" },
  { id: "husary", label: "Mahmoud Khalil Al-Husary", note: "Murattal" },
  { id: "sudais", label: "Abdur-Rahman As-Sudais" },
];

// One translation is preloaded, included at no cost.
export const TRANSLATIONS: PickOption[] = [
  { id: "en-saheeh", label: "English — Saheeh International" },
  { id: "en-pickthall", label: "English — Pickthall" },
  { id: "ur-jalandhry", label: "Urdu — Fateh Muhammad Jalandhry" },
  { id: "fr-hamidullah", label: "French — Muhammad Hamidullah" },
  { id: "none", label: "No translation — Arabic only" },
];

export const ENGRAVING_MAX = 22;

export type DeviceConfig = {
  colourway: string;
  storage: string;
  reciter: string;
  translation: string;
  engraving: string;
};

export const DEFAULT_CONFIG: DeviceConfig = {
  colourway: COLOURWAYS[0].id,
  storage: STORAGE[0].id,
  reciter: RECITERS[0].id,
  translation: TRANSLATIONS[0].id,
  engraving: "",
};

export function computeTotalCents(cfg: Pick<DeviceConfig, "storage">): number {
  const storage = STORAGE.find((s) => s.id === cfg.storage) ?? STORAGE[0];
  return EDITION.basePriceCents + storage.priceCents;
}

export function balanceCents(totalCents: number): number {
  return Math.max(0, totalCents - DEPOSIT_CENTS);
}

export function formatUSD(cents: number): string {
  return (cents / 100).toLocaleString("en-US", {
    style: "currency",
    currency: "USD",
    minimumFractionDigits: cents % 100 === 0 ? 0 : 2,
  });
}

// Human-readable summary lines for an order's configuration (order of fields is stable).
export function describeConfig(cfg: DeviceConfig): { label: string; value: string }[] {
  const colour = COLOURWAYS.find((c) => c.id === cfg.colourway);
  const storage = STORAGE.find((s) => s.id === cfg.storage);
  const reciter = RECITERS.find((r) => r.id === cfg.reciter);
  const translation = TRANSLATIONS.find((t) => t.id === cfg.translation);
  const rows = [
    { label: "Colourway", value: colour?.label ?? cfg.colourway },
    { label: "Storage", value: storage?.label ?? cfg.storage },
    { label: "Reciter", value: reciter?.label ?? cfg.reciter },
    { label: "Translation", value: translation?.label ?? cfg.translation },
  ];
  if (cfg.engraving.trim()) {
    rows.push({ label: "Engraving", value: cfg.engraving.trim() });
  }
  return rows;
}

// Validate and normalise a raw config coming off the wire into a safe DeviceConfig.
export function normaliseConfig(raw: Partial<DeviceConfig> | undefined): DeviceConfig {
  const pick = <T extends { id: string }>(list: T[], id: string | undefined, fallback: string) =>
    list.some((o) => o.id === id) ? (id as string) : fallback;
  return {
    colourway: pick(COLOURWAYS, raw?.colourway, DEFAULT_CONFIG.colourway),
    storage: pick(STORAGE, raw?.storage, DEFAULT_CONFIG.storage),
    reciter: pick(RECITERS, raw?.reciter, DEFAULT_CONFIG.reciter),
    translation: pick(TRANSLATIONS, raw?.translation, DEFAULT_CONFIG.translation),
    engraving: (raw?.engraving ?? "").slice(0, ENGRAVING_MAX),
  };
}
