import { NextResponse } from "next/server";
import { isAdminRequest } from "@/lib/admin";
import { listOrders, toAdminOrder } from "@/lib/orders";

export async function GET() {
  if (!(await isAdminRequest())) {
    return NextResponse.json({ error: "Unauthorized." }, { status: 401 });
  }
  const orders = listOrders().map(toAdminOrder);
  return NextResponse.json({ orders });
}
