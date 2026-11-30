import { type NextRequest, NextResponse } from "next/server";
import { findForTracking, toPublicOrder } from "@/lib/orders";

export async function POST(req: NextRequest) {
  let body: { orderNo?: string; email?: string };
  try {
    body = await req.json();
  } catch {
    return NextResponse.json({ error: "Invalid request." }, { status: 400 });
  }

  const orderNo = (body.orderNo ?? "").trim();
  const email = (body.email ?? "").trim();
  if (!orderNo || !email) {
    return NextResponse.json(
      { error: "Enter your order number and email." },
      { status: 400 }
    );
  }

  const order = findForTracking(orderNo, email);
  if (!order) {
    return NextResponse.json(
      {
        error:
          "We couldn’t find a paid order with that number and email. Double-check both and try again.",
      },
      { status: 404 }
    );
  }

  return NextResponse.json({ order: toPublicOrder(order) });
}
