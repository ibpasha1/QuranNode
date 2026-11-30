import { type NextRequest, NextResponse } from "next/server";
import { isAdminRequest } from "@/lib/admin";
import { setTracking, toAdminOrder, updateStatus } from "@/lib/orders";
import { isStage, type StageKey } from "@/lib/pipeline";

export async function POST(req: NextRequest) {
  if (!(await isAdminRequest())) {
    return NextResponse.json({ error: "Unauthorized." }, { status: 401 });
  }

  let body: {
    seq?: number;
    action?: "status" | "tracking";
    status?: string;
    note?: string;
    carrier?: string;
    number?: string;
    url?: string;
  };
  try {
    body = await req.json();
  } catch {
    return NextResponse.json({ error: "Invalid request." }, { status: 400 });
  }

  const seq = Number(body.seq);
  if (!Number.isInteger(seq)) {
    return NextResponse.json({ error: "Missing order." }, { status: 400 });
  }

  if (body.action === "status") {
    if (!body.status || !isStage(body.status)) {
      return NextResponse.json({ error: "Unknown status." }, { status: 400 });
    }
    const updated = updateStatus(seq, body.status as StageKey, body.note?.trim() || undefined);
    if (!updated) return NextResponse.json({ error: "Order not found." }, { status: 404 });
    return NextResponse.json({ order: toAdminOrder(updated) });
  }

  if (body.action === "tracking") {
    const updated = setTracking(
      seq,
      (body.carrier ?? "").trim(),
      (body.number ?? "").trim(),
      (body.url ?? "").trim()
    );
    if (!updated) return NextResponse.json({ error: "Order not found." }, { status: 404 });
    return NextResponse.json({ order: toAdminOrder(updated) });
  }

  return NextResponse.json({ error: "Unknown action." }, { status: 400 });
}
