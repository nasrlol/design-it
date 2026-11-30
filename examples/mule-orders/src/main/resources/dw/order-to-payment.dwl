%dw 2.0
output application/json
---
{
  reference: vars.order.id,
  amount: vars.pricing.totalCents,
  currency: vars.order.currency,
  customerId: vars.order.customerId
}
