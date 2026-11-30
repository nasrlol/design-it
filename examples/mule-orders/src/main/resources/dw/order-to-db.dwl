%dw 2.0
output application/java
---
{
  id: vars.order.id,
  customerId: vars.order.customerId,
  totalCents: vars.pricing.totalCents,
  currency: vars.order.currency,
  reservationId: vars.reservation.id,
  chargeId: vars.charge.id
}
