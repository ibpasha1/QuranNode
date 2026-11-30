// The built-to-order journey a single unit travels, from deposit to doorstep.
// Shared by the customer tracking page and the admin console so they never drift.

export const STAGES = [
  {
    key: "reserved",
    label: "Reserved",
    blurb: "Your deposit is in and your place in the build queue is held.",
    icon: "check",
  },
  {
    key: "prebuild",
    label: "Pre-build",
    blurb: "Components for your unit are sourced, tested, and kitted together.",
    icon: "parts",
  },
  {
    key: "production",
    label: "In production",
    blurb: "Your board is assembled and your case is printed and finished.",
    icon: "solder",
  },
  {
    key: "qa",
    label: "Quality assurance",
    blurb: "Firmware flashed, burn-in run, and every function checked by hand.",
    icon: "shield",
  },
  {
    key: "shipping",
    label: "Shipped",
    blurb: "Packed and handed to the carrier — your tracking number is below.",
    icon: "truck",
  },
  {
    key: "delivered",
    label: "Delivered",
    blurb: "In your hands, insha’Allah. May it be a means of good.",
    icon: "home",
  },
] as const;

export type StageKey = (typeof STAGES)[number]["key"];

export const STAGE_KEYS: StageKey[] = STAGES.map((s) => s.key);

// A unit is "in the queue to be built" up to and including production.
export const QUEUE_STAGES: StageKey[] = ["reserved", "prebuild", "production"];

export function isStage(value: string): value is StageKey {
  return (STAGE_KEYS as string[]).includes(value);
}

export function stageIndex(key: string): number {
  return STAGE_KEYS.indexOf(key as StageKey);
}

export function stageMeta(key: string) {
  return STAGES.find((s) => s.key === key) ?? STAGES[0];
}

export function showsQueuePosition(status: string): boolean {
  return (QUEUE_STAGES as string[]).includes(status);
}
