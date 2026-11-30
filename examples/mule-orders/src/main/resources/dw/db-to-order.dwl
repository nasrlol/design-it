%dw 2.0
output application/json
var row = if (payload is Array and !isEmpty(payload)) payload[0] else payload
---
if (row.id?) {
  id: row.id,
  customerId: row.customer_id,
  status: row.status,
  totalCents: row.total_cents,
  currency: row.currency
} else {
  id: vars.order.id,
  customerId: vars.order.customerId,
  status: "CONFIRMED",
  totalCents: vars.pricing.totalCents,
  currency: vars.order.currency
}
